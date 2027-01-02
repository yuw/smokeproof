// Copyright (C) 2004-2026 Artifex Software, Inc.
//
// This file is part of MuPDF.
//
// MuPDF is free software: you can redistribute it and/or modify it under the
// terms of the GNU Affero General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version.
//
// MuPDF is distributed in the hope that it will be useful, but WITHOUT ANY
// WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
// details.
//
// You should have received a copy of the GNU Affero General Public License
// along with MuPDF. If not, see <https://www.gnu.org/licenses/agpl-3.0.en.html>
//
// Alternative licensing terms are available from the licensor.
// For commercial licensing, see <https://www.artifex.com/> or contact
// Artifex Software, Inc., 39 Mesa Street, Suite 108A, San Francisco,
// CA 94129, USA, for further information.

#include "gl-app.h"

/* SmokeProof: the table OS/2 of a font, for the body of its characters. */
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#ifdef __APPLE__
#include <sys/clonefile.h>
#endif
#include "mupdf/smokeproof.h"
#include "mupdf/smokeproof-inspect.h"

#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <time.h>
#include <sys/time.h>
#ifndef _WIN32
#include <sys/types.h>
#include <sys/wait.h>
#include <signal.h>
#endif

#include "mupdf/helpers/pkcs7-openssl.h"

#if FZ_ENABLE_JS
#include "mujs.h"
#endif

#ifndef _WIN32
#include <sys/stat.h> /* for mkdir */
#include <unistd.h> /* for getcwd */
#include <spawn.h> /* for posix_spawn */
#include <dirent.h>
#include <errno.h>
extern char **environ; /* see environ (7) */
#else
#include <direct.h> /* for getcwd */
#include <process.h> /* for _getpid */
#include <sys/stat.h>
#endif

#ifdef __APPLE__
static void cleanup(void);
void glutLeaveMainLoop(void)
{
	cleanup();
	exit(0);
}
#endif

fz_context *ctx = NULL;
fz_colorspace *profile = NULL;
pdf_document *pdf = NULL;
pdf_page *page = NULL;
fz_stext_page *page_text = NULL;
fz_matrix draw_page_ctm, view_page_ctm, view_page_inv_ctm;
fz_rect page_bounds, draw_page_bounds, view_page_bounds;
fz_irect view_page_area;
char filename[PATH_MAX];

enum
{
	/* Screen furniture: aggregate size of unusable space from title bars, task bars, window borders, etc */
	SCREEN_FURNITURE_W = 20,
	SCREEN_FURNITURE_H = 40,
};

static void open_browser_exec(const char *uri)
{
#ifdef _WIN32
	ShellExecuteA(NULL, "open", uri, 0, 0, SW_SHOWNORMAL);
#else
	char *argv[3];
	pid_t pid;
	int err;
	const char *browser = getenv("BROWSER");

	if (!browser)
	{
#ifdef __APPLE__
		browser = "open";
#else
		browser = "xdg-open";
#endif
	}

	argv[0] = (char*) browser;
	argv[1] = (char*) uri;
	argv[2] = NULL;
	err = posix_spawnp(&pid, browser, NULL, NULL, argv, environ);
	if (err)
		fz_warn(ctx, "cannot spawn browser '%s': %s", browser, strerror(err));

#endif
}

static char link_uri[PATH_MAX];

static void open_browser_dialog(void)
{
	ui_dialog_begin(ui.gridsize*20, ui.gridsize*4);
	ui_layout(T, NONE, NW, ui.padsize, ui.padsize);
	ui_label("Do you want to open this external link?");
	ui_spacer();
	ui_label("%s", link_uri);
	ui_spacer();
	ui_layout(B, X, S, ui.padsize, ui.padsize);
	ui_panel_begin(0, ui.gridsize, 0, 0, 0);
	{
		ui_layout(R, NONE, S, 0, 0);
		if (ui_button("Open") || ui.key == KEY_ENTER)
		{
			ui.dialog = NULL;
			open_browser_exec(link_uri);
		}
		ui_spacer();
		if (ui_button("Cancel") || ui.key == KEY_ESCAPE)
		{
			ui.dialog = NULL;
		}
	}
	ui_panel_end();
	ui_dialog_end();
}

static void open_browser(const char *uri)
{
	fz_strlcpy(link_uri, uri, sizeof link_uri);

	/* Relative file: URI, make it absolute! */
	if (!strncmp(uri, "file:", 5) && uri[5] != '/')
	{
		char buf_base[PATH_MAX];
		char buf_cwd[PATH_MAX];
		fz_dirname(buf_base, filename, sizeof buf_base);
		if (getcwd(buf_cwd, sizeof buf_cwd))
		{
			fz_snprintf(link_uri, sizeof link_uri, "file://%s/%s/%s", buf_cwd, buf_base, uri+5);
			fz_cleanname(link_uri+7);
			uri = link_uri;
		}
	}

	if (strncmp(uri, "file://", 7) && strncmp(uri, "http://", 7) && strncmp(uri, "https://", 8) && strncmp(uri, "mailto:", 7))
	{
		fz_warn(ctx, "refusing to open unknown link (%s)", uri);
		return;
	}

	ui.dialog = open_browser_dialog;
}

static const int zoom_list[] = {
	6, 12, 24, 36, 48, 60, 72, 84, 96, 108,
	120, 144, 168, 192, 228, 264,
	300, 350, 400, 450, 500, 550, 600
};

static int zoom_in(int oldres)
{
	int i;
	for (i = 0; i < (int)nelem(zoom_list) - 1; ++i)
		if (zoom_list[i] <= oldres && zoom_list[i+1] > oldres)
			return zoom_list[i+1];
	return zoom_list[i];
}

static int zoom_out(int oldres)
{
	int i;
	for (i = 0; i < (int)nelem(zoom_list) - 1; ++i)
		if (zoom_list[i] < oldres && zoom_list[i+1] >= oldres)
			return zoom_list[i];
	return zoom_list[0];
}

static const char *paper_size_name(int w, int h)
{
	/* ISO A */
	if (w == 2384 && h == 3370) return "A0";
	if (w == 1684 && h == 2384) return "A1";
	if (w == 1191 && h == 1684) return "A2";
	if (w == 842 && h == 1191) return "A3";
	if (w == 595 && h == 842) return "A4";
	if (w == 420 && h == 595) return "A5";
	if (w == 297 && h == 420) return "A6";

	/* US */
	if (w == 612 && h == 792) return "Letter";
	if (w == 612 && h == 1008) return "Legal";
	if (w == 792 && h == 1224) return "Ledger";
	if (w == 1224 && h == 792) return "Tabloid";

	return NULL;
}

#define MINRES (zoom_list[0])
#define MAXRES (zoom_list[nelem(zoom_list)-1])
#define DEFRES 96

static char *password = "";
static char *anchor = NULL;
static float layout_w = FZ_DEFAULT_LAYOUT_W;
static float layout_h = FZ_DEFAULT_LAYOUT_H;
static float layout_em = FZ_DEFAULT_LAYOUT_EM;
static char *layout_css = NULL;
static char *layout_css_data = NULL;
static int layout_use_css = 1; // bitmask: 1=publisher-css, 2=user-css
static int external_access = 0;
static int enable_js = 1;
static int tint_white = 0xFFFFF0;
static int tint_black = 0x303030;

static fz_document *doc = NULL;
static fz_page *fzpage = NULL;
static fz_separations *seps = NULL;
static fz_outline *outline = NULL;
static fz_link *links = NULL;

static int number = 0;

static fz_pixmap *page_contents = NULL;
static struct texture page_tex = { 0 };

/* SmokeProof: the version that was opened first, to compare with. Tab shows
 * it in place of the present one, and the present one again, so that what has
 * moved is seen to move. It stays the version that the viewer was started
 * with, however often the file is reloaded: to compare with another, the
 * viewer is started again. A file that is written again under the same name
 * takes the contents away from under a document that reads it, so a copy of
 * the file is made when it is opened (first_copy_make), among the cached
 * files: on APFS a clone, which takes no room on the disk until the file is
 * written again, and then the size of the old file, until the viewer quits.
 * The copy is opened as a document only when a reload finds that the file
 * has changed, so nothing is paid for it by who does not compare. Which of
 * the two is shown is said by a panel on the right (do_compare_panel, key O
 * or the option -O), not over the page. */
static int showcompare = 0; /* the panel of the two versions is shown */
static char first_path[PATH_MAX]; /* the copy of the file as it was opened; "" if none */
static int64_t first_size = -1; /* the file when it was copied: its size, */
static int64_t first_mtime = 0; /* and when it was last written */
static fz_document *before_doc = NULL;
static struct texture before_tex = { 0 };
static int before_state = 0; /* 0: to be drawn; 1: drawn; -1: no such page */
static int showbefore = 0;
static struct { int page; float zoom, rotate; int invert, tint, icc, separations, aa, box; } before_drawn;

/* SmokeProof: two pages side by side, as the open book has them (key d): an
 * even page and the odd page after it, and the first page alone. The odd
 * pages are on the right, as in a book bound on the left; key M puts them on
 * the left, as in a book bound on the right. The page shown remains the one
 * that everything else works on (the selection, the boxes, the panels); the
 * page beside it is a picture, and a click on it makes it the page shown. */
static int spread = 0;
static int spread_shown = 0; /* what is laid out: follows 'spread' once the window has its new size */
static int spread_wait = 0, spread_wait_w, spread_wait_h, spread_wait_time;
static int spread_odd_left = 0;
static fz_page *other_page = NULL; /* the page beside the one shown */
static int other_number = -1; /* its number, from 0; -1: the page shown is alone */
static struct texture other_tex = { 0 };
static struct texture other_before_tex = { 0 };
static int other_state = 0; /* 0: to be drawn; 1: drawn; -1: could not be */
static int other_before_state = 0;
struct drawn_as { int page; float zoom, rotate; int invert, tint, icc, separations, aa, box; };
static struct drawn_as other_drawn, other_before_drawn;
struct spread_geom
{
	int w, h; /* the pages together */
	int x, y; /* where the page shown lies in that */
	int ox, oy, ow, oh; /* the page beside it, or the room left for one */
};
static void spread_geometry(struct spread_geom *g);
static int view_w(void);
static int view_h(void);
static void load_other_page(void);
static int spread_partner(int n, int count);
static int spread_on_right(int n);
static int screen_w = 0, screen_h = 0;
static int scroll_x = 0, scroll_y = 0;
static int canvas_x = 0, canvas_w = 100;
static int canvas_y = 0, canvas_h = 100;

static int outline_w = 14; /* to be scaled by lineheight */
static int annotate_w = 12; /* to be scaled by lineheight */
static int inspect_w = 22; /* to be scaled by lineheight */

static int outline_start_x = 0;

static int oldbox = FZ_CROP_BOX, currentbox = FZ_CROP_BOX;
static int oldtint = 0, currenttint = 0;
static int oldinvert = 0, currentinvert = 0;
static int oldicc = 1, currenticc = 1;
static int oldaa = 8, currentaa = 8;
static int oldseparations = 1, currentseparations = 1;
static fz_location oldpage = {0,0}, currentpage = {0,0};
static float oldzoom = DEFRES, currentzoom = DEFRES;
static float oldrotate = 0, currentrotate = 0;
int page_contents_changed = 0;
int page_annots_changed = 0;

static fz_output *trace_file = NULL;
static char *reflow_options = NULL;
static int isfullscreen = 0;
static int showoutline = 0;
static int showundo = 0;
static int showlayers = 0;
static int showlinks = 0;
static int showsearch = 0;
static int showcoord = 0;
/* SmokeProof: the page at its actual size: 10 cm of the page is 10 cm of the
 * screen, as far as the screen knows its own size. */
static int actualsize = 0;
static float actual_ppi = 0; /* the resolution it was last set to */
static float actual_before = 0; /* the resolution to go back to */
static float screen_ppi_given = 0; /* -D: measured by the user */
static int showboxes = 0; /* SmokeProof: outline the page boxes: 0 none, 1 all, 2 to 6 one of them */
#define SHOWBOXES_MODES 7
static int boxes_w = 22; /* width of the panel that names them; to be scaled by lineheight */
static int boxes_grown = 0; /* how much wider the window is for that panel */
static int compare_w = 11; /* SmokeProof: the panel of the two versions (-O); to be scaled by lineheight */
static int compare_grown = 0; /* how much wider the window is for it */
/* SmokeProof: the boxes of the characters and of the figures, drawn over the
 * page (key X): to see how the characters are set. */
static int showframes = 0; /* 0 none, 1 the page and the boxes, 2 the boxes only */
static int frames_kind = 0; /* of the characters: 0 the body, 1 the ink bounds, 2 both (key K) */
static int frames_vectors = 0; /* the paths too, not only the images (key V) */
static int frames_valid = 0; /* collected for the page shown */
static int frames_w = 14; /* the panel that says what the lines are; to be scaled by lineheight */
static int frames_grown = 0; /* how much wider the window is for it */
static void boxes_changed(fz_box_type was);
static void close_boxes(void);
static void toggle_prefs(void);
static void close_prefs(void);
static void load_settings(void);
static void save_settings(void);
int showannotate = 0;
static int showinspect = 0;
static int showprefs = 0; /* SmokeProof: the settings of the interface */
static int prefs_w = 18; /* to be scaled by lineheight */
int showform = 0;

#if FZ_ENABLE_JS
static int showconsole = 0;
static int console_h = 14; /* to be scaled by lineheight */
static pdf_js_console gl_js_console;
static int console_start_y = 0;
#endif

static const char *tooltip = NULL;

static char coord_tooltip[100];

struct mark
{
	fz_location loc;
	fz_point scroll;
};

static int history_count = 0;
static struct mark history[256];
static int future_count = 0;
static struct mark future[256];
static struct mark marks[10];

/* SmokeProof: the history is kept in .smokeproof.history, and no longer in
 * .mupdf.history, the file of MuPDF's own viewer; SMOKEPROOF_HISTORY names
 * another file. As long as there is no file of the new name, what MuPDF's
 * file holds is read (old_history_path), so that the places last read are
 * not lost; that file is not written to. */
static char old_history_path[PATH_MAX];

static char *get_history_filename(void)
{
	static char history_path[PATH_MAX];
	static int once = 0;
	if (!once)
	{
		char *home = getenv("SMOKEPROOF_HISTORY");
		if (home)
			return home;
		home = getenv("XDG_CACHE_HOME");
		if (!home)
			home = getenv("HOME");
		if (!home)
			home = getenv("USERPROFILE");
		if (!home)
			home = "/tmp";
		fz_snprintf(history_path, sizeof history_path, "%s/.smokeproof.history", home);
		fz_cleanname(history_path);
		fz_snprintf(old_history_path, sizeof old_history_path, "%s/.mupdf.history", home);
		fz_cleanname(old_history_path);
		once = 1;
	}
	return history_path;
}

static fz_json *read_history_file_as_json(fz_pool *pool)
{
	fz_buffer *buf = NULL;
	const char *json = "{}";
	const char *history_file;
	fz_json *result = NULL;

	fz_var(buf);

	history_file = get_history_filename();
	if (strlen(history_file) == 0)
		return NULL;

	/* Not there yet: start from the history of MuPDF's viewer. */
	if (!fz_file_exists(ctx, history_file) && old_history_path[0] && fz_file_exists(ctx, old_history_path))
		history_file = old_history_path;

	if (fz_file_exists(ctx, history_file))
	{
		fz_try(ctx)
		{
			buf = fz_read_file(ctx, history_file);
			json = fz_string_from_buffer(ctx, buf);
		}
		fz_catch(ctx)
			;
	}

	fz_try(ctx)
	{
		result = fz_parse_json(ctx, pool, json);
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		fz_warn(ctx, "can't parse history file");
		result = NULL;
	}
	fz_drop_buffer(ctx, buf);

	if (result == NULL || result->type != FZ_JSON_OBJECT)
		result = fz_json_new_object(ctx, pool);
	return result;
}

static fz_location load_location(fz_json *val)
{
	if (fz_json_is_number(ctx, val))
		return fz_make_location(0, fz_json_to_number(ctx, val) - 1);
	if (fz_json_is_array(ctx, val))
		return fz_make_location(
			fz_json_to_number(ctx, fz_json_array_get(ctx, val, 0)) - 1,
			fz_json_to_number(ctx, fz_json_array_get(ctx, val, 1)) - 1
		);
	return fz_make_location(0, 0);
}

static fz_json *save_location(fz_pool *pool, fz_location loc)
{
	fz_json *arr;
	if (loc.chapter == 0)
	{
		return fz_json_new_number(ctx, pool, loc.page + 1);
	}
	else
	{
		arr = fz_json_new_array(ctx, pool);
		fz_json_array_push(ctx, pool, arr, fz_json_new_number(ctx, pool, loc.chapter + 1));
		fz_json_array_push(ctx, pool, arr, fz_json_new_number(ctx, pool, loc.page + 1));
		return arr;
	}
}

static void load_history(void)
{
	char absname[PATH_MAX];
	fz_pool *pool = NULL;
	fz_json *json, *item, *arr, *val;
	int i, n;

	fz_var(pool);

	if (!fz_realpath(filename, absname))
		return;

	fz_try(ctx)
	{
		pool = fz_new_pool(ctx);
		json = read_history_file_as_json(pool);
		if (json)
		{
			item = fz_json_object_get(ctx, json, absname);
			if (item)
			{
				val = fz_json_object_get(ctx, item, "current");
				if (val)
					currentpage = load_location(val);

				arr = fz_json_object_get(ctx, item, "history");
				if (fz_json_is_array(ctx, arr))
				{
					history_count = fz_clampi(fz_json_array_length(ctx, arr), 0, nelem(history));
					for (i = 0; i < history_count; ++i)
						history[i].loc = load_location(fz_json_array_get(ctx, arr, i));
				}

				arr = fz_json_object_get(ctx, item, "future");
				if (fz_json_is_array(ctx, arr))
				{
					future_count = fz_clampi(fz_json_array_length(ctx, arr), 0, nelem(future));
					for (i = 0; i < future_count; ++i)
						future[i].loc = load_location(fz_json_array_get(ctx, arr, i));
				}

				arr = fz_json_object_get(ctx, item, "marks");
				if (fz_json_is_array(ctx, arr))
				{
					n = fz_clampi(fz_json_array_length(ctx, arr), 0, nelem(marks));
					for (i = 0; i < n; ++i)
						marks[i].loc = load_location(fz_json_array_get(ctx, arr, i));
				}
			}

		}
	}
	fz_always(ctx)
	{
		fz_drop_pool(ctx, pool);
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		fz_warn(ctx, "Can't read history file.");
	}
}

static void save_history(void)
{
	fz_pool *pool;
	char absname[PATH_MAX];
	fz_output *out = NULL;
	fz_json *json, *item, *arr;
	const char *history_file;
	int i;

	fz_var(pool);
	fz_var(out);

	if (!doc)
		return;

	if (!fz_realpath(filename, absname))
		return;

	fz_try(ctx)
	{
		pool = fz_new_pool(ctx);
		json = read_history_file_as_json(pool);
		if (json)
		{
			item = fz_json_new_object(ctx, pool);
			fz_json_object_set(ctx, pool, item, "current", save_location(pool, currentpage));

			arr = fz_json_new_array(ctx, pool);
			for (i = 0; i < history_count; ++i)
				fz_json_array_push(ctx, pool, arr, save_location(pool, history[i].loc));
			fz_json_object_set(ctx, pool, item, "history", arr);

			arr = fz_json_new_array(ctx, pool);
			for (i = 0; i < future_count; ++i)
				fz_json_array_push(ctx, pool, arr, save_location(pool, future[i].loc));
			fz_json_object_set(ctx, pool, item, "future", arr);

			arr = fz_json_new_array(ctx, pool);
			for (i = 0; i < (int)nelem(marks); ++i)
				fz_json_array_push(ctx, pool, arr, save_location(pool, marks[i].loc));
			fz_json_object_set(ctx, pool, item, "marks", arr);

			fz_json_object_set(ctx, pool, json, absname, item);

			history_file = get_history_filename();
			if (strlen(history_file) > 0) {
				out = fz_new_output_with_path(ctx, history_file, 0);
				fz_write_json(ctx, out, json);
				fz_write_byte(ctx, out, '\n');
				fz_close_output(ctx, out);
			}
		}
	}
	fz_always(ctx)
	{
		fz_drop_pool(ctx, pool);
		fz_drop_output(ctx, out);
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		fz_warn(ctx, "Can't write history file.");
	}
}


static int create_accel_path(char outname[], size_t len, int create, const char *absname, ...)
{
	va_list args;
	char *s = outname;
	size_t z, remain = len;
	char *arg;

	va_start(args, absname);

	while ((arg = va_arg(args, char *)) != NULL)
	{
		z = fz_snprintf(s, remain, "%s", arg);
		if (z+1 > remain)
			goto fail; /* won't fit */

		if (create)
			(void) fz_mkdir(outname);
		if (!fz_is_directory(ctx, outname))
			goto fail; /* directory creation failed, or that dir doesn't exist! */
#ifdef _WIN32
		s[z] = '\\';
#else
		s[z] = '/';
#endif
		s[z+1] = 0;
		s += z+1;
		remain -= z+1;
	}

	if (fz_snprintf(s, remain, "%s.accel", absname) >= remain)
		goto fail; /* won't fit */

	va_end(args);

	return 1;

fail:
	va_end(args);

	return 0;
}

static int convert_to_accel_path(char outname[], char *absname, size_t len, int create)
{
	char *tmpdir;
	char *s;

	if (absname[0] == '/' || absname[0] == '\\')
		++absname;

	s = absname;
	while (*s) {
		if (*s == '/' || *s == '\\' || *s == ':')
			*s = '%';
		++s;
	}

#ifdef _WIN32
	tmpdir = getenv("USERPROFILE");
	if (tmpdir && create_accel_path(outname, len, create, absname, tmpdir, ".config", "smokeproof", NULL))
		return 1; /* OK! */
	/* TEMP and TMP are user-specific on modern windows. */
	tmpdir = getenv("TEMP");
	if (tmpdir && create_accel_path(outname, len, create, absname, tmpdir, "smokeproof", NULL))
		return 1; /* OK! */
	tmpdir = getenv("TMP");
	if (tmpdir && create_accel_path(outname, len, create, absname, tmpdir, "smokeproof", NULL))
		return 1; /* OK! */
#else
	tmpdir = getenv("XDG_CACHE_HOME");
	if (tmpdir && create_accel_path(outname, len, create, absname, tmpdir, "smokeproof", NULL))
		return 1; /* OK! */
	tmpdir = getenv("HOME");
	if (tmpdir && create_accel_path(outname, len, create, absname, tmpdir, ".cache", "smokeproof", NULL))
		return 1; /* OK! */
#endif
	return 0; /* Fail */
}

static int get_accelerator_filename(char outname[], size_t len, int create)
{
	char absname[PATH_MAX];
	if (!fz_realpath(filename, absname))
		return 0;
	if (!convert_to_accel_path(outname, absname, len, create))
		return 0;
	return 1;
}

static void save_accelerator(void)
{
	char absname[PATH_MAX];

	if (!doc)
		return;
	if (!fz_document_supports_accelerator(ctx, doc))
		return;
	if (!get_accelerator_filename(absname, sizeof(absname), 1))
		return;

	fz_save_accelerator(ctx, doc, absname);
}

static struct input search_input = { { 0 }, 0 };
static int search_dir = 1;
static fz_location search_page = {-1, -1};
static fz_location search_hit_page = {-1, -1};
static int search_active = 0;
char *search_needle = 0;
fz_search_options search_options = FZ_SEARCH_IGNORE_CASE;
int search_hit_count = 0;
fz_quad search_hit_quads[5000];

static char *help_dialog_text =
	"The middle mouse button (scroll wheel button) pans the document view. "
	"The right mouse button selects text and copies it to the clipboard: with Control by words, with Control and Shift by lines, with Shift as a rectangle. "
	"The wheel scrolls, and zooms with Control. "
	"A number typed before a key is its argument."
	"\n"
	"\n"
	"F1 - show this message\n"
	"` F12 - show javascript console\n"
	"i - show document information\n"
	"o - show document outline\n"
	"u - show undo history\n"
	"Y - show layer list\n"
	"a - show annotation editor\n"
	"D - inspect what the page draws, its fonts, print checks and the structure of the document\n"
	"s - settings of the interface: dark or light, the fonts and the size of the text\n"
	"R - show redaction editor\n"
	"x - show mouse coordinates\n"
	"L - highlight links\n"
	"F - highlight form fields\n"
	"r - reload file\n"
	"Tab - after a reload of a file that has changed: the version opened first and the present one in turn\n"
	"O - show or hide the panel of the two versions\n"
	"S - save file (only for PDF)\n"
	"q - quit\n"
	"\n"
	"< - decrease E-book font size\n"
	"> - increase E-book font size\n"
	"[number] < or > - set E-book font size\n"
	"B - outline the page boxes: all, then TrimBox, CropBox, BleedBox, ArtBox, MediaBox\n"
	"X - the boxes of the characters and figures: the page and the boxes, the boxes only, none\n"
	"K - while they are shown: the body of the characters, their ink bounds, both\n"
	"V - while they are shown: show or hide the boxes of the paths\n"
	"P - show the page at its actual size, as large as on paper\n"
	"d - two pages side by side, as in the open book; a click on the other page makes it the page that the rest works on\n"
	"M - while they are: the odd pages on the right (a book bound on the left), or on the left\n"
	"A - toggle anti-aliasing\n"
	"[number] A - set the anti-aliasing level\n"
	"I - toggle inverted color mode\n"
	"C - toggle tinted color mode\n"
	"E - toggle ICC color management\n"
	"e - toggle spot color emulation\n"
	"c - toggle document/user css\n"
	"\n"
	"f - fullscreen window\n"
	"w - shrink wrap window\n"
	"W - fit to width\n"
	"H - fit to height\n"
	"Z - fit to page\n"
	"z - reset zoom\n"
	"[number] z - set zoom resolution in DPI\n"
	"plus - zoom in\n"
	"minus - zoom out\n"
	"[ - rotate counter-clockwise\n"
	"] - rotate clockwise\n"
	"arrow keys - scroll in small increments\n"
	"h, j, k, l - scroll in small increments\n"
	"\n"
	"b - smart move backward\n"
	"space - smart move forward\n"
	"comma or page up - go backward\n"
	"period or page down - go forward\n"
	"g - go to first page\n"
	"G - go to last page\n"
	"[number] g - go to page number\n"
	"[number] b, space, comma, period - that many times\n"
	"\n"
	"m - save current location in history\n"
	"t - go backward in history\n"
	"T - go forward in history\n"
	"Alt+left, Alt+right - the same as t and T\n"
	"[number] m - save current location in numbered bookmark\n"
	"[number] t - go to numbered bookmark\n"
	"\n"
	"/ - search for text forward\n"
	"? - search for text backward\n"
	"n - repeat search\n"
	"N - repeat search in reverse direction\n"
	"Esc - back to the window alone: clear the search, deselect the annotation, close the panels on the right and the page boxes\n"
	"\n"
	"In a text field:\n"
	"arrow keys, Home, End - move the caret; with Shift, select\n"
	"Control+left, Control+right - move by a word\n"
	"Control+A, Control+E - to the start, to the end\n"
	"Control+W - delete the word before the caret\n"
	"Control+U - delete everything\n"
	"Control+C, Control+X, Control+V - copy, cut, paste\n"
	"Return - accept; Esc - cancel\n"
	"On macOS the input method takes the keys first, so that Japanese can be typed."
	;

static void help_dialog(void)
{
	static int scroll;
	ui_dialog_begin(ui.gridsize*20, ui.gridsize*40);
	ui_layout(T, X, W, ui.padsize, ui.padsize);
	ui_label("SmokeProof %s (a fork of MuPDF %s)", SMOKEPROOF_VERSION, FZ_VERSION);
	ui_spacer();
	ui_layout(B, NONE, S, ui.padsize, ui.padsize);
	if (ui_button("Okay") || ui.key == KEY_ENTER || ui.key == KEY_ESCAPE)
		ui.dialog = NULL;
	ui_spacer();
	ui_layout(ALL, BOTH, CENTER, ui.padsize, ui.padsize);
	ui_label_with_scrollbar((char *)ui_tr(help_dialog_text), 0, 0, &scroll, NULL);
	ui_dialog_end();
}

static fz_buffer *format_info_text();

static void info_dialog(void)
{
	static int scroll;
	fz_buffer *info_text;

	ui_dialog_begin(ui.gridsize*20, ui.gridsize*20);
	ui_layout(B, NONE, S, ui.padsize, ui.padsize);
	if (ui_button("Okay") || ui.key == KEY_ENTER || ui.key == KEY_ESCAPE)
		ui.dialog = NULL;
	ui_spacer();
	ui_layout(ALL, BOTH, CENTER, ui.padsize, ui.padsize);

	info_text = format_info_text();
	ui_label_with_scrollbar((char*)fz_string_from_buffer(ctx, info_text), 0, 0, &scroll, NULL);
	fz_drop_buffer(ctx, info_text);

	ui_dialog_end();
}

static char error_message[256];
static void error_dialog(void)
{
	ui_dialog_begin(ui.gridsize*20, (ui.gridsize+ui.padsize*2)*4);
	ui_layout(T, NONE, NW, ui.padsize, ui.padsize);
	ui_label("%C %s", 0x1f4a3, error_message); /* BOMB */
	ui_layout(B, NONE, S, ui.padsize, ui.padsize);
	if (ui_button("Quit") || ui.key == KEY_ENTER || ui.key == KEY_ESCAPE || ui.key == 'q')
		glutLeaveMainLoop();
	ui_dialog_end();
}
void ui_show_error_dialog(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	fz_vsnprintf(error_message, sizeof error_message, ui_tr(fmt), ap);
	va_end(ap);
	ui.dialog = error_dialog;
}

static char warning_message[256];
static void warning_dialog(void)
{
	ui_dialog_begin(ui.gridsize*20, (ui.gridsize+ui.padsize*2)*4);
	ui_layout(T, NONE, NW, ui.padsize, ui.padsize);
	ui_label("%C %s", 0x26a0, warning_message); /* WARNING SIGN */
	ui_layout(B, NONE, S, ui.padsize, ui.padsize);
	if (ui_button("Okay") || ui.key == KEY_ENTER || ui.key == KEY_ESCAPE)
		ui.dialog = NULL;
	ui_dialog_end();
}
void ui_show_warning_dialog(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	fz_vsnprintf(warning_message, sizeof warning_message, ui_tr(fmt), ap);
	va_end(ap);
	ui.dialog = warning_dialog;
}

static void quit_dialog(void)
{
	ui_dialog_begin(ui.gridsize*20, (ui.gridsize+ui.padsize*2)*3);
	ui_layout(T, NONE, NW, ui.padsize, ui.padsize);
	ui_label("%C The document has unsaved changes. Are you sure you want to quit?", 0x26a0); /* WARNING SIGN */
	ui_layout(B, X, S, ui.padsize, ui.padsize);
	ui_panel_begin(0, ui.gridsize, 0, 0, 0);
	{
		ui_layout(R, NONE, S, 0, 0);
		if (ui_button("Save"))
			do_save_pdf_file();
		ui_spacer();
		if (ui_button("Discard") || ui.key == 'q')
			glutLeaveMainLoop();
		ui_layout(L, NONE, S, 0, 0);
		if (ui_button("Cancel") || ui.key == KEY_ESCAPE)
			ui.dialog = NULL;
	}
	ui_panel_end();
	ui_dialog_end();
}

static void quit(void)
{
	if (pdf && pdf_has_unsaved_changes(ctx, pdf))
		ui.dialog = quit_dialog;
	else
		glutLeaveMainLoop();
}

static void reload_dialog(void)
{
	ui_dialog_begin(ui.gridsize*20, (ui.gridsize+ui.padsize*2)*3);
	ui_layout(T, NONE, NW, ui.padsize, ui.padsize);
	ui_label("%C The document has unsaved changes. Are you sure you want to reload?", 0x26a0); /* WARNING SIGN */
	ui_layout(B, X, S, ui.padsize, ui.padsize);
	ui_panel_begin(0, ui.gridsize, 0, 0, 0);
	{
		ui_layout(R, NONE, S, 0, 0);
		if (ui_button("Save"))
			do_save_pdf_file();
		ui_spacer();
		if (ui_button("Reload") || ui.key == 'q')
		{
			ui.dialog = NULL;
			reload_document();
		}
		ui_layout(L, NONE, S, 0, 0);
		if (ui_button("Cancel") || ui.key == KEY_ESCAPE)
			ui.dialog = NULL;
	}
	ui_panel_end();
	ui_dialog_end();
}

void reload(void)
{
	if (pdf && pdf_has_unsaved_changes(ctx, pdf))
		ui.dialog = reload_dialog;
	else
		reload_document();
}

void trace_action(const char *fmt, ...)
{
	va_list args;
	if (trace_file)
	{
		va_start(args, fmt);
		fz_write_vprintf(ctx, trace_file, fmt, args);
		fz_flush_output(ctx, trace_file);
		va_end(args);
		va_start(args, fmt);
		fz_write_vprintf(ctx, fz_stdout(ctx), fmt, args);
		fz_flush_output(ctx, fz_stdout(ctx));
		va_end(args);
	}
}

void trace_page_update(void)
{
	trace_action("page.update();\n");
}

void trace_save_snapshot(void)
{
	static int trace_idx = 1;
	trace_action("page.toPixmap(Matrix.identity, ColorSpace.DeviceRGB).saveAsPNG(\"trace-%03d.png\");\n", trace_idx++);
}

static int document_shown_as_dirty = 0;
static int file_changed; /* the file has been written again since it was read */

void update_title(void)
{
	char buf[256];
	const char *title = "SmokeProof";
	char *extra = "";
	size_t n;

	int nc = fz_count_chapters(ctx, doc);

	title = fz_basename(filename);

	document_shown_as_dirty = pdf && pdf_has_unsaved_changes(ctx, pdf);
	if (document_shown_as_dirty)
		extra = "*";

	n = strlen(title);
	if (n > 50)
	{
		/* SmokeProof: the last 50 bytes of the name, from the start of a
		 * character: cut in the middle of one (a Japanese character is
		 * three bytes), the title is not UTF-8, and GLUT on macOS ends
		 * the program with "out of memory" over it. */
		const char *tail = title + n - 50;
		while ((*tail & 0xC0) == 0x80)
			tail++;
		if (nc == 1)
			sprintf(buf, "...%s%s - %d/%d - SmokeProof", tail, extra, currentpage.page + 1, fz_count_pages(ctx, doc));
		else
			sprintf(buf, "...%s%s - %d/%d - %d/%d - SmokeProof", tail, extra,
				currentpage.chapter + 1, nc,
				currentpage.page + 1, fz_count_chapter_pages(ctx, doc, currentpage.chapter));
	}
	else
	{
		if (nc == 1)
			sprintf(buf, "%s%s - %d/%d - SmokeProof", title, extra, currentpage.page + 1, fz_count_pages(ctx, doc));
		else

			sprintf(buf, "%s%s - %d/%d - %d/%d - SmokeProof", title, extra,
				currentpage.chapter + 1, nc,
				currentpage.page + 1, fz_count_chapter_pages(ctx, doc, currentpage.chapter));
	}
	if (actualsize)
	{
		n = strlen(buf);
		fz_snprintf(buf + n, sizeof buf - n, ui_tr(" - actual size (%g ppi)"), roundf(actual_ppi * 10) / 10);
	}
	/* SmokeProof: the pages of the spread, from left to right. */
	if (spread)
	{
		int here = fz_page_number_from_location(ctx, doc, currentpage);
		int k = spread_partner(here, fz_count_pages(ctx, doc));
		n = strlen(buf);
		if (k < 0)
			fz_snprintf(buf + n, sizeof buf - n, ui_tr(" - spread: %d"), here + 1);
		else if (spread_on_right(here))
			fz_snprintf(buf + n, sizeof buf - n, ui_tr(" - spread: %d | %d"), k + 1, here + 1);
		else
			fz_snprintf(buf + n, sizeof buf - n, ui_tr(" - spread: %d | %d"), here + 1, k + 1);
	}
	/* SmokeProof: first in the title, where it is seen. */
	if (file_changed)
	{
		char full[400];
		fz_snprintf(full, sizeof full, "%s%s", ui_tr("Written again (key r reads it) - "), buf);
		glutSetWindowTitle(full);
		glutSetIconTitle(full);
		return;
	}
	glutSetWindowTitle(buf);
	glutSetIconTitle(buf);
}

void transform_page(void)
{
	draw_page_ctm = fz_transform_page(page_bounds, currentzoom, currentrotate);
	draw_page_bounds = fz_transform_rect(page_bounds, draw_page_ctm);
}

static void clear_selected_annot(void)
{
	/* clear all editor selections */
	if (ui.selected_annot && pdf_annot_type(ctx, ui.selected_annot) == PDF_ANNOT_WIDGET)
		pdf_annot_event_blur(ctx, ui.selected_annot);
	ui_select_annot(NULL);
}

static void inspect_clear(void);
static void inspect_reset_document(void);

/* SmokeProof: SMOKEPROOF_TIME_DEBUG=1 says on standard error how long the
 * steps of opening, reloading and drawing take, and what every frame is
 * drawn with. */
static int time_debug = -1;
static int time_debugging(void)
{
	if (time_debug < 0)
		time_debug = getenv("SMOKEPROOF_TIME_DEBUG") != NULL;
	return time_debug;
}

static int page_t[5];

void load_page(void)
{
	fz_irect area;

	/* What was inspected belongs to the page being replaced. */
	inspect_clear();
	frames_valid = 0;

	clear_selected_annot();

	if (trace_file)
		trace_action("page = doc.loadPage(%d);\n", fz_page_number_from_location(ctx, doc, currentpage));

	fz_drop_stext_page(ctx, page_text);
	page_text = NULL;
	fz_drop_separations(ctx, seps);
	seps = NULL;
	fz_drop_link(ctx, links);
	links = NULL;
	fz_drop_page(ctx, fzpage);
	fzpage = NULL;

	page_t[0] = glutGet(GLUT_ELAPSED_TIME);
	fzpage = fz_load_chapter_page(ctx, doc, currentpage.chapter, currentpage.page);
	if (pdf)
		page = (pdf_page*)fzpage;
	page_t[1] = glutGet(GLUT_ELAPSED_TIME);

	if (trace_file)
	{
		pdf_annot *w;
		int i, s;

		for (i = 0, s = 0, w = pdf_first_widget(ctx, page); w != NULL; i++, w = pdf_next_widget(ctx, w))
			if (pdf_widget_type(ctx, w) == PDF_WIDGET_TYPE_SIGNATURE)
			{
				int is_signed;

				s++;
				trace_action("widget = page.getWidgets()[%d];\n", i);
				trace_action("widgetstr = 'Signature %d on page %d';\n",
					s, fz_page_number_from_location(ctx, doc, currentpage));

				is_signed = pdf_widget_is_signed(ctx, w);
				trace_action("tmp = widget.isSigned();\n");
				trace_action("if (tmp != %d)\n", is_signed);
				trace_action("  throw new RegressionError(widgetstr, 'is signed:', tmp|0, 'expected:', %d);\n", is_signed);

				if (is_signed)
				{
					int valid_until, is_readonly;
					char *cert_error, *digest_error;
					pdf_pkcs7_distinguished_name *dn;
					pdf_pkcs7_verifier *verifier;
					char *signatory = NULL;
					char buf[500];

					valid_until = pdf_validate_signature_widget(ctx, w);
					is_readonly = pdf_widget_is_readonly(ctx, w);
					verifier = pkcs7_openssl_new_verifier(ctx);
					cert_error = pdf_signature_error_description(pdf_check_widget_certificate(ctx, verifier, w));
					digest_error = pdf_signature_error_description(pdf_check_widget_digest(ctx, verifier, w));
					dn = pdf_signature_get_widget_signatory(ctx, verifier, w);
					if (dn)
					{
						char *str = pdf_signature_format_distinguished_name(ctx, dn);
						fz_strlcpy(buf, str, sizeof buf);
						fz_free(ctx, str);
						pdf_signature_drop_distinguished_name(ctx, dn);
					}
					else
					{
						fz_strlcpy(buf, "Signature information missing.", sizeof buf);
					}
					signatory = &buf[0];
					pdf_drop_verifier(ctx, verifier);

					trace_action("tmp = widget.validateSignature();\n");
					trace_action("if (tmp != %d)\n", valid_until);
					trace_action("  throw new RegressionError(widgetstr, 'valid until:', tmp, 'expected:', %d);\n", valid_until);
					trace_action("tmp = widget.isReadOnly();\n");
					trace_action("if (tmp != %d)\n", is_readonly);
					trace_action("  throw new RegressionError(widgetstr, 'is read-only:', tmp, 'expected:', %d);\n", is_readonly);
					trace_action("tmp = widget.checkCertificate();\n");
					trace_action("if (tmp != '%s')\n", cert_error);
					trace_action("  throw new RegressionError(widgetstr, 'certificate error:', tmp, 'expected:', %d);\n", cert_error);
					trace_action("tmp = widget.checkDigest();\n");
					trace_action("if (tmp != %q)\n", digest_error);
					trace_action("  throw new RegressionError(widgetstr, 'digest error:', tmp, 'expected:', %q);\n", digest_error);
					trace_action("tmp = widget.getSignatory();\n");
					trace_action("if (tmp != '%s')\n", signatory);
					trace_action("  throw new RegressionError(widgetstr, 'signatory:', '[', tmp, ']', 'expected:', '[', %q, ']');\n", signatory);
				}
			}
	}

	page_t[2] = glutGet(GLUT_ELAPSED_TIME);
	links = fz_load_links(ctx, fzpage);
	page_t[3] = glutGet(GLUT_ELAPSED_TIME);
	page_text = fz_new_stext_page_from_page(ctx, fzpage, NULL);
	page_t[4] = glutGet(GLUT_ELAPSED_TIME);
	if (time_debugging())
		fprintf(stderr, "time: page: load %d ms, links %d ms, text %d ms\n", page_t[1] - page_t[0], page_t[3] - page_t[2], page_t[4] - page_t[3]);

	if (currenticc)
		fz_enable_icc(ctx);
	else
		fz_disable_icc(ctx);

	if (currentseparations)
	{
		seps = fz_page_separations(ctx, fzpage);
		if (seps)
		{
			int i, n = fz_count_separations(ctx, seps);
			for (i = 0; i < n; i++)
				fz_set_separation_behavior(ctx, seps, i, FZ_SEPARATION_COMPOSITE);
		}
		else if (fz_page_uses_overprint(ctx, fzpage))
			seps = fz_new_separations(ctx, 0);
		else if (fz_document_output_intent(ctx, doc))
			seps = fz_new_separations(ctx, 0);
	}

	/* compute bounds here for initial window size */
	page_bounds = fz_bound_page_box(ctx, fzpage, currentbox);
	transform_page();

	area = fz_irect_from_rect(draw_page_bounds);
	page_tex.w = area.x1 - area.x0;
	page_tex.h = area.y1 - area.y0;

	load_other_page();

	page_contents_changed = 1;

	if (time_debugging())
		fprintf(stderr, "time: page: separations and bounds %d ms\n", glutGet(GLUT_ELAPSED_TIME) - page_t[4]);
}

static void render_page(void)
{
	fz_irect bbox;
	fz_pixmap *pix;
	fz_device *dev;
	int t0 = glutGet(GLUT_ELAPSED_TIME), t1, t2;
	int was_changed = page_contents_changed;

	page_bounds = fz_bound_page_box(ctx, fzpage, currentbox);
	transform_page();

	fz_set_aa_level(ctx, currentaa);

	if (page_contents_changed)
	{
		fz_drop_pixmap(ctx, page_contents);
		page_contents = NULL;

		bbox = fz_round_rect(fz_transform_rect(fz_bound_page_box(ctx, fzpage, currentbox), draw_page_ctm));
		page_contents = fz_new_pixmap_with_bbox(ctx, profile, bbox, seps, 0);
		fz_clear_pixmap(ctx, page_contents);

		dev = fz_new_draw_device(ctx, draw_page_ctm, page_contents);

		fz_try(ctx)
		{
			fz_run_page_contents(ctx, fzpage, dev, fz_identity, NULL);
			fz_close_device(ctx, dev);
		}
		fz_always(ctx)
			fz_drop_device(ctx, dev);
		fz_catch(ctx)
			fz_rethrow(ctx);
	}

	t1 = glutGet(GLUT_ELAPSED_TIME);

	/* SmokeProof: a page of a PDF that has no annotation and no form field,
	 * shown as it is, needs no copy of its picture to draw them on: the
	 * picture of the contents is what the screen gets. (With separations
	 * the copy is also what turns them into the colors of the screen.) */
	if (pdf && !seps && !currentinvert && !currenttint &&
		!pdf_first_annot(ctx, page) && !pdf_first_widget(ctx, page))
	{
		t2 = glutGet(GLUT_ELAPSED_TIME);
		ui_texture_from_pixmap(&page_tex, page_contents);
		if (time_debugging())
			fprintf(stderr, "time: render: contents %d ms%s, no annotations, texture %d ms (%d x %d)\n",
				t1 - t0, was_changed ? "" : " (kept)", glutGet(GLUT_ELAPSED_TIME) - t2, page_contents->w, page_contents->h);
		FZ_LOG_DUMP_STORE(ctx, "Store state after page render:\n");
		return;
	}

	pix = fz_clone_pixmap_area_with_different_seps(ctx, page_contents, NULL, profile, NULL, fz_default_color_params, NULL);
	{
		dev = fz_new_draw_device(ctx, draw_page_ctm, pix);
		fz_try(ctx)
		{
			fz_run_page_annots(ctx, fzpage, dev, fz_identity, NULL);
			fz_run_page_widgets(ctx, fzpage, dev, fz_identity, NULL);
			fz_close_device(ctx, dev);
		}
		fz_always(ctx)
			fz_drop_device(ctx, dev);
		fz_catch(ctx)
			fz_rethrow(ctx);
	}

	if (currentinvert)
	{
		fz_invert_pixmap_luminance(ctx, pix);
		fz_gamma_pixmap(ctx, pix, 1 / 1.4f);
	}
	if (currenttint)
	{
		fz_tint_pixmap(ctx, pix, tint_black, tint_white);
	}

	t2 = glutGet(GLUT_ELAPSED_TIME);
	ui_texture_from_pixmap(&page_tex, pix);

	if (time_debugging())
		fprintf(stderr, "time: render: contents %d ms%s, annotations %d ms, texture %d ms (%d x %d)\n",
			t1 - t0, was_changed ? "" : " (kept)", t2 - t1, glutGet(GLUT_ELAPSED_TIME) - t2, pix->w, pix->h);

	fz_drop_pixmap(ctx, pix);

	FZ_LOG_DUMP_STORE(ctx, "Store state after page render:\n");
}

/* SmokeProof: the picture of a page that is not the page shown, drawn as
 * the page shown is: the same box, zoom, rotation and colors. */
static void draw_page_picture(fz_document *d, fz_page *p, struct texture *tex)
{
	fz_separations *s = NULL;
	fz_pixmap *contents = NULL, *pix = NULL;
	fz_device *dev = NULL;
	fz_rect bounds;
	fz_matrix ctm;

	fz_var(s);
	fz_var(contents);
	fz_var(pix);
	fz_var(dev);

	fz_try(ctx)
	{
		if (currentseparations)
		{
			s = fz_page_separations(ctx, p);
			if (s)
			{
				int i, k = fz_count_separations(ctx, s);
				for (i = 0; i < k; i++)
					fz_set_separation_behavior(ctx, s, i, FZ_SEPARATION_COMPOSITE);
			}
			else if (fz_page_uses_overprint(ctx, p))
				s = fz_new_separations(ctx, 0);
			else if (fz_document_output_intent(ctx, d))
				s = fz_new_separations(ctx, 0);
		}

		bounds = fz_bound_page_box(ctx, p, currentbox);
		ctm = fz_transform_page(bounds, currentzoom, currentrotate);
		fz_set_aa_level(ctx, currentaa);

		contents = fz_new_pixmap_with_bbox(ctx, profile, fz_round_rect(fz_transform_rect(bounds, ctm)), s, 0);
		fz_clear_pixmap(ctx, contents);
		dev = fz_new_draw_device(ctx, ctm, contents);
		fz_run_page_contents(ctx, p, dev, fz_identity, NULL);
		fz_close_device(ctx, dev);
		fz_drop_device(ctx, dev);
		dev = NULL;

		pix = fz_clone_pixmap_area_with_different_seps(ctx, contents, NULL, profile, NULL, fz_default_color_params, NULL);
		dev = fz_new_draw_device(ctx, ctm, pix);
		fz_run_page_annots(ctx, p, dev, fz_identity, NULL);
		fz_run_page_widgets(ctx, p, dev, fz_identity, NULL);
		fz_close_device(ctx, dev);

		if (currentinvert)
		{
			fz_invert_pixmap_luminance(ctx, pix);
			fz_gamma_pixmap(ctx, pix, 1 / 1.4f);
		}
		if (currenttint)
			fz_tint_pixmap(ctx, pix, tint_black, tint_white);

		ui_texture_from_pixmap(tex, pix);
	}
	fz_always(ctx)
	{
		fz_drop_device(ctx, dev);
		fz_drop_pixmap(ctx, pix);
		fz_drop_pixmap(ctx, contents);
		fz_drop_separations(ctx, s);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static int drawn_as_now(const struct drawn_as *d, int n)
{
	return d->page == n &&
		d->zoom == currentzoom &&
		d->rotate == currentrotate &&
		d->invert == currentinvert &&
		d->tint == currenttint &&
		d->icc == currenticc &&
		d->separations == currentseparations &&
		d->aa == currentaa &&
		d->box == (int)currentbox;
}

static void drawn_as_set(struct drawn_as *d, int n)
{
	d->page = n;
	d->zoom = currentzoom;
	d->rotate = currentrotate;
	d->invert = currentinvert;
	d->tint = currenttint;
	d->icc = currenticc;
	d->separations = currentseparations;
	d->aa = currentaa;
	d->box = currentbox;
}

/* The page that shares the spread with page n (both from 0), or -1. */
static int spread_partner(int n, int count)
{
	if (n <= 0)
		return -1;
	if (n & 1) /* an even page: the odd page after it */
		return n + 1 < count ? n + 1 : -1;
	return n - 1;
}

static int spread_on_right(int n)
{
	int odd = !(n & 1);
	return odd != spread_odd_left;
}

static void load_other_page(void)
{
	fz_drop_page(ctx, other_page);
	other_page = NULL;
	other_number = -1;
	other_state = 0;
	other_before_state = 0;
	if ((!spread && !spread_shown) || !doc)
		return;
	fz_try(ctx)
	{
		int n = fz_page_number_from_location(ctx, doc, currentpage);
		int k = spread_partner(n, fz_count_pages(ctx, doc));
		if (k >= 0)
		{
			other_page = fz_load_page(ctx, doc, k);
			other_number = k;
		}
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		other_page = NULL;
		other_number = -1;
	}
}

/* Where the pages lie, in pixels from the corner of the two together. A
 * page that is alone keeps its side, with the room of a page like it
 * beside it: the first page of a book is not in the middle either. */
static void spread_geometry(struct spread_geom *g)
{
	int n;
	g->w = page_tex.w;
	g->h = page_tex.h;
	g->x = g->y = g->ox = g->oy = g->ow = g->oh = 0;
	if (!spread_shown || !doc || !fzpage)
		return;
	g->ow = page_tex.w;
	g->oh = page_tex.h;
	if (other_page)
	{
		fz_rect b = fz_bound_page_box(ctx, other_page, currentbox);
		fz_irect a = fz_irect_from_rect(fz_transform_rect(b, fz_transform_page(b, currentzoom, currentrotate)));
		g->ow = a.x1 - a.x0;
		g->oh = a.y1 - a.y0;
	}
	n = fz_page_number_from_location(ctx, doc, currentpage);
	g->w = page_tex.w + g->ow;
	g->h = fz_maxi(page_tex.h, g->oh);
	if (spread_on_right(n))
		g->x = g->ow;
	else
		g->ox = page_tex.w;
	g->y = (g->h - page_tex.h) / 2;
	g->oy = (g->h - g->oh) / 2;
}

static int view_w(void)
{
	struct spread_geom g;
	spread_geometry(&g);
	return g.w;
}

static int view_h(void)
{
	struct spread_geom g;
	spread_geometry(&g);
	return g.h;
}

/* The page before or after: of a spread, the nearest page of the one
 * before or after it. */
static fz_location step_page(fz_location loc, int dir)
{
	if (spread)
	{
		int count = fz_count_pages(ctx, doc);
		int n = fz_page_number_from_location(ctx, doc, loc);
		int k = spread_partner(n, count);
		int to;
		if (dir > 0)
			to = (k > n ? k : n) + 1;
		else
			to = (k >= 0 && k < n ? k : n) - 1;
		if (to < 0 || to >= count)
			return loc;
		return fz_location_from_page_number(ctx, doc, to);
	}
	return dir > 0 ? fz_next_page(ctx, doc, loc) : fz_previous_page(ctx, doc, loc);
}

/* SmokeProof: the page of the version opened first that has the number
 * of the page shown, drawn as the page shown is: the same box, zoom,
 * rotation and colors. */
static void render_before(void)
{
	fz_page *p = NULL;
	int n = fz_page_number_from_location(ctx, doc, currentpage);
	int t0 = glutGet(GLUT_ELAPSED_TIME);

	fz_var(p);

	before_state = -1;
	fz_try(ctx)
	{
		if (n < fz_count_pages(ctx, before_doc))
		{
			p = fz_load_page(ctx, before_doc, n);
			draw_page_picture(before_doc, p, &before_tex);
			before_state = 1;
		}
	}
	fz_always(ctx)
		fz_drop_page(ctx, p);
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		before_state = -1;
	}

	before_drawn.page = n;
	before_drawn.zoom = currentzoom;
	before_drawn.rotate = currentrotate;
	before_drawn.invert = currentinvert;
	before_drawn.tint = currenttint;
	before_drawn.icc = currenticc;
	before_drawn.separations = currentseparations;
	before_drawn.aa = currentaa;
	before_drawn.box = currentbox;

	if (time_debugging())
		fprintf(stderr, "time: the version opened first: page %d drawn in %d ms%s\n", n + 1,
			glutGet(GLUT_ELAPSED_TIME) - t0, before_state < 0 ? " (no such page)" : "");
}

/* Drawn once, and again only when what is shown has changed: going from one
 * version to the other and back is then a change of picture and no more. */
static void render_before_if_changed(void)
{
	if (!showbefore || !before_doc || !doc)
		return;
	if (before_state == 0 ||
		before_drawn.page != fz_page_number_from_location(ctx, doc, currentpage) ||
		before_drawn.zoom != currentzoom ||
		before_drawn.rotate != currentrotate ||
		before_drawn.invert != currentinvert ||
		before_drawn.tint != currenttint ||
		before_drawn.icc != currenticc ||
		before_drawn.separations != currentseparations ||
		before_drawn.aa != currentaa ||
		before_drawn.box != currentbox)
		render_before();
}

/* The page beside the page shown, of the version that is shown. */
static void render_other_if_changed(void)
{
	if ((!spread && !spread_shown) || other_number < 0 || !doc)
		return;
	if (showbefore && before_doc)
	{
		fz_page *p = NULL;
		if (other_before_state != 0 && drawn_as_now(&other_before_drawn, other_number))
			return;
		fz_var(p);
		other_before_state = -1;
		fz_try(ctx)
		{
			if (other_number < fz_count_pages(ctx, before_doc))
			{
				p = fz_load_page(ctx, before_doc, other_number);
				draw_page_picture(before_doc, p, &other_before_tex);
				other_before_state = 1;
			}
		}
		fz_always(ctx)
			fz_drop_page(ctx, p);
		fz_catch(ctx)
			fz_report_error(ctx);
		drawn_as_set(&other_before_drawn, other_number);
	}
	else if (other_page)
	{
		if (other_state != 0 && drawn_as_now(&other_drawn, other_number))
			return;
		other_state = -1;
		fz_try(ctx)
		{
			draw_page_picture(doc, other_page, &other_tex);
			other_state = 1;
		}
		fz_catch(ctx)
			fz_report_error(ctx);
		drawn_as_set(&other_drawn, other_number);
	}
}

void render_page_if_changed(void)
{
	if (pdf)
	{
		if (pdf_update_page(ctx, page))
		{
			trace_page_update();
			page_annots_changed = 1;
		}
	}

	if (oldpage.chapter != currentpage.chapter ||
		oldpage.page != currentpage.page ||
		oldzoom != currentzoom ||
		oldrotate != currentrotate ||
		oldinvert != currentinvert ||
		oldtint != currenttint ||
		oldicc != currenticc ||
		oldseparations != currentseparations ||
		oldaa != currentaa ||
		oldbox != currentbox)
	{
		page_contents_changed = 1;
	}

	if (page_contents_changed || page_annots_changed)
	{
		render_page();
		oldpage = currentpage;
		oldzoom = currentzoom;
		oldrotate = currentrotate;
		oldinvert = currentinvert;
		oldtint = currenttint;
		oldicc = currenticc;
		oldseparations = currentseparations;
		oldaa = currentaa;
		oldbox = currentbox;
		page_contents_changed = 0;
		page_annots_changed = 0;
	}
}

static struct mark save_mark()
{
	struct mark mark;
	mark.loc = currentpage;
	mark.scroll = fz_transform_point_xy(scroll_x, scroll_y, view_page_inv_ctm);
	return mark;
}

static void restore_mark(struct mark mark)
{
	currentpage = mark.loc;
	mark.scroll = fz_transform_point(mark.scroll, draw_page_ctm);
	scroll_x = mark.scroll.x;
	scroll_y = mark.scroll.y;
}

static int eqloc(fz_location a, fz_location b)
{
	return a.chapter == b.chapter && a.page == b.page;
}

int search_has_results(void)
{
	return !search_active && eqloc(search_hit_page, currentpage) && search_hit_count > 0;
}

static int is_first_page(fz_location loc)
{
	return (loc.chapter == 0 && loc.page == 0);
}

static int is_last_page(fz_location loc)
{
	fz_location last = fz_last_page(ctx, doc);
	return (loc.chapter == last.chapter && loc.page == last.page);
}

/* SmokeProof: a search goes round. After the last page it goes on from the
 * first one (before the first page, from the last one), and stops at the
 * page that it started from when nothing is found on the way. */
static fz_location search_origin = {-1, -1};
/* While it searches the viewer says nothing: a search is over in a moment,
 * and a line that comes and goes over the page at every key n flickers.
 * Only a search that takes long says where it is (after a second), and one
 * that went all the way round and found nothing says so, until the next key. */
static int search_since = 0; /* when the search started (ms) */
static int search_none = 0; /* the last search found nothing */

static fz_location search_step(fz_location loc)
{
	if (search_dir > 0)
		return is_last_page(loc) ? fz_make_location(0, 0) : fz_next_page(ctx, doc, loc);
	return is_first_page(loc) ? fz_last_page(ctx, doc) : fz_previous_page(ctx, doc, loc);
}

static void push_history(void)
{
	if (history_count > 0 && eqloc(history[history_count-1].loc, currentpage))
		return;
	if (history_count + 1 >= (int)nelem(history))
	{
		memmove(history, history + 1, sizeof *history * (nelem(history) - 1));
		history[history_count] = save_mark();
	}
	else
	{
		history[history_count++] = save_mark();
	}
}

static void push_future(void)
{
	if (future_count + 1 >= (int)nelem(future))
	{
		memmove(future, future + 1, sizeof *future * (nelem(future) - 1));
		future[future_count] = save_mark();
	}
	else
	{
		future[future_count++] = save_mark();
	}
}

static void clear_future(void)
{
	future_count = 0;
}

static void jump_to_location(fz_location loc)
{
	clear_future();
	push_history();
	currentpage = fz_clamp_location(ctx, doc, loc);
	push_history();
}

static void jump_to_location_xy(fz_location loc, float x, float y)
{
	fz_point p = fz_transform_point_xy(x, y, draw_page_ctm);
	clear_future();
	push_history();
	currentpage = fz_clamp_location(ctx, doc, loc);
	scroll_x = p.x;
	scroll_y = p.y;
	push_history();
}

static void jump_to_page(int newpage)
{
	clear_future();
	push_history();
	currentpage = fz_location_from_page_number(ctx, doc, newpage);
	currentpage = fz_clamp_location(ctx, doc, currentpage);
	push_history();
}

static void jump_to_page_xy(int newpage, float x, float y)
{
	fz_point p = fz_transform_point_xy(x, y, draw_page_ctm);
	clear_future();
	push_history();
	currentpage = fz_location_from_page_number(ctx, doc, newpage);
	currentpage = fz_clamp_location(ctx, doc, currentpage);
	scroll_x = p.x;
	scroll_y = p.y;
	push_history();
}

static void pop_history(void)
{
	fz_location here = currentpage;
	push_future();
	while (history_count > 0 && eqloc(currentpage, here))
		restore_mark(history[--history_count]);
}

static void pop_future(void)
{
	fz_location here = currentpage;
	push_history();
	while (future_count > 0 && eqloc(currentpage, here))
		restore_mark(future[--future_count]);
	push_history();
}

static void relayout(void)
{
	if (layout_em < 6) layout_em = 6;
	if (layout_em > 36) layout_em = 36;
	if (fz_is_document_reflowable(ctx, doc))
	{
		fz_bookmark mark = fz_make_bookmark(ctx, doc, currentpage);

		fz_style_document(ctx, doc, layout_use_css & 1, (layout_use_css & 2) ? layout_css_data : NULL);
		fz_layout_document(ctx, doc, layout_w, layout_h, layout_em);

		currentpage = fz_lookup_bookmark(ctx, doc, mark);
		history_count = 0;
		future_count = 0;

		load_page();
		update_title();
	}
}

static int count_outline(fz_outline *node, int end)
{
	int is_selected, n, p, np;
	int count = 0;

	if (!node)
		return 0;
	np = fz_page_number_from_location(ctx, doc, node->page);

	do
	{
		p = np;
		count += 1;
		n = end;
		if (node->next && (np = fz_page_number_from_location(ctx, doc, node->next->page)) >= 0)
			n = fz_page_number_from_location(ctx, doc, node->next->page);
		is_selected = 0;
		if (fz_count_chapters(ctx, doc) == 1)
			is_selected = (p>=0) && (currentpage.page == p || (currentpage.page > p && currentpage.page < n));
		if (node->down && (node->is_open || is_selected))
			count += count_outline(node->down, end);
		node = node->next;
	}
	while (node);

	return count;
}

static void do_outline_imp(struct list *list, int end, fz_outline *node, int depth)
{
	int is_selected, is_open, was_open, n, np;

	if (!node)
		return;

	np = fz_page_number_from_location(ctx, doc, node->page);

	do
	{
		int p = np;
		n = end;
		if (node->next && (np = fz_page_number_from_location(ctx, doc, node->next->page)) >= 0)
			n = np;

		is_open = was_open = node->is_open;
		is_selected = 0;
		if (fz_count_chapters(ctx, doc) == 1)
			is_selected = (p>=0) && (currentpage.page == p || (currentpage.page > p && currentpage.page < n));
		if (ui_tree_item(list, node, node->title, is_selected, depth, !!node->down, &is_open))
		{
			node->is_open = is_open;
			if (p < 0)
			{
				currentpage = fz_resolve_link(ctx, doc, node->uri, &node->x, &node->y);
				jump_to_location_xy(currentpage, node->x, node->y);
			}
			else
			{
				jump_to_page_xy(p, node->x, node->y);
			}
		}
		node->is_open = is_open;

		if (node->down && (was_open || is_selected))
			do_outline_imp(list, n, node->down, depth + 1);
		node = node->next;
	}
	while (node);
}

static void do_outline(fz_outline *node)
{
	static struct list list;
	ui_layout(L, BOTH, NW, 0, 0);
	ui_tree_begin(&list, count_outline(node, 65535), outline_w, 0, 1);
	do_outline_imp(&list, 65535, node, 0);
	ui_tree_end(&list);
}

static void do_undo(void)
{
	static struct list list;
	int count = 0;
	int pos;
	int i;
	int desired = -1;

	if (pdf)
		pos = pdf_undoredo_state(ctx, pdf, &count);
	else
		pos = 0;
	ui_layout(L, BOTH, NW, 0, 0);
	ui_panel_begin(outline_w, 0, ui.padsize*2, ui.padsize*2, 1);
	ui_layout(T, X, NW, ui.padsize, ui.padsize);
	ui_label("Undo history:");

	ui_layout(B, X, NW, ui.padsize, ui.padsize);
	if (ui_button_aux("Redo", pos == count))
		desired = pos+1;
	if (ui_button_aux("Undo", pos == 0))
		desired = pos-1;

	ui_layout(ALL, BOTH, NW, ui.padsize, ui.padsize);
	ui_list_begin(&list, count+1, 0, ui.lineheight * 4 + 4);

	for (i = 0; i < count+1; i++)
	{
		const char *op;

		if (i == 0)
			op = ui_tr("Original Document");
		else
			op = pdf_undoredo_step(ctx, pdf, i-1);
		if (ui_list_item(&list, (void *)(intptr_t)(i+1), op, i <= pos))
		{
			desired = i;
		}
	}

	ui_list_end(&list);

	if (desired != -1 && desired != pos)
	{
		clear_selected_annot();
		page_contents_changed = 1;
		while (pos > desired)
		{
			trace_action("doc.undo();\n");
			pdf_undo(ctx, pdf);
			pos--;
		}
		while (pos < desired)
		{
			trace_action("doc.redo();\n");
			pdf_redo(ctx, pdf);
			pos++;
		}
		load_page();
	}

	ui_panel_end();
}

static void do_layers(void)
{
	int n, i, k, configs;

	ui_layout(L, BOTH, NW, 0, 0);
	ui_panel_begin(outline_w, 0, ui.padsize*2, ui.padsize*2, 1);
	ui_layout(T, X, NW, ui.padsize, ui.padsize);

	if (pdf)
	{
		configs = pdf_count_layer_configs(ctx, pdf);

		if (ui_popup("LayerConfigPopup", "Config...", 1, configs))
		{
			for (k = 0; k < configs; ++k)
			{
				const char *name = pdf_layer_config_name(ctx, pdf, k);
				if (ui_popup_item(name))
				{
					pdf_select_layer_config(ctx, pdf, k);
					page_contents_changed = 1;
				}
			}
			ui_popup_end();
		}
		ui_layout(T, X, NW, ui.padsize*2, ui.padsize);
	}

	ui_label("Layers:");
	ui_layout(T, X, NW, ui.padsize*2, ui.padsize);

	if (pdf)
	{
		n = pdf_count_layer_config_ui(ctx, pdf);
		for (i = 0; i < n; ++i)
		{
			pdf_layer_config_ui info;
			pdf_layer_config_ui_info(ctx, pdf, i, &info);

			ui_panel_begin(0, ui.lineheight, 0, 0, 0);
			{
				ui_layout(L, Y, NW, 0, 0);
				ui_pack((1 + info.depth) * ui.lineheight / 2, 0);

				if (info.type == PDF_LAYER_UI_LABEL)
				{
					ui_label(info.text);
				}
				else if (ui_checkbox_aux(info.text, &info.selected, !!info.locked))
				{
					if (info.selected)
						pdf_select_layer_config_ui(ctx, pdf, i);
					else
						pdf_deselect_layer_config_ui(ctx, pdf, i);
					page_contents_changed = 1;
				}
			}
			ui_panel_end();
		}
		if (n == 0)
			ui_label("None");
	}
	else
	{
		ui_label("None");
	}

	ui_panel_end();
}

static void do_links(fz_link *link)
{
	fz_rect bounds;
	fz_irect area;
	float link_x, link_y;

	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_BLEND);

	tooltip = NULL;

	while (link)
	{
		bounds = link->rect;
		bounds = fz_transform_rect(link->rect, view_page_ctm);
		area = fz_irect_from_rect(bounds);

		if (ui_mouse_inside(area))
		{
			if (!tooltip)
				tooltip = link->uri;
			ui.hot = link;
			if (!ui.active && ui.down)
				ui.active = link;
		}

		if (ui.hot == link || showlinks)
		{
			if (ui.active == link && ui.hot == link)
				glColor4f(0, 0, 1, 0.4f);
			else if (ui.hot == link)
				glColor4f(0, 0, 1, 0.2f);
			else
				glColor4f(0, 0, 1, 0.1f);
			glRectf(area.x0, area.y0, area.x1, area.y1);
		}

		if (ui.active == link && !ui.down)
		{
			if (ui.hot == link)
			{
				if (fz_is_external_link(ctx, link->uri))
					open_browser(link->uri);
				else
				{
					fz_location loc = fz_resolve_link(ctx, doc, link->uri, &link_x, &link_y);
					jump_to_location_xy(loc, link_x, link_y);
				}
			}
		}

		link = link->next;
	}

	glDisable(GL_BLEND);
}

static void do_page_selection(void)
{
	static fz_point pt = { 0, 0 };
	static fz_quad hits[1000];
	fz_rect rect;
	int i, n;

	if (ui_mouse_inside(view_page_area))
	{
		ui.hot = &pt;
		if (!ui.active && ui.right)
		{
			ui.active = &pt;
			pt.x = ui.x;
			pt.y = ui.y;
		}
	}

	if (ui.active == &pt)
	{
		fz_point page_a = { pt.x, pt.y };
		fz_point page_b = { ui.x, ui.y };

		page_a = fz_transform_point(page_a, view_page_inv_ctm);
		page_b = fz_transform_point(page_b, view_page_inv_ctm);

		if (ui.mod == GLUT_ACTIVE_CTRL)
			fz_snap_selection(ctx, page_text, &page_a, &page_b, FZ_SELECT_WORDS);
		else if (ui.mod == GLUT_ACTIVE_CTRL + GLUT_ACTIVE_SHIFT)
			fz_snap_selection(ctx, page_text, &page_a, &page_b, FZ_SELECT_LINES);

		if (ui.mod == GLUT_ACTIVE_SHIFT)
		{
			rect = fz_make_rect(
					fz_min(page_a.x, page_b.x),
					fz_min(page_a.y, page_b.y),
					fz_max(page_a.x, page_b.x),
					fz_max(page_a.y, page_b.y));
			n = 1;
			hits[0] = fz_quad_from_rect(rect);
		}
		else
		{
			n = fz_highlight_selection(ctx, page_text, page_a, page_b, hits, nelem(hits));
		}

		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		glEnable(GL_BLEND);
		glColor4f(0.0f, 0.1f, 0.4f, 0.3f);

		glBegin(GL_QUADS);
		for (i = 0; i < n; ++i)
		{
			fz_quad thit = fz_transform_quad(hits[i], view_page_ctm);
			glVertex2f(thit.ul.x, thit.ul.y);
			glVertex2f(thit.ur.x, thit.ur.y);
			glVertex2f(thit.lr.x, thit.lr.y);
			glVertex2f(thit.ll.x, thit.ll.y);
		}
		glEnd();

		glDisable(GL_BLEND);

		if (!ui.right)
		{
			char *s;
#ifdef _WIN32
			if (ui.mod == GLUT_ACTIVE_SHIFT)
				s = fz_copy_rectangle(ctx, page_text, rect, 1);
			else
				s = fz_copy_selection(ctx, page_text, page_a, page_b, 1);
#else
			if (ui.mod == GLUT_ACTIVE_SHIFT)
				s = fz_copy_rectangle(ctx, page_text, rect, 0);
			else
				s = fz_copy_selection(ctx, page_text, page_a, page_b, 0);
#endif
			ui_set_clipboard(s);
			fz_free(ctx, s);
		}
	}
}

static void do_search_hits(void)
{
	int i;

	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_BLEND);

	glColor4f(1, 0, 0, 0.4f);
	glBegin(GL_QUADS);
	for (i = 0; i < search_hit_count; ++i)
	{
		fz_quad thit = fz_transform_quad(search_hit_quads[i], view_page_ctm);
		glVertex2f(thit.ul.x, thit.ul.y);
		glVertex2f(thit.ur.x, thit.ur.y);
		glVertex2f(thit.lr.x, thit.lr.y);
		glVertex2f(thit.ll.x, thit.ll.y);
	}

	glEnd();
	glDisable(GL_BLEND);
}

/* SmokeProof: the window to go back to from fullscreen. At file scope, so that
 * what changes the size of the window while it is fullscreen (the panel of
 * the page boxes) can change this instead. */
static int win_x = 0, win_y = 0;
static int win_w = 100, win_h = 100;

static void toggle_fullscreen(void)
{
	if (!isfullscreen)
	{
		win_w = ui_glut_get(GLUT_WINDOW_WIDTH);
		win_h = ui_glut_get(GLUT_WINDOW_HEIGHT);
		win_x = ui_glut_get(GLUT_WINDOW_X);
		win_y = ui_glut_get(GLUT_WINDOW_Y);
		glutFullScreen();
		isfullscreen = 1;
	}
	else
	{
		ui_position_window(win_x, win_y);
		ui_reshape_window(win_w, win_h);
		isfullscreen = 0;
	}
}

static int inspect_grown; /* defined with the panels, below */
static int panel_grown_h;

static void shrinkwrap(void)
{
	int w = view_w();
	int h = view_h();
	if (showoutline || showundo || showlayers)
		w += outline_w + 4;
	/* SmokeProof: what the window grew by for the panel on the right,
	 * when it did: a whole number of points, and the height too. */
	if (inspect_grown > 0 && (showannotate || showinspect || showprefs))
		w += inspect_grown;
	else if (showannotate)
		w += annotate_w;
	else if (showinspect)
		w += inspect_w;
	else if (showprefs)
		w += prefs_w;
	h += panel_grown_h;
#if FZ_ENABLE_JS
	if (showconsole)
		h += console_h;
#endif
	boxes_grown = showboxes ? boxes_w : 0;
	w += boxes_grown;
	compare_grown = showcompare ? compare_w : 0;
	w += compare_grown;
	frames_grown = showframes ? frames_w : 0;
	w += frames_grown;
	if (screen_w > 0 && w > screen_w)
		w = screen_w;
	if (screen_h > 0 && h > screen_h)
		h = screen_h;
	if (isfullscreen)
		toggle_fullscreen();
	ui_reshape_window(w, h);
}

static struct input input_password;
static void password_dialog(void)
{
	int is;
	ui_dialog_begin(ui.gridsize*16, (ui.gridsize+ui.padsize*2)*3);
	{
		ui_layout(T, X, NW, ui.padsize, ui.padsize);
		ui_label("Password:");
		is = ui_input(&input_password, 200, 1);

		ui_layout(B, X, NW, ui.padsize, ui.padsize);
		ui_panel_begin(0, ui.gridsize, 0, 0, 0);
		{
			ui_layout(R, NONE, S, 0, 0);
			if (ui_button("Cancel") || (!ui.focus && ui.key == KEY_ESCAPE))
				glutLeaveMainLoop();
			ui_spacer();
			if (ui_button("Okay") || is == UI_INPUT_ACCEPT)
			{
				password = input_password.text;
				ui.dialog = NULL;
				reload_document();
				shrinkwrap();
			}
		}
		ui_panel_end();
	}
	ui_dialog_end();
}

/* Parse "chapter:page" from anchor. "chapter:" is also accepted,
 * meaning first page. Return 1 if parsing succeeded, 0 if failed.
 */
static int
parse_location(const char *anc, fz_location *loc)
{
	const char *s, *p;

	if (anc == NULL)
		return 0;

	s = anc;
	while (*s >= '0' && *s <= '9')
		s++;
	loc->chapter = fz_atoi(anc)-1;
	if (*s == 0)
	{
		*loc = fz_location_from_page_number(ctx, doc, loc->chapter);
		return 1;
	}
	if (*s != ':')
		return 0;
	p = ++s;
	while (*s >= '0' && *s <= '9')
		s++;
	if (s == p)
		loc->page = 0;
	else
		loc->page = fz_atoi(p)-1;

	return 1;
}

static void
reload_or_start_journalling(void)
{
	char journal[PATH_MAX];

	fz_strlcpy(journal, filename, sizeof(journal));
	fz_strlcat(journal, ".journal", sizeof(journal));

	fz_try(ctx)
	{
		/* Probe with fz_file_exists to avoid 'can't find' errors. */
		if (fz_file_exists(ctx, journal))
			pdf_load_journal(ctx, pdf, journal);
	}
	fz_catch(ctx)
	{
		/* Ignore any failures here. */
	}
	trace_action("doc.enableJournal();\n");
	pdf_enable_journal(ctx, pdf);
}

static void alert_box(const char *fmt, const char *str)
{
#ifdef _WIN32
	MessageBoxA(NULL, str, "SmokeProof Alert", MB_ICONERROR);
#else
	fprintf(stderr, "SmokeProof Alert: %s\n", str);
#endif
}


static void event_cb(fz_context *callback_ctx, pdf_document *callback_doc, pdf_doc_event *evt, void *data)
{
	switch (evt->type)
	{
	case PDF_DOCUMENT_EVENT_ALERT:
		{
			pdf_alert_event *alert = pdf_access_alert_event(callback_ctx, evt);
			alert_box("%s", alert->message);
		}
		break;

	default:
		fz_throw(callback_ctx, FZ_ERROR_UNSUPPORTED, "event not yet implemented");
		break;
	}
}

/* The outline of the document, read when it is needed. */
static int outline_loaded = 0;

static void need_outline(void)
{
	if (outline_loaded || !doc)
		return;
	outline_loaded = 1;
	fz_drop_outline(ctx, outline);
	outline = NULL;
	fz_try(ctx)
		outline = fz_load_outline(ctx, doc);
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		outline = NULL;
	}
}

/*
	SmokeProof: the copy of the file as it was opened, for the old version.
	It is named after this process, so that a copy left behind by a viewer
	that did not quit in the ordinary way is known and removed by the next.
*/

#define FIRST_PREFIX "opened-first-"

static void first_copy_remove(void)
{
	if (first_path[0])
	{
#ifdef _WIN32
		fz_remove_utf8(first_path);
#else
		remove(first_path);
#endif
		first_path[0] = 0;
	}
}

#ifndef _WIN32
static void first_copy_sweep(const char *path)
{
	char dirname[PATH_MAX];
	char old[PATH_MAX];
	DIR *dir;
	struct dirent *ent;

	fz_dirname(dirname, path, sizeof dirname);
	dir = opendir(dirname);
	if (!dir)
		return;
	while ((ent = readdir(dir)) != NULL)
	{
		long pid;
		if (!strncmp(ent->d_name, FIRST_PREFIX, strlen(FIRST_PREFIX)))
			pid = atol(ent->d_name + strlen(FIRST_PREFIX));
		else if (!strncmp(ent->d_name, "opened-now-", 11))
			pid = atol(ent->d_name + 11); /* left by a viewer that was killed while opening */
		else
			continue;
		if (pid <= 0 || pid == (long)getpid())
			continue;
		if (kill((pid_t)pid, 0) == 0 || errno != ESRCH)
			continue; /* that viewer is still running */
		fz_snprintf(old, sizeof old, "%s/%s", dirname, ent->d_name);
		remove(old);
	}
	closedir(dir);
}
#endif

static int64_t file_size_of(const char *path)
{
#ifdef _WIN32
	struct _stat64 st;
	wchar_t *w = fz_wchar_from_utf8(path);
	int e = w ? _wstat64(w, &st) : -1;
	free(w);
	return e ? -1 : (int64_t)st.st_size;
#else
	struct stat st;
	return stat(path, &st) ? -1 : (int64_t)st.st_size;
#endif
}

/* A copy of the file among the cached files: a clone where there can be one. */
static int copy_file_as(const char *to, int *cloned)
{
	int ok = 0;
	*cloned = 0;
#ifdef __APPLE__
	/* A clone shares the blocks of the file until one of the two is written. */
	if (clonefile(filename, to, 0) == 0)
		ok = *cloned = 1;
#endif
	if (!ok)
	{
		fz_buffer *bytes = NULL;
		fz_var(bytes);
		fz_try(ctx)
		{
			bytes = fz_read_file(ctx, filename);
			fz_save_buffer(ctx, bytes, to);
			ok = 1;
		}
		fz_always(ctx)
			fz_drop_buffer(ctx, bytes);
		fz_catch(ctx)
			fz_report_error(ctx);
	}
	return ok;
}

static void first_copy_make(void)
{
	char name[64];
	const char *ext;
	int ok = 0, cloned = 0;

	if (first_path[0])
		return;
	ext = strrchr(filename, '.');
	if (!ext || strlen(ext) > 12 || strchr(ext, '/') || strchr(ext, '\\'))
		ext = "";
#ifdef _WIN32
	fz_snprintf(name, sizeof name, FIRST_PREFIX "%d%s", (int)_getpid(), ext);
#else
	fz_snprintf(name, sizeof name, FIRST_PREFIX "%d%s", (int)getpid(), ext);
#endif
	{
		/* Beside the accelerators, under its own name. */
		char accel[PATH_MAX], dirname[PATH_MAX], any[] = "x";
		if (!convert_to_accel_path(accel, any, sizeof accel, 1))
			return;
		fz_dirname(dirname, accel, sizeof dirname);
		fz_snprintf(first_path, sizeof first_path, "%s/%s", dirname, name);
	}
#ifndef _WIN32
	first_copy_sweep(first_path);
	remove(first_path);
#endif
	first_size = file_size_of(filename);
	first_mtime = fz_stat_mtime(filename);
	ok = copy_file_as(first_path, &cloned);
	if (!ok)
	{
		fz_warn(ctx, "cannot keep a copy of the file as it is opened: no old version to compare with");
		first_copy_remove();
	}
	if (time_debugging())
		fprintf(stderr, "time: the copy of the file as opened: %s%s\n", ok ? first_path : "none", cloned ? " (a clone)" : "");
}

/* SmokeProof: the document reads a copy of the file, not the file.
 *
 * The library reads a PDF file as it goes: the objects of a page are read
 * from the file when the page is first shown. A file that is written again
 * in its place (a typesetter does that at every run) is then read at the
 * places that the old file had its objects at: a page comes out white, or
 * as a page of the new file, or the viewer says that there is no such page,
 * until the file is read again (key r). So what is opened is a copy made
 * at that moment: when the viewer starts, the copy of the file as it was
 * opened (first_copy_make), and at a reload a copy that is taken off the
 * disk as soon as it is open, and is gone when the document is closed.
 * What was being read stays readable for as long as the reader likes, and
 * key r shows the new file. Saving writes to the file itself as before.
 * For PDF files only (other kinds are read whole, or want the files
 * beside them), and not on Windows, where an open file cannot be removed. */
#define NOW_PREFIX "opened-now-"

static int is_pdf_file(const char *path)
{
#ifdef _WIN32
	return 0;
#else
	unsigned char head[1024];
	size_t n, i;
	FILE *f;
	struct stat st;

	if (stat(path, &st) || !S_ISREG(st.st_mode))
		return 0;
	f = fopen(path, "rb");
	if (!f)
		return 0;
	n = fread(head, 1, sizeof head, f);
	fclose(f);
	for (i = 0; i + 5 <= n; ++i)
		if (!memcmp(head + i, "%PDF-", 5))
			return 1;
	return 0;
#endif
}

static int now_copy_make(char *path, size_t size)
{
	static int serial = 0;
	char accel[PATH_MAX], dirname[PATH_MAX], any[] = "x";
	int cloned = 0;

	path[0] = 0;
#ifndef _WIN32
	if (!convert_to_accel_path(accel, any, sizeof accel, 1))
		return 0;
	fz_dirname(dirname, accel, sizeof dirname);
	fz_snprintf(path, size, "%s/" NOW_PREFIX "%d-%d.pdf", dirname, (int)getpid(), ++serial);
	remove(path);
	if (!copy_file_as(path, &cloned))
	{
		remove(path);
		path[0] = 0;
	}
	if (time_debugging())
		fprintf(stderr, "time: the copy of the file that is read: %s%s\n", path[0] ? path : "none", cloned ? " (a clone)" : "");
#endif
	return path[0] != 0;
}

/* SmokeProof: the viewer says when the file has been written again.
 *
 * What is shown is the copy that was read, so nothing on the page tells
 * that there is a newer file. The system is asked to tell the viewer when
 * the file is written, removed or replaced (ui_mac_watch_file: no timer
 * looks at the file), and then its size and the time it was written are
 * compared with what they were when it was read. When they differ, the
 * title of the window says so, and its bar turns blue with white letters
 * (ui_mac_title_alert), until the file is read again (key r). Where the
 * system is not asked (not macOS), nothing is said. */
struct file_state { int64_t size, sec, nsec; };
static struct file_state file_read = { -1, 0, 0 };
static int file_changed = 0;

static int file_state_of(const char *path, struct file_state *fs)
{
#ifdef _WIN32
	fs->size = file_size_of(path);
	fs->sec = fz_stat_mtime(path);
	fs->nsec = 0;
	return fs->size >= 0;
#else
	struct stat st;
	if (stat(path, &st))
		return 0;
	fs->size = (int64_t)st.st_size;
	fs->sec = (int64_t)st.st_mtime;
#ifdef __APPLE__
	fs->nsec = (int64_t)st.st_mtimespec.tv_nsec;
#else
	fs->nsec = 0;
#endif
	return 1;
#endif
}

/* Called when the system says that something happened to the file. */
static void on_file_written(void)
{
	struct file_state now;
	if (!doc || file_changed || file_read.size < 0 || !file_state_of(filename, &now))
		return;
	if (now.size == file_read.size && now.sec == file_read.sec && now.nsec == file_read.nsec)
		return;
	file_changed = 1;
	update_title();
	ui_mac_title_alert(1);
	if (time_debugging())
		fprintf(stderr, "time: the file has been written again\n");
	glutPostRedisplay();
}

/* Has the file changed since it was opened? */
static int first_differs(void)
{
	fz_stream *a = NULL, *b = NULL;
	unsigned char *abuf = NULL, *bbuf = NULL;
	enum { CHUNK = 1 << 16 };
	int differs = 0;

	if (!first_path[0])
		return 0;
	if (file_size_of(filename) != first_size)
		return 1;
	if (fz_stat_mtime(filename) == first_mtime)
		return 0;

	fz_var(a);
	fz_var(b);
	fz_var(abuf);
	fz_var(bbuf);
	fz_try(ctx)
	{
		abuf = fz_malloc(ctx, CHUNK);
		bbuf = fz_malloc(ctx, CHUNK);
		a = fz_open_file(ctx, filename);
		b = fz_open_file(ctx, first_path);
		for (;;)
		{
			size_t na = fz_read(ctx, a, abuf, CHUNK);
			size_t nb = fz_read(ctx, b, bbuf, CHUNK);
			if (na != nb || memcmp(abuf, bbuf, na))
			{
				differs = 1;
				break;
			}
			if (na == 0)
				break;
		}
	}
	fz_always(ctx)
	{
		fz_drop_stream(ctx, a);
		fz_drop_stream(ctx, b);
		fz_free(ctx, abuf);
		fz_free(ctx, bbuf);
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		differs = 0;
	}
	if (!differs)
		first_mtime = fz_stat_mtime(filename); /* written again with the same contents */
	return differs;
}

/* The copy, opened as the old version. */
static void first_open(void)
{
	fz_document *old = NULL;
	int t0 = glutGet(GLUT_ELAPSED_TIME);

	if (before_doc || !first_path[0])
		return;
	fz_var(old);
	fz_try(ctx)
	{
		old = fz_open_document(ctx, first_path);
		if (fz_needs_password(ctx, old) && !fz_authenticate_password(ctx, old, password))
			fz_throw(ctx, FZ_ERROR_ARGUMENT, "the old version needs another password");
		fz_style_document(ctx, old, layout_use_css & 1, (layout_use_css & 2) ? layout_css_data : NULL);
		fz_layout_document(ctx, old, layout_w, layout_h, layout_em);
		before_doc = old;
		before_state = 0;
	}
	fz_catch(ctx)
	{
		fz_drop_document(ctx, old);
		fz_report_error(ctx);
		fz_warn(ctx, "cannot open the version that was opened first");
	}
	if (time_debugging())
		fprintf(stderr, "time: the version opened first: %s in %d ms\n", before_doc ? "opened" : "not opened", glutGet(GLUT_ELAPSED_TIME) - t0);
}

static int reloading = 0; /* load_document is reading the same file again */
static int open_t[7];
static int page_map_due = 0; /* when to make the table of the pages; 0: made, or none to make */
static void load_document(void)
{
	char accelpath[PATH_MAX];
	char *accel = NULL;
	time_t atime;
	time_t dtime;
	fz_location location;
	fz_archive *dir = NULL;
	const char *read_from;
	char now_path[PATH_MAX];
	int first_made = 0;
	struct file_state state = { -1, 0, 0 };

	fz_drop_outline(ctx, outline);
	outline = NULL;
	/* The tree and the search results belong to the document being replaced. */
	inspect_reset_document();

	fz_drop_document(ctx, doc);
	doc = NULL;

	if (!strncmp(filename, "file://", 7))
	{
		anchor = strchr(filename + 7, '#');
		if (anchor)
		{
			memmove(anchor + 1, anchor, strlen(anchor) + 1);
			*anchor = 0;
			anchor++;
		}
		memmove(filename, filename + 7, strlen(filename));
	}

	/* If there was an accelerator to load, what would it be called? */
	if (get_accelerator_filename(accelpath, sizeof(accelpath), 0))
	{
		/* Check whether that file exists, and isn't older than
		 * the document. */
		atime = fz_stat_mtime(accelpath);
		dtime = fz_stat_mtime(filename);
		if (atime == 0)
		{
			/* No accelerator */
		}
		else if (atime > dtime)
			accel = accelpath;
		else
		{
			/* Accelerator data is out of date */
#ifdef _WIN32
			fz_remove_utf8(accelpath);
#else
			remove(accelpath);
#endif
			accel = NULL; /* In case we have jumped up from below */
		}
	}

	if (external_access)
	{
		char dirname[PATH_MAX];
		fz_dirname(dirname, filename, sizeof dirname);
		dir = fz_open_directory(ctx, dirname);
		trace_action("doc = Document.openDocument(%q, undefined, new Archive(%q));\n", filename, dirname);
	}
	else
		trace_action("doc = Document.openDocument(%q);\n", filename);

	open_t[0] = glutGet(GLUT_ELAPSED_TIME);
	/* What is read is a copy of the file (see now_copy_make). */
	read_from = filename;
	now_path[0] = 0;
	file_state_of(filename, &state);
	if (is_pdf_file(filename))
	{
		if (!reloading && !first_path[0])
		{
			first_copy_make();
			if (first_path[0])
			{
				first_made = 1;
				read_from = first_path;
			}
		}
		if (read_from == filename && now_copy_make(now_path, sizeof now_path))
			read_from = now_path;
	}
	fz_try(ctx)
		doc = fz_open_accelerated_document_with_dir(ctx, read_from, accel, dir);
	fz_always(ctx)
	{
		/* Open, it needs its name no longer. */
		if (now_path[0])
			remove(now_path);
	}
	fz_catch(ctx)
	{
		if (first_made)
			first_copy_remove(); /* no old version of what could not be opened */
		fz_drop_archive(ctx, dir);
		fz_rethrow(ctx);
	}
	file_read = state;
	if (file_changed)
		ui_mac_title_alert(0);
	file_changed = 0;
	ui_mac_watch_file(filename, on_file_written);
	if (!reloading)
	{
		first_copy_make();
		ui_mac_note_document(filename);
	}
	open_t[1] = glutGet(GLUT_ELAPSED_TIME);
	fz_drop_archive(ctx, dir);
	pdf = pdf_specifics(ctx, doc);

	/* SmokeProof: the library finds a page by a table of all the pages,
	 * which it makes when the first page is asked for: every page object
	 * of the document is read for it, a tenth of a second and more in a
	 * book. So the first page waits for it at every start and at every
	 * reload of a file that has changed. Without the table a page is
	 * found by walking down the page tree, which is quick for one page.
	 * The document is opened without the table, and the table is made a
	 * moment later, when the page is on the screen (ui_idle_work). */
	page_map_due = 0;
	if (pdf)
	{
		pdf_set_page_tree_cache(ctx, pdf, 0);
		page_map_due = glutGet(GLUT_ELAPSED_TIME) + 300;
	}

	if (pdf && trace_file)
	{
		int needspass = pdf_needs_password(ctx, pdf);
		trace_action(
				"tmp = doc.needsPassword();\n"
				"if (tmp != %s)\n"
				"  throw new RegressionError('Document password needed:', tmp, 'expected:', %s);\n",
				needspass ? "true" : "false",
				needspass ? "true" : "false");
	}

	if (fz_needs_password(ctx, doc))
	{
		int result = fz_authenticate_password(ctx, doc, password);

		if (pdf && trace_file)
		{
			trace_action(
					"tmp = doc.authenticatePassword(%q);\n"
					"if (tmp != %s)\n"
					"  throw new RegressionError('Open document with password %q result: %s', 'expected:', '%s');\n",
					password,
					result ? "true" : "false",
					password,
					!result ? "pass" : "fail",
					result ? "pass" : "fail");
		}

		if (!result)
		{
			fz_drop_document(ctx, doc);
			doc = NULL;
			ui_input_init(&input_password, "");
			ui.focus = &input_password;
			ui.dialog = password_dialog;
			return;
		}
	}

	fz_style_document(ctx, doc, layout_use_css & 1, (layout_use_css & 2) ? layout_css_data : NULL);
	fz_layout_document(ctx, doc, layout_w, layout_h, layout_em);
	open_t[2] = glutGet(GLUT_ELAPSED_TIME);

	/* SmokeProof: the outline is read when it is first shown. Reading it
	 * finds the page of every entry, which takes long in a document with
	 * many of them, at every start and every reload. */
	outline_loaded = 0;
	if (showoutline)
		need_outline();

	open_t[3] = glutGet(GLUT_ELAPSED_TIME);
	if (!reloading)
		load_history();
	open_t[4] = glutGet(GLUT_ELAPSED_TIME);

	if (pdf)
	{
#if FZ_ENABLE_JS
		if (enable_js)
		{
			trace_action("doc.enableJS();\n");
			pdf_enable_js(ctx, pdf);
			pdf_js_set_console(ctx, pdf, &gl_js_console, NULL);
		}
#endif

		reload_or_start_journalling();

		if (trace_file)
		{
			int vsns = pdf_count_versions(ctx, pdf);
			trace_action(
				"tmp = doc.countVersions();\n"
				"if (tmp != %d)\n"
				"  throw new RegressionError('Document versions:', tmp, 'expected:', %d);\n",
				vsns, vsns);
			if (vsns > 1)
			{
				int valid = pdf_validate_change_history(ctx, pdf);
				trace_action("tmp = doc.validateChangeHistory();\n");
				trace_action("if (tmp != %d)\n", valid);
				trace_action("  throw new RegressionError('History validation:', tmp, 'expected:', %d);\n", valid);
			}
		}
	}

	if (anchor)
	{
		if (parse_location(anchor, &location))
			jump_to_location(location);
		else
		{
			location = fz_resolve_link(ctx, doc, anchor, NULL, NULL);
			if (location.page < 0)
				fz_warn(ctx, "cannot find location: %s", anchor);
			else
				jump_to_location(location);
		}
	}
	anchor = NULL;

	open_t[5] = glutGet(GLUT_ELAPSED_TIME);
	oldpage = currentpage = fz_clamp_location(ctx, doc, currentpage);
	open_t[6] = glutGet(GLUT_ELAPSED_TIME);

	if (pdf)
		pdf_set_doc_event_callback(ctx, pdf, event_cb, NULL, NULL);

	if (time_debugging())
		fprintf(stderr, "time: open: file %d ms%s, layout %d ms, outline %d ms, history %d ms, journal and the rest %d ms, count of pages %d ms\n",
			open_t[1] - open_t[0], accel ? " (with accelerator)" : "", open_t[2] - open_t[1], open_t[3] - open_t[2],
			open_t[4] - open_t[3], open_t[5] - open_t[4], open_t[6] - open_t[5]);
}

static void reflow_document(void)
{
	char buf[256];
	fz_document *new_doc;
	fz_stext_options opts;

	if (fz_is_document_reflowable(ctx, doc))
		return;

	fz_drop_outline(ctx, outline);
	outline = NULL;

	fz_parse_stext_options(ctx, &opts, reflow_options);

	new_doc = fz_open_reflowed_document(ctx, doc, &opts);
	fz_drop_document(ctx, doc);
	doc = new_doc;
	pdf = NULL;
	page = NULL;

	fz_layout_document(ctx, doc, layout_w, layout_h, layout_em);

	outline_loaded = 0;
	if (showoutline)
		need_outline();

	fz_strlcpy(buf, filename, sizeof buf);
	fz_snprintf(filename, sizeof filename, "%s.xhtml", buf);

	load_history();

	if (anchor)
		jump_to_page(fz_atoi(anchor) - 1);
	anchor = NULL;

	currentpage = fz_clamp_location(ctx, doc, currentpage);
}

static fz_page *old_page = NULL; /* of the document before the reload */
static pdf_page *old_pdf_page = NULL;

static void drop_old_page(void)
{
	if (old_page)
	{
		int t0 = glutGet(GLUT_ELAPSED_TIME);
		fz_page *p = old_page;
		old_page = NULL;
		fz_drop_page(ctx, p);
		if (time_debugging())
			fprintf(stderr, "time: the document before the reload let go: %d ms\n", glutGet(GLUT_ELAPSED_TIME) - t0);
	}
}

/* Called from the timer, twice a second: work that is better done while
 * nothing else is going on. */
void ui_idle_work(void)
{
	if (!page_map_due || glutGet(GLUT_ELAPSED_TIME) >= page_map_due)
		drop_old_page();
	if (pdf && page_map_due && glutGet(GLUT_ELAPSED_TIME) >= page_map_due)
	{
		int t0 = glutGet(GLUT_ELAPSED_TIME);
		page_map_due = 0;
		fz_try(ctx)
		{
			pdf_set_page_tree_cache(ctx, pdf, 1);
			pdf_lookup_page_obj(ctx, pdf, 0);
		}
		fz_catch(ctx)
			fz_report_error(ctx);
		if (time_debugging())
			fprintf(stderr, "time: table of the pages: %d ms\n", glutGet(GLUT_ELAPSED_TIME) - t0);
	}
}

void reload_document(void)
{
	int t1, t2, t3;
	int changed = 0;
	/* SmokeProof: the place in the document, the history and the marks are
	 * in memory and stay there: the history file is neither written nor
	 * read again (it is read and written whole, and may be large), and no
	 * accelerator is written for a file that has just been replaced. */
	/* The page of the document that is being replaced holds the last
	 * reference to it, and letting go of a large document takes a while:
	 * that waits until the new page is on the screen (ui_idle_work). */
	fz_drop_page(ctx, other_page);
	other_page = NULL;
	other_number = -1;
	/* What was found was found in the file as it was. */
	search_hit_page = fz_make_location(-1, -1);
	search_hit_count = 0;
	if (fzpage)
	{
		inspect_clear();
		clear_selected_annot();
		drop_old_page();
		old_page = fzpage;
		old_pdf_page = page;
		fzpage = NULL;
		page = NULL;
	}
	/* The copy of the file as it was opened becomes the old version when
	 * the file has changed for the first time, and then stays: later
	 * reloads change the present version only. */
	if (!before_doc && doc)
		changed = first_differs();

	t1 = glutGet(GLUT_ELAPSED_TIME);
	reloading = 1;
	fz_try(ctx)
		load_document();
	fz_always(ctx)
	{
		reloading = 0;
		if (changed && doc)
			first_open();
		if (!doc && old_page)
		{
			/* The file could not be opened (it may be half written):
			 * things are left as they were when that happened before. */
			fzpage = old_page;
			page = old_pdf_page;
			old_page = NULL;
		}
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
	t2 = glutGet(GLUT_ELAPSED_TIME);
	if (doc)
	{
		if (reflow_options)
			reflow_document();
		load_page();
		t3 = glutGet(GLUT_ELAPSED_TIME);
		update_title();
		if (time_debugging())
			fprintf(stderr, "time: title %d ms\n", glutGet(GLUT_ELAPSED_TIME) - t3);
	}
	t3 = glutGet(GLUT_ELAPSED_TIME);
	if (time_debugging())
		fprintf(stderr, "time: reload: open %d ms, page %d ms (page %d)\n", t2 - t1, t3 - t2, currentpage.page + 1);
}

static void win_now(int *x, int *y, int *w, int *h);
static void win_position(int x, int y);
static void win_reshape(int w, int h);
static void screen_span(int *x0, int *x1);

/* SmokeProof: the pages are laid out as they were until the window has the
 * size that was asked for: GLUT changes the window only when it next
 * handles the events, and until then the two pages would be drawn in the
 * window of one, or the one page in the middle of the window of two. */
static void spread_settle(int now)
{
	if (spread_wait && (now || ui.window_w != spread_wait_w || ui.window_h != spread_wait_h ||
		glutGet(GLUT_ELAPSED_TIME) - spread_wait_time >= 500))
	{
		spread_wait = 0;
		if (time_debugging())
			fprintf(stderr, "time: spread: the window changed after %d ms\n", glutGet(GLUT_ELAPSED_TIME) - spread_wait_time);
	}
	if (!spread_wait && spread_shown != spread)
	{
		spread_shown = spread;
		if (!spread)
			load_other_page(); /* lets go of it */
	}
}

/* SmokeProof: the spread. A window that was as large as the page becomes
 * as large as the two pages, and the other way round, and moves so that
 * the page shown stays where it is on the screen. */
static void toggle_spread(void)
{
	struct spread_geom was, then;
	int wrapped, wrapped_h, shown;
	int x, y, w, h, nx, nw, nh, x0, x1;

	spread_settle(1);
	spread_geometry(&was);
	/* On a screen of two pixels to the point the window is a whole number
	 * of points, which may be a pixel less than the page. */
	/* The width decides: a page taller than the screen leaves the window
	 * less tall than itself, and that window grows for the second page
	 * all the same. Its height then stays as it is. */
	wrapped = (abs(canvas_w - was.w) <= 3);
	wrapped_h = (abs(canvas_h - was.h) <= 3);

	if (time_debugging())
		fprintf(stderr, "time: spread: %s, canvas %d x %d, pages %d x %d, window %s\n", spread ? "off" : "on",
			canvas_w, canvas_h, was.w, was.h, wrapped ? "as wide as the pages" : "not as wide as the pages");

	spread = !spread;
	if (spread)
		load_other_page();
	update_title();

	if (!wrapped || isfullscreen)
	{
		spread_settle(1);
		return;
	}

	shown = spread_shown;
	spread_shown = spread;
	spread_geometry(&then);
	spread_shown = shown;

	win_now(&x, &y, &w, &h);
	/* From the size of the pages, not from the window as it is: that is
	 * a whole number of points, and what it lacks would add up. */
	nw = w - canvas_w + then.w;
	nh = wrapped_h ? h - canvas_h + then.h : h;
	nx = x + was.x - then.x;
	screen_span(&x0, &x1);
	if (x1 > x0)
	{
		if (nw > x1 - x0)
			nw = x1 - x0;
		if (nx + nw > x1)
			nx = x1 - nw;
		if (nx < x0)
			nx = x0;
	}
	if (screen_h > 0 && nh > screen_h)
		nh = screen_h;
	if (nw == w && nh == h)
	{
		spread_settle(1);
		return;
	}
	if (nx != x)
		win_position(nx, y);
	win_reshape(nw, nh);
	spread_wait = 1;
	spread_wait_w = ui.window_w;
	spread_wait_h = ui.window_h;
	spread_wait_time = glutGet(GLUT_ELAPSED_TIME);
	ui_window_change_soon();
}

static void toggle_outline(void)
{
	need_outline();
	if (outline)
	{
		showoutline = !showoutline;
		showundo = showlayers = 0;
		if (canvas_w == view_w() && canvas_h == view_h())
			shrinkwrap();
	}
}

static void toggle_undo(void)
{
	showundo = !showundo;
	showoutline = showlayers = 0;
	if (canvas_w == view_w() && canvas_h == view_h())
		shrinkwrap();
}

static void toggle_layers(void)
{
	showlayers = !showlayers;
	showoutline = showundo = 0;
	if (canvas_w == view_w() && canvas_h == view_h())
		shrinkwrap();
}

static void inspect_fit_window(void);
static void inspect_clear(void);

void toggle_annotate(int mode)
{
	if (pdf)
	{
		/* One panel at a time on the right. */
		if (showinspect)
		{
			showinspect = 0;
			inspect_clear();
		}
		showprefs = 0;
		if (showannotate != mode)
			showannotate = mode;
		else
			showannotate = ANNOTATE_MODE_NONE;
		/* SmokeProof: the panel does not cover the page; the window
		 * grows to the right by its width, as for the inspection
		 * panel, and shrinks back when it closes. */
		inspect_fit_window();
	}
}

/* The window alone again. */
static void close_annotate(void)
{
	if (showannotate)
	{
		showannotate = ANNOTATE_MODE_NONE;
		inspect_fit_window();
	}
}

/*
	SmokeProof: the inspection panel.

	With the panel open, a click on the page lists what is drawn at that
	point, topmost first; choosing an entry shows everything known about it
	and marks it on the page. The buttons show the print checks, the fonts
	and the page object of the current page instead.
*/

enum { INSPECT_MAX_HITS = 64 };

enum { INSPECT_ELEMENTS, INSPECT_CHECKS, INSPECT_FONTS, INSPECT_STRUCTURE, INSPECT_SEARCH };

static int inspect_mode = INSPECT_ELEMENTS;
static int inspect_goto = -1; /* a page to go to, chosen in the panel */
static int inspect_glyph_show = 0; /* the panel shows a glyph, not the details */

static void inspect_report(int which);

static smokeproof_item_list *inspect_list = NULL;
static fz_location inspect_loc = { -1, -1 };
static int inspect_hits[INSPECT_MAX_HITS];
static int inspect_nhits = 0;
static int inspect_sel = -1; /* index into the item list */
static char *inspect_text = NULL;
static int inspect_scroll = 0;
static fz_point inspect_point;
static int inspect_has_point = 0;

static void inspect_set_text(const char *text)
{
	fz_free(ctx, inspect_text);
	inspect_text = NULL;
	inspect_text = fz_strdup(ctx, text ? ui_tr(text) : "");
	inspect_scroll = 0;
	inspect_glyph_show = 0;
}

static void inspect_clear(void)
{
	smokeproof_drop_item_list(ctx, inspect_list);
	inspect_list = NULL;
	inspect_loc = fz_make_location(-1, -1);
	inspect_nhits = 0;
	inspect_sel = -1;
	inspect_has_point = 0;
}

/* The items of the current page, or NULL if it cannot be inspected. */
static smokeproof_item_list *inspect_items(void)
{
	if (!pdf || !page)
		return NULL;
	if (inspect_list && eqloc(inspect_loc, currentpage))
		return inspect_list;

	inspect_clear();
	fz_try(ctx)
	{
		inspect_list = smokeproof_inspect_page(ctx, page);
		inspect_loc = currentpage;
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		inspect_set_text("This page cannot be inspected.");
		return NULL;
	}

	/* A new page: the reports are about the page, so make them again. What
	 * the structure and search modes show is about the document, and stays. */
	if (inspect_mode == INSPECT_ELEMENTS)
		inspect_set_text("Click the page to see what is drawn there.");
	else if (inspect_mode == INSPECT_CHECKS)
		inspect_report(0);
	else if (inspect_mode == INSPECT_FONTS)
		inspect_report(1);
	return inspect_list;
}

/* The panel must not cover what the window shows: opening it makes the
 * window wider by the width of the panel, to the right, and closing it takes
 * that width away again. A window that would reach past the right edge of the
 * screen is moved to the left first, and moved back when the panel closes. */

static int inspect_grown = 0; /* how much wider the window is for the panel */
static int inspect_moved = 0; /* how far left the window was moved for it */

/* The panel must be seen down to its end too: a window that is not as tall
 * as what the panel holds grows downwards, and upwards when there is no room
 * left below. The page keeps the height it had: the canvas does not take the
 * height that was added. What does not fit the screen even so is reached by
 * scrolling the panel. */
static struct ui_scroll_panel right_panel;
static struct ui_scroll_panel boxes_panel; /* the panel of the page boxes */
static int panel_grown_h = 0; /* how much taller the window is for the panel */
static int panel_moved_y = 0; /* how far up the window was moved for it */
static int panel_needed = -1; /* the height the panel asked for when last fitted */
static int fit_pending = 0, fit_from_w, fit_from_h, fit_time;

static void fit_requested(void)
{
	fit_pending = 1;
	fit_from_w = ui.window_w;
	fit_from_h = ui.window_h;
	fit_time = glutGet(GLUT_ELAPSED_TIME);
}

/* GLUT changes the window when the events are next handled, not when it is
 * asked to. Two changes asked for at one key (Esc closing two panels) must
 * add up: the second starts from what the first asked for, not from the
 * window as it still is. */
static int req_x, req_y, req_w, req_h;

static int win_waiting(void)
{
	return fit_pending && ui.window_w == fit_from_w && ui.window_h == fit_from_h &&
		glutGet(GLUT_ELAPSED_TIME) - fit_time < 500;
}

static void win_now(int *x, int *y, int *w, int *h)
{
	if (!win_waiting())
	{
		fit_pending = 0;
		req_x = ui_glut_get(GLUT_WINDOW_X);
		req_y = ui_glut_get(GLUT_WINDOW_Y);
		req_w = ui_glut_get(GLUT_WINDOW_WIDTH);
		req_h = ui_glut_get(GLUT_WINDOW_HEIGHT);
	}
	*x = req_x;
	*y = req_y;
	*w = req_w;
	*h = req_h;
}

static void win_position(int x, int y)
{
	ui_position_window(x, y);
	req_x = x;
	req_y = y;
}

static void win_reshape(int w, int h)
{
	ui_reshape_window(w, h);
	req_w = w;
	req_h = h;
	fit_requested();
}

/* SmokeProof: the screen the window is on, from its left edge to its right
 * one. The window grows to the right for a panel and stays on this screen:
 * the width of the main screen says nothing about a window on another. */
static void screen_span(int *x0, int *x1)
{
	if (!ui_window_span_h(x0, x1))
	{
		*x0 = 0;
		*x1 = screen_w > 0 ? screen_w : 0;
	}
}

static void panel_fit_height(void)
{
	int unit = (int)ceilf(ui_pixels_per_point);
	int x, y, w, h, needed = 0, want, grow;
	int right = showinspect || showannotate || showprefs;

	if (!showboxes)
		boxes_panel.content_h = boxes_panel.scroll = 0;
	if (isfullscreen)
		return;
	/* Not before what is shown has been laid out once. */
	if ((right && right_panel.content_h <= 0) || (showboxes && boxes_panel.content_h <= 0))
		return;
	if (!right && !showboxes && panel_grown_h == 0)
		return;
	/* A size asked for and not there yet (the width, for the panel that
	 * has just opened) does not have to be waited for: win_now() says what
	 * was asked for, and the height is added to it, so that the window
	 * changes once and not twice. */

	/* The taller of the panels that are shown; none, no height added. */
	if (right)
		needed = right_panel.content_h + ui.padsize * 4;
	if (showboxes)
		needed = fz_maxi(needed, boxes_panel.content_h + ui.padsize * 4);
	/* Only what the panel needs moves the window: a window the user
	 * made taller or shorter is left as it is. */
	if (needed == panel_needed)
		return;
	panel_needed = needed;

	win_now(&x, &y, &w, &h);

	want = needed > 0 ? fz_maxi(0, needed - (h - panel_grown_h)) : 0;
	if (unit > 1)
		want = (want + unit - 1) / unit * unit;
	grow = want - panel_grown_h;
	if (grow > 0)
	{
		int above, below;
		ui_window_room_v(&above, &below);
		above = above / unit * unit;
		below = below / unit * unit;
		if (grow > below)
		{
			int move = fz_mini(grow - below, above);
			grow = below + move;
			if (move > 0)
			{
				panel_moved_y += move;
				win_position(x, y - move);
			}
		}
	}
	else if (grow < 0 && panel_moved_y > 0)
	{
		int back = fz_mini(panel_moved_y, -grow);
		panel_moved_y -= back;
		win_position(x, y + back);
	}
	if (grow != 0)
	{
		panel_grown_h += grow;
		win_reshape(w, h + grow);
	}
}

static void inspect_fit_window(void)
{
	int want = showinspect ? inspect_w : (showannotate ? annotate_w : (showprefs ? prefs_w : 0));
	int unit = (int)ceilf(ui_pixels_per_point);
	int x, y, w, h, full_x, full_w;

	/* The window is sized in points: a width that is not a whole number
	 * of them would leave the page a pixel short of room, and scrolled
	 * by that pixel when the panel closes. */
	if (unit > 1)
		want = (want + unit - 1) / unit * unit;

	if (isfullscreen)
	{
		/* There is no room to add: the panel takes its width from the
		 * page. What the window gained before stays as it is. */
		return;
	}
	if (want == inspect_grown)
		return;

	win_now(&x, &y, &w, &h);
	screen_span(&full_x, &full_w);
	full_w -= full_x;

	if (want > 0)
	{
		int grow = want - inspect_grown;
		int over;

		/* No wider than the screen. */
		if (full_w > 0 && w + grow > full_w)
			grow = fz_maxi(0, full_w - w);
		over = full_w > 0 ? x + w + grow - (full_x + full_w) : 0;
		if (over > 0)
		{
			int move = fz_mini(over, fz_maxi(0, x - full_x));
			inspect_moved += move;
			win_position(x - move, y);
		}
		inspect_grown += grow;
		win_reshape(w + grow, h);
		/* Another panel, of another height: measured afresh. */
		right_panel.content_h = 0;
		right_panel.scroll = 0;
		panel_needed = -1;
	}
	else
	{
		win_reshape(fz_maxi(w - inspect_grown, 100), fz_maxi(h - panel_grown_h, 100));
		if (inspect_moved > 0 || panel_moved_y > 0)
			win_position(x + inspect_moved, y + panel_moved_y);
		inspect_grown = inspect_moved = 0;
		panel_grown_h = panel_moved_y = 0;
		right_panel.content_h = 0;
		right_panel.scroll = 0;
		panel_needed = -1;
	}
}

static void close_inspect(void)
{
	if (showinspect)
	{
		showinspect = 0;
		inspect_clear();
		inspect_fit_window();
	}
}

static void toggle_inspect(void)
{
	if (!pdf)
		return;
	if (showinspect)
	{
		close_inspect();
		return;
	}
	/* The annotation panel gives way; the window keeps its own width. */
	showannotate = ANNOTATE_MODE_NONE;
	showprefs = 0;
	ui_select_annot(NULL);
	showinspect = 1;
	inspect_fit_window();
}

static void inspect_select(int index)
{
	smokeproof_item_list *list = inspect_items();
	fz_buffer *buf = NULL;

	fz_var(buf);

	if (!list || index < 0 || index >= list->len)
		return;
	inspect_sel = index;
	fz_try(ctx)
	{
		buf = fz_new_buffer(ctx, 512);
		fz_append_printf(ctx, buf, ui_tr("#%d of %d\n"), index, list->len);
		smokeproof_format_item_details(ctx, buf, &list->items[index]);
		inspect_set_text(fz_string_from_buffer(ctx, buf));
	}
	fz_always(ctx)
		fz_drop_buffer(ctx, buf);
	fz_catch(ctx)
		fz_report_error(ctx);
}

/* Show one of the reports about the page: 0 print checks, 1 fonts. */
static void inspect_report(int which)
{
	smokeproof_item_list *list = inspect_items();
	fz_buffer *buf = NULL;
	fz_output *out = NULL;

	fz_var(buf);
	fz_var(out);

	if (!list)
		return;
	inspect_sel = -1;
	fz_try(ctx)
	{
		buf = fz_new_buffer(ctx, 1024);
		out = fz_new_output_with_buffer(ctx, buf);
		if (which == 0)
		{
			int n = smokeproof_print_checks(ctx, out, page, list, 300);
			if (ui_language_is_japanese())
				fz_write_printf(ctx, out, "確認が必要な点：%d件（!の印）\n", n);
			else
				fz_write_printf(ctx, out, "%d finding%s to look at (marked with !)\n", n, n == 1 ? "" : "s");
		}
		else
			smokeproof_print_page_fonts(ctx, out, page, list);
		fz_close_output(ctx, out);
		inspect_set_text(fz_string_from_buffer(ctx, buf));
	}
	fz_always(ctx)
	{
		fz_drop_output(ctx, out);
		fz_drop_buffer(ctx, buf);
	}
	fz_catch(ctx)
		fz_report_error(ctx);
}

/* Clicks on the page, and the mark around the chosen element. */
static void do_inspect_canvas(fz_irect canvas_area)
{
	static int inspect_id;
	smokeproof_item_list *list = inspect_items();

	if (!list)
		return;

	if (inspect_mode == INSPECT_ELEMENTS && ui_mouse_inside(canvas_area) && ui_mouse_inside(view_page_area))
	{
		if (!ui.active && ui.down)
		{
			ui.active = &inspect_id;
			inspect_point = fz_transform_point_xy(ui.x, ui.y, view_page_inv_ctm);
			inspect_has_point = 1;
			inspect_nhits = smokeproof_hit_items(list, inspect_point, inspect_hits, INSPECT_MAX_HITS);
			if (inspect_nhits > 0)
				inspect_select(inspect_hits[0]);
			else
			{
				inspect_sel = -1;
				inspect_set_text("Nothing is drawn at this point.");
			}
		}
	}

	if (inspect_sel >= 0 && inspect_sel < list->len)
	{
		fz_rect r = fz_transform_rect(list->items[inspect_sel].bbox, view_page_ctm);
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		glEnable(GL_BLEND);
		glColor4f(0.25f, 0, 0, 0.25f);
		glRectf(r.x0, r.y0, r.x1, r.y1);
		glDisable(GL_BLEND);
		glColor4f(1, 0, 0, 1);
		glBegin(GL_LINE_LOOP);
		glVertex2f(r.x0 - 0.5f, r.y0 - 0.5f);
		glVertex2f(r.x1 + 0.5f, r.y0 - 0.5f);
		glVertex2f(r.x1 + 0.5f, r.y1 + 0.5f);
		glVertex2f(r.x0 - 0.5f, r.y1 + 0.5f);
		glEnd();
	}
}

/* The structure of the document, as a tree that opens node by node. */

struct inspect_node
{
	pdf_obj *obj; /* kept */
	char label[128];
	int depth;
	int open;
	int branch;
};

static struct inspect_node *inspect_nodes = NULL;
static int inspect_node_len = 0, inspect_node_cap = 0;
static int inspect_node_sel = -1;

static void inspect_make_label(char *label, size_t size, const char *key, pdf_obj *val)
{
	char value[80];
	pdf_obj *res = pdf_resolve_indirect(ctx, val);

	value[0] = 0;
	if (pdf_is_dict(ctx, res))
		fz_snprintf(value, sizeof value, "<< %d >>", pdf_dict_len(ctx, res));
	else if (pdf_is_array(ctx, res))
		fz_snprintf(value, sizeof value, "[ %d ]", pdf_array_len(ctx, res));
	else
	{
		/* pdf_sprint_obj gives a new string when the value does not fit. */
		size_t len;
		char *text = pdf_sprint_obj(ctx, value, sizeof value, &len, res, 1, 1);
		if (text != value)
		{
			fz_strlcpy(value, text, sizeof value);
			fz_free(ctx, text);
		}
	}

	if (pdf_is_indirect(ctx, val))
		fz_snprintf(label, size, "%s %d 0 R%s  %s", key, pdf_to_num(ctx, val), pdf_is_stream(ctx, val) ? " stream" : "", value);
	else
		fz_snprintf(label, size, "%s %s", key, value);
}

static void inspect_insert_node(int at, const char *key, pdf_obj *val, int depth)
{
	struct inspect_node *node;
	pdf_obj *res = pdf_resolve_indirect(ctx, val);

	if (inspect_node_len == inspect_node_cap)
	{
		int cap = inspect_node_cap ? inspect_node_cap * 2 : 64;
		inspect_nodes = fz_realloc_array(ctx, inspect_nodes, cap, struct inspect_node);
		inspect_node_cap = cap;
	}
	memmove(&inspect_nodes[at + 1], &inspect_nodes[at], (inspect_node_len - at) * sizeof *inspect_nodes);
	inspect_node_len++;

	node = &inspect_nodes[at];
	node->obj = pdf_keep_obj(ctx, val);
	node->depth = depth;
	node->open = 0;
	node->branch = (pdf_is_dict(ctx, res) && pdf_dict_len(ctx, res) > 0) || (pdf_is_array(ctx, res) && pdf_array_len(ctx, res) > 0);
	inspect_make_label(node->label, sizeof node->label, key, val);
}

/* Insert the children of obj at index at; returns how many. */
static int inspect_insert_children(int at, pdf_obj *obj, int depth)
{
	char key[64];
	int i, n = 0;

	obj = pdf_resolve_indirect(ctx, obj);
	if (pdf_is_dict(ctx, obj))
	{
		n = pdf_dict_len(ctx, obj);
		for (i = 0; i < n; i++)
		{
			fz_snprintf(key, sizeof key, "/%s", pdf_to_name(ctx, pdf_dict_get_key(ctx, obj, i)));
			inspect_insert_node(at + i, key, pdf_dict_get_val(ctx, obj, i), depth);
		}
	}
	else if (pdf_is_array(ctx, obj))
	{
		n = pdf_array_len(ctx, obj);
		for (i = 0; i < n; i++)
		{
			fz_snprintf(key, sizeof key, "[%d]", i);
			inspect_insert_node(at + i, key, pdf_array_get(ctx, obj, i), depth);
		}
	}
	return n;
}

static void inspect_close_node(int index)
{
	int depth = inspect_nodes[index].depth;
	int end = index + 1;
	int i;

	while (end < inspect_node_len && inspect_nodes[end].depth > depth)
		end++;
	for (i = index + 1; i < end; i++)
		pdf_drop_obj(ctx, inspect_nodes[i].obj);
	memmove(&inspect_nodes[index + 1], &inspect_nodes[end], (inspect_node_len - end) * sizeof *inspect_nodes);
	inspect_node_len -= end - index - 1;
	if (inspect_node_sel > index)
		inspect_node_sel = inspect_node_sel >= end ? inspect_node_sel - (end - index - 1) : index;
}

/* Everything known about one object: its value and, for a stream, what it
 * holds, from the beginning or from a little before the line given. */
static void inspect_show_object(pdf_obj *obj, int line)
{
	fz_buffer *buf = NULL;
	fz_buffer *stm = NULL;
	char *text = NULL;

	fz_var(buf);
	fz_var(stm);
	fz_var(text);

	fz_try(ctx)
	{
		pdf_obj *res = pdf_resolve_indirect(ctx, obj);
		size_t len;

		buf = fz_new_buffer(ctx, 1024);
		if (pdf_is_indirect(ctx, obj))
			fz_append_printf(ctx, buf, ui_tr("object %d\n"), pdf_to_num(ctx, obj));
		text = pdf_sprint_obj(ctx, NULL, 0, &len, res, 0, 1);
		fz_append_string(ctx, buf, text);
		fz_append_string(ctx, buf, "\n");

		if (pdf_is_stream(ctx, obj))
		{
			unsigned char *data;
			size_t n, i, start = 0, show, binary = 0;
			int first = 1;

			stm = pdf_load_stream(ctx, obj);
			n = fz_buffer_storage(ctx, stm, &data);

			/* Start three lines before the line asked for. */
			while (first + 3 < line && start < n)
			{
				unsigned char *eol = memchr(data + start, '\n', n - start);
				if (!eol)
					break;
				start = eol - data + 1;
				first++;
			}
			if (start >= n)
			{
				start = 0;
				first = 1;
			}

			show = n - start < 6000 ? n - start : 6000;
			for (i = 0; i < show; i++)
				if (data[start + i] >= 127 || (data[start + i] < 32 && data[start + i] != '\n' && data[start + i] != '\r' && data[start + i] != '\t'))
					binary++;
			if (binary * 20 > show)
				fz_append_printf(ctx, buf, ui_tr("\nstream: %d bytes when decoded, binary\n"), (int)n);
			else
			{
				if (first > 1)
					fz_append_printf(ctx, buf, ui_tr("\nstream: %d bytes when decoded; from line %d:\n"), (int)n, first);
				else
					fz_append_printf(ctx, buf, ui_tr(show < n ? "\nstream: %d bytes when decoded; the beginning:\n" : "\nstream: %d bytes when decoded:\n"), (int)n);
				for (i = 0; i < show; i++)
				{
					int c = data[start + i];
					if (line > 0 && (i == 0 || data[start + i - 1] == '\n'))
					{
						fz_append_string(ctx, buf, first == line ? "> " : "  ");
						first++;
					}
					fz_append_byte(ctx, buf, (c >= 127 || (c < 32 && c != '\n')) ? ' ' : c);
				}
				fz_append_string(ctx, buf, "\n");
			}
		}
		inspect_set_text(fz_string_from_buffer(ctx, buf));
	}
	fz_always(ctx)
	{
		fz_free(ctx, text);
		fz_drop_buffer(ctx, stm);
		fz_drop_buffer(ctx, buf);
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		inspect_set_text("This object cannot be shown.");
	}
}

/* The results of a search of the whole document. */

struct inspect_match
{
	int where, page, num, line;
	char label[200];
};

enum { INSPECT_MAX_MATCHES = 1000 };

static struct inspect_match *inspect_matches = NULL;
static int inspect_match_len = 0;
static int inspect_match_total = -1; /* -1 before the first search */
static int inspect_match_sel = -1;
static struct input inspect_search_input;
static int inspect_search_ready = 0;
static int inspect_search_nocase = 0;

static void inspect_add_match(fz_context *ctx_, void *arg, int where, int pageno, int num, int line, const char *excerpt)
{
	struct inspect_match *m;

	if (inspect_match_len == INSPECT_MAX_MATCHES)
		return;
	m = &inspect_matches[inspect_match_len++];
	m->where = where;
	m->page = pageno;
	m->num = num;
	m->line = line;
	if (where == SMOKEPROOF_IN_OBJECT)
		fz_snprintf(m->label, sizeof m->label, ui_tr("object %d: %s"), num, excerpt);
	else if (where == SMOKEPROOF_IN_PAGE)
		fz_snprintf(m->label, sizeof m->label, ui_tr("page %d, line %d: %s"), pageno, line, excerpt);
	else
		fz_snprintf(m->label, sizeof m->label, ui_tr("form %d, line %d: %s"), num, line, excerpt);
}

static void inspect_run_search(void)
{
	fz_try(ctx)
	{
		if (!inspect_matches)
			inspect_matches = fz_malloc_array(ctx, INSPECT_MAX_MATCHES, struct inspect_match);
		inspect_match_len = 0;
		inspect_match_sel = -1;
		inspect_match_total = smokeproof_search(ctx, pdf, inspect_search_input.text, inspect_search_nocase, inspect_add_match, NULL);
		inspect_set_text("Choose a match: one in an object shows the object, one in a page goes to the page.");
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		inspect_match_total = 0;
	}
}

static void inspect_reset_document(void)
{
	int i;
	for (i = 0; i < inspect_node_len; i++)
		pdf_drop_obj(ctx, inspect_nodes[i].obj);
	inspect_node_len = 0;
	inspect_node_sel = -1;
	inspect_match_len = 0;
	inspect_match_total = -1;
	inspect_match_sel = -1;
	inspect_clear();
}

/* The outline of one glyph, with its control points. */

static fz_font *inspect_glyph_font = NULL;
static int inspect_glyph_gid, inspect_glyph_cid, inspect_glyph_ucs;

struct glyph_view
{
	float scale, ox, oy;
	fz_point cur;
	int pass; /* 0 outline, 1 handles, 2 points */
	int on, off;
};

static fz_point glyph_xy(struct glyph_view *v, float x, float y)
{
	return fz_make_point(v->ox + x * v->scale, v->oy - y * v->scale);
}

static void glyph_square(struct glyph_view *v, float x, float y)
{
	fz_point p = glyph_xy(v, x, y);
	glColor4f(0, 0.35f, 0.8f, 1);
	glRectf(p.x - 3, p.y - 3, p.x + 3, p.y + 3);
	v->on++;
}

static void glyph_ring(struct glyph_view *v, float x, float y)
{
	fz_point p = glyph_xy(v, x, y);
	glColor4f(0.8f, 0.2f, 0, 1);
	glBegin(GL_LINE_LOOP);
	glVertex2f(p.x - 3, p.y - 3);
	glVertex2f(p.x + 3, p.y - 3);
	glVertex2f(p.x + 3, p.y + 3);
	glVertex2f(p.x - 3, p.y + 3);
	glEnd();
	v->off++;
}

static void glyph_segment(struct glyph_view *v, float x0, float y0, float x1, float y1)
{
	fz_point a = glyph_xy(v, x0, y0), b = glyph_xy(v, x1, y1);
	glBegin(GL_LINES);
	glVertex2f(a.x, a.y);
	glVertex2f(b.x, b.y);
	glEnd();
}

static void glyph_moveto(fz_context *ctx_, void *arg, float x, float y)
{
	struct glyph_view *v = arg;
	if (v->pass == 2)
		glyph_square(v, x, y);
	v->cur = fz_make_point(x, y);
}

static void glyph_lineto(fz_context *ctx_, void *arg, float x, float y)
{
	struct glyph_view *v = arg;
	if (v->pass == 0)
	{
		glColor4f(0, 0, 0, 1);
		glyph_segment(v, v->cur.x, v->cur.y, x, y);
	}
	else if (v->pass == 2)
		glyph_square(v, x, y);
	v->cur = fz_make_point(x, y);
}

static void glyph_curveto(fz_context *ctx_, void *arg, float x1, float y1, float x2, float y2, float x3, float y3)
{
	struct glyph_view *v = arg;
	if (v->pass == 0)
	{
		float px = v->cur.x, py = v->cur.y;
		int i;
		glColor4f(0, 0, 0, 1);
		for (i = 1; i <= 24; i++)
		{
			float t = i / 24.0f, u = 1 - t;
			float x = u*u*u*v->cur.x + 3*u*u*t*x1 + 3*u*t*t*x2 + t*t*t*x3;
			float y = u*u*u*v->cur.y + 3*u*u*t*y1 + 3*u*t*t*y2 + t*t*t*y3;
			glyph_segment(v, px, py, x, y);
			px = x;
			py = y;
		}
	}
	else if (v->pass == 1)
	{
		glColor4f(0.8f, 0.2f, 0, 1);
		glyph_segment(v, v->cur.x, v->cur.y, x1, y1);
		glyph_segment(v, x3, y3, x2, y2);
	}
	else
	{
		glyph_ring(v, x1, y1);
		glyph_ring(v, x2, y2);
		glyph_square(v, x3, y3);
	}
	v->cur = fz_make_point(x3, y3);
}

static void glyph_closepath(fz_context *ctx_, void *arg)
{
}

static const fz_path_walker glyph_walker = { glyph_moveto, glyph_lineto, glyph_curveto, glyph_closepath };

/* Drawn in the panel, in place of the details, so that the page stays in view. */
static void do_inspect_glyph(void)
{
	fz_path *path = NULL;
	fz_irect area;
	char name[64] = "";
	char utf[8] = "";

	fz_var(path);

	if (inspect_glyph_ucs >= 32)
		utf[fz_runetochar(utf, inspect_glyph_ucs)] = 0;
	ui_label("%s", fz_font_name(ctx, inspect_glyph_font));
	if (inspect_glyph_ucs >= 0)
		ui_label("glyph %d, CID %d, U+%04X %s", inspect_glyph_gid, inspect_glyph_cid, inspect_glyph_ucs, utf);
	else
		ui_label("glyph %d, CID %d, no Unicode value", inspect_glyph_gid, inspect_glyph_cid);

	ui_layout(B, NONE, S, ui.padsize, ui.padsize);
	if (ui_button("Back to the details"))
		inspect_glyph_show = 0;

	fz_try(ctx)
	{
		struct glyph_view v = { 0 };
		fz_rect bbox = fz_empty_rect;
		float adv;

		if (inspect_glyph_gid >= 0)
			path = fz_outline_glyph(ctx, inspect_glyph_font, inspect_glyph_gid, fz_identity);
		adv = inspect_glyph_gid >= 0 ? fz_advance_glyph(ctx, inspect_glyph_font, inspect_glyph_gid, 0) : 0;
		if (path)
			bbox = fz_bound_path(ctx, path, NULL, fz_identity);
		if (inspect_glyph_gid >= 0)
			fz_get_glyph_name(ctx, inspect_glyph_font, inspect_glyph_gid, name, sizeof name);

		ui_layout(B, X, W, ui.padsize, ui.padsize);
		if (path)
		{
			ui_label("ink bounds %.0f %.0f %.0f %.0f", bbox.x0 * 1000, bbox.y0 * 1000, bbox.x1 * 1000, bbox.y1 * 1000);
			ui_label("advance %.0f (1000 to the em)", adv * 1000);
		}
		else
			ui_label("This glyph has no outline.");

		ui_layout(ALL, BOTH, CENTER, ui.padsize, ui.padsize);
		area = ui_pack(0, 0);
		glColor4f(1, 1, 1, 1);
		glRectf(area.x0, area.y0, area.x1, area.y1);

		if (path)
		{
			/* Fit the em square, the advance and the ink into the area. */
			float x0 = fz_min(0, bbox.x0) - 0.06f, x1 = fz_max(fz_max(1, adv), bbox.x1) + 0.06f;
			float y0 = fz_min(-0.12f, bbox.y0) - 0.06f, y1 = fz_max(0.88f, bbox.y1) + 0.06f;
			float sx = (area.x1 - area.x0) / (x1 - x0), sy = (area.y1 - area.y0) / (y1 - y0);
			fz_point a, b;

			v.scale = fz_min(sx, sy);
			v.ox = area.x0 + ((area.x1 - area.x0) - (x1 - x0) * v.scale) / 2 - x0 * v.scale;
			v.oy = area.y1 - ((area.y1 - area.y0) - (y1 - y0) * v.scale) / 2 + y0 * v.scale;

			glScissor(area.x0, ui.window_h - area.y1, area.x1 - area.x0, area.y1 - area.y0);
			glEnable(GL_SCISSOR_TEST);

			/* The baseline, the origin and the advance. */
			glColor4f(0.6f, 0.6f, 0.6f, 1);
			a = glyph_xy(&v, x0, 0);
			b = glyph_xy(&v, x1, 0);
			glBegin(GL_LINES);
			glVertex2f(a.x, a.y);
			glVertex2f(b.x, b.y);
			a = glyph_xy(&v, 0, y0);
			b = glyph_xy(&v, 0, y1);
			glVertex2f(a.x, a.y);
			glVertex2f(b.x, b.y);
			a = glyph_xy(&v, adv, y0);
			b = glyph_xy(&v, adv, y1);
			glVertex2f(a.x, a.y);
			glVertex2f(b.x, b.y);
			glEnd();

			for (v.pass = 0; v.pass < 3; v.pass++)
				fz_walk_path(ctx, path, &glyph_walker, &v);

			glDisable(GL_SCISSOR_TEST);
		}
	}
	fz_always(ctx)
		fz_drop_path(ctx, path);
	fz_catch(ctx)
		fz_report_error(ctx);
}

static void inspect_open_glyph(const smokeproof_item *it, int k)
{
	fz_drop_font(ctx, inspect_glyph_font);
	inspect_glyph_font = fz_keep_font(ctx, it->font);
	inspect_glyph_gid = it->gid[k];
	inspect_glyph_cid = it->cid[k];
	inspect_glyph_ucs = it->ucs[k];
	inspect_glyph_show = 1;
}

/* The panel */

static const char *inspect_mode_names[] = {
	"Elements at a point",
	"Print checks",
	"Fonts of the page",
	"Structure of the document",
	"Search the document",
};

static void inspect_set_mode(int mode)
{
	inspect_mode = mode;
	inspect_sel = -1;
	switch (mode)
	{
	case INSPECT_ELEMENTS:
		inspect_nhits = 0;
		inspect_has_point = 0;
		inspect_set_text("Click the page to see what is drawn there.");
		break;
	case INSPECT_CHECKS:
		inspect_report(0);
		break;
	case INSPECT_FONTS:
		inspect_report(1);
		break;
	case INSPECT_STRUCTURE:
		if (inspect_node_len == 0)
		{
			fz_try(ctx)
				inspect_insert_children(0, pdf_trailer(ctx, pdf), 0);
			fz_catch(ctx)
				fz_report_error(ctx);
		}
		inspect_node_sel = -1;
		inspect_set_text("Open the tree with the triangles; choose an entry to see its object.");
		break;
	case INSPECT_SEARCH:
		if (!inspect_search_ready)
		{
			ui_input_init(&inspect_search_input, "");
			inspect_search_ready = 1;
		}
		inspect_set_text("Type text and press Return to search the objects and the content streams.");
		break;
	}
}

static void do_inspect_elements(smokeproof_item_list *list)
{
	static struct list hit_list, glyph_list;
	const smokeproof_item *sel = NULL;
	int i;

	if (inspect_has_point && inspect_nhits == 1)
		ui_label("1 element at %g, %g pt:", inspect_point.x, inspect_point.y);
	else if (inspect_has_point)
		ui_label("%d elements at %g, %g pt:", inspect_nhits, inspect_point.x, inspect_point.y);
	else
		ui_label("Elements at the point clicked:");

	ui_list_begin(&hit_list, list ? inspect_nhits : 0, 0, ui.lineheight * 6 + 4);
	for (i = 0; list && i < inspect_nhits; i++)
	{
		char label[200];
		fz_buffer *buf = NULL;
		int index = inspect_hits[i];

		fz_var(buf);

		label[0] = 0;
		fz_try(ctx)
		{
			buf = fz_new_buffer(ctx, 256);
			fz_append_printf(ctx, buf, "#%d ", index);
			smokeproof_format_item(ctx, buf, &list->items[index]);
			fz_strlcpy(label, fz_string_from_buffer(ctx, buf), sizeof label);
		}
		fz_always(ctx)
			fz_drop_buffer(ctx, buf);
		fz_catch(ctx)
			fz_report_error(ctx);

		if (ui_list_item(&hit_list, &inspect_hits[i], label, index == inspect_sel))
			inspect_select(index);
	}
	ui_list_end(&hit_list);

	/* The glyphs of a text element; choosing one shows its outline. */
	if (list && inspect_sel >= 0 && inspect_sel < list->len)
		sel = &list->items[inspect_sel];
	if (sel && sel->font && sel->nglyphs > 0)
	{
		ui_label("Glyphs (choose one to see its outline):");
		ui_list_begin(&glyph_list, sel->nglyphs, 0, ui.lineheight * 4 + 4);
		for (i = 0; i < sel->nglyphs; i++)
		{
			char label[80];
			char utf[8] = "";
			if (sel->ucs[i] >= 32)
				utf[fz_runetochar(utf, sel->ucs[i])] = 0;
			const char *missing = sel->gid[i] == 0 ? ui_tr("  MISSING (.notdef)") : "";
			if (sel->ucs[i] >= 0)
				fz_snprintf(label, sizeof label, "%s  gid %d  cid %d  U+%04X%s", utf, sel->gid[i], sel->cid[i], sel->ucs[i], missing);
			else
				fz_snprintf(label, sizeof label, "gid %d  cid %d%s", sel->gid[i], sel->cid[i], missing);
			if (ui_list_item(&glyph_list, &sel->gid[i], label, 0))
				inspect_open_glyph(sel, i);
		}
		ui_list_end(&glyph_list);
	}
}

static void do_inspect_structure(void)
{
	static struct list tree_list;
	int toggled = -1, chosen = -1;
	int i;

	ui_tree_begin(&tree_list, inspect_node_len, 0, ui.lineheight * 16 + 4, 1);
	for (i = 0; i < inspect_node_len; i++)
	{
		struct inspect_node *node = &inspect_nodes[i];
		int was_open = node->open;
		if (ui_tree_item(&tree_list, node, node->label, i == inspect_node_sel, node->depth, node->branch, &node->open))
			chosen = i;
		if (node->open != was_open)
			toggled = i;
	}
	ui_tree_end(&tree_list);

	/* Change the tree only once it has been drawn. */
	fz_try(ctx)
	{
		if (toggled >= 0)
		{
			struct inspect_node *node = &inspect_nodes[toggled];
			if (!node->branch)
				node->open = 0;
			else if (node->open)
			{
				if (node->depth < 60)
					inspect_insert_children(toggled + 1, node->obj, node->depth + 1);
				if (inspect_node_sel > toggled)
					inspect_node_sel = -1;
			}
			else
				inspect_close_node(toggled);
		}
		else if (chosen >= 0)
		{
			inspect_node_sel = chosen;
			inspect_show_object(inspect_nodes[chosen].obj, 0);
		}
	}
	fz_catch(ctx)
		fz_report_error(ctx);
}

static void do_inspect_search(void)
{
	static struct list match_list;
	int chosen = -1;
	int i;

	if (ui_input(&inspect_search_input, 0, 1) == UI_INPUT_ACCEPT)
	{
		inspect_run_search();
		ui.focus = NULL;
	}
	ui_checkbox("Ignore case", &inspect_search_nocase);

	if (inspect_match_total < 0)
		ui_label("Matches:");
	else if (inspect_match_total > inspect_match_len)
		ui_label("%d matches; the first %d:", inspect_match_total, inspect_match_len);
	else if (inspect_match_total == 1)
		ui_label("1 match:");
	else
		ui_label("%d matches:", inspect_match_total);

	ui_list_begin(&match_list, inspect_match_len, 0, ui.lineheight * 12 + 4);
	for (i = 0; i < inspect_match_len; i++)
		if (ui_list_item(&match_list, &inspect_matches[i], inspect_matches[i].label, i == inspect_match_sel))
			chosen = i;
	ui_list_end(&match_list);

	if (chosen >= 0)
	{
		struct inspect_match *m = &inspect_matches[chosen];
		pdf_obj *ref = NULL;

		fz_var(ref);

		inspect_match_sel = chosen;
		if (m->where == SMOKEPROOF_IN_PAGE && m->page - 1 != currentpage.page)
		{
			/* The panel is drawn after the page of this frame has been
			 * settled: go there at the start of the next one. */
			inspect_goto = m->page - 1;
			glutPostRedisplay();
		}
		fz_try(ctx)
		{
			ref = pdf_new_indirect(ctx, pdf, m->num, 0);
			inspect_show_object(ref, m->line);
		}
		fz_always(ctx)
			pdf_drop_obj(ctx, ref);
		fz_catch(ctx)
			fz_report_error(ctx);
	}
}

static void do_inspect_panel(void)
{
	smokeproof_item_list *list = inspect_items();
	int choice;

	ui_layout(T, X, NW, ui.padsize, ui.padsize);
	ui_label("Inspect page %d", currentpage.page + 1);

	choice = ui_select("Inspect/Mode", inspect_mode_names[inspect_mode], inspect_mode_names, nelem(inspect_mode_names));
	if (choice >= 0)
		inspect_set_mode(choice);

	if (inspect_mode == INSPECT_ELEMENTS)
		do_inspect_elements(list);
	else if (inspect_mode == INSPECT_STRUCTURE)
		do_inspect_structure();
	else if (inspect_mode == INSPECT_SEARCH)
		do_inspect_search();

	if (inspect_mode == INSPECT_ELEMENTS && inspect_glyph_show && inspect_glyph_font)
		do_inspect_glyph();
	else
	{
		ui_layout(ALL, BOTH, NW, ui.padsize, ui.padsize);
		if (inspect_text)
			ui_label_with_scrollbar(inspect_text, 0, 0, &inspect_scroll, NULL);
	}
}

static void set_zoom(float z, int cx, int cy)
{
	z = fz_clamp(z, MINRES, MAXRES);
	scroll_x = (scroll_x + cx - canvas_x) * z / currentzoom - cx + canvas_x;
	scroll_y = (scroll_y + cy - canvas_y) * z / currentzoom - cy + canvas_y;
	currentzoom = z;
}

/* SmokeProof: the resolution at which the page is as large as on paper. */
static float actual_size_ppi(void)
{
	float ppi = screen_ppi_given > 0 ? screen_ppi_given : ui_screen_ppi();
	return ppi > 0 ? fz_clamp(ppi, MINRES, MAXRES) : 0;
}

static void toggle_actual_size(void)
{
	if (!actualsize)
	{
		float ppi = actual_size_ppi();
		if (ppi <= 0)
		{
			fz_warn(ctx, "the size of the screen is not known: give its resolution with -D");
			return;
		}
		actual_before = currentzoom;
		actualsize = 1;
		actual_ppi = ppi;
		set_zoom(ppi, canvas_w/2, canvas_h/2);
	}
	else
	{
		actualsize = 0;
		if (actual_before > 0)
			set_zoom(actual_before, canvas_w/2, canvas_h/2);
	}
	update_title();
}

/* Every frame: another command may have changed the zoom, which ends the
 * mode; or the window may be on another screen now, which the mode follows. */
static void check_actual_size(void)
{
	float ppi;
	if (!actualsize)
		return;
	if (currentzoom != actual_ppi)
	{
		actualsize = 0;
		update_title();
		return;
	}
	ppi = actual_size_ppi();
	if (ppi > 0 && ppi != actual_ppi)
	{
		actual_ppi = ppi;
		set_zoom(ppi, canvas_w/2, canvas_h/2);
		update_title();
	}
}

static void auto_zoom_w(void)
{
	currentzoom = fz_clamp(currentzoom * canvas_w / view_w(), MINRES, MAXRES);
}

static void auto_zoom_h(void)
{
	currentzoom = fz_clamp(currentzoom * canvas_h / view_h(), MINRES, MAXRES);
}

static void auto_zoom(void)
{
	float page_a = (float) view_w() / view_h();
	float screen_a = (float) canvas_w / canvas_h;
	if (page_a > screen_a)
		auto_zoom_w();
	else
		auto_zoom_h();
}

static void smart_move_backward(void)
{
	int page_w = view_w(), page_h = view_h();
	int slop_x = page_w / 20;
	int slop_y = page_h / 20;
	if (scroll_y <= slop_y)
	{
		if (scroll_x <= slop_x)
		{
			fz_location prev = step_page(currentpage, -1);
			if (!eqloc(currentpage, prev))
			{
				scroll_x = (page_w <= canvas_w) ? 0 : page_w - canvas_w;
				scroll_y = (page_h <= canvas_h) ? 0 : page_h - canvas_h;
				currentpage = prev;
			}
		}
		else
		{
			scroll_y = page_h;
			scroll_x -= canvas_w * 9 / 10;
		}
	}
	else
	{
		scroll_y -= canvas_h * 9 / 10;
	}
}

static void smart_move_forward(void)
{
	int page_w = view_w(), page_h = view_h();
	int slop_x = page_w / 20;
	int slop_y = page_h / 20;
	if (scroll_y + canvas_h >= page_h - slop_y)
	{
		if (scroll_x + canvas_w >= page_w - slop_x)
		{
			fz_location next = step_page(currentpage, 1);
			if (!eqloc(currentpage, next))
			{
				scroll_x = 0;
				scroll_y = 0;
				currentpage = next;
			}
		}
		else
		{
			scroll_y = 0;
			scroll_x += canvas_w * 9 / 10;
		}
	}
	else
	{
		scroll_y += canvas_h * 9 / 10;
	}
}

static void clear_search(void)
{
	showsearch = 0;
	search_page = currentpage;
	search_hit_page = fz_make_location(-1, -1);
	search_hit_count = 0;
}

#if FZ_ENABLE_JS

#define MAX_CONSOLE_LINES 500

static fz_buffer *console_buffer;
static int console_scroll = 0;
static int console_sticky = 1;
static int console_lines = 0;
static struct readline console_readline;
static void (*warning_callback)(void *, const char *) = NULL;
static void (*error_callback)(void *, const char *) = NULL;
static void *warning_user = NULL;
static void *error_user = NULL;

static void
remove_oldest_console_line()
{
	unsigned char *s;
	size_t size = fz_buffer_storage(ctx, console_buffer, &s);
	unsigned char *p = s;
	unsigned char *e = s + size;

	while (p < e && *p != '\n')
		p++;

	if (p < e && *p == '\n')
	{
		p++;
		memmove(s, p, e - p);
		fz_resize_buffer(ctx, console_buffer, e - p);
		console_lines--;
	}
}

static void
gl_js_console_write(void *user, const char *message)
{
	const char *p = NULL;

	if (message == NULL)
		return;

	p = message;
	while (*p)
	{
		if (*p == '\n')
			console_lines++;
		if (console_lines >= MAX_CONSOLE_LINES)
			remove_oldest_console_line();
		if (*p)
			fz_append_byte(ctx, console_buffer, *p);
		p++;
	}
}

static void
gl_js_console_show(void *user)
{
	if (showconsole)
		return;

	showconsole = 1;
	if (canvas_w == view_w() && canvas_h == view_h())
		shrinkwrap();
	ui.focus = &console_readline;
}

static void
gl_js_console_hide(void *user)
{
	if (!showconsole)
		return;

	showconsole = 0;
	if (canvas_w == view_w() && canvas_h == view_h())
		shrinkwrap();
	ui.focus = NULL;
}

static void
gl_js_console_clear(void *user)
{
	fz_resize_buffer(ctx, console_buffer, 0);
	console_lines = 0;
}

static void console_warn(void *user, const char *message)
{
	gl_js_console_write(ctx, "\nwarning: ");
	gl_js_console_write(ctx, message);
	if (warning_callback)
		warning_callback(warning_user, message);
}

static void console_err(void *user, const char *message)
{
	gl_js_console_write(ctx, "\nerror: ");
	gl_js_console_write(ctx, message);
	if (error_callback)
		error_callback(error_user, message);
}

static void console_init(void)
{
	ui_readline_init(&console_readline, NULL);

	console_buffer = fz_new_buffer(ctx, 0);
	fz_append_printf(ctx, console_buffer, "Welcome to SmokeProof %s (a fork of MuPDF %s) with MuJS %d.%d.%d",
		SMOKEPROOF_VERSION, FZ_VERSION,
		JS_VERSION_MAJOR, JS_VERSION_MINOR, JS_VERSION_PATCH);

	warning_callback = fz_warning_callback(ctx, &warning_user);
	fz_set_warning_callback(ctx, console_warn, NULL);
	error_callback = fz_error_callback(ctx, &error_user);
	fz_set_error_callback(ctx, console_err, NULL);
}

static void console_fin(void)
{
	fz_set_warning_callback(ctx, warning_callback, warning_user);
	fz_set_error_callback(ctx, error_callback, error_user);
	fz_drop_buffer(ctx, console_buffer);
	console_buffer = NULL;
}

static pdf_js_console gl_js_console = {
	NULL,
	gl_js_console_show,
	gl_js_console_hide,
	gl_js_console_clear,
	gl_js_console_write,
};

static void toggle_console(void)
{
	showconsole = !showconsole;
	if (showconsole)
		ui.focus = &console_readline;
	if (canvas_w == view_w() && canvas_h == view_h())
		shrinkwrap();
}

void do_console(void)
{
	pdf_js_console *console = pdf_js_get_console(ctx, pdf);
	char *result = NULL;
	const char *accepted = NULL;

	fz_var(result);

	ui_layout(B, BOTH, NW, 0, 0);
	ui_panel_begin(canvas_w, console_h, ui.padsize, ui.padsize, 1);

	ui_layout(B, X, NW, 0, 0);

	accepted = ui_readline(&console_readline, 0);
	if (accepted != NULL)
	{
		ui.focus = &console_readline;
		if (console_readline.input.text[0])
		{
			fz_try(ctx)
			{
				if (console && console->write)
				{
					console->write(ctx, "\n> ");
					console->write(ctx, console_readline.input.text);
				}
				pdf_js_execute(pdf ? pdf->js : NULL, "console", console_readline.input.text, &result);
				if (result && console && console->write)
				{
					console->write(ctx, "\n");
					console->write(ctx, result);
				}
			}
			fz_always(ctx)
				fz_free(ctx, result);
			fz_catch(ctx)
			{
				if (console)
				{
					console->write(ctx, "\nError: ");
					console->write(ctx, fz_caught_message(ctx));
					fz_report_error(ctx);
				}
			}
			fz_flush_warnings(ctx);
			ui_input_init(&console_readline.input, "");
		}
	}

	ui_layout(ALL, BOTH, NW, ui.padsize, ui.padsize);

	/* SmokeProof: the color of a text field, as the text is. */
	glColorHex(UI_COLOR_TEXT_BG);
	glRectf(ui.cavity->x0, ui.cavity->y0, ui.cavity->x1, ui.cavity->y1);

	char *console_string = (char *) fz_string_from_buffer(ctx, console_buffer);
	ui_label_with_scrollbar(console_string, 0, 10, &console_scroll, &console_sticky);

	ui_panel_end();
}

#endif

static void do_app(void)
{
	if (ui.key)
		search_none = 0; /* said until the next key */

	if (ui.mod == GLUT_ACTIVE_ALT)
	{
		if (ui.key == KEY_F4)
			quit();

		if (ui.key == KEY_LEFT)
			ui.key = 't', ui.mod = 0, ui.plain = 1;
		if (ui.key == KEY_RIGHT)
			ui.key = 'T', ui.mod = 0, ui.plain = 1;
	}

	if (trace_file && ui.key == KEY_CTL_P)
		trace_save_snapshot();

	if (!ui.focus && ui.key && ui.plain)
	{
		switch (ui.key)
		{
		case KEY_ESCAPE:
			/* SmokeProof: back to the window alone: nothing
			 * searched for or selected, no panel on the right,
			 * no page boxes. */
			clear_search();
			ui_select_annot(NULL);
			close_annotate();
			close_inspect();
			close_prefs();
			close_boxes();
			showbefore = 0;
			showframes = 0;
			break;
		case 'X':
			/* SmokeProof: the page, the page with the boxes of its
			 * characters and figures, the boxes alone. */
			showframes = (showframes + 1) % 3;
			break;
		case 'K':
			/* The body, the ink bounds, both. */
			if (showframes)
				frames_kind = (frames_kind + 1) % 3;
			break;
		case 'V':
			if (showframes)
				frames_vectors = !frames_vectors;
			break;
		case KEY_TAB:
			/* SmokeProof: the version opened first and the
			 * present one in turn (after a reload of a file
			 * that has changed). The panel says which of them
			 * the page is, so it comes with it. */
			if (before_doc)
			{
				showcompare = 1;
				showbefore = !showbefore;
			}
			break;
		case 'O':
			/* The panel of the two versions. Without it the
			 * page is the present version. */
			showcompare = !showcompare;
			if (!showcompare)
				showbefore = 0;
			save_settings();
			break;
		case 'd': toggle_spread(); break;
		case 'M':
			/* The odd pages on the right, or on the left. */
			if (spread)
			{
				spread_odd_left = !spread_odd_left;
				save_settings();
				update_title();
			}
			break;
		case KEY_F1: ui.dialog = help_dialog; break;
		case 'a': toggle_annotate(ANNOTATE_MODE_NORMAL); break;
		case 'D': toggle_inspect(); break;
		case 's': toggle_prefs(); break;
		case 'R': toggle_annotate(ANNOTATE_MODE_REDACT); break;
		case 'o': toggle_outline(); break;
		case 'u': toggle_undo(); break;
		case 'Y': toggle_layers(); break;
		case 'L': showlinks = !showlinks; break;
		case 'x': showcoord = !showcoord; break;
		case 'F': showform = !showform; break;
		case 'i': ui.dialog = info_dialog; break;
#if FZ_ENABLE_JS
		case '`': case KEY_F12: toggle_console(); break;
#endif
		case 'r': reload(); break;
		case 'q': quit(); break;
		case 'S': do_save_pdf_file(); break;

		case '>': layout_em = number > 0 ? number : layout_em + 1; relayout(); break;
		case '<': layout_em = number > 0 ? number : layout_em - 1; relayout(); break;
		case 'c': layout_use_css = (layout_use_css + 1) % 4; relayout(); break;

		case 'C': currenttint = !currenttint; break;
		case 'I': currentinvert = !currentinvert; break;
		case 'e': currentseparations = !currentseparations; break;
		case 'E': currenticc = !currenticc; break;
		case 'f': toggle_fullscreen(); break;
		case 'P': toggle_actual_size(); break;
		case 'w': shrinkwrap(); break;
		case 'W': auto_zoom_w(); break;
		case 'H': auto_zoom_h(); break;
		case 'Z': auto_zoom(); break;
		case 'z': set_zoom((number > 0 ? number : DEFRES) * ui_density, canvas_w/2, canvas_h/2); break;
		case '+': set_zoom(zoom_in(currentzoom), ui.x, ui.y); break;
		case '-': set_zoom(zoom_out(currentzoom), ui.x, ui.y); break;
		case '[': currentrotate -= 90; break;
		case ']': currentrotate += 90; break;
		case 'k': case KEY_UP: scroll_y -= canvas_h/10; break;
		case 'j': case KEY_DOWN: scroll_y += canvas_h/10; break;
		case 'h': case KEY_LEFT: scroll_x -= canvas_w/10; break;
		case 'l': case KEY_RIGHT: scroll_x += canvas_w/10; break;

		case 'b': number = fz_maxi(number, 1); while (number--) smart_move_backward(); break;
		case ' ': number = fz_maxi(number, 1); while (number--) smart_move_forward(); break;
		case 'g': jump_to_page(number - 1); break;
		case 'G': jump_to_location(fz_last_page(ctx, doc)); break;

		case ',': case KEY_PAGE_UP:
			number = fz_maxi(number, 1);
			while (number--)
				currentpage = step_page(currentpage, -1);
			break;
		case '.': case KEY_PAGE_DOWN:
			number = fz_maxi(number, 1);
			while (number--)
				currentpage = step_page(currentpage, 1);
			break;

		case 'A':
			if (number == 0)
				currentaa = (currentaa == 8 ? 0 : 8);
			else
				currentaa = number;
			break;

		case 'B':
			/* SmokeProof: none, all, then one box at a time. To show
			 * every box, the whole page is drawn. */
			{
				fz_box_type was = currentbox;
				showboxes = (showboxes + 1) % SHOWBOXES_MODES;
				currentbox = showboxes ? FZ_MEDIA_BOX : FZ_CROP_BOX;
				boxes_changed(was);
			}
			break;

		case 'm':
			if (number == 0)
				push_history();
			else if (number > 0 && number < (int)nelem(marks))
				marks[number] = save_mark();
			break;
		case 't':
			if (number == 0)
			{
				if (history_count > 0)
					pop_history();
			}
			else if (number > 0 && number < (int)nelem(marks))
			{
				struct mark mark = marks[number];
				restore_mark(mark);
				jump_to_location(mark.loc);
			}
			break;
		case 'T':
			if (number == 0)
			{
				if (future_count > 0)
					pop_future();
			}
			break;

		case '/':
			clear_search();
			search_dir = 1;
			showsearch = 1;
			ui.focus = &search_input;
			search_input.p = search_input.text;
			search_input.q = search_input.end;
			break;
		case '?':
			clear_search();
			search_dir = -1;
			showsearch = 1;
			ui.focus = &search_input;
			search_input.p = search_input.text;
			search_input.q = search_input.end;
			break;
		case 'N':
			search_dir = -1;
			search_active = !!search_needle;
			if (eqloc(search_hit_page, currentpage))
				search_page = search_step(currentpage);
			else
				search_page = currentpage;
			search_origin = search_page;
			search_since = glutGet(GLUT_ELAPSED_TIME);
			search_none = 0;
			search_hit_page = fz_make_location(-1, -1);
			break;
		case 'n':
			search_dir = 1;
			search_active = !!search_needle;
			if (eqloc(search_hit_page, currentpage))
				search_page = search_step(currentpage);
			else
				search_page = currentpage;
			search_origin = search_page;
			search_since = glutGet(GLUT_ELAPSED_TIME);
			search_none = 0;
			search_hit_page = fz_make_location(-1, -1);
			break;
		default:
			if (ui.key < '0' || ui.key > '9')
			{
				number = 0;
				return; /* unrecognized key, pass it through */
			}
		}

		if (ui.key >= '0' && ui.key <= '9')
			number = number * 10 + ui.key - '0';
		else
			number = 0;

		currentpage = fz_clamp_location(ctx, doc, currentpage);
		while (currentrotate < 0) currentrotate += 360;
		while (currentrotate >= 360) currentrotate -= 360;

		if (!eqloc(search_hit_page, currentpage))
			search_hit_page = fz_make_location(-1, -1); /* clear highlights when navigating */

		ui.key = 0; /* we ate the key event, so zap it */
	}
}

typedef struct
{
	fz_list(pdf_obj *, sig);
} sigs_list;

static void
process_sigs(fz_context *ctx_, pdf_obj *field, void *arg, pdf_obj **ft)
{
	sigs_list *sigs = (sigs_list *)arg;
	pdf_obj **op;

	if (!pdf_name_eq(ctx, pdf_dict_get(ctx, field, PDF_NAME(Type)), PDF_NAME(Annot)) ||
		!pdf_name_eq(ctx, pdf_dict_get(ctx, field, PDF_NAME(Subtype)), PDF_NAME(Widget)) ||
		!pdf_name_eq(ctx, *ft, PDF_NAME(Sig)))
		return;

	op = fz_push_list(ctx, sigs->sig);
	*op = field;
}

static char *short_signature_error_desc(pdf_signature_error err)
{
	switch (err)
	{
	case PDF_SIGNATURE_ERROR_OKAY:
		return "OK";
	case PDF_SIGNATURE_ERROR_NO_SIGNATURES:
		return "No signatures";
	case PDF_SIGNATURE_ERROR_NO_CERTIFICATE:
		return "No certificate";
	case PDF_SIGNATURE_ERROR_DIGEST_FAILURE:
		return "Invalid";
	case PDF_SIGNATURE_ERROR_SELF_SIGNED:
		return "Self-signed";
	case PDF_SIGNATURE_ERROR_SELF_SIGNED_IN_CHAIN:
		return "Self-signed in chain";
	case PDF_SIGNATURE_ERROR_NOT_TRUSTED:
		return "Untrusted";
	case PDF_SIGNATURE_ERROR_NOT_SIGNED:
		return "Not signed";
	default:
	case PDF_SIGNATURE_ERROR_UNKNOWN:
		return "Unknown error";
	}
}

const char *format_date(int64_t secs64)
{
	static char buf[100];
#ifdef _POSIX_SOURCE
	struct tm tmbuf, *tm;
#else
	struct tm *tm;
#endif
	time_t secs = (time_t)secs64;

	if (secs <= 0)
		return NULL;

#ifdef _POSIX_SOURCE
	tm = gmtime_r(&secs, &tmbuf);
#else
	tm = gmtime(&secs);
#endif
	if (!tm)
		return NULL;

	strftime(buf, sizeof buf, "%Y-%m-%d %H:%M UTC", tm);
	return buf;
}

static fz_buffer *format_info_text()
{
	fz_buffer *out = fz_new_buffer(ctx, 4096);
	pdf_document *pdoc = pdf_specifics(ctx, doc);
	sigs_list list = { 0, 0, NULL };
	char buf[1024]; /* SmokeProof: room for the Japanese text, three bytes a character */

	if (pdoc)
	{
		static pdf_obj *ft_list[2] = { PDF_NAME(FT), NULL };
		pdf_obj *ft = NULL;
		pdf_obj *form_fields = pdf_dict_getp(ctx, pdf_trailer(ctx, pdoc), "Root/AcroForm/Fields");
		pdf_walk_tree(ctx, form_fields, PDF_NAME(Kids), process_sigs, NULL, &list, &ft_list[0], &ft);
	}

	fz_append_printf(ctx, out, ui_tr("File: %s\n\n"), filename);

	if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_TITLE, buf, sizeof buf) > 0)
		fz_append_printf(ctx, out, ui_tr("Title: %s\n"), buf);
	if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_AUTHOR, buf, sizeof buf) > 0)
		fz_append_printf(ctx, out, ui_tr("Author: %s\n"), buf);
	if (fz_lookup_metadata(ctx, doc, FZ_META_FORMAT, buf, sizeof buf) > 0)
		fz_append_printf(ctx, out, ui_tr("Format: %s\n"), buf);
	if (fz_lookup_metadata(ctx, doc, FZ_META_ENCRYPTION, buf, sizeof buf) > 0)
		fz_append_printf(ctx, out, ui_tr("Encryption: %s\n"), buf);

	fz_append_string(ctx, out, "\n");

	if (pdoc)
	{
		int updates = pdf_count_versions(ctx, pdoc);

		if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_CREATOR, buf, sizeof buf) > 0)
			fz_append_printf(ctx, out, ui_tr("PDF Creator: %s\n"), buf);
		if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_PRODUCER, buf, sizeof buf) > 0)
			fz_append_printf(ctx, out, ui_tr("PDF Producer: %s\n"), buf);
		if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_SUBJECT, buf, sizeof buf) > 0)
			fz_append_printf(ctx, out, ui_tr("Subject: %s\n"), buf);
		if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_KEYWORDS, buf, sizeof buf) > 0)
			fz_append_printf(ctx, out, ui_tr("Keywords: %s\n"), buf);
		if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_CREATIONDATE, buf, sizeof buf) > 0)
		{
			const char *s = format_date(pdf_parse_date(ctx, buf));
			if (s)
				fz_append_printf(ctx, out, ui_tr("Creation date: %s\n"), s);
		}
		if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_MODIFICATIONDATE, buf, sizeof buf) > 0)
		{
			const char *s = format_date(pdf_parse_date(ctx, buf));
			if (s)
				fz_append_printf(ctx, out, ui_tr("Modification date: %s\n"), s);
		}

		buf[0] = 0;
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_PRINT))
			fz_strlcat(buf, ui_tr("print, "), sizeof buf);
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_COPY))
			fz_strlcat(buf, ui_tr("copy, "), sizeof buf);
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_EDIT))
			fz_strlcat(buf, ui_tr("edit, "), sizeof buf);
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_ANNOTATE))
			fz_strlcat(buf, ui_tr("annotate, "), sizeof buf);
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_FORM))
			fz_strlcat(buf, ui_tr("form, "), sizeof buf);
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_ACCESSIBILITY))
			fz_strlcat(buf, ui_tr("accessibility, "), sizeof buf);
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_ASSEMBLE))
			fz_strlcat(buf, ui_tr("assemble, "), sizeof buf);
		if (fz_has_permission(ctx, doc, FZ_PERMISSION_PRINT_HQ))
			fz_strlcat(buf, ui_tr("print-hq, "), sizeof buf);
		if (strlen(buf) > 2)
			buf[strlen(buf) - strlen(ui_tr(", "))] = 0;
		else
			fz_strlcat(buf, ui_tr("none"), sizeof buf);
		fz_append_printf(ctx, out, ui_tr("Permissions: %s\n"), buf);

		fz_append_printf(ctx, out, ui_tr("PDF %sdocument with %d update%s\n"),
			pdf_doc_was_linearized(ctx, pdoc) ? ui_tr("linearized ") : "",
			updates, (updates > 1 && !ui_language_is_japanese()) ? "s" : "");
		if (updates > 0)
		{
			int n = pdf_validate_change_history(ctx, pdoc);
			if (n == 0)
				fz_append_printf(ctx, out, ui_tr("Change history seems valid.\n"));
			else if (n == 1)
				fz_append_printf(ctx, out, ui_tr("Invalid changes made to the document in the last update.\n"));
			else if (n == 2)
				fz_append_printf(ctx, out, ui_tr("Invalid changes made to the document in the penultimate update.\n"));
			else
				fz_append_printf(ctx, out, ui_tr("Invalid changes made to the document %d updates ago.\n"), n);
		}

		if (list.sig_len)
		{
			int i;
			for (i = 0; i < list.sig_len; i++)
			{
				pdf_obj *field = list.sig[i];
				fz_try(ctx)
				{
					if (pdf_signature_is_signed(ctx, pdf, field))
					{
						pdf_pkcs7_verifier *verifier = pkcs7_openssl_new_verifier(ctx);
						pdf_signature_error sig_cert_error = pdf_check_certificate(ctx, verifier, pdf, field);
						pdf_signature_error sig_digest_error = pdf_check_digest(ctx, verifier, pdf, field);
						fz_append_printf(ctx, out, ui_tr("Signature %d: CERT: %s, DIGEST: %s%s\n"), i+1,
							short_signature_error_desc(sig_cert_error),
							short_signature_error_desc(sig_digest_error),
							pdf_signature_incremental_change_since_signing(ctx, pdf, field) ? ui_tr(", Changed since") : "");
						pdf_drop_verifier(ctx, verifier);
					}
					else
						fz_append_printf(ctx, out, ui_tr("Signature %d: Unsigned\n"), i+1);
				}
				fz_catch(ctx)
					fz_append_printf(ctx, out, ui_tr("Signature %d: Error\n"), i+1);
			}
			fz_free(ctx, list.sig);

			if (updates == 0)
				fz_append_printf(ctx, out, ui_tr("No updates since document creation\n"));
			else
			{
				int n = pdf_validate_change_history(ctx, pdf);
				if (n == 0)
					fz_append_printf(ctx, out, ui_tr("Document changes conform to permissions\n"));
				else
					fz_append_printf(ctx, out, ui_tr("Document permissions violated %d updates ago\n"), n);
			}
		}

		fz_append_string(ctx, out, "\n");
	}

	fz_append_printf(ctx, out, ui_tr("Page: %d / %d\n"), fz_page_number_from_location(ctx, doc, currentpage)+1, fz_count_pages(ctx, doc));
	fz_append_printf(ctx, out, ui_tr("Page Label: %s\n"), fz_page_label(ctx, fzpage, buf, sizeof buf));
	{
		int w = (int)(page_bounds.x1 - page_bounds.x0 + 0.5f);
		int h = (int)(page_bounds.y1 - page_bounds.y0 + 0.5f);
		const char *size = paper_size_name(w, h);
		if (!size)
			size = paper_size_name(h, w);
		if (size)
			fz_append_printf(ctx, out, ui_tr("Size: %d x %d (%s - %s)\n"), w, h, fz_string_from_box_type(currentbox), size);
		else
			fz_append_printf(ctx, out, ui_tr("Size: %d x %d (%s)\n"), w, h, fz_string_from_box_type(currentbox));
	}
	fz_append_printf(ctx, out, ui_tr("ICC rendering: %s.\n"), currenticc ? ui_tr("on") : ui_tr("off"));
	fz_append_printf(ctx, out, ui_tr("Spot rendering: %s.\n"), currentseparations ? ui_tr("on") : ui_tr("off"));

	if (fz_is_document_reflowable(ctx, doc))
	{
		fz_append_printf(ctx, out, ui_tr("Em size: %g\n"), layout_em);
		buf[0] = 0;
		if (doc->publisher_css)
			fz_strlcat(buf, ui_tr("doc, "), sizeof buf);
		if (doc->user_css)
			fz_strlcat(buf, ui_tr("user, "), sizeof buf);
		if (strlen(buf) > 2)
			buf[strlen(buf) - strlen(ui_tr(", "))] = 0;
		else
			fz_strlcat(buf, ui_tr("none"), sizeof buf);
		fz_append_printf(ctx, out, ui_tr("CSS: %s\n"), buf);
	}

	return out;
}

static void do_coord_tooltip(void)
{
	fz_point client_p, fitz_p, pdf_p;
	fz_matrix m, im;
	client_p = fz_make_point(ui.x, ui.y);
	fitz_p = fz_transform_point(client_p, view_page_inv_ctm);
	if (pdf)
	{
		pdf_page_transform(ctx, page, NULL, &m);
		im = fz_invert_matrix(m);
		pdf_p = fz_transform_point(fitz_p, im);
		fz_snprintf(coord_tooltip, sizeof coord_tooltip,
			"mouse at %g %g (%g %g in PDF space)",
			roundf(fitz_p.x),
			roundf(fitz_p.y),
			roundf(pdf_p.x),
			roundf(pdf_p.y)
		);
	}
	else
	{
		fz_snprintf(coord_tooltip, sizeof coord_tooltip,
			"mouse at %g %g",
			roundf(fitz_p.x),
			roundf(fitz_p.y)
		);
	}
	tooltip = coord_tooltip;
}

/*
	SmokeProof: the page boxes as outlines.

	The page is not cut down to a box. All of it is shown, to the edge of
	its MediaBox, and the boxes are drawn over it as lines, each in its own
	color. A panel beside the page says which boxes are shown and where
	they are; the window grows to the right to make room for it.
*/


static const struct {
	fz_box_type type;
	const char *name;
	float r, g, b;
} page_boxes[] = {
	{ FZ_TRIM_BOX, "TrimBox", 0, 0.7f, 0.1f },
	{ FZ_CROP_BOX, "CropBox", 1, 0.85f, 0 },
	{ FZ_BLEED_BOX, "BleedBox", 0, 0.3f, 1 },
	{ FZ_ART_BOX, "ArtBox", 1, 0, 0 },
	{ FZ_MEDIA_BOX, "MediaBox", 0, 0, 0 },
};

/* Outermost first, so that the boxes inside are drawn on top. */
static const int page_boxes_order[] = { 4, 1, 2, 3, 0 };

static int page_box_shown(int i)
{
	return showboxes == 1 || showboxes == i + 2;
}

/* Is the box set for this page, and where, in the units of the file? A box
 * that is not set has no line of its own: PDF gives it the value of another. */
static int page_box_is_set(int i, fz_rect *raw)
{
	if (pdf && fzpage)
	{
		pdf_page *pp = pdf_page_from_fz_page(ctx, fzpage);
		pdf_obj *obj = NULL;
		switch (page_boxes[i].type)
		{
		case FZ_TRIM_BOX: obj = pdf_dict_get_inheritable(ctx, pp->obj, PDF_NAME(TrimBox)); break;
		case FZ_CROP_BOX: obj = pdf_dict_get_inheritable(ctx, pp->obj, PDF_NAME(CropBox)); break;
		case FZ_BLEED_BOX: obj = pdf_dict_get_inheritable(ctx, pp->obj, PDF_NAME(BleedBox)); break;
		case FZ_ART_BOX: obj = pdf_dict_get_inheritable(ctx, pp->obj, PDF_NAME(ArtBox)); break;
		default: obj = pdf_dict_get_inheritable(ctx, pp->obj, PDF_NAME(MediaBox)); break;
		}
		if (!pdf_is_array(ctx, obj))
			return 0;
		if (raw)
			*raw = pdf_to_rect(ctx, obj);
		return 1;
	}
	if (page_boxes[i].type != FZ_MEDIA_BOX || !fzpage)
		return 0;
	if (raw)
		*raw = fz_bound_page_box(ctx, fzpage, FZ_MEDIA_BOX);
	return 1;
}

static int boxes_from_string(const char *name)
{
	int i;
	if (!fz_strcasecmp(name, "all"))
		return 1;
	for (i = 0; i < (int)nelem(page_boxes); i++)
		if (!fz_strcasecmp(name, page_boxes[i].name))
			return i + 2;
	return -1;
}

/* The window is wider by the panel while the boxes are shown, like the
 * inspection panel: the panel stands beside the page, not on it. After B the
 * page itself may have another size too, when its CropBox is smaller than its
 * MediaBox. The window follows both in one step. */
static void boxes_changed(fz_box_type was)
{
	int want = showboxes ? boxes_w : 0;
	int x, y, w, h, dw = 0, dh = 0, over, sx0, sx1;

	if (fzpage && (int)was != currentbox)
	{
		fz_rect a = fz_bound_page_box(ctx, fzpage, was);
		fz_rect b = fz_bound_page_box(ctx, fzpage, currentbox);
		fz_irect ia = fz_irect_from_rect(fz_transform_rect(a, fz_transform_page(a, currentzoom, currentrotate)));
		fz_irect ib = fz_irect_from_rect(fz_transform_rect(b, fz_transform_page(b, currentzoom, currentrotate)));
		dw = (ib.x1 - ib.x0) - (ia.x1 - ia.x0);
		dh = (ib.y1 - ib.y0) - (ia.y1 - ia.y0);
	}
	if (dw == 0 && dh == 0 && want == boxes_grown)
		return;

	if (isfullscreen)
	{
		/* Nothing to resize now. The window that comes back when
		 * fullscreen ends is the one that changes. */
		win_w = fz_maxi(win_w + dw + want - boxes_grown, 100);
		win_h = fz_maxi(win_h + dh, 100);
		/* The fullscreen window is on the screen the window was on. */
		screen_span(&sx0, &sx1);
		if (sx1 > sx0 && win_w > sx1 - sx0)
			win_w = sx1 - sx0;
		if (screen_h > 0 && win_h > screen_h)
			win_h = screen_h;
		if (sx1 > sx0 && win_x + win_w > sx1)
			win_x = fz_maxi(sx0, sx1 - win_w);
		boxes_grown = want;
		return;
	}

	win_now(&x, &y, &w, &h);
	w += dw + want - boxes_grown;
	h += dh;
	boxes_grown = want;
	screen_span(&sx0, &sx1);
	if (sx1 > sx0 && w > sx1 - sx0)
		w = sx1 - sx0;
	if (screen_h > 0 && h > screen_h)
		h = screen_h;

	/* Keep the right edge on the screen the window is on. */
	over = sx1 > sx0 ? x + w - sx1 : 0;
	if (over > 0 && x > sx0)
		win_position(x - fz_mini(over, x - sx0), y);
	win_reshape(fz_maxi(w, 100), fz_maxi(h, 100));
}

/*
	SmokeProof: the settings of the interface: dark or light, the size of the
	text, and the fonts for Latin and for Japanese text. They are kept in a
	file in the home directory (SMOKEPROOF_SETTINGS names another), written
	whenever one of them changes, and read when the viewer starts.
*/

static const char *settings_filename(void)
{
	static char path[PATH_MAX];
	const char *home = getenv("SMOKEPROOF_SETTINGS");
	if (home)
		return home;
	home = getenv("HOME");
	if (!home)
		home = getenv("USERPROFILE");
	if (!home)
		return "";
	fz_snprintf(path, sizeof path, "%s/.smokeproof.settings", home);
	return path;
}

static void save_settings(void)
{
	const char *name = settings_filename();
	FILE *f;
	int k;
	if (!name[0])
		return;
	f = fopen(name, "w");
	if (!f)
	{
		fz_warn(ctx, "cannot write the settings to %s", name);
		return;
	}
	fprintf(f, "# SmokeProof: the settings of the interface. Written by the viewer (key s).\n");
	fprintf(f, "theme=%s\n", ui_theme_is_light() ? "light" : "dark");
	fprintf(f, "font-size=%d\n", ui_font_size());
	fprintf(f, "compare=%d\n", showcompare);
	fprintf(f, "spread-odd=%s\n", spread_odd_left ? "left" : "right");
	for (k = 0; k < 2; k++)
		if (ui_font_path(k))
			fprintf(f, "%s=%s\t%s\n", k ? "font-ja" : "font", ui_font_path(k), ui_font_ps(k) ? ui_font_ps(k) : "");
	fclose(f);
}

static void load_settings(void)
{
	const char *name = settings_filename();
	char line[PATH_MAX + 256];
	FILE *f;
	if (!name[0])
		return;
	f = fopen(name, "r");
	if (!f)
		return;
	while (fgets(line, sizeof line, f))
	{
		char *val, *ps;
		line[strcspn(line, "\r\n")] = 0;
		val = strchr(line, '=');
		if (line[0] == '#' || !val)
			continue;
		*val++ = 0;
		if (!strcmp(line, "theme"))
			ui_set_theme(!strcmp(val, "light"));
		else if (!strcmp(line, "font-size"))
			ui_set_font_size(atoi(val));
		else if (!strcmp(line, "compare"))
			showcompare = atoi(val) != 0;
		else if (!strcmp(line, "spread-odd"))
			spread_odd_left = !strcmp(val, "left");
		else if (!strcmp(line, "font") || !strcmp(line, "font-ja"))
		{
			ps = strchr(val, '\t');
			if (ps)
				*ps++ = 0;
			ui_set_font(!strcmp(line, "font-ja"), val, ps);
		}
	}
	fclose(f);
}

static struct list prefs_list[2];
static int prefs_size_wanted = 0;
static const int prefs_sizes[] = { 11, 12, 13, 14, 15, 16, 17, 18, 20, 22, 24 };
static const char *prefs_size_names[] = { "11", "12", "13", "14", "15", "16", "17", "18", "20", "22", "24" };

static int prefs_font_is_current(const struct ui_font_info *font, int japanese)
{
	const char *path = ui_font_path(japanese);
	const char *ps = ui_font_ps(japanese);
	if (!path || strcmp(path, font->path))
		return 0;
	return !ps || !font->ps || !strcmp(ps, font->ps);
}

static void close_prefs(void)
{
	if (showprefs)
	{
		showprefs = 0;
		inspect_fit_window();
	}
}

static void toggle_prefs(void)
{
	struct ui_font_info *fonts;
	int i, k, n, row;

	if (showprefs)
	{
		close_prefs();
		return;
	}
	/* The fonts are listed first: the first time takes a moment, and
	 * the window is not to wait for its new size that long. */
	n = ui_font_list(&fonts);

	/* One panel at a time on the right. */
	if (showinspect)
	{
		showinspect = 0;
		inspect_clear();
	}
	showannotate = ANNOTATE_MODE_NONE;
	ui_select_annot(NULL);
	showprefs = 1;
	inspect_fit_window();

	/* Each list opens at the font that is chosen. */
	for (k = 0; k < 2; k++)
	{
		prefs_list[k].scroll_y = 0;
		for (i = 0, row = 1; i < n; i++)
		{
			if (!(k ? fonts[i].japanese : fonts[i].latin))
				continue;
			if (prefs_font_is_current(&fonts[i], k))
			{
				prefs_list[k].scroll_y = fz_maxi(0, row - 2) * ui.lineheight;
				break;
			}
			row++;
		}
	}
}

/* The size is changed between two frames, not while one is laid out. */
static void prefs_apply_size(void)
{
	if (prefs_size_wanted > 0 && prefs_size_wanted != ui_font_size())
	{
		float was = ui.lineheight;
		int k;
		ui_set_font_size(prefs_size_wanted);
		for (k = 0; k < 2; k++)
			prefs_list[k].scroll_y = (int)(prefs_list[k].scroll_y * ui.lineheight / was);
		save_settings();
		glutPostRedisplay();
	}
	prefs_size_wanted = 0;
}

static void do_prefs_fonts(int japanese)
{
	static const char default_id[2];
	struct ui_font_info *fonts;
	int i, n, count = 1;

	n = ui_font_list(&fonts);
	for (i = 0; i < n; i++)
		if (japanese ? fonts[i].japanese : fonts[i].latin)
			count++;

	ui_list_begin(&prefs_list[japanese], count, 0, ui.lineheight * 8 + 4);
	if (ui_list_item(&prefs_list[japanese], &default_id[japanese], ui_tr("(the default)"), !ui_font_path(japanese)))
	{
		ui_set_font(japanese, NULL, NULL);
		save_settings();
	}
	for (i = 0; i < n; i++)
	{
		if (!(japanese ? fonts[i].japanese : fonts[i].latin))
			continue;
		if (ui_list_item(&prefs_list[japanese], japanese ? (void *)&fonts[i].japanese : (void *)&fonts[i].latin,
				fonts[i].name, prefs_font_is_current(&fonts[i], japanese)))
		{
			if (ui_set_font(japanese, fonts[i].path, fonts[i].ps))
				save_settings();
			else
				ui_show_warning_dialog("%s", ui_tr("This font cannot be used."));
		}
	}
	ui_list_end(&prefs_list[japanese]);
}

static void do_prefs_panel(void)
{
	static const char *themes[] = { "Dark", "Light" };
	char size[16];
	int choice;

	ui_layout(T, X, NW, ui.padsize, ui.padsize);
	ui_label("Settings of the interface");

	ui_spacer();
	ui_label("Colors:");
	choice = ui_select("Prefs/Theme", themes[ui_theme_is_light()], themes, nelem(themes));
	if (choice >= 0 && choice != ui_theme_is_light())
	{
		ui_set_theme(choice);
		save_settings();
	}

	ui_spacer();
	ui_label("Size of the text:");
	fz_snprintf(size, sizeof size, "%d", ui_font_size());
	choice = ui_select("Prefs/Size", size, prefs_size_names, nelem(prefs_size_names));
	if (choice >= 0)
		prefs_size_wanted = prefs_sizes[choice];

	ui_spacer();
	ui_label("Font for Latin text:");
	do_prefs_fonts(0);

	ui_spacer();
	ui_label("Font for Japanese text:");
	do_prefs_fonts(1);

	ui_spacer();
	if (ui_button("Back to the defaults"))
	{
		ui_set_theme(0);
		ui_set_font(0, NULL, NULL);
		ui_set_font(1, NULL, NULL);
		prefs_list[0].scroll_y = prefs_list[1].scroll_y = 0;
		prefs_size_wanted = UI_DEFAULT_FONT_SIZE;
		save_settings();
	}
}

/* SmokeProof: the interface is larger or smaller by this factor: the text has
 * another size. The panels keep their widths in lines of text, and the
 * window follows the one that is open; the page keeps its size. */
void ui_scale_changed(float factor)
{
	fz_box_type was = currentbox;
	annotate_w = (int)(annotate_w * factor + 0.5f);
	inspect_w = (int)(inspect_w * factor + 0.5f);
	prefs_w = (int)(prefs_w * factor + 0.5f);
	boxes_w = (int)(boxes_w * factor + 0.5f);
	compare_w = (int)(compare_w * factor + 0.5f);
	frames_w = (int)(frames_w * factor + 0.5f);
	outline_w = (int)(outline_w * factor + 0.5f);
#if FZ_ENABLE_JS
	console_h = (int)(console_h * factor + 0.5f);
#endif
	right_panel.content_h = 0;
	boxes_panel.content_h = 0;
	panel_needed = -1;
	inspect_fit_window();
	boxes_changed(was);
}

/* The panel beside the page: what is shown. */
/* SmokeProof: no lines of page boxes, no panel of them. */
static void close_boxes(void)
{
	if (showboxes)
	{
		fz_box_type was = currentbox;
		showboxes = 0;
		currentbox = FZ_CROP_BOX;
		boxes_changed(was);
	}
}

static void do_boxes_panel(void)
{
	fz_irect area;
	fz_rect raw;
	int i, sw, close;

	ui_layout(R, BOTH, NW, 0, 0);
	/* SmokeProof: seen down to its end, as the other panels are: the
	 * window grows to its height, and it scrolls where it cannot. */
	ui_scroll_panel_begin(&boxes_panel, boxes_w, ui.padsize*2, ui.padsize*2, 0);

	ui_layout(T, X, NW, ui.padsize, ui.padsize);
	close = ui_button("Close panel (Esc)");

	ui_layout(T, X, NW, 0, 0);
	if (showboxes == 1)
		ui_label("Page boxes shown: all");
	else
		ui_label("Page boxes shown: %s", page_boxes[showboxes - 2].name);

	sw = ui.lineheight * 2;
	for (i = 0; i < (int)nelem(page_boxes); i++)
	{
		if (!page_box_shown(i))
			continue;

		ui_spacer();
		area = ui_pack(0, ui.lineheight);
		/* SmokeProof: the line in its color, on white as on the page:
		 * the black of the MediaBox would not show on a dark panel. */
		{
			int mid = area.y0 + ui.lineheight / 2;
			int pad = fz_maxi(2, ui.lineheight / 5);
			int lw = fz_maxi(1, (int)(ui_pixels_per_point + 0.5f));
			glColor4f(1, 1, 1, 1);
			glRectf(area.x0, mid - pad, area.x0 + sw, mid + lw + pad);
			glColor4f(page_boxes[i].r, page_boxes[i].g, page_boxes[i].b, 1);
			glRectf(area.x0 + pad, mid, area.x0 + sw - pad, mid + lw);
		}
		glColorHex(UI_COLOR_TEXT_FG);
		ui_draw_string(area.x0 + sw + ui.padsize * 2, area.y0, page_boxes[i].name);

		if (page_box_is_set(i, &raw))
		{
			char paper[40];
			const char *name = smokeproof_paper_size_name(raw.x1 - raw.x0, raw.y1 - raw.y0, paper, sizeof paper);
			if (name)
				ui_label("%.1f x %.1f mm  %s",
					fabsf(raw.x1 - raw.x0) * 25.4f / 72, fabsf(raw.y1 - raw.y0) * 25.4f / 72, name);
			else
				ui_label("%.1f x %.1f mm",
					fabsf(raw.x1 - raw.x0) * 25.4f / 72, fabsf(raw.y1 - raw.y0) * 25.4f / 72);
			ui_label("[%g %g %g %g]", raw.x0, raw.y0, raw.x1, raw.y1);
		}
		else
			ui_label("Not set");
	}

	ui_scroll_panel_end(&boxes_panel);
	if (close)
		close_boxes();
}

/*
	SmokeProof: the panel of the two versions (key O, or the option -O). It
	stands on the right, so that it is plain that the versions are being
	compared, and says which of them the page is: nothing is written over
	the page itself. The window is wider by it.
*/
static void compare_fit_window(void)
{
	int want = showcompare ? compare_w : 0;
	int x, y, w, h, over, sx0, sx1;

	if (want == compare_grown)
		return;
	if (isfullscreen)
	{
		win_w = fz_maxi(win_w + want - compare_grown, 100);
		screen_span(&sx0, &sx1);
		if (sx1 > sx0 && win_w > sx1 - sx0)
			win_w = sx1 - sx0;
		if (sx1 > sx0 && win_x + win_w > sx1)
			win_x = fz_maxi(sx0, sx1 - win_w);
		compare_grown = want;
		return;
	}
	win_now(&x, &y, &w, &h);
	w += want - compare_grown;
	compare_grown = want;
	screen_span(&sx0, &sx1);
	if (sx1 > sx0 && w > sx1 - sx0)
		w = sx1 - sx0;
	over = sx1 > sx0 ? x + w - sx1 : 0;
	if (over > 0 && x > sx0)
		win_position(x - fz_mini(over, x - sx0), y);
	win_reshape(fz_maxi(w, 100), fz_maxi(h, 100));
}

/* One of the two versions: a plate in its color when it is the one shown,
 * an empty frame when it is not. */
static void compare_plate(const char *name, const char *note, int shown, unsigned int color)
{
	fz_irect area = ui_pack(0, ui.lineheight * 2 + ui.padsize * 4);
	int lw = fz_maxi(1, (int)(ui_pixels_per_point + 0.5f));
	int x = area.x0 + ui.padsize * 3;
	int y = area.y0 + ui.padsize * 2;

	if (shown)
	{
		glColorHex(color);
		glRectf(area.x0, area.y0, area.x1, area.y1);
		glColorHex(0x000000);
	}
	else
	{
		glColorHex(UI_COLOR_BORDER);
		glRectf(area.x0, area.y0, area.x1, area.y1);
		glColorHex(UI_COLOR_PANEL);
		glRectf(area.x0 + lw, area.y0 + lw, area.x1 - lw, area.y1 - lw);
		glColorHex(UI_COLOR_TEXT_GRAY);
	}
	ui_draw_string(x, y, name);
	ui_draw_string(x, y + ui.lineheight, note);
}

static void do_compare_panel(void)
{
	int old_shown = showbefore && before_doc;

	ui_layout(R, Y, NW, 0, 0);
	ui_panel_begin(compare_w, 0, ui.padsize*2, ui.padsize*2, 1);

	ui_layout(T, X, NW, ui.padsize, ui.padsize);
	ui_label("%s", ui_tr("Comparing versions"));
	ui_spacer();

	compare_plate(ui_tr("NEW"), ui_tr("the present version"), !old_shown, 0x58b0f0);
	ui_spacer();
	if (!before_doc)
		compare_plate(ui_tr("OLD"), ui_tr("none yet"), 0, 0);
	else if (old_shown && before_state < 0)
		compare_plate(ui_tr("OLD"), ui_tr("has no such page"), 1, 0xf0a020);
	else
		compare_plate(ui_tr("OLD"), ui_tr("the version opened first"), old_shown, 0xf0a020);

	ui_spacer();
	if (before_doc)
	{
		ui_label("%s", ui_tr("Tab: the other version"));
		ui_label("%s", ui_tr("Esc: the new version"));
		ui_spacer();
		ui_label("%s", ui_tr("OLD stays the same"));
		ui_label("%s", ui_tr("until the viewer quits"));
	}
	else
	{
		ui_label("%s", ui_tr("r: reload the file;"));
		ui_label("%s", ui_tr("the version opened now"));
		ui_label("%s", ui_tr("stays as the old one"));
	}
	ui_spacer();
	ui_label("%s", ui_tr("O: close this panel"));

	ui_panel_end();
}

/*
	SmokeProof: the boxes of the characters and of the figures.

	To see how the characters are set, each of them is given its box, and
	the page can be taken away so that the boxes alone are left (key X: the
	page, the page and the boxes, the boxes). A character has two boxes.
	Its body is what the type is set with: as wide as the file says the
	character is (the spacing added between characters is not part of it),
	and as tall as the font, or as the em square for the characters of
	Chinese, Japanese and Korean. Bodies that touch share a line; where
	there is space between characters, there are two lines. The ink bounds
	are where the glyph puts ink. Key K chooses: the body, the ink bounds,
	both. The images have a box of their own color, and so have the paths,
	which are many on a page with rules (key V shows and hides them).

	The boxes are collected by running the page through a device that only
	takes note of where things are, the first time they are asked for, and
	are kept in the coordinates of the page: zoom and rotation do not make
	them be collected again.
*/

typedef struct
{
	fz_quad *q;
	int len, cap;
} frame_list;

static frame_list frames_body, frames_ink, frames_image, frames_vector;
static int frames_of_before = 0;

static void frame_add(fz_context *ctx_, frame_list *list, fz_quad q)
{
	if (list->len == list->cap)
	{
		int cap = list->cap ? list->cap * 2 : 256;
		list->q = fz_realloc_array(ctx_, list->q, cap, fz_quad);
		list->cap = cap;
	}
	list->q[list->len++] = q;
}

/* The characters that are set on the em square. */
static int frame_is_cjk(int c)
{
	return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) ||
		(c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) ||
		(c >= 0xFF00 && c <= 0xFF60) || (c >= 0xFFE0 && c <= 0xFFE6) ||
		(c >= 0x1B000 && c <= 0x1B16F) || (c >= 0x20000 && c <= 0x3FFFF);
}

/*
	The body of a character is taken from what the file says, as far as it
	says it.

	Along the line, everything is the file's: where the character is put
	and how wide it is (W and DW of the font; for vertical setting W2 and
	DW2, which give each character its advance and the place of its origin
	for vertical setting). They are looked up in the fonts of the page,
	which are loaded before the page is run: the page is then drawn with
	the very same fonts.

	Across the line a PDF has no measure for a single character: the
	height of the body belongs to the font. For a font of Chinese, Japanese
	or Korean (its character collection says so, or one of its characters
	on the page is one of theirs) it is the em square: the one DW2 gives,
	when the font has it; else from Descent to Ascent of the font
	descriptor, when they are one em apart; else 0.88 above the baseline
	and 0.12 below, which is what PDF takes when nothing is said.

	For any other font the body is one em tall too: as tall as the size of
	the type, which is what a body is. Ascent and Descent of the font
	descriptor will not do: they are the lines of the ascenders and the
	descenders in some files, and the extremes of the accented capitals,
	or the measures for the spacing of the lines, in others (from 0.9 to
	1.6 em in what was looked at). Where the em stands on the baseline is
	said by the table OS/2 of the font, when the font that is embedded has
	one and its typographic ascender and descender are one em apart, as
	OpenType recommends: that is the body the font was designed on. Else
	the em is divided above and below the baseline as Ascent is to
	Descent, which is near where the fonts of the Latin script have it.
*/

typedef struct
{
	fz_font *font;
	pdf_font_desc *desc; /* borrowed from frame_descs */
	int cjk;
	float top, bottom;
} frame_font;

typedef struct
{
	pdf_font_desc *desc;
	pdf_obj *dict; /* borrowed: the document outlives the run */
} frame_desc;

static frame_font *frame_fonts;
static int frame_fonts_len, frame_fonts_cap;
static frame_desc *frame_descs;
static int frame_descs_len, frame_descs_cap;
static int frames_marking; /* the first run only notes the fonts */
static int frames_latin_designed, frames_latin_divided; /* fonts whose em is placed by OS/2, by Ascent and Descent */

static frame_font *frame_font_find(fz_context *ctx_, fz_font *font)
{
	int i;
	for (i = 0; i < frame_fonts_len; i++)
		if (frame_fonts[i].font == font)
			return &frame_fonts[i];
	if (!frames_marking)
		return NULL;
	if (frame_fonts_len == frame_fonts_cap)
	{
		int cap = frame_fonts_cap ? frame_fonts_cap * 2 : 16;
		frame_fonts = fz_realloc_array(ctx_, frame_fonts, cap, frame_font);
		frame_fonts_cap = cap;
	}
	memset(&frame_fonts[frame_fonts_len], 0, sizeof(frame_font));
	frame_fonts[frame_fonts_len].font = fz_keep_font(ctx_, font);
	return &frame_fonts[frame_fonts_len++];
}

/* The fonts in a resource dictionary, and in those of what it holds. */
static void frames_load_fonts(pdf_document *d, pdf_obj *res, int depth)
{
	static pdf_obj *kinds[2];
	pdf_obj *dict;
	int i, k, n;

	if (!pdf_is_dict(ctx, res) || depth > 8)
		return;
	if (pdf_mark_obj(ctx, res))
		return;
	fz_try(ctx)
	{
		dict = pdf_dict_get(ctx, res, PDF_NAME(Font));
		n = pdf_dict_len(ctx, dict);
		for (i = 0; i < n; i++)
		{
			pdf_obj *f = pdf_dict_get_val(ctx, dict, i);
			pdf_font_desc *desc = NULL;
			if (!pdf_is_dict(ctx, f))
				continue;
			if (pdf_name_eq(ctx, pdf_dict_get(ctx, f, PDF_NAME(Subtype)), PDF_NAME(Type3)))
			{
				frames_load_fonts(d, pdf_dict_get(ctx, f, PDF_NAME(Resources)), depth + 1);
				continue;
			}
			fz_try(ctx)
				desc = pdf_load_font(ctx, d, NULL, f);
			fz_catch(ctx)
			{
				fz_ignore_error(ctx);
				desc = NULL;
			}
			if (!desc)
				continue;
			if (frame_descs_len == frame_descs_cap)
			{
				int cap = frame_descs_cap ? frame_descs_cap * 2 : 16;
				fz_try(ctx)
					frame_descs = fz_realloc_array(ctx, frame_descs, cap, frame_desc);
				fz_catch(ctx)
				{
					pdf_drop_font(ctx, desc);
					fz_rethrow(ctx);
				}
				frame_descs_cap = cap;
			}
			frame_descs[frame_descs_len].desc = desc;
			frame_descs[frame_descs_len].dict = f;
			frame_descs_len++;
		}
		kinds[0] = PDF_NAME(XObject);
		kinds[1] = PDF_NAME(Pattern);
		for (k = 0; k < 2; k++)
		{
			dict = pdf_dict_get(ctx, res, kinds[k]);
			n = pdf_dict_len(ctx, dict);
			for (i = 0; i < n; i++)
				frames_load_fonts(d, pdf_dict_get(ctx, pdf_dict_get_val(ctx, dict, i), PDF_NAME(Resources)), depth + 1);
		}
	}
	fz_always(ctx)
		pdf_unmark_obj(ctx, res);
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static void frames_load_page_fonts(pdf_document *d, pdf_page *pp)
{
	pdf_obj *annots;
	int i, k, n;

	frames_load_fonts(d, pdf_page_resources(ctx, pp), 0);
	/* The appearances of the annotations have resources of their own. */
	annots = pdf_dict_get(ctx, pp->obj, PDF_NAME(Annots));
	n = pdf_array_len(ctx, annots);
	for (i = 0; i < n; i++)
	{
		pdf_obj *ap = pdf_dict_get(ctx, pdf_dict_get(ctx, pdf_array_get(ctx, annots, i), PDF_NAME(AP)), PDF_NAME(N));
		if (pdf_is_stream(ctx, ap))
			frames_load_fonts(d, pdf_dict_get(ctx, ap, PDF_NAME(Resources)), 1);
		else
			for (k = 0; k < pdf_dict_len(ctx, ap); k++)
				frames_load_fonts(d, pdf_dict_get(ctx, pdf_dict_get_val(ctx, ap, k), PDF_NAME(Resources)), 1);
	}
}

/* After the first run: what the body of each font is. */
static void frames_resolve_fonts(void)
{
	int i, k;
	for (i = 0; i < frame_fonts_len; i++)
	{
		frame_font *e = &frame_fonts[i];
		pdf_obj *dict = NULL, *descendant = NULL;
		const char *src = "Ascent and Descent";
		float asc = fz_font_ascender(ctx, e->font);
		float desc = fz_font_descender(ctx, e->font);

		if (asc <= desc)
		{
			asc = 0.8f;
			desc = -0.2f;
			src = "nothing said: 0.8 and -0.2";
		}
		for (k = 0; k < frame_descs_len; k++)
			if (frame_descs[k].desc->font == e->font)
			{
				e->desc = frame_descs[k].desc;
				dict = frame_descs[k].dict;
				break;
			}
		if (dict && pdf_name_eq(ctx, pdf_dict_get(ctx, dict, PDF_NAME(Subtype)), PDF_NAME(Type0)))
		{
			const char *ordering;
			descendant = pdf_array_get(ctx, pdf_dict_get(ctx, dict, PDF_NAME(DescendantFonts)), 0);
			ordering = pdf_to_text_string(ctx, pdf_dict_get(ctx, pdf_dict_get(ctx, descendant, PDF_NAME(CIDSystemInfo)), PDF_NAME(Ordering)));
			if (!strcmp(ordering, "Japan1") || !strcmp(ordering, "Japan2") || !strcmp(ordering, "GB1") ||
				!strcmp(ordering, "CNS1") || !strcmp(ordering, "Korea1") || !strcmp(ordering, "KR"))
				e->cjk = 1;
		}
		e->top = asc / (asc - desc);
		e->bottom = desc / (asc - desc);
		if (!e->cjk)
		{
			FT_Face face = fz_font_ft_face(ctx, e->font);
			TT_OS2 *os2 = face ? FT_Get_Sfnt_Table(face, FT_SFNT_OS2) : NULL;
			float ta = 0, td = 0;
			if (os2 && face->units_per_EM > 0)
			{
				ta = (float)os2->sTypoAscender / face->units_per_EM;
				td = (float)os2->sTypoDescender / face->units_per_EM;
			}
			if (os2 && ta > 0 && td <= 0 && fz_abs((ta - td) - 1) <= 0.02f)
			{
				e->top = ta;
				e->bottom = td;
				src = "one em, placed by OS/2";
				frames_latin_designed++;
			}
			else
			{
				src = "one em, divided as Ascent is to Descent";
				frames_latin_divided++;
			}
		}
		else
		{
			e->top = asc;
			e->bottom = desc;
		}
		if (e->cjk)
		{
			pdf_obj *dw2 = pdf_dict_get(ctx, descendant, PDF_NAME(DW2));
			float vy = pdf_array_get_real(ctx, dw2, 0) / 1000;
			float w1 = pdf_array_get_real(ctx, dw2, 1) / 1000;
			if (pdf_array_len(ctx, dw2) == 2 && fz_abs(w1) > 0.5f && fz_abs(w1) < 1.5f)
			{
				e->top = fz_max(vy, vy + w1);
				e->bottom = fz_min(vy, vy + w1);
				src = "the em square of DW2";
			}
			else if (fz_abs((asc - desc) - 1) <= 0.02f)
				src = "the em square of Ascent and Descent";
			else
			{
				e->top = 0.88f;
				e->bottom = -0.12f;
				src = "the em square of PDF: 0.88 and -0.12";
			}
		}
		if (time_debugging())
			fprintf(stderr, "time: frames: font %s: %s, body from %.3f to %.3f (%s; Descent %.3f, Ascent %.3f)%s\n",
				fz_font_name(ctx, e->font), e->cjk ? "CJK" : "other", e->bottom, e->top, src, desc, asc,
				e->desc ? "" : ", not a font of the PDF");
	}
}

static void frames_text(fz_context *ctx_, const fz_text *text, fz_matrix ctm)
{
	fz_text_span *span;
	int i;

	for (span = text->head; span; span = span->next)
	{
		fz_font *font = span->font;
		frame_font *e = frame_font_find(ctx_, font);

		if (frames_marking)
		{
			for (i = 0; i < span->len && !e->cjk; i++)
				if (span->items[i].gid >= 0 && frame_is_cjk(span->items[i].ucs))
					e->cjk = 1;
			continue;
		}
		if (!e)
			continue;

		for (i = 0; i < span->len; i++)
		{
			fz_text_item *it = &span->items[i];
			fz_matrix trm = span->trm;
			fz_rect r;
			float adv;

			if (it->gid < 0)
				continue;
			trm.e = it->x;
			trm.f = it->y;
			trm = fz_concat(trm, ctm);

			/* The body. The width is the one the file gives; a
			 * format that gives none leaves it to the font. */
			adv = it->adv;
			if (adv == 0)
				adv = fz_advance_glyph(ctx_, font, it->gid, span->wmode);
			if (span->wmode == 0)
			{
				r.x0 = fz_min(0, adv);
				r.x1 = fz_max(0, adv);
				r.y0 = e->bottom;
				r.y1 = e->top;
			}
			else if (e->desc)
			{
				/* Set downwards. The glyph is placed by its
				 * origin for horizontal setting; the file says
				 * where the origin for vertical setting is
				 * from there, and how far the character
				 * advances. The body hangs from that origin,
				 * as wide as the character is when it is set
				 * horizontally, half to each side. */
				pdf_vmtx v = pdf_lookup_vmtx(ctx_, e->desc, it->cid);
				pdf_hmtx h = pdf_lookup_hmtx(ctx_, e->desc, it->cid);
				float w0 = h.w / 1000.0f;
				float vx = v.x / 1000.0f, vy = v.y / 1000.0f, w1 = v.w / 1000.0f;
				if (w0 <= 0)
					w0 = 1;
				r.x0 = vx - w0 / 2;
				r.x1 = vx + w0 / 2;
				r.y0 = fz_min(vy, vy + w1);
				r.y1 = fz_max(vy, vy + w1);
			}
			else
			{
				/* Not a font of a PDF: what PDF would take. */
				float w = fz_advance_glyph(ctx_, font, it->gid, 0);
				if (w <= 0)
					w = 1;
				r.x0 = 0;
				r.x1 = w;
				r.y1 = 0.88f;
				r.y0 = 0.88f - fz_abs(adv);
			}
			if (r.x1 > r.x0 && r.y1 > r.y0)
				frame_add(ctx_, &frames_body, fz_transform_quad(fz_quad_from_rect(r), trm));

			/* Where the ink is: the bounds of the outline. (What
			 * the library keeps for a glyph is the box of the
			 * whole font when the font has many glyphs, as the
			 * Japanese ones have.) A space has none. */
			{
				fz_path *path = fz_outline_glyph(ctx_, font, it->gid, fz_identity);
				if (path)
				{
					fz_try(ctx_)
						r = fz_bound_path(ctx_, path, NULL, fz_identity);
					fz_always(ctx_)
						fz_drop_path(ctx_, path);
					fz_catch(ctx_)
						fz_rethrow(ctx_);
				}
				else
					r = fz_bound_glyph(ctx_, font, it->gid, fz_identity);
			}
			if (!fz_is_empty_rect(r) && !fz_is_infinite_rect(r) && r.x1 - r.x0 > 0.001f && r.y1 - r.y0 > 0.001f)
				frame_add(ctx_, &frames_ink, fz_transform_quad(fz_quad_from_rect(r), trm));
		}
	}
}

static void frames_fill_text(fz_context *ctx_, fz_device *dev, const fz_text *text, fz_matrix ctm, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	frames_text(ctx_, text, ctm);
}

static void frames_stroke_text(fz_context *ctx_, fz_device *dev, const fz_text *text, const fz_stroke_state *stroke, fz_matrix ctm, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	frames_text(ctx_, text, ctm);
}

static void frames_clip_text(fz_context *ctx_, fz_device *dev, const fz_text *text, fz_matrix ctm, fz_rect scissor)
{
	frames_text(ctx_, text, ctm);
}

static void frames_clip_stroke_text(fz_context *ctx_, fz_device *dev, const fz_text *text, const fz_stroke_state *stroke, fz_matrix ctm, fz_rect scissor)
{
	frames_text(ctx_, text, ctm);
}

static void frames_ignore_text(fz_context *ctx_, fz_device *dev, const fz_text *text, fz_matrix ctm)
{
	frames_text(ctx_, text, ctm);
}

static void frames_rect(fz_context *ctx_, frame_list *list, fz_rect r)
{
	if (frames_marking)
		return;
	if (!fz_is_empty_rect(r) && !fz_is_infinite_rect(r))
		frame_add(ctx_, list, fz_quad_from_rect(r));
}

static void frames_fill_path(fz_context *ctx_, fz_device *dev, const fz_path *path, int even_odd, fz_matrix ctm, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	frames_rect(ctx_, &frames_vector, fz_bound_path(ctx_, path, NULL, ctm));
}

static void frames_stroke_path(fz_context *ctx_, fz_device *dev, const fz_path *path, const fz_stroke_state *stroke, fz_matrix ctm, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	frames_rect(ctx_, &frames_vector, fz_bound_path(ctx_, path, stroke, ctm));
}

static void frames_fill_shade(fz_context *ctx_, fz_device *dev, fz_shade *shade, fz_matrix ctm, float alpha, fz_color_params cp)
{
	frames_rect(ctx_, &frames_vector, fz_bound_shade(ctx_, shade, ctm));
}

/* An image is the unit square, placed by the matrix: turned, it keeps its
 * own four corners. */
static void frames_fill_image(fz_context *ctx_, fz_device *dev, fz_image *image, fz_matrix ctm, float alpha, fz_color_params cp)
{
	if (!frames_marking)
		frame_add(ctx_, &frames_image, fz_transform_quad(fz_quad_from_rect(fz_unit_rect), ctm));
}

static void frames_fill_image_mask(fz_context *ctx_, fz_device *dev, fz_image *image, fz_matrix ctm, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	if (!frames_marking)
		frame_add(ctx_, &frames_image, fz_transform_quad(fz_quad_from_rect(fz_unit_rect), ctm));
}

static void frames_collect(void)
{
	int of_before = showbefore && before_doc;
	fz_device *dev = NULL;
	fz_page *other = NULL;
	int t0 = glutGet(GLUT_ELAPSED_TIME);

	if (frames_valid && frames_of_before == of_before)
		return;

	fz_var(dev);
	fz_var(other);

	frames_body.len = frames_ink.len = frames_image.len = frames_vector.len = 0;
	frames_valid = 1;
	frames_of_before = of_before;

	fz_try(ctx)
	{
		fz_page *p = fzpage;
		if (of_before)
		{
			int n = fz_page_number_from_location(ctx, doc, currentpage);
			if (n < fz_count_pages(ctx, before_doc))
				p = other = fz_load_page(ctx, before_doc, n);
			else
				p = NULL;
		}
		if (p)
		{
			pdf_document *pd = pdf_specifics(ctx, of_before ? before_doc : doc);
			if (pd)
				frames_load_page_fonts(pd, pdf_page_from_fz_page(ctx, p));
			frames_latin_designed = frames_latin_divided = 0;

			/* Once for the fonts that are used, and what their
			 * characters are; then for the boxes. */
			dev = fz_new_derived_device(ctx, fz_device);
			dev->fill_text = frames_fill_text;
			dev->stroke_text = frames_stroke_text;
			dev->clip_text = frames_clip_text;
			dev->clip_stroke_text = frames_clip_stroke_text;
			dev->ignore_text = frames_ignore_text;
			frames_marking = 1;
			fz_run_page(ctx, p, dev, fz_identity, NULL);
			fz_close_device(ctx, dev);
			fz_drop_device(ctx, dev);
			dev = NULL;
			frames_marking = 0;
			frames_resolve_fonts();

			dev = fz_new_derived_device(ctx, fz_device);
			dev->fill_text = frames_fill_text;
			dev->stroke_text = frames_stroke_text;
			dev->clip_text = frames_clip_text;
			dev->clip_stroke_text = frames_clip_stroke_text;
			dev->ignore_text = frames_ignore_text;
			dev->fill_path = frames_fill_path;
			dev->stroke_path = frames_stroke_path;
			dev->fill_shade = frames_fill_shade;
			dev->fill_image = frames_fill_image;
			dev->fill_image_mask = frames_fill_image_mask;
			fz_run_page(ctx, p, dev, fz_identity, NULL);
			fz_close_device(ctx, dev);
		}
	}
	fz_always(ctx)
	{
		int i;
		frames_marking = 0;
		fz_drop_device(ctx, dev);
		for (i = 0; i < frame_fonts_len; i++)
			fz_drop_font(ctx, frame_fonts[i].font);
		frame_fonts_len = 0;
		for (i = 0; i < frame_descs_len; i++)
			pdf_drop_font(ctx, frame_descs[i].desc);
		frame_descs_len = 0;
		fz_drop_page(ctx, other);
	}
	fz_catch(ctx)
		fz_report_error(ctx);

	if (time_debugging())
		fprintf(stderr, "time: frames: %d ms: %d bodies, %d ink bounds, %d images, %d paths\n",
			glutGet(GLUT_ELAPSED_TIME) - t0, frames_body.len, frames_ink.len, frames_image.len, frames_vector.len);
}

#define FRAME_COLOR_BODY 0x2070e0
#define FRAME_COLOR_INK 0xe02080
#define FRAME_COLOR_IMAGE 0x109040
#define FRAME_COLOR_VECTOR 0xe08000

/* One pixel of the screen, on the centers of the pixels, like the lines of
 * the page boxes: two bodies that touch put their sides on the same pixels. */
static void frames_draw(frame_list *list, unsigned int color)
{
	int i;
	if (list->len == 0)
		return;
	glColorHex(color);
	glBegin(GL_LINES);
	for (i = 0; i < list->len; i++)
	{
		fz_quad q = fz_transform_quad(list->q[i], view_page_ctm);
		fz_point v[4];
		int k;
		v[0] = q.ul; v[1] = q.ur; v[2] = q.lr; v[3] = q.ll;
		for (k = 0; k < 4; k++)
		{
			v[k].x = floorf(v[k].x) + 0.5f;
			v[k].y = floorf(v[k].y) + 0.5f;
		}
		for (k = 0; k < 4; k++)
		{
			glVertex2f(v[k].x, v[k].y);
			glVertex2f(v[(k + 1) & 3].x, v[(k + 1) & 3].y);
		}
	}
	glEnd();
}

static void do_page_frames(void)
{
	frames_collect();
	glLineWidth(1);
	if (frames_vectors)
		frames_draw(&frames_vector, FRAME_COLOR_VECTOR);
	frames_draw(&frames_image, FRAME_COLOR_IMAGE);
	if (frames_kind != 1)
		frames_draw(&frames_body, FRAME_COLOR_BODY);
	if (frames_kind != 0)
		frames_draw(&frames_ink, FRAME_COLOR_INK);
}

/* The window is wider by the panel, as it is for the two versions. */
static void frames_fit_window(void)
{
	int want = showframes ? frames_w : 0;
	int x, y, w, h, over, sx0, sx1;

	if (want == frames_grown)
		return;
	if (isfullscreen)
	{
		win_w = fz_maxi(win_w + want - frames_grown, 100);
		screen_span(&sx0, &sx1);
		if (sx1 > sx0 && win_w > sx1 - sx0)
			win_w = sx1 - sx0;
		if (sx1 > sx0 && win_x + win_w > sx1)
			win_x = fz_maxi(sx0, sx1 - win_w);
		frames_grown = want;
		return;
	}
	win_now(&x, &y, &w, &h);
	w += want - frames_grown;
	frames_grown = want;
	screen_span(&sx0, &sx1);
	if (sx1 > sx0 && w > sx1 - sx0)
		w = sx1 - sx0;
	over = sx1 > sx0 ? x + w - sx1 : 0;
	if (over > 0 && x > sx0)
		win_position(x - fz_mini(over, x - sx0), y);
	win_reshape(fz_maxi(w, 100), fz_maxi(h, 100));
}

/* A line of the panel: the color of the lines, what they are, how many. */
static void frames_legend(unsigned int color, const char *name, int count, int shown)
{
	fz_irect area = ui_pack(0, ui.lineheight);
	int lw = fz_maxi(1, (int)(ui_pixels_per_point + 0.5f));
	int side = ui.lineheight - ui.padsize * 2;
	int x = area.x0 + ui.padsize;
	int y = area.y0 + (ui.lineheight - side) / 2;
	char buf[100];

	if (shown)
	{
		glColorHex(color);
		glRectf(x, y, x + side, y + side);
		glColorHex(UI_COLOR_PANEL);
		glRectf(x + lw, y + lw, x + side - lw, y + side - lw);
	}
	glColorHex(shown ? UI_COLOR_TEXT_FG : UI_COLOR_TEXT_GRAY);
	if (shown)
		fz_snprintf(buf, sizeof buf, ui_tr("%s: %d"), name, count);
	else
		fz_snprintf(buf, sizeof buf, ui_tr("%s: %s"), name, ui_tr("not shown"));
	ui_draw_string(x + side + ui.padsize * 2, area.y0, buf);
}

static void do_frames_panel(void)
{
	ui_layout(R, Y, NW, 0, 0);
	ui_panel_begin(frames_w, 0, ui.padsize*2, ui.padsize*2, 1);

	ui_layout(T, X, NW, ui.padsize, ui.padsize);
	ui_label("%s", ui_tr("Boxes of characters and figures"));
	ui_spacer();
	ui_label("%s", showframes == 2 ? ui_tr("Shown: the boxes only") : ui_tr("Shown: the page and the boxes"));
	ui_spacer();
	frames_legend(FRAME_COLOR_BODY, ui_tr("Body"), frames_body.len, frames_kind != 1);
	if (frames_kind != 1 && frames_latin_designed + frames_latin_divided > 0)
	{
		/* Where the em of the fonts that are not Japanese stands. */
		glColorHex(UI_COLOR_TEXT_GRAY);
		if (frames_latin_designed > 0)
			ui_label(ui_tr("  Latin, em by OS/2: %d fonts"), frames_latin_designed);
		if (frames_latin_divided > 0)
			ui_label(ui_tr("  Latin, em by Ascent: %d fonts"), frames_latin_divided);
	}
	frames_legend(FRAME_COLOR_INK, ui_tr("Ink bounds"), frames_ink.len, frames_kind != 0);
	frames_legend(FRAME_COLOR_IMAGE, ui_tr("Images"), frames_image.len, 1);
	frames_legend(FRAME_COLOR_VECTOR, ui_tr("Paths"), frames_vector.len, frames_vectors);
	ui_spacer();
	ui_label("%s", ui_tr("X: page, page and boxes, boxes"));
	ui_label("%s", ui_tr("K: body, ink bounds, both"));
	ui_label("%s", ui_tr("V: the boxes of the paths"));
	ui_label("%s", ui_tr("Esc: close this panel"));

	ui_panel_end();
}

/* The lines over the page. */
static void do_page_boxes(void)
{
	fz_rect drawn[nelem(page_boxes)];
	int ndrawn = 0;
	int k, j;

	if (!fzpage)
		return;

	/* One pixel of the screen, however large the interface is scaled, on
	 * the centers of the pixels: a line that falls between two rows of
	 * pixels is spread over both and looks twice as thick. The line lies
	 * just inside its box, so that the one of the MediaBox is on the page. */
	glLineWidth(1);
	for (k = 0; k < (int)nelem(page_boxes_order); k++)
	{
		int i = page_boxes_order[k];
		fz_rect r;
		int same = 0;

		if (!page_box_shown(i) || !page_box_is_set(i, NULL))
			continue;

		r = fz_transform_rect(fz_bound_page_box(ctx, fzpage, page_boxes[i].type), view_page_ctm);

		/* A box that lies on one already drawn is dashed, so that the
		 * colors of both show. */
		for (j = 0; j < ndrawn; j++)
			if (fabsf(r.x0 - drawn[j].x0) < 1 && fabsf(r.y0 - drawn[j].y0) < 1 &&
				fabsf(r.x1 - drawn[j].x1) < 1 && fabsf(r.y1 - drawn[j].y1) < 1)
				same = 1;
		drawn[ndrawn++] = r;

		if (same)
		{
			glEnable(GL_LINE_STIPPLE);
			glLineStipple((int)fz_max(1, ui.scale * 2), 0x00FF);
		}
		glColor4f(page_boxes[i].r, page_boxes[i].g, page_boxes[i].b, 1);
		glBegin(GL_LINES);
		{
			float x0 = floorf(r.x0) + 0.5f, y0 = floorf(r.y0) + 0.5f;
			float x1 = ceilf(r.x1) - 0.5f, y1 = ceilf(r.y1) - 0.5f;
			/* The horizontal ones reach over the corners. */
			glVertex2f(x0 - 0.5f, y0); glVertex2f(x1 + 0.5f, y0);
			glVertex2f(x0 - 0.5f, y1); glVertex2f(x1 + 0.5f, y1);
			glVertex2f(x0, y0 + 0.5f); glVertex2f(x0, y1 - 0.5f);
			glVertex2f(x1, y0 + 0.5f); glVertex2f(x1, y1 - 0.5f);
		}
		glEnd();
		if (same)
			glDisable(GL_LINE_STIPPLE);
	}
	glLineWidth(1);
}

static int dbg_page_x, dbg_page_y;

static void do_canvas(void)
{
	static int saved_scroll_x = 0;
	static int saved_scroll_y = 0;
	static int saved_ui_x = 0;
	static int saved_ui_y = 0;
	fz_irect area;
	int page_x, page_y;
	int base_x, base_y;
	struct spread_geom g;
	int other_shown = 0;
	fz_irect other_area = fz_empty_irect;

	tooltip = NULL;

	ui_layout(ALL, BOTH, NW, 0, 0);
	area = ui_pack(0, 0);

	/* SmokeProof: a panel opens or closes with a change of the size of the
	 * window, and GLUT makes that change only when it next handles the
	 * events. Until then the window is as it was, and so is the room of
	 * the page: laid out for the panel that is not there yet, or without
	 * the one that still is, the page would shrink or jump for one frame.
	 * The room of the page is the same before and after the change. */
	{
		static fz_irect steady;
		static int have_steady = 0;
		if (have_steady && !isfullscreen && win_waiting())
		{
			area = steady;
			glColorHex(UI_COLOR_CANVAS);
			glRectf(area.x0, area.y0, area.x1, area.y1);
		}
		else
		{
			steady = area;
			have_steady = 1;
		}
	}

	ui_pack_push(area);
	glScissor(area.x0, ui.window_h-area.y1, area.x1-area.x0, area.y1-area.y0);
	glEnable(GL_SCISSOR_TEST);

	canvas_x = area.x0;
	canvas_y = area.y0;
	canvas_w = area.x1 - area.x0;
	canvas_h = area.y1 - area.y0;

	if (ui_mouse_inside(area))
	{
		ui.hot = doc;
		if (!ui.active && ui.middle)
		{
			ui.active = doc;
			saved_scroll_x = scroll_x;
			saved_scroll_y = scroll_y;
			saved_ui_x = ui.x;
			saved_ui_y = ui.y;
		}
	}

	if (ui.hot == doc)
	{
		if (ui.mod == 0)
		{
			scroll_x -= ui_wheel_x();
			scroll_y -= ui_wheel_y();
		}
		else if (ui.mod == GLUT_ACTIVE_CTRL)
		{
			if (ui.scroll_y > 0) set_zoom(zoom_in(currentzoom), ui.x, ui.y);
			if (ui.scroll_y < 0) set_zoom(zoom_out(currentzoom), ui.x, ui.y);
		}
	}

	spread_settle(0);
	render_page_if_changed();
	render_before_if_changed();
	render_other_if_changed();

	if (ui.active == doc)
	{
		scroll_x = saved_scroll_x + saved_ui_x - ui.x;
		scroll_y = saved_scroll_y + saved_ui_y - ui.y;
	}

	/* SmokeProof: what is laid out and scrolled is the page, or the two
	 * pages of the spread together. */
	spread_geometry(&g);

	if (g.w <= canvas_w)
	{
		scroll_x = 0;
		base_x = canvas_x + (canvas_w - g.w) / 2;
	}
	else
	{
		scroll_x = fz_clamp(scroll_x, 0, g.w - canvas_w);
		base_x = canvas_x - scroll_x;
	}

	if (g.h <= canvas_h)
	{
		scroll_y = 0;
		base_y = canvas_y + (canvas_h - g.h) / 2;
	}
	else
	{
		scroll_y = fz_clamp(scroll_y, 0, g.h - canvas_h);
		base_y = canvas_y - scroll_y;
	}

	page_x = base_x + g.x;
	page_y = base_y + g.y;

	view_page_ctm = draw_page_ctm;
	view_page_ctm.e += page_x;
	view_page_ctm.f += page_y;
	view_page_inv_ctm = fz_invert_matrix(view_page_ctm);
	view_page_bounds = fz_transform_rect(page_bounds, view_page_ctm);
	view_page_area = fz_irect_from_rect(view_page_bounds);

	dbg_page_x = page_x;
	dbg_page_y = page_y;
	/* SmokeProof: the version opened first, where the page shown
	 * would be. Nothing is written over the page: the panel on the right
	 * says which of the two is shown. */
	if (showframes == 2)
	{
		/* The boxes alone, on the paper. */
		glColorHex(0xffffff);
		glRectf(page_x, page_y, page_x + page_tex.w, page_y + page_tex.h);
	}
	else if (showbefore && before_doc)
	{
		if (before_state > 0)
			ui_draw_image(&before_tex, page_x, page_y);
	}
	else
		ui_draw_image(&page_tex, page_x, page_y);

	/* SmokeProof: the page beside it, of the same version. */
	if (spread_shown && other_number >= 0)
	{
		int ox = base_x + g.ox, oy = base_y + g.oy;
		if (showbefore && before_doc)
		{
			if (other_before_state > 0)
			{
				ui_draw_image(&other_before_tex, ox, oy);
				other_shown = 1;
			}
		}
		else if (other_state > 0)
		{
			ui_draw_image(&other_tex, ox, oy);
			other_shown = 1;
		}
		other_area = fz_make_irect(ox, oy, ox + g.ow, oy + g.oh);

		/* A click on it makes it the page shown. The button that
		 * did so does nothing else until it is let go. */
		if (!search_active && !ui.active && (ui.down || ui.right) &&
			ui_mouse_inside(area) && ui_mouse_inside(other_area) && !ui_mouse_inside(view_page_area))
		{
			ui.active = &other_tex;
			currentpage = fz_location_from_page_number(ctx, doc, other_number);
		}
	}

	if (showframes)
		do_page_frames();

	if (showboxes)
	{
		do_page_boxes();
		/* The boxes of the page beside it, of the present version
		 * as those of the page shown are. */
		if (other_shown && other_page)
		{
			fz_page *shown = fzpage;
			fz_matrix shown_ctm = view_page_ctm;
			fz_rect b = fz_bound_page_box(ctx, other_page, currentbox);
			fzpage = other_page;
			view_page_ctm = fz_transform_page(b, currentzoom, currentrotate);
			view_page_ctm.e += other_area.x0;
			view_page_ctm.f += other_area.y0;
			fz_try(ctx)
				do_page_boxes();
			fz_always(ctx)
			{
				fzpage = shown;
				view_page_ctm = shown_ctm;
			}
			fz_catch(ctx)
				fz_rethrow(ctx);
		}
	}

	if (search_none && (ui.key || ui.down || ui.middle || ui.right || showsearch))
		search_none = 0;
	if (search_none && !search_active && search_needle)
	{
		ui_layout(T, X, NW, 0, 0);
		ui_panel_begin(0, ui.gridsize + ui.padsize*4, ui.padsize*2, ui.padsize*2, 1);
		ui_layout(L, NONE, W, ui.padsize, 0);
		ui_label("Not found: %s", search_needle);
		ui_panel_end();
	}

	if (search_active && glutGet(GLUT_ELAPSED_TIME) - search_since >= 1000)
	{
		int chapters = fz_count_chapters(ctx, doc);
		ui_layout(T, X, NW, 0, 0);
		ui_panel_begin(0, ui.gridsize + ui.padsize*4, ui.padsize*2, ui.padsize*2, 1);
		ui_layout(L, NONE, W, ui.padsize, 0);
		if (chapters == 1 && search_page.chapter == 0)
			ui_label("Searching page %d...", search_page.page);
		else
			ui_label("Searching chapter %d page %d...", search_page.chapter, search_page.page);
		ui_panel_end();
	}
	else if (!search_active)
	{
		if (showinspect)
			do_inspect_canvas(area);
		else
		{
			if (pdf)
			{
				do_annotate_canvas(area);
				do_widget_canvas(area);
			}
			do_links(links);
		}
		do_page_selection();

		if (eqloc(search_hit_page, currentpage) && search_hit_count > 0)
			do_search_hits();
	}

	if (showsearch)
	{
		int search_ignore_case = !!(search_options & FZ_SEARCH_IGNORE_CASE);
		int search_ignore_diacritics = !!(search_options & FZ_SEARCH_IGNORE_DIACRITICS);
		int search_regexp = !!(search_options & FZ_SEARCH_REGEXP);

		ui_layout(T, X, NW, 0, 0);
		ui_panel_begin(0, ui.gridsize + ui.padsize*4, ui.padsize*2, ui.padsize*2, 1);
		ui_layout(L, NONE, W, ui.padsize, 0);
		ui_label("Search:");
		ui_layout(ALL, X, E, ui.padsize, 0);
		if (ui_input(&search_input, 0, 1) == UI_INPUT_ACCEPT)
		{
			showsearch = 0;
			search_page = fz_make_location(-1, -1);
			if (search_needle)
			{
				fz_free(ctx, search_needle);
				search_needle = NULL;
			}
			if (search_input.end > search_input.text)
			{
				search_needle = fz_strdup(ctx, search_input.text);
				search_active = 1;
				search_page = currentpage;
				search_origin = search_page;
				search_since = glutGet(GLUT_ELAPSED_TIME);
				search_none = 0;
			}
		}
		ui_panel_end();

		ui_panel_begin(0, ui.gridsize + ui.padsize*4, ui.padsize*2, ui.padsize*2, 1);
		ui_layout(L, NONE, W, ui.padsize, 0);

		// put focus back to search text field after toggling these checkboxes
		if (ui_checkbox("Ignore case", &search_ignore_case))
			ui.focus = &search_input;
		if (ui_checkbox("Ignore diacritics", &search_ignore_diacritics))
			ui.focus = &search_input;
		if (ui_checkbox("Regexp", &search_regexp))
			ui.focus = &search_input;

		search_options = FZ_SEARCH_EXACT;
		if (search_ignore_case)
			search_options |= FZ_SEARCH_IGNORE_CASE;
		if (search_ignore_diacritics)
			search_options |= FZ_SEARCH_IGNORE_DIACRITICS;
		if (search_regexp)
			search_options |= FZ_SEARCH_REGEXP | FZ_SEARCH_KEEP_PARAGRAPHS;

		ui_panel_end();
	}

	if (!tooltip && showcoord)
	{
		do_coord_tooltip();
	}

	if (tooltip)
	{
		ui_layout(B, X, N, 0, 0);
		ui_panel_begin(0, ui.gridsize, ui.padsize*2, ui.padsize*2, 1);
		ui_layout(L, NONE, W, ui.padsize, 0);
		ui_label("%s", tooltip);
		ui_panel_end();
	}

	ui_pack_pop();
	glDisable(GL_SCISSOR_TEST);
}

void do_main(void)
{
	if (time_debugging())
	{
		static int last;
		int now = glutGet(GLUT_ELAPSED_TIME);
		struct timeval tv;
		gettimeofday(&tv, NULL);
		fprintf(stderr, "time: frame @%ld (+%d ms), window %d x %d, key %d\n", (long)((tv.tv_sec % 100000) * 1000 + tv.tv_usec / 1000), now - last, ui.window_w, ui.window_h, ui.key);
		last = now;
	}
	if (search_active)
	{
		int start_time = glutGet(GLUT_ELAPSED_TIME);

		if (ui.key == KEY_ESCAPE)
			search_active = 0;

		/* ignore events during search */
		ui.key = ui.mod = ui.plain = 0;
		ui.down = ui.middle = ui.right = 0;

		while (search_active && glutGet(GLUT_ELAPSED_TIME) < start_time + 200)
		{
			fz_try(ctx)
			{
				search_hit_count = fz_match_chapter_page_number(ctx, doc,
					search_page.chapter, search_page.page,
					search_needle,
					NULL, search_hit_quads, nelem(search_hit_quads), search_options);
				trace_action("hits = doc.loadPage(%d).search(%q);\n", fz_page_number_from_location(ctx, doc, search_page), search_needle);
				trace_action("print('Search page %d:', repr(%q), hits.length, repr(hits));\n", fz_page_number_from_location(ctx, doc, search_page), search_needle);
				if (search_hit_count)
				{
					float search_hit_x = search_hit_quads[0].ul.x;
					float search_hit_y = search_hit_quads[0].ul.y;
					search_active = 0;
					search_hit_page = search_page;
					jump_to_location_xy(search_hit_page, search_hit_x, search_hit_y);
				}
				else
				{
					fz_location next = search_step(search_page);
					if (eqloc(next, search_origin))
					{
						search_active = 0; /* all the way round, and nothing */
						search_none = 1;
						glutPostRedisplay();
					}
					else
						search_page = next;
				}
			}
			fz_catch(ctx)
			{
				// ignore invalid regexp input
				fz_rethrow_unless(ctx, FZ_ERROR_ARGUMENT);
				ui_show_warning_dialog("%s", fz_convert_error(ctx, NULL));
				search_active = 0;
			}
		}

		/* keep searching later */
		if (search_active)
			glutPostRedisplay();
	}

	do_app();

	if (showoutline)
		do_outline(outline);
	else if (showundo)
		do_undo();
	else if (showlayers)
		do_layers();
	if (showoutline || showundo || showlayers)
		ui_splitter(&outline_start_x, &outline_w, 6*ui.gridsize, 20*ui.gridsize, R);

	if (inspect_goto >= 0)
	{
		jump_to_page(inspect_goto);
		inspect_goto = -1;
	}

	check_actual_size();

	if (!eqloc(oldpage, currentpage) || oldseparations != currentseparations || oldicc != currenticc)
	{
		load_page();
		update_title();
	}

	/* SmokeProof: the two versions, outermost on the right. */
	compare_fit_window();
	if (showcompare)
		do_compare_panel();

	/* The boxes of the characters and of the figures, next to them. */
	frames_fit_window();
	if (showframes)
	{
		frames_collect(); /* the panel says how many there are */
		do_frames_panel();
	}

	if (showinspect)
	{
		int close = 0;
		ui_layout(R, BOTH, NW, 0, 0);
		ui_scroll_panel_begin(&right_panel, inspect_w, ui.padsize*2, ui.padsize*2, 10 * ui.lineheight);
		ui_layout(T, X, NW, ui.padsize, ui.padsize);
		close = ui_button("Close panel (Esc)");
		do_inspect_panel();
		ui_scroll_panel_end(&right_panel);
		if (close)
			close_inspect();
	}
	else if (showprefs)
	{
		int close = 0;
		ui_layout(R, BOTH, NW, 0, 0);
		ui_scroll_panel_begin(&right_panel, prefs_w, ui.padsize*2, ui.padsize*2, 0);
		ui_layout(T, X, NW, ui.padsize, ui.padsize);
		close = ui_button("Close panel (Esc)");
		do_prefs_panel();
		ui_scroll_panel_end(&right_panel);
		if (close)
			close_prefs();
		prefs_apply_size();
	}
	else if (showannotate)
	{
		int close = 0;
		ui_layout(R, BOTH, NW, 0, 0);
		ui_scroll_panel_begin(&right_panel, annotate_w, ui.padsize*2, ui.padsize*2, 0);
		/* SmokeProof: the way back to the window alone. */
		ui_layout(T, X, NW, ui.padsize, ui.padsize);
		close = ui_button("Close panel (Esc)");
		if (showannotate == ANNOTATE_MODE_NORMAL)
			do_annotate_panel();
		else
			do_redact_panel();
		ui_scroll_panel_end(&right_panel);
		if (close)
		{
			ui_select_annot(NULL);
			close_annotate();
		}
	}

#if FZ_ENABLE_JS
	if (showconsole)
	{
		do_console();
		ui_splitter(&console_start_y, &console_h, 6*ui.lineheight, 25*ui.lineheight, T);
	}
#endif

	if (showboxes)
	{
		boxes_changed(currentbox); /* at the start, with -b */
		do_boxes_panel();
	}

	/* SmokeProof: the window as tall as the panels on the right need. */
	panel_fit_height();

	/* The height the window gained for them is not the page's: the page
	 * stays where it was, as large as it was. */
	if (panel_grown_h > 0 && !isfullscreen)
		ui.cavity->y1 = fz_maxi(ui.cavity->y0, ui.cavity->y1 - panel_grown_h);

	do_canvas();

	if (time_debugging())
		fprintf(stderr, "time:   canvas %d,%d %d x %d, page at %d,%d, panel %d high, grown %d x %d%s\n",
			canvas_x, canvas_y, canvas_w, canvas_h, dbg_page_x, dbg_page_y, right_panel.content_h,
			inspect_grown, panel_grown_h, win_waiting() ? ", waiting" : "");
	if (time_debugging() && showcompare)
		fprintf(stderr, "time:   shown: %s\n", showbefore && before_doc ? (before_state > 0 ? "the version opened first" : "no such page in the version opened first") : "the present version");

	if (pdf)
	{
		if (document_shown_as_dirty != pdf_has_unsaved_changes(ctx, pdf))
			update_title();
	}
}

void run_main_loop(void)
{
	if (currentinvert)
		glClearColor(0, 0, 0, 1);
	else
		glClearColor(((UI_COLOR_CANVAS >> 16) & 255) / 255.0f, ((UI_COLOR_CANVAS >> 8) & 255) / 255.0f, (UI_COLOR_CANVAS & 255) / 255.0f, 1); /* SmokeProof: darker */
	ui_begin();
	fz_try(ctx)
	{
		if (ui.dialog)
			ui.dialog();
		else
			do_main();
	}
	fz_catch(ctx)
	{
		ui_show_error_dialog("%s", fz_caught_message(ctx));
		fz_report_error(ctx);
	}
	ui_end();
}

/* SmokeProof: the window has moved to a screen that is finer or coarser by this
 * factor. Every size kept in pixels follows, and so does the resolution of
 * the page, so that everything stays as large as it was. */
void ui_density_changed(float factor)
{
	annotate_w = (int)(annotate_w * factor);
	inspect_w = (int)(inspect_w * factor);
	prefs_w = (int)(prefs_w * factor);
	boxes_w = (int)(boxes_w * factor);
	compare_w = (int)(compare_w * factor);
	frames_w = (int)(frames_w * factor);
	outline_w = (int)(outline_w * factor);
#if FZ_ENABLE_JS
	console_h = (int)(console_h * factor);
#endif
	inspect_grown = (int)(inspect_grown * factor);
	inspect_moved = (int)(inspect_moved * factor);
	panel_grown_h = (int)(panel_grown_h * factor);
	panel_moved_y = (int)(panel_moved_y * factor);
	right_panel.content_h = 0;
	boxes_panel.content_h = 0;
	panel_needed = -1;
	boxes_grown = (int)(boxes_grown * factor);
	compare_grown = (int)(compare_grown * factor);
	frames_grown = (int)(frames_grown * factor);
	win_x = (int)(win_x * factor);
	win_y = (int)(win_y * factor);
	win_w = (int)(win_w * factor);
	win_h = (int)(win_h * factor);
	scroll_x = (int)(scroll_x * factor);
	scroll_y = (int)(scroll_y * factor);
	screen_w = ui_glut_get(GLUT_SCREEN_WIDTH) - (int)(SCREEN_FURNITURE_W * ui_pixels_per_point);
	screen_h = ui_glut_get(GLUT_SCREEN_HEIGHT) - (int)(SCREEN_FURNITURE_H * ui_pixels_per_point);
	if (actualsize)
	{
		/* The size on the screen is what is kept, not the zoom. */
		float ppi = actual_size_ppi();
		if (ppi > 0)
			actual_ppi = ppi;
		currentzoom = actual_ppi;
		actual_before *= factor;
		if (doc)
			update_title();
	}
	else
		currentzoom = fz_clamp(currentzoom * factor, MINRES, MAXRES);
}

static void usage(const char *argv0)
{
	fprintf(stderr, "smokeproof-gl version %s\n", SMOKEPROOF_VERSION_TEXT("mupdf-gl"));
	fprintf(stderr, "usage: %s [options] document [page]\n", argv0);
	fprintf(stderr, "\t-p -\tpassword\n");
	fprintf(stderr, "\t-r -\tresolution\n");
	fprintf(stderr, "\t-c -\tdisplay ICC profile\n");
	fprintf(stderr, "\t-b -\toutline this page box over the whole page (all, TrimBox, CropBox, BleedBox, ArtBox, or MediaBox)\n");
	fprintf(stderr, "\t-I\tinvert colors\n");
	fprintf(stderr, "\t-W -\tpage width for EPUB layout\n");
	fprintf(stderr, "\t-H -\tpage height for EPUB layout\n");
	fprintf(stderr, "\t-S -\tfont size for EPUB layout\n");
	fprintf(stderr, "\t-U -\tuser style sheet for EPUB layout\n");
	fprintf(stderr, "\t-X\tdisable document styles for EPUB layout\n");
	fprintf(stderr, "\t-J\tdisable javascript in PDF forms\n");
	fprintf(stderr, "\t-A -\tset anti-aliasing level (0-8,9,10)\n");
	fprintf(stderr, "\t-B -\tset black tint color (default: 303030)\n");
	fprintf(stderr, "\t-C -\tset white tint color (default: FFFFF0)\n");
	fprintf(stderr, "\t-Y -\tset the UI scaling factor\n");
	fprintf(stderr, "\t-P\tshow the page at its actual size, as large as on paper\n");
	fprintf(stderr, "\t-D -\tthe resolution of the screen in pixels per inch, for -P, if measured\n");
	fprintf(stderr, "\t-O\tshow the panel of the two versions from the start (key O; SMOKEPROOF_COMPARE=1 does the same): after a reload of a file that has changed, Tab shows the version opened first and the present one in turn\n");
	fprintf(stderr, "\t-L -\tlanguage of the interface: ja or en (default: Japanese in a Japanese environment, else English)\n");
	fprintf(stderr, "\t-R -\tenable reflow and set the text extraction options\n");
	fprintf(stderr, "\t--external-access\tallow access to directory containing file for external resources\n");
	fprintf(stderr, "\t\t\texample: -R dehyphenate,preserve-images\n");
	fprintf(stderr, "\t-f\tstart in fullscreen mode\n");
	exit(1);
}

static void version(void)
{
	fprintf(stderr, "smokeproof-gl version %s\n", SMOKEPROOF_VERSION_TEXT("mupdf-gl"));
	exit(1);
}

static int document_filter(const char *fname)
{
	return !!fz_recognize_document(ctx, fname);
}

/* SmokeProof: a page larger than the screen is made to fit it, as it is when
 * the viewer is started with the name of a document. */
static void fit_first_page_to_screen(void)
{
	float sx = 1, sy = 1;
	fz_irect area;

	if (!fzpage)
		return;
	if (screen_w > 0 && page_tex.w > screen_w)
		sx = (float)screen_w / page_tex.w;
	if (screen_h > 0 && page_tex.h > screen_h)
		sy = (float)screen_h / page_tex.h;
	if (sy < sx)
		sx = sy;
	if (sx >= 1)
		return;
	currentzoom *= sx;
	oldzoom = currentzoom;
	page_bounds = fz_bound_page_box(ctx, fzpage, currentbox);
	transform_page();
	area = fz_irect_from_rect(draw_page_bounds);
	page_tex.w = area.x1 - area.x0;
	page_tex.h = area.y1 - area.y0;
}

/* SmokeProof: a document that macOS asks the viewer to open (gl-mac.c). The
 * viewer that has none yet takes it, in place of the one it is asking for;
 * otherwise another viewer is started for it. */
static char open_pending[PATH_MAX];

void ui_open_from_system(const char *path)
{
	char asked[PATH_MAX], have[PATH_MAX];

	if (!doc && !filename[0] && !open_pending[0] && ui.dialog)
	{
		fz_strlcpy(open_pending, path, sizeof open_pending);
		ui_invalidate();
		return;
	}
	/* The document that this viewer shows, or is about to show, is not
	 * opened a second time. */
	if (fz_realpath(path, asked))
	{
		if (filename[0] && fz_realpath(filename, have) && !strcmp(asked, have))
			return;
		if (open_pending[0] && fz_realpath(open_pending, have) && !strcmp(asked, have))
			return;
	}
	ui_mac_spawn_viewer(path);
}

/* An entry of the menu bar: what its key does. */
void ui_menu_command(int command)
{
	if (command == UI_MENU_OPEN)
		ui_mac_spawn_viewer(NULL);
	else if (command == UI_MENU_QUIT)
	{
		if (doc && !ui.dialog)
			quit();
		else if (ui.dialog != quit_dialog)
			glutLeaveMainLoop();
		ui_invalidate();
	}
	else if (command > 0 && doc && !ui.dialog && !ui.focus)
		ui_unicode_key(command);
}

static void do_open_document_dialog(void)
{
	int chosen = 0;
	if (open_pending[0])
	{
		fz_strlcpy(filename, open_pending, sizeof filename);
		open_pending[0] = 0;
		chosen = 1;
	}
	if (chosen || ui_open_file(filename, "Select a document to open:"))
	{
		ui.dialog = NULL;
		if (filename[0] == 0)
			glutLeaveMainLoop();
		else
		{
			load_document();
			if (doc)
			{
				if (reflow_options)
					reflow_document();
				load_page();
				fit_first_page_to_screen();
				shrinkwrap();
				update_title();
			}
		}
	}
}

static void cleanup(void)
{
	save_history();
	fz_try(ctx)
		save_accelerator();
	fz_catch(ctx)
		fz_warn(ctx, "cannot save accelerator file");

	ui_finish();

	fz_free(ctx, layout_css_data);

	fz_drop_pixmap(ctx, page_contents);
	page_contents = NULL;
#ifndef NDEBUG
	if (fz_atoi(getenv("FZ_DEBUG_STORE")))
		fz_debug_store(ctx, fz_stdout(ctx));
#endif

	trace_action("quit(0);\n");

	fz_flush_warnings(ctx);

#if FZ_ENABLE_JS
	console_fin();
#endif

	fz_drop_output(ctx, trace_file);
	fz_drop_stext_page(ctx, page_text);
	fz_drop_separations(ctx, seps);
	fz_drop_link(ctx, links);
	fz_drop_page(ctx, fzpage);
	fz_drop_page(ctx, other_page);
	fz_drop_page(ctx, old_page);
	fz_drop_outline(ctx, outline);
	fz_drop_document(ctx, before_doc);
	first_copy_remove();
	fz_drop_document(ctx, doc);
	fz_drop_context(ctx);
}

int reloadrequested = 0;

#ifndef _WIN32
static void signal_handler(int signal)
{
	if (signal == SIGHUP)
		reloadrequested = 1;
	else
	{
		/* SmokeProof: the copy of the file as it was opened is not
		 * left behind. */
		if (first_path[0])
			unlink(first_path);
		_exit(128 + signal);
	}
}
#endif

#ifdef _MSC_VER
int main_utf8(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
	const char *trace_file_name = NULL;
	const char *profile_name = NULL;
	float scale = 0;
	int compare_asked = 0;
	int c;
	const fz_getopt_long_options longopts[] =
	{
		{ "external-access", NULL, (void *)1 },
		{ NULL, NULL, NULL }
	};

#ifndef _WIN32

	/* Never wait for termination of child processes. */
	struct sigaction arg = {
		.sa_handler=SIG_IGN,
		.sa_flags=SA_NOCLDWAIT
	};
	sigaction(SIGCHLD, &arg, NULL);

	signal(SIGHUP, signal_handler);
	signal(SIGTERM, signal_handler);
	signal(SIGINT, signal_handler);
#endif

	glutInit(&argc, argv);

#define SWITCH(x) switch ((intptr_t)(x))
#define CASE(x) case ((intptr_t)(x))

	while ((c = fz_getopt_long(argc, argv, "p:r:IW:H:S:U:XJb:A:B:C:T:Y:R:c:vfL:PD:O", longopts)) != -1)
	{
		switch (c)
		{
		case 0:
		{
			SWITCH(fz_optlong->opaque)
			{
			// Any future long options go here.
			default:
			case 0:
				assert(!"Never happens");
				break;
			case 1:
				external_access = 1;
				break;
			}
			break;
		}
		default: usage(argv[0]); break;
		case 'v': version(); break;
		case 'p': password = fz_optarg; break;
		case 'r': currentzoom = fz_atof(fz_optarg); break;
		case 'c': profile_name = fz_optarg; break;
		case 'I': currentinvert = !currentinvert; break;
		case 'b':
			showboxes = boxes_from_string(fz_optarg);
			if (showboxes < 0)
				usage(argv[0]);
			currentbox = FZ_MEDIA_BOX;
			break;
		case 'W': layout_w = fz_atof(fz_optarg); break;
		case 'H': layout_h = fz_atof(fz_optarg); break;
		case 'S': layout_em = fz_atof(fz_optarg); break;
		case 'U': layout_css = fz_optarg; layout_use_css |= 2; break;
		case 'X': layout_use_css ^= 1; break;
		case 'J': enable_js = !enable_js; break;
		case 'A': currentaa = fz_atoi(fz_optarg); break;
		case 'C': currenttint = 1; tint_white = strtol(fz_optarg, NULL, 16); break;
		case 'B': currenttint = 1; tint_black = strtol(fz_optarg, NULL, 16); break;
		case 'R': reflow_options = fz_optarg; break;
		case 'T': trace_file_name = fz_optpath(fz_optarg); break;
		case 'Y': scale = fz_atof(fz_optarg); break;
		case 'L':
			if (!ui_set_language(fz_optarg))
			{
				fprintf(stderr, "unknown language: %s (use ja or en)\n", fz_optarg);
				usage(argv[0]);
			}
			break;
		case 'f': isfullscreen = 1; break;
		case 'P': actualsize = 1; break;
		case 'O': compare_asked = 1; break;
		case 'D': screen_ppi_given = fz_atof(fz_optarg); break;
		}
	}

	/* SmokeProof: what the user chose for the interface, before its sizes
	 * are worked out. */
	load_settings();
	if (compare_asked || getenv("SMOKEPROOF_COMPARE"))
		showcompare = 1;
	ui_font_list_prepare();

	ui_init_dpi(scale);

	/* SmokeProof: in pixels, like every size here; so after ui_init_dpi, which
	 * finds out how many pixels a point of the screen is. */
	screen_w = ui_glut_get(GLUT_SCREEN_WIDTH) - (int)(SCREEN_FURNITURE_W * ui_pixels_per_point);
	screen_h = ui_glut_get(GLUT_SCREEN_HEIGHT) - (int)(SCREEN_FURNITURE_H * ui_pixels_per_point);

	/* The page is not larger for larger text in the interface. */
	oldzoom = currentzoom = currentzoom * ui.scale / ui_user_scale();
	if (actualsize)
	{
		/* SmokeProof: -P. The main screen is what is known before the window. */
		float ppi = actual_size_ppi();
		actual_before = currentzoom;
		if (ppi > 0)
			oldzoom = currentzoom = actual_ppi = ppi;
		else
			actualsize = 0;
	}

	ctx = fz_new_context(NULL, NULL, FZ_STORE_DEFAULT);

#ifdef _WIN32
	/* stderr goes nowhere. Get us a debug stream we have a chance
	 * of seeing. */
	fz_set_stddbg(ctx, fz_stdods(ctx));
#endif

#if FZ_ENABLE_JS
	console_init();
#endif

	fz_register_document_handlers(ctx);

	if (trace_file_name)
	{
		trace_file = fz_new_output_with_path(ctx, trace_file_name, 0);
		trace_action("var doc, page, annot, widget, widgetstr, hits, tmp;\n");
		trace_action("function RegressionError() {\n");
		trace_action("  var err = new Error(Array.prototype.join.call(arguments, ' '));\n");
		trace_action("	err.name = 'RegressionError';\n");
		trace_action("	return err;\n");
		trace_action("}\n");
	}

	if (profile_name)
	{
		fz_buffer *profile_data = fz_read_file(ctx, profile_name);
		profile = fz_new_icc_colorspace(ctx, FZ_COLORSPACE_RGB, 0, NULL, profile_data);
		fz_drop_buffer(ctx, profile_data);
	}
	else
	{
		profile = fz_device_rgb(ctx);
	}

	if (layout_css)
		layout_css_data = fz_read_text_file(ctx, layout_css);

	if (fz_optind < argc)
	{
		fz_strlcpy(filename, argv[fz_optind++], sizeof filename);
		if (fz_optind < argc)
			anchor = argv[fz_optind++];
		if (fz_optind < argc)
			usage(argv[0]);

		fz_try(ctx)
		{
			page_tex.w = 600;
			page_tex.h = 700;
			load_document();
			if (doc)
			{
				if (reflow_options)
					reflow_document();
				load_page();
			}
		}
		fz_always(ctx)
		{
			float sx = 1, sy = 1;
			if (screen_w > 0 && page_tex.w > screen_w)
				sx = (float)screen_w / page_tex.w;
			if (screen_h > 0 && page_tex.h > screen_h)
				sy = (float)screen_h / page_tex.h;
			if (sy < sx)
				sx = sy;
			if (sx < 1)
			{
				fz_irect area;

				currentzoom *= sx;
				oldzoom = currentzoom;

				/* compute bounds here for initial window size */
				page_bounds = fz_bound_page_box(ctx, fzpage, currentbox);
				transform_page();

				area = fz_irect_from_rect(draw_page_bounds);
				page_tex.w = area.x1 - area.x0;
				page_tex.h = area.y1 - area.y0;
			}

			ui_init(page_tex.w, page_tex.h, "SmokeProof: Loading...");
			ui_input_init(&search_input, "");
		}
		fz_catch(ctx)
		{
			ui_show_error_dialog("%s", fz_caught_message(ctx));
			fz_report_error(ctx);
		}

		fz_try(ctx)
		{
			if (doc)
				update_title();
		}
		fz_catch(ctx)
		{
			ui_show_error_dialog("%s", fz_caught_message(ctx));
			fz_report_error(ctx);
		}
	}
	else
	{
#ifdef _WIN32
		win_install();
#endif
		ui_init(ui.gridsize * 26, ui.gridsize * 26, "SmokeProof: Open document");
		ui_input_init(&search_input, "");
		{
			/* SmokeProof: started as an application, the viewer is
			 * at the root of the file system: the home directory
			 * is where to look for a document from. */
			char cwd[PATH_MAX];
			const char *start = ".";
			if (getcwd(cwd, sizeof cwd) && !strcmp(cwd, "/") && getenv("HOME"))
				start = getenv("HOME");
			ui_init_open_file(start, document_filter);
		}
		ui.dialog = do_open_document_dialog;
	}

	annotate_w *= ui.lineheight;
	inspect_w *= ui.lineheight;
	prefs_w *= ui.lineheight;
	boxes_w *= ui.lineheight;
	compare_w *= ui.lineheight;
	frames_w *= ui.lineheight;
	outline_w *= ui.lineheight;
#if FZ_ENABLE_JS
	console_h *= ui.lineheight;
#endif

	if (isfullscreen)
		glutFullScreen();

	glutMainLoop();

	cleanup();

	return 0;
}

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd)
{
	int argc;
	LPWSTR *wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
	char **argv = fz_argv_from_wargv(argc, wargv);
	int ret = main_utf8(argc, argv);
	fz_free_argv(argc, argv);
	return ret;
}
#endif

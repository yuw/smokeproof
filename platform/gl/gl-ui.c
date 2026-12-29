// Copyright (C) 2004-2022 Artifex Software, Inc.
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

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#ifndef FREEGLUT
/* freeglut extension no-ops */
void glutExit(void) {}
void glutMouseWheelFunc(void *fn) {}
void glutInitErrorFunc(void *fn) {}
void glutInitWarningFunc(void *fn) {}
#define glutSetOption(X,Y)
#endif

enum
{
	/* Default UI sizes */
	DEFAULT_UI_FONTSIZE = 15,
	DEFAULT_UI_BASELINE = 14,
	DEFAULT_UI_LINEHEIGHT = 18,
	DEFAULT_UI_GRIDSIZE = DEFAULT_UI_LINEHEIGHT + 6,
};

struct ui ui;

/* SmokeProof: the colors. */
static const struct ui_theme theme_dark = {
	0x222222, 0x333333, 0x4a4a4a, 0x2a2a2a, 0x5c5c5c, 0x484848,
	0x181818, 0xe6e6e6, 0x808080, 0x2f6fd0, 0xffffff,
	0x121212,
};
static const struct ui_theme theme_light = {
	0xf2f2f2, 0xfcfcfc, 0xdadada, 0xe7e7e7, 0xb3b3b3, 0xc6c6c6,
	0xffffff, 0x1a1a1a, 0x9a9a9a, 0x2a68c8, 0xffffff,
	0x4d4d4d,
};
struct ui_theme ui_theme = {
	0x222222, 0x333333, 0x4a4a4a, 0x2a2a2a, 0x5c5c5c, 0x484848,
	0x181818, 0xe6e6e6, 0x808080, 0x2f6fd0, 0xffffff,
	0x121212,
};
static int theme_is_light = 0;

void ui_set_theme(int light)
{
	theme_is_light = !!light;
	ui_theme = light ? theme_light : theme_dark;
}

int ui_theme_is_light(void)
{
	return theme_is_light;
}

#if defined(FREEGLUT) && (GLUT_API_VERSION >= 6)

void ui_set_clipboard(const char *buf)
{
	glutSetClipboard(GLUT_PRIMARY, buf);
	glutSetClipboard(GLUT_CLIPBOARD, buf);
}

const char *ui_get_clipboard(void)
{
	return glutGetClipboard(GLUT_CLIPBOARD);
}

#else

static char *clipboard_buffer = NULL;

#ifdef __APPLE__

/*
	Apple's GLUT has no clipboard functions, so go through the system's own
	pbcopy and pbpaste tools to reach the system clipboard. Both are told to
	treat the text as UTF-8, whatever locale we were started in.

	If the tools cannot be run we fall back on the private buffer, so that
	copy and paste at least keep working within the viewer.
*/
#ifndef SMOKEPROOF_PBCOPY
#define SMOKEPROOF_PBCOPY "LC_CTYPE=UTF-8 /usr/bin/pbcopy"
#endif
#ifndef SMOKEPROOF_PBPASTE
#define SMOKEPROOF_PBPASTE "LC_CTYPE=UTF-8 /usr/bin/pbpaste"
#endif

void ui_set_clipboard(const char *buf)
{
	FILE *pipe;

	if (!buf)
		buf = "";

	fz_free(ctx, clipboard_buffer);
	clipboard_buffer = fz_strdup(ctx, buf);

	pipe = popen(SMOKEPROOF_PBCOPY, "w");
	if (pipe)
	{
		fwrite(buf, 1, strlen(buf), pipe);
		pclose(pipe);
	}
}

const char *ui_get_clipboard(void)
{
	FILE *pipe = popen(SMOKEPROOF_PBPASTE, "r");
	if (pipe)
	{
		char *text = NULL;
		size_t len = 0, cap = 0;
		int ok = 1;
		int status;

		fz_var(text);

		fz_try(ctx)
		{
			for (;;)
			{
				size_t n;
				if (len + 4096 + 1 > cap)
				{
					cap = cap ? cap * 2 : 8192;
					text = fz_realloc(ctx, text, cap);
				}
				n = fread(text + len, 1, 4096, pipe);
				if (n == 0)
					break;
				len += n;
			}
			text[len] = 0;
		}
		fz_catch(ctx)
		{
			ok = 0;
		}

		/* The exit status may be unavailable (-1) when SIGCHLD is ignored;
		 * only a status that says the tool failed makes us discard the text. */
		status = pclose(pipe);
		if (status != -1 && status != 0)
			ok = 0;

		if (ok)
		{
			fz_free(ctx, clipboard_buffer);
			clipboard_buffer = text;
		}
		else
			fz_free(ctx, text);
	}

	return clipboard_buffer;
}

#else

void ui_set_clipboard(const char *buf)
{
	fz_free(ctx, clipboard_buffer);
	clipboard_buffer = fz_strdup(ctx, buf);
}

const char *ui_get_clipboard(void)
{
	return clipboard_buffer;
}

#endif

#endif

static const char *ogl_error_string(GLenum code)
{
#define CASE(E) case E: return #E; break
	switch (code)
	{
	/* glGetError */
	CASE(GL_NO_ERROR);
	CASE(GL_INVALID_ENUM);
	CASE(GL_INVALID_VALUE);
	CASE(GL_INVALID_OPERATION);
	CASE(GL_OUT_OF_MEMORY);
	CASE(GL_STACK_UNDERFLOW);
	CASE(GL_STACK_OVERFLOW);
	default: return "(unknown)";
	}
#undef CASE
}

static int has_ARB_texture_non_power_of_two = 1;
static GLint max_texture_size = 8192;

void ui_init_draw(void)
{
}

static unsigned int next_power_of_two(unsigned int n)
{
	--n;
	n |= n >> 1;
	n |= n >> 2;
	n |= n >> 4;
	n |= n >> 8;
	n |= n >> 16;
	return ++n;
}

void ui_texture_from_pixmap(struct texture *tex, fz_pixmap *pix)
{
	if (!tex->id)
		glGenTextures(1, &tex->id);
	glBindTexture(GL_TEXTURE_2D, tex->id);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

	tex->x = pix->x;
	tex->y = pix->y;
	tex->w = pix->w;
	tex->h = pix->h;

	if (has_ARB_texture_non_power_of_two)
	{
		if (tex->w > max_texture_size || tex->h > max_texture_size)
			fz_warn(ctx, "texture size (%d x %d) exceeds implementation limit (%d)", tex->w, tex->h, max_texture_size);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tex->w, tex->h, 0, pix->n == 4 ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, pix->samples);
		tex->s = 1;
		tex->t = 1;
	}
	else
	{
		int w2 = next_power_of_two(tex->w);
		int h2 = next_power_of_two(tex->h);
		if (w2 > max_texture_size || h2 > max_texture_size)
			fz_warn(ctx, "texture size (%d x %d) exceeds implementation limit (%d)", w2, h2, max_texture_size);
		glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w2, h2, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tex->w, tex->h, pix->n == 4 ? GL_RGBA : GL_RGB, GL_UNSIGNED_BYTE, pix->samples);
		tex->s = (float) tex->w / w2;
		tex->t = (float) tex->h / h2;
	}
}

void ui_draw_image(struct texture *tex, float x, float y)
{
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_BLEND);
	glBindTexture(GL_TEXTURE_2D, tex->id);
	glEnable(GL_TEXTURE_2D);
	glBegin(GL_TRIANGLE_STRIP);
	{
		glColor4f(1, 1, 1, 1);
		glTexCoord2f(0, tex->t);
		glVertex2f(x + tex->x, y + tex->y + tex->h);
		glTexCoord2f(0, 0);
		glVertex2f(x + tex->x, y + tex->y);
		glTexCoord2f(tex->s, tex->t);
		glVertex2f(x + tex->x + tex->w, y + tex->y + tex->h);
		glTexCoord2f(tex->s, 0);
		glVertex2f(x + tex->x + tex->w, y + tex->y);
	}
	glEnd();
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_BLEND);
}

void glColorHex(unsigned int hex)
{
	float r = ((hex>>16)&0xff) / 255.0f;
	float g = ((hex>>8)&0xff) / 255.0f;
	float b = ((hex)&0xff) / 255.0f;
	glColor3f(r, g, b);
}

/* SmokeProof: one thin line around the area, a point wide at most. */
static int ui_border_width(void)
{
	int w = (int)(ui_pixels_per_point + 0.5f);
	return w < 1 ? 1 : w > 2 ? 2 : w;
}

void ui_draw_bevel_imp(fz_irect area, unsigned ot, unsigned it, unsigned ib, unsigned ob)
{
	int w = ui_border_width();
	(void)it; (void)ib; (void)ob;
	glColorHex(ot);
	glRectf(area.x0, area.y0, area.x1, area.y0+w);
	glRectf(area.x0, area.y1-w, area.x1, area.y1);
	glRectf(area.x0, area.y0+w, area.x0+w, area.y1-w);
	glRectf(area.x1-w, area.y0+w, area.x1, area.y1-w);
}

void ui_draw_bevel(fz_irect area, int depressed)
{
	(void)depressed;
	ui_draw_bevel_imp(area, UI_COLOR_BORDER, 0, 0, 0);
}

void ui_draw_ibevel(fz_irect area, int depressed)
{
	(void)depressed;
	ui_draw_bevel_imp(area, UI_COLOR_BORDER, 0, 0, 0);
}

/* Flat: the line, and the fill up to it. A button that is held down is
 * darker; a field, which is "depressed" always, keeps its color. */
void ui_draw_bevel_rect(fz_irect area, unsigned int fill, int depressed)
{
	int w = ui_border_width();
	if (depressed && fill == UI_COLOR_BUTTON)
		fill = UI_COLOR_BUTTON_PRESSED;
	ui_draw_bevel(area, depressed);
	glColorHex(fill);
	glRectf(area.x0+w, area.y0+w, area.x1-w, area.y1-w);
}

void ui_draw_ibevel_rect(fz_irect area, unsigned int fill, int depressed)
{
	ui_draw_bevel_rect(area, fill, depressed);
}

#if defined(FREEGLUT) && (GLUT_API_VERSION >= 6)
static void on_keyboard(int key, int x, int y)
#else
static void on_keyboard(unsigned char key, int x, int y)
#endif
{
#ifdef __APPLE__
	/* Apple's GLUT has swapped DELETE and BACKSPACE */
	if (key == 8)
		key = 127;
	else if (key == 127)
		key = 8;
#endif
	ui.x = (int)(x * ui_pixels_per_point);
	ui.y = (int)(y * ui_pixels_per_point);
	ui.key = key;
	ui.mod = glutGetModifiers();
	ui.plain = !(ui.mod & ~GLUT_ACTIVE_SHIFT);
	run_main_loop();
	ui.key = ui.plain = 0;
	ui_invalidate(); // TODO: leave this to caller
}

/* SmokeProof: a character from the input method (gl-mac.c). */
void ui_unicode_key(int c)
{
	ui.key = c;
	ui.mod = 0;
	ui.plain = 1;
	run_main_loop();
	ui.key = ui.plain = 0;
	ui_invalidate();
}

static void on_special(int key, int x, int y)
{
	ui.x = (int)(x * ui_pixels_per_point);
	ui.y = (int)(y * ui_pixels_per_point);
	ui.key = 0;

	switch (key)
	{
	case GLUT_KEY_INSERT: ui.key = KEY_INSERT; break;
#ifdef GLUT_KEY_DELETE
	case GLUT_KEY_DELETE: ui.key = KEY_DELETE; break;
#endif
	case GLUT_KEY_RIGHT: ui.key = KEY_RIGHT; break;
	case GLUT_KEY_LEFT: ui.key = KEY_LEFT; break;
	case GLUT_KEY_DOWN: ui.key = KEY_DOWN; break;
	case GLUT_KEY_UP: ui.key = KEY_UP; break;
	case GLUT_KEY_PAGE_UP: ui.key = KEY_PAGE_UP; break;
	case GLUT_KEY_PAGE_DOWN: ui.key = KEY_PAGE_DOWN; break;
	case GLUT_KEY_HOME: ui.key = KEY_HOME; break;
	case GLUT_KEY_END: ui.key = KEY_END; break;
	case GLUT_KEY_F1: ui.key = KEY_F1; break;
	case GLUT_KEY_F2: ui.key = KEY_F2; break;
	case GLUT_KEY_F3: ui.key = KEY_F3; break;
	case GLUT_KEY_F4: ui.key = KEY_F4; break;
	case GLUT_KEY_F5: ui.key = KEY_F5; break;
	case GLUT_KEY_F6: ui.key = KEY_F6; break;
	case GLUT_KEY_F7: ui.key = KEY_F7; break;
	case GLUT_KEY_F8: ui.key = KEY_F8; break;
	case GLUT_KEY_F9: ui.key = KEY_F9; break;
	case GLUT_KEY_F10: ui.key = KEY_F10; break;
	case GLUT_KEY_F11: ui.key = KEY_F11; break;
	case GLUT_KEY_F12: ui.key = KEY_F12; break;
	}

	if (ui.key)
	{
		ui.mod = glutGetModifiers();
		ui.plain = !(ui.mod & ~GLUT_ACTIVE_SHIFT);
		run_main_loop();
		ui.key = ui.plain = 0;
		ui_invalidate(); // TODO: leave this to caller
	}
}

/* SmokeProof: for high resolution screens. See gl-hidpi.c. */
static int glut_window_w = 0, glut_window_h = 0;
static float base_scale = 1;
static int hidpi_reported = 0;
static int surface_checked = 0;

static float user_scale = 1; /* SmokeProof: the size of text the user chose */
static int ui_ready = 0; /* the window and the fonts are there */
static int user_font_size = UI_DEFAULT_FONT_SIZE;

static void ui_set_scale(void)
{
	ui.scale = base_scale * ui_density * user_scale;
	ui.fontsize = DEFAULT_UI_FONTSIZE * ui.scale;
	/* SmokeProof: a little lower where there are pixels for it, so that
	 * the text stands in the middle of its line. */
	ui.baseline = (int)((DEFAULT_UI_BASELINE + 0.6f) * ui.scale);
	ui.lineheight = DEFAULT_UI_LINEHEIGHT * ui.scale;
	ui.gridsize = DEFAULT_UI_GRIDSIZE * ui.scale;
	ui.padsize = 2 * ui.scale;
}

/* The window may have moved to a screen that is finer or coarser. */
static void ui_update_hidpi(void)
{
	float density, ppp;
	if (!ui_measure_hidpi(glut_window_w, glut_window_h, &density, &ppp))
		return;
	if (getenv("SMOKEPROOF_HIDPI_DEBUG") && (ppp != ui_pixels_per_point || density != ui_density || !hidpi_reported))
	{
		fprintf(stderr, "hidpi: window %d x %d points, density %g, %g pixels per point\n", glut_window_w, glut_window_h, density, ppp);
		hidpi_reported = 1;
	}
	if (ppp != ui_pixels_per_point || !surface_checked)
	{
		ui_hidpi_surface_changed();
		surface_checked = 1;
	}
	ui_pixels_per_point = ppp;
	if (density != ui_density)
	{
		float factor = density / ui_density;
		ui_density = density;
		ui_set_scale();
		ui_clear_font_cache();
		ui_density_changed(factor);
	}
}

int ui_scroll_fine = 0;

int ui_wheel_x(void)
{
	return ui_scroll_fine ? ui.scroll_x : ui.scroll_x * ui.lineheight * 3;
}

int ui_wheel_y(void)
{
	return ui_scroll_fine ? ui.scroll_y : ui.scroll_y * ui.lineheight * 3;
}

void ui_scroll_event(int dx, int dy, int fine, int mod)
{
	ui.scroll_x = dx;
	ui.scroll_y = dy;
	ui_scroll_fine = fine;
	ui.mod = mod;
	run_main_loop();
	ui_invalidate();
	ui.scroll_x = ui.scroll_y = 0;
	ui_scroll_fine = 0;
}

static void on_wheel(int wheel, int direction, int x, int y)
{
	ui.scroll_x = wheel == 1 ? direction : 0;
	ui.scroll_y = wheel == 0 ? direction : 0;
	ui.mod = glutGetModifiers();
	run_main_loop();
	ui_invalidate(); // TODO: leave this to caller
	ui.scroll_x = ui.scroll_y = 0;
}

static void on_mouse(int button, int action, int x, int y)
{
	x = (int)(x * ui_pixels_per_point);
	y = (int)(y * ui_pixels_per_point);
	ui.x = x;
	ui.y = y;
	if (action == GLUT_DOWN)
	{
		switch (button)
		{
		case GLUT_LEFT_BUTTON:
			ui.down_x = x;
			ui.down_y = y;
			ui.down = 1;
			break;
		case GLUT_MIDDLE_BUTTON:
			ui.middle_x = x;
			ui.middle_y = y;
			ui.middle = 1;
			break;
		case GLUT_RIGHT_BUTTON:
			ui.right_x = x;
			ui.right_y = y;
			ui.right = 1;
			break;
		case 3: on_wheel(0, 1, x, y); break;
		case 4: on_wheel(0, -1, x, y); break;
		case 5: on_wheel(1, 1, x, y); break;
		case 6: on_wheel(1, -1, x, y); break;
		}
	}
	else if (action == GLUT_UP)
	{
		switch (button)
		{
		case GLUT_LEFT_BUTTON: ui.down = 0; break;
		case GLUT_MIDDLE_BUTTON: ui.middle = 0; break;
		case GLUT_RIGHT_BUTTON: ui.right = 0; break;
		}
	}
	ui.mod = glutGetModifiers();
	run_main_loop();
	ui_invalidate(); // TODO: leave this to caller
}

static void on_motion(int x, int y)
{
	x = (int)(x * ui_pixels_per_point);
	y = (int)(y * ui_pixels_per_point);
	ui.x = x;
	ui.y = y;
	ui_invalidate();
}

static void on_passive_motion(int x, int y)
{
	x = (int)(x * ui_pixels_per_point);
	y = (int)(y * ui_pixels_per_point);
	ui.x = x;
	ui.y = y;
	ui_invalidate();
}

static void on_reshape(int w, int h)
{
	/* SmokeProof: GLUT says the size in points; the interface is laid out in
	 * pixels. The screen under the window may have changed too. */
	glut_window_w = w;
	glut_window_h = h;
	ui_update_hidpi();
	ui.window_w = (int)(w * ui_pixels_per_point + 0.5f);
	ui.window_h = (int)(h * ui_pixels_per_point + 0.5f);
}

/* SmokeProof: the window has come to another screen (gl-mac.c). GLUT says
 * nothing when the window is as many points wide and high as before, and
 * the OpenGL context goes on drawing for the screen it has left: what is
 * shown is torn or in a corner until something else has the window drawn
 * again. So the context is told and the screen measured again, and the
 * window drawn, twice: the first time may still be for the old surface. */
static int screen_changed = 0;

static int screen_settling = 0;

static void on_screen_settled(int unused)
{
	screen_settling = 0;
	screen_changed = 1;
	ui_invalidate();
}

void ui_screen_changed(void)
{
	screen_changed = 2;
	ui_invalidate();
	/* And once more when the system has finished with the new surface. */
	if (!screen_settling)
	{
		screen_settling = 1;
		glutTimerFunc(300, on_screen_settled, 0);
	}
}

static void on_display(void)
{
	void (*old_dialog)(void) = ui.dialog;
	if (screen_changed > 0)
	{
		screen_changed--;
		surface_checked = 0;
		ui_update_hidpi();
		ui.window_w = (int)(glut_window_w * ui_pixels_per_point + 0.5f);
		ui.window_h = (int)(glut_window_h * ui_pixels_per_point + 0.5f);
		if (getenv("SMOKEPROOF_HIDPI_DEBUG"))
			fprintf(stderr, "hidpi: another screen: density %g, %g pixels per point, window %d x %d pixels\n", ui_density, ui_pixels_per_point, ui.window_w, ui.window_h);
		run_main_loop();
		ui_invalidate();
		return;
	}
	run_main_loop();
	if (ui.dialog != old_dialog)
		ui_invalidate();
}

static void on_error(const char *fmt, va_list ap)
{
#ifdef _WIN32
	char buf[1000];
	fz_vsnprintf(buf, sizeof buf, fmt, ap);
	MessageBoxA(NULL, buf, "SmokeProof GLUT Error", MB_ICONERROR);
#else
	fprintf(stderr, "GLUT error: ");
	vfprintf(stderr, fmt, ap);
	fprintf(stderr, "\n");
#endif
}

static void on_warning(const char *fmt, va_list ap)
{
	fprintf(stderr, "GLUT warning: ");
	vfprintf(stderr, fmt, ap);
	fprintf(stderr, "\n");
}

/* SmokeProof: GLUT changes the size and the place of the window when it
 * next handles its own work, which on macOS may be as late as the next
 * timer. A change that the picture waits for asks for a timer of its own. */
static void on_window_change(int timer_id)
{
	glutPostRedisplay();
}

void ui_window_change_soon(void)
{
	glutTimerFunc(1, on_window_change, 0);
}

static void on_timer(int timer_id)
{
	if (reloadrequested)
	{
		reload();
		ui_invalidate();
		reloadrequested = 0;
	}
	ui_idle_work();
	glutTimerFunc(500, on_timer, 0);
}

/* SmokeProof: the interface as large as text of so many points needs. */
void ui_set_font_size(int points)
{
	float was = user_scale;
	if (points < 9) points = 9;
	if (points > 36) points = 36;
	user_font_size = points;
	user_scale = (float)points / UI_DEFAULT_FONT_SIZE;
	if (user_scale == was || !ui_ready)
		return; /* before the window is there, ui_init_dpi does the rest */
	ui_set_scale();
	ui_clear_font_cache();
	ui_scale_changed(user_scale / was);
}

int ui_font_size(void)
{
	return user_font_size;
}

float ui_user_scale(void)
{
	return user_scale;
}

void ui_init_dpi(float override_scale)
{
	ui.scale = 1;

	/* SmokeProof: a high resolution screen. Until the window is there and can
	 * be measured, the main screen is what is known. */
	ui_density = ui_screen_density();
	ui_pixels_per_point = ui_density;

	if (override_scale)
	{
		ui.scale = override_scale;
	}
	else
	{
		int wmm = glutGet(GLUT_SCREEN_WIDTH_MM);
		int wpx = glutGet(GLUT_SCREEN_WIDTH);
		int hmm = glutGet(GLUT_SCREEN_HEIGHT_MM);
		int hpx = glutGet(GLUT_SCREEN_HEIGHT);
		if (wmm > 0 && hmm > 0)
		{
			float ppi = ((wpx * 254) / wmm + (hpx * 254) / hmm) / 20;
			if (ppi >= 288) ui.scale = 3;
			else if (ppi >= 192) ui.scale = 2;
			else if (ppi >= 144) ui.scale = 1.5f;
		}
	}

	base_scale = ui.scale;
	ui_set_scale();
}

void ui_init(int w, int h, const char *title)
{
#ifdef FREEGLUT
	glutSetOption(GLUT_ACTION_ON_WINDOW_CLOSE, GLUT_ACTION_GLUTMAINLOOP_RETURNS);
#endif

	glutInitErrorFunc(on_error);
	glutInitWarningFunc(on_warning);
	glutInitDisplayMode(GLUT_RGBA | GLUT_DOUBLE);
	glutInitWindowSize((int)(w / ui_pixels_per_point + 0.5f), (int)(h / ui_pixels_per_point + 0.5f));
	ui_mac_filter_stderr();
	ui_mac_init_app();
	glutCreateWindow(title);
	ui_enable_hidpi();
	ui_mac_init_input();
	ui_mac_init_menus();

	glutTimerFunc(500, on_timer, 0);
	glutReshapeFunc(on_reshape);
	glutDisplayFunc(on_display);
#if defined(FREEGLUT) && (GLUT_API_VERSION >= 6)
	glutKeyboardExtFunc(on_keyboard);
#else
#ifndef __APPLE__
	/* SmokeProof: on macOS the clipboard and the input of text are our own
	 * (glutGetClipboard above, and gl-mac.c). */
	fz_warn(ctx, "This version of SmokeProof has been built WITHOUT clipboard or unicode input support!");
	fz_warn(ctx, "Please file a complaint with your friendly local distribution manager.");
#endif
	glutKeyboardFunc(on_keyboard);
#endif
	glutSpecialFunc(on_special);
	glutMouseFunc(on_mouse);
	glutMotionFunc(on_motion);
	glutPassiveMotionFunc(on_passive_motion);
	glutMouseWheelFunc(on_wheel);

	has_ARB_texture_non_power_of_two = glutExtensionSupported("GL_ARB_texture_non_power_of_two");
	if (!has_ARB_texture_non_power_of_two)
		fz_warn(ctx, "OpenGL implementation does not support non-power of two texture sizes");

	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);

	ui_init_fonts();
	ui_ready = 1;

	ui.overlay_list = glGenLists(1);
}

void ui_finish(void)
{
	pdf_drop_annot(ctx, ui.selected_annot);
	glDeleteLists(ui.overlay_list, 1);
	ui_finish_fonts();
	glutExit();
}

void ui_invalidate(void)
{
	glutPostRedisplay();
}

void ui_begin(void)
{
	ui.hot = NULL;

	ui.cavity = ui.cavity_stack;
	ui.cavity->x0 = 0;
	ui.cavity->y0 = 0;
	ui.cavity->x1 = ui.window_w;
	ui.cavity->y1 = ui.window_h;

	ui.layout = ui.layout_stack;
	ui.layout->side = ALL;
	ui.layout->fill = BOTH;
	ui.layout->anchor = NW;
	ui.layout->padx = 0;
	ui.layout->pady = 0;

	ui.cursor = GLUT_CURSOR_INHERIT;

	ui.overlay = 0;

	/* SmokeProof: a window dragged to another screen is not reshaped, but may
	 * have more or fewer pixels now. */
	if (glut_window_w > 0)
	{
		ui_update_hidpi();
		ui.window_w = (int)(glut_window_w * ui_pixels_per_point + 0.5f);
		ui.window_h = (int)(glut_window_h * ui_pixels_per_point + 0.5f);
	}

	glViewport(0, 0, ui.window_w, ui.window_h);
	glClear(GL_COLOR_BUFFER_BIT);

	glMatrixMode(GL_PROJECTION);
	glLoadIdentity();
	glOrtho(0, ui.window_w, ui.window_h, 0, -1, 1);

	glMatrixMode(GL_MODELVIEW);
	glLoadIdentity();
}

void ui_end(void)
{
	int code;

	if (ui.overlay)
		glCallList(ui.overlay_list);

	if (ui.cursor != ui.last_cursor)
	{
		glutSetCursor(ui.cursor);
		ui.last_cursor = ui.cursor;
	}

	code = glGetError();
	if (code != GL_NO_ERROR)
		fz_warn(ctx, "glGetError: %s", ogl_error_string(code));

	if (!ui.active && (ui.down || ui.middle || ui.right))
		ui.active = "dummy";

	if ((ui.grab_down && !ui.down) || (ui.grab_middle && !ui.middle) || (ui.grab_right && !ui.right))
	{
		ui.grab_down = ui.grab_middle = ui.grab_right = 0;
		ui.active = NULL;
	}

	if (ui.active)
	{
		if (ui.active != ui.focus)
		{
			ui.focus = NULL;
			ui_mac_discard_marked_text();
		}
		if (!ui.grab_down && !ui.grab_middle && !ui.grab_right)
		{
			ui.grab_down = ui.down;
			ui.grab_middle = ui.middle;
			ui.grab_right = ui.right;
		}
	}

	if (ui_before_swap())
		glutSwapBuffers();
}

/* Widgets */

int ui_mouse_inside(fz_irect area)
{
	if (ui.x >= area.x0 && ui.x < area.x1 && ui.y >= area.y0 && ui.y < area.y1)
		return 1;
	return 0;
}

/* SmokeProof: what is packed into the cavity of a scrolling panel is
 * measured: how far it would reach past the end, and how much a slave that
 * fills the rest was given. */
static struct { fz_irect *cavity; int extra; int fill; int fills; } ui_measure;

fz_irect ui_pack_layout(int slave_w, int slave_h, enum side side, enum fill fill, enum anchor anchor, int padx, int pady)
{
	fz_irect parcel, slave;
	int parcel_w, parcel_h;
	int anchor_x, anchor_y;

	switch (side)
	{
	default:
	case ALL:
		parcel.x0 = ui.cavity->x0 + padx;
		parcel.x1 = ui.cavity->x1 - padx;
		parcel.y0 = ui.cavity->y0 + pady;
		parcel.y1 = ui.cavity->y1 - pady;
		if (ui.cavity == ui_measure.cavity)
		{
			ui_measure.fill += fz_maxi(0, ui.cavity->y1 - ui.cavity->y0);
			ui_measure.fills++;
		}
		ui.cavity->x0 = ui.cavity->x1;
		ui.cavity->y0 = ui.cavity->y1;
		break;
	case T:
		parcel.x0 = ui.cavity->x0 + padx;
		parcel.x1 = ui.cavity->x1 - padx;
		parcel.y0 = ui.cavity->y0 + pady;
		parcel.y1 = ui.cavity->y0 + pady + slave_h;
		if (ui.cavity == ui_measure.cavity && parcel.y1 + pady > ui.cavity->y1)
			ui_measure.extra += parcel.y1 + pady - ui.cavity->y1;
		ui.cavity->y0 = fz_clampi(parcel.y1 + pady, ui.cavity->y0, ui.cavity->y1);
		break;
	case B:
		parcel.x0 = ui.cavity->x0 + padx;
		parcel.x1 = ui.cavity->x1 - padx;
		parcel.y0 = ui.cavity->y1 - pady - slave_h;
		parcel.y1 = ui.cavity->y1 - pady;
		if (ui.cavity == ui_measure.cavity && parcel.y0 - pady < ui.cavity->y0)
			ui_measure.extra += ui.cavity->y0 - (parcel.y0 - pady);
		ui.cavity->y1 = fz_clampi(parcel.y0 - pady, ui.cavity->y0, ui.cavity->y1);
		break;
	case L:
		parcel.x0 = ui.cavity->x0 + padx;
		parcel.x1 = ui.cavity->x0 + padx + slave_w;
		parcel.y0 = ui.cavity->y0 + pady;
		parcel.y1 = ui.cavity->y1 - pady;
		ui.cavity->x0 = fz_clampi(parcel.x1 + padx, ui.cavity->x0, ui.cavity->x1);
		break;
	case R:
		parcel.x0 = ui.cavity->x1 - padx - slave_w;
		parcel.x1 = ui.cavity->x1 - padx;
		parcel.y0 = ui.cavity->y0 + pady;
		parcel.y1 = ui.cavity->y1 - pady;
		ui.cavity->x1 = fz_clampi(parcel.x0 - padx, ui.cavity->x0, ui.cavity->x1);
		break;
	}

	parcel_w = parcel.x1 - parcel.x0;
	parcel_h = parcel.y1 - parcel.y0;

	if (fill & X)
		slave_w = parcel_w;
	if (fill & Y)
		slave_h = parcel_h;

	anchor_x = parcel_w - slave_w;
	anchor_y = parcel_h - slave_h;

	switch (anchor)
	{
	default:
	case CENTER:
		slave.x0 = parcel.x0 + anchor_x / 2;
		slave.y0 = parcel.y0 + anchor_y / 2;
		break;
	case N:
		slave.x0 = parcel.x0 + anchor_x / 2;
		slave.y0 = parcel.y0;
		break;
	case NE:
		slave.x0 = parcel.x0 + anchor_x;
		slave.y0 = parcel.y0;
		break;
	case E:
		slave.x0 = parcel.x0 + anchor_x;
		slave.y0 = parcel.y0 + anchor_y / 2;
		break;
	case SE:
		slave.x0 = parcel.x0 + anchor_x;
		slave.y0 = parcel.y0 + anchor_y;
		break;
	case S:
		slave.x0 = parcel.x0 + anchor_x / 2;
		slave.y0 = parcel.y0 + anchor_y;
		break;
	case SW:
		slave.x0 = parcel.x0;
		slave.y0 = parcel.y0 + anchor_y;
		break;
	case W:
		slave.x0 = parcel.x0;
		slave.y0 = parcel.y0 + anchor_y / 2;
		break;
	case NW:
		slave.x0 = parcel.x0;
		slave.y0 = parcel.y0;
		break;
	}

	slave.x1 = slave.x0 + slave_w;
	slave.y1 = slave.y0 + slave_h;

	return slave;
}

fz_irect ui_pack(int slave_w, int slave_h)
{
	return ui_pack_layout(slave_w, slave_h, ui.layout->side, ui.layout->fill, ui.layout->anchor, ui.layout->padx, ui.layout->pady);
}

int ui_available_width(void)
{
	return ui.cavity->x1 - ui.cavity->x0 - ui.layout->padx * 2;
}

int ui_available_height(void)
{
	return ui.cavity->y1 - ui.cavity->y0 - ui.layout->pady * 2;
}

void ui_pack_push(fz_irect cavity)
{
	*(++ui.cavity) = cavity;
	++ui.layout;
	ui.layout->side = ALL;
	ui.layout->fill = BOTH;
	ui.layout->anchor = NW;
	ui.layout->padx = 0;
	ui.layout->pady = 0;
}

void ui_pack_pop(void)
{
	--ui.cavity;
	--ui.layout;
}

void ui_layout(enum side side, enum fill fill, enum anchor anchor, int padx, int pady)
{
	ui.layout->side = side;
	ui.layout->fill = fill;
	ui.layout->anchor = anchor;
	ui.layout->padx = padx;
	ui.layout->pady = pady;
}

void ui_panel_begin(int w, int h, int padx, int pady, int opaque)
{
	fz_irect area = ui_pack(w, h);
	if (opaque)
	{
		glColorHex(UI_COLOR_PANEL);
		glRectf(area.x0, area.y0, area.x1, area.y1);
	}
	area.x0 += padx; area.y0 += pady;
	area.x1 -= padx; area.y1 -= pady;
	ui_pack_push(area);
}

void ui_panel_end(void)
{
	ui_pack_pop();
}

/* SmokeProof: the panel takes the whole height of what is left of the
 * window. What is in it is laid out in a cavity as tall as it needs, moved
 * up by how far the panel is scrolled; a scrollbar appears on the right when
 * that is taller than the panel. fill_min is the least height for a slave
 * that fills the rest of the panel. */
void ui_scroll_panel_begin(struct ui_scroll_panel *sp, int w, int padx, int pady, int fill_min)
{
	fz_irect area = ui_pack(w, 0);
	int visible = area.y1 - area.y0 - pady * 2;
	int virt = fz_maxi(visible, sp->content_h);

	glColorHex(UI_COLOR_PANEL);
	glRectf(area.x0, area.y0, area.x1, area.y1);
	/* One line between the panel and what is to its left. */
	glColorHex(UI_COLOR_BORDER);
	glRectf(area.x0, area.y0, area.x0 + ui_border_width(), area.y1);
	sp->area = area;
	sp->fill_min = fill_min;
	sp->virt_h = virt;

	if (virt > visible && visible > 0)
	{
		ui_scrollbar(area.x1 - 16, area.y0, area.x1, area.y1, &sp->scroll, visible, virt, NULL);
		area.x1 -= 16;
	}
	else
		sp->scroll = 0;

	area.x0 += padx;
	area.x1 -= padx;
	area.y0 += pady - sp->scroll;
	area.y1 = area.y0 + virt;
	ui_pack_push(area);

	ui_measure.cavity = ui.cavity;
	ui_measure.extra = ui_measure.fill = ui_measure.fills = 0;
}

void ui_scroll_panel_end(struct ui_scroll_panel *sp)
{
	int slack = ui.cavity->y1 - ui.cavity->y0;
	int content = sp->virt_h - slack - ui_measure.fill + ui_measure.extra;
	if (ui_measure.fills > 0)
		content += sp->fill_min;
	sp->content_h = fz_maxi(content, 1);
	ui_measure.cavity = NULL;
	ui_pack_pop();

	/* The wheel, where nothing in the panel took it. */
	if (ui.scroll_y != 0 && ui_mouse_inside(sp->area))
	{
		sp->scroll -= ui_wheel_y();
		if (sp->scroll < 0)
			sp->scroll = 0;
		ui.scroll_y = 0;
	}
}

void ui_dialog_begin(int w, int h)
{
	fz_irect area;
	int x, y;
	w += 24 + 4;
	h += 24 + 4;
	if (w > ui.window_w) w = ui.window_w - 20;
	if (h > ui.window_h) h = ui.window_h - 20;
	x = (ui.window_w-w)/2;
	y = (ui.window_h-h)/3;
	area = fz_make_irect(x, y, x+w, y+h);
	ui_draw_bevel_rect(area, UI_COLOR_PANEL, 0);
	area = fz_expand_irect(area, -14);
	ui_pack_push(area);
}

void ui_dialog_end(void)
{
	ui_pack_pop();
}

void ui_spacer(void)
{
	ui_pack(ui.lineheight / 2, ui.lineheight / 2);
}

void ui_label(const char *fmt, ...)
{
	char buf[512];
	struct line lines[20];
	int avail, used, n;
	fz_irect area;
	va_list ap;

	va_start(ap, fmt);
	fz_vsnprintf(buf, sizeof buf, ui_tr(fmt), ap);
	va_end(ap);

	avail = ui_available_width();
	n = ui_break_lines(buf, lines, nelem(lines), avail, &used);
	area = ui_pack(used, n * ui.lineheight);
	glColorHex(UI_COLOR_TEXT_FG);
	ui_draw_lines(area.x0, area.y0, lines, n);
}

int ui_button(const char *label)
{
	return ui_button_aux(label, 0);
}

int ui_button_aux(const char *label, int flags)
{
	int width = ui_measure_string(ui_tr(label));
	fz_irect area = ui_pack(width + 20, ui.gridsize);
	int text_x = area.x0 + ((area.x1 - area.x0) - width) / 2;
	int pressed = 0;
	int disabled = (flags & 1);

	if (!disabled)
	{
		if (ui_mouse_inside(area))
		{
			ui.hot = label;
			if (!ui.active && ui.down)
				ui.active = label;
		}

		pressed = (ui.hot == label && ui.active == label && ui.down);
	}
	ui_draw_bevel_rect(area, UI_COLOR_BUTTON, pressed);
	glColorHex(disabled ? UI_COLOR_TEXT_GRAY : UI_COLOR_TEXT_FG);
	/* SmokeProof: in the middle of the button, whatever the scale. */
	ui_draw_string(text_x + pressed, area.y0 + ((area.y1 - area.y0) - ui.lineheight) / 2 + pressed, ui_tr(label));

	return !disabled && ui.hot == label && ui.active == label && !ui.down;
}

int ui_checkbox(const char *label, int *value)
{
	return ui_checkbox_aux(label, value, 0);
}

int ui_checkbox_aux(const char *label, int *value, int flags)
{
	int width = ui_measure_string(ui_tr(label));
	/* SmokeProof: the box as large as the text, in the middle of the line. */
	float k = fz_max(1, ui.lineheight / 18.0f);
	int box = (int)(13 * k);
	fz_irect area = ui_pack(box + 4 + width, ui.lineheight);
	fz_irect mark = { area.x0, area.y0 + (ui.lineheight - box) / 2, area.x0 + box, area.y0 + (ui.lineheight - box) / 2 + box };
	int pressed = 0;
	int disabled = (flags & 1);

	glColorHex(disabled ? UI_COLOR_TEXT_GRAY : UI_COLOR_TEXT_FG);
	ui_draw_string(mark.x1 + 4, area.y0, ui_tr(label));

	if (!disabled)
	{
		if (ui_mouse_inside(area))
		{
			ui.hot = label;
			if (!ui.active && ui.down)
				ui.active = label;
		}

		if (ui.hot == label && ui.active == label && !ui.down)
			*value = !*value;

		pressed = (ui.hot == label && ui.active == label && ui.down);
	}
	ui_draw_bevel_rect(mark, (disabled || pressed) ? UI_COLOR_PANEL : UI_COLOR_TEXT_BG, 1);
	if (*value)
	{
		float ax = mark.x0 + 3*k, ay = mark.y0 + 5*k;
		float bx = mark.x0 + 6*k, by = mark.y0 + 7*k;
		float cx = mark.x0 + 10*k, cy = mark.y0 + 3*k;
		glColorHex(disabled ? UI_COLOR_TEXT_GRAY : UI_COLOR_TEXT_FG);
		glBegin(GL_TRIANGLE_STRIP);
		glVertex2f(ax, ay); glVertex2f(ax, ay+3*k);
		glVertex2f(bx, by); glVertex2f(bx, by+3*k);
		glVertex2f(cx, cy); glVertex2f(cx, cy+3*k);
		glEnd();
	}

	return !disabled && ui.hot == label && ui.active == label && !ui.down;
}

int ui_slider(int *value, int min, int max, int width)
{
	static int start_value = 0;
	fz_irect area = ui_pack(width, ui.lineheight);
	int m = 6;
	int w = area.x1 - area.x0 - m * 2;
	int h = area.y1 - area.y0;
	fz_irect gutter = { area.x0, area.y0+h/2-2, area.x1, area.y0+h/2+2 };
	fz_irect thumb;
	int x;

	if (ui_mouse_inside(area))
	{
		ui.hot = value;
		if (!ui.active && ui.down)
		{
			ui.active = value;
			start_value = *value;
		}
	}

	if (ui.active == value)
	{
		if (ui.y < area.y0 || ui.y > area.y1)
			*value = start_value;
		else
		{
			float v = (float)(ui.x - (area.x0+m)) / w;
			*value = fz_clamp(min + v * (max - min), min, max);
		}
	}

	x = ((*value - min) * w) / (max - min);
	thumb = fz_make_irect(area.x0+m + x-m, area.y0, area.x0+m + x+m, area.y1);

	ui_draw_bevel(gutter, 1);
	ui_draw_bevel_rect(thumb, UI_COLOR_BUTTON, 0);

	return *value != start_value && ui.active == value && !ui.down;
}

void ui_splitter(int *start, int *v, int min, int max, enum side side)
{
	fz_irect area = { 0 };

	if (side == L || side == R)
		area = ui_pack(4, 0);
	else if (side == T || side == B)
		area = ui_pack(0, 4);

	if (ui_mouse_inside(area))
	{
		ui.hot = v;
		if (!ui.active && ui.down)
		{
			ui.active = v;
			*start = *v;
		}
	}

	if (ui.active == v)
	{
		// how we slide the splitter coords depends on the packing direction
		switch (ui.layout->side)
		{
		default:
		case L: *v = fz_clampi(*start + (ui.x - ui.down_x), min, max); break;
		case R: *v = fz_clampi(*start + (ui.down_x - ui.x), min, max); break;
		case B: *v = fz_clampi(*start + (ui.down_y - ui.y), min, max); break;
		case T: *v = fz_clampi(*start + (ui.y - ui.down_y), min, max); break;
		}
	}

	if (ui.hot == v || ui.active == v)
	{
		if (side == L || side == R)
			ui.cursor = GLUT_CURSOR_LEFT_RIGHT;
		else if (side == T || side == B)
			ui.cursor = GLUT_CURSOR_UP_DOWN;
	}

	/* SmokeProof: flat: the panel's color, and one line on the far side. */
	{
		int w = ui_border_width();
		glColorHex(UI_COLOR_PANEL);
		glRectf(area.x0, area.y0, area.x1, area.y1);
		glColorHex(UI_COLOR_BORDER);
		if (side == R)
			glRectf(area.x1-w, area.y0, area.x1, area.y1);
		else if (side == L)
			glRectf(area.x0, area.y0, area.x0+w, area.y1);
		else if (side == T)
			glRectf(area.x0, area.y0, area.x1, area.y0+w);
		else if (side == B)
			glRectf(area.x0, area.y1-w, area.x1, area.y1);
	}
}

void ui_scrollbar(int x0, int y0, int x1, int y1, int *value, int page_size, int max, int *sticky)
{
	static float start_top = 0; /* we can only drag in one scrollbar at a time, so static is safe */
	float top;

	int total_h = y1 - y0;
	int thumb_h = fz_maxi(x1 - x0, total_h * page_size / max);
	int avail_h = total_h - thumb_h;

	max -= page_size;

	if (max <= 0)
	{
		*value = 0;
		glColorHex(UI_COLOR_SCROLLBAR);
		glRectf(x0, y0, x1, y1);
		return;
	}

	if (sticky)
	{
		if (*sticky <= -1)
			*value = 0;
		else if (*sticky >= 1)
			*value = max;
	}

	top = (float) *value * avail_h / max;

	if (ui.down && !ui.active)
	{
		if (ui.x >= x0 && ui.x < x1 && ui.y >= y0 && ui.y < y1)
		{
			if (ui.y < y0 + top)
			{
				ui.active = "pgup";
				*value -= page_size;
			}
			else if (ui.y >= y0 + top + thumb_h)
			{
				ui.active = "pgdn";
				*value += page_size;
			}
			else
			{
				ui.hot = value;
				ui.active = value;
				start_top = top;
			}
		}
	}

	if (ui.active == value)
	{
		*value = (start_top + ui.y - ui.down_y) * max / avail_h;
	}

	if (*value < 0)
		*value = 0;
	else if (*value > max)
		*value = max;

	if (sticky)
	{
		if (*sticky == 0 && *value == 0)
			*sticky = -1;
		else if (*sticky == 0 && *value == max)
			*sticky = 1;
		else if (*sticky <= -1 && *value != 0)
			*sticky = 0;
		else if (*sticky >= 1 && *value != max)
			*sticky = 0;
	}

	top = (float) *value * avail_h / max;

	glColorHex(UI_COLOR_SCROLLBAR);
	glRectf(x0, y0, x1, y1);
	/* SmokeProof: a slim, flat thumb. */
	{
		int in = (x1 - x0) / 4;
		glColorHex((ui.active == value) ? UI_COLOR_TEXT_GRAY : UI_COLOR_SCROLLBAR_THUMB);
		glRectf(x0+in, y0+top+in, x1-in, y0+top+thumb_h-in);
	}
}

void ui_tree_begin(struct list *list, int count, int req_w, int req_h, int is_tree)
{
	static int start_scroll_y = 0; /* we can only drag in one list at a time, so static is safe */

	fz_irect outer_area = ui_pack(req_w, req_h);
	fz_irect area = { outer_area.x0+2, outer_area.y0+2, outer_area.x1-2, outer_area.y1-2 };

	int max_scroll_y = count * ui.lineheight - (area.y1-area.y0);

	if (max_scroll_y > 0)
		area.x1 -= 16;

	if (ui_mouse_inside(area))
	{
		ui.hot = list;
		if (!ui.active && ui.middle)
		{
			ui.active = list;
			start_scroll_y = list->scroll_y;
		}
	}

	/* middle button dragging */
	if (ui.active == list)
		list->scroll_y = start_scroll_y + (ui.middle_y - ui.y) * 5;

	/* scroll wheel events */
	/* SmokeProof: a list that has nothing to scroll leaves the wheel to
	 * the panel around it. */
	if (ui.hot == list && max_scroll_y > 0)
	{
		list->scroll_y -= ui_wheel_y();
		ui.scroll_y = 0; /* SmokeProof: taken, not for the panel around */
	}

	/* keyboard keys */
	if (ui.hot == list && ui.key == KEY_HOME)
		list->scroll_y = 0;
	if (ui.hot == list && ui.key == KEY_END)
		list->scroll_y = max_scroll_y;
	if (ui.hot == list && ui.key == KEY_PAGE_UP)
		list->scroll_y -= ((area.y1 - area.y0) / ui.lineheight) * ui.lineheight;
	if (ui.hot == list && ui.key == KEY_PAGE_DOWN)
		list->scroll_y += ((area.y1 - area.y0) / ui.lineheight) * ui.lineheight;

	/* clamp scrolling to client area */
	if (list->scroll_y >= max_scroll_y)
		list->scroll_y = max_scroll_y;
	if (list->scroll_y < 0)
		list->scroll_y = 0;

	ui_draw_bevel_rect(outer_area, UI_COLOR_TEXT_BG, 1);
	if (max_scroll_y > 0)
	{
		ui_scrollbar(area.x1, area.y0, area.x1+16, area.y1,
				&list->scroll_y, area.y1-area.y0, count * ui.lineheight, NULL);
	}

	list->is_tree = is_tree;
	list->area = area;
	list->item_y = area.y0 - list->scroll_y;

	glScissor(list->area.x0, ui.window_h-list->area.y1, list->area.x1-list->area.x0, list->area.y1-list->area.y0);
	glEnable(GL_SCISSOR_TEST);
}

int ui_tree_item(struct list *list, const void *id, const char *label, int selected, int depth, int is_branch, int *is_open)
{
	fz_irect area = { list->area.x0, list->item_y, list->area.x1, list->item_y + ui.lineheight };
	int x_handle, x_item;

	x_item = ui.lineheight / 4;
	x_item += depth * ui.lineheight;
	x_handle = x_item;
	if (list->is_tree)
		x_item += ui_measure_character(0x25BC) + ui.lineheight / 4;

	/* only process visible items */
	if (area.y1 >= list->area.y0 && area.y0 <= list->area.y1)
	{
		if (ui_mouse_inside(list->area) && ui_mouse_inside(area))
		{
			if (list->is_tree && ui.x < area.x0 + x_item)
			{
				ui.hot = is_open;
			}
			else
				ui.hot = id;
			if (!ui.active && ui.down)
			{
				if (list->is_tree && ui.hot == is_open)
					*is_open = !*is_open;
				ui.active = ui.hot;
			}
		}

		if (ui.active == id || selected)
		{
			glColorHex(UI_COLOR_TEXT_SEL_BG);
			glRectf(area.x0, area.y0, area.x1, area.y1);
			glColorHex(UI_COLOR_TEXT_SEL_FG);
		}
		else
		{
			glColorHex(UI_COLOR_TEXT_FG);
		}

		ui_draw_string(area.x0 + x_item, area.y0, label);
		if (list->is_tree && is_branch)
			ui_draw_character(area.x0 + x_handle, area.y0,
				*is_open ? 0x25BC : 0x25B6);
	}

	list->item_y += ui.lineheight;

	/* trigger on mouse up */
	return ui.active == id && !ui.down;
}

void ui_list_begin(struct list *list, int count, int req_w, int req_h)
{
	ui_tree_begin(list, count, req_w, req_h, 0);
}

int ui_list_item(struct list *list, const void *id, const char *label, int selected)
{
	return ui_tree_item(list, id, label, selected, 0, 0, NULL);
}

void ui_tree_end(struct list *list)
{
	glDisable(GL_SCISSOR_TEST);
}

void ui_list_end(struct list *list)
{
	ui_tree_end(list);
}

void ui_label_with_scrollbar(char *text, int width, int height, int *scroll, int *sticky)
{
	struct line lines[500];
	fz_irect area;
	int n;

	area = ui_pack(width, height);
	n = ui_break_lines(text, lines, nelem(lines), area.x1-area.x0 - 16, NULL);
	if (n > (area.y1-area.y0) / ui.lineheight)
	{
		if (ui_mouse_inside(area))
		{
			*scroll -= ui_wheel_y();
			if (ui.scroll_y != 0 && sticky)
				*sticky = 0;
			ui.scroll_y = 0; /* SmokeProof: taken, not for the panel around */
		}
		ui_scrollbar(area.x1-16, area.y0, area.x1, area.y1,
				scroll, area.y1-area.y0, n * ui.lineheight, sticky);
	}
	else
		*scroll = 0;

	glScissor(area.x0, ui.window_h-area.y1, area.x1-area.x0-16, area.y1-area.y0);
	glEnable(GL_SCISSOR_TEST);
	glColorHex(UI_COLOR_TEXT_FG);
	ui_draw_lines(area.x0, area.y0 - *scroll, lines, n);
	glDisable(GL_SCISSOR_TEST);
}

int ui_popup(const void *id, const char *label, int is_button, int count)
{
	return ui_popup_aux(id, label, is_button, count, 0);
}

/* SmokeProof: the triangle of a menu, as large as the text, around a point. */
static void ui_draw_menu_arrow(float cx, float cy)
{
	float k = fz_max(1, ui.lineheight / 18.0f);
	float w = fz_min(4 * k, 8), h = fz_min(4 * k, 8);
	glBegin(GL_TRIANGLES);
	glVertex2f(cx - w, cy - h / 2);
	glVertex2f(cx + w, cy - h / 2);
	glVertex2f(cx, cy + h / 2);
	glEnd();
}

int ui_popup_aux(const void *id, const char *label, int is_button, int count, int flags)
{
	int width = ui_measure_string(ui_tr(label));
	fz_irect area = ui_pack(width + 22 + 6, ui.gridsize);
	fz_irect menu_area;
	int pressed = 0;
	int disabled = (flags & 1);

	if (!disabled)
	{
		if (ui_mouse_inside(area))
		{
			ui.hot = id;
			if (!ui.active && ui.down)
				ui.active = id;
		}

		pressed = (ui.active == id);
	}

	if (is_button)
	{
		ui_draw_bevel_rect(area, UI_COLOR_BUTTON, pressed);
		glColorHex(disabled? UI_COLOR_TEXT_GRAY : UI_COLOR_TEXT_FG);
		ui_draw_string(area.x0 + 6+pressed, area.y0 + ((area.y1 - area.y0) - ui.lineheight) / 2 + pressed, ui_tr(label));
		ui_draw_menu_arrow(area.x1 + pressed - 11, (area.y0 + area.y1) / 2 + pressed);
	}
	else
	{
		fz_irect arrow = { area.x1-22, area.y0+2, area.x1-2, area.y1-2 };
		ui_draw_bevel_rect(area, UI_COLOR_TEXT_BG, 1);
		glColorHex(disabled ? UI_COLOR_TEXT_GRAY : UI_COLOR_TEXT_FG);
		ui_draw_string(area.x0 + 6, area.y0 + ((area.y1 - area.y0) - ui.lineheight) / 2, ui_tr(label));
		ui_draw_ibevel_rect(arrow, UI_COLOR_BUTTON, pressed);

		glColorHex(disabled ? UI_COLOR_TEXT_GRAY : UI_COLOR_TEXT_FG);
		ui_draw_menu_arrow(area.x1 + pressed - 12, (area.y0 + area.y1) / 2 + pressed);
	}

	if (pressed)
	{
		ui.overlay = 1;

		glNewList(ui.overlay_list, GL_COMPILE);

		/* Area inside the border line */
		menu_area.x0 = area.x0+1;
		menu_area.x1 = area.x1-1; // TODO: width of submenu
		if (area.y1+2 + count * ui.lineheight < ui.window_h)
		{
			menu_area.y0 = area.y1+2;
			menu_area.y1 = menu_area.y0 + count * ui.lineheight;
		}
		else
		{
			menu_area.y1 = area.y0-2;
			menu_area.y0 = menu_area.y1 - count * ui.lineheight;
		}

		glColorHex(UI_COLOR_TEXT_FG);
		glRectf(menu_area.x0-1, menu_area.y0-1, menu_area.x1+1, menu_area.y1+1);
		glColorHex(UI_COLOR_TEXT_BG);
		glRectf(menu_area.x0, menu_area.y0, menu_area.x1, menu_area.y1);

		ui_pack_push(menu_area);
		ui_layout(T, X, NW, 0, 0);
	}

	return pressed;
}

int ui_popup_item(const char *title)
{
	return ui_popup_item_aux(title, 0);
}

int ui_popup_item_aux(const char *title, int flags)
{
	fz_irect area = ui_pack(0, ui.lineheight);
	int disabled = (flags & 1);

	if (!disabled && ui_mouse_inside(area))
	{
		ui.hot = title;
		glColorHex(UI_COLOR_TEXT_SEL_BG);
		glRectf(area.x0, area.y0, area.x1, area.y1);
		glColorHex(UI_COLOR_TEXT_SEL_FG);
		ui_draw_string(area.x0 + 4, area.y0, ui_tr(title));
	}
	else
	{
		glColorHex(disabled ? UI_COLOR_TEXT_GRAY : UI_COLOR_TEXT_FG);
		ui_draw_string(area.x0 + 4, area.y0, ui_tr(title));
	}

	return !disabled && ui.hot == title && !ui.down;
}

void ui_popup_end(void)
{
	glEndList();
	ui_pack_pop();
}

int ui_select(const void *id, const char *current, const char *options[], int n)
{
	return ui_select_aux(id, current, options, n, 0);
}

int ui_select_aux(const void *id, const char *current, const char *options[], int n, int flags)
{
	int i, choice = -1;
	if (ui_popup_aux(id, current, 0, n, flags))
	{
		for (i = 0; i < n; ++i)
			if (ui_popup_item_aux(options[i], flags))
				choice = i;
		ui_popup_end();
	}
	return choice;
}

void ui_select_annot(pdf_annot *annot)
{
	pdf_drop_annot(ctx, ui.selected_annot);
	ui.selected_annot = annot;
}

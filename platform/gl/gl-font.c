// Copyright (C) 2004-2021 Artifex Software, Inc.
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

/*
 * A very simple font cache and rasterizer that uses FreeType
 * to draw fonts from a single OpenGL texture. The code uses
 * a linear-probe hashtable, and writes new glyphs into
 * the texture using glTexSubImage2D. When the texture fills
 * up, or the hash table gets too crowded, the cache is emptied.
 *
 * This is designed to be used for horizontal text only,
 * and draws unhinted text with subpixel accurate metrics
 * and kerning. As such, you should always call the drawing
 * function with an orthogonal transform that maps units
 * to pixels accurately.
 */

#include "gl-app.h"

#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>

#include <ft2build.h>
#include FT_FREETYPE_H

#define PADDING 1		/* set to 0 to save some space but disallow arbitrary transforms */

#define MAXGLYPHS 4093	/* prime number for hash table goodness */
#define CACHESIZE 1024
#define XPRECISION 4
#define YPRECISION 1

struct key
{
	fz_font *font;
	float size;
	short gid;
	unsigned char subx;
	unsigned char suby;
};

struct glyph
{
	char lsb, top, w, h;
	short s, t;
};

struct table
{
	struct key key;
	struct glyph glyph;
};

static struct table g_table[MAXGLYPHS];
static int g_table_load = 0;
static unsigned int g_cache_tex = 0;
static int g_cache_w = CACHESIZE;
static int g_cache_h = CACHESIZE;
static int g_cache_row_y = 0;
static int g_cache_row_x = 0;
static int g_cache_row_h = 0;

static fz_font *g_font = NULL;
static fz_font *g_cjk_font = NULL;

/*
	SmokeProof: the fonts of the interface. Latin text is set in a monospaced
	font and Japanese in a sans serif, both taken from the system, the
	first of each list that is there. Without one, the fonts that are
	built in do: a Courier for Latin, and for Japanese whatever the
	fallback finds, as before.
*/
static const struct { const char *path; int index; } mono_fonts[] = {
#if defined(__APPLE__)
	{ "/System/Library/Fonts/Menlo.ttc", 0 },
	{ "/System/Library/Fonts/Monaco.ttf", 0 },
#elif defined(_WIN32)
	{ "C:\\Windows\\Fonts\\consola.ttf", 0 },
	{ "C:\\Windows\\Fonts\\cour.ttf", 0 },
#else
	{ "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 0 },
	{ "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf", 0 },
	{ "/usr/share/fonts/TTF/DejaVuSansMono.ttf", 0 },
	{ "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", 0 },
	{ "/usr/share/fonts/truetype/noto/NotoSansMono-Regular.ttf", 0 },
#endif
};

static const struct { const char *path; int index; } cjk_fonts[] = {
#if defined(__APPLE__)
	{ "/System/Library/Fonts/\343\203\222\343\203\251\343\202\255\343\202\231\343\203\216\350\247\222\343\202\263\343\202\231\343\202\267\343\203\203\343\202\257 W3.ttc", 0 },
	{ "/System/Library/Fonts/Hiragino Sans GB.ttc", 0 },
#elif defined(_WIN32)
	{ "C:\\Windows\\Fonts\\YuGothM.ttc", 0 },
	{ "C:\\Windows\\Fonts\\meiryo.ttc", 0 },
	{ "C:\\Windows\\Fonts\\msgothic.ttc", 0 },
#else
	{ "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 0 },
	{ "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", 0 },
	{ "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc", 0 },
	{ "/usr/share/fonts/opentype/noto/NotoSansCJKjp-Regular.otf", 0 },
	{ "/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf", 0 },
	{ "/usr/share/fonts/truetype/takao-gothic/TakaoGothic.ttf", 0 },
#endif
};

/* SmokeProof: the fonts the user chose, if any: the file, and the PostScript
 * name of the face in it. */
static char *user_font_path[2];
static char *user_font_ps[2];

/* The face of that name in the file; the first one when none has it. */
static fz_font *load_named_font(const char *path, const char *ps)
{
	fz_buffer *buf = NULL;
	fz_font *font = NULL, *first = NULL;
	int i;

	if (!path || !fz_file_exists(ctx, path))
		return NULL;
	fz_var(buf);
	fz_var(font);
	fz_var(first);
	fz_try(ctx)
	{
		buf = fz_read_file(ctx, path);
		for (i = 0; i < 64; i++)
		{
			fz_font *f = NULL;
			const char *name;
			fz_try(ctx)
				f = fz_new_font_from_buffer(ctx, NULL, buf, i, 0);
			fz_catch(ctx)
				f = NULL;
			if (!f)
				break;
			int same;
			/* FreeType allocates through the context: under its lock. */
			fz_ft_lock(ctx);
			name = FT_Get_Postscript_Name((FT_Face)fz_font_ft_face(ctx, f));
			same = name && ps && !strcmp(name, ps);
			fz_ft_unlock(ctx);
			if (!ps || !ps[0] || same)
			{
				font = f;
				break;
			}
			if (!first)
				first = f;
			else
				fz_drop_font(ctx, f);
		}
	}
	fz_always(ctx)
		fz_drop_buffer(ctx, buf);
	fz_catch(ctx)
		font = NULL;
	if (font)
	{
		fz_drop_font(ctx, first);
		return font;
	}
	return first;
}

static fz_font *load_system_font(const char *path, int index)
{
	fz_font *font = NULL;
	if (!fz_file_exists(ctx, path))
		return NULL;
	fz_try(ctx)
		font = fz_new_font_from_file(ctx, NULL, path, index, 0);
	fz_catch(ctx)
		font = NULL;
	return font;
}

static void clear_font_cache(void)
{
#if PADDING > 0
	unsigned char *zero = malloc((size_t)g_cache_w * g_cache_h);
	memset(zero, 0, (size_t)g_cache_w * g_cache_h);
	glBindTexture(GL_TEXTURE_2D, g_cache_tex);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, g_cache_w, g_cache_h, GL_ALPHA, GL_UNSIGNED_BYTE, zero);
	free(zero);
#endif

	memset(g_table, 0, sizeof(g_table));
	g_table_load = 0;

	g_cache_row_y = PADDING;
	g_cache_row_x = PADDING;
	g_cache_row_h = 0;
}

static void load_fonts(void);

void ui_init_fonts(void)
{

	glGenTextures(1, &g_cache_tex);
	glBindTexture(GL_TEXTURE_2D, g_cache_tex);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, g_cache_w, g_cache_h, 0, GL_ALPHA, GL_UNSIGNED_BYTE, NULL);

	clear_font_cache();

	load_fonts();
}

/* The fonts the user chose, else the first of each list that is there. */
static void load_fonts(void)
{
	const unsigned char *data;
	int size;
	int i;

	if (!g_font && user_font_path[0])
	{
		g_font = load_named_font(user_font_path[0], user_font_ps[0]);
		if (!g_font)
		{
			/* It is not there any more: the default, and say so. */
			free(user_font_path[0]); user_font_path[0] = NULL;
			free(user_font_ps[0]); user_font_ps[0] = NULL;
		}
	}
	if (!g_cjk_font && user_font_path[1])
	{
		g_cjk_font = load_named_font(user_font_path[1], user_font_ps[1]);
		if (!g_cjk_font)
		{
			free(user_font_path[1]); user_font_path[1] = NULL;
			free(user_font_ps[1]); user_font_ps[1] = NULL;
		}
	}
	for (i = 0; !g_font && i < (int)nelem(mono_fonts); i++)
		g_font = load_system_font(mono_fonts[i].path, mono_fonts[i].index);
	for (i = 0; !g_cjk_font && i < (int)nelem(cjk_fonts); i++)
		g_cjk_font = load_system_font(cjk_fonts[i].path, cjk_fonts[i].index);
	if (!g_font)
	{
		data = fz_lookup_base14_font(ctx, "Courier", &size);
		if (!data)
			data = fz_lookup_builtin_font(ctx, "Charis SIL", 0, 0, &size);
		g_font = fz_new_font_from_memory(ctx, NULL, data, size, 0, 0);
	}
}

/* SmokeProof: another font for Latin text (japanese 0) or for Japanese text
 * (1); a path of NULL is the default again. Returns 0, and keeps the font
 * there was, when the file cannot be used. */
int ui_set_font(int japanese, const char *path, const char *ps)
{
	fz_font **slot = japanese ? &g_cjk_font : &g_font;
	int k = japanese ? 1 : 0;
	fz_font *font = NULL;

	if (!g_cache_tex)
	{
		/* Before the window is there: what to load when it is. */
		free(user_font_path[k]);
		free(user_font_ps[k]);
		user_font_path[k] = (path && path[0]) ? strdup(path) : NULL;
		user_font_ps[k] = (path && path[0] && ps && ps[0]) ? strdup(ps) : NULL;
		return 1;
	}
	if (path && path[0])
	{
		font = load_named_font(path, ps);
		if (!font)
			return 0;
	}
	free(user_font_path[k]);
	free(user_font_ps[k]);
	user_font_path[k] = font ? strdup(path) : NULL;
	user_font_ps[k] = (font && ps) ? strdup(ps) : NULL;
	fz_drop_font(ctx, *slot);
	*slot = font;
	if (!font)
		load_fonts();
	clear_font_cache();
	return 1;
}

const char *ui_font_path(int japanese)
{
	return user_font_path[japanese ? 1 : 0];
}

const char *ui_font_ps(int japanese)
{
	return user_font_ps[japanese ? 1 : 0];
}

static int cmp_font_info(const void *a, const void *b)
{
	return strcmp(((const struct ui_font_info *)a)->name, ((const struct ui_font_info *)b)->name);
}

/* The fonts to choose from, found once: what the system lists on macOS,
 * elsewhere the ones of the lists above that are there. */
/* Start finding them, where that takes long, before they are asked for. */
void ui_font_list_prepare(void)
{
#if defined(__APPLE__)
	ui_mac_font_list_prepare();
#endif
}

int ui_font_list(struct ui_font_info **out)
{
	static struct ui_font_info *list = NULL;
	static int n = -1;
	if (n < 0)
	{
#if defined(__APPLE__)
		n = ui_mac_font_list(&list);
#else
		int i;
		list = calloc(nelem(mono_fonts) + nelem(cjk_fonts), sizeof *list);
		n = 0;
		for (i = 0; list && i < (int)(nelem(mono_fonts) + nelem(cjk_fonts)); i++)
		{
			int cjk = i >= (int)nelem(mono_fonts);
			const char *path = cjk ? cjk_fonts[i - nelem(mono_fonts)].path : mono_fonts[i].path;
			const char *base = strrchr(path, '/');
			if (!base) base = strrchr(path, '\\');
			if (!fz_file_exists(ctx, path))
				continue;
			list[n].name = strdup(base ? base + 1 : path);
			list[n].path = strdup(path);
			list[n].ps = NULL;
			list[n].latin = !cjk;
			list[n].japanese = cjk;
			n++;
		}
#endif
		if (n < 0)
			n = 0;
		if (n > 0)
			qsort(list, n, sizeof *list, cmp_font_info);
	}
	*out = list;
	return n;
}

/* SmokeProof: the glyphs in the cache were made for another size. */
void ui_clear_font_cache(void)
{
	clear_font_cache();
}

void ui_finish_fonts(void)
{
	clear_font_cache();
	fz_drop_font(ctx, g_font);
	fz_drop_font(ctx, g_cjk_font);
}

static unsigned int hashfunc(struct key *key)
{
	unsigned char *buf = (unsigned char *)key;
	unsigned int len = sizeof(struct key);
	unsigned int h = 0;
	while (len--)
		h = *buf++ + (h << 6) + (h << 16) - h;
	return h;
}

static unsigned int lookup_table(struct key *key)
{
	unsigned int pos = hashfunc(key) % MAXGLYPHS;
	while (1)
	{
		if (!g_table[pos].key.font) /* empty slot */
			return pos;
		if (!memcmp(key, &g_table[pos].key, sizeof(struct key))) /* matching slot */
			return pos;
		pos = (pos + 1) % MAXGLYPHS;
	}
}

static struct glyph *lookup_glyph(fz_font *font, float size, int gid, float *xp, float *yp)
{
	fz_matrix trm, subpix_trm;
	unsigned char subx, suby;
	fz_pixmap *pixmap;
	struct key key;
	unsigned int pos;
	int w, h;

	/* match fitz's glyph cache quantization */
	trm = fz_scale(size, -size);
	trm.e = *xp;
	trm.f = *yp;
	fz_subpixel_adjust(ctx, &trm, &subpix_trm, &subx, &suby);
	*xp = trm.e;
	*yp = trm.f;

	/*
	 * Look it up in the table
	 */

	memset(&key, 0, sizeof key);
	key.font = font;
	key.size = size;
	key.gid = gid;
	key.subx = subx;
	key.suby = suby;

	pos = lookup_table(&key);
	if (g_table[pos].key.font)
		return &g_table[pos].glyph;

	/*
	 * Render the bitmap
	 */

	glEnd();

	pixmap = fz_render_glyph_pixmap(ctx, font, gid, &subpix_trm, NULL, 8);
	w = pixmap->w;
	h = pixmap->h;

	/*
	 * Find an empty slot in the texture
	 */

	if (g_table_load == (MAXGLYPHS * 3) / 4)
	{
		puts("font cache table full, clearing cache");
		clear_font_cache();
		pos = lookup_table(&key);
	}

	if (h + PADDING > g_cache_h || w + PADDING > g_cache_w)
		return NULL;

	if (g_cache_row_x + w + PADDING > g_cache_w)
	{
		g_cache_row_y += g_cache_row_h + PADDING;
		g_cache_row_x = PADDING;
		g_cache_row_h = 0;
	}
	if (g_cache_row_y + h + PADDING > g_cache_h)
	{
		puts("font cache texture full, clearing cache");
		clear_font_cache();
		pos = lookup_table(&key);
	}

	/*
	 * Copy bitmap into texture
	 */

	memcpy(&g_table[pos].key, &key, sizeof(struct key));
	g_table[pos].glyph.w = pixmap->w;
	g_table[pos].glyph.h = pixmap->h;
	g_table[pos].glyph.lsb = pixmap->x;
	g_table[pos].glyph.top = -pixmap->y;
	g_table[pos].glyph.s = g_cache_row_x;
	g_table[pos].glyph.t = g_cache_row_y;
	g_table_load ++;

	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, pixmap->w);
	glTexSubImage2D(GL_TEXTURE_2D, 0, g_cache_row_x, g_cache_row_y, w, h,
			GL_ALPHA, GL_UNSIGNED_BYTE, pixmap->samples);
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

	fz_drop_pixmap(ctx, pixmap);

	glBegin(GL_QUADS);

	g_cache_row_x += w + PADDING;
	if (g_cache_row_h < h + PADDING)
		g_cache_row_h = h + PADDING;

	return &g_table[pos].glyph;
}

static float ui_draw_glyph(fz_font *font, float size, int gid, float x, float y)
{
	struct glyph *glyph;
	float s0, t0, s1, t1, xc, yc;

	glyph = lookup_glyph(font, size, gid, &x, &y);
	if (!glyph)
		return 0;

	s0 = (float) glyph->s / g_cache_w;
	t0 = (float) glyph->t / g_cache_h;
	s1 = (float) (glyph->s + glyph->w) / g_cache_w;
	t1 = (float) (glyph->t + glyph->h) / g_cache_h;
	xc = floorf(x) + glyph->lsb;
	yc = floorf(y) - glyph->top + glyph->h;

	glTexCoord2f(s0, t0); glVertex2f(xc, yc - glyph->h);
	glTexCoord2f(s1, t0); glVertex2f(xc + glyph->w, yc - glyph->h);
	glTexCoord2f(s1, t1); glVertex2f(xc + glyph->w, yc);
	glTexCoord2f(s0, t1); glVertex2f(xc, yc);

	return fz_advance_glyph(ctx, font, gid, 0) * size;
}

/* SmokeProof: find a glyph for a character of the interface.
 *
 * A character whose script is "common", such as the prolonged sound mark
 * U+30FC or the ideographic full stop, names no script to pick a fallback
 * font by, and came out as a missing glyph in the middle of Japanese text.
 * Such a character is looked for again in the CJK fonts, the Japanese one
 * first when the interface is in Japanese. */
static int ui_encode_character(int c, fz_font **font)
{
	int lang = ui_language_is_japanese() ? FZ_LANG_ja : FZ_LANG_UNSET;
	int gid;

	/* The monospaced font for Latin, the Japanese sans serif for the
	 * rest. Punctuation and symbols that both have come from the font of
	 * the language of the interface. */
	if (g_cjk_font && c >= 0x2000 && (lang == FZ_LANG_ja || c >= 0x2E80))
	{
		gid = fz_encode_character(ctx, g_cjk_font, c);
		if (gid > 0)
		{
			*font = g_cjk_font;
			return gid;
		}
	}
	gid = fz_encode_character(ctx, g_font, c);
	if (gid > 0)
	{
		*font = g_font;
		return gid;
	}
	if (g_cjk_font)
	{
		gid = fz_encode_character(ctx, g_cjk_font, c);
		if (gid > 0)
		{
			*font = g_cjk_font;
			return gid;
		}
	}

	gid = fz_encode_character_with_fallback(ctx, g_font, c, 0, lang, font);
	if (gid == 0 && c >= 0x2000)
	{
		fz_font *cjk;
		int cjk_gid = fz_encode_character_with_fallback(ctx, g_font, c, UCDN_SCRIPT_HAN, FZ_LANG_ja, &cjk);
		if (cjk_gid > 0)
		{
			*font = cjk;
			return cjk_gid;
		}
	}
	return gid;
}

float ui_measure_character(int c)
{
	fz_font *font;
	int gid = ui_encode_character(c, &font);
	return fz_advance_glyph(ctx, font, gid, 0) * ui.fontsize;
}

static float ui_draw_character_imp(float x, float y, int c)
{
	fz_font *font;
	int gid = ui_encode_character(c, &font);
	return ui_draw_glyph(font, ui.fontsize, gid, x, y);
}

static void ui_begin_text(void)
{
	glBindTexture(GL_TEXTURE_2D, g_cache_tex);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glEnable(GL_BLEND);
	glEnable(GL_TEXTURE_2D);
	glBegin(GL_QUADS);
}

static void ui_end_text(void)
{
	glEnd();
	glDisable(GL_TEXTURE_2D);
	glDisable(GL_BLEND);
}

void ui_draw_string(float x, float y, const char *str)
{
	int c;
	ui_begin_text();
	while (*str)
	{
		str += fz_chartorune(&c, str);
		x += ui_draw_character_imp(x, y + ui.baseline, c);
	}
	ui_end_text();
}

void ui_draw_string_part(float x, float y, const char *s, const char *e)
{
	int c;
	ui_begin_text();
	while (s < e)
	{
		s += fz_chartorune(&c, s);
		x += ui_draw_character_imp(x, y + ui.baseline, c);
	}
	ui_end_text();
}

void ui_draw_character(float x, float y, int c)
{
	ui_begin_text();
	ui_draw_character_imp(x, y + ui.baseline, c);
	ui_end_text();
}

float ui_measure_string(const char *str)
{
	int c;
	float x = 0;
	while (*str)
	{
		str += fz_chartorune(&c, str);
		x += ui_measure_character(c);
	}
	return x;
}

float ui_measure_string_part(const char *s, const char *e)
{
	int c;
	float w = 0;
	while (s < e)
	{
		s += fz_chartorune(&c, s);
		w += ui_measure_character(c);
	}
	return w;
}

/* SmokeProof: Japanese text has no spaces to break lines at. A line may also end
 * between two characters when one of them is a CJK character, except where
 * that would put a character that must not begin a line (closing brackets,
 * punctuation, small kana, the prolonged sound mark) at the start of the
 * next line, or leave one that must not end a line (opening brackets) at the
 * end of this one. */

static int is_cjk_character(int c)
{
	return c >= 0x2E80 && !(c >= 0xFB00 && c < 0xFE30);
}

static int must_not_begin_line(int c)
{
	static const int list[] = {
		0x3001, 0x3002, 0xFF0C, 0xFF0E, 0x30FB, 0xFF1A, 0xFF1B, 0xFF1F, 0xFF01,
		0xFF09, 0xFF3D, 0xFF5D, 0x3015, 0x3009, 0x300B, 0x300D, 0x300F, 0x3011,
		0x30FC, 0x3005, 0x2026, 0x2025,
		0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E,
		0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE,
		',', '.', ')', ']', '}', '!', '?', ':', ';', '%',
	};
	int i;
	for (i = 0; i < (int)nelem(list); i++)
		if (list[i] == c)
			return 1;
	return 0;
}

static int must_not_end_line(int c)
{
	static const int list[] = {
		0xFF08, 0xFF3B, 0xFF5B, 0x3014, 0x3008, 0x300A, 0x300C, 0x300E, 0x3010,
		'(', '[', '{',
	};
	int i;
	for (i = 0; i < (int)nelem(list); i++)
		if (list[i] == c)
			return 1;
	return 0;
}

int ui_break_lines(char *a, struct line *lines, int maxlines, int width, int *maxwidth)
{
	/* The last place the line may end: it ends at brk, the next one starts
	 * at brk_next (past the space, if the break is at one), and the text
	 * up to brk is brk_x wide. */
	char *next, *brk = NULL, *brk_next = NULL, *b = a;
	int c, prev = 0, n = 0;
	float brk_x = 0, x = 0, w = 0;

	if (maxwidth)
		*maxwidth = 0;

	while (*b)
	{
		next = b + fz_chartorune(&c, b);
		if (c == '\r' || c == '\n')
		{
			if (lines && n < maxlines)
			{
				lines[n].a = a;
				lines[n].b = b;
			}
			++n;
			if (maxwidth && *maxwidth < x)
				*maxwidth = x;
			a = next;
			x = 0;
			brk = NULL;
			prev = 0;
		}
		else
		{
			if (maxlines > 1)
			{
				if (c == ' ')
				{
					brk = b;
					brk_next = next;
					brk_x = x;
				}
				else if (b > a && prev != ' ' && (is_cjk_character(c) || is_cjk_character(prev)) &&
					!must_not_begin_line(c) && !must_not_end_line(prev))
				{
					brk = brk_next = b;
					brk_x = x;
				}
			}

			w = ui_measure_character(c);
			if (x + w > width)
			{
				if (brk)
				{
					if (lines && n < maxlines)
					{
						lines[n].a = a;
						lines[n].b = brk;
					}
					++n;
					if (maxwidth && *maxwidth < brk_x)
						*maxwidth = brk_x;
					a = next = brk_next;
					x = 0;
					brk = NULL;
					prev = 0;
					b = next;
					continue;
				}
				else
				{
					if (lines && n < maxlines)
					{
						lines[n].a = a;
						lines[n].b = b;
					}
					++n;
					if (maxwidth && *maxwidth < x)
						*maxwidth = x;
					a = b;
					x = w;
					brk = NULL;
				}
			}
			else
			{
				x += w;
			}
			prev = c;
		}
		b = next;
	}

	if (lines && n < maxlines)
	{
		lines[n].a = a;
		lines[n].b = b;
	}
	++n;
	if (maxwidth && *maxwidth < x)
		*maxwidth = x;
	return n < maxlines ? n : maxlines;
}

void ui_draw_lines(float x, float y, struct line *lines, int n)
{
	int i;
	for (i = 0; i < n; ++i)
	{
		ui_draw_string_part(x, y, lines[i].a, lines[i].b);
		y += ui.lineheight;
	}
}

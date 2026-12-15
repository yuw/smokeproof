// Copyright (C) 2026 yuw
//
// This file is part of BiPDF, a modified version of MuPDF.
//
// BiPDF is free software: you can redistribute it and/or modify it under the
// terms of the GNU Affero General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version.
//
// BiPDF is distributed in the hope that it will be useful, but WITHOUT ANY
// WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
// details.
//
// You should have received a copy of the GNU Affero General Public License
// along with BiPDF. If not, see <https://www.gnu.org/licenses/agpl-3.0.en.html>

#ifndef BIPDF_INSPECT_H
#define BIPDF_INSPECT_H

#include "mupdf/fitz.h"
#include "mupdf/pdf.h"

/*
	BiPDF's inspection of what a page draws.

	A page is run once through an inspection device, which records every
	drawing element in an item list. The list of drawing commands, the
	look-up of the elements under a point, the print checks and the table
	of glyphs used are all derived from that list. Both "bitool inspect"
	and the viewer use it.

	Coordinates are those of the matrix the page was run with. Run the
	page with the identity matrix to get points, with the origin at the
	top left corner of the page as MuPDF has it.
*/

enum
{
	BIPDF_FILL_PATH,
	BIPDF_STROKE_PATH,
	BIPDF_CLIP_PATH,
	BIPDF_CLIP_STROKE_PATH,
	BIPDF_FILL_TEXT,
	BIPDF_STROKE_TEXT,
	BIPDF_CLIP_TEXT,
	BIPDF_CLIP_STROKE_TEXT,
	BIPDF_IGNORE_TEXT,
	BIPDF_FILL_SHADE,
	BIPDF_FILL_IMAGE,
	BIPDF_FILL_IMAGE_MASK,
	BIPDF_CLIP_IMAGE_MASK,
	BIPDF_POP_CLIP,
	BIPDF_BEGIN_MASK,
	BIPDF_END_MASK,
	BIPDF_BEGIN_GROUP,
	BIPDF_END_GROUP,
	BIPDF_BEGIN_TILE,
	BIPDF_END_TILE,
	BIPDF_BEGIN_LAYER,
	BIPDF_END_LAYER,
};

typedef struct
{
	int kind;
	int depth; /* nesting of clips, masks, groups and tiles */
	fz_rect bbox; /* clipped to the clips in force */
	fz_matrix ctm;

	/* Paint. */
	int has_color;
	enum fz_colorspace_type cs_type;
	int cs_is_device;
	int cs_is_icc;
	char cs_name[64];
	char spots[128]; /* names of the colorants of a Separation or DeviceN space */
	int n;
	float color[FZ_MAX_COLORS];
	float alpha;
	fz_color_params cp;
	float linewidth; /* in the coordinates of the run; negative if not stroked */
	int dashed;

	/* Text; one item per span. */
	fz_font *font;
	float font_size; /* in the coordinates of the run */
	int wmode;
	int nglyphs;
	int nmissing; /* glyphs that are glyph 0, ".notdef" */
	int *gid, *ucs, *cid;
	char *text; /* UTF-8 */

	/* Images. */
	int img_w, img_h, img_bpc, img_n;
	int img_has_mask;
	float ppi_x, ppi_y; /* effective resolution, when the run is in points */

	/* Groups and masks. */
	int blendmode, isolated, knockout, luminosity;

	/* Layers. */
	char *name;
} bipdf_item;

typedef struct
{
	int len, cap;
	bipdf_item *items;
} bipdf_item_list;

bipdf_item_list *bipdf_new_item_list(fz_context *ctx);
void bipdf_drop_item_list(fz_context *ctx, bipdf_item_list *list);

/* A device that appends everything drawn to it to the list. */
fz_device *bipdf_new_inspect_device(fz_context *ctx, bipdf_item_list *list);

/* Run the contents of a page (without annotations) in points. */
bipdf_item_list *bipdf_inspect_page(fz_context *ctx, pdf_page *page);

const char *bipdf_item_kind_name(int kind);

/* Does the item put ink (or a clip made of it) on the page? */
int bipdf_item_paints(const bipdf_item *item);

/* One line that describes the item. */
void bipdf_format_item(fz_context *ctx, fz_buffer *buf, const bipdf_item *item);

/* Several lines with everything known about the item. */
void bipdf_format_item_details(fz_context *ctx, fz_buffer *buf, const bipdf_item *item);

/*
	The painting items whose bounding box holds the point, topmost first.
	Returns how many were stored in hits.
*/
int bipdf_hit_items(const bipdf_item_list *list, fz_point p, int *hits, int max);

/*
	Print checks for one page: page boxes, color spaces, effective image
	resolution, transparency, overprint, hairlines, fonts that are not
	embedded and glyphs that are missing.

	min_ppi is the resolution below which an image is reported; images of
	one bit per pixel are held to twice that. Returns the number of
	findings that deserve attention.
*/
int bipdf_print_checks(fz_context *ctx, fz_output *out, pdf_page *page, const bipdf_item_list *list, float min_ppi);

/*
	Show an object as a tree, following references max_depth levels down.
	Objects already shown are not shown again. obj may be a reference or,
	like the trailer, a dictionary held directly.
*/
void bipdf_print_tree(fz_context *ctx, fz_output *out, pdf_document *doc, pdf_obj *obj, int max_depth);

/*
	List the fonts in the resources of a page: type, font program, encoding,
	character collection, ToUnicode, and how many glyphs the page draws with
	each. list may be NULL.
*/
void bipdf_print_page_fonts(fz_context *ctx, fz_output *out, pdf_page *page, const bipdf_item_list *list);

/*
	The name of a paper size, for a width and a height in points: "A4",
	"ISO B5", "JIS B5", "ISO C5", and "A4 (landscape)" for one that lies
	on its side. The A series is the same in ISO 216 and in JIS P 0138 and
	has the bare name; the B series differs (ISO B5 is 176 x 250 mm, JIS
	B5 is 182 x 257 mm) and always says which it is. The C series is ISO
	269. A size matches when both sides are within 0.6 mm, which allows
	for sizes rounded to whole points.

	Writes the name into buf and returns it, or returns NULL when the size
	is none of these.
*/
const char *bipdf_paper_size_name(float w, float h, char *buf, size_t size);

/*
	The language of what is written for a reader: the details of an item,
	the print checks, the list of fonts, and the output of "bitool
	inspect". This is one setting for the whole program, not one for each
	context.

	bipdf_choose_language takes "ja", "en", or "auto" (the same as NULL):
	Japanese if the environment is Japanese, English if not. It returns 0
	for a name it does not know. Until a language is chosen, the
	environment decides.

	The environment is Japanese when LC_ALL or LC_MESSAGES names Japanese;
	when neither is set, when the first of the preferred languages of the
	system is Japanese (macOS) or the language of the user interface is
	(Windows); and failing those, when LANG names Japanese.
*/
int bipdf_choose_language(const char *name);
void bipdf_set_japanese(int on);
int bipdf_is_japanese(void);
int bipdf_environment_is_japanese(void);

/*
	Find text in the objects of a document and in the content streams of
	its pages and form XObjects.

	where says what the match is in: BIPDF_IN_OBJECT (num is the object;
	page and line are 0), BIPDF_IN_PAGE (page is the page number from 1,
	num the stream object, line the line in the decoded stream) or
	BIPDF_IN_FORM (num is the form XObject, line the line in its stream).
	excerpt is the text around the match, on one line.

	Returns the number of matches.
*/
enum { BIPDF_IN_OBJECT, BIPDF_IN_PAGE, BIPDF_IN_FORM };

typedef void (bipdf_match_fn)(fz_context *ctx, void *arg, int where, int page, int num, int line, const char *excerpt);

int bipdf_search(fz_context *ctx, pdf_document *doc, const char *text, int ignore_case, bipdf_match_fn *fn, void *arg);

#endif

// Copyright (C) 2026 yuw
//
// This file is part of SmokeProof, a modified version of MuPDF.
//
// SmokeProof is free software: you can redistribute it and/or modify it under the
// terms of the GNU Affero General Public License as published by the Free
// Software Foundation, either version 3 of the License, or (at your option)
// any later version.
//
// SmokeProof is distributed in the hope that it will be useful, but WITHOUT ANY
// WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
// details.
//
// You should have received a copy of the GNU Affero General Public License
// along with SmokeProof. If not, see <https://www.gnu.org/licenses/agpl-3.0.en.html>

#include "mupdf/fitz.h"
#include "mupdf/pdf.h"
#include "mupdf/smokeproof-inspect.h"

/* The reports made for a reader are in English or in Japanese: see
 * smokeproof_choose_language. The one-line description of an item and the tree of
 * objects stay as they are: they are made of names that belong to PDF. */

#define T(en, ja) (smokeproof_is_japanese() ? ja : en)

/* The plural ending of an English noun; Japanese has none. */
static const char *plural(int n)
{
	return (smokeproof_is_japanese() || n == 1) ? "" : "s";
}

#include <string.h>
#include <math.h>

/* Item lists */

smokeproof_item_list *
smokeproof_new_item_list(fz_context *ctx)
{
	return fz_malloc_struct(ctx, smokeproof_item_list);
}

void
smokeproof_drop_item_list(fz_context *ctx, smokeproof_item_list *list)
{
	int i;
	if (!list)
		return;
	for (i = 0; i < list->len; i++)
	{
		smokeproof_item *it = &list->items[i];
		fz_drop_font(ctx, it->font);
		fz_free(ctx, it->gid);
		fz_free(ctx, it->ucs);
		fz_free(ctx, it->cid);
		fz_free(ctx, it->text);
		fz_free(ctx, it->name);
	}
	fz_free(ctx, list->items);
	fz_free(ctx, list);
}

/* The inspection device */

typedef struct
{
	fz_device super;
	smokeproof_item_list *list;
	int depth, cap;
	fz_rect *clip; /* clip[depth] is the clip in force */
} smokeproof_inspect_device;

static smokeproof_item *
push_item(fz_context *ctx, smokeproof_inspect_device *dev, int kind, fz_matrix ctm)
{
	smokeproof_item_list *list = dev->list;
	smokeproof_item *it;

	if (list->len == list->cap)
	{
		int cap = list->cap ? list->cap * 2 : 256;
		list->items = fz_realloc_array(ctx, list->items, cap, smokeproof_item);
		list->cap = cap;
	}
	it = &list->items[list->len];
	memset(it, 0, sizeof *it);
	it->kind = kind;
	it->depth = dev->depth;
	it->ctm = ctm;
	it->bbox = fz_empty_rect;
	it->alpha = 1;
	it->linewidth = -1;
	list->len++;
	return it;
}

static void
set_bbox(smokeproof_inspect_device *dev, smokeproof_item *it, fz_rect r)
{
	it->bbox = fz_intersect_rect(r, dev->clip[dev->depth]);
}

/* Enter a clip, mask, group or tile. */
static void
push_clip(fz_context *ctx, smokeproof_inspect_device *dev, fz_rect r)
{
	if (dev->depth + 1 >= dev->cap)
	{
		int cap = dev->cap * 2;
		dev->clip = fz_realloc_array(ctx, dev->clip, cap, fz_rect);
		dev->cap = cap;
	}
	dev->clip[dev->depth + 1] = fz_intersect_rect(r, dev->clip[dev->depth]);
	dev->depth++;
}

static void
pop_clip(smokeproof_inspect_device *dev)
{
	if (dev->depth > 0)
		dev->depth--;
}

static void
set_color(fz_context *ctx, smokeproof_item *it, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	int i, n;

	it->alpha = alpha;
	it->cp = cp;
	if (!cs)
		return;

	it->has_color = 1;
	it->cs_type = fz_colorspace_type(ctx, cs);
	it->cs_is_device = fz_colorspace_is_device(ctx, cs);
	it->cs_is_icc = fz_colorspace_is_icc(ctx, cs);
	fz_strlcpy(it->cs_name, fz_colorspace_name(ctx, cs), sizeof it->cs_name);
	n = fz_colorspace_n(ctx, cs);
	it->n = n;
	for (i = 0; i < n && i < FZ_MAX_COLORS; i++)
		it->color[i] = color ? color[i] : 0;

	if (it->cs_type == FZ_COLORSPACE_SEPARATION)
	{
		for (i = 0; i < n; i++)
		{
			const char *name = fz_colorspace_colorant(ctx, cs, i);
			if (i > 0)
				fz_strlcat(it->spots, ", ", sizeof it->spots);
			fz_strlcat(it->spots, name ? name : "?", sizeof it->spots);
		}
	}
}

static void
set_stroke(smokeproof_item *it, const fz_stroke_state *stroke, fz_matrix ctm)
{
	it->linewidth = stroke->linewidth * fz_matrix_expansion(ctm);
	it->dashed = stroke->dash_len > 0;
}

static void
insp_path(fz_context *ctx, smokeproof_inspect_device *dev, int kind, const fz_path *path, const fz_stroke_state *stroke,
	fz_matrix ctm, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	smokeproof_item *it = push_item(ctx, dev, kind, ctm);
	set_bbox(dev, it, fz_bound_path(ctx, path, stroke, ctm));
	set_color(ctx, it, cs, color, alpha, cp);
	if (stroke)
		set_stroke(it, stroke, ctm);
}

static void
insp_fill_path(fz_context *ctx, fz_device *dev, const fz_path *path, int even_odd, fz_matrix ctm,
	fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	insp_path(ctx, (smokeproof_inspect_device *)dev, SMOKEPROOF_FILL_PATH, path, NULL, ctm, cs, color, alpha, cp);
}

static void
insp_stroke_path(fz_context *ctx, fz_device *dev, const fz_path *path, const fz_stroke_state *stroke, fz_matrix ctm,
	fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	insp_path(ctx, (smokeproof_inspect_device *)dev, SMOKEPROOF_STROKE_PATH, path, stroke, ctm, cs, color, alpha, cp);
}

static void
insp_clip_path(fz_context *ctx, fz_device *dev_, const fz_path *path, int even_odd, fz_matrix ctm, fz_rect scissor)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_CLIP_PATH, ctm);
	set_bbox(dev, it, fz_bound_path(ctx, path, NULL, ctm));
	push_clip(ctx, dev, it->bbox);
}

static void
insp_clip_stroke_path(fz_context *ctx, fz_device *dev_, const fz_path *path, const fz_stroke_state *stroke, fz_matrix ctm, fz_rect scissor)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_CLIP_STROKE_PATH, ctm);
	set_bbox(dev, it, fz_bound_path(ctx, path, stroke, ctm));
	set_stroke(it, stroke, ctm);
	push_clip(ctx, dev, it->bbox);
}

/* One item per span of the text. Returns the union of their boxes. */
static fz_rect
insp_text(fz_context *ctx, smokeproof_inspect_device *dev, int kind, const fz_text *text, const fz_stroke_state *stroke,
	fz_matrix ctm, fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	fz_text_span *span;
	fz_rect all = fz_empty_rect;

	for (span = text->head; span; span = span->next)
	{
		smokeproof_item *it = push_item(ctx, dev, kind, ctm);
		fz_buffer *buf = NULL;
		fz_rect bbox = fz_empty_rect;
		fz_matrix tm = span->trm;
		int i;

		fz_var(buf);

		it->font = fz_keep_font(ctx, span->font);
		it->font_size = fz_matrix_expansion(span->trm) * fz_matrix_expansion(ctm);
		it->wmode = span->wmode;
		set_color(ctx, it, cs, color, alpha, cp);
		if (stroke)
			set_stroke(it, stroke, ctm);

		if (span->len > 0)
		{
			it->gid = fz_malloc_array(ctx, span->len, int);
			it->ucs = fz_malloc_array(ctx, span->len, int);
			it->cid = fz_malloc_array(ctx, span->len, int);
		}

		fz_try(ctx)
		{
			buf = fz_new_buffer(ctx, span->len * 3 + 1);
			for (i = 0; i < span->len; i++)
			{
				fz_text_item *item = &span->items[i];
				it->gid[i] = item->gid;
				it->ucs[i] = item->ucs;
				it->cid[i] = item->cid;
				if (item->ucs >= 0)
					fz_append_rune(ctx, buf, item->ucs);
				if (item->gid >= 0)
				{
					tm.e = item->x;
					tm.f = item->y;
					bbox = fz_union_rect(bbox, fz_bound_glyph(ctx, span->font, item->gid, fz_concat(tm, ctm)));
					if (item->gid == 0)
						it->nmissing++;
				}
			}
			it->nglyphs = span->len;
			it->text = fz_strdup(ctx, fz_string_from_buffer(ctx, buf));
		}
		fz_always(ctx)
			fz_drop_buffer(ctx, buf);
		fz_catch(ctx)
			fz_rethrow(ctx);

		if (stroke && !fz_is_empty_rect(bbox))
			bbox = fz_expand_rect(bbox, it->linewidth / 2);
		set_bbox(dev, it, bbox);
		all = fz_union_rect(all, it->bbox);
	}

	return all;
}

static void
insp_fill_text(fz_context *ctx, fz_device *dev, const fz_text *text, fz_matrix ctm,
	fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	insp_text(ctx, (smokeproof_inspect_device *)dev, SMOKEPROOF_FILL_TEXT, text, NULL, ctm, cs, color, alpha, cp);
}

static void
insp_stroke_text(fz_context *ctx, fz_device *dev, const fz_text *text, const fz_stroke_state *stroke, fz_matrix ctm,
	fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	insp_text(ctx, (smokeproof_inspect_device *)dev, SMOKEPROOF_STROKE_TEXT, text, stroke, ctm, cs, color, alpha, cp);
}

static void
insp_clip_text(fz_context *ctx, fz_device *dev_, const fz_text *text, fz_matrix ctm, fz_rect scissor)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	fz_rect r = insp_text(ctx, dev, SMOKEPROOF_CLIP_TEXT, text, NULL, ctm, NULL, NULL, 1, fz_default_color_params);
	push_clip(ctx, dev, r);
}

static void
insp_clip_stroke_text(fz_context *ctx, fz_device *dev_, const fz_text *text, const fz_stroke_state *stroke, fz_matrix ctm, fz_rect scissor)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	fz_rect r = insp_text(ctx, dev, SMOKEPROOF_CLIP_STROKE_TEXT, text, stroke, ctm, NULL, NULL, 1, fz_default_color_params);
	push_clip(ctx, dev, r);
}

static void
insp_ignore_text(fz_context *ctx, fz_device *dev, const fz_text *text, fz_matrix ctm)
{
	insp_text(ctx, (smokeproof_inspect_device *)dev, SMOKEPROOF_IGNORE_TEXT, text, NULL, ctm, NULL, NULL, 1, fz_default_color_params);
}

static void
insp_fill_shade(fz_context *ctx, fz_device *dev_, fz_shade *shade, fz_matrix ctm, float alpha, fz_color_params cp)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_FILL_SHADE, ctm);
	fz_rect r = fz_bound_shade(ctx, shade, ctm);
	set_bbox(dev, it, fz_is_infinite_rect(r) ? dev->clip[dev->depth] : r);
	set_color(ctx, it, shade->colorspace, NULL, alpha, cp);
	it->n = 0; /* a shading has no single color */
}

static void
set_image(fz_context *ctx, smokeproof_inspect_device *dev, smokeproof_item *it, fz_image *img, fz_matrix ctm)
{
	float w = sqrtf(ctm.a * ctm.a + ctm.b * ctm.b);
	float h = sqrtf(ctm.c * ctm.c + ctm.d * ctm.d);
	set_bbox(dev, it, fz_transform_rect(fz_unit_rect, ctm));
	it->img_w = img->w;
	it->img_h = img->h;
	it->img_bpc = img->bpc;
	it->img_n = img->n;
	it->img_has_mask = img->mask != NULL;
	it->ppi_x = w > 0 ? img->w * 72 / w : 0;
	it->ppi_y = h > 0 ? img->h * 72 / h : 0;
}

static void
insp_fill_image(fz_context *ctx, fz_device *dev_, fz_image *img, fz_matrix ctm, float alpha, fz_color_params cp)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_FILL_IMAGE, ctm);
	set_image(ctx, dev, it, img, ctm);
	set_color(ctx, it, img->colorspace, NULL, alpha, cp);
	it->n = 0;
}

static void
insp_fill_image_mask(fz_context *ctx, fz_device *dev_, fz_image *img, fz_matrix ctm,
	fz_colorspace *cs, const float *color, float alpha, fz_color_params cp)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_FILL_IMAGE_MASK, ctm);
	set_image(ctx, dev, it, img, ctm);
	set_color(ctx, it, cs, color, alpha, cp);
}

static void
insp_clip_image_mask(fz_context *ctx, fz_device *dev_, fz_image *img, fz_matrix ctm, fz_rect scissor)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_CLIP_IMAGE_MASK, ctm);
	set_image(ctx, dev, it, img, ctm);
	push_clip(ctx, dev, it->bbox);
}

static void
insp_pop_clip(fz_context *ctx, fz_device *dev_)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	pop_clip(dev);
	push_item(ctx, dev, SMOKEPROOF_POP_CLIP, fz_identity);
}

static void
insp_begin_mask(fz_context *ctx, fz_device *dev_, fz_rect area, int luminosity, fz_colorspace *cs, const float *bc, fz_color_params cp)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_BEGIN_MASK, fz_identity);
	set_bbox(dev, it, area);
	it->luminosity = luminosity;
	/* The matching pop is the pop_clip that ends the masked content. */
	push_clip(ctx, dev, it->bbox);
}

static void
insp_end_mask(fz_context *ctx, fz_device *dev_, fz_function *fn)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	push_item(ctx, dev, SMOKEPROOF_END_MASK, fz_identity);
}

static void
insp_begin_group(fz_context *ctx, fz_device *dev_, fz_rect area, fz_colorspace *cs, int isolated, int knockout, int blendmode, float alpha)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_BEGIN_GROUP, fz_identity);
	set_bbox(dev, it, area);
	if (cs)
		fz_strlcpy(it->cs_name, fz_colorspace_name(ctx, cs), sizeof it->cs_name);
	it->isolated = isolated;
	it->knockout = knockout;
	it->blendmode = blendmode;
	it->alpha = alpha;
	push_clip(ctx, dev, it->bbox);
}

static void
insp_end_group(fz_context *ctx, fz_device *dev_)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	pop_clip(dev);
	push_item(ctx, dev, SMOKEPROOF_END_GROUP, fz_identity);
}

static int
insp_begin_tile(fz_context *ctx, fz_device *dev_, fz_rect area, fz_rect view, float xstep, float ystep, fz_matrix ctm, int id, int doc_id)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_BEGIN_TILE, ctm);
	set_bbox(dev, it, fz_transform_rect(area, ctm));
	push_clip(ctx, dev, dev->clip[dev->depth]);
	return 0;
}

static void
insp_end_tile(fz_context *ctx, fz_device *dev_)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	pop_clip(dev);
	push_item(ctx, dev, SMOKEPROOF_END_TILE, fz_identity);
}

static void
insp_begin_layer(fz_context *ctx, fz_device *dev_, const char *name)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	smokeproof_item *it = push_item(ctx, dev, SMOKEPROOF_BEGIN_LAYER, fz_identity);
	it->name = fz_strdup(ctx, name ? name : "");
}

static void
insp_end_layer(fz_context *ctx, fz_device *dev_)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	push_item(ctx, dev, SMOKEPROOF_END_LAYER, fz_identity);
}

static void
insp_drop_device(fz_context *ctx, fz_device *dev_)
{
	smokeproof_inspect_device *dev = (smokeproof_inspect_device *)dev_;
	fz_free(ctx, dev->clip);
}

fz_device *
smokeproof_new_inspect_device(fz_context *ctx, smokeproof_item_list *list)
{
	smokeproof_inspect_device *dev = fz_new_derived_device(ctx, smokeproof_inspect_device);

	dev->super.drop_device = insp_drop_device;

	dev->super.fill_path = insp_fill_path;
	dev->super.stroke_path = insp_stroke_path;
	dev->super.clip_path = insp_clip_path;
	dev->super.clip_stroke_path = insp_clip_stroke_path;

	dev->super.fill_text = insp_fill_text;
	dev->super.stroke_text = insp_stroke_text;
	dev->super.clip_text = insp_clip_text;
	dev->super.clip_stroke_text = insp_clip_stroke_text;
	dev->super.ignore_text = insp_ignore_text;

	dev->super.fill_shade = insp_fill_shade;
	dev->super.fill_image = insp_fill_image;
	dev->super.fill_image_mask = insp_fill_image_mask;
	dev->super.clip_image_mask = insp_clip_image_mask;

	dev->super.pop_clip = insp_pop_clip;

	dev->super.begin_mask = insp_begin_mask;
	dev->super.end_mask = insp_end_mask;
	dev->super.begin_group = insp_begin_group;
	dev->super.end_group = insp_end_group;

	dev->super.begin_tile = insp_begin_tile;
	dev->super.end_tile = insp_end_tile;

	dev->super.begin_layer = insp_begin_layer;
	dev->super.end_layer = insp_end_layer;

	dev->list = list;
	dev->depth = 0;

	fz_try(ctx)
	{
		dev->cap = 32;
		dev->clip = fz_malloc_array(ctx, dev->cap, fz_rect);
		dev->clip[0] = fz_infinite_rect;
	}
	fz_catch(ctx)
	{
		fz_drop_device(ctx, &dev->super);
		fz_rethrow(ctx);
	}

	return &dev->super;
}

smokeproof_item_list *
smokeproof_inspect_page(fz_context *ctx, pdf_page *page)
{
	smokeproof_item_list *list = smokeproof_new_item_list(ctx);
	fz_device *dev = NULL;

	fz_var(dev);

	fz_try(ctx)
	{
		dev = smokeproof_new_inspect_device(ctx, list);
		pdf_run_page_contents(ctx, page, dev, fz_identity, NULL);
		fz_close_device(ctx, dev);
	}
	fz_always(ctx)
		fz_drop_device(ctx, dev);
	fz_catch(ctx)
	{
		smokeproof_drop_item_list(ctx, list);
		fz_rethrow(ctx);
	}

	return list;
}

/* Describing items */

static const char *kind_names[] = {
	"fill_path",
	"stroke_path",
	"clip_path",
	"clip_stroke_path",
	"fill_text",
	"stroke_text",
	"clip_text",
	"clip_stroke_text",
	"ignore_text",
	"fill_shade",
	"fill_image",
	"fill_image_mask",
	"clip_image_mask",
	"pop_clip",
	"begin_mask",
	"end_mask",
	"begin_group",
	"end_group",
	"begin_tile",
	"end_tile",
	"begin_layer",
	"end_layer",
};

const char *
smokeproof_item_kind_name(int kind)
{
	if (kind < 0 || kind >= (int)nelem(kind_names))
		return "unknown";
	return kind_names[kind];
}

int
smokeproof_item_paints(const smokeproof_item *it)
{
	switch (it->kind)
	{
	case SMOKEPROOF_FILL_PATH:
	case SMOKEPROOF_STROKE_PATH:
	case SMOKEPROOF_FILL_TEXT:
	case SMOKEPROOF_STROKE_TEXT:
	case SMOKEPROOF_FILL_SHADE:
	case SMOKEPROOF_FILL_IMAGE:
	case SMOKEPROOF_FILL_IMAGE_MASK:
		return 1;
	}
	return 0;
}

static int
is_text(const smokeproof_item *it)
{
	return it->kind >= SMOKEPROOF_FILL_TEXT && it->kind <= SMOKEPROOF_IGNORE_TEXT;
}

static int
is_image(const smokeproof_item *it)
{
	return it->kind >= SMOKEPROOF_FILL_IMAGE && it->kind <= SMOKEPROOF_CLIP_IMAGE_MASK;
}

static void
format_color(fz_context *ctx, fz_buffer *buf, const smokeproof_item *it)
{
	int i;
	if (!it->has_color)
		return;
	fz_append_printf(ctx, buf, "%s", it->cs_name);
	if (it->spots[0])
		fz_append_printf(ctx, buf, " (%s)", it->spots);
	if (it->n > 0)
	{
		fz_append_string(ctx, buf, " [");
		for (i = 0; i < it->n && i < FZ_MAX_COLORS; i++)
			fz_append_printf(ctx, buf, "%s%g", i ? " " : "", it->color[i]);
		fz_append_string(ctx, buf, "]");
	}
}

void
smokeproof_format_item(fz_context *ctx, fz_buffer *buf, const smokeproof_item *it)
{
	fz_append_string(ctx, buf, smokeproof_item_kind_name(it->kind));

	if (is_text(it))
	{
		fz_append_printf(ctx, buf, " %s %gpt", it->font ? fz_font_name(ctx, it->font) : "?", it->font_size);
		if (it->text && it->text[0])
			fz_append_printf(ctx, buf, " \"%s\"", it->text);
	}
	else if (is_image(it))
	{
		fz_append_printf(ctx, buf, " %dx%d %gx%g ppi", it->img_w, it->img_h, it->ppi_x, it->ppi_y);
	}
	else if (it->kind == SMOKEPROOF_BEGIN_GROUP)
	{
		fz_append_printf(ctx, buf, " %s alpha=%g%s%s", fz_blendmode_name(it->blendmode), it->alpha,
			it->isolated ? " isolated" : "", it->knockout ? " knockout" : "");
	}
	else if (it->kind == SMOKEPROOF_BEGIN_MASK)
	{
		fz_append_string(ctx, buf, it->luminosity ? " luminosity" : " alpha");
	}
	else if (it->kind == SMOKEPROOF_BEGIN_LAYER)
	{
		fz_append_printf(ctx, buf, " \"%s\"", it->name ? it->name : "");
	}

	if (it->linewidth >= 0)
		fz_append_printf(ctx, buf, " w=%gpt%s", it->linewidth, it->dashed ? " dashed" : "");

	if (it->has_color)
	{
		fz_append_string(ctx, buf, " ");
		format_color(ctx, buf, it);
	}
	if (smokeproof_item_paints(it) && it->alpha != 1)
		fz_append_printf(ctx, buf, " alpha=%g", it->alpha);
	if (it->cp.op)
		fz_append_printf(ctx, buf, " overprint(opm=%d)", it->cp.opm);
}

void
smokeproof_format_item_details(fz_context *ctx, fz_buffer *buf, const smokeproof_item *it)
{
	int i;

	fz_append_printf(ctx, buf, T("command: %s\n", "命令：%s\n"), smokeproof_item_kind_name(it->kind));
	if (!fz_is_empty_rect(it->bbox) && !fz_is_infinite_rect(it->bbox))
		fz_append_printf(ctx, buf, T("bbox: %g %g %g %g\n", "外接矩形：%g %g %g %g\n"), it->bbox.x0, it->bbox.y0, it->bbox.x1, it->bbox.y1);
	fz_append_printf(ctx, buf, T("matrix: %g %g %g %g %g %g\n", "行列：%g %g %g %g %g %g\n"), it->ctm.a, it->ctm.b, it->ctm.c, it->ctm.d, it->ctm.e, it->ctm.f);
	fz_append_printf(ctx, buf, T("depth: %d\n", "入れ子の深さ：%d\n"), it->depth);

	if (it->has_color)
	{
		fz_append_string(ctx, buf, T("color: ", "色："));
		format_color(ctx, buf, it);
		fz_append_string(ctx, buf, "\n");
	}
	if (smokeproof_item_paints(it) || it->kind == SMOKEPROOF_BEGIN_GROUP)
		fz_append_printf(ctx, buf, T("alpha: %g\n", "不透明度：%g\n"), it->alpha);
	if (it->has_color)
		fz_append_printf(ctx, buf, T("overprint: %s (mode %d)\n", "オーバープリント：%s（モード%d）\n"), it->cp.op ? T("yes", "あり") : T("no", "なし"), it->cp.opm);
	if (it->linewidth >= 0)
		fz_append_printf(ctx, buf, T("line width: %gpt (%gmm)%s\n", "線幅：%gpt（%gmm）%s\n"), it->linewidth, it->linewidth * 25.4f / 72, it->dashed ? T(", dashed", "，破線") : "");

	if (is_text(it))
	{
		fz_append_printf(ctx, buf, T("font: %s\n", "フォント：%s\n"), it->font ? fz_font_name(ctx, it->font) : "?");
		if (it->font && fz_font_flags(it->font)->ft_substitute)
			fz_append_string(ctx, buf, T("font is not embedded; a substitute is used\n", "フォントが埋め込まれていないため，代わりのフォントで表示しています\n"));
		fz_append_printf(ctx, buf, T("size: %gpt\n", "サイズ：%gpt\n"), it->font_size);
		fz_append_printf(ctx, buf, T("writing mode: %s\n", "組方向：%s\n"), it->wmode ? T("vertical", "縦組") : T("horizontal", "横組"));
		fz_append_printf(ctx, buf, T("text: %s\n", "文字列：%s\n"), it->text ? it->text : "");
		fz_append_printf(ctx, buf, T("glyphs: %d", "グリフ数：%d"), it->nglyphs);
		if (it->nmissing)
			fz_append_printf(ctx, buf, T(" (%d missing)", "（欠損%d）"), it->nmissing);
		fz_append_string(ctx, buf, "\n");
		for (i = 0; i < it->nglyphs; i++)
		{
			char utf[8] = "";
			if (it->ucs[i] >= 32)
				utf[fz_runetochar(utf, it->ucs[i])] = 0;
			fz_append_printf(ctx, buf, "  gid %d cid %d", it->gid[i], it->cid[i]);
			if (it->ucs[i] >= 0)
				fz_append_printf(ctx, buf, " U+%04X %s", it->ucs[i], utf);
			fz_append_string(ctx, buf, "\n");
		}
	}
	if (is_image(it))
	{
		fz_append_printf(ctx, buf, T("image: %d x %d pixels, %d bpc, %d components%s\n", "画像：%d x %dピクセル，%d bpc，%d成分%s\n"),
			it->img_w, it->img_h, it->img_bpc, it->img_n, it->img_has_mask ? T(", with a mask", "，マスクつき") : "");
		fz_append_printf(ctx, buf, T("effective resolution: %g x %g ppi\n", "実効解像度：%g x %g ppi\n"), it->ppi_x, it->ppi_y);
	}
	if (it->kind == SMOKEPROOF_BEGIN_GROUP)
		fz_append_printf(ctx, buf, T("blend mode: %s%s%s\n", "ブレンドモード：%s%s%s\n"), fz_blendmode_name(it->blendmode),
			it->isolated ? T(", isolated", "，分離") : "", it->knockout ? T(", knockout", "，抜き") : "");
	if (it->kind == SMOKEPROOF_BEGIN_MASK)
		fz_append_printf(ctx, buf, T("soft mask: %s\n", "ソフトマスク：%s\n"), it->luminosity ? T("luminosity", "輝度") : T("alpha", "アルファ"));
	if (it->kind == SMOKEPROOF_BEGIN_LAYER)
		fz_append_printf(ctx, buf, T("layer: %s\n", "レイヤー：%s\n"), it->name ? it->name : "");
}

int
smokeproof_hit_items(const smokeproof_item_list *list, fz_point p, int *hits, int max)
{
	int i, n = 0;
	for (i = list->len - 1; i >= 0 && n < max; i--)
	{
		const smokeproof_item *it = &list->items[i];
		if (smokeproof_item_paints(it) && fz_is_point_inside_rect(p, it->bbox))
			hits[n++] = i;
	}
	return n;
}

/* Print checks */

#define MM(PT) ((PT) * 25.4f / 72)

typedef struct
{
	char name[64 + 128 + 4];
	int count;
	int rgb;
} cs_use;

typedef struct
{
	fz_font *font;
	int glyphs, missing;
} font_use;

static void
count_cs(cs_use *uses, int *n, int max, const smokeproof_item *it)
{
	char name[sizeof uses->name];
	int i;

	if (!it->has_color)
		return;
	if (it->spots[0])
		fz_snprintf(name, sizeof name, "%s (%s)", it->cs_name, it->spots);
	else
		fz_strlcpy(name, it->cs_name, sizeof name);

	for (i = 0; i < *n; i++)
	{
		if (!strcmp(uses[i].name, name))
		{
			uses[i].count++;
			return;
		}
	}
	if (*n < max)
	{
		fz_strlcpy(uses[*n].name, name, sizeof uses->name);
		uses[*n].count = 1;
		uses[*n].rgb = it->cs_type == FZ_COLORSPACE_RGB || it->cs_type == FZ_COLORSPACE_BGR;
		(*n)++;
	}
}

static void
count_font(font_use *uses, int *n, int max, const smokeproof_item *it)
{
	int i;

	if (!it->font)
		return;
	for (i = 0; i < *n; i++)
		if (uses[i].font == it->font)
			break;
	if (i == *n)
	{
		if (*n == max)
			return;
		uses[i].font = it->font;
		uses[i].glyphs = uses[i].missing = 0;
		(*n)++;
	}
	uses[i].glyphs += it->nglyphs;
	uses[i].missing += it->nmissing;
}

/*
	Report the fonts in a resource dictionary, and in the forms and patterns
	it refers to, that have no font program in the file. What the device
	sees cannot tell: one of the standard 14 fonts that is not embedded is
	drawn with a built-in font and not marked as a substitute.
*/
typedef struct
{
	int nums[1024];
	int len;
} visited_objs;

static int
visit_obj(fz_context *ctx, visited_objs *v, pdf_obj *obj)
{
	int num = pdf_to_num(ctx, obj);
	int i;
	if (num <= 0)
		return 1;
	for (i = 0; i < v->len; i++)
		if (v->nums[i] == num)
			return 0;
	if (v->len == (int)nelem(v->nums))
		return 0;
	v->nums[v->len++] = num;
	return 1;
}

static int
check_embedding(fz_context *ctx, fz_output *out, pdf_obj *res, visited_objs *v, int depth)
{
	pdf_obj *dict;
	int i, n, found = 0;

	if (!pdf_is_dict(ctx, res) || depth > 16)
		return 0;

	dict = pdf_dict_get(ctx, res, PDF_NAME(Font));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
	{
		pdf_obj *font = pdf_dict_get_val(ctx, dict, i);
		pdf_obj *descendant = pdf_array_get(ctx, pdf_dict_get(ctx, font, PDF_NAME(DescendantFonts)), 0);
		pdf_obj *fd = pdf_dict_get(ctx, descendant ? descendant : font, PDF_NAME(FontDescriptor));

		if (!visit_obj(ctx, v, font))
			continue;
		if (pdf_name_eq(ctx, pdf_dict_get(ctx, font, PDF_NAME(Subtype)), PDF_NAME(Type3)))
			continue;
		if (pdf_dict_get(ctx, fd, PDF_NAME(FontFile)) || pdf_dict_get(ctx, fd, PDF_NAME(FontFile2)) || pdf_dict_get(ctx, fd, PDF_NAME(FontFile3)))
			continue;
		fz_write_printf(ctx, out, T("  ! %s (object %d) is NOT EMBEDDED\n", "  ! %s（オブジェクト%d）は埋め込まれていません\n"),
			pdf_to_name(ctx, pdf_dict_get(ctx, font, PDF_NAME(BaseFont))), pdf_to_num(ctx, font));
		found++;
	}

	dict = pdf_dict_get(ctx, res, PDF_NAME(XObject));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
	{
		pdf_obj *xobj = pdf_dict_get_val(ctx, dict, i);
		if (visit_obj(ctx, v, xobj))
			found += check_embedding(ctx, out, pdf_dict_get(ctx, xobj, PDF_NAME(Resources)), v, depth + 1);
	}

	dict = pdf_dict_get(ctx, res, PDF_NAME(Pattern));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
	{
		pdf_obj *pat = pdf_dict_get_val(ctx, dict, i);
		if (visit_obj(ctx, v, pat))
			found += check_embedding(ctx, out, pdf_dict_get(ctx, pat, PDF_NAME(Resources)), v, depth + 1);
	}

	return found;
}

/* Paper sizes, in mm, from size 0 down to size 10. */
static const struct { const char *prefix; short size[11][2]; } paper_series[] = {
	/* ISO 216 and JIS P 0138: the same. */
	{ "A", { {841,1189}, {594,841}, {420,594}, {297,420}, {210,297}, {148,210}, {105,148}, {74,105}, {52,74}, {37,52}, {26,37} } },
	/* ISO 216 */
	{ "ISO B", { {1000,1414}, {707,1000}, {500,707}, {353,500}, {250,353}, {176,250}, {125,176}, {88,125}, {62,88}, {44,62}, {31,44} } },
	/* JIS P 0138 */
	{ "JIS B", { {1030,1456}, {728,1030}, {515,728}, {364,515}, {257,364}, {182,257}, {128,182}, {91,128}, {64,91}, {45,64}, {32,45} } },
	/* ISO 269 */
	{ "ISO C", { {917,1297}, {648,917}, {458,648}, {324,458}, {229,324}, {162,229}, {114,162}, {81,114}, {57,81}, {40,57}, {28,40} } },
};

const char *smokeproof_paper_size_name(float w, float h, char *buf, size_t size)
{
	const float tolerance = 0.6f;
	float wmm = fz_abs(w) * 25.4f / 72;
	float hmm = fz_abs(h) * 25.4f / 72;
	int landscape = wmm > hmm;
	float lo = landscape ? hmm : wmm;
	float hi = landscape ? wmm : hmm;
	int s, n;

	for (s = 0; s < (int)nelem(paper_series); s++)
		for (n = 0; n <= 10; n++)
			if (fz_abs(lo - paper_series[s].size[n][0]) <= tolerance && fz_abs(hi - paper_series[s].size[n][1]) <= tolerance)
			{
				fz_snprintf(buf, size, landscape ? T("%s%d (landscape)", "%s%d（横）") : "%s%d", paper_series[s].prefix, n);
				return buf;
			}
	return NULL;
}

static const char *box_names[] = { "MediaBox", "CropBox", "BleedBox", "TrimBox", "ArtBox" };
static const fz_box_type box_types[] = { FZ_MEDIA_BOX, FZ_CROP_BOX, FZ_BLEED_BOX, FZ_TRIM_BOX, FZ_ART_BOX };

int
smokeproof_print_checks(fz_context *ctx, fz_output *out, pdf_page *page, const smokeproof_item_list *list, float min_ppi)
{
	enum { MAX_CS = 64, MAX_FONTS = 256 };
	cs_use *cs = NULL;
	font_use *fonts = NULL;
	visited_objs *visited = NULL;
	int ncs = 0, nfonts = 0;
	int warnings = 0;
	int nimages = 0;
	int nalpha = 0, nblend = 0, nmask = 0, nimgmask = 0;
	int noverprint = 0;
	int nhair = 0;
	float thinnest = -1;
	int i;

	fz_var(cs);
	fz_var(fonts);
	fz_var(visited);

	fz_try(ctx)
	{
		cs = fz_calloc(ctx, MAX_CS, sizeof *cs);
		fonts = fz_calloc(ctx, MAX_FONTS, sizeof *fonts);

		/* Page boxes */

		fz_write_printf(ctx, out, T("Page boxes (mm, from the top left corner of the MediaBox):\n", "ページボックス（mm，MediaBoxの左上から）：\n"));
		for (i = 0; i < (int)nelem(box_names); i++)
		{
			fz_rect r = pdf_bound_page(ctx, page, box_types[i]);
			pdf_obj *obj = pdf_dict_gets(ctx, page->obj, box_names[i]);
			char paper[40];
			const char *name = smokeproof_paper_size_name(r.x1 - r.x0, r.y1 - r.y0, paper, sizeof paper);
			/* fz_write_printf cannot left justify, so pad the name by hand. */
			fz_write_printf(ctx, out, T("  %s%s %8.2f x %8.2f  at %7.2f, %7.2f%s%s%s\n", "  %s%s %8.2f x %8.2f  位置 %7.2f, %7.2f%s%s%s\n"), box_names[i],
				&"        "[fz_mini(8, (int)strlen(box_names[i]))],
				MM(r.x1 - r.x0), MM(r.y1 - r.y0), MM(r.x0), MM(r.y0),
				name ? "  " : "", name ? name : "",
				obj ? "" : (i == 0 ? T("  (inherited)", "  （継承）") : T("  (default)", "  （既定値）")));
		}
		if (!pdf_dict_get(ctx, page->obj, PDF_NAME(TrimBox)))
		{
			fz_write_printf(ctx, out, T("  ! no TrimBox: the finished size of the page is not stated\n", "  ! TrimBoxがありません．仕上がりの大きさが示されていません\n"));
			warnings++;
		}
		else
		{
			fz_rect trim = pdf_bound_page(ctx, page, FZ_TRIM_BOX);
			fz_rect bleed = pdf_bound_page(ctx, page, FZ_BLEED_BOX);
			float b = fz_min(fz_min(trim.x0 - bleed.x0, bleed.x1 - trim.x1), fz_min(trim.y0 - bleed.y0, bleed.y1 - trim.y1));
			fz_write_printf(ctx, out, T("  bleed: at least %.2f mm on every side\n", "  塗り足し：どの辺も%.2f mm以上\n"), MM(b));
		}

		/* Everything else comes from what the page draws. */

		for (i = 0; i < list->len; i++)
		{
			const smokeproof_item *it = &list->items[i];

			if (smokeproof_item_paints(it))
			{
				count_cs(cs, &ncs, MAX_CS, it);
				if (it->alpha < 1)
					nalpha++;
				if (it->cp.op)
					noverprint++;
			}
			if (is_text(it))
				count_font(fonts, &nfonts, MAX_FONTS, it);
			if (it->kind == SMOKEPROOF_BEGIN_GROUP && (it->blendmode != 0 || it->alpha < 1))
				nblend++;
			if (it->kind == SMOKEPROOF_BEGIN_MASK)
				nmask++;
			if (it->kind == SMOKEPROOF_STROKE_PATH && it->linewidth < 0.25f)
			{
				nhair++;
				if (thinnest < 0 || it->linewidth < thinnest)
					thinnest = it->linewidth;
			}
		}

		fz_write_printf(ctx, out, T("Color spaces:\n", "色空間：\n"));
		if (ncs == 0)
			fz_write_printf(ctx, out, T("  (none)\n", "  （なし）\n"));
		for (i = 0; i < ncs; i++)
		{
			fz_write_printf(ctx, out, T("  %s%s: %d object%s\n", "  %s%s：%d個のオブジェクト%s\n"), cs[i].rgb ? "! " : "", cs[i].name, cs[i].count, plural(cs[i].count));
			if (cs[i].rgb)
				warnings++;
		}

		fz_write_printf(ctx, out, T("Images:\n", "画像：\n"));
		for (i = 0; i < list->len; i++)
		{
			const smokeproof_item *it = &list->items[i];
			float ppi, limit;
			int low;

			if (it->kind != SMOKEPROOF_FILL_IMAGE && it->kind != SMOKEPROOF_FILL_IMAGE_MASK)
				continue;
			nimages++;
			if (it->img_has_mask)
				nimgmask++;
			ppi = fz_min(it->ppi_x, it->ppi_y);
			limit = (it->img_bpc == 1 || it->kind == SMOKEPROOF_FILL_IMAGE_MASK) ? min_ppi * 2 : min_ppi;
			low = ppi < limit;
			if (low)
				warnings++;
			fz_write_printf(ctx, out, T("  %s#%d %d x %d px, %d bpc, %s, %.0f x %.0f ppi, %.1f x %.1f mm%s\n", "  %s#%d %d x %d px，%d bpc，%s，%.0f x %.0f ppi，%.1f x %.1f mm%s\n"),
				low ? "! " : "", i, it->img_w, it->img_h, it->img_bpc,
				it->kind == SMOKEPROOF_FILL_IMAGE_MASK ? T("mask", "マスク") : (it->cs_name[0] ? it->cs_name : "?"),
				it->ppi_x, it->ppi_y, MM(it->bbox.x1 - it->bbox.x0), MM(it->bbox.y1 - it->bbox.y0),
				low ? T("  (low resolution)", "  （解像度不足）") : "");
		}
		if (nimages == 0)
			fz_write_printf(ctx, out, T("  (none)\n", "  （なし）\n"));

		fz_write_printf(ctx, out, T("Transparency:\n", "透明：\n"));
		if (nalpha + nblend + nmask + nimgmask == 0)
			fz_write_printf(ctx, out, T("  (none)\n", "  （なし）\n"));
		else
		{
			/* One finding for each line marked. */
			if (nalpha)
				fz_write_printf(ctx, out, T("  ! %d object%s painted with opacity below 1\n", "  ! 不透明度が1未満の塗り：%d個%s\n"), nalpha, plural(nalpha));
			if (nblend)
				fz_write_printf(ctx, out, T("  ! %d group%s with a blend mode or opacity\n", "  ! ブレンドモードまたは不透明度を持つグループ：%d個%s\n"), nblend, plural(nblend));
			if (nmask)
				fz_write_printf(ctx, out, T("  ! %d soft mask%s\n", "  ! ソフトマスク：%d個%s\n"), nmask, plural(nmask));
			if (nimgmask)
				fz_write_printf(ctx, out, T("  ! %d image%s with a mask\n", "  ! マスクつきの画像：%d個%s\n"), nimgmask, plural(nimgmask));
			warnings += (nalpha > 0) + (nblend > 0) + (nmask > 0) + (nimgmask > 0);
		}

		fz_write_printf(ctx, out, T("Overprint:\n", "オーバープリント：\n"));
		if (noverprint)
			fz_write_printf(ctx, out, T("  %d object%s set to overprint\n", "  オーバープリントの指定：%d個のオブジェクト%s\n"), noverprint, plural(noverprint));
		else
			fz_write_printf(ctx, out, T("  (none)\n", "  （なし）\n"));

		fz_write_printf(ctx, out, T("Hairlines:\n", "極細線：\n"));
		if (nhair)
		{
			fz_write_printf(ctx, out, T("  ! %d stroke%s thinner than 0.25 pt; the thinnest is %g pt (%.3f mm)\n", "  ! 0.25 pt未満の線：%d本%s．最も細い線は%g pt（%.3f mm）\n"),
				nhair, plural(nhair), thinnest, MM(thinnest));
			warnings++;
		}
		else
			fz_write_printf(ctx, out, T("  (none)\n", "  （なし）\n"));

		fz_write_printf(ctx, out, T("Fonts:\n", "フォント：\n"));
		if (nfonts == 0)
			fz_write_printf(ctx, out, T("  (none)\n", "  （なし）\n"));
		for (i = 0; i < nfonts; i++)
		{
			fz_write_printf(ctx, out, T("  %s%s: %d glyph%s", "  %s%s：%dグリフ%s"), fonts[i].missing ? "! " : "",
				fz_font_name(ctx, fonts[i].font), fonts[i].glyphs, plural(fonts[i].glyphs));
			if (fonts[i].missing)
			{
				fz_write_printf(ctx, out, T(", %d missing (.notdef)", "，欠損%d（.notdef）"), fonts[i].missing);
				warnings++;
			}
			fz_write_printf(ctx, out, "\n");
		}

		visited = fz_malloc_struct(ctx, visited_objs);
		warnings += check_embedding(ctx, out, pdf_page_resources(ctx, page), visited, 0);
	}
	fz_always(ctx)
	{
		fz_free(ctx, cs);
		fz_free(ctx, fonts);
		fz_free(ctx, visited);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);

	return warnings;
}

/* Object trees */

typedef struct
{
	pdf_document *doc;
	fz_output *out;
	char *seen;
	int xref_len;
	int max_depth;
} tree_state;

static void tree_value(fz_context *ctx, tree_state *st, pdf_obj *obj, int level, int depth);

static void
tree_indent(fz_context *ctx, tree_state *st, int level)
{
	while (level-- > 0)
		fz_write_string(ctx, st->out, "  ");
}

static void
tree_children(fz_context *ctx, tree_state *st, pdf_obj *obj, int level, int depth)
{
	int i, n;

	if (pdf_is_dict(ctx, obj))
	{
		n = pdf_dict_len(ctx, obj);
		for (i = 0; i < n; i++)
		{
			tree_indent(ctx, st, level);
			fz_write_printf(ctx, st->out, "/%s ", pdf_to_name(ctx, pdf_dict_get_key(ctx, obj, i)));
			tree_value(ctx, st, pdf_dict_get_val(ctx, obj, i), level, depth);
		}
	}
	else if (pdf_is_array(ctx, obj))
	{
		n = pdf_array_len(ctx, obj);
		for (i = 0; i < n; i++)
		{
			tree_indent(ctx, st, level);
			fz_write_printf(ctx, st->out, "[%d] ", i);
			tree_value(ctx, st, pdf_array_get(ctx, obj, i), level, depth);
		}
	}
}

/* Small enough to show on the line of its key? */
static int
tree_is_small(fz_context *ctx, pdf_obj *obj)
{
	int i, n;
	if (pdf_is_indirect(ctx, obj))
		return 0;
	if (pdf_is_dict(ctx, obj))
		return pdf_dict_len(ctx, obj) == 0;
	if (pdf_is_array(ctx, obj))
	{
		n = pdf_array_len(ctx, obj);
		if (n > 8)
			return 0;
		for (i = 0; i < n; i++)
		{
			pdf_obj *v = pdf_array_get(ctx, obj, i);
			if (pdf_is_indirect(ctx, v) || pdf_is_dict(ctx, v) || pdf_is_array(ctx, v))
				return 0;
		}
	}
	return 1;
}

static void
tree_value(fz_context *ctx, tree_state *st, pdf_obj *obj, int level, int depth)
{
	fz_output *out = st->out;

	if (pdf_is_indirect(ctx, obj))
	{
		int num = pdf_to_num(ctx, obj);
		int known = num > 0 && num < st->xref_len;
		pdf_obj *res = pdf_resolve_indirect(ctx, obj);

		fz_write_printf(ctx, out, "%d %d R", num, pdf_to_gen(ctx, obj));
		if (pdf_is_stream(ctx, obj))
			fz_write_printf(ctx, out, " (stream, %d bytes)", pdf_dict_get_int(ctx, res, PDF_NAME(Length)));
		if (tree_is_small(ctx, res))
		{
			fz_write_string(ctx, out, " = ");
			pdf_print_obj(ctx, out, res, 1, 1);
			fz_write_string(ctx, out, "\n");
		}
		else if (known && st->seen[num])
			fz_write_string(ctx, out, " (shown above)\n");
		else if (depth >= st->max_depth)
			fz_write_string(ctx, out, " ...\n");
		else
		{
			if (known)
				st->seen[num] = 1;
			fz_write_string(ctx, out, pdf_is_dict(ctx, res) ? " <<\n" : " [\n");
			tree_children(ctx, st, res, level + 1, depth + 1);
		}
	}
	else if (tree_is_small(ctx, obj))
	{
		pdf_print_obj(ctx, out, obj, 1, 1);
		fz_write_string(ctx, out, "\n");
	}
	else
	{
		fz_write_string(ctx, out, pdf_is_dict(ctx, obj) ? "<<\n" : "[\n");
		tree_children(ctx, st, obj, level + 1, depth);
	}
}

void
smokeproof_print_tree(fz_context *ctx, fz_output *out, pdf_document *doc, pdf_obj *obj, int max_depth)
{
	tree_state st;

	st.doc = doc;
	st.out = out;
	st.xref_len = pdf_xref_len(ctx, doc);
	st.max_depth = max_depth;
	st.seen = fz_calloc(ctx, st.xref_len + 1, 1);

	fz_try(ctx)
	{
		if (pdf_is_indirect(ctx, obj))
			tree_value(ctx, &st, obj, 0, 0);
		else
			tree_children(ctx, &st, obj, 0, 0);
	}
	fz_always(ctx)
		fz_free(ctx, st.seen);
	fz_catch(ctx)
		fz_rethrow(ctx);
}

/* Fonts of a page */

static void
print_font(fz_context *ctx, fz_output *out, pdf_document *doc, pdf_obj *font, const smokeproof_item_list *list)
{
	pdf_obj *subtype = pdf_dict_get(ctx, font, PDF_NAME(Subtype));
	pdf_obj *encoding = pdf_dict_get(ctx, font, PDF_NAME(Encoding));
	pdf_obj *descendant = pdf_array_get(ctx, pdf_dict_get(ctx, font, PDF_NAME(DescendantFonts)), 0);
	pdf_obj *fd = pdf_dict_get(ctx, descendant ? descendant : font, PDF_NAME(FontDescriptor));
	pdf_obj *ff3 = pdf_dict_get(ctx, fd, PDF_NAME(FontFile3));
	int type3 = pdf_name_eq(ctx, subtype, PDF_NAME(Type3));

	fz_write_printf(ctx, out, T("%s (object %d)\n", "%s（オブジェクト%d）\n"),
		pdf_dict_get(ctx, font, PDF_NAME(BaseFont)) ? pdf_to_name(ctx, pdf_dict_get(ctx, font, PDF_NAME(BaseFont))) : T("(no name)", "（名前なし）"),
		pdf_to_num(ctx, font));

	fz_write_printf(ctx, out, T("  type: %s", "  種類：%s"), pdf_to_name(ctx, subtype));
	if (descendant)
		fz_write_printf(ctx, out, " / %s", pdf_to_name(ctx, pdf_dict_get(ctx, descendant, PDF_NAME(Subtype))));
	fz_write_string(ctx, out, "\n");

	if (pdf_dict_get(ctx, fd, PDF_NAME(FontFile)))
		fz_write_string(ctx, out, T("  font program: embedded (Type 1)\n", "  フォントプログラム：埋め込み（Type 1）\n"));
	else if (pdf_dict_get(ctx, fd, PDF_NAME(FontFile2)))
		fz_write_string(ctx, out, T("  font program: embedded (TrueType)\n", "  フォントプログラム：埋め込み（TrueType）\n"));
	else if (ff3)
		fz_write_printf(ctx, out, T("  font program: embedded (%s)\n", "  フォントプログラム：埋め込み（%s）\n"), pdf_to_name(ctx, pdf_dict_get(ctx, ff3, PDF_NAME(Subtype))));
	else if (type3)
		fz_write_string(ctx, out, T("  font program: Type 3 procedures\n", "  フォントプログラム：Type 3の手続き\n"));
	else
		fz_write_string(ctx, out, T("  font program: NOT EMBEDDED\n", "  フォントプログラム：埋め込まれていません\n"));

	if (pdf_is_name(ctx, encoding))
		fz_write_printf(ctx, out, T("  encoding: %s\n", "  エンコーディング：%s\n"), pdf_to_name(ctx, encoding));
	else if (pdf_is_stream(ctx, encoding))
		fz_write_printf(ctx, out, T("  encoding: embedded CMap %s\n", "  エンコーディング：埋め込みのCMap %s\n"), pdf_to_name(ctx, pdf_dict_gets(ctx, encoding, "CMapName")));
	else if (pdf_is_dict(ctx, encoding))
		fz_write_printf(ctx, out, T("  encoding: %s with differences\n", "  エンコーディング：%s（差分あり）\n"),
			pdf_dict_get(ctx, encoding, PDF_NAME(BaseEncoding)) ? pdf_to_name(ctx, pdf_dict_get(ctx, encoding, PDF_NAME(BaseEncoding))) : T("built-in", "フォントに内蔵"));
	else
		fz_write_string(ctx, out, T("  encoding: built-in\n", "  エンコーディング：フォントに内蔵\n"));

	if (descendant)
	{
		pdf_obj *info = pdf_dict_get(ctx, descendant, PDF_NAME(CIDSystemInfo));
		fz_write_printf(ctx, out, T("  character collection: %s-%s-%d\n", "  文字コレクション：%s-%s-%d\n"),
			pdf_to_text_string(ctx, pdf_dict_get(ctx, info, PDF_NAME(Registry))),
			pdf_to_text_string(ctx, pdf_dict_get(ctx, info, PDF_NAME(Ordering))),
			pdf_dict_get_int(ctx, info, PDF_NAME(Supplement)));
	}

	fz_write_printf(ctx, out, T("  ToUnicode: %s\n", "  ToUnicode：%s\n"), pdf_dict_get(ctx, font, PDF_NAME(ToUnicode)) ? T("yes", "あり") : T("no", "なし"));

	/* Loaded fonts are cached by their object, so loading this one again
	 * gives the font the page drew with. */
	if (list && !type3)
	{
		pdf_font_desc *desc = NULL;
		int i, glyphs = 0, missing = 0;

		fz_var(desc);

		fz_try(ctx)
		{
			desc = pdf_load_font(ctx, doc, NULL, font);
			for (i = 0; i < list->len; i++)
			{
				if (list->items[i].font == desc->font)
				{
					glyphs += list->items[i].nglyphs;
					missing += list->items[i].nmissing;
				}
			}
			fz_write_printf(ctx, out, T("  glyphs drawn on this page: %d", "  このページで描かれたグリフ：%d"), glyphs);
			if (missing)
				fz_write_printf(ctx, out, T(", %d MISSING (.notdef)", "，欠損%d（.notdef）"), missing);
			fz_write_string(ctx, out, "\n");
		}
		fz_always(ctx)
			pdf_drop_font(ctx, desc);
		fz_catch(ctx)
		{
			fz_report_error(ctx);
			fz_write_string(ctx, out, T("  (cannot load this font)\n", "  （このフォントは読み込めません）\n"));
		}
	}
}

static int
print_fonts_in(fz_context *ctx, fz_output *out, pdf_document *doc, pdf_obj *res, const smokeproof_item_list *list, visited_objs *v, int depth)
{
	pdf_obj *dict;
	int i, n, count = 0;

	if (!pdf_is_dict(ctx, res) || depth > 16)
		return 0;

	dict = pdf_dict_get(ctx, res, PDF_NAME(Font));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
	{
		pdf_obj *font = pdf_dict_get_val(ctx, dict, i);
		if (visit_obj(ctx, v, font))
		{
			print_font(ctx, out, doc, font, list);
			count++;
		}
	}

	dict = pdf_dict_get(ctx, res, PDF_NAME(XObject));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
	{
		pdf_obj *xobj = pdf_dict_get_val(ctx, dict, i);
		if (visit_obj(ctx, v, xobj))
			count += print_fonts_in(ctx, out, doc, pdf_dict_get(ctx, xobj, PDF_NAME(Resources)), list, v, depth + 1);
	}

	dict = pdf_dict_get(ctx, res, PDF_NAME(Pattern));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
	{
		pdf_obj *pat = pdf_dict_get_val(ctx, dict, i);
		if (visit_obj(ctx, v, pat))
			count += print_fonts_in(ctx, out, doc, pdf_dict_get(ctx, pat, PDF_NAME(Resources)), list, v, depth + 1);
	}

	return count;
}

void
smokeproof_print_page_fonts(fz_context *ctx, fz_output *out, pdf_page *page, const smokeproof_item_list *list)
{
	visited_objs *v = fz_malloc_struct(ctx, visited_objs);

	fz_try(ctx)
	{
		if (print_fonts_in(ctx, out, page->doc, pdf_page_resources(ctx, page), list, v, 0) == 0)
			fz_write_string(ctx, out, T("(no fonts)\n", "（フォントなし）\n"));
	}
	fz_always(ctx)
		fz_free(ctx, v);
	fz_catch(ctx)
		fz_rethrow(ctx);
}

/* Searching */

typedef struct
{
	const char *text;
	size_t len;
	int ignore_case;
	smokeproof_match_fn *fn;
	void *arg;
	int found;
} search_state;

static int
lower(int c)
{
	return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static const char *
find_text(const search_state *st, const char *hay, size_t n)
{
	size_t i, k, m = st->len;
	if (m == 0 || n < m)
		return NULL;
	for (i = 0; i + m <= n; i++)
	{
		for (k = 0; k < m; k++)
		{
			int a = (unsigned char)hay[i + k];
			int b = (unsigned char)st->text[k];
			if (st->ignore_case)
			{
				a = lower(a);
				b = lower(b);
			}
			if (a != b)
				break;
		}
		if (k == m)
			return hay + i;
	}
	return NULL;
}

/* Report a match with the text around it, on one line. */
static void
report_match(fz_context *ctx, search_state *st, int where, int page, int num, int line, const char *s, size_t n, const char *match)
{
	char excerpt[160];
	/* Little before the match, so that it shows in a narrow list. */
	const char *a = match - s > 12 ? match - 12 : s;
	const char *b = (size_t)(match + st->len - s) + 68 < n ? match + st->len + 68 : s + n;
	size_t k = 0;

	if (a > s)
	{
		memcpy(excerpt, "...", 3);
		k = 3;
	}
	for (; a < b && k + 5 < sizeof excerpt; a++)
	{
		int c = (unsigned char)*a;
		excerpt[k++] = (c < 32 || c == 127) ? ' ' : c;
	}
	if (b < s + n)
	{
		memcpy(excerpt + k, "...", 3);
		k += 3;
	}
	excerpt[k] = 0;

	st->found++;
	if (st->fn)
		st->fn(ctx, st->arg, where, page, num, line, excerpt);
}

static void
search_stream(fz_context *ctx, search_state *st, int where, int page, pdf_obj *ref)
{
	fz_buffer *buf = NULL;

	fz_var(buf);

	fz_try(ctx)
	{
		unsigned char *data;
		size_t len;
		const char *line, *end;
		int lineno = 1;

		buf = pdf_load_stream(ctx, ref);
		len = fz_buffer_storage(ctx, buf, &data);
		line = (const char *)data;
		end = line + len;
		while (line < end)
		{
			const char *eol = memchr(line, '\n', end - line);
			size_t n = eol ? (size_t)(eol - line) : (size_t)(end - line);
			const char *match = find_text(st, line, n);
			if (match)
				report_match(ctx, st, where, page, pdf_to_num(ctx, ref), lineno, line, n, match);
			line += n + 1;
			lineno++;
		}
	}
	fz_always(ctx)
		fz_drop_buffer(ctx, buf);
	fz_catch(ctx)
	{
		/* A stream that cannot be read holds no match. */
		fz_ignore_error(ctx);
	}
}

int
smokeproof_search(fz_context *ctx, pdf_document *doc, const char *text, int ignore_case, smokeproof_match_fn *fn, void *arg)
{
	search_state st;
	int i, k, n;

	st.text = text;
	st.len = strlen(text);
	st.ignore_case = ignore_case;
	st.fn = fn;
	st.arg = arg;
	st.found = 0;

	if (st.len == 0)
		return 0;

	/* Objects */

	n = pdf_xref_len(ctx, doc);
	for (i = 1; i < n; i++)
	{
		pdf_obj *obj = NULL;
		char *s = NULL;

		fz_var(obj);
		fz_var(s);

		fz_try(ctx)
		{
			size_t len;
			const char *match;

			obj = pdf_load_object(ctx, doc, i);
			s = pdf_sprint_obj(ctx, NULL, 0, &len, obj, 1, 1);
			match = find_text(&st, s, len);
			if (match)
				report_match(ctx, &st, SMOKEPROOF_IN_OBJECT, 0, i, 0, s, len, match);
		}
		fz_always(ctx)
		{
			fz_free(ctx, s);
			pdf_drop_obj(ctx, obj);
		}
		fz_catch(ctx)
		{
			/* Free and unreadable objects are not worth a report. */
			fz_ignore_error(ctx);
		}
	}

	/* Content streams of pages */

	n = pdf_count_pages(ctx, doc);
	for (i = 0; i < n; i++)
	{
		pdf_obj *page = pdf_lookup_page_obj(ctx, doc, i);
		pdf_obj *contents = pdf_dict_get(ctx, page, PDF_NAME(Contents));

		if (pdf_is_array(ctx, contents))
		{
			for (k = 0; k < pdf_array_len(ctx, contents); k++)
				search_stream(ctx, &st, SMOKEPROOF_IN_PAGE, i + 1, pdf_array_get(ctx, contents, k));
		}
		else if (pdf_is_stream(ctx, contents))
			search_stream(ctx, &st, SMOKEPROOF_IN_PAGE, i + 1, contents);
	}

	/* Content streams of form XObjects */

	n = pdf_xref_len(ctx, doc);
	for (i = 1; i < n; i++)
	{
		pdf_obj *ref = NULL;

		fz_var(ref);

		fz_try(ctx)
		{
			ref = pdf_new_indirect(ctx, doc, i, 0);
			if (pdf_is_stream(ctx, ref) && pdf_name_eq(ctx, pdf_dict_get(ctx, ref, PDF_NAME(Subtype)), PDF_NAME(Form)))
				search_stream(ctx, &st, SMOKEPROOF_IN_FORM, 0, ref);
		}
		fz_always(ctx)
			pdf_drop_obj(ctx, ref);
		fz_catch(ctx)
			fz_ignore_error(ctx);
	}

	return st.found;
}

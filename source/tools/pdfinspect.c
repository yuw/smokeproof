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

/*
 * sptool inspect -- look inside a PDF: its object structure, what its pages
 * draw, its fonts and glyphs, and whether it is fit for print.
 */

#include "mupdf/fitz.h"
#include "mupdf/pdf.h"
#include "mupdf/smokeproof-inspect.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* What is written for a reader is in English or in Japanese: see
 * smokeproof_choose_language. Names that belong to PDF stay as they are. */
#define T(en, ja) (smokeproof_is_japanese() ? ja : en)

static fz_context *ctx;
static pdf_document *doc;
static fz_output *out;

static int
usage(void)
{
	if (smokeproof_is_japanese())
		fprintf(stderr,
			"使い方：sptool inspect <サブコマンド> [オプション] file.pdf [引数]\n"
			"\n"
			"\ttree [-d depth] file.pdf [object]\n"
			"\t\tオブジェクトを，trailerまたは指定した番号からツリーで表示する\n"
			"\t\t-d\t参照をたどる深さ（既定値は3）\n"
			"\n"
			"\tsearch [-i] file.pdf text\n"
			"\t\tオブジェクトと，ページやフォームのコンテンツストリームから文字列を探す\n"
			"\t\t-i\t大文字と小文字を区別しない\n"
			"\n"
			"\tcommands [-a x,y] [-v] [-s] file.pdf page\n"
			"\t\tページが描くものを，描画の順に列挙する\n"
			"\t\t-a\tこの位置にある要素だけを，上にあるものから順に\n"
			"\t\t\t（単位はポイント，原点はページの左上）\n"
			"\t\t-v\t要素ごとに，わかっていることをすべて表示する\n"
			"\t\t-s\tページのコンテンツストリームも表示する\n"
			"\n"
			"\tfonts [-g] file.pdf [pages]\n"
			"\t\tページが使うフォントを列挙する\n"
			"\t\t-g\t使われたグリフも，CIDとUnicodeの値とともに列挙する\n"
			"\n"
			"\tglyph [-o outline.svg] file.pdf font-object glyph-id\n"
			"\t\tグリフの輪郭と制御点を表示する\n"
			"\t\t-o\tSVGファイルにも描く\n"
			"\n"
			"\tcheck [-r ppi] file.pdf [pages]\n"
			"\t\t印刷用チェック：ページボックス，色空間，画像の解像度，\n"
			"\t\t透明，オーバープリント，極細線，フォント，グリフの欠損\n"
			"\t\t-r\tこれ未満の解像度の画像を報告する（既定値は300）\n"
			"\n"
			"\t-p password と -L language（jaまたはen）は，どのサブコマンドでも使える．\n"
			"\t-Lがなければ，日本語環境では日本語，それ以外では英語で出力する．\n"
			);
	else
		fprintf(stderr,
			"usage: sptool inspect <subcommand> [options] file.pdf [arguments]\n"
			"\n"
			"\ttree [-d depth] file.pdf [object]\n"
			"\t\tshow the objects as a tree, from the trailer or the given object number\n"
			"\t\t-d\thow many levels of references to follow (default 3)\n"
			"\n"
			"\tsearch [-i] file.pdf text\n"
			"\t\tfind text in the objects and in the content streams of pages and forms\n"
			"\t\t-i\tignore case\n"
			"\n"
			"\tcommands [-a x,y] [-v] [-s] file.pdf page\n"
			"\t\tlist what the page draws, in drawing order\n"
			"\t\t-a\tonly the elements at this point, topmost first\n"
			"\t\t\t(points, from the top left corner of the page)\n"
			"\t\t-v\tshow everything known about each element\n"
			"\t\t-s\talso show the content stream of the page\n"
			"\n"
			"\tfonts [-g] file.pdf [pages]\n"
			"\t\tlist the fonts the pages use\n"
			"\t\t-g\talso list the glyphs used, with their CIDs and Unicode values\n"
			"\n"
			"\tglyph [-o outline.svg] file.pdf font-object glyph-id\n"
			"\t\tshow the outline of a glyph and its control points\n"
			"\t\t-o\talso draw them to an SVG file\n"
			"\n"
			"\tcheck [-r ppi] file.pdf [pages]\n"
			"\t\tprint checks: page boxes, color spaces, image resolution,\n"
			"\t\ttransparency, overprint, hairlines, fonts and missing glyphs\n"
			"\t\t-r\tresolution below which an image is reported (default 300)\n"
			"\n"
			"\t-p password and -L language (ja or en) are accepted by every subcommand.\n"
			"\tWithout -L the output is in Japanese in a Japanese environment, else in English.\n"
			);
	return 1;
}

static void
open_document(const char *filename, const char *password)
{
	doc = pdf_open_document(ctx, filename);
	if (pdf_needs_password(ctx, doc) && !pdf_authenticate_password(ctx, doc, password))
		fz_throw(ctx, FZ_ERROR_ARGUMENT, T("cannot authenticate password: %s", "パスワードが違います：%s"), filename);
}

/* tree */

static char *seen;
static int max_depth = 3;

static void
indent(int level)
{
	while (level-- > 0)
		fz_write_string(ctx, out, "  ");
}

static int
do_tree(int argc, char **argv, const char *password)
{
	pdf_obj *root;
	int num = 0;

	if (argc < 1)
		return usage();
	open_document(argv[0], password);
	if (argc > 1)
		num = atoi(argv[1]);

	if (num > 0)
	{
		if (num >= pdf_xref_len(ctx, doc))
			fz_throw(ctx, FZ_ERROR_ARGUMENT, T("no such object: %d", "そのオブジェクトはありません：%d"), num);
		root = pdf_new_indirect(ctx, doc, num, 0);
		fz_try(ctx)
			smokeproof_print_tree(ctx, out, doc, root, max_depth);
		fz_always(ctx)
			pdf_drop_obj(ctx, root);
		fz_catch(ctx)
			fz_rethrow(ctx);
	}
	else
	{
		fz_write_string(ctx, out, "trailer:\n");
		smokeproof_print_tree(ctx, out, doc, pdf_trailer(ctx, doc), max_depth);
	}

	return 0;
}

/* search */

static int ignore_case = 0;

static void
print_match(fz_context *ctx_, void *arg, int where, int page, int num, int line, const char *excerpt)
{
	if (where == SMOKEPROOF_IN_OBJECT)
		fz_write_printf(ctx, out, T("object %d: %s\n", "オブジェクト%d：%s\n"), num, excerpt);
	else if (where == SMOKEPROOF_IN_PAGE)
		fz_write_printf(ctx, out, T("page %d, stream %d, line %d: %s\n", "%dページ，ストリーム%d，%d行：%s\n"), page, num, line, excerpt);
	else
		fz_write_printf(ctx, out, T("form, stream %d, line %d: %s\n", "フォーム，ストリーム%d，%d行：%s\n"), num, line, excerpt);
}

static int
do_search(int argc, char **argv, const char *password)
{
	int found;

	if (argc < 2)
		return usage();
	open_document(argv[0], password);
	found = smokeproof_search(ctx, doc, argv[1], ignore_case, print_match, NULL);
	if (smokeproof_is_japanese())
		fz_write_printf(ctx, out, "%d件\n", found);
	else
		fz_write_printf(ctx, out, "%d match%s\n", found, found == 1 ? "" : "es");
	return 0;
}

/* commands */

static void
print_stream(pdf_obj *ref)
{
	fz_buffer *buf = pdf_load_stream(ctx, ref);
	fz_try(ctx)
	{
		unsigned char *data;
		size_t len = fz_buffer_storage(ctx, buf, &data);
		fz_write_printf(ctx, out, T("--- content stream %d ---\n", "--- コンテンツストリーム%d ---\n"), pdf_to_num(ctx, ref));
		fz_write_data(ctx, out, data, len);
		if (len > 0 && data[len - 1] != '\n')
			fz_write_string(ctx, out, "\n");
	}
	fz_always(ctx)
		fz_drop_buffer(ctx, buf);
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static void
print_item(const smokeproof_item_list *list, int i, int verbose)
{
	const smokeproof_item *it = &list->items[i];
	fz_buffer *buf = fz_new_buffer(ctx, 256);

	fz_try(ctx)
	{
		if (verbose)
		{
			fz_write_printf(ctx, out, "#%d\n", i);
			smokeproof_format_item_details(ctx, buf, it);
		}
		else
		{
			fz_write_printf(ctx, out, "#%d ", i);
			indent(it->depth);
			smokeproof_format_item(ctx, buf, it);
			if (smokeproof_item_paints(it) && !fz_is_empty_rect(it->bbox))
				fz_append_printf(ctx, buf, "  @ %g %g %g %g", it->bbox.x0, it->bbox.y0, it->bbox.x1, it->bbox.y1);
			fz_append_string(ctx, buf, "\n");
		}
		fz_write_string(ctx, out, fz_string_from_buffer(ctx, buf));
	}
	fz_always(ctx)
		fz_drop_buffer(ctx, buf);
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static int
do_commands(int argc, char **argv, const char *password, const char *at, int verbose, int stream)
{
	pdf_page *page = NULL;
	smokeproof_item_list *list = NULL;
	int number, i;

	if (argc < 2)
		return usage();
	open_document(argv[0], password);
	number = atoi(argv[1]);
	if (number < 1 || number > pdf_count_pages(ctx, doc))
		fz_throw(ctx, FZ_ERROR_ARGUMENT, T("no such page: %s", "そのページはありません：%s"), argv[1]);

	fz_var(page);
	fz_var(list);

	fz_try(ctx)
	{
		page = pdf_load_page(ctx, doc, number - 1);
		list = smokeproof_inspect_page(ctx, page);

		if (at)
		{
			fz_point p;
			int *hits = fz_malloc_array(ctx, list->len + 1, int);
			int n;

			if (sscanf(at, "%g,%g", &p.x, &p.y) != 2)
			{
				fz_free(ctx, hits);
				fz_throw(ctx, FZ_ERROR_ARGUMENT, T("expected x,y: %s", "x,yの形で指定してください：%s"), at);
			}
			fz_try(ctx)
			{
				n = smokeproof_hit_items(list, p, hits, list->len);
				if (smokeproof_is_japanese())
					fz_write_printf(ctx, out, "%d件の要素（%g, %g）\n", n, p.x, p.y);
				else
					fz_write_printf(ctx, out, "%d element%s at %g, %g\n", n, n == 1 ? "" : "s", p.x, p.y);
				for (i = 0; i < n; i++)
					print_item(list, hits[i], verbose);
			}
			fz_always(ctx)
				fz_free(ctx, hits);
			fz_catch(ctx)
				fz_rethrow(ctx);
		}
		else
		{
			for (i = 0; i < list->len; i++)
				print_item(list, i, verbose);
		}

		if (stream)
		{
			pdf_obj *contents = pdf_page_contents(ctx, page);
			if (pdf_is_array(ctx, contents))
			{
				for (i = 0; i < pdf_array_len(ctx, contents); i++)
					print_stream(pdf_array_get(ctx, contents, i));
			}
			else if (pdf_is_stream(ctx, contents))
				print_stream(contents);
		}
	}
	fz_always(ctx)
	{
		smokeproof_drop_item_list(ctx, list);
		fz_drop_page(ctx, (fz_page *)page);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);

	return 0;
}

/* fonts */

typedef struct
{
	fz_font *font;
	int gid, cid, ucs;
} glyph_use;

static glyph_use *glyphs;
static int glyph_len, glyph_cap;

static int *font_objs;
static int font_len, font_cap;

static void
add_font_obj(pdf_obj *ref)
{
	int num = pdf_to_num(ctx, ref);
	int i;
	if (num <= 0)
		return;
	for (i = 0; i < font_len; i++)
		if (font_objs[i] == num)
			return;
	if (font_len == font_cap)
	{
		font_cap = font_cap ? font_cap * 2 : 32;
		font_objs = fz_realloc_array(ctx, font_objs, font_cap, int);
	}
	font_objs[font_len++] = num;
}

/* Collect the fonts named in a resource dictionary and in whatever it refers to. */
static void
gather_fonts(pdf_obj *res, int depth)
{
	pdf_obj *dict;
	int i, n;

	if (!pdf_is_dict(ctx, res) || depth > 16)
		return;
	if (pdf_is_indirect(ctx, res))
	{
		int num = pdf_to_num(ctx, res);
		if (num > 0 && num < pdf_xref_len(ctx, doc))
		{
			if (seen[num])
				return;
			seen[num] = 1;
		}
	}

	dict = pdf_dict_get(ctx, res, PDF_NAME(Font));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
		add_font_obj(pdf_dict_get_val(ctx, dict, i));

	dict = pdf_dict_get(ctx, res, PDF_NAME(XObject));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
	{
		pdf_obj *xobj = pdf_dict_get_val(ctx, dict, i);
		int num = pdf_to_num(ctx, xobj);
		if (num > 0 && num < pdf_xref_len(ctx, doc))
		{
			if (seen[num])
				continue;
			seen[num] = 1;
		}
		gather_fonts(pdf_dict_get(ctx, xobj, PDF_NAME(Resources)), depth + 1);
	}

	dict = pdf_dict_get(ctx, res, PDF_NAME(Pattern));
	n = pdf_dict_len(ctx, dict);
	for (i = 0; i < n; i++)
		gather_fonts(pdf_dict_get(ctx, pdf_dict_get_val(ctx, dict, i), PDF_NAME(Resources)), depth + 1);
}

static void
gather_glyphs(const smokeproof_item_list *list)
{
	int i, k;
	for (i = 0; i < list->len; i++)
	{
		const smokeproof_item *it = &list->items[i];
		if (!it->font)
			continue;
		for (k = 0; k < it->nglyphs; k++)
		{
			if (glyph_len == glyph_cap)
			{
				glyph_cap = glyph_cap ? glyph_cap * 2 : 1024;
				glyphs = fz_realloc_array(ctx, glyphs, glyph_cap, glyph_use);
			}
			/* The list is dropped page by page, so do not hold on to its fonts
			 * without a reference of our own. */
			glyphs[glyph_len].font = fz_keep_font(ctx, it->font);
			glyphs[glyph_len].gid = it->gid[k];
			glyphs[glyph_len].cid = it->cid[k];
			glyphs[glyph_len].ucs = it->ucs[k];
			glyph_len++;
		}
	}
}

static int
cmp_glyph_use(const void *a_, const void *b_)
{
	const glyph_use *a = a_, *b = b_;
	if (a->font != b->font)
		return a->font < b->font ? -1 : 1;
	if (a->gid != b->gid)
		return a->gid - b->gid;
	if (a->cid != b->cid)
		return a->cid - b->cid;
	return a->ucs - b->ucs;
}

static void
print_font_object(int num, int show_glyphs)
{
	pdf_obj *ref = pdf_new_indirect(ctx, doc, num, 0);
	pdf_font_desc *desc = NULL;

	fz_var(desc);

	fz_try(ctx)
	{
		pdf_obj *subtype = pdf_dict_get(ctx, ref, PDF_NAME(Subtype));
		pdf_obj *basefont = pdf_dict_get(ctx, ref, PDF_NAME(BaseFont));
		pdf_obj *encoding = pdf_dict_get(ctx, ref, PDF_NAME(Encoding));
		pdf_obj *descendant = pdf_array_get(ctx, pdf_dict_get(ctx, ref, PDF_NAME(DescendantFonts)), 0);
		pdf_obj *holder = descendant ? descendant : ref;
		pdf_obj *fd = pdf_dict_get(ctx, holder, PDF_NAME(FontDescriptor));
		const char *embedded;

		if (pdf_dict_get(ctx, fd, PDF_NAME(FontFile)))
			embedded = T("embedded (Type 1)", "埋め込み（Type 1）");
		else if (pdf_dict_get(ctx, fd, PDF_NAME(FontFile2)))
			embedded = T("embedded (TrueType)", "埋め込み（TrueType）");
		else if (pdf_dict_get(ctx, fd, PDF_NAME(FontFile3)))
			embedded = T("embedded", "埋め込み");
		else if (pdf_name_eq(ctx, subtype, PDF_NAME(Type3)))
			embedded = T("Type 3 procedures", "Type 3の手続き");
		else
			embedded = T("NOT EMBEDDED", "埋め込まれていません");

		fz_write_printf(ctx, out, T("font object %d: %s\n", "フォントのオブジェクト%d：%s\n"), num, basefont ? pdf_to_name(ctx, basefont) : T("(no name)", "（名前なし）"));
		fz_write_printf(ctx, out, T("  type: %s", "  種類：%s"), pdf_to_name(ctx, subtype));
		if (descendant)
			fz_write_printf(ctx, out, " / %s", pdf_to_name(ctx, pdf_dict_get(ctx, descendant, PDF_NAME(Subtype))));
		fz_write_string(ctx, out, "\n");

		fz_write_printf(ctx, out, T("  font program: %s", "  フォントプログラム：%s"), embedded);
		if (pdf_dict_get(ctx, fd, PDF_NAME(FontFile3)))
			fz_write_printf(ctx, out, T(" (%s)", "（%s）"), pdf_to_name(ctx, pdf_dict_get(ctx, pdf_dict_get(ctx, fd, PDF_NAME(FontFile3)), PDF_NAME(Subtype))));
		fz_write_string(ctx, out, "\n");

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

		fz_write_printf(ctx, out, T("  ToUnicode: %s\n", "  ToUnicode：%s\n"), pdf_dict_get(ctx, ref, PDF_NAME(ToUnicode)) ? T("yes", "あり") : T("no", "なし"));

		/* Which of the fonts the pages drew with is this one? Loaded fonts are
		 * cached by their object, so loading it again gives the same font. */
		if (!pdf_name_eq(ctx, subtype, PDF_NAME(Type3)))
		{
			int i, used = 0, distinct = 0, missing = 0;

			desc = pdf_load_font(ctx, doc, NULL, ref);
			for (i = 0; i < glyph_len; i++)
			{
				if (glyphs[i].font != desc->font)
					continue;
				used++;
				if (glyphs[i].gid == 0)
					missing++;
				if (i == 0 || cmp_glyph_use(&glyphs[i - 1], &glyphs[i]))
					distinct++;
			}
			fz_write_printf(ctx, out, T("  glyphs drawn: %d (%d distinct)", "  描かれたグリフ：%d（%d種類）"), used, distinct);
			if (missing)
				fz_write_printf(ctx, out, T(", %d MISSING (.notdef)", "，欠損%d（.notdef）"), missing);
			fz_write_string(ctx, out, "\n");

			if (show_glyphs)
			{
				int count = 0;
				for (i = 0; i < glyph_len; i++)
				{
					char utf[8] = "";
					if (glyphs[i].font != desc->font)
						continue;
					count++;
					if (i + 1 < glyph_len && !cmp_glyph_use(&glyphs[i], &glyphs[i + 1]))
						continue;
					if (glyphs[i].ucs >= 32)
						utf[fz_runetochar(utf, glyphs[i].ucs)] = 0;
					fz_write_printf(ctx, out, "    gid %d  cid %d", glyphs[i].gid, glyphs[i].cid);
					if (glyphs[i].ucs >= 0)
						fz_write_printf(ctx, out, "  U+%04X %s", glyphs[i].ucs, utf);
					else
						fz_write_string(ctx, out, T("  (no Unicode value)", "  （Unicodeの値なし）"));
					fz_write_printf(ctx, out, "  x%d\n", count);
					count = 0;
				}
			}
		}
	}
	fz_always(ctx)
	{
		pdf_drop_font(ctx, desc);
		pdf_drop_obj(ctx, ref);
	}
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		fz_warn(ctx, T("cannot examine font object %d", "フォントのオブジェクト%dを調べられません"), num);
	}
}

static void
fonts_on_page(int number)
{
	pdf_page *page = pdf_load_page(ctx, doc, number - 1);
	smokeproof_item_list *list = NULL;

	fz_var(list);

	fz_try(ctx)
	{
		gather_fonts(pdf_page_resources(ctx, page), 0);
		list = smokeproof_inspect_page(ctx, page);
		gather_glyphs(list);
	}
	fz_always(ctx)
	{
		smokeproof_drop_item_list(ctx, list);
		fz_drop_page(ctx, (fz_page *)page);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
}

typedef void (page_fn)(int number);

static void
each_page(int argc, char **argv, page_fn *fn)
{
	int n = pdf_count_pages(ctx, doc);
	int i;

	if (argc == 0)
	{
		for (i = 1; i <= n; i++)
			fn(i);
		return;
	}
	for (i = 0; i < argc; i++)
	{
		const char *spec = argv[i];
		int a, b;
		while ((spec = fz_parse_page_range(ctx, spec, &a, &b, n)))
		{
			if (a <= b)
				for (; a <= b; a++)
					fn(a);
			else
				for (; a >= b; a--)
					fn(a);
		}
	}
}

static int
do_fonts(int argc, char **argv, const char *password, int show_glyphs)
{
	int i;

	if (argc < 1)
		return usage();
	open_document(argv[0], password);
	seen = fz_calloc(ctx, pdf_xref_len(ctx, doc) + 1, 1);

	each_page(argc - 1, argv + 1, fonts_on_page);

	if (glyph_len > 0)
		qsort(glyphs, glyph_len, sizeof *glyphs, cmp_glyph_use);
	if (font_len == 0)
		fz_write_string(ctx, out, T("no fonts\n", "フォントなし\n"));
	for (i = 0; i < font_len; i++)
		print_font_object(font_objs[i], show_glyphs);

	for (i = 0; i < glyph_len; i++)
		fz_drop_font(ctx, glyphs[i].font);
	fz_free(ctx, glyphs);
	fz_free(ctx, font_objs);
	fz_free(ctx, seen);
	return 0;
}

/* glyph */

typedef struct
{
	fz_output *svg; /* may be NULL */
	fz_point cur;
	int on, off;
} outline_state;

#define U(V) ((V) * 1000)

static void
svg_point(outline_state *st, float x, float y, int on_curve)
{
	if (!st->svg)
		return;
	if (on_curve)
		fz_write_printf(ctx, st->svg, "<rect x=\"%g\" y=\"%g\" width=\"12\" height=\"12\" fill=\"#06c\"/>\n", U(x) - 6, -U(y) - 6);
	else
		fz_write_printf(ctx, st->svg, "<circle cx=\"%g\" cy=\"%g\" r=\"6\" fill=\"none\" stroke=\"#c30\" stroke-width=\"3\"/>\n", U(x), -U(y));
}

static void
svg_handle(outline_state *st, float x0, float y0, float x1, float y1)
{
	if (st->svg)
		fz_write_printf(ctx, st->svg, "<line x1=\"%g\" y1=\"%g\" x2=\"%g\" y2=\"%g\" stroke=\"#c30\" stroke-width=\"2\"/>\n",
			U(x0), -U(y0), U(x1), -U(y1));
}

static void
outline_moveto(fz_context *ctx_, void *arg, float x, float y)
{
	outline_state *st = arg;
	fz_write_printf(ctx, out, "  moveto  %g %g\n", U(x), U(y));
	svg_point(st, x, y, 1);
	st->cur.x = x;
	st->cur.y = y;
	st->on++;
}

static void
outline_lineto(fz_context *ctx_, void *arg, float x, float y)
{
	outline_state *st = arg;
	fz_write_printf(ctx, out, "  lineto  %g %g\n", U(x), U(y));
	svg_point(st, x, y, 1);
	st->cur.x = x;
	st->cur.y = y;
	st->on++;
}

static void
outline_curveto(fz_context *ctx_, void *arg, float x1, float y1, float x2, float y2, float x3, float y3)
{
	outline_state *st = arg;
	fz_write_printf(ctx, out, "  curveto %g %g  %g %g  %g %g\n", U(x1), U(y1), U(x2), U(y2), U(x3), U(y3));
	svg_handle(st, st->cur.x, st->cur.y, x1, y1);
	svg_handle(st, x3, y3, x2, y2);
	svg_point(st, x1, y1, 0);
	svg_point(st, x2, y2, 0);
	svg_point(st, x3, y3, 1);
	st->cur.x = x3;
	st->cur.y = y3;
	st->on++;
	st->off += 2;
}

static void
outline_quadto(fz_context *ctx_, void *arg, float x1, float y1, float x2, float y2)
{
	outline_state *st = arg;
	fz_write_printf(ctx, out, "  quadto  %g %g  %g %g\n", U(x1), U(y1), U(x2), U(y2));
	svg_handle(st, st->cur.x, st->cur.y, x1, y1);
	svg_handle(st, x2, y2, x1, y1);
	svg_point(st, x1, y1, 0);
	svg_point(st, x2, y2, 1);
	st->cur.x = x2;
	st->cur.y = y2;
	st->on++;
	st->off++;
}

static void
outline_closepath(fz_context *ctx_, void *arg)
{
	fz_write_string(ctx, out, "  closepath\n");
}

static const fz_path_walker outline_walker = {
	outline_moveto,
	outline_lineto,
	outline_curveto,
	outline_closepath,
	outline_quadto,
};

/* The outline as the d attribute of an SVG path. */
static void
d_moveto(fz_context *ctx_, void *arg, float x, float y)
{
	fz_write_printf(ctx, arg, "M%g %g", U(x), -U(y));
}

static void
d_lineto(fz_context *ctx_, void *arg, float x, float y)
{
	fz_write_printf(ctx, arg, "L%g %g", U(x), -U(y));
}

static void
d_curveto(fz_context *ctx_, void *arg, float x1, float y1, float x2, float y2, float x3, float y3)
{
	fz_write_printf(ctx, arg, "C%g %g %g %g %g %g", U(x1), -U(y1), U(x2), -U(y2), U(x3), -U(y3));
}

static void
d_quadto(fz_context *ctx_, void *arg, float x1, float y1, float x2, float y2)
{
	fz_write_printf(ctx, arg, "Q%g %g %g %g", U(x1), -U(y1), U(x2), -U(y2));
}

static void
d_closepath(fz_context *ctx_, void *arg)
{
	fz_write_string(ctx, arg, "Z");
}

static const fz_path_walker d_walker = {
	d_moveto,
	d_lineto,
	d_curveto,
	d_closepath,
	d_quadto,
};

static int
do_glyph(int argc, char **argv, const char *password, const char *svgname)
{
	pdf_obj *ref = NULL;
	pdf_font_desc *desc = NULL;
	fz_path *path = NULL;
	fz_output *svg = NULL;
	outline_state st = { 0 };
	int num, gid;
	char name[64];

	if (argc < 3)
		return usage();
	open_document(argv[0], password);
	num = atoi(argv[1]);
	gid = atoi(argv[2]);
	if (num <= 0 || num >= pdf_xref_len(ctx, doc))
		fz_throw(ctx, FZ_ERROR_ARGUMENT, T("no such object: %s", "そのオブジェクトはありません：%s"), argv[1]);

	fz_var(ref);
	fz_var(desc);
	fz_var(path);
	fz_var(svg);

	fz_try(ctx)
	{
		fz_rect bbox;
		float adv;

		ref = pdf_new_indirect(ctx, doc, num, 0);
		if (!pdf_name_eq(ctx, pdf_dict_get(ctx, ref, PDF_NAME(Type)), PDF_NAME(Font)))
			fz_throw(ctx, FZ_ERROR_ARGUMENT, T("object %d is not a font", "オブジェクト%dはフォントではありません"), num);
		if (pdf_name_eq(ctx, pdf_dict_get(ctx, ref, PDF_NAME(Subtype)), PDF_NAME(Type3)))
			fz_throw(ctx, FZ_ERROR_ARGUMENT, T("the glyphs of a Type 3 font are content streams, not outlines", "Type 3フォントのグリフはコンテンツストリームで，輪郭ではありません"));

		desc = pdf_load_font(ctx, doc, NULL, ref);
		path = fz_outline_glyph(ctx, desc->font, gid, fz_identity);
		if (!path)
			fz_throw(ctx, FZ_ERROR_ARGUMENT, T("glyph %d has no outline", "グリフ%dには輪郭がありません"), gid);

		bbox = fz_bound_path(ctx, path, NULL, fz_identity);
		adv = fz_advance_glyph(ctx, desc->font, gid, 0);
		fz_get_glyph_name(ctx, desc->font, gid, name, sizeof name);

		fz_write_printf(ctx, out, T("font: %s (object %d)\n", "フォント：%s（オブジェクト%d）\n"), fz_font_name(ctx, desc->font), num);
		fz_write_printf(ctx, out, T("glyph: %d", "グリフ：%d"), gid);
		if (name[0])
			fz_write_printf(ctx, out, T(" (%s)", "（%s）"), name);
		fz_write_string(ctx, out, "\n");
		fz_write_printf(ctx, out, T("units: 1000 to the em\n", "単位：1emを1000とする\n"));
		fz_write_printf(ctx, out, T("advance: %g\n", "送り幅：%g\n"), U(adv));
		fz_write_printf(ctx, out, T("ink bounds: %g %g %g %g\n", "インク境界：%g %g %g %g\n"), U(bbox.x0), U(bbox.y0), U(bbox.x1), U(bbox.y1));
		fz_write_string(ctx, out, T("outline:\n", "輪郭：\n"));

		if (svgname)
		{
			float pad = 60;
			float x0 = fz_min(0, U(bbox.x0)) - pad;
			float x1 = fz_max(U(adv), U(bbox.x1)) + pad;
			float y0 = fz_min(-120, U(bbox.y0)) - pad;
			float y1 = fz_max(880, U(bbox.y1)) + pad;

			svg = fz_new_output_with_path(ctx, svgname, 0);
			st.svg = svg;
			fz_write_printf(ctx, svg, "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"%g %g %g %g\">\n", x0, -y1, x1 - x0, y1 - y0);
			fz_write_printf(ctx, svg, "<rect x=\"%g\" y=\"%g\" width=\"%g\" height=\"%g\" fill=\"#fff\"/>\n", x0, -y1, x1 - x0, y1 - y0);
			/* The baseline, the origin and the advance. */
			fz_write_printf(ctx, svg, "<line x1=\"%g\" y1=\"0\" x2=\"%g\" y2=\"0\" stroke=\"#999\" stroke-width=\"2\"/>\n", x0, x1);
			fz_write_printf(ctx, svg, "<line x1=\"0\" y1=\"%g\" x2=\"0\" y2=\"%g\" stroke=\"#999\" stroke-width=\"2\"/>\n", -y1, -y0);
			fz_write_printf(ctx, svg, "<line x1=\"%g\" y1=\"%g\" x2=\"%g\" y2=\"%g\" stroke=\"#999\" stroke-width=\"2\" stroke-dasharray=\"12 8\"/>\n",
				U(adv), -y1, U(adv), -y0);
			fz_write_string(ctx, svg, "<path fill=\"#ddd\" stroke=\"#000\" stroke-width=\"3\" d=\"");
			fz_walk_path(ctx, path, &d_walker, svg);
			fz_write_string(ctx, svg, "\"/>\n");
		}

		fz_walk_path(ctx, path, &outline_walker, &st);
		fz_write_printf(ctx, out, "points: %d on the outline, %d control points\n", st.on, st.off);

		if (svg)
		{
			fz_write_string(ctx, svg, "</svg>\n");
			fz_close_output(ctx, svg);
			fz_write_printf(ctx, out, "wrote %s\n", svgname);
		}
	}
	fz_always(ctx)
	{
		fz_drop_output(ctx, svg);
		fz_drop_path(ctx, path);
		pdf_drop_font(ctx, desc);
		pdf_drop_obj(ctx, ref);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);

	return 0;
}

/* check */

static float min_ppi = 300;
static int total_findings;

static void
check_page(int number)
{
	pdf_page *page = pdf_load_page(ctx, doc, number - 1);
	smokeproof_item_list *list = NULL;
	int n;

	fz_var(list);

	fz_try(ctx)
	{
		fz_write_printf(ctx, out, T("=== page %d ===\n", "=== %dページ ===\n"), number);
		list = smokeproof_inspect_page(ctx, page);
		n = smokeproof_print_checks(ctx, out, page, list, min_ppi);
		if (smokeproof_is_japanese())
			fz_write_printf(ctx, out, "確認が必要な点：%d件（!の印）\n\n", n);
		else
			fz_write_printf(ctx, out, "%d finding%s to look at (marked with !)\n\n", n, n == 1 ? "" : "s");
		total_findings += n;
	}
	fz_always(ctx)
	{
		smokeproof_drop_item_list(ctx, list);
		fz_drop_page(ctx, (fz_page *)page);
	}
	fz_catch(ctx)
		fz_rethrow(ctx);
}

static int
do_check(int argc, char **argv, const char *password)
{
	if (argc < 1)
		return usage();
	open_document(argv[0], password);
	each_page(argc - 1, argv + 1, check_page);
	if (smokeproof_is_japanese())
		fz_write_printf(ctx, out, "合計：%d件\n", total_findings);
	else
		fz_write_printf(ctx, out, "total: %d finding%s\n", total_findings, total_findings == 1 ? "" : "s");
	return 0;
}

int pdfinspect_main(int argc, char **argv)
{
	const char *sub;
	const char *password = "";
	const char *at = NULL;
	const char *svgname = NULL;
	int verbose = 0, stream = 0, show_glyphs = 0;
	int c, ret = 0;

	if (argc < 2)
		return usage();
	sub = argv[1];
	argc--;
	argv++;

	while ((c = fz_getopt(argc, argv, "p:d:ia:vsgo:r:L:")) != -1)
	{
		switch (c)
		{
		case 'p': password = fz_optarg; break;
		case 'd': max_depth = atoi(fz_optarg); break;
		case 'i': ignore_case = 1; break;
		case 'a': at = fz_optarg; break;
		case 'v': verbose = 1; break;
		case 's': stream = 1; break;
		case 'g': show_glyphs = 1; break;
		case 'o': svgname = fz_optarg; break;
		case 'r': min_ppi = fz_atof(fz_optarg); break;
		case 'L':
			if (!smokeproof_choose_language(fz_optarg))
			{
				fprintf(stderr, "unknown language: %s (use ja or en)\n", fz_optarg);
				return usage();
			}
			break;
		default: return usage();
		}
	}

	argc -= fz_optind;
	argv += fz_optind;

	ctx = fz_new_context(NULL, NULL, FZ_STORE_UNLIMITED);
	if (!ctx)
	{
		fprintf(stderr, "cannot initialise context\n");
		return 1;
	}

	fz_try(ctx)
	{
		out = fz_stdout(ctx);
		if (!strcmp(sub, "tree"))
			ret = do_tree(argc, argv, password);
		else if (!strcmp(sub, "search"))
			ret = do_search(argc, argv, password);
		else if (!strcmp(sub, "commands"))
			ret = do_commands(argc, argv, password, at, verbose, stream);
		else if (!strcmp(sub, "fonts"))
			ret = do_fonts(argc, argv, password, show_glyphs);
		else if (!strcmp(sub, "glyph"))
			ret = do_glyph(argc, argv, password, svgname);
		else if (!strcmp(sub, "check"))
			ret = do_check(argc, argv, password);
		else
			ret = usage();
		fz_flush_output(ctx, out);
	}
	fz_always(ctx)
		pdf_drop_document(ctx, doc);
	fz_catch(ctx)
	{
		fz_report_error(ctx);
		ret = 1;
	}

	fz_drop_context(ctx);
	return ret;
}

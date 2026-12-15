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
	What the sptool commands say, in Japanese: their usage texts, the
	reports they write for a person to read and their messages. Output
	that has a form of its own (XML, PDF objects, HTML) is not here, and
	neither are the messages of the library.

	The table is asked one line at a time, so that a usage text put
	together from several pieces, some of them the library's, needs
	nothing but its lines here, and a line shared by many commands is
	here once. A translation takes the same arguments in the same order
	as the English.
*/

#include "mupdf/fitz.h"
#include "mupdf/smokeproof-inspect.h"
#include "sptool-lang.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

struct entry { const char *en, *ja; };

static struct entry table[] = {
#include "sptool-ja.h"
};

static int table_sorted = 0;

static int cmp_entry(const void *a, const void *b)
{
	return strcmp(((const struct entry *)a)->en, ((const struct entry *)b)->en);
}

static const char *find_line(const char *s, size_t n)
{
	int lo = 0, hi = (int)nelem(table) - 1;
	while (lo <= hi)
	{
		int mid = (lo + hi) / 2;
		const char *en = table[mid].en;
		int c = strncmp(s, en, n);
		if (c == 0 && en[n] != 0)
			c = -1;
		if (c == 0)
			return table[mid].ja;
		if (c < 0)
			hi = mid - 1;
		else
			lo = mid + 1;
	}
	return NULL;
}

/* To find text that has no translation yet: SMOKEPROOF_LANG_DEBUG=1. */
static void report_missing(const char *s, size_t n)
{
	size_t i;
	fputs("NO-JA\t{ \"", stderr);
	for (i = 0; i < n; i++)
	{
		if (s[i] == '\t') fputs("\\t", stderr);
		else if (s[i] == '"') fputs("\\\"", stderr);
		else if (s[i] == '\\') fputs("\\\\", stderr);
		else fputc(s[i], stderr);
	}
	fputs("\", \"\" },\n", stderr);
}

const char *sptool_tr(const char *text)
{
	static struct { const char *en, *ja; } done[512];
	static int ndone = 0;
	const char *p, *q, *ja;
	char *out, *o;
	size_t size;
	int i, found = 0, debug;

	if (!text || !smokeproof_is_japanese())
		return text;

	for (i = 0; i < ndone; i++)
		if (done[i].en == text)
			return done[i].ja;

	if (!table_sorted)
	{
		qsort(table, nelem(table), sizeof table[0], cmp_entry);
		table_sorted = 1;
	}

	debug = getenv("SMOKEPROOF_LANG_DEBUG") != NULL;

	/* Measure, then write. */
	size = 1;
	for (p = text; *p; p = q)
	{
		q = strchr(p, '\n');
		if (!q)
			q = p + strlen(p);
		ja = q > p ? find_line(p, q - p) : NULL;
		if (ja)
			size += strlen(ja), found = 1;
		else
		{
			size += q - p;
			if (debug && q > p)
				report_missing(p, q - p);
		}
		if (*q == '\n')
			size++, q++;
	}

	out = NULL;
	if (found)
		out = malloc(size);
	if (out)
	{
		o = out;
		for (p = text; *p; p = q)
		{
			q = strchr(p, '\n');
			if (!q)
				q = p + strlen(p);
			ja = q > p ? find_line(p, q - p) : NULL;
			if (ja)
				memcpy(o, ja, strlen(ja)), o += strlen(ja);
			else
				memcpy(o, p, q - p), o += q - p;
			if (*q == '\n')
				*o++ = '\n', q++;
		}
		*o = 0;
	}

	if (ndone < (int)nelem(done))
	{
		done[ndone].en = text;
		done[ndone].ja = out ? out : text;
		ndone++;
	}
	return out ? out : text;
}

// Copyright (C) 2026 yuw
//
// This file is part of BiPDF, a fork of MuPDF.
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

// This header holds BiPDF's own version number. It is deliberately kept
// apart from mupdf/fitz/version.h: FZ_VERSION stays the version of the MuPDF
// release BiPDF is based on (the library checks it when creating a context),
// and keeping it untouched makes merging from upstream easier.

#ifndef MUPDF_BIPDF_H
#define MUPDF_BIPDF_H

#include "mupdf/fitz/version.h"

#define BIPDF_VERSION "0.2.1"
#define BIPDF_VERSION_MAJOR 0
#define BIPDF_VERSION_MINOR 2
#define BIPDF_VERSION_PATCH 1

/*
	The text printed after "<tool> version " by the command-line tools,
	e.g. for BIPDF_VERSION_TEXT("mutool"):

		0.1.3 (a fork of mutool from MuPDF 1.29.0)
*/
#define BIPDF_VERSION_TEXT(UPSTREAM_TOOL) \
	BIPDF_VERSION " (a fork of " UPSTREAM_TOOL " from MuPDF " FZ_VERSION ")"

/*
	How BiPDF identifies itself in the files it writes (the Producer of a
	PDF, for instance), so that they are not mistaken for MuPDF's:

		BiPDF 0.1.3 (a fork of MuPDF 1.29.0)
*/
#define BIPDF_PRODUCER \
	"BiPDF " BIPDF_VERSION " (a fork of MuPDF " FZ_VERSION ")"

#endif

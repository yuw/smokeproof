// Copyright (C) 2026 yuw
//
// This file is part of SmokeProof, a fork of MuPDF.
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

// This header holds SmokeProof's own version number. It is deliberately kept
// apart from mupdf/fitz/version.h: FZ_VERSION stays the version of the MuPDF
// release SmokeProof is based on (the library checks it when creating a context),
// and keeping it untouched makes merging from upstream easier.

#ifndef MUPDF_SMOKEPROOF_H
#define MUPDF_SMOKEPROOF_H

#include "mupdf/fitz/version.h"

#define SMOKEPROOF_VERSION "0.3.15"
#define SMOKEPROOF_VERSION_MAJOR 0
#define SMOKEPROOF_VERSION_MINOR 3
#define SMOKEPROOF_VERSION_PATCH 15

/*
	The text printed after "<tool> version " by the command-line tools,
	e.g. for SMOKEPROOF_VERSION_TEXT("mutool"):

		0.1.3 (a fork of mutool from MuPDF 1.29.0)
*/
#define SMOKEPROOF_VERSION_TEXT(UPSTREAM_TOOL) \
	SMOKEPROOF_VERSION " (a fork of " UPSTREAM_TOOL " from MuPDF " FZ_VERSION ")"

/*
	How SmokeProof identifies itself in the files it writes (the Producer of a
	PDF, for instance), so that they are not mistaken for MuPDF's:

		SmokeProof 0.1.3 (a fork of MuPDF 1.29.0)
*/
#define SMOKEPROOF_PRODUCER \
	"SmokeProof " SMOKEPROOF_VERSION " (a fork of MuPDF " FZ_VERSION ")"

#endif

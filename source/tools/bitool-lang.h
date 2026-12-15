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


#ifndef BITOOL_LANG_H
#define BITOOL_LANG_H

/*
	The text of the bitool commands in the language of the user: see
	bipdf_is_japanese. Give it a message, a format string or a whole
	usage text in English. Each line of it that has a translation comes
	back translated, and every other line as it is, so a format string
	keeps its arguments and their order. Where English is spoken the
	text comes back untouched.

	The string returned lives as long as the program does.
*/
const char *bitool_tr(const char *text)
#if defined(__GNUC__) || defined(__clang__)
	__attribute__((format_arg(1)))
#endif
	;

#endif

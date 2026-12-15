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
	The language SmokeProof speaks to its user in: Japanese where the user's
	environment is Japanese, English everywhere else, unless the program
	was told which to use. The viewer and "sptool inspect" share this.
*/

#include "mupdf/fitz.h"
#include "mupdf/pdf.h"
#include "mupdf/smokeproof-inspect.h"

#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

#ifdef _WIN32
#include <windows.h>
#endif

static int lang_ja = 0;
static int lang_chosen = 0;

static int is_japanese(const char *s)
{
	return s && (s[0] == 'j' || s[0] == 'J') && (s[1] == 'a' || s[1] == 'A') &&
		(s[2] == 0 || s[2] == '_' || s[2] == '-' || s[2] == '.' || s[2] == '@');
}

/* An environment variable that names a language: not empty, and not the
 * "C" or "POSIX" locale, which says nothing about the user. */
static const char *env_language(const char *name)
{
	const char *s = getenv(name);
	if (!s || !s[0] || !strcmp(s, "C") || !strcmp(s, "POSIX") || !strncmp(s, "C.", 2))
		return NULL;
	return s;
}

/*
	LC_ALL and LC_MESSAGES are asked first: setting them is a statement
	about the language of messages. Then the system: on macOS the first of
	the preferred languages, on Windows the language of the user interface.
	LANG comes last, because on macOS it is often unset, or set for other
	reasons than the language the user reads.
*/
int smokeproof_environment_is_japanese(void)
{
	const char *s;

	if ((s = env_language("LC_ALL")) != NULL)
		return is_japanese(s);
	if ((s = env_language("LC_MESSAGES")) != NULL)
		return is_japanese(s);

#ifdef __APPLE__
	{
		CFArrayRef langs = CFLocaleCopyPreferredLanguages();
		if (langs)
		{
			int known = 0, ja = 0;
			if (CFArrayGetCount(langs) > 0)
			{
				char buf[32];
				CFStringRef first = CFArrayGetValueAtIndex(langs, 0);
				if (CFStringGetCString(first, buf, sizeof buf, kCFStringEncodingUTF8))
				{
					known = 1;
					ja = is_japanese(buf);
				}
			}
			CFRelease(langs);
			if (known)
				return ja;
		}
	}
#endif

#ifdef _WIN32
	return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_JAPANESE;
#else
	if ((s = env_language("LANG")) != NULL)
		return is_japanese(s);
	return 0;
#endif
}

int smokeproof_choose_language(const char *name)
{
	if (name && is_japanese(name))
		lang_ja = 1;
	else if (name && (!strcmp(name, "en") || !strncmp(name, "en_", 3) || !strncmp(name, "en-", 3)))
		lang_ja = 0;
	else if (!name || !strcmp(name, "auto"))
		lang_ja = smokeproof_environment_is_japanese();
	else
		return 0;
	lang_chosen = 1;
	return 1;
}

void smokeproof_set_japanese(int on)
{
	lang_ja = on;
	lang_chosen = 1;
}

int smokeproof_is_japanese(void)
{
	if (!lang_chosen)
		smokeproof_choose_language(NULL);
	return lang_ja;
}

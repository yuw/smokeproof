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
	Text input on macOS.

	The system's GLUT hands the viewer one byte for each key, which is
	enough for the commands of the viewer and not for writing: no accented
	letters, and no Japanese, which is composed by an input method before
	it is text at all. Here the view that GLUT made is taught to be a
	client of the text input system (NSTextInputClient), and a key that is
	pressed while a text field has the focus goes to the input method
	first. What the input method makes of it comes back as text, which is
	given to the viewer one character at a time, or as text still being
	composed, which the text field shows underlined where the caret is.
	Keys that the input method does not want, and plain ASCII, go on to
	GLUT as before; so do all keys when no text field has the focus, so
	that the commands of the viewer work whatever the input method is.

	Also here: one line that macOS writes to standard error about every
	program started from a terminal, when its window first comes to the
	front ("error messaging the mach port for IMKCFRunLoopWakeUpReliable").
	It says nothing about the viewer and cannot be prevented, so it is
	taken out of what is written, and only it.

	Written against the Objective-C runtime, in C, like the rest of the
	viewer.
*/

#include "gl-app.h"

#include <string.h>
#include <stdlib.h>

/* The text being composed, in UTF-8, and where the caret of the text field
 * with the focus is, in pixels from the top left of the window. */
char ui_ime_marked[512] = "";
int ui_ime_x = 0, ui_ime_y = 0;

#if defined(__APPLE__)

#include <objc/runtime.h>
#include <objc/message.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <pthread.h>
#include <unistd.h>
#include <poll.h>
#include <time.h>

typedef struct { unsigned long location, length; } ns_range;
#define NS_NOT_FOUND ((unsigned long)0x7fffffffffffffffL)

static IMP original_key_down = NULL;
static char inserted[1024];
static int got_insert = 0;
static int got_command = 0;

static const char *string_of(id obj)
{
	if (!obj)
		return "";
	if (((BOOL (*)(id, SEL, Class))objc_msgSend)(obj, sel_registerName("isKindOfClass:"), objc_getClass("NSAttributedString")))
		obj = ((id (*)(id, SEL))objc_msgSend)(obj, sel_registerName("string"));
	return ((const char *(*)(id, SEL))objc_msgSend)(obj, sel_registerName("UTF8String"));
}

/* NSTextInputClient */

static void ime_insert_text(id self, SEL _cmd, id text, ns_range replacement)
{
	const char *s = string_of(text);
	fz_strlcpy(inserted, s ? s : "", sizeof inserted);
	got_insert = 1;
	ui_ime_marked[0] = 0;
}

static void ime_set_marked_text(id self, SEL _cmd, id text, ns_range selected, ns_range replacement)
{
	const char *s = string_of(text);
	fz_strlcpy(ui_ime_marked, s ? s : "", sizeof ui_ime_marked);
}

static void ime_unmark_text(id self, SEL _cmd)
{
	ui_ime_marked[0] = 0;
}

static ns_range ime_selected_range(id self, SEL _cmd)
{
	/* An empty selection after the text being composed, if any. */
	ns_range r = { 0, 0 };
	r.location = fz_utflen(ui_ime_marked);
	return r;
}

static ns_range ime_marked_range(id self, SEL _cmd)
{
	ns_range r = { NS_NOT_FOUND, 0 };
	if (ui_ime_marked[0])
	{
		r.location = 0;
		r.length = fz_utflen(ui_ime_marked);
	}
	return r;
}

static BOOL ime_has_marked_text(id self, SEL _cmd)
{
	return ui_ime_marked[0] != 0;
}

static id ime_attributed_substring(id self, SEL _cmd, ns_range range, ns_range *actual)
{
	return NULL;
}

static id ime_valid_attributes(id self, SEL _cmd)
{
	return ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSArray"), sel_registerName("array"));
}

/* Where the candidates of the input method should appear: under the caret. */
static CGRect ime_first_rect(id self, SEL _cmd, ns_range range, ns_range *actual)
{
	id window = ((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("window"));
	CGRect bounds, r;
#if defined(__x86_64__) || defined(__i386__)
	bounds = ((CGRect (*)(id, SEL))objc_msgSend_stret)(self, sel_registerName("bounds"));
#else
	bounds = ((CGRect (*)(id, SEL))objc_msgSend)(self, sel_registerName("bounds"));
#endif
	r.origin.x = ui_ime_x / ui_pixels_per_point;
	r.origin.y = bounds.size.height - (ui_ime_y + ui.lineheight) / ui_pixels_per_point;
	r.size.width = 1;
	r.size.height = ui.lineheight / ui_pixels_per_point;
	if (window)
	{
#if defined(__x86_64__) || defined(__i386__)
		r = ((CGRect (*)(id, SEL, CGRect))objc_msgSend_stret)(window, sel_registerName("convertRectToScreen:"), r);
#else
		r = ((CGRect (*)(id, SEL, CGRect))objc_msgSend)(window, sel_registerName("convertRectToScreen:"), r);
#endif
	}
	return r;
}

static unsigned long ime_character_index(id self, SEL _cmd, CGPoint point)
{
	return NS_NOT_FOUND;
}

/* A key that is not text: return, the arrows, delete. GLUT gets it. */
static void ime_do_command(id self, SEL _cmd, SEL command)
{
	got_command = 1;
}

static void key_down(id self, SEL _cmd, id event)
{
	unsigned long flags = ((unsigned long (*)(id, SEL))objc_msgSend)(event, sel_registerName("modifierFlags"));
	int command = (flags & (1UL << 20)) != 0;
	int was_composing = ui_ime_marked[0] != 0;
	id context;

	/* The commands of the viewer are not text. A key with Control may be:
	 * an input method can use it to change its mode, as SKK does with
	 * Control-J, and gives back the ones it has no use for. */
	if ((!ui.focus && !was_composing) || command)
	{
		((void (*)(id, SEL, id))original_key_down)(self, _cmd, event);
		return;
	}

	got_insert = got_command = 0;
	context = ((id (*)(id, SEL))objc_msgSend)(self, sel_registerName("inputContext"));
	if (!context || !((BOOL (*)(id, SEL, id))objc_msgSend)(context, sel_registerName("handleEvent:"), event))
	{
		((void (*)(id, SEL, id))original_key_down)(self, _cmd, event);
		return;
	}

	if (got_insert)
	{
		const char *s = inserted;
		int plain_ascii = !was_composing && s[0] != 0 && s[1] == 0 && (unsigned char)s[0] < 128;
		if (plain_ascii)
			((void (*)(id, SEL, id))original_key_down)(self, _cmd, event);
		else
		{
			while (*s)
			{
				int c;
				s += fz_chartorune(&c, s);
				ui_unicode_key(c);
			}
		}
	}
	else if (got_command && !was_composing && !ui_ime_marked[0])
		((void (*)(id, SEL, id))original_key_down)(self, _cmd, event);
	else
		ui_invalidate(); /* the composition changed */
}

/*
	Scrolling with a trackpad. GLUT knows the wheel of a mouse, which turns
	by notches; what a trackpad sends, an amount in points with every
	movement of the fingers, it does not pass on. Those events are taken
	here and handed to the viewer as pixels. With Control, which zooms,
	they are counted into notches. A wheel is left to GLUT as before.
*/

static IMP original_scroll_wheel = NULL;

static void scroll_wheel(id self, SEL _cmd, id event)
{
	static double rest_x = 0, rest_y = 0, zoom_rest = 0;
	unsigned long flags;
	double dx, dy;
	int mod = 0, px, py;

	if (!((BOOL (*)(id, SEL))objc_msgSend)(event, sel_registerName("hasPreciseScrollingDeltas")))
	{
		if (original_scroll_wheel)
			((void (*)(id, SEL, id))original_scroll_wheel)(self, _cmd, event);
		return;
	}

	dx = ((double (*)(id, SEL))objc_msgSend)(event, sel_registerName("scrollingDeltaX"));
	dy = ((double (*)(id, SEL))objc_msgSend)(event, sel_registerName("scrollingDeltaY"));
	flags = ((unsigned long (*)(id, SEL))objc_msgSend)(event, sel_registerName("modifierFlags"));
	if (flags & (1UL << 17)) mod |= GLUT_ACTIVE_SHIFT;
	if (flags & (1UL << 18)) mod |= GLUT_ACTIVE_CTRL;
	if (flags & (1UL << 19)) mod |= GLUT_ACTIVE_ALT;

	if (getenv("SMOKEPROOF_SCROLL_DEBUG"))
		fprintf(stderr, "scroll: %.1f %.1f mod %d\n", dx, dy, mod);

	if (mod & GLUT_ACTIVE_CTRL)
	{
		/* Zooming goes by steps: one for every 40 points. */
		int steps;
		zoom_rest += dy;
		steps = (int)(zoom_rest / 40);
		if (steps == 0)
			return;
		zoom_rest -= steps * 40;
		ui_scroll_event(0, steps > 0 ? 1 : -1, 0, mod);
		return;
	}

	rest_x += dx * ui_pixels_per_point;
	rest_y += dy * ui_pixels_per_point;
	px = (int)rest_x;
	py = (int)rest_y;
	if (px == 0 && py == 0)
		return;
	rest_x -= px;
	rest_y -= py;
	ui_scroll_event(px, py, 1, mod);
}

static void init_scroll(Class cls)
{
	SEL sel = sel_registerName("scrollWheel:");
	Method method = class_getInstanceMethod(cls, sel);
	if (!method || original_scroll_wheel || getenv("SMOKEPROOF_NO_TRACKPAD"))
		return;
	original_scroll_wheel = method_getImplementation(method);
	if (!class_addMethod(cls, sel, (IMP)scroll_wheel, method_getTypeEncoding(method)))
	{
		method_setImplementation(method, (IMP)scroll_wheel);
		if (getenv("SMOKEPROOF_SCROLL_DEBUG"))
			fprintf(stderr, "scroll: the view of GLUT has its own scrollWheel:\n");
	}
	else if (getenv("SMOKEPROOF_SCROLL_DEBUG"))
		fprintf(stderr, "scroll: the view of GLUT inherits scrollWheel:\n");
}

void ui_mac_init_input(void)
{
	id app = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
	id windows = app ? ((id (*)(id, SEL))objc_msgSend)(app, sel_registerName("windows")) : NULL;
	unsigned long n = windows ? ((unsigned long (*)(id, SEL))objc_msgSend)(windows, sel_registerName("count")) : 0;
	id window = n > 0 ? ((id (*)(id, SEL, unsigned long))objc_msgSend)(windows, sel_registerName("objectAtIndex:"), 0) : NULL;
	id view = window ? ((id (*)(id, SEL))objc_msgSend)(window, sel_registerName("contentView")) : NULL;
	Class cls = view ? object_getClass(view) : NULL;
	Protocol *protocol = objc_getProtocol("NSTextInputClient");
	Method method;
	SEL key_down_sel = sel_registerName("keyDown:");

	if (cls)
		init_scroll(cls);

	if (!cls || !protocol || original_key_down || getenv("SMOKEPROOF_NO_IME"))
		return;
	method = class_getInstanceMethod(cls, key_down_sel);
	if (!method)
		return;

	class_addProtocol(cls, protocol);
	class_addMethod(cls, sel_registerName("insertText:replacementRange:"), (IMP)ime_insert_text, "v@:@{_NSRange=QQ}");
	class_addMethod(cls, sel_registerName("setMarkedText:selectedRange:replacementRange:"), (IMP)ime_set_marked_text, "v@:@{_NSRange=QQ}{_NSRange=QQ}");
	class_addMethod(cls, sel_registerName("unmarkText"), (IMP)ime_unmark_text, "v@:");
	class_addMethod(cls, sel_registerName("selectedRange"), (IMP)ime_selected_range, "{_NSRange=QQ}@:");
	class_addMethod(cls, sel_registerName("markedRange"), (IMP)ime_marked_range, "{_NSRange=QQ}@:");
	class_addMethod(cls, sel_registerName("hasMarkedText"), (IMP)ime_has_marked_text, "c@:");
	class_addMethod(cls, sel_registerName("attributedSubstringForProposedRange:actualRange:"), (IMP)ime_attributed_substring, "@@:{_NSRange=QQ}^{_NSRange=QQ}");
	class_addMethod(cls, sel_registerName("validAttributesForMarkedText"), (IMP)ime_valid_attributes, "@@:");
	class_addMethod(cls, sel_registerName("firstRectForCharacterRange:actualRange:"), (IMP)ime_first_rect, "{CGRect={CGPoint=dd}{CGSize=dd}}@:{_NSRange=QQ}^{_NSRange=QQ}");
	class_addMethod(cls, sel_registerName("characterIndexForPoint:"), (IMP)ime_character_index, "Q@:{CGPoint=dd}");
	class_addMethod(cls, sel_registerName("doCommandBySelector:"), (IMP)ime_do_command, "v@::");

	/* keyDown: of this class, not of the class it may inherit it from. */
	original_key_down = method_getImplementation(method);
	if (!class_addMethod(cls, key_down_sel, (IMP)key_down, method_getTypeEncoding(method)))
		method_setImplementation(method, (IMP)key_down);
}

/* The composition is over when the text field loses the focus. */
void ui_mac_discard_marked_text(void)
{
	id app, windows, window, view, context;
	unsigned long n;
	if (!ui_ime_marked[0] || !original_key_down)
		return;
	ui_ime_marked[0] = 0;
	app = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
	windows = ((id (*)(id, SEL))objc_msgSend)(app, sel_registerName("windows"));
	n = ((unsigned long (*)(id, SEL))objc_msgSend)(windows, sel_registerName("count"));
	window = n > 0 ? ((id (*)(id, SEL, unsigned long))objc_msgSend)(windows, sel_registerName("objectAtIndex:"), 0) : NULL;
	view = window ? ((id (*)(id, SEL))objc_msgSend)(window, sel_registerName("contentView")) : NULL;
	context = view ? ((id (*)(id, SEL))objc_msgSend)(view, sel_registerName("inputContext")) : NULL;
	if (context)
		((void (*)(id, SEL))objc_msgSend)(context, sel_registerName("discardMarkedText"));
}

/*
	The fonts the system has, for the interface to choose from: the name
	the system shows, the file, the PostScript name of the face, and
	whether the font is one for English and for Japanese. Fonts the system
	keeps to itself (their names begin with a dot) are left out.
*/

static char *cf_string(CFStringRef s)
{
	char *out;
	CFIndex size;
	if (!s)
		return NULL;
	size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
	out = malloc(size);
	if (out && !CFStringGetCString(s, out, size, kCFStringEncodingUTF8))
	{
		free(out);
		out = NULL;
	}
	return out;
}

static int cf_has_language(CFArrayRef langs, CFStringRef lang)
{
	CFIndex i, n;
	if (!langs)
		return 0;
	n = CFArrayGetCount(langs);
	for (i = 0; i < n; i++)
		if (CFStringCompare((CFStringRef)CFArrayGetValueAtIndex(langs, i), lang, 0) == kCFCompareEqualTo)
			return 1;
	return 0;
}

/* The fonts of the system take a second or more to list, so the list is
 * made on a thread of its own, started when the viewer starts: the settings
 * panel, which shows it, then opens at once. */
static pthread_t font_list_thread;
static int font_list_started = 0;
static struct ui_font_info *font_list_found = NULL;
static int font_list_count = 0;

extern void *objc_autoreleasePoolPush(void);
extern void objc_autoreleasePoolPop(void *pool);

static int mac_font_list(struct ui_font_info **out);

static void *font_list_worker(void *arg)
{
	void *pool = objc_autoreleasePoolPush();
	(void)arg;
	font_list_count = mac_font_list(&font_list_found);
	objc_autoreleasePoolPop(pool);
	return NULL;
}

void ui_mac_font_list_prepare(void)
{
	if (!font_list_started && pthread_create(&font_list_thread, NULL, font_list_worker, NULL) == 0)
		font_list_started = 1;
}

/* Called once. Waits for the thread if it has not finished. */
int ui_mac_font_list(struct ui_font_info **out)
{
	if (font_list_started)
	{
		pthread_join(font_list_thread, NULL);
		font_list_started = 0;
		*out = font_list_found;
		return font_list_count;
	}
	return mac_font_list(out);
}

static int mac_font_list(struct ui_font_info **out)
{
	CTFontCollectionRef collection = CTFontCollectionCreateFromAvailableFonts(NULL);
	CFArrayRef descs = collection ? CTFontCollectionCreateMatchingFontDescriptors(collection) : NULL;
	CFIndex i, count = descs ? CFArrayGetCount(descs) : 0;
	struct ui_font_info *list = count > 0 ? calloc(count, sizeof *list) : NULL;
	int n = 0;

	for (i = 0; list && i < count; i++)
	{
		CTFontDescriptorRef d = (CTFontDescriptorRef)CFArrayGetValueAtIndex(descs, i);
		CFStringRef name = (CFStringRef)CTFontDescriptorCopyAttribute(d, kCTFontDisplayNameAttribute);
		CFStringRef ps = (CFStringRef)CTFontDescriptorCopyAttribute(d, kCTFontNameAttribute);
		CFURLRef url = (CFURLRef)CTFontDescriptorCopyAttribute(d, kCTFontURLAttribute);
		CFArrayRef langs = (CFArrayRef)CTFontDescriptorCopyAttribute(d, kCTFontLanguagesAttribute);
		char path[2048];
		char *cname = cf_string(name);
		char *cps = cf_string(ps);
		int latin = cf_has_language(langs, CFSTR("en"));
		int japanese = cf_has_language(langs, CFSTR("ja"));

		if (cname && cps && cps[0] != '.' && cname[0] != '.' && url && (latin || japanese) &&
			CFURLGetFileSystemRepresentation(url, true, (UInt8 *)path, sizeof path))
		{
			list[n].name = cname;
			list[n].ps = cps;
			list[n].path = strdup(path);
			list[n].latin = latin;
			list[n].japanese = japanese;
			n++;
		}
		else
		{
			free(cname);
			free(cps);
		}
		if (name) CFRelease(name);
		if (ps) CFRelease(ps);
		if (url) CFRelease(url);
		if (langs) CFRelease(langs);
	}
	if (descs) CFRelease(descs);
	if (collection) CFRelease(collection);
	*out = list;
	return n;
}

/*
	The lines from macOS. Standard error goes through a pipe while the
	viewer runs, and a thread passes on everything but those lines; at
	the end standard error is what it was, and what is still in the pipe
	is passed on.
*/

/* The lines that are taken out: the one of the input method, written when
 * the window first comes to the front, and the ones of OpenGL, written once
 * each when a dotted line is first drawn (around a selected annotation) and
 * the drawing falls back to software. */
static const char *noise[] = {
	"IMKCFRunLoopWakeUpReliable",
	"FALLBACK (log once):",
};

static int real_stderr = -1;
static int pipe_read = -1;
static pthread_t filter;
static pthread_mutex_t filter_lock = PTHREAD_MUTEX_INITIALIZER;

static void write_all(int fd, const char *p, size_t n)
{
	while (n > 0)
	{
		ssize_t k = write(fd, p, n);
		if (k <= 0)
			return;
		p += k;
		n -= k;
	}
}

/* Pass on what was read, without the lines that have the noise in them. */
static int pass_on(char *buf, size_t n)
{
	int dropped = 0;
	char *p = buf, *end = buf + n;
	while (p < end)
	{
		char *nl = memchr(p, '\n', end - p);
		char *next = nl ? nl + 1 : end;
		size_t i;
		int is_noise = 0;
		for (i = 0; i < sizeof noise / sizeof noise[0]; i++)
			if (memmem(p, next - p, noise[i], strlen(noise[i])))
				is_noise = 1;
		if (is_noise)
			dropped = 1;
		else
			write_all(real_stderr, p, next - p);
		p = next;
	}
	return dropped;
}

/* Standard error is itself again; what is still in the pipe is passed on. */
static void end_filter(void)
{
	char buf[4096];
	ssize_t n;
	pthread_mutex_lock(&filter_lock);
	if (real_stderr >= 0)
	{
		struct pollfd pfd;
		dup2(real_stderr, 2); /* closes the writing end of the pipe */
		pfd.fd = pipe_read;
		pfd.events = POLLIN;
		while (poll(&pfd, 1, 0) > 0 && (n = read(pipe_read, buf, sizeof buf)) > 0)
			pass_on(buf, n);
		close(pipe_read);
		close(real_stderr);
		real_stderr = pipe_read = -1;
	}
	pthread_mutex_unlock(&filter_lock);
}

static void *filter_main(void *arg)
{
	char buf[4096];
	int done = 0;
	while (!done)
	{
		struct pollfd pfd;
		int fd, r;
		pthread_mutex_lock(&filter_lock);
		fd = pipe_read;
		pthread_mutex_unlock(&filter_lock);
		if (fd < 0)
			break;
		pfd.fd = fd;
		pfd.events = POLLIN;
		r = poll(&pfd, 1, 200);
		if (r > 0)
		{
			pthread_mutex_lock(&filter_lock);
			if (pipe_read >= 0)
			{
				ssize_t n = read(pipe_read, buf, sizeof buf);
				/* SmokeProof: until the viewer ends: the
				 * lines of OpenGL come whenever an annotation
				 * is first selected. */
				if (n > 0)
					pass_on(buf, n);
				else
					done = 1;
			}
			pthread_mutex_unlock(&filter_lock);
		}
	}
	end_filter();
	return NULL;
}

void ui_mac_filter_stderr(void)
{
	int fds[2];
	if (real_stderr >= 0 || getenv("SMOKEPROOF_KEEP_STDERR"))
		return;
	fflush(stderr);
	if (pipe(fds) < 0)
		return;
	real_stderr = dup(2);
	if (real_stderr < 0)
	{
		close(fds[0]);
		close(fds[1]);
		return;
	}
	pipe_read = fds[0];
	dup2(fds[1], 2);
	close(fds[1]);
	if (pthread_create(&filter, NULL, filter_main, NULL) != 0)
	{
		end_filter();
		return;
	}
	pthread_detach(filter);
	atexit(end_filter);
}

/*
	The viewer as an application of macOS (SmokeProof.app).

	Documents from the Finder: a file that is opened with the application
	(a double click, a drop on its icon, "open -a") comes as an Apple event,
	not as an argument. A viewer that has no document yet takes it; one that
	has a document starts another viewer for it, since a viewer shows one
	document. The menu bar: what the keys do, where it is looked for in an
	application. An entry does what its key does. The documents opened
	lately are the list that macOS keeps for the application.
*/

#include <mach-o/dyld.h>
#include <spawn.h>
#include <limits.h>
extern char **environ;

#define MSG0(ret, obj, name) (((ret (*)(id, SEL))objc_msgSend)((id)(obj), sel_registerName(name)))
#define MSG1(ret, obj, name, t1, a1) (((ret (*)(id, SEL, t1))objc_msgSend)((id)(obj), sel_registerName(name), (a1)))

static id ns_string(const char *s)
{
	return MSG1(id, objc_getClass("NSString"), "stringWithUTF8String:", const char *, s);
}

void ui_mac_spawn_viewer(const char *path)
{
	char exe[PATH_MAX];
	uint32_t n = sizeof exe;
	char *argv[3];
	pid_t pid;
	int err;

	/* A fuse: a viewer started by a viewer started by a viewer, and so
	 * on, is counted, so that a mistake cannot fill the machine with
	 * viewers. */
	{
		const char *was = getenv("SMOKEPROOF_SPAWN_DEPTH");
		int depth = was ? atoi(was) + 1 : 1;
		char text[16];
		if (depth > 16)
		{
			fprintf(stderr, "cannot start another viewer: too many started one by another\n");
			return;
		}
		snprintf(text, sizeof text, "%d", depth);
		setenv("SMOKEPROOF_SPAWN_DEPTH", text, 1);
	}
	if (_NSGetExecutablePath(exe, &n) != 0)
		return;
	argv[0] = exe;
	argv[1] = (char *)path;
	argv[2] = NULL;
	err = posix_spawn(&pid, exe, NULL, NULL, argv, environ);
	if (err)
		fprintf(stderr, "cannot start another viewer: %s\n", strerror(err));
	/* The count is of the viewers in a line, not of all that this one starts. */
	{
		const char *was = getenv("SMOKEPROOF_SPAWN_DEPTH");
		char text[16];
		snprintf(text, sizeof text, "%d", was ? atoi(was) - 1 : 0);
		setenv("SMOKEPROOF_SPAWN_DEPTH", text, 1);
	}
}

static id recent_controller(void)
{
	Class cls = objc_getClass("NSDocumentController");
	return cls ? MSG0(id, cls, "sharedDocumentController") : NULL;
}

/* The document goes into the list of the documents opened lately; not when
 * the history is kept in a file of its own, as it is in a test. */
void ui_mac_note_document(const char *path)
{
	void *pool;
	id url, controller;

	if (getenv("SMOKEPROOF_HISTORY"))
		return;
	pool = objc_autoreleasePoolPush();
	controller = recent_controller();
	url = MSG1(id, objc_getClass("NSURL"), "fileURLWithPath:", id, ns_string(path));
	if (controller && url)
		MSG1(void, controller, "noteNewRecentDocumentURL:", id, url);
	objc_autoreleasePoolPop(pool);
}

static void app_open_event(id self, SEL _cmd, id event, id reply)
{
	id list = MSG1(id, event, "paramDescriptorForKeyword:", unsigned int, 0x2d2d2d2d /* keyDirectObject */);
	long i, n;

	if (list)
		list = MSG1(id, list, "coerceToDescriptorType:", unsigned int, 0x6c697374 /* typeAEList */);
	n = list ? MSG0(long, list, "numberOfItems") : 0;
	for (i = 1; i <= n; i++)
	{
		id item = MSG1(id, list, "descriptorAtIndex:", long, i);
		id url = item ? MSG0(id, item, "fileURLValue") : NULL;
		const char *path = url ? MSG0(const char *, url, "fileSystemRepresentation") : NULL;
		if (path)
			ui_open_from_system(path);
	}
}

static void app_menu_action(id self, SEL _cmd, id sender)
{
	ui_menu_command((int)MSG0(long, sender, "tag"));
}

static void app_open_recent(id self, SEL _cmd, id sender)
{
	id path = MSG0(id, sender, "representedObject");
	if (path)
		ui_open_from_system(MSG0(const char *, path, "UTF8String"));
}

static id app_handler = NULL;

static id menu_item(id menu, const char *title, const char *action, const char *key, long tag)
{
	id item = MSG0(id, objc_getClass("NSMenuItem"), "alloc");
	item = ((id (*)(id, SEL, id, SEL, id))objc_msgSend)(item, sel_registerName("initWithTitle:action:keyEquivalent:"),
		ns_string(title), action ? sel_registerName(action) : NULL, ns_string(key));
	if (action)
		MSG1(void, item, "setTarget:", id, app_handler);
	MSG1(void, item, "setTag:", long, tag);
	MSG1(void, menu, "addItem:", id, item);
	return item;
}

static void menu_separator(id menu)
{
	MSG1(void, menu, "addItem:", id, MSG0(id, objc_getClass("NSMenuItem"), "separatorItem"));
}

static id menu_new(id bar, const char *title, int at)
{
	id menu = MSG1(id, MSG0(id, objc_getClass("NSMenu"), "alloc"), "initWithTitle:", id, ns_string(title));
	id item = MSG0(id, objc_getClass("NSMenuItem"), "alloc");
	item = ((id (*)(id, SEL, id, SEL, id))objc_msgSend)(item, sel_registerName("initWithTitle:action:keyEquivalent:"),
		ns_string(title), NULL, ns_string(""));
	MSG1(void, item, "setSubmenu:", id, menu);
	if (at < 0)
		MSG1(void, bar, "addItem:", id, item);
	else
		((void (*)(id, SEL, id, long))objc_msgSend)(bar, sel_registerName("insertItem:atIndex:"), item, at);
	return menu;
}

/* The documents opened lately, asked for when the menu is opened. */
static void app_menu_needs_update(id self, SEL _cmd, id menu)
{
	id controller = recent_controller();
	id urls = controller ? MSG0(id, controller, "recentDocumentURLs") : NULL;
	unsigned long i, n = urls ? MSG0(unsigned long, urls, "count") : 0;

	MSG0(void, menu, "removeAllItems");
	for (i = 0; i < n; i++)
	{
		id url = MSG1(id, urls, "objectAtIndex:", unsigned long, i);
		id path = MSG0(id, url, "path");
		id name = MSG0(id, url, "lastPathComponent");
		id item;
		if (!path || !name)
			continue;
		item = MSG0(id, objc_getClass("NSMenuItem"), "alloc");
		item = ((id (*)(id, SEL, id, SEL, id))objc_msgSend)(item, sel_registerName("initWithTitle:action:keyEquivalent:"),
			name, sel_registerName("smokeproofOpenRecent:"), ns_string(""));
		MSG1(void, item, "setTarget:", id, app_handler);
		MSG1(void, item, "setRepresentedObject:", id, path);
		MSG1(void, item, "setToolTip:", id, path);
		MSG1(void, menu, "addItem:", id, item);
	}
	if (n == 0)
		menu_item(menu, ui_tr("None"), NULL, "", 0);
}

/* The application of GLUT is its own delegate and does not open files:
 * it is taught to. That is what macOS asks once the application has
 * finished launching; the handler of the Apple event is for before. */
static void app_open_files(id self, SEL _cmd, id app, id names)
{
	unsigned long i, n = names ? MSG0(unsigned long, names, "count") : 0;
	for (i = 0; i < n; i++)
	{
		id name = MSG1(id, names, "objectAtIndex:", unsigned long, i);
		const char *path = name ? MSG0(const char *, name, "fileSystemRepresentation") : NULL;
		if (path)
			ui_open_from_system(path);
	}
	MSG1(void, app, "replyToOpenOrPrint:", long, 0);
}

/* Quit from the menu or the Dock: the viewer quits the way it does for its
 * own key, so that where the reader was is written down, and it asks about
 * changes that are not saved. */
static unsigned long app_should_terminate(id self, SEL _cmd, id app)
{
	ui_menu_command(UI_MENU_QUIT);
	return 0; /* NSTerminateCancel: the viewer ends itself */
}

/* The window has come to another screen, or its screen has changed how
 * fine it is. */
static void app_screen_changed(id self, SEL _cmd, id notification)
{
	ui_screen_changed();
}

static void install_open_handler(int with_application)
{
	id manager = MSG0(id, objc_getClass("NSAppleEventManager"), "sharedAppleEventManager");
	if (with_application)
	{
		id app = MSG0(id, objc_getClass("NSApplication"), "sharedApplication");
		id delegate = app ? MSG0(id, app, "delegate") : NULL;
		if (delegate)
		{
			class_addMethod(object_getClass(delegate), sel_registerName("application:openFiles:"), (IMP)app_open_files, "v@:@@");
			class_replaceMethod(object_getClass(delegate), sel_registerName("applicationShouldTerminate:"), (IMP)app_should_terminate, "Q@:@");
		}
	}
	if (manager && app_handler)
		((void (*)(id, SEL, id, SEL, unsigned int, unsigned int))objc_msgSend)(manager,
			sel_registerName("setEventHandler:andSelector:forEventClass:andEventID:"),
			app_handler, sel_registerName("smokeproofOpen:withReply:"),
			0x61657674 /* kCoreEventClass */, 0x6f646f63 /* kAEOpenDocuments */);
}

/* Before the window: the documents the application is started with come
 * as soon as it listens. */
void ui_mac_init_app(void)
{
	void *pool = objc_autoreleasePoolPush();
	if (!app_handler)
	{
		Class cls = objc_allocateClassPair(objc_getClass("NSObject"), "SmokeProofAppHandler", 0);
		if (cls)
		{
			class_addMethod(cls, sel_registerName("smokeproofOpen:withReply:"), (IMP)app_open_event, "v@:@@");
			class_addMethod(cls, sel_registerName("smokeproofMenu:"), (IMP)app_menu_action, "v@:@");
			class_addMethod(cls, sel_registerName("smokeproofOpenRecent:"), (IMP)app_open_recent, "v@:@");
			class_addMethod(cls, sel_registerName("menuNeedsUpdate:"), (IMP)app_menu_needs_update, "v@:@");
			class_addMethod(cls, sel_registerName("smokeproofScreenChanged:"), (IMP)app_screen_changed, "v@:@");
			objc_registerClassPair(cls);
			app_handler = MSG0(id, MSG0(id, cls, "alloc"), "init");
		}
	}
	/* The arguments of the command are read by the viewer itself: macOS
	 * is not to take the name of the document among them for a file that
	 * the application is asked to open as well. */
	{
		id defaults = MSG0(id, objc_getClass("NSUserDefaults"), "standardUserDefaults");
		id dict = ((id (*)(id, SEL, id, id))objc_msgSend)((id)objc_getClass("NSDictionary"),
			sel_registerName("dictionaryWithObject:forKey:"), ns_string("NO"), ns_string("NSTreatUnknownArgumentsAsOpen"));
		if (defaults && dict)
			MSG1(void, defaults, "registerDefaults:", id, dict);
	}
	install_open_handler(0);
	objc_autoreleasePoolPop(pool);
}

/* With the window: the menu bar. */
void ui_mac_init_menus(void)
{
	static int done = 0;
	void *pool;
	id app, bar, menu, sub, item;
	const char *act = "smokeproofMenu:";
	long n;

	install_open_handler(1);
	if (done || !app_handler)
		return;
	done = 1;
	pool = objc_autoreleasePoolPush();
	/* Of any window: GLUT makes another for the whole screen and back. */
	{
		id center = MSG0(id, objc_getClass("NSNotificationCenter"), "defaultCenter");
		const char *names[] = { "NSWindowDidChangeScreenNotification", "NSWindowDidChangeBackingPropertiesNotification" };
		int k;
		for (k = 0; center && k < 2; k++)
			((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(center, sel_registerName("addObserver:selector:name:object:"),
				app_handler, sel_registerName("smokeproofScreenChanged:"), ns_string(names[k]), NULL);
	}
	app = MSG0(id, objc_getClass("NSApplication"), "sharedApplication");
	bar = app ? MSG0(id, app, "mainMenu") : NULL;
	if (!bar)
	{
		objc_autoreleasePoolPop(pool);
		return;
	}
	/* GLUT has a File and an Edit menu, of entries that do nothing here:
	 * the menus of the viewer take their place. */
	for (n = MSG0(long, bar, "numberOfItems") - 1; n > 0; n--)
	{
		id title = MSG0(id, MSG1(id, bar, "itemAtIndex:", long, n), "title");
		const char *name = title ? MSG0(const char *, title, "UTF8String") : NULL;
		if (name && (!strcmp(name, "File") || !strcmp(name, "Edit")))
			MSG1(void, bar, "removeItemAtIndex:", long, n);
	}
	n = MSG0(long, bar, "numberOfItems");

	/* In the menus that GLUT made: the settings are those of the viewer;
	 * closing the window is quitting, which the File menu has. */
	if (n > 0)
	{
		long k, j;
		for (k = 0; k < n; k++)
		{
			id m = MSG0(id, MSG1(id, bar, "itemAtIndex:", long, k), "submenu");
			for (j = m ? MSG0(long, m, "numberOfItems") - 1 : -1; j >= 0; j--)
			{
				id it = MSG1(id, m, "itemAtIndex:", long, j);
				id key = MSG0(id, it, "keyEquivalent");
				const char *c = key ? MSG0(const char *, key, "UTF8String") : "";
				if (k == 0 && !strcmp(c, ","))
				{
					MSG1(void, it, "setTarget:", id, app_handler);
					MSG1(void, it, "setAction:", SEL, sel_registerName(act));
					MSG1(void, it, "setTag:", long, 's');
				}
				else if (k > 0 && (!strcmp(c, "w") || !strcmp(c, "W")))
					MSG1(void, m, "removeItemAtIndex:", long, j);
			}
		}
	}

	menu = menu_new(bar, ui_tr("File"), n > 0 ? 1 : -1);
	menu_item(menu, ui_tr("Open..."), act, "o", UI_MENU_OPEN);
	sub = MSG1(id, MSG0(id, objc_getClass("NSMenu"), "alloc"), "initWithTitle:", id, ns_string(ui_tr("Open Recent")));
	MSG1(void, sub, "setDelegate:", id, app_handler);
	item = menu_item(menu, ui_tr("Open Recent"), NULL, "", 0);
	MSG1(void, item, "setSubmenu:", id, sub);
	menu_separator(menu);
	menu_item(menu, ui_tr("Reload"), act, "r", 'r');
	menu_item(menu, ui_tr("Document Information"), act, "i", 'i');
	menu_separator(menu);
	menu_item(menu, ui_tr("Close"), act, "w", UI_MENU_QUIT);

	menu = menu_new(bar, ui_tr("View"), n > 0 ? 2 : -1);
	menu_item(menu, ui_tr("Compare Versions (O)"), act, "", 'O');
	menu_item(menu, ui_tr("Other Version (Tab)"), act, "", KEY_TAB);
	menu_separator(menu);
	menu_item(menu, ui_tr("Page Boxes (B)"), act, "", 'B');
	menu_item(menu, ui_tr("Boxes of Characters and Figures (X)"), act, "", 'X');
	menu_item(menu, ui_tr("Annotations (a)"), act, "", 'a');
	menu_item(menu, ui_tr("Inspect (D)"), act, "", 'D');
	menu_item(menu, ui_tr("Outline (o)"), act, "", 'o');
	menu_item(menu, ui_tr("Interface Settings (s)"), act, "", 's');
	menu_separator(menu);
	menu_item(menu, ui_tr("Actual Size (P)"), act, "", 'P');
	menu_item(menu, ui_tr("Fit Width (W)"), act, "", 'W');
	menu_item(menu, ui_tr("Fit Height (H)"), act, "", 'H');
	menu_item(menu, ui_tr("Fit Page (Z)"), act, "", 'Z');
	menu_item(menu, ui_tr("Fit Window to Page (w)"), act, "", 'w');
	menu_item(menu, ui_tr("Full Screen (f)"), act, "", 'f');
	menu_separator(menu);
	menu_item(menu, ui_tr("Window Only (Esc)"), act, "", KEY_ESCAPE);

	menu = menu_new(bar, ui_tr("Help"), -1);
	menu_item(menu, ui_tr("Keys (F1)"), act, "", KEY_F1);
	objc_autoreleasePoolPop(pool);
}

/* SmokeProof: told by the system when the file is written.
 *
 * A source of events on the file (its descriptor opened for events only)
 * calls the viewer when the file is written, grown, removed or renamed.
 * Nothing looks at the file in between. A file that is removed or renamed
 * has been replaced by another of the same name (a typesetter may write
 * the new file beside the old one and rename it): the descriptor is of
 * the old file then, so the name is opened again, a fifth of a second
 * later, and for five seconds at most if it is not there yet. */
#include <dispatch/dispatch.h>
#include <fcntl.h>

static dispatch_source_t watch_source = NULL;
static char watch_path[PATH_MAX];
static void (*watch_changed)(void) = NULL;
static int watch_tries = 0;

static void watch_arm(void *again);

static void watch_closed(void *fd)
{
	close((int)(intptr_t)fd);
}

static void watch_later(void)
{
	dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 200 * 1000000ll), dispatch_get_main_queue(), (void *)1, watch_arm);
}

static void watch_event(void *fd)
{
	unsigned long what = watch_source ? dispatch_source_get_data(watch_source) : 0;
	if (watch_changed)
		watch_changed();
	if (what & (DISPATCH_VNODE_DELETE | DISPATCH_VNODE_RENAME | DISPATCH_VNODE_REVOKE))
	{
		dispatch_source_cancel(watch_source);
		dispatch_release(watch_source);
		watch_source = NULL;
		watch_tries = 0;
		watch_later();
	}
}

static void watch_arm(void *again)
{
	int fd;
	if (watch_source || !watch_path[0])
		return;
	fd = open(watch_path, O_EVTONLY);
	if (fd < 0)
	{
		if (again && ++watch_tries < 25)
			watch_later();
		return;
	}
	watch_source = dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, (uintptr_t)fd,
		DISPATCH_VNODE_WRITE | DISPATCH_VNODE_EXTEND | DISPATCH_VNODE_DELETE | DISPATCH_VNODE_RENAME | DISPATCH_VNODE_REVOKE,
		dispatch_get_main_queue());
	if (!watch_source)
	{
		close(fd);
		return;
	}
	dispatch_set_context(watch_source, (void *)(intptr_t)fd);
	dispatch_source_set_event_handler_f(watch_source, watch_event);
	dispatch_source_set_cancel_handler_f(watch_source, watch_closed);
	dispatch_resume(watch_source);
	if (again && watch_changed)
		watch_changed(); /* the file that has taken its place */
}

void ui_mac_watch_file(const char *path, void (*changed)(void))
{
	if (watch_source)
	{
		dispatch_source_cancel(watch_source);
		dispatch_release(watch_source);
		watch_source = NULL;
	}
	watch_changed = changed;
	watch_tries = 0;
	if (!path || !realpath(path, watch_path))
		watch_path[0] = 0;
	watch_arm(NULL);
}

/* The bar of the window blue and its title white: the bar is made to show
 * the colour of the window behind it, which nothing else of the window
 * shows (the view of the viewer covers the rest). */
void ui_mac_title_alert(int on)
{
	void *pool = objc_autoreleasePoolPush();
	id app = MSG0(id, objc_getClass("NSApplication"), "sharedApplication");
	id windows = app ? MSG0(id, app, "windows") : NULL;
	unsigned long n = windows ? MSG0(unsigned long, windows, "count") : 0;
	if (n > 0)
	{
		id window = MSG1(id, windows, "objectAtIndex:", unsigned long, 0);
		id color, look = NULL;
		if (on)
		{
			color = ((id (*)(id, SEL, CGFloat, CGFloat, CGFloat, CGFloat))objc_msgSend)((id)objc_getClass("NSColor"),
				sel_registerName("colorWithSRGBRed:green:blue:alpha:"), 0.10, 0.39, 0.85, 1.0);
			look = MSG1(id, objc_getClass("NSAppearance"), "appearanceNamed:", id, ns_string("NSAppearanceNameDarkAqua"));
		}
		else
			color = MSG0(id, objc_getClass("NSColor"), "windowBackgroundColor");
		MSG1(void, window, "setTitlebarAppearsTransparent:", BOOL, on ? YES : NO);
		MSG1(void, window, "setBackgroundColor:", id, color);
		MSG1(void, window, "setAppearance:", id, look);
	}
	objc_autoreleasePoolPop(pool);
}

#else

void ui_mac_watch_file(const char *path, void (*changed)(void))
{
}

void ui_mac_title_alert(int on)
{
}

void ui_mac_init_input(void)
{
}

void ui_mac_discard_marked_text(void)
{
}

void ui_mac_filter_stderr(void)
{
}

void ui_mac_init_app(void)
{
}

void ui_mac_init_menus(void)
{
}

void ui_mac_note_document(const char *path)
{
}

void ui_mac_spawn_viewer(const char *path)
{
}

#endif

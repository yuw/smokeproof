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
	High resolution screens.

	On a Mac with a Retina screen a window measures in points, and a point
	is two pixels across. The system's GLUT gives a window a surface of one
	pixel per point unless the surface is asked to have the best
	resolution, and what is drawn is then stretched to twice its size.
	Here it is asked. (That the program may ask at all is said by the
	Info.plist linked into the viewer: see Makerules.)

	The viewer draws in pixels and GLUT speaks in points: the sizes and
	places of windows, and where the mouse is. ui_pixels_per_point
	converts between the two, and the ui_glut_ and ui_..._window functions
	below are GLUT's, in pixels. ui_density is how much finer the screen
	is than an ordinary one, which the size of the interface and the
	resolution of the page follow. Both are 1 everywhere else.

	Written against the Objective-C runtime, in C, like the rest of the
	viewer. SMOKEPROOF_NO_HIDPI=1 in the environment turns all of this off.
*/

#include "gl-app.h"

#include <stdlib.h>

float ui_pixels_per_point = 1;
float ui_density = 1;

#if defined(__APPLE__)

#include <objc/runtime.h>
#include <objc/message.h>
#include <CoreGraphics/CoreGraphics.h>

static id msg_id(id obj, const char *sel)
{
	return ((id (*)(id, SEL))objc_msgSend)(obj, sel_registerName(sel));
}

static CGFloat msg_float(id obj, const char *sel)
{
	return ((CGFloat (*)(id, SEL))objc_msgSend)(obj, sel_registerName(sel));
}

static CGRect msg_rect(id obj, const char *sel)
{
#if defined(__x86_64__) || defined(__i386__)
	return ((CGRect (*)(id, SEL))objc_msgSend_stret)(obj, sel_registerName(sel));
#else
	return ((CGRect (*)(id, SEL))objc_msgSend)(obj, sel_registerName(sel));
#endif
}

static int hidpi_enabled = 0;

/* The window GLUT made: the only one there is when this is first asked. */
static id glut_window(void)
{
	static id window = NULL;
	if (!window)
	{
		id app = msg_id((id)objc_getClass("NSApplication"), "sharedApplication");
		id windows = app ? msg_id(app, "windows") : NULL;
		unsigned long n = windows ? ((unsigned long (*)(id, SEL))objc_msgSend)(windows, sel_registerName("count")) : 0;
		if (n > 0)
			window = ((id (*)(id, SEL, unsigned long))objc_msgSend)(windows, sel_registerName("objectAtIndex:"), 0);
	}
	return window;
}

/* Before there is a window: what the main screen has. */
float ui_screen_density(void)
{
	id screen;
	CGFloat s;
	if (getenv("SMOKEPROOF_NO_HIDPI"))
		return 1;
	screen = msg_id((id)objc_getClass("NSScreen"), "mainScreen");
	s = screen ? msg_float(screen, "backingScaleFactor") : 1;
	return s >= 1 ? (float)s : 1;
}

void ui_enable_hidpi(void)
{
	id window = glut_window();
	id view = window ? msg_id(window, "contentView") : NULL;
	if (getenv("SMOKEPROOF_NO_HIDPI"))
		return;
	if (view && class_respondsToSelector(object_getClass(view), sel_registerName("setWantsBestResolutionOpenGLSurface:")))
	{
		((void (*)(id, SEL, BOOL))objc_msgSend)(view, sel_registerName("setWantsBestResolutionOpenGLSurface:"), YES);
		hidpi_enabled = 1;
		ui_hidpi_surface_changed();
	}
}

/* How many of the pixels the viewer draws lie in an inch of the screen that
 * the window is on, from the size the screen says it has. The width is used:
 * the larger a length, the less its rounding matters. 0 if not known. */
float ui_screen_ppi(void)
{
	id window = glut_window();
	id screen = window ? msg_id(window, "screen") : NULL;
	id desc, key, number;
	unsigned int display;
	CGSize mm;
	CGRect frame;

	if (!screen)
		screen = msg_id((id)objc_getClass("NSScreen"), "mainScreen");
	if (!screen)
		return 0;
	desc = msg_id(screen, "deviceDescription");
	key = ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), "NSScreenNumber");
	number = desc ? ((id (*)(id, SEL, id))objc_msgSend)(desc, sel_registerName("objectForKey:"), key) : NULL;
	if (!number)
		return 0;
	display = ((unsigned int (*)(id, SEL))objc_msgSend)(number, sel_registerName("unsignedIntValue"));
	mm = CGDisplayScreenSize(display);
	frame = msg_rect(screen, "frame");
	if (mm.width <= 0 || frame.size.width <= 0)
		return 0;
	return (float)(frame.size.width * ui_pixels_per_point / (mm.width / 25.4));
}

/* The surface has changed: tell the OpenGL context, or it goes on drawing
 * into a surface of the old size, which shows as a picture in one corner. */
void ui_hidpi_surface_changed(void)
{
	id context;
	if (!hidpi_enabled)
		return;
	context = msg_id((id)objc_getClass("NSOpenGLContext"), "currentContext");
	if (context)
		((void (*)(id, SEL))objc_msgSend)(context, sel_registerName("update"));
}

/* How fine the screen under the window is, and how many pixels the surface
 * has for each of the points that GLUT says the window is wide. The second
 * is measured, not taken for granted, from the size of the surface. */
int ui_measure_hidpi(int glut_w, int glut_h, float *density, float *pixels_per_point)
{
	id window = glut_window();
	id view = window ? msg_id(window, "contentView") : NULL;
	CGFloat s;
	CGRect bounds;

	*density = *pixels_per_point = 1;
	if (!hidpi_enabled || !view)
		return 0;

	s = msg_float(window, "backingScaleFactor");
	if (s < 1)
		s = 1;
	*density = (float)s;

	bounds = msg_rect(view, "bounds");
	if (glut_w > 0 && bounds.size.width > 0)
	{
		/* The surface is the bounds of the view times the scale. */
		float r = (float)(bounds.size.width * s) / glut_w;
		*pixels_per_point = r > 1.25f ? (float)s : 1;
	}
	return 1;
}

#else

float ui_screen_density(void)
{
	return 1;
}

float ui_screen_ppi(void)
{
	int w = glutGet(GLUT_SCREEN_WIDTH);
	int mm = glutGet(GLUT_SCREEN_WIDTH_MM);
	if (w <= 0 || mm <= 0)
		return 0;
	return w * 25.4f / mm;
}

void ui_enable_hidpi(void)
{
}

void ui_hidpi_surface_changed(void)
{
}

int ui_measure_hidpi(int glut_w, int glut_h, float *density, float *pixels_per_point)
{
	*density = *pixels_per_point = 1;
	return 0;
}

#endif

/* GLUT's, in pixels. */

/* How far the window can grow upwards and downwards on its screen, in
 * pixels of the interface. */
void ui_window_room_v(int *above, int *below)
{
#ifdef __APPLE__
	id window = glut_window();
	id screen = window ? msg_id(window, "screen") : NULL;
	if (window && screen)
	{
		CGRect frame = msg_rect(window, "frame");
		CGRect visible = msg_rect(screen, "visibleFrame");
		*above = (int)((visible.origin.y + visible.size.height - (frame.origin.y + frame.size.height)) * ui_pixels_per_point);
		*below = (int)((frame.origin.y - visible.origin.y) * ui_pixels_per_point);
	}
	else
#endif
	{
		int y = ui_glut_get(GLUT_WINDOW_Y);
		int h = ui_glut_get(GLUT_WINDOW_HEIGHT);
		int full = ui_glut_get(GLUT_SCREEN_HEIGHT);
		*above = y;
		*below = full > 0 ? full - (y + h) : 0;
	}
	if (*above < 0) *above = 0;
	if (*below < 0) *below = 0;
	/* For testing a screen with little room: so many pixels below, none above. */
	if (getenv("SMOKEPROOF_PANEL_ROOM"))
	{
		*above = 0;
		*below = fz_mini(*below, atoi(getenv("SMOKEPROOF_PANEL_ROOM")));
	}
}

/* The left and the right edge of the screen the window is on, in the
 * coordinates of GLUT_WINDOW_X and in pixels of the interface. With two
 * screens side by side, the second one does not start at zero. Returns
 * zero when the system does not say. */
int ui_window_span_h(int *x0, int *x1)
{
#ifdef __APPLE__
	id window = glut_window();
	id screen = window ? msg_id(window, "screen") : NULL;
	if (window && screen)
	{
		CGRect visible = msg_rect(screen, "visibleFrame");
		*x0 = (int)(visible.origin.x * ui_pixels_per_point + 0.5f);
		*x1 = (int)((visible.origin.x + visible.size.width) * ui_pixels_per_point + 0.5f);
		return *x1 > *x0;
	}
#endif
	*x0 = *x1 = 0;
	return 0;
}

int ui_glut_get(int what)
{
	int v = glutGet(what);
	switch (what)
	{
	case GLUT_WINDOW_X:
	case GLUT_WINDOW_Y:
	case GLUT_WINDOW_WIDTH:
	case GLUT_WINDOW_HEIGHT:
	case GLUT_SCREEN_WIDTH:
	case GLUT_SCREEN_HEIGHT:
		return (int)(v * ui_pixels_per_point + 0.5f);
	}
	return v;
}

/* SmokeProof: the window and its picture change on the screen together.
 *
 * When the viewer asks for another size of its window, the screen gets the
 * new frame of the window a refresh or two after the first picture that
 * was drawn for it, and shows that picture squeezed or stretched into the
 * old frame until then. What makes the two arrive together is to send off
 * what is pending for the window (the frame) before that picture is shown:
 * while it is being sent, the system asks the viewer to draw once more, and
 * the picture drawn then goes to the screen with the frame. The picture
 * that was being drawn when this started is not shown, and none is for a
 * moment afterwards: shown too soon after, it comes before the frame again.
 * Recorded from the screen, the window then goes from the one state to the
 * other with nothing in between. Only for a size that the viewer asked for:
 * a window that the user is dragging is left alone. */
static int reshape_asked = 0; /* when (ms), 0: not asked */
static int swapped_w = 0, swapped_h = 0;
static int swap_sending = 0, swap_sent = 0;
static int swap_held = 0, swap_hold_until = 0;

#define SWAP_HOLD_MS 20

static void on_swap_hold_over(int timer_id)
{
	glutPostRedisplay();
}

/* Is the picture that has just been drawn to be shown now? */
int ui_before_swap(void)
{
#ifdef __APPLE__
	int now = glutGet(GLUT_ELAPSED_TIME);
	if (swap_sending)
	{
		/* Drawn at the request of the system while the frame is
		 * being sent: this is the one that goes with it. */
		swap_sent = 1;
		swapped_w = ui.window_w;
		swapped_h = ui.window_h;
		return 1;
	}
	if (reshape_asked && now - reshape_asked > 500)
		reshape_asked = 0;
	if (reshape_asked && !swap_held && (ui.window_w != swapped_w || ui.window_h != swapped_h))
	{
		Class transaction = objc_getClass("CATransaction");
		if (transaction)
		{
			reshape_asked = 0;
			swap_sending = 1;
			swap_sent = 0;
			((void (*)(id, SEL))objc_msgSend)((id)transaction, sel_registerName("flush"));
			swap_sending = 0;
			if (swap_sent)
			{
				swap_held = 1;
				swap_hold_until = glutGet(GLUT_ELAPSED_TIME) + SWAP_HOLD_MS;
				glutTimerFunc(SWAP_HOLD_MS + 1, on_swap_hold_over, 0);
				return 0;
			}
		}
	}
	if (swap_held)
	{
		if (now < swap_hold_until)
			return 0;
		swap_held = 0;
	}
#endif
	swapped_w = ui.window_w;
	swapped_h = ui.window_h;
	return 1;
}

void ui_reshape_window(int w, int h)
{
	reshape_asked = glutGet(GLUT_ELAPSED_TIME);
	if (!reshape_asked)
		reshape_asked = 1;
	glutReshapeWindow((int)(w / ui_pixels_per_point + 0.5f), (int)(h / ui_pixels_per_point + 0.5f));
}

void ui_position_window(int x, int y)
{
	glutPositionWindow((int)(x / ui_pixels_per_point + 0.5f), (int)(y / ui_pixels_per_point + 0.5f));
}

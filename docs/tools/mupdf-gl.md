% SMOKEPROOF-GL(1) | SmokeProof manual
% MuPDF is Copyright 2004-2026 Artifex Software
% June 3, 2026

# smokeproof-gl

## NAME
smokeproof-gl, smokeproof - document viewer using OpenGL

## SYNOPSIS

> **smokeproof-gl** [*options*] *document* [*page*]

## SMOKEPROOF

**smokeproof-gl** is the viewer of SmokeProof, a fork of MuPDF. It is MuPDF's
**mupdf-gl** under another name, with the changes that are marked (SmokeProof)
in this page. **smokeproof** is a shorter name of the same program.

## DESCRIPTION

The smokeproof-gl viewer can show PDF, XPS, CBZ, EPUB, & FB2 documents as
well as typical image formats including SVG.

## OPTIONS

The options are:

**-p** *password*
: The password needed to open a password protected PDF file.

**-c** *profile.icc*
: Load an ICC profile to use for display (default is sRGB).

**-r** *resolution*
: Set the initial zoom level, specified as DPI. The default value is 72.

**-W** *width*
: Set the page width in points for EPUB layout.

**-H** *height*
: Set the page height in points for EPUB layout.

**-S** *size*
: Set the default font size in points for EPUB layout.

**-U** *stylesheet*
: Specify a CSS file containing user styles to load for EPUB layout.

**-X**
: Ignore publisher styles for EPUB layout.

**-J**
: Disable Javascript in PDF forms.

**-A** *level*
: Set anti-aliasing level or pixel rendering rule.

	- 0: off.
	- 2: 4 levels.
	- 4: 16 levels.
	- 8: 256 levels.
	- 9: using centre of pixel rule.
	- 10: using any part of a pixel rule.

**-I**
: Start in inverted color mode.

**-B** *hex-color*
: Set black tint color (default `303030`).

**-C** *hex-color*
: Set white tint color (default `FFFFF0`).

**-Y** *factor*
: Set UI scaling factor (default calculated from screen DPI).

**-P**
: (SmokeProof) Start with the page at its actual size, as the **P** key does.

**-O**
: (SmokeProof) Show the panel of the two versions from the start, as the
**O** key does. The versions are compared without it as well: after **r** on
a file that has changed, **Tab** shows the version that was opened first and
the present one in turn, and the panel comes with it. See The Original Version
below. `SMOKEPROOF_COMPARE=1` in the environment does the same.

**-D** *ppi*
: (SmokeProof) The resolution of the screen in pixels per inch, used for the actual
size in place of what the screen reports: the number of pixels across the
screen divided by its width in inches.

**-b** *box*
: (SmokeProof) Start with the page boxes outlined, as the **B** key does: `all`, or
one of `TrimBox`, `CropBox`, `BleedBox`, `ArtBox` and `MediaBox`. In MuPDF this
option cut the page down to the box; here the whole page is shown and the box
is a line over it.

**-L** *language*
: Set the language of the interface (SmokeProof): `ja` for Japanese, `en` for
English. Without this option the interface is in Japanese in a Japanese
environment and in English everywhere else. The environment is Japanese when
`LC_ALL` or `LC_MESSAGES` names Japanese; when neither is set, when the first
of the preferred languages of the system is Japanese (macOS) or the language
of the user interface is Japanese (Windows); and failing those, when `LANG`
names Japanese. Names that belong to PDF, such as the types of annotations,
are not translated. `SMOKEPROOF_LANG_DEBUG=1` in the environment has the viewer
say on standard error which texts have no Japanese translation yet.

**-R** *options*
: Reflow the text of the pages as an e-book would, with these text extraction
options, for example `-R dehyphenate,preserve-images`.

**\-\-external-access**
: Let the document reach files in its own directory, for external resources.

**-f**
: Start in fullscreen mode.

*page*
: The initial page number to show.

## Examples

To open the viewer with a file browser, just start it:

	smokeproof-gl

To open a specific file, in inverted color mode, on page 10:

	smokeproof-gl -I mupdf_explored.pdf 10

## Typing Text

On macOS the text fields of the viewer (SmokeProof) take text from the input method
of the system, so that Japanese and other composed text can be typed into the
search field, a form or an annotation; the text being composed is shown
underlined at the caret. Outside a text field the keys are the commands of the
viewer, whatever the input method is. Set `SMOKEPROOF_NO_IME=1` in the environment
to have the keys go to GLUT alone, as before.

When its window first comes to the front, macOS writes a line to the standard
error of every program started from a terminal ("error messaging the mach port
for IMKCFRunLoopWakeUpReliable"). When a dotted line is first drawn, around
an annotation that is selected, OpenGL writes three more, which begin with
"FALLBACK (log once):". The viewer takes those lines, and nothing else, out
of what is written to standard error while it runs. Set
`SMOKEPROOF_KEEP_STDERR=1` to leave standard error alone.

To see a panel scroll on a screen that has room for all of it, set
`SMOKEPROOF_PANEL_ROOM` to the number of pixels the window may grow by
downwards; it is then taken to have no room above.

## High Resolution Screens

On macOS the viewer (SmokeProof) draws at the full resolution of a Retina screen:
the page and the text of the interface are rendered with two pixels to the
point, not rendered at one and stretched. A window dragged to a screen of
another resolution follows it. Set `SMOKEPROOF_NO_HIDPI=1` in the environment to
get the old behavior, and `SMOKEPROOF_HIDPI_DEBUG=1` to have the viewer say on
standard error what it found.

## Mouse Bindings

The middle mouse button (scroll wheel button) pans the document view.

The right mouse button selects a region and copies the marked text to
the clipboard.

The wheel scrolls, and zooms with Control held down. Over a panel it scrolls
the panel, or the list in it that the mouse is on and that has something to
scroll.

On macOS two fingers on a trackpad scroll as well (SmokeProof), by as much as
the fingers move, and zoom with Control held down. Set
`SMOKEPROOF_NO_TRACKPAD=1` in the environment to leave the trackpad to GLUT,
which does nothing with it, and `SMOKEPROOF_SCROLL_DEBUG=1` to have the viewer
say on standard error what each scroll of the trackpad sent.

## Key Bindings

Several key bindings can take a number argument entered before the key,
to modify the command. For example, to zoom to 150 dpi, type "150z".

| Key   | Action |
|-------|--------|
| F1	| Display help.	|
| i	| Show document information.	|
| o	| Show document outline.	|
| u	| Show the undo history.	|
| Y	| Show the list of layers.	|
| L	| Highlight links.	|
| F	| Highlight form fields.	|
| x	| Show the coordinates of the mouse.	|
| \` or F12	| Show the JavaScript console.	|
| a	| Show annotation editor. A click on an annotation opens it too. Like the inspection panel, it does not cover the page (SmokeProof): the window grows wider to the right and shrinks back when the panel closes. A window that is not as tall as what the panel holds grows downwards as well (and is moved up when there is no room below), while the page stays where it was, as large as it was; what the screen has no room for is reached by scrolling the panel, with the wheel or its scrollbar. The same holds for the inspection panel. The button at the top of the panel, or Esc, closes it.	|
| R	| Show the redaction editor, in the panel on the right.	|
| D	| Show the inspection panel (SmokeProof). The window grows wider to the right to make room for it, so that the panel does not cover the page, and shrinks back when the panel closes. Its menu chooses what to inspect: the elements drawn at a point clicked on the page (choose a glyph of a text element to see its outline and control points), the print checks or the fonts of the page, the structure of the document as a tree of objects, or a search of the objects and content streams of the whole document.	|
| s	| Show the settings of the interface (SmokeProof): the colors, dark (the default) or light; the size of the text, from 11 to 24 points; the font for Latin text and the font for Japanese text, from the fonts the system has. A change is seen at once and is kept in the file .smokeproof.settings in the home directory, or in the file that SMOKEPROOF_SETTINGS names. "Back to the defaults" undoes them all. The panel is on the right of the page, as the others are.	|
| B	| Outline the page boxes (SmokeProof): all of them, then TrimBox, CropBox, BleedBox, ArtBox and MediaBox one at a time, then none. The page boxes are shown as lines over the whole page, which is drawn to the edge of its MediaBox and not cut down to a box: TrimBox in green, CropBox in yellow, BleedBox in blue, ArtBox in red, MediaBox in black. A box that lies exactly on another is dashed, so that both colors show, and a box that the page does not set has no line. A panel to the right of the page names the boxes shown, with their sizes in millimeters and their coordinates as the file has them, and the name of a size that is a standard one (A4, ISO B5, JIS B5, ISO C5: the B series differs between ISO and JIS, so its name says which); the window grows wider to the right to make room for it, so that the panel does not cover the page, and taller when it is not as tall as the list of boxes, while the page stays as it is; where the screen has no room, the panel scrolls. The button at the top of the panel, or Esc, takes the lines and the panel away; B then starts from all the boxes again.	|
| X	| Show the boxes of the characters and of the figures (SmokeProof): the page and the boxes, the boxes only, then none. Every character has its box, so that it can be seen how the characters are set. A panel on the right says what the colors are and how many boxes there are: the body of the characters in blue, their ink bounds in magenta, the images in green, the paths in orange. The body is taken from what the file says. Along the line, both the place and the width are the file's own (the widths W and DW, without the space added between characters; for a font in vertical writing mode, the advance and the origin for vertical setting of W2 and DW2). Across the line a PDF has no measure for a single character, so the height is decided for each font. A font of Chinese, Japanese or Korean (its character collection says so, or it is used for such characters on the page) has the em square: the one of DW2 when the font has it, else from Descent to Ascent of the font descriptor when they are one em apart, else 0.88 above the baseline and 0.12 below. Any other font has a body of one em too, as tall as the size of the type (Ascent and Descent are not used for the height: they are the lines of the ascenders and descenders in some files and measures for the spacing of the lines in others, from 0.9 to 1.6 em). Where that em stands on the baseline is said by the table OS/2 of the embedded font, when it has one and its typographic ascender and descender are one em apart; else the em is divided above and below the baseline as Ascent is to Descent. The panel says for how many fonts each was done. Bodies that touch share a line. The boxes follow zoom and rotation, and Tab changes them with the version.	|
| K	| While the boxes are shown: the boxes of the characters are their bodies, their ink bounds, or both (SmokeProof). The body at first.	|
| V	| While the boxes are shown: show or hide the boxes of the paths (SmokeProof). They are hidden at first.	|
| P	| Show the page at its actual size (SmokeProof): 10 cm of the page is 10 cm of the screen, worked out from the size that the screen reports for itself, or from the resolution given with **-D**. The title of the window says the resolution used. A window moved to another screen follows that screen; any other change of zoom ends the mode, and **P** again goes back to the zoom there was before.	|
| d	| Show two pages side by side, as the open book has them (SmokeProof): an even page and the odd page after it, and the first page alone on its side. Pages are counted from the first page of the file. The title of the window names the two pages, from left to right. One of them is the page that everything else works on (the selection, the panels, the boxes of the characters); a click on the other page makes it that one. The page boxes are drawn on both, and both show the version opened first when that one is shown. The keys that go forward and backward go by pairs, and the keys that fit the page fit the pair. A window that is as wide as the page becomes as wide as the two pages, and moves so that the page stays where it is on the screen; the window and its picture change on the screen together. **d** again shows one page.	|
| M	| While two pages are shown (SmokeProof): put the odd pages on the right, as in a book bound on the left, or on the left, as in a book bound on the right. The viewer remembers which.	|
| r	| Reload document, after the file has changed. The page, the history and the marks stay as they are (SmokeProof). Until then a PDF file that is written again stays readable as it was: the viewer reads a copy that it made when it read the file (a clone on APFS, taken off the disk as soon as it is open), and on macOS the title of the window says that the file has been written again, its bar blue with white letters (the system tells the viewer; no timer looks at the file). Set `SMOKEPROOF_TIME_DEBUG=1` in the environment to have the viewer say on standard error how long the steps of opening, reloading and drawing take.	|
| \[tab\]	| After **r** on a file that has changed: the version that was opened first and the present one in turn, at the same place, zoom and rotation (SmokeProof). The panel on the right, which comes with the first Tab, says which is shown; Escape goes back to the new one. The original version stays the one the viewer was started with. No option is needed (up to 0.3.15 it was **-O**).	|
| O	| Show or hide the panel of the two versions (SmokeProof). Hiding it goes back to the new version. Whether it is shown is remembered with the settings of the interface.	|
| S	| Save document (only for PDF).	|
| q	| Quit viewer.	|
| \<	| Decrease E-book font size.	|
| \>	| Increase E-book font size.	|
| \[number\] \< or \>	| Set the font size of an e-book.	|
| I	| Toggle inverted color mode.	|
| C	| Toggle tinted color mode.	|
| E	| Toggle ICC color management.	|
| e	| Toggle spot color emulation.	|
| c	| Toggle between the style sheet of the document and that of the user, in an e-book.	|
| A	| Toggle anti-aliasing.	|
| \[number\] A	| Set the anti-aliasing level.	|
| f	| Toggle fullscreen.	|
| w	| Shrinkwrap window to fit page.	|
| W	| Fit page width to window.	|
| H	| Fit page height to window.	|
| Z	| Fit page size to window.	|
| \[number\] z	| Set zoom resolution in DPI.	|
| +	| Zoom in.	|
| -	| Zoom out.	|
| \[	| Rotate counter-clockwise.	|
| \]	| Rotate clockwise.	|
| arrow keys or h, j, k, l	| Pan page in small increments.	|
| b	| Smart move one screenful backward.	|
| \[space\]	| Smart move one screenful forward.	|
| \[comma\] or \[page up\]	| Go one page backward.	|
| \[period\] or \[page down\]	| Go one page forward.	|
| \[number\] b, \[space\], \[comma\], \[period\]	| Do that many times.	|
| \[number\] g	| Go to page number.	|
| G	| Go to last page.	|
| m	| Save current page to navigation history.	|
| t	| Go back in navigation history.	|
| T	| Go forward in navigation history.	|
| Alt+Left, Alt+Right	| The same as t and T.	|
| \[number\] m	| Save current page in numbered bookmark.	|
| \[number\] t	| Go to numbered bookmark.	|
| /	| Start searching forward.	|
| ?	| Start searching backward.	|
| n	| Continue searching forward. After the last page the search goes on from the first one, and stops at the page it started from when there is nothing else. A search that finds nothing says so at the top of the window, until the next key; while it searches the viewer shows nothing, unless the search takes more than a second (SmokeProof).	|
| N	| Continue searching backward. Before the first page the search goes on from the last one (SmokeProof).	|
| \[escape\]	| Back to the window alone (SmokeProof): clear the search, deselect the annotation, close the panels on the right, the page boxes, and the boxes of the characters and figures; show the new version, when the old one is shown (the panel of the two versions stays).	|

In a text field (the search field, a form, an annotation):

| Key   | Action |
|-------|--------|
| arrow keys, Home, End	| Move the caret; with Shift, select.	|
| Control+Left, Control+Right	| Move by a word.	|
| Control+A, Control+E	| To the start and to the end of the text.	|
| Control+W	| Delete the word before the caret, or the selection.	|
| Control+U	| Delete everything.	|
| Control+C, Control+X, Control+V	| Copy, cut, paste (the clipboard of the system).	|
| Return, \[escape\]	| Accept (a new line in a field of several lines); cancel.	|

## Files

The viewer (SmokeProof) keeps the page last shown of every document, with its
navigation history and bookmarks, in `.smokeproof.history` in the home
directory (in `$XDG_CACHE_HOME`, if that is set), and opens a document where
it was left. `SMOKEPROOF_HISTORY` in the environment names another file. As
long as that file is not there, the viewer starts from `.mupdf.history`, the
file of MuPDF's viewer, which it shared up to SmokeProof 0.3.10; it does not
write to it.

The settings of the interface are in `.smokeproof.settings` in the home
directory, or in the file that `SMOKEPROOF_SETTINGS` names.

## The Original Version

To show the version that was opened first after the file has been written
again, the viewer (SmokeProof) keeps a copy of the file as it is opened:
`opened-first-`*process id* in `.cache/smokeproof` in the home directory (in
`$XDG_CACHE_HOME/smokeproof`, if that is set), beside the accelerator files.
On APFS, the file system of macOS, the copy is a clone: it takes no room on
the disk until the file is written again, and from then on the size of the
old file. Elsewhere it is an ordinary copy, made when the file is opened. The
copy is removed when the viewer quits; one that was left behind by a viewer
that did not quit in the ordinary way is removed by the next viewer that
starts. The original version is opened from the copy only when a reload finds that
the file has changed.

## The Application

On macOS the viewer (SmokeProof) is also an application, `SmokeProof.app`:
the same program, with an icon and a menu bar. A document is opened with it
from the Finder, by a drop on its icon, with `open -a SmokeProof file.pdf`,
or from File > Open... and File > Open Recent; started without a document, it
asks for one. Each document is shown by a viewer of its own: a second
document starts another process, and the Dock shows an icon for each.

The entries of the menu bar do what the keys do: File has Open...
(Command+O), Open Recent, Reload (Command+R), Document Information
(Command+I) and Close (Command+W); View has the panels and the ways to fit
the page; Help has the keys. Settings... (Command+,) is the panel of the
**s** key. Quit (Command+Q) and Close quit the way **q** does. Open Recent is
the list that macOS keeps for the application; a viewer whose history is in
a file of its own (`SMOKEPROOF_HISTORY`) adds nothing to it.

`SMOKEPROOF_SPAWN_DEPTH` in the environment is set by the viewer itself: how
many viewers have started one another in a line. Past 16 no further viewer is
started.

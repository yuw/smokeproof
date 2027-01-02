# SmokeProof

SmokeProof is a PDF viewer (`smokeproof`, and `SmokeProof.app` on macOS) and a
set of command-line tools (`sptool`), for proofing typeset PDFs: page boxes,
the boxes of every character, the old and the new version in turn, fonts,
drawing commands, print checks. It is a fork of [MuPDF](https://mupdf.com/),
and speaks English and Japanese.

SmokeProofは，PDFビューアー（`smokeproof`，macOSでは`SmokeProof.app`も）とコマンドラインツール
（`sptool`）の一式で，[MuPDF](https://mupdf.com/)のフォークである．組版したPDFの校正のための
もので，ページボックス，文字1つずつの枠，新旧の版の切り替え，フォント，描画命令，印刷用の
チェックを調べる機能を持つ．表示と出力は日本語と英語に対応する．
日本語版のREADMEは[README.ja.md](README.ja.md)にある．

SmokeProof was called BiPDF up to version 0.2.7. Its commands were `bipdf`
and `bitool` then, and are `smokeproof` and `sptool` now; the environment
variables that began with `BIPDF_` begin with `SMOKEPROOF_`.

SmokeProof is not affiliated with or endorsed by Artifex Software, Inc., the
developers of MuPDF. MuPDF's own README is kept unchanged in this repository
as [`README.MuPDF`](README.MuPDF).

## What is different from MuPDF

SmokeProof follows MuPDF closely. So far it differs in these points. The complete
list of modifications, with their dates and the files they touch, is in
[`CHANGES.SmokeProof`](CHANGES.SmokeProof).

- **Glyphs are no longer drawn huge with FreeType 2.15.0.** FreeType 2.15.0
  wrongly treats some transformation matrices as degenerate, for example a 45
  degree rotation combined with a flip, and replaces them with the identity.
  MuPDF built against that FreeType then draws the affected text untransformed:
  huge and unrotated. SmokeProof transforms the glyph outlines itself, so it does
  not depend on that check.
- **Its own names and version number.** See below.
- **Files it writes say SmokeProof.** The Producer of a PDF written by SmokeProof is
  `SmokeProof 0.6.2 (a fork of MuPDF 1.29.0)`, so that such files are not taken for
  MuPDF's.

## Looking inside a PDF

SmokeProof can show how a PDF is put together, in the spirit of
[PDF Analyzer](https://github.com/doraTeX/PDFAnalyzer):

```sh
sptool inspect commands -a 160,170 document.pdf 3   # what is drawn at a point
sptool inspect check document.pdf                   # print checks
sptool inspect fonts -g document.pdf                # fonts and the glyphs used
sptool inspect glyph -o glyph.svg document.pdf 19 985   # a glyph's outline
sptool inspect tree document.pdf                    # the object structure
sptool inspect search document.pdf TrimBox          # find text in the objects
```

In the viewer, press `D` to open the inspection panel. Choose in its menu
what to inspect:

- **Elements at a point**: click the page, and the panel lists what is drawn
  there, topmost first, and marks the chosen element on the page. Choose a
  glyph of a text element to see its outline and control points.
- **Print checks** and **Fonts of the page**, for the page shown.
- **Structure of the document**: the objects as a tree that opens node by node.
- **Search the document**: find text in the objects and the content streams;
  choosing a match shows the object, or goes to the page and shows the line.

See `man sptool-inspect`.

## Language

The viewer's interface is in Japanese in a Japanese environment and in English
everywhere else. To choose the language yourself, start it with `-L`:

```sh
smokeproof-gl -L en document.pdf    # English
smokeproof-gl -L ja document.pdf    # Japanese
```

The option wins over the environment. Without it, `LC_ALL` and `LC_MESSAGES`
are asked first, then the system (on macOS, the first of the preferred
languages), then `LANG`.

`sptool` follows the same rule for what it writes: the list of commands, their
usage texts, their messages and the reports meant for a person to read, such
as those of `info`, `sign` and `inspect`. Its option stands before the command,
because some commands have an option `-L` of their own:

```sh
sptool -L en info document.pdf    # English
sptool -L ja draw                 # the usage of draw, in Japanese
```

A script that reads the output should pass `-L en`, so that the output does
not depend on where the script runs. Output that has a form of its own is the
same in both languages: XML, PDF objects, HTML, the text of a document.
Messages of the library itself, which start with `error:` or `warning:`, are
mostly in English.

## Commands

| Command | Description |
|---|---|
| `smokeproof` | The viewer (the same program as `smokeproof-gl`) |
| `smokeproof-gl` | The viewer (MuPDF's `mupdf-gl`) |
| `sptool` | The command-line tool (MuPDF's `mutool`) |

They are used exactly like their MuPDF counterparts:

```sh
smokeproof document.pdf
sptool draw -r 300 -o page-%d.png document.pdf
```

The manual pages have the same names: `man smokeproof`, `man sptool`,
`man sptool-draw`. The usage texts and the manual pages say `sptool` and
`smokeproof-gl` too.

## sptool at a glance

`sptool <command> [options] file ...`. Run a command without arguments to see
all of its options, or read `man sptool-<command>`. *pages* is a list such as
`1,3,5-9` or `2-N` (`N` is the last page).

| Command | What it does |
|---|---|
| `draw` | Render pages to images (PNG, PNM, …), to vector formats (SVG, PDF) or to text |
| `convert` | The same conversion, with simpler options |
| `clean` | Rewrite a PDF: repair, compress or decompress, remove unused objects, encrypt or decrypt, keep only some pages |
| `merge` | Join pages of several PDFs into a new one |
| `poster` | Split large pages into tiles |
| `trim` | Cut the contents of pages down to a page box |
| `recolor` | Convert a PDF to gray, RGB or CMYK |
| `bake` | Turn forms and annotations into ordinary page contents |
| `create` | Make a PDF from text files that hold content streams |
| `extract` | Take the fonts and images out of a PDF |
| `info` | List the fonts, images and other resources the pages use |
| `pages` | Show the boxes and rotation of the pages |
| `show` | Print objects and streams of a PDF |
| `inspect` | Look inside a PDF (SmokeProof): see “Looking inside a PDF” above |
| `grep` | Search the text of documents |
| `sign` | Verify, clear or make digital signatures |
| `audit` | Report what the bytes of a PDF are used for, as HTML |
| `trace` | Print the drawing calls of pages as XML |
| `run` | Run a JavaScript script that uses the MuPDF API |

```sh
# Pages to images, and to text
sptool draw -r 300 -o page-%d.png document.pdf        # every page at 300 dpi
sptool draw -r 300 -o page-%d.png document.pdf 1-2    # pages 1 and 2 only
sptool draw -o page3.svg document.pdf 3               # one page as SVG
sptool draw -F txt -o text.txt document.pdf           # the text

# Rewriting
sptool clean -gggg -z document.pdf small.pdf          # remove what is unused, compress
sptool clean -d document.pdf readable.pdf             # decompress, to read in an editor
sptool clean document.pdf part.pdf 2-3                # keep pages 2 and 3
sptool merge -o all.pdf a.pdf b.pdf 1-3               # a.pdf, then pages 1-3 of b.pdf
sptool trim -b TrimBox -o trimmed.pdf document.pdf    # cut down to the TrimBox
sptool recolor -c gray -o gray.pdf document.pdf       # to grayscale

# Looking
sptool info -F document.pdf                           # the fonts
sptool pages document.pdf                             # the page boxes
sptool show document.pdf trailer                      # the trailer
sptool show document.pdf pages/1                      # the object of page 1
sptool show -b document.pdf 14                        # the stream of object 14, decoded
sptool grep -n pattern document.pdf                   # text, with page numbers
sptool extract document.pdf                           # fonts and images, into this folder
```

## The viewer

```sh
smokeproof [options] document [page]
```

Started without a document, it shows a file browser.

| Option | Meaning |
|---|---|
| `-p password` | The password of the document |
| `-r dpi` | Resolution to show the pages at |
| `-b box` | Outline page boxes from the start: `all`, `TrimBox`, `CropBox`, `BleedBox`, `ArtBox` or `MediaBox` |
| `-P` | Start with the page at its actual size, as the `P` key does |
| `-O` | Show the panel of the two versions from the start (key `O`). The versions are compared without it as well: see `Tab` |
| `-D ppi` | The resolution of the screen in pixels per inch, for the actual size, when you have measured it |
| `-c profile` | ICC profile of the display |
| `-A level` | Anti-aliasing level: 0 (none) to 8; 9 and 10 turn smoothing off and paint a pixel when its center, or any part of it, is covered |
| `-I` | Start with inverted colors |
| `-B color`, `-C color` | Black and white of the tinted color mode, as hex (default `303030` and `FFFFF0`) |
| `-f` | Start in fullscreen |
| `-Y factor` | Scale of the interface |
| `-L language` | Language of the interface: `ja` or `en` |
| `-J` | Disable JavaScript in PDF forms |
| `-W`, `-H`, `-S`, `-U`, `-X` | Layout of e-books: page width, page height, font size, user style sheet, no document styles |
| `-R options` | Reflow the text of the pages as an e-book would, with these text extraction options (as in `-R dehyphenate,preserve-images`) |
| `--external-access` | Let the document reach files in its own directory, for external resources |
| `-T file` | Record the changes made to the document in the viewer as a JavaScript script, in this file (for `sptool run`) |
| `-v` | Print the version and exit |

**Page boxes.** `B` draws the page boxes as lines over the whole page; the page
is not cut down to a box. TrimBox is green, CropBox yellow, BleedBox blue,
ArtBox red and MediaBox black. A box that lies exactly on another is dashed, so
that both colors show, and a box the page does not set has no line. A panel to
the right of the page names the boxes shown, with their sizes in millimeters
and their coordinates. Like the other panels it does not cover the page (see
Panels below); its button, or `Esc`, takes the lines and the panel away, and
`B` then starts from all the boxes again. A size that is a standard one is named: `A4`,
`ISO B5`, `JIS B5`, `ISO C5`, with `(landscape)` for one lying on its side. The
A series is the same in ISO and JIS; the B series is not (ISO B5 is 176 × 250 mm,
JIS B5 is 182 × 257 mm), so its name always says which. `sptool inspect check`
names the sizes in the same way.

**Fonts.** The interface sets Japanese in a sans serif and Latin text in a
monospaced font, both taken from the system: Hiragino Sans and Menlo on macOS,
Yu Gothic or Meiryo and Consolas on Windows, Noto Sans CJK and DejaVu Sans Mono
elsewhere. Where one is not installed, a built-in font takes its place.

**Two pages side by side.** `d` shows the pages as the open book has them: an even
page and the odd page after it, and the first page alone on its side. The odd pages
are on the right, as in a book bound on the left; `M` puts them on the left, as in a
book bound on the right, and the viewer remembers which. Pages are counted from the
first page of the file. The window title names the two pages, from left to right. One
of the two is the page that everything else works on (the selection, the panels, the
boxes of the characters): a click on the other page makes it that one. The page boxes
are drawn on both, and with `Tab` both show the version opened first. The keys that
go to the next or the previous page go to the next or the previous pair, and the keys
that fit the page to the window fit the pair. A window that is as wide as the page
becomes as wide as the two pages, and moves so that the page stays where it is on
the screen; the window and its picture change on the screen together.

**Actual size.** `P` shows the page as large as it is on paper: 10 cm of the page
is 10 cm of the screen. The viewer works this out from the size that the screen
reports for itself, and the title of the window says the resolution it used,
as in `actual size (163 ppi)`. A window moved to another screen follows that
screen. Any other change of zoom ends the mode. What a screen reports can be
off by a fraction of a percent; if you measure your screen, give the result
with `-D` (pixels across the screen ÷ its width in inches).

**Typing text.** On macOS the search field and the other text fields take text
from the input method: Japanese can be typed and converted in place, and the
text being composed is shown underlined at the caret. Outside a text field the
keys are the commands of the viewer whatever the input method is, so there is
no need to switch to the alphabet to press `B` or `P`.

**High resolution screens.** On a Mac with a Retina screen the viewer draws the
page and its interface at the full resolution of the screen. Set
`SMOKEPROOF_NO_HIDPI=1` in the environment to turn this off.

**Settings of the interface.** `s` opens a panel that sets how the interface
looks:

- the colors: dark (the default) or light;
- the size of the text, from 11 to 24 points (15 is the default). Buttons,
  fields and panels are as large as their text; the page keeps its size;
- the font for Latin text and the font for Japanese text, each chosen from the
  fonts the system has (on macOS; elsewhere from the few the viewer knows).

A change is seen at once and is kept for the next time, in the file
`.smokeproof.settings` in the home directory (`SMOKEPROOF_SETTINGS` names
another file). "Back to the defaults" in the panel undoes them all; so does
deleting the file. A font that is not there any more is replaced by the
default.

**Panels.** The panels on the right of the page are the inspection panel
(`D`), the panel of annotations (`a`, or a click on an annotation), the panel
of redactions (`R`), the settings of the interface (`s`) and the panel of the
page boxes (`B`). None of them covers the page:

- The window grows wider to the right by the width of the panel. A window
  that would reach past the edge of the screen is moved to the left first.
- A window that is not as tall as what the panel holds grows downwards, and
  is moved up first when there is no room below, so that the panel is seen
  down to its end. The page stays where it was, as large as it was; the
  height that was added is left empty below it.
- Where the screen has no room for the whole panel, the panel scrolls, with
  the wheel over it or with the scrollbar on its right.
- The button at the top of the panel, "Close panel (Esc)", or `Esc`, closes
  it, and the window gets its size and its place back. One `Esc` closes all
  the panels that are open.

**Mouse.** The left button follows links, fills forms and selects annotations
(which opens the panel of annotations).
The middle button (the wheel button) drags the page. The right button selects
text and copies it to the clipboard when it is let go: with Control the
selection grows by whole words, with Control and Shift by whole lines, and
with Shift it is a rectangle. The wheel scrolls; with Control held down it
zooms. Over a panel the wheel scrolls the panel, or the list inside it that
the mouse is on.
On macOS two fingers on a trackpad scroll as well, by as much as the fingers
move, the page or what the mouse is over in a panel; with Control held down
they zoom.

**Keys.** A number typed before a key is its argument: `12g` goes to page 12,
`150z` shows the page at 150 dpi, `3.` goes three pages on. The keys that take
one are `g`, `z`, `m`, `t`, `A`, `<` and `>`, and, as a count of repetitions,
`space`, `b`, `.` and `,`. These are the keys outside a text field; they work
whatever the input method is.

| Key | Action |
|---|---|
| **Moving** | |
| `space`, `b` | Forward and backward by one screenful (*n* times) |
| `.` or Page Down, `,` or Page Up | Next and previous page (*n* pages) |
| `g`, `G`, *n* `g` | First page, last page, page *n* |
| arrow keys, `h` `j` `k` `l` | Scroll a little |
| `m`, `t`, `T` | Remember this place; go back and forward in the places remembered (also Alt+Left and Alt+Right) |
| *n* `m`, *n* `t` | Set and go to bookmark *n* |
| **Zoom and layout** | |
| `+`, `-` | Zoom in and out |
| `z`, *n* `z` | Reset the zoom; show at *n* dpi |
| `W`, `H`, `Z` | Fit the width, the height, the whole page |
| `w` | Make the window fit the page |
| `f` | Fullscreen |
| `[`, `]` | Rotate counter-clockwise and clockwise |
| `B` | Outline the page boxes: all, then TrimBox, CropBox, BleedBox, ArtBox, MediaBox, then none |
| `X` | Show the boxes of the characters and of the figures: the page and the boxes, the boxes only, then none. It is for seeing how the characters are set: every character has its box. A panel on the right says what the colors are and how many boxes there are. The boxes of the characters are blue (the body) and magenta (the ink bounds), those of the images green, those of the paths orange. The body is taken from what the file says. Along the line, both the place and the width are the file's own (the widths `W` and `DW`, without the space added between characters; for a font in vertical writing mode, the advance and the origin for vertical setting of `W2` and `DW2`). Across the line a PDF has no measure for a single character, so the height is decided for each font. A font of Chinese, Japanese or Korean (its character collection says so, or it is used for such characters on the page) has the em square: the one of `DW2` when the font has it, else from `Descent` to `Ascent` of the font descriptor when they are one em apart, else 0.88 above the baseline and 0.12 below. Any other font has a body of one em too, as tall as the size of the type (`Ascent` and `Descent` are not used for the height: they are the lines of the ascenders and descenders in some files and measures for the spacing of the lines in others, from 0.9 to 1.6 em). Where that em stands on the baseline is said by the table `OS/2` of the embedded font, when it has one and its typographic ascender and descender are one em apart; else the em is divided above and below the baseline as `Ascent` is to `Descent`. The panel says for how many fonts each was done. Bodies that touch share a line; where there is space between characters, there are two lines. The boxes follow zoom and rotation, and `Tab` changes them with the version |
| `K` | While the boxes are shown: the boxes of the characters are their bodies, their ink bounds (where the glyph puts ink), or both. The body at first |
| `V` | While the boxes are shown: show or hide the boxes of the paths. They are many on a page with rules, so they are hidden at first |
| `P` | Show the page at its actual size, as large as on paper; again to go back |
| `d` | Two pages side by side, as in the open book; again for one page |
| `M` | While two pages are shown: the odd pages on the right (a book bound on the left), or on the left |
| **Search** | |
| `/`, `?` | Search forward and backward |
| `n`, `N` | Next and previous match. After the last page the search goes on from the first one (before the first page, from the last one), and stops at the page it started from when there is nothing else. A search that finds nothing says so at the top of the window, until the next key; while it searches the viewer shows nothing, unless the search takes more than a second |
| `Esc` | Back to the window alone: clear the search, deselect the annotation, and close the panels on the right, the page boxes, and the boxes of the characters and figures |
| **Panels and information** | |
| `F1` | Help |
| `i` | Information about the document |
| `o` | Outline |
| `D` | Inspection panel (SmokeProof); again to close |
| `a`, `R` | Panel of annotations, panel of redactions; again to close |
| `s` | Settings of the interface: dark or light, the fonts, the size of the text (SmokeProof); again to close |
| `u` | Undo history |
| `Y` | Layers |
| `L`, `F` | Highlight links, form fields |
| `x` | Show the coordinates of the mouse |
| <code>&#96;</code> or `F12` | JavaScript console |
| **Colors** | |
| `I` | Inverted colors |
| `C` | Tinted colors |
| `E` | ICC color management |
| `e` | Emulation of spot colors |
| `A`, *n* `A` | Anti-aliasing on and off; set its level to *n* |
| **Files** | |
| `r` | Reload the document, after the file has changed. The page, the history and the marks stay as they are. Until then a PDF file that is written again stays readable as it was: the viewer reads a copy that it made when it read the file, and on macOS the title of the window says that the file has been written again, its bar blue with white letters (the system tells the viewer; no timer looks at the file) |
| `Tab` | After `r` on a file that has changed: the version that was opened first (OLD) and the present one (NEW) in turn, at the same place, zoom and rotation, so that what has changed is seen to move. A panel on the right, which comes with the first `Tab`, says that versions are being compared and which of the two is shown; nothing is written over the page. `Esc` goes back to the new version. `r` brings the new version up to date and leaves the old one as it is: to compare with another version, quit and open the file again. No option is needed (up to 0.3.15 it was `-O`): the viewer keeps a copy of the file as it is opened, among its cached files (see The original version below), and opens it only when a reload finds the file changed |
| `O` | Show or hide the panel of the two versions. Hiding it goes back to the new version. Whether it is shown is remembered in the settings file |
| `S` | Save (PDF only) |
| `q` | Quit |
| `<`, `>`, *n* `<` | Smaller and larger font, in e-books; set its size to *n* |
| `c` | Turn the document's and the user's style sheets on and off in turn, in e-books |

In a text field (the search field, a form, an annotation, the name of a file):

| Key | Action |
|---|---|
| arrow keys, Home, End | Move the caret; with Shift, select |
| Control+Left, Control+Right | Move by a word |
| Control+A, Control+E | To the start and the end of the text |
| Control+W | Delete the word before the caret, or the selection |
| Control+U | Delete everything |
| Control+C, Control+X, Control+V | Copy, cut, paste (the system clipboard) |
| Return, `Esc` | Accept (in a field of several lines, a new line); cancel |

On macOS a key goes to the input method first, so one that the input method
uses itself (Control+J in SKK, say) does what it does there.

**Environment.**

| Variable | Meaning |
|---|---|
| `LC_ALL`, `LC_MESSAGES`, `LANG` | The language, when `-L` is not given (see Language above) |
| `SMOKEPROOF_NO_HIDPI=1` | Do not draw at the full resolution of a Retina screen |
| `SMOKEPROOF_NO_IME=1` | Do not use the input method: keys go to the viewer alone |
| `SMOKEPROOF_KEEP_STDERR=1` | Leave standard error alone. On macOS the viewer otherwise takes out of it the lines that the system writes for every program: one of the input method, three of OpenGL when an annotation is first selected (see `docs/tools/mupdf-gl.md`) |
| `SMOKEPROOF_SETTINGS=`*file* | Keep the settings of the interface (key `s`) in this file instead of `.smokeproof.settings` in the home directory |
| `SMOKEPROOF_PANEL_ROOM=`*n* | For testing: take the screen to have *n* pixels of room below the window and none above, so that a panel has to scroll |
| `SMOKEPROOF_NO_TRACKPAD=1` | macOS: leave the scrolling of a trackpad to GLUT, as it was before 0.3.8 (it then does nothing) |
| `SMOKEPROOF_SCROLL_DEBUG=1` | macOS: say on standard error what each scroll of a trackpad sent |
| `SMOKEPROOF_HIDPI_DEBUG=1` | Say on standard error what was found out about the screen |
| `SMOKEPROOF_LANG_DEBUG=1` | Say on standard error which texts of the interface have no Japanese translation yet (`untranslated: ...`), as they are shown |
| `SMOKEPROOF_TIME_DEBUG=1` | Say on standard error how long the steps of opening, reloading and drawing take, and what every frame is drawn with |
| `SMOKEPROOF_COMPARE=1` | The same as the option `-O`: show the panel of the two versions from the start |
| `SMOKEPROOF_SPAWN_DEPTH` | Set by the viewer itself, macOS: how many viewers have started one another in a line (a second document is opened by another viewer). Past 16 no further viewer is started, so that a mistake cannot fill the machine with viewers |
| `SMOKEPROOF_HISTORY` | The file in which the places last read are kept, in place of `.smokeproof.history` in the home directory (in `$XDG_CACHE_HOME`, if that is set). As long as that file is not there, the viewer starts from `.mupdf.history`, the file of MuPDF's viewer, which was used up to 0.3.10; it does not write to it |
| `BROWSER` | The program that opens the links that leave the document |

### The original version

To show the version that was opened first after the file has been written
again, the viewer keeps a copy of the file as it is opened:
`opened-first-`*process id* in `~/.cache/smokeproof` (in
`$XDG_CACHE_HOME/smokeproof`, if that is set), beside the accelerator files.
On APFS, the file system of macOS, the copy is a clone: it takes no room on
the disk until the file is written again, and from then on the size of the
old file. On other file systems, and on other platforms, it is an ordinary
copy, made when the file is opened. The copy is removed when the viewer
quits; one that was left behind, by a viewer that did not quit in the
ordinary way, is removed by the next viewer that starts. The original version is
opened from the copy only when a reload finds that the file has changed, so
a viewer that is not used to compare pays nothing else for it.

## The application (macOS)

The viewer is also an application, `SmokeProof.app`: the same program, with
an icon and a menu bar. It is one application for looking at a document and
for comparing versions: there is nothing to choose when it is started.

- **Opening.** A document is opened with the application from the Finder
  ("Open With"), by a drop on its icon, with `open -a SmokeProof file.pdf`,
  or from File > Open... (Command+O) and File > Open Recent. Started without
  a document, it asks for one. It does not make itself the default
  application for PDF.
- **One document, one viewer.** Each document is shown by a viewer of its
  own, a process of its own: a second document starts another one, so the
  Dock shows an icon for each.
- **The menu bar.** File: Open..., Open Recent, Reload (Command+R), Document
  Information (Command+I), Close (Command+W). View: the panels and the ways
  to fit the page, each with its key in its name. Help: the keys (F1). An
  entry does what its key does. Settings... (Command+,) is the panel of key
  `s`. Quit (Command+Q) and Close quit the way `q` does.
- **Open Recent** is the list that macOS keeps for the application, so it is
  also in the menu of the icon in the Dock. A viewer whose history is kept
  in a file of its own (`SMOKEPROOF_HISTORY`) adds nothing to it.
- **The commands are the same program.** `smokeproof` and `smokeproof-gl`
  take the options above; the application takes its settings from the
  settings file.

Homebrew builds the application and puts it in
`$(brew --prefix smokeproof)/SmokeProof.app`. To have it among the
applications:

```sh
ln -sfn "$(brew --prefix smokeproof)/SmokeProof.app" /Applications/SmokeProof.app
```

It is built on the machine, not downloaded, so it is not signed with a
developer's certificate and does not need to be.

## Version

SmokeProof has its own version number, independent of the version of MuPDF it is
based on. The tools print both:

```text
$ sptool -v
sptool version 0.6.2 (a fork of mutool from MuPDF 1.29.0)
```

SmokeProof's version is defined in
[`include/mupdf/smokeproof.h`](include/mupdf/smokeproof.h). `FZ_VERSION` in
`include/mupdf/fitz/version.h` remains the version of the MuPDF release that
SmokeProof is based on.

## Installing with Homebrew

```sh
brew tap yuw/smokeproof
brew trust yuw/smokeproof
brew install yuw/smokeproof/smokeproof
```

To update:

```sh
brew update
brew upgrade smokeproof
```

The viewer is also installed as an application, `SmokeProof.app` (see The
application above).

SmokeProof can be installed next to Homebrew's `mupdf`: the two do not share any
command name. The library and headers are not linked into the Homebrew prefix;
they are in `$(brew --prefix smokeproof)/libexec`.

The tap is at <https://github.com/yuw/homebrew-smokeproof>.

## Building from source

The third-party libraries are git submodules. Their URLs in `.gitmodules` are
relative, as in MuPDF, so in this fork they have to be pointed at
ArtifexSoftware's repositories when they are fetched:

```sh
git clone https://github.com/yuw/smokeproof.git
cd smokeproof
git -c url.https://github.com/ArtifexSoftware/.insteadOf=https://github.com/yuw/ submodule update --init --depth 1
```

Then, on macOS:

```sh
make build=release USE_SYSTEM_GLUT=yes apps
```

This builds `build/release/sptool` and `build/release/smokeproof-gl`, and
`build/release/smokeproof`, a link to the viewer under a shorter name.
`make build=release USE_SYSTEM_GLUT=yes prefix=/some/where install-apps`
installs the three, and `make man` writes the manual pages, `sptool.1`,
`sptool-draw.1`, `smokeproof.1` and so on, to `build/man` (it needs pandoc).
The library and its headers keep MuPDF's names, `libmupdf` and
`include/mupdf`, because they are MuPDF's interface.

`make build=release USE_SYSTEM_GLUT=yes app` makes the application,
`build/release/SmokeProof.app` (see The application above), from the viewer,
`platform/gl/SmokeProof.app.plist` and the icon `platform/gl/SmokeProof.icns`;
`make ... appdir=/some/where install-app` copies it. The icon is drawn in
`platform/gl/smokeproof-icon.svg`; `make app-icon` makes the `.icns` from it
again, with `sptool`, `sips` and `iconutil`.

On Windows, the Visual Studio solution `platform/win32/mupdf.sln` builds
`sptool.exe` and `smokeproof-gl.exe`, from the projects `mutool` and
`mupdf-gl`, which keep their names. This has not been tried: SmokeProof is
developed and tested on macOS.

For other platforms and build options, see MuPDF's build instructions:
<https://mupdf.readthedocs.io/en/latest/guide/install.html>

## Documentation

SmokeProof does not have documentation of its own yet. MuPDF's documentation applies
to it: <https://mupdf.readthedocs.io/en/latest/>

## License

SmokeProof is distributed under the GNU Affero General Public License, version 3 or
(at your option) any later version, the same license as MuPDF. The full text
is in [`COPYING`](COPYING).

MuPDF is Copyright (c) 2006-2026 Artifex Software, Inc.

This program is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

Artifex offers MuPDF under commercial licenses as well. Those do not cover
SmokeProof.

## Reporting problems

Report problems with SmokeProof at <https://github.com/yuw/smokeproof>. If the problem
is with a specific file, please include the file.

Please do not report problems with SmokeProof to the MuPDF developers. If a problem
also occurs with MuPDF itself, it can be reported to MuPDF as described in
[`README.MuPDF`](README.MuPDF).

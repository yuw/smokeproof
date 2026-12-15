# BiPDF

BiPDF is a PDF viewer and a set of command-line tools. It is a fork of
[MuPDF](https://mupdf.com/).

日本語版は[README.ja.md](README.ja.md)にある．

BiPDF is not affiliated with or endorsed by Artifex Software, Inc., the
developers of MuPDF. MuPDF's own README is kept unchanged in this repository
as [`README.MuPDF`](README.MuPDF).

## What is different from MuPDF

BiPDF follows MuPDF closely. So far it differs in these points. The complete
list of modifications, with their dates and the files they touch, is in
[`CHANGES.BiPDF`](CHANGES.BiPDF).

- **Glyphs are no longer drawn huge with FreeType 2.15.0.** FreeType 2.15.0
  wrongly treats some transformation matrices as degenerate, for example a 45
  degree rotation combined with a flip, and replaces them with the identity.
  MuPDF built against that FreeType then draws the affected text untransformed:
  huge and unrotated. BiPDF transforms the glyph outlines itself, so it does
  not depend on that check.
- **Its own names and version number.** See below.
- **Files it writes say BiPDF.** The Producer of a PDF written by BiPDF is
  `BiPDF 0.2.0 (a fork of MuPDF 1.29.0)`, so that such files are not taken for
  MuPDF's.

## Looking inside a PDF

BiPDF can show how a PDF is put together, in the spirit of
[PDF Analyzer](https://github.com/doraTeX/PDFAnalyzer):

```sh
bitool inspect commands -a 160,170 document.pdf 3   # what is drawn at a point
bitool inspect check document.pdf                   # print checks
bitool inspect fonts -g document.pdf                # fonts and the glyphs used
bitool inspect glyph -o glyph.svg document.pdf 19 985   # a glyph's outline
bitool inspect tree document.pdf                    # the object structure
bitool inspect search document.pdf TrimBox          # find text in the objects
```

In the viewer, press `D` to open the inspection panel. The window grows wider
to the right to make room for it, so the panel does not cover the page. Choose
in its menu what to inspect:

- **Elements at a point**: click the page, and the panel lists what is drawn
  there, topmost first, and marks the chosen element on the page. Choose a
  glyph of a text element to see its outline and control points.
- **Print checks** and **Fonts of the page**, for the page shown.
- **Structure of the document**: the objects as a tree that opens node by node.
- **Search the document**: find text in the objects and the content streams;
  choosing a match shows the object, or goes to the page and shows the line.

See `man bitool-inspect`.

## Language of the viewer

The viewer's interface is in Japanese in a Japanese environment and in English
everywhere else. To choose the language yourself, start it with `-L`:

```sh
bipdf-gl -L en document.pdf    # English
bipdf-gl -L ja document.pdf    # Japanese
```

The option wins over the environment. Without it, `LC_ALL` and `LC_MESSAGES`
are asked first, then the system (on macOS, the first of the preferred
languages), then `LANG`. `bitool` always writes in English.

## Commands

| Command | Description |
|---|---|
| `bipdf` | The viewer (the same program as `bipdf-gl`) |
| `bipdf-gl` | The viewer (MuPDF's `mupdf-gl`) |
| `bitool` | The command-line tool (MuPDF's `mutool`) |

They are used exactly like their MuPDF counterparts:

```sh
bipdf document.pdf
bitool draw -r 300 -o page-%d.png document.pdf
```

The manual pages have the same names: `man bipdf`, `man bitool`,
`man bitool-draw`. The usage texts and manual pages still say `mutool` and
`mupdf-gl` in most places; read `bitool` and `bipdf-gl` there.

## Version

BiPDF has its own version number, independent of the version of MuPDF it is
based on. The tools print both:

```text
$ bitool -v
bitool version 0.2.0 (a fork of mutool from MuPDF 1.29.0)
```

BiPDF's version is defined in
[`include/mupdf/bipdf.h`](include/mupdf/bipdf.h). `FZ_VERSION` in
`include/mupdf/fitz/version.h` remains the version of the MuPDF release that
BiPDF is based on.

## Installing with Homebrew

```sh
brew tap yuw/bipdf
brew trust yuw/bipdf
brew install yuw/bipdf/bipdf
```

To update:

```sh
brew update
brew upgrade bipdf
```

BiPDF can be installed next to Homebrew's `mupdf`: the two do not share any
command name. The library and headers are not linked into the Homebrew prefix;
they are in `$(brew --prefix bipdf)/libexec`.

The tap is at <https://github.com/yuw/homebrew-bipdf>.

## Building from source

The third-party libraries are git submodules. Their URLs in `.gitmodules` are
relative, as in MuPDF, so in this fork they have to be pointed at
ArtifexSoftware's repositories when they are fetched:

```sh
git clone https://github.com/yuw/bipdf.git
cd bipdf
git -c url.https://github.com/ArtifexSoftware/.insteadOf=https://github.com/yuw/ submodule update --init --depth 1
```

Then, on macOS:

```sh
make build=release USE_SYSTEM_GLUT=yes apps
```

This builds `build/release/mutool` and `build/release/mupdf-gl`. A build from
source keeps MuPDF's file names; only the Homebrew package installs them as
`bitool` and `bipdf-gl`.

For other platforms and build options, see MuPDF's build instructions:
<https://mupdf.readthedocs.io/en/latest/guide/install.html>

## Documentation

BiPDF does not have documentation of its own yet. MuPDF's documentation applies
to it: <https://mupdf.readthedocs.io/en/latest/>

## License

BiPDF is distributed under the GNU Affero General Public License, version 3 or
(at your option) any later version, the same license as MuPDF. The full text
is in [`COPYING`](COPYING).

MuPDF is Copyright (c) 2006-2026 Artifex Software, Inc.

This program is distributed in the hope that it will be useful, but WITHOUT ANY
WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
PARTICULAR PURPOSE. See the GNU Affero General Public License for more details.

Artifex offers MuPDF under commercial licenses as well. Those do not cover
BiPDF.

## Reporting problems

Report problems with BiPDF at <https://github.com/yuw/bipdf>. If the problem
is with a specific file, please include the file.

Please do not report problems with BiPDF to the MuPDF developers. If a problem
also occurs with MuPDF itself, it can be reported to MuPDF as described in
[`README.MuPDF`](README.MuPDF).

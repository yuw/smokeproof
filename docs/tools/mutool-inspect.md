% MUTOOL-INSPECT(1) | SmokeProof tool manual
% SmokeProof is Copyright 2026 yuw; MuPDF is Copyright 2004-2026 Artifex Software
% December 15, 2026

# sptool inspect

## NAME
sptool-inspect - look inside a PDF: structure, drawing commands, fonts, print checks

## SYNOPSIS
> **sptool inspect tree** [**-d** *depth*] *file* [*object*]
>
> **sptool inspect search** [**-i**] *file* *text*
>
> **sptool inspect commands** [**-a** *x*,*y*] [**-v**] [**-s**] *file* *page*
>
> **sptool inspect fonts** [**-g**] *file* [*pages*]
>
> **sptool inspect glyph** [**-o** *outline.svg*] *file* *font-object* *glyph-id*
>
> **sptool inspect check** [**-r** *ppi*] *file* [*pages*]

## DESCRIPTION

The inspect command is part of SmokeProof; MuPDF's mutool does not have it. It shows
how a PDF file is put together and what its pages draw, for debugging PDF
output, for tracking down garbled or missing characters, and for checking a
file before it goes to print.

Coordinates and sizes are in points unless stated otherwise, with the origin at
the top left corner of the page, as in the viewer.

The viewer has the same inspection in a panel: see the **D** key in
[**smokeproof-gl**(1)](mupdf-gl.md).

## SUBCOMMANDS

**tree**
: Show the objects of the file as a tree, starting from the trailer, or from
the object with the given number. References are followed *depth* levels down
(3 unless **-d** is given); an object that has been shown already is not shown
again.

**search**
: Find *text* in the objects of the file and in the content streams of its pages
and form XObjects. Each match is reported with the object or the page, stream
and line it was found in. To search the text a reader sees on the pages, use
[**mutool-grep**(1)](mutool-grep.md) instead.

**commands**
: List what a page draws, in drawing order: every fill, stroke, clip, text
span, image and shading, with its color, line width, font and bounding box.
Clips, masks, groups and tiles are shown by indentation. With **-a** only the
elements whose bounding box holds the given point are listed, topmost first.

**fonts**
: List the fonts the pages use: the type of each, whether its font program is
embedded, its encoding, its character collection, whether it has a ToUnicode
map, and how many glyphs the pages draw with it.

**glyph**
: Show the outline of one glyph of a font: its advance, its ink bounds and the
points of its outline with their control points, in units of 1000 to the em.
*font-object* is the object number that **fonts** reports, and *glyph-id* one
of the glyph ids that **fonts -g** reports.

**check**
: Print checks for each page: the page boxes and the bleed, the color spaces in
use, the effective resolution of the images, transparency, overprint,
hairlines, fonts that are not embedded and glyphs that are missing. A page box
of a standard size is named after its numbers: `A4`, `ISO B5`, `JIS B5`,
`ISO C5`, with `(landscape)` for one lying on its side. The B series differs
between ISO 216 and JIS P 0138, so its name always says which. Findings
that deserve attention are marked with an exclamation mark and counted.

  These checks are hints, not a guarantee: they do not look at printer's marks
  or at whether the artwork reaches the bleed, and they do not replace the
  requirements of the printer.

## OPTIONS

**-p** *password*
: Use the specified password if the file is encrypted. Accepted by every
subcommand.

**-L** *language*
: Write in this language: `ja` for Japanese, `en` for English. Accepted by
every subcommand, and the same as **-L** before the command
(`sptool -L en inspect ...`). Without this option the output is in Japanese in a Japanese
environment and in English everywhere else, by the rule that
[**smokeproof-gl**(1)](mupdf-gl.md) describes for its own **-L** option. A script
that reads the output should pass **-L en**. Names that belong to PDF, the
one-line descriptions that **commands** lists and the tree of objects are the
same in both languages.

**-d** *depth*
: (tree) How many levels of references to follow. The default is 3.

**-i**
: (search) Ignore case.

**-a** *x*,*y*
: (commands) Only the elements at this point.

**-v**
: (commands) Show everything known about each element, including the matrix
and, for text, the glyph id, CID and Unicode value of every glyph.

**-s**
: (commands) Also show the decoded content stream of the page.

**-g**
: (fonts) Also list the glyphs drawn with each font, with their glyph ids, CIDs
and Unicode values, and how often each is drawn.

**-o** *outline.svg*
: (glyph) Also draw the outline to an SVG file, with the points on the outline
as squares and the control points as circles.

**-r** *ppi*
: (check) The resolution below which an image is reported. The default is 300.
Images of one bit per pixel are held to twice this value.

## SEE ALSO

[**mutool**(1)](mutool.md),
[**mutool-show**(1)](mutool-show.md),
[**mutool-info**(1)](mutool-info.md),
[**mutool-trace**(1)](mutool-trace.md),
[**mutool-grep**(1)](mutool-grep.md)

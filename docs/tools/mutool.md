% MUTOOL(1) | MuPDF tool manual
% MuPDF is Copyright 2004-2026 Artifex Software
% June 3, 2026

# mutool

## NAME
mutool - command-line tool with multiple sub-tools

## SYNOPSIS

> **mutool** [**-L** *language*] [*command*] [*arguments* *...*]

## SMOKEPROOF

This is the manual of mutool as shipped with SmokeProof, a fork of MuPDF.
SmokeProof's packages install **mutool** under the name **sptool**, and this
manual applies to it unchanged: read **sptool** wherever it says **mutool**.

**-L** *language*
: (SmokeProof) Write in this language: `ja` for Japanese, `en` for English. The
option stands before the command, because some commands have an option
**-L** of their own. Without it the commands write in Japanese in a Japanese
environment and in English everywhere else, by the rule that
[**smokeproof-gl**(1)](mupdf-gl.md) describes for its own **-L** option. This
covers the list of commands, the usage texts, the messages of the commands
and the reports meant for a person to read. Output that has a form of its own
(XML, PDF objects, HTML, the text of a document) is the same in both
languages, and so are most messages of the library. A script that reads the
output should pass **-L en**.

## DESCRIPTION

Run mutool without any options to see a list of available commands.

Here are a few highlights:

[mutool draw](/tools/mutool-draw.md)
: This is the more customizable tool, but also has a more difficult set of
command line options. It is primarily used for rendering a document to
image files.

[mutool convert](/tools/mutool-convert.md)
: This tool is used for converting documents into other formats, and is
easier to use.

[mutool show](/tools/mutool-show.md)
: A tool for displaying the internal objects in a PDF file.

[sptool inspect](/tools/mutool-inspect.md)
: Look inside a PDF: its object structure, what its pages draw, its fonts and
glyphs, and print checks. This command is part of SmokeProof, not of MuPDF.

[mutool grep](/tools/mutool-grep.md)
: Search text content of documents.

[mutool extract](/tools/mutool-extract.md)
: Extract images and embedded font resources.

[mutool clean](/tools/mutool-clean.md)
: Rewrite PDF file. Used to fix broken files, or to make a PDF file human
editable.

[mutool create](/tools/mutool-create.md)
: Create a new PDF file from a text file with graphics commands.

[mutool merge](/tools/mutool-merge.md)
: Merge pages from multiple input files into a new PDF.

[mutool poster](/tools/mutool-poster.md)
: Divide pages of a PDF into pieces that can be printed and merged into a
large poster.

[mutool run](/tools/mutool-run.md)
: Do anything you can imagine!

## SEE ALSO
[**mutool-audit**(1)](mutool-audit.md),
[**mutool-bake**(1)](mutool-bake.md),
[**mutool-barcode**(1)](mutool-barcode.md),
[**mutool-clean**(1)](mutool-clean.md),
[**mutool-convert**(1)](mutool-convert.md),
[**mutool-create**(1)](mutool-create.md),
[**mutool-draw**(1)](mutool-draw.md),
[**mutool-extract**(1)](mutool-extract.md),
[**mutool-grep**(1)](mutool-grep.md),
[**mutool-info**(1)](mutool-info.md),
[**mutool-inspect**(1)](mutool-inspect.md),
[**mutool-merge**(1)](mutool-merge.md),
[**mutool-pages**(1)](mutool-pages.md),
[**mutool-poster**(1)](mutool-poster.md),
[**mutool-recolor**(1)](mutool-recolor.md),
[**mutool-run**(1)](mutool-run.md),
[**mutool-show**(1)](mutool-show.md),
[**mutool-sign**(1)](mutool-sign.md),
[**mutool-trace**(1)](mutool-trace.md),
[**mutool-trim**(1)](mutool-trim.md),
[**mutool-docwriter-options**(1)](../reference/common/document-writer-options.md),
[**mutool-option-strings**(1)](../reference/common/option-strings.md),
[**mutool-pdfwrite-options**(1)](../reference/common/pdf-write-options.md),
[**mutool-search-options**(1)](../reference/common/search-options.md),
[**mutool-stext-options**(1)](../reference/common/stext-options.md),
[**mutool-tablehunt-options**(1)](../reference/common/table-hunt-options.md)

% SPTOOL(1) | SmokeProof tool manual
% MuPDF is Copyright 2004-2026 Artifex Software
% June 3, 2026

# sptool

## NAME
sptool - command-line tool with multiple sub-tools

## SYNOPSIS

> **sptool** [**-L** *language*] [*command*] [*arguments* *...*]

## SMOKEPROOF

**sptool** is the command-line tool of SmokeProof, a fork of MuPDF. It is
MuPDF's **mutool** under another name, with the changes that are marked
(SmokeProof) in these pages.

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

Run sptool without any options to see a list of available commands.

Here are a few highlights:

[sptool draw](/tools/mutool-draw.md)
: This is the more customizable tool, but also has a more difficult set of
command line options. It is primarily used for rendering a document to
image files.

[sptool convert](/tools/mutool-convert.md)
: This tool is used for converting documents into other formats, and is
easier to use.

[sptool show](/tools/mutool-show.md)
: A tool for displaying the internal objects in a PDF file.

[sptool inspect](/tools/mutool-inspect.md)
: Look inside a PDF: its object structure, what its pages draw, its fonts and
glyphs, and print checks. This command is part of SmokeProof, not of MuPDF.

[sptool grep](/tools/mutool-grep.md)
: Search text content of documents.

[sptool extract](/tools/mutool-extract.md)
: Extract images and embedded font resources.

[sptool clean](/tools/mutool-clean.md)
: Rewrite PDF file. Used to fix broken files, or to make a PDF file human
editable.

[sptool create](/tools/mutool-create.md)
: Create a new PDF file from a text file with graphics commands.

[sptool merge](/tools/mutool-merge.md)
: Merge pages from multiple input files into a new PDF.

[sptool poster](/tools/mutool-poster.md)
: Divide pages of a PDF into pieces that can be printed and merged into a
large poster.

[sptool run](/tools/mutool-run.md)
: Do anything you can imagine!

## SEE ALSO
[**sptool-audit**(1)](mutool-audit.md),
[**sptool-bake**(1)](mutool-bake.md),
[**sptool-barcode**(1)](mutool-barcode.md),
[**sptool-clean**(1)](mutool-clean.md),
[**sptool-convert**(1)](mutool-convert.md),
[**sptool-create**(1)](mutool-create.md),
[**sptool-draw**(1)](mutool-draw.md),
[**sptool-extract**(1)](mutool-extract.md),
[**sptool-grep**(1)](mutool-grep.md),
[**sptool-info**(1)](mutool-info.md),
[**sptool-inspect**(1)](mutool-inspect.md),
[**sptool-merge**(1)](mutool-merge.md),
[**sptool-pages**(1)](mutool-pages.md),
[**sptool-poster**(1)](mutool-poster.md),
[**sptool-recolor**(1)](mutool-recolor.md),
[**sptool-run**(1)](mutool-run.md),
[**sptool-show**(1)](mutool-show.md),
[**sptool-sign**(1)](mutool-sign.md),
[**sptool-trace**(1)](mutool-trace.md),
[**sptool-trim**(1)](mutool-trim.md),
[**sptool-docwriter-options**(1)](../reference/common/document-writer-options.md),
[**sptool-option-strings**(1)](../reference/common/option-strings.md),
[**sptool-pdfwrite-options**(1)](../reference/common/pdf-write-options.md),
[**sptool-search-options**(1)](../reference/common/search-options.md),
[**sptool-stext-options**(1)](../reference/common/stext-options.md),
[**sptool-tablehunt-options**(1)](../reference/common/table-hunt-options.md)

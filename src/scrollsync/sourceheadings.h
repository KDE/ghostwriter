/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCROLLSYNC_SOURCEHEADINGS_H
#define SCROLLSYNC_SOURCEHEADINGS_H

#include <QList>
#include <QString>

#include "syncmap.h"

namespace ghostwriter
{
class MarkdownAST;

/**
 * Source side of the heading-anchor path: extracts the top-level headings
 * of a Markdown document for pairing with preview headings (see
 * SyncMap::pairHeadings()).
 */
class SourceHeadings
{
public:
    /**
     * Returns the top-level headings of the parsed document (as in the
     * outline: children of the document root, so headings nested in block
     * quotes, lists or footnotes are excluded), in source order.  ATX and
     * setext headings both count.  Headings inside leading document
     * metadata (see metadataLineCount()) are excluded.  text is the
     * Markdown text the AST was parsed from.
     */
    static QList<SourceHeading> fromAst(const MarkdownAST *ast, const QString &text);

    /**
     * Returns the number of leading source lines taken by document
     * metadata that exporters do not render as headings: YAML front matter
     * (a first line "---" up to a closing "---" or "...") or a pandoc
     * title block (first line starting with "%", up to the first blank
     * line).  Returns 0 if there is none.
     */
    static int metadataLineCount(const QString &text);
};
} // namespace ghostwriter

#endif // SCROLLSYNC_SOURCEHEADINGS_H

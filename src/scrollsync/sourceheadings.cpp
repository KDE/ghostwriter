/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QStringView>

#include "markdown/markdownast.h"
#include "markdown/markdownnode.h"
#include "sourceheadings.h"

namespace ghostwriter
{
namespace
{
/**
 * Appends the text the preview would show for the given inline node and
 * its descendants.  Raw inline HTML and images contribute no text content.
 */
void appendInlineText(const MarkdownNode *node, QString &text)
{
    switch (node->type()) {
    case MarkdownNode::Text:
    case MarkdownNode::Code:
        text += node->text();
        return;
    case MarkdownNode::Softbreak:
    case MarkdownNode::Linebreak:
        text += QLatin1Char(' ');
        return;
    case MarkdownNode::HtmlInline:
    case MarkdownNode::Image:
    case MarkdownNode::FootnoteReference:
        return;
    default:
        break;
    }

    for (const MarkdownNode *child = node->firstChild(); nullptr != child; child = child->next()) {
        appendInlineText(child, text);
    }
}

bool isBlank(QStringView line)
{
    return line.trimmed().isEmpty();
}
} // namespace

QList<SourceHeading> SourceHeadings::fromAst(const MarkdownAST *ast, const QString &text)
{
    QList<SourceHeading> headings;

    if (nullptr == ast) {
        return headings;
    }

    const int metadataLines = metadataLineCount(text);
    const QList<QStringView> lines = QStringView(text).split(QLatin1Char('\n'));

    for (const MarkdownNode *node : ast->headings()) {
        if (node->startLine() <= metadataLines) {
            continue;
        }

        SourceHeading heading;
        heading.level = node->headingLevel();
        heading.firstLine = node->startLine();
        heading.lastLine = qMax(node->startLine(), node->endLine());

        // cmark-gfm extends a setext heading's end over following blank
        // lines; trim them.
        while ((heading.lastLine > heading.firstLine) && (heading.lastLine <= lines.size()) && isBlank(lines[heading.lastLine - 1])) {
            heading.lastLine--;
        }

        for (const MarkdownNode *child = node->firstChild(); nullptr != child; child = child->next()) {
            appendInlineText(child, heading.text);
        }

        headings.append(heading);
    }

    return headings;
}

int SourceHeadings::metadataLineCount(const QString &text)
{
    const QList<QStringView> lines = QStringView(text).split(QLatin1Char('\n'));

    if (lines.isEmpty()) {
        return 0;
    }

    const QStringView first = lines[0].trimmed();

    // YAML front matter: "---" not followed by a blank line, closed by
    // "---" or "...".
    if ((QLatin1String("---") == first) && (lines.size() > 1) && !isBlank(lines[1])) {
        for (qsizetype i = 1; i < lines.size(); i++) {
            const QStringView line = lines[i].trimmed();

            if ((QLatin1String("---") == line) || (QLatin1String("...") == line)) {
                return int(i + 1);
            }
        }

        return 0;
    }

    // Pandoc title block: "%" lines (and their continuations) up to the
    // first blank line.
    if (lines[0].startsWith(QLatin1Char('%'))) {
        qsizetype i = 1;

        while ((i < lines.size()) && !isBlank(lines[i])) {
            i++;
        }

        return int(i);
    }

    return 0;
}
} // namespace ghostwriter

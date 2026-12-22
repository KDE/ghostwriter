/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>

#include <QRegularExpression>

#include "syncmap.h"

namespace ghostwriter
{
SyncMap::SyncMap()
{
}

std::optional<SourceLineRange> SyncMap::parseSourcePosition(const QString &sourcePosition)
{
    static const QRegularExpression sourcePosExp(QStringLiteral("^\\s*(\\d+):(\\d+)-(\\d+):(\\d+)\\s*$"));

    QRegularExpressionMatch match = sourcePosExp.match(sourcePosition);

    if (!match.hasMatch()) {
        return std::nullopt;
    }

    bool ok[4];
    int startLine = match.capturedView(1).toInt(&ok[0]);
    int startColumn = match.capturedView(2).toInt(&ok[1]);
    int endLine = match.capturedView(3).toInt(&ok[2]);
    int endColumn = match.capturedView(4).toInt(&ok[3]);

    if (!ok[0] || !ok[1] || !ok[2] || !ok[3]) {
        return std::nullopt;
    }

    if ((startLine < 1) || (startColumn < 1) || (endLine < startLine) || ((endLine == startLine) && (endColumn != 0) && (endColumn < startColumn))) {
        return std::nullopt;
    }

    // End column 0 means the block ends before the first character of the
    // end line, i.e. on the previous line.
    int lastLine = endLine;

    if ((0 == endColumn) && (endLine > startLine)) {
        lastLine = endLine - 1;
    }

    return SourceLineRange{startLine, lastLine};
}

QList<SyncAnchor> SyncMap::leafBlockAnchors(const QList<PreviewBlockGeometry> &blocks)
{
    QList<SyncAnchor> anchors;
    anchors.reserve(blocks.size());

    for (int i = 0; i < blocks.size(); i++) {
        const PreviewBlockGeometry &block = blocks[i];

        // Blocks are in pre-order, so descendants follow immediately with a
        // greater depth.  Leaf = next block is not deeper.
        bool leaf = ((i + 1) >= blocks.size()) || (blocks[i + 1].depth <= block.depth);

        if (!leaf) {
            continue;
        }

        std::optional<SourceLineRange> range = parseSourcePosition(block.sourcePosition);

        if (!range) {
            continue;
        }

        anchors.append(SyncAnchor{qreal(range->firstLine), qreal(range->lastLine + 1), block.top, block.bottom});
    }

    return anchors;
}

SyncMap SyncMap::fromAnchors(const QList<SyncAnchor> &anchors, int lineCount, qreal contentHeight)
{
    SyncMap map;

    if ((lineCount < 1) || (contentHeight < 0.0)) {
        return map;
    }

    const qreal docEndLine = lineCount + 1;

    QList<SyncAnchor> sorted;
    sorted.reserve(anchors.size());

    for (const SyncAnchor &anchor : anchors) {
        bool wellFormed = (anchor.firstLine >= 1.0) && (anchor.endLine > anchor.firstLine) && (anchor.endLine <= docEndLine) && (anchor.top >= 0.0)
            && (anchor.bottom >= anchor.top) && (anchor.bottom <= contentHeight);

        if (wellFormed) {
            sorted.append(anchor);
        }
    }

    std::stable_sort(sorted.begin(), sorted.end(), [](const SyncAnchor &a, const SyncAnchor &b) {
        return a.firstLine < b.firstLine;
    });

    const QList<SyncAnchor> kept = longestMonotonicRun(dropOverlapping(sorted));

    map.m_lines.reserve((kept.size() * 2) + 2);
    map.m_pixels.reserve((kept.size() * 2) + 2);

    // Document start pinned.
    map.m_lines.append(1.0);
    map.m_pixels.append(0.0);

    // Kept anchors are monotonic in both directions, so the control points
    // are too.
    for (const SyncAnchor &anchor : kept) {
        map.m_lines.append(anchor.firstLine);
        map.m_pixels.append(anchor.top);
        map.m_lines.append(anchor.endLine);
        map.m_pixels.append(anchor.bottom);
    }

    // Document end pinned.
    map.m_lines.append(docEndLine);
    map.m_pixels.append(qMax(contentHeight, map.m_pixels.last()));

    return map;
}

QList<SyncAnchor> SyncMap::dropOverlapping(const QList<SyncAnchor> &sortedAnchors)
{
    QList<SyncAnchor> kept;
    kept.reserve(sortedAnchors.size());

    for (const SyncAnchor &anchor : sortedAnchors) {
        if (kept.isEmpty() || (anchor.firstLine >= kept.last().endLine)) {
            kept.append(anchor);
        }
    }

    return kept;
}

QList<SyncAnchor> SyncMap::longestMonotonicRun(const QList<SyncAnchor> &anchors)
{
    // Longest chain where each anchor's top is at or below the previous
    // anchor's bottom: a patience-sorting longest increasing subsequence.
    // tails[k] is the index of the anchor with the smallest bottom ending a
    // chain of length k + 1.  As top <= bottom for every anchor, the tails'
    // bottoms are non-decreasing, so they can be binary searched.
    QList<qsizetype> tails;
    QList<qsizetype> previous(anchors.size(), -1);

    for (qsizetype i = 0; i < anchors.size(); i++) {
        const SyncAnchor &anchor = anchors[i];

        // First chain ending below this anchor's top; the anchor extends
        // the chain before it.
        auto it = std::upper_bound(tails.cbegin(), tails.cend(), anchor.top, [&anchors](qreal top, qsizetype tail) {
            return top < anchors[tail].bottom;
        });
        qsizetype length = it - tails.cbegin();

        previous[i] = (length > 0) ? tails[length - 1] : -1;

        if (length == tails.size()) {
            tails.append(i);
        } else if (anchor.bottom < anchors[tails[length]].bottom) {
            tails[length] = i;
        }
    }

    QList<SyncAnchor> run(tails.size());
    qsizetype k = tails.size() - 1;

    for (qsizetype i = tails.isEmpty() ? -1 : tails.last(); i >= 0; i = previous[i]) {
        run[k--] = anchors[i];
    }

    return run;
}

SyncMap SyncMap::fromSourcePositions(const QList<PreviewBlockGeometry> &blocks, int lineCount, qreal contentHeight)
{
    return fromAnchors(leafBlockAnchors(blocks), lineCount, contentHeight);
}

QString SyncMap::normaliseHeadingText(const QString &text)
{
    QString normalised;
    normalised.reserve(text.size());

    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber()) {
            normalised.append(c);
        }
    }

    return normalised;
}

QList<QPair<qsizetype, qsizetype>> SyncMap::pairHeadings(const QList<SourceHeading> &source, const QList<PreviewHeadingGeometry> &preview)
{
    QList<QPair<qsizetype, qsizetype>> pairs;
    const qsizetype n = source.size();
    const qsizetype m = preview.size();

    // Fast path: same count and level sequence -> pair by index.
    bool sameLevels = (n == m);

    for (qsizetype i = 0; sameLevels && (i < n); i++) {
        sameLevels = (source[i].level == preview[i].level);
    }

    if (sameLevels) {
        pairs.reserve(n);

        for (qsizetype i = 0; i < n; i++) {
            pairs.append({i, i});
        }

        return pairs;
    }

    // Longest common subsequence on (level, normalised text).
    QList<QString> sourceText(n);
    QList<QString> previewText(m);

    for (qsizetype i = 0; i < n; i++) {
        sourceText[i] = normaliseHeadingText(source[i].text);
    }

    for (qsizetype j = 0; j < m; j++) {
        previewText[j] = normaliseHeadingText(preview[j].text);
    }

    auto matches = [&](qsizetype i, qsizetype j) {
        return (source[i].level == preview[j].level) && !sourceText[i].isEmpty() && (sourceText[i] == previewText[j]);
    };

    // lcs(i, j) = LCS length of source[i..] and preview[j..].
    const qsizetype width = m + 1;
    QList<int> lengths((n + 1) * width, 0);

    auto lcs = [&](qsizetype i, qsizetype j) -> int & {
        return lengths[(i * width) + j];
    };

    for (qsizetype i = n - 1; i >= 0; i--) {
        for (qsizetype j = m - 1; j >= 0; j--) {
            lcs(i, j) = matches(i, j) ? (lcs(i + 1, j + 1) + 1) : qMax(lcs(i + 1, j), lcs(i, j + 1));
        }
    }

    qsizetype i = 0;
    qsizetype j = 0;

    while ((i < n) && (j < m)) {
        if (matches(i, j)) {
            pairs.append({i, j});
            i++;
            j++;
        } else if (lcs(i + 1, j) >= lcs(i, j + 1)) {
            i++;
        } else {
            j++;
        }
    }

    return pairs;
}

QList<SyncAnchor> SyncMap::headingAnchors(const QList<SourceHeading> &source, const QList<PreviewHeadingGeometry> &preview)
{
    const QList<QPair<qsizetype, qsizetype>> pairs = pairHeadings(source, preview);

    QList<SyncAnchor> anchors;
    anchors.reserve(pairs.size());

    for (const auto &pair : pairs) {
        const SourceHeading &heading = source[pair.first];
        const PreviewHeadingGeometry &element = preview[pair.second];

        anchors.append(SyncAnchor{qreal(heading.firstLine), qreal(heading.lastLine + 1), element.top, element.bottom});
    }

    return longestMonotonicRun(anchors);
}

SyncMap SyncMap::fromHeadings(const QList<SourceHeading> &source, const QList<PreviewHeadingGeometry> &preview, int lineCount, qreal contentHeight)
{
    return fromAnchors(headingAnchors(source, preview), lineCount, contentHeight);
}

bool SyncMap::isValid() const
{
    return m_lines.size() >= 2;
}

int SyncMap::anchorCount() const
{
    return isValid() ? ((m_lines.size() - 2) / 2) : 0;
}

qreal SyncMap::previewPositionAt(qreal sourceLine) const
{
    if (!isValid()) {
        return 0.0;
    }

    return interpolate(m_lines, m_pixels, sourceLine);
}

qreal SyncMap::sourceLineAt(qreal previewPosition) const
{
    if (!isValid()) {
        return 1.0;
    }

    return interpolate(m_pixels, m_lines, previewPosition);
}

qreal SyncMap::interpolate(const QList<qreal> &from, const QList<qreal> &to, qreal value)
{
    if (value <= from.first()) {
        return to.first();
    }

    if (value >= from.last()) {
        return to.last();
    }

    // Last control point at or before value.  Where several control points
    // share the same value (a jump), the last one wins.
    auto it = std::upper_bound(from.cbegin(), from.cend(), value);
    qsizetype i = (it - from.cbegin()) - 1;

    // from[i] <= value < from[i + 1], so the span is non-zero.
    qreal span = from[i + 1] - from[i];
    qreal fraction = (value - from[i]) / span;

    return to[i] + (fraction * (to[i + 1] - to[i]));
}
} // namespace ghostwriter

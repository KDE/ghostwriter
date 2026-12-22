/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCROLLSYNC_SYNCMAP_H
#define SCROLLSYNC_SYNCMAP_H

#include <optional>

#include <QList>
#include <QPair>
#include <QString>
#include <QtGlobal>

namespace ghostwriter
{
/**
 * Source lines covered by a source position.  Lines are 1-based and the
 * range is inclusive (lastLine is the last line of the block).
 */
struct SourceLineRange {
    int firstLine = 0;
    int lastLine = 0;

    bool operator==(const SourceLineRange &other) const
    {
        return (firstLine == other.firstLine) && (lastLine == other.lastLine);
    }
};

/**
 * Raw geometry of one preview element carrying a source position, as
 * measured by the preview pane.  A list of these is given in document
 * (pre-order DOM) order.
 */
struct PreviewBlockGeometry {
    /** Value of the element's data-sourcepos attribute, e.g. "3:1-5:12". */
    QString sourcePosition;

    /** Number of ancestors of the element that also carry a source position. */
    int depth = 0;

    /** Top and bottom of the element in preview document pixels. */
    qreal top = 0.0;
    qreal bottom = 0.0;
};

/**
 * A range anchor: source lines [firstLine, endLine) correspond to preview
 * pixels [top, bottom].  Source line values are fractional source lines
 * (see SyncMap).  Both the source-position path and the heading-anchor
 * fallback produce these.
 */
struct SyncAnchor {
    qreal firstLine = 0.0;
    qreal endLine = 0.0;
    qreal top = 0.0;
    qreal bottom = 0.0;
};

/**
 * A top-level heading of the source document (child of the document root,
 * as in the outline), with the source lines it covers (1-based, inclusive).
 */
struct SourceHeading {
    int level = 0;
    QString text;
    int firstLine = 0;
    int lastLine = 0;
};

/**
 * Raw geometry of one heading element that is a direct child of the preview
 * root container, as measured by the preview pane.  A list of these is
 * given in document order.
 */
struct PreviewHeadingGeometry {
    int level = 0;

    /** Text content of the heading element. */
    QString text;

    /** Top and bottom of the element in preview document pixels. */
    qreal top = 0.0;
    qreal bottom = 0.0;
};

/**
 * The sync map: correspondence between source lines and preview positions.
 *
 * Source lines are expressed as fractional source lines: 1-based, where
 * L + f (0 <= f < 1) is the fraction f through the laid-out height of
 * source line L in the source pane (soft-wrap aware).  The end of the
 * document is lineCount + 1.  Preview positions are preview document
 * pixels.
 *
 * The map is a monotonic piecewise-linear function through control points:
 * the document start pinned at (line 1, 0 px), each anchor's start and end,
 * and the document end pinned at (lineCount + 1, contentHeight).  Positions
 * within and between anchors are interpolated linearly.  Lookup in either
 * direction is a binary search.
 *
 * Pure value type with no widget or DOM dependencies.  Build it once per
 * new preview geometry and cache it; lookups are cheap.
 */
class SyncMap
{
public:
    /**
     * Constructs an invalid (empty) sync map.
     */
    SyncMap();

    /**
     * Parses a data-sourcepos value "L:C-L:C" (1-based lines, end
     * inclusive).  An end column of 0 means the block ends before the end
     * line, so the range ends on the previous line.  Returns no value if
     * the source position is malformed.
     */
    static std::optional<SourceLineRange> parseSourcePosition(const QString &sourcePosition);

    /**
     * Returns one anchor per leaf block (element with a source position and
     * no source-position descendants) with a well-formed source position,
     * in document order.  Filtering of overlapping and out-of-order anchors
     * is done when the map is built.
     */
    static QList<SyncAnchor> leafBlockAnchors(const QList<PreviewBlockGeometry> &blocks);

    /**
     * Builds the sync map from range anchors.  lineCount is the number of
     * source lines of the rendered document (number of lines in the source
     * pane); contentHeight is the full preview document height in pixels.
     * Anchors that are malformed or outside the document are dropped; the
     * rest are sorted into source order and filtered with dropOverlapping()
     * then longestMonotonicRun().
     */
    static SyncMap fromAnchors(const QList<SyncAnchor> &anchors, int lineCount, qreal contentHeight);

    /**
     * Overlap filter.  Given anchors sorted by firstLine, drops each anchor
     * whose source range overlaps the previous kept anchor (firstLine before
     * the kept anchor's endLine), so that the first of several same-line
     * anchors (e.g. table cells in a row) is kept.  Ranges that only touch
     * (firstLine == previous endLine) are kept.
     */
    static QList<SyncAnchor> dropOverlapping(const QList<SyncAnchor> &sortedAnchors);

    /**
     * Monotonic filter.  Given anchors in source order, returns the longest
     * subsequence whose preview positions increase with source order: each
     * kept anchor's top is at or below the previous kept anchor's bottom.
     * Drops blocks rendered out of source order, such as footnote
     * definitions rendered at the document end.  Where several runs are
     * equally long, the one ending highest in the preview is kept.
     * O(n log n).
     */
    static QList<SyncAnchor> longestMonotonicRun(const QList<SyncAnchor> &anchors);

    /**
     * Convenience: builds the sync map from raw preview geometry of elements
     * carrying source positions (leafBlockAnchors() then fromAnchors()).
     */
    static SyncMap fromSourcePositions(const QList<PreviewBlockGeometry> &blocks, int lineCount, qreal contentHeight);

    /**
     * Heading text normalised for pairing: lowercase letters and digits
     * only, everything else dropped.
     */
    static QString normaliseHeadingText(const QString &text);

    /**
     * Pairs source headings with preview headings.  Returns (source index,
     * preview index) pairs, both increasing.  If the counts and level
     * sequences are equal, headings are paired by index.  Otherwise the
     * pairs are a longest common subsequence on (level, normalised text);
     * headings with empty normalised text never pair this way.  Unpaired
     * headings are dropped.
     */
    static QList<QPair<qsizetype, qsizetype>> pairHeadings(const QList<SourceHeading> &source, const QList<PreviewHeadingGeometry> &preview);

    /**
     * Heading-anchor path: pairs headings with pairHeadings(), makes one
     * range anchor per pair (source lines of the heading <-> pixel range of
     * its element), then applies longestMonotonicRun().
     */
    static QList<SyncAnchor> headingAnchors(const QList<SourceHeading> &source, const QList<PreviewHeadingGeometry> &preview);

    /**
     * Convenience: builds the sync map from paired headings
     * (headingAnchors() then fromAnchors()).  Used when the preview carries
     * no source positions.
     */
    static SyncMap fromHeadings(const QList<SourceHeading> &source, const QList<PreviewHeadingGeometry> &preview, int lineCount, qreal contentHeight);

    /**
     * Returns true if the map was built from a valid document.
     */
    bool isValid() const;

    /**
     * Returns the number of anchors kept in the map, excluding the pinned
     * document start and end.
     */
    int anchorCount() const;

    /**
     * Returns the preview position (pixels) corresponding to the given
     * fractional source line.  Clamped to the document.
     */
    qreal previewPositionAt(qreal sourceLine) const;

    /**
     * Returns the fractional source line corresponding to the given preview
     * position (pixels).  Clamped to the document.
     */
    qreal sourceLineAt(qreal previewPosition) const;

private:
    // Control points, both non-decreasing.
    QList<qreal> m_lines;
    QList<qreal> m_pixels;

    static qreal interpolate(const QList<qreal> &from, const QList<qreal> &to, qreal value);
};
} // namespace ghostwriter

#endif // SCROLLSYNC_SYNCMAP_H

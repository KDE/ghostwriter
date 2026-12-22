/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QList>
#include <QPair>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QString>
#include <QTest>
#include <QXmlStreamReader>

#include <memory>

#include "../../src/export/cmarkgfmexporter.h"
#include "../../src/markdown/cmarkgfmapi.h"
#include "../../src/markdown/markdownast.h"
#include "../../src/scrollsync/sourceheadings.h"
#include "../../src/scrollsync/syncmap.h"

using namespace ghostwriter;

Q_DECLARE_METATYPE(SourceLineRange)
Q_DECLARE_METATYPE(SyncAnchor)
Q_DECLARE_METATYPE(SourceHeading)
Q_DECLARE_METATYPE(PreviewHeadingGeometry)

namespace
{
const qreal LinePx = 20.0;

/**
 * Renders Markdown with the built-in cmark-gfm exporter, with source
 * positions as for the preview pane when scroll sync is on.
 */
QString renderWithSourcePositions(const QString &markdown)
{
    CmarkGfmExporter exporter;
    QString html;

    exporter.exportToHtml(markdown, html, true);
    return html;
}

/**
 * Wraps rendered HTML in a root element and gives cmark-gfm's valueless
 * footnote attributes (data-footnotes, data-footnote-ref, ...) a value, so
 * that QXmlStreamReader can parse it.
 */
QString xmlFromHtml(QString html)
{
    static const QRegularExpression valueless(QStringLiteral("\\s(data-footnote[a-z-]*)(?=[\\s>])"));

    html.replace(valueless, QStringLiteral(" \\1=\"\""));
    return QStringLiteral("<root>") + html + QStringLiteral("</root>");
}

/**
 * Stands in for the preview pane's measurement: walks the rendered HTML in
 * document order and returns each element carrying a source position with
 * its nesting depth.  Geometry is synthetic: every source line is LinePx
 * tall, so a block covering lines a..b spans [(a-1)*LinePx, b*LinePx].
 */
QList<PreviewBlockGeometry> measure(const QString &html)
{
    QList<PreviewBlockGeometry> blocks;
    QList<bool> carriesSourcePos;
    int depth = 0;

    QXmlStreamReader xml(xmlFromHtml(html));

    while (!xml.atEnd()) {
        xml.readNext();

        if (xml.isStartElement()) {
            QString sourcePos = xml.attributes().value(QStringLiteral("data-sourcepos")).toString();
            bool has = !sourcePos.isEmpty();

            if (has) {
                PreviewBlockGeometry block;
                block.sourcePosition = sourcePos;
                block.depth = depth;

                auto range = SyncMap::parseSourcePosition(sourcePos);

                if (range) {
                    block.top = (range->firstLine - 1) * LinePx;
                    block.bottom = range->lastLine * LinePx;
                }

                blocks.append(block);
                depth++;
            }

            carriesSourcePos.append(has);
        } else if (xml.isEndElement()) {
            if (carriesSourcePos.takeLast()) {
                depth--;
            }
        }
    }

    if (xml.hasError()) {
        qWarning() << "fixture HTML not well-formed:" << xml.errorString();
    }

    return blocks;
}

/**
 * Like measure(), but lays leaf blocks out in document (DOM) order as a
 * browser would, rather than at their source lines: each leaf block is
 * stacked below the previous one with a height of LinePx per source line,
 * and table cells in a row share the row's top.  So blocks rendered out of
 * source order (footnote definitions at the document end) land out of
 * order in the preview.  contentHeight receives the total height.
 */
QList<PreviewBlockGeometry> measureFlow(const QString &html, qreal &contentHeight)
{
    struct Open {
        qsizetype block = -1; // index into blocks, or -1
        bool leaf = true;
        bool cell = false;
        int lines = 0;
    };

    QList<PreviewBlockGeometry> blocks;
    QList<Open> open;
    int depth = 0;
    qreal cursor = 0.0;
    qreal rowTop = 0.0;

    QXmlStreamReader xml(xmlFromHtml(html));

    while (!xml.atEnd()) {
        xml.readNext();

        if (xml.isStartElement()) {
            QString sourcePos = xml.attributes().value(QStringLiteral("data-sourcepos")).toString();
            Open entry;

            if (QStringLiteral("tr") == xml.name()) {
                rowTop = cursor;
            }

            if (!sourcePos.isEmpty()) {
                for (Open &ancestor : open) {
                    ancestor.leaf = ancestor.leaf && (ancestor.block < 0);
                }

                auto range = SyncMap::parseSourcePosition(sourcePos);

                entry.block = blocks.size();
                entry.cell = (QStringLiteral("td") == xml.name()) || (QStringLiteral("th") == xml.name());
                entry.lines = range ? (range->lastLine - range->firstLine + 1) : 1;

                PreviewBlockGeometry block;
                block.sourcePosition = sourcePos;
                block.depth = depth;
                block.top = entry.cell ? rowTop : cursor;
                blocks.append(block);
                depth++;
            }

            open.append(entry);
        } else if (xml.isEndElement()) {
            Open entry = open.takeLast();

            if (entry.block < 0) {
                continue;
            }

            PreviewBlockGeometry &block = blocks[entry.block];

            if (entry.leaf) {
                block.bottom = block.top + (entry.lines * LinePx);
                cursor = qMax(cursor, block.bottom);
            } else {
                block.bottom = cursor;
            }

            depth--;
        }
    }

    if (xml.hasError()) {
        qWarning() << "fixture HTML not well-formed:" << xml.errorString();
    }

    contentHeight = cursor;
    return blocks;
}

int lineCount(const QString &markdown)
{
    return markdown.count(QLatin1Char('\n')) + 1;
}

QString anchorsToString(const QList<SyncAnchor> &anchors)
{
    QStringList parts;

    for (const SyncAnchor &anchor : anchors) {
        parts << QStringLiteral("%1-%2").arg(anchor.firstLine).arg(anchor.endLine);
    }

    return parts.join(QLatin1Char(' '));
}

/**
 * Like anchorsToString(), with each anchor's preview top: "first-end@top".
 */
QString anchorsWithTopsToString(const QList<SyncAnchor> &anchors)
{
    QStringList parts;

    for (const SyncAnchor &anchor : anchors) {
        parts << QStringLiteral("%1-%2@%3").arg(anchor.firstLine).arg(anchor.endLine).arg(anchor.top);
    }

    return parts.join(QLatin1Char(' '));
}

/**
 * Source headings from "level text" specs, one per source line from 1.
 */
QList<SourceHeading> sourceHeadings(const QStringList &specs)
{
    QList<SourceHeading> headings;
    int line = 1;

    for (const QString &spec : specs) {
        headings.append({spec.section(QLatin1Char(' '), 0, 0).toInt(), spec.section(QLatin1Char(' '), 1), line, line});
        line++;
    }

    return headings;
}

/**
 * Preview headings from "level text" specs, stacked LinePx apart from 0.
 */
QList<PreviewHeadingGeometry> previewHeadings(const QStringList &specs)
{
    QList<PreviewHeadingGeometry> headings;
    qreal top = 0.0;

    for (const QString &spec : specs) {
        headings.append({spec.section(QLatin1Char(' '), 0, 0).toInt(), spec.section(QLatin1Char(' '), 1), top, top + LinePx});
        top += LinePx;
    }

    return headings;
}

/**
 * Heading pairs as "source-preview" index pairs.
 */
QString pairsToString(const QList<QPair<qsizetype, qsizetype>> &pairs)
{
    QStringList parts;

    for (const auto &pair : pairs) {
        parts << QStringLiteral("%1-%2").arg(pair.first).arg(pair.second);
    }

    return parts.join(QLatin1Char(' '));
}

/**
 * Source headings as "level:text:first-last".
 */
QString headingsToString(const QList<SourceHeading> &headings)
{
    QStringList parts;

    for (const SourceHeading &heading : headings) {
        parts << QStringLiteral("%1:%2:%3-%4").arg(heading.level).arg(heading.text).arg(heading.firstLine).arg(heading.lastLine);
    }

    return parts.join(QLatin1Char(' '));
}

// Fixture: tables (one inside a blockquote) and footnote definitions in the
// middle of the source, which cmark-gfm renders at the document end.
const char *const TablesAndFootnotesDoc =
    "# Title\n" // 1
    "\n" // 2
    "Body with note[^a] here.\n" // 3
    "\n" // 4
    "[^a]: The note\n" // 5
    "    continued.\n" // 6
    "\n" // 7
    "| a | b |\n" // 8
    "|---|---|\n" // 9
    "| 1 | 2 |\n" // 10
    "| 3 | 4 |\n" // 11
    "\n" // 12
    "More[^b] text.\n" // 13
    "\n" // 14
    "> | x | y |\n" // 15
    "> |---|---|\n" // 16
    "> | 5 | 6 |\n" // 17
    "\n" // 18
    "[^b]: Second note.\n" // 19
    "\n" // 20
    "End.\n"; // 21

// Fixture: assorted block types, each separated by a blank line.
const char *const MixedDoc =
    "# Heading\n" // 1
    "\n" // 2
    "Paragraph line one\n" // 3
    "continues here.\n" // 4
    "\n" // 5
    "- item one\n" // 6
    "- item two\n" // 7
    "\n" // 8
    "> quoted\n" // 9
    "> text\n" // 10
    "\n" // 11
    "```\n" // 12
    "code\n" // 13
    "```\n" // 14
    "\n" // 15
    "---\n" // 16
    "\n" // 17
    "Last para"; // 18
} // namespace

/**
 * Unit test for the scroll sync map.
 */
class ScrollSyncTest : public QObject
{
    Q_OBJECT

private slots:
    void parseSourcePosition_data();
    void parseSourcePosition();
    void exporterOptIn();
    void leafBlockAnchors_data();
    void leafBlockAnchors();
    void lookup_data();
    void lookup();
    void reverseLookup_data();
    void reverseLookup();
    void roundTrip_data();
    void roundTrip();
    void invalidMap();
    void dropOverlapping_data();
    void dropOverlapping();
    void longestMonotonicRun_data();
    void longestMonotonicRun();
    void longestMonotonicRunIsLongest();
    void tablesAndFootnotes();
    void normaliseHeadingText_data();
    void normaliseHeadingText();
    void pairHeadings_data();
    void pairHeadings();
    void headingAnchorsMonotonic();
    void fromHeadings();
    void metadataLineCount_data();
    void metadataLineCount();
    void sourceHeadingsFromAst_data();
    void sourceHeadingsFromAst();
};

void ScrollSyncTest::parseSourcePosition_data()
{
    QTest::addColumn<QString>("sourcePosition");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<SourceLineRange>("expected");

    QTest::newRow("single line") << "1:1-1:5" << true << SourceLineRange{1, 1};
    QTest::newRow("multi line") << "3:1-5:12" << true << SourceLineRange{3, 5};
    QTest::newRow("end col 0 ends previous line") << "2:1-4:0" << true << SourceLineRange{2, 3};
    QTest::newRow("end col 0 same line") << "4:1-4:0" << true << SourceLineRange{4, 4};
    QTest::newRow("surrounding whitespace") << " 7:3-8:1 " << true << SourceLineRange{7, 8};
    QTest::newRow("large numbers") << "12000:1-12345:80" << true << SourceLineRange{12000, 12345};
    QTest::newRow("empty") << "" << false << SourceLineRange{};
    QTest::newRow("start only") << "1:1" << false << SourceLineRange{};
    QTest::newRow("missing end col") << "1:1-2" << false << SourceLineRange{};
    QTest::newRow("letters") << "a:1-2:3" << false << SourceLineRange{};
    QTest::newRow("trailing junk") << "1:1-2:3x" << false << SourceLineRange{};
    QTest::newRow("negative") << "-1:1-2:2" << false << SourceLineRange{};
    QTest::newRow("line 0") << "0:1-1:1" << false << SourceLineRange{};
    QTest::newRow("start col 0") << "1:0-1:3" << false << SourceLineRange{};
    QTest::newRow("end before start") << "3:1-2:5" << false << SourceLineRange{};
    QTest::newRow("end col before start col") << "3:5-3:2" << false << SourceLineRange{};
    QTest::newRow("wrong separators") << "1.1-2.3" << false << SourceLineRange{};
}

void ScrollSyncTest::parseSourcePosition()
{
    QFETCH(QString, sourcePosition);
    QFETCH(bool, valid);
    QFETCH(SourceLineRange, expected);

    auto range = SyncMap::parseSourcePosition(sourcePosition);

    QCOMPARE(range.has_value(), valid);

    if (valid) {
        QCOMPARE(range->firstLine, expected.firstLine);
        QCOMPARE(range->lastLine, expected.lastLine);
    }
}

void ScrollSyncTest::exporterOptIn()
{
    const QString markdown = QString::fromUtf8(MixedDoc);
    CmarkGfmExporter exporter;
    QString plain;
    QString withSourcePos;

    exporter.exportToHtml(markdown, plain);
    QVERIFY(!plain.contains(QStringLiteral("data-sourcepos")));

    exporter.exportToHtml(markdown, withSourcePos, true);
    QVERIFY(withSourcePos.contains(QStringLiteral("data-sourcepos")));

    // Explicitly off is byte-identical to the default.
    QString plainAgain;
    exporter.exportToHtml(markdown, plainAgain, false);
    QCOMPARE(plainAgain, plain);
}

void ScrollSyncTest::leafBlockAnchors_data()
{
    QTest::addColumn<QString>("markdown");
    QTest::addColumn<QString>("expectedAnchors");

    QTest::newRow("mixed blocks") << QString::fromUtf8(MixedDoc)
                                  // heading, paragraph, 2 tight list items,
                                  // blockquote paragraph, code, hr, paragraph
                                  << "1-2 3-5 6-7 7-8 9-11 12-15 16-17 18-19";
    QTest::newRow("loose list items hold paragraphs") << "- one\n\n- two\n"
                                                      << "1-2 3-4";
    QTest::newRow("nested list leaf only") << "- outer\n  - inner\n"
                                           << "2-3";
    QTest::newRow("raw html block has no source position") << "para\n\n<div>\nraw\n</div>\n\nafter\n"
                                                           << "1-2 7-8";
    QTest::newRow("empty document") << "" << "";
}

void ScrollSyncTest::leafBlockAnchors()
{
    QFETCH(QString, markdown);
    QFETCH(QString, expectedAnchors);

    QList<SyncAnchor> anchors = SyncMap::leafBlockAnchors(measure(renderWithSourcePositions(markdown)));

    QCOMPARE(anchorsToString(anchors), expectedAnchors);
}

void ScrollSyncTest::lookup_data()
{
    QTest::addColumn<QList<SyncAnchor>>("anchors");
    QTest::addColumn<int>("lines");
    QTest::addColumn<qreal>("contentHeight");
    QTest::addColumn<qreal>("sourceLine");
    QTest::addColumn<qreal>("expectedPosition");

    // Lines 3-4 -> 100..300 px, line 8 -> 500..520 px, 10 lines, 800 px.
    // Control points: (1,0) (3,100) (5,300) (8,500) (9,520) (11,800).
    const QList<SyncAnchor> twoBlocks = {{3, 5, 100, 300}, {8, 9, 500, 520}};

    QTest::newRow("pinned start") << twoBlocks << 10 << 800.0 << 1.0 << 0.0;
    QTest::newRow("before start clamps") << twoBlocks << 10 << 800.0 << -4.0 << 0.0;
    QTest::newRow("leading gap") << twoBlocks << 10 << 800.0 << 2.0 << 50.0;
    QTest::newRow("block top") << twoBlocks << 10 << 800.0 << 3.0 << 100.0;
    QTest::newRow("in block") << twoBlocks << 10 << 800.0 << 3.5 << 150.0;
    QTest::newRow("in block, second line") << twoBlocks << 10 << 800.0 << 4.25 << 225.0;
    QTest::newRow("gap between blocks") << twoBlocks << 10 << 800.0 << 6.5 << 400.0;
    QTest::newRow("trailing gap") << twoBlocks << 10 << 800.0 << 10.0 << 660.0;
    QTest::newRow("pinned end") << twoBlocks << 10 << 800.0 << 11.0 << 800.0;
    QTest::newRow("past end clamps") << twoBlocks << 10 << 800.0 << 99.0 << 800.0;

    // Tall single-line block: an image on line 2 spanning 600 px.
    const QList<SyncAnchor> tall = {{1, 2, 0, 20}, {2, 3, 20, 620}, {3, 4, 620, 640}};
    QTest::newRow("tall block top") << tall << 3 << 640.0 << 2.0 << 20.0;
    QTest::newRow("tall block middle") << tall << 3 << 640.0 << 2.5 << 320.0;
    QTest::newRow("tall block near end") << tall << 3 << 640.0 << 2.9 << 560.0;

    // No anchors: linear across the whole document.
    QTest::newRow("no anchors") << QList<SyncAnchor>() << 9 << 900.0 << 4.0 << 300.0;

    // Adjacent blocks separated by a margin with no source lines between:
    // the later control point wins at the shared line.
    const QList<SyncAnchor> adjacent = {{1, 3, 0, 40}, {3, 4, 60, 80}};
    QTest::newRow("adjacent blocks jump") << adjacent << 3 << 80.0 << 3.0 << 60.0;

    // Anchors that would make the map non-monotonic are dropped.
    // Kept: 1-2, 2-4, 7-8.  Control points ... (4,200) (7,300) ...
    const QList<SyncAnchor> overlapping = {{1, 2, 0, 20}, {2, 4, 100, 200}, {3, 5, 150, 250}, {5, 6, 10, 15}, {7, 8, 300, 400}};
    QTest::newRow("overlap and backwards dropped") << overlapping << 9 << 900.0 << 6.0 << 200.0 + (2.0 / 3.0) * 100.0;

    // Out of document anchors dropped.
    const QList<SyncAnchor> outside = {{3, 50, 100, 200}, {2, 3, 100, 1200}};
    QTest::newRow("outside document dropped") << outside << 9 << 1000.0 << 2.0 << 1000.0 / 9.0;
}

void ScrollSyncTest::lookup()
{
    QFETCH(QList<SyncAnchor>, anchors);
    QFETCH(int, lines);
    QFETCH(qreal, contentHeight);
    QFETCH(qreal, sourceLine);
    QFETCH(qreal, expectedPosition);

    SyncMap map = SyncMap::fromAnchors(anchors, lines, contentHeight);

    QVERIFY(map.isValid());
    QCOMPARE(map.previewPositionAt(sourceLine), expectedPosition);
}

void ScrollSyncTest::reverseLookup_data()
{
    QTest::addColumn<qreal>("previewPosition");
    QTest::addColumn<qreal>("expectedLine");

    QTest::newRow("pinned start") << 0.0 << 1.0;
    QTest::newRow("above start clamps") << -10.0 << 1.0;
    QTest::newRow("leading gap") << 50.0 << 2.0;
    QTest::newRow("in block") << 150.0 << 3.5;
    QTest::newRow("gap between blocks") << 400.0 << 6.5;
    QTest::newRow("in single-line block") << 510.0 << 8.5;
    QTest::newRow("pinned end") << 800.0 << 11.0;
    QTest::newRow("below end clamps") << 9000.0 << 11.0;
}

void ScrollSyncTest::reverseLookup()
{
    QFETCH(qreal, previewPosition);
    QFETCH(qreal, expectedLine);

    SyncMap map = SyncMap::fromAnchors({{3, 5, 100, 300}, {8, 9, 500, 520}}, 10, 800.0);

    QCOMPARE(map.sourceLineAt(previewPosition), expectedLine);
}

void ScrollSyncTest::roundTrip_data()
{
    QTest::addColumn<QString>("markdown");

    QTest::newRow("mixed blocks") << QString::fromUtf8(MixedDoc);
    QTest::newRow("single paragraph") << "Just one line";
    QTest::newRow("table") << "| a | b |\n|---|---|\n| 1 | 2 |\n| 3 | 4 |\n\nafter\n";
}

void ScrollSyncTest::roundTrip()
{
    QFETCH(QString, markdown);

    const int lines = lineCount(markdown);
    const QList<PreviewBlockGeometry> blocks = measure(renderWithSourcePositions(markdown));
    SyncMap map = SyncMap::fromSourcePositions(blocks, lines, lines * LinePx);

    QVERIFY(map.isValid());
    QVERIFY(map.anchorCount() > 0);

    // Source -> preview -> source returns to the same fractional line.
    for (qreal line = 1.0; line <= lines + 1; line += 0.25) {
        qreal position = map.previewPositionAt(line);
        QVERIFY2(qAbs(map.sourceLineAt(position) - line) < 1e-9, qPrintable(QString::number(line)));

        // Synthetic geometry is uniform, so the mapping is exact.
        QCOMPARE(position, (line - 1.0) * LinePx);
    }
}

void ScrollSyncTest::invalidMap()
{
    SyncMap empty;
    QVERIFY(!empty.isValid());
    QCOMPARE(empty.anchorCount(), 0);
    QCOMPARE(empty.previewPositionAt(5.0), 0.0);
    QCOMPARE(empty.sourceLineAt(100.0), 1.0);

    QVERIFY(!SyncMap::fromAnchors({}, 0, 100.0).isValid());

    // Empty rendered document: one line, zero height.
    SyncMap blank = SyncMap::fromSourcePositions({}, 1, 0.0);
    QVERIFY(blank.isValid());
    QCOMPARE(blank.anchorCount(), 0);
    QCOMPARE(blank.previewPositionAt(1.5), 0.0);
    QCOMPARE(blank.sourceLineAt(0.0), 1.0);
}

void ScrollSyncTest::dropOverlapping_data()
{
    QTest::addColumn<QList<SyncAnchor>>("anchors");
    QTest::addColumn<QString>("expected");

    QTest::newRow("empty") << QList<SyncAnchor>() << "";
    QTest::newRow("same-line table cells, first kept")
        << QList<SyncAnchor>{{3, 4, 0, 20}, {8, 9, 40, 60}, {8, 9, 41, 60}, {8, 9, 42, 60}, {10, 11, 60, 80}} << "3-4@0 8-9@40 10-11@60";
    QTest::newRow("partial overlap") << QList<SyncAnchor>{{2, 4, 0, 40}, {3, 5, 20, 60}, {5, 6, 60, 80}} << "2-4@0 5-6@60";
    QTest::newRow("touching ranges kept") << QList<SyncAnchor>{{1, 3, 0, 40}, {3, 4, 40, 60}} << "1-3@0 3-4@40";
    QTest::newRow("contained range") << QList<SyncAnchor>{{1, 10, 0, 200}, {2, 3, 20, 40}, {10, 11, 200, 220}} << "1-10@0 10-11@200";
}

void ScrollSyncTest::dropOverlapping()
{
    QFETCH(QList<SyncAnchor>, anchors);
    QFETCH(QString, expected);

    QCOMPARE(anchorsWithTopsToString(SyncMap::dropOverlapping(anchors)), expected);
}

void ScrollSyncTest::longestMonotonicRun_data()
{
    QTest::addColumn<QList<SyncAnchor>>("anchors");
    QTest::addColumn<QString>("expected");

    QTest::newRow("empty") << QList<SyncAnchor>() << "";
    QTest::newRow("already monotonic") << QList<SyncAnchor>{{1, 2, 0, 20}, {3, 4, 40, 60}, {5, 6, 80, 100}} << "1-2 3-4 5-6";
    QTest::newRow("footnote def mid-source dropped") << QList<SyncAnchor>{{1, 2, 0, 20}, {3, 4, 20, 40}, {5, 7, 180, 220}, {8, 9, 40, 60}, {10, 11, 60, 80}}
                                                     << "1-2 3-4 8-9 10-11";
    QTest::newRow("several footnote defs dropped")
        << QList<SyncAnchor>{{1, 2, 0, 20}, {3, 4, 300, 320}, {5, 6, 20, 40}, {7, 8, 320, 340}, {9, 10, 40, 60}, {11, 12, 60, 80}} << "1-2 5-6 9-10 11-12";
    QTest::newRow("footnote defs at source end kept") << QList<SyncAnchor>{{1, 2, 0, 20}, {3, 4, 20, 40}, {5, 6, 60, 80}, {7, 8, 80, 100}} << "1-2 3-4 5-6 7-8";
    QTest::newRow("footnote def first in source dropped") << QList<SyncAnchor>{{1, 2, 100, 120}, {3, 4, 0, 20}, {5, 6, 20, 40}} << "3-4 5-6";
    QTest::newRow("zero height and touching kept") << QList<SyncAnchor>{{1, 2, 0, 0}, {2, 3, 0, 20}, {3, 4, 20, 40}} << "1-2 2-3 3-4";
    QTest::newRow("overlapping in preview") << QList<SyncAnchor>{{1, 2, 0, 50}, {2, 3, 40, 60}, {3, 4, 60, 80}} << "1-2 3-4";
    QTest::newRow("tie keeps run ending highest") << QList<SyncAnchor>{{1, 2, 0, 20}, {3, 4, 500, 520}, {5, 6, 30, 40}} << "1-2 5-6";
    QTest::newRow("all backwards keeps one") << QList<SyncAnchor>{{1, 2, 80, 100}, {2, 3, 40, 60}, {3, 4, 0, 20}} << "3-4";
}

void ScrollSyncTest::longestMonotonicRun()
{
    QFETCH(QList<SyncAnchor>, anchors);
    QFETCH(QString, expected);

    QCOMPARE(anchorsToString(SyncMap::longestMonotonicRun(anchors)), expected);
}

void ScrollSyncTest::longestMonotonicRunIsLongest()
{
    // Random anchors checked against a quadratic dynamic programme.
    QRandomGenerator random(12345);

    for (int round = 0; round < 50; round++) {
        const int count = random.bounded(1, 200);
        QList<SyncAnchor> anchors;

        for (int i = 0; i < count; i++) {
            qreal top = random.bounded(1000);
            anchors.append({qreal(i + 1), qreal(i + 2), top, top + random.bounded(60)});
        }

        QList<int> best(count, 1);
        int longest = 0;

        for (int i = 0; i < count; i++) {
            for (int j = 0; j < i; j++) {
                if (anchors[j].bottom <= anchors[i].top) {
                    best[i] = qMax(best[i], best[j] + 1);
                }
            }

            longest = qMax(longest, best[i]);
        }

        const QList<SyncAnchor> run = SyncMap::longestMonotonicRun(anchors);

        QCOMPARE(run.size(), longest);

        for (int i = 1; i < run.size(); i++) {
            QVERIFY(run[i].firstLine > run[i - 1].firstLine);
            QVERIFY(run[i].top >= run[i - 1].bottom);
        }
    }
}

void ScrollSyncTest::tablesAndFootnotes()
{
    const QString markdown = QString::fromUtf8(TablesAndFootnotesDoc);
    const int lines = lineCount(markdown);
    qreal contentHeight = 0.0;
    const QList<PreviewBlockGeometry> blocks = measureFlow(renderWithSourcePositions(markdown), contentHeight);

    // Real output: cells on one line share a source line; footnote
    // definitions (lines 5-6, 19) come last in the preview.
    QCOMPARE(anchorsToString(SyncMap::leafBlockAnchors(blocks)), "1-2 3-4 8-9 8-9 10-11 10-11 11-12 11-12 13-14 15-16 15-16 17-18 17-18 21-22 5-7 19-20");

    SyncMap map = SyncMap::fromSourcePositions(blocks, lines, contentHeight);

    // Body leaves kept (one per table row), footnote definitions dropped.
    QCOMPARE(map.anchorCount(), 9);

    // Body blocks stacked in the preview in source order, LinePx per line.
    const QList<QPair<qreal, qreal>> body = {{1, 0}, {3, 20}, {8, 40}, {10, 60}, {11, 80}, {13, 100}, {15, 120}, {17, 140}, {21, 160}};

    for (const auto &[line, top] : body) {
        QCOMPARE(map.previewPositionAt(line), top);
        QCOMPARE(map.sourceLineAt(top + (LinePx / 2.0)), line + 0.5);
    }

    // Footnote definition lines fall in the gap between body blocks rather
    // than jumping to the document end.
    QCOMPARE(map.previewPositionAt(5.5), 40.0);
    QCOMPARE(map.previewPositionAt(19.0), 160.0);

    // The footnotes section (180-240 px) maps to the trailing source gap
    // after the last body block (line 22 to the document end, line 23).
    QCOMPARE(contentHeight, 240.0);
    QCOMPARE(lines, 22);
    QCOMPARE(map.sourceLineAt(210.0), 22.5);
}

void ScrollSyncTest::normaliseHeadingText_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("expected");

    QTest::newRow("plain") << "Introduction" << "introduction";
    QTest::newRow("punctuation and spaces") << "1. What's *new*?  (v2.0)" << "1whatsnewv20";
    QTest::newRow("smart quotes and dashes") << QString::fromUtf8("“Quoted” — text") << "quotedtext";
    QTest::newRow("non-ascii letters") << QString::fromUtf8("Ünïcode Straße") << QString::fromUtf8("ünïcodestraße");
    QTest::newRow("empty") << "" << "";
    QTest::newRow("only punctuation") << "--- !!! ---" << "";
}

void ScrollSyncTest::normaliseHeadingText()
{
    QFETCH(QString, text);
    QFETCH(QString, expected);

    QCOMPARE(SyncMap::normaliseHeadingText(text), expected);
}

void ScrollSyncTest::pairHeadings_data()
{
    QTest::addColumn<QStringList>("source");
    QTest::addColumn<QStringList>("preview");
    QTest::addColumn<QString>("expected");

    QTest::newRow("empty") << QStringList() << QStringList() << "";
    QTest::newRow("no preview headings") << QStringList{"1 A"} << QStringList() << "";
    QTest::newRow("index fast path ignores text") << QStringList{"1 Title", "2 One", "2 Two"} << QStringList{"1 Other", "2 Different", "2 Words"}
                                                  << "0-0 1-1 2-2";
    QTest::newRow("extra raw-HTML heading in preview")
        << QStringList{"1 Title", "2 One", "2 Two"} << QStringList{"1 Title", "2 Raw HTML", "2 One", "2 Two"} << "0-0 1-2 2-3";
    QTest::newRow("missing heading in preview") << QStringList{"1 Title", "2 One", "2 Two", "2 Three"} << QStringList{"1 Title", "2 One", "2 Three"}
                                                << "0-0 1-1 3-2";
    QTest::newRow("same count, different levels -> LCS") << QStringList{"1 Title", "2 One", "2 Two"} << QStringList{"1 Title", "3 One", "2 Two"} << "0-0 2-2";
    QTest::newRow("normalised text matches") << QStringList{"1 Hello, *World*!", "2 It's `code`"} << QStringList{"1 hello world", "2 Extra", "2 It’s code"}
                                             << "0-0 1-2";
    QTest::newRow("level must match") << QStringList{"1 A", "2 B"} << QStringList{"2 A", "2 B", "2 C"} << "1-1";
    QTest::newRow("empty text never pairs by LCS") << QStringList{"1 ", "2 B", "2 ..."} << QStringList{"1 ", "1 X", "2 B", "2 !!"} << "1-2";
    QTest::newRow("empty text pairs by index") << QStringList{"1 ", "2 B"} << QStringList{"1 ", "2 Other"} << "0-0 1-1";
    QTest::newRow("duplicate texts pair in order") << QStringList{"2 Notes", "2 Notes", "2 Notes"} << QStringList{"1 Top", "2 Notes", "2 Notes"} << "1-1 2-2";
}

void ScrollSyncTest::pairHeadings()
{
    QFETCH(QStringList, source);
    QFETCH(QStringList, preview);
    QFETCH(QString, expected);

    QCOMPARE(pairsToString(SyncMap::pairHeadings(sourceHeadings(source), previewHeadings(preview))), expected);
}

void ScrollSyncTest::headingAnchorsMonotonic()
{
    // Fast path pairs by index, but the preview's second heading is
    // rendered out of order (e.g. moved by a raw-HTML layout): it is
    // dropped by the monotonic filter after pairing.
    QList<SourceHeading> source = {{1, "A", 1, 1}, {2, "B", 5, 6}, {2, "C", 10, 10}, {2, "D", 15, 15}};
    QList<PreviewHeadingGeometry> preview = {{1, "A", 0, 30}, {2, "B", 900, 930}, {2, "C", 200, 230}, {2, "D", 400, 430}};

    QCOMPARE(anchorsWithTopsToString(SyncMap::headingAnchors(source, preview)), "1-2@0 10-11@200 15-16@400");

    // Setext heading's two source lines form one range anchor.
    preview[1].top = 100;
    preview[1].bottom = 130;
    QCOMPARE(anchorsWithTopsToString(SyncMap::headingAnchors(source, preview)), "1-2@0 5-7@100 10-11@200 15-16@400");
}

void ScrollSyncTest::fromHeadings()
{
    // Source: headings at lines 1, 10, 20 of a 29-line document.
    const QList<SourceHeading> source = {{1, "Title", 1, 1}, {2, "Middle", 10, 10}, {2, "End", 20, 20}};
    // Preview: an extra raw-HTML heading the source does not list.
    const QList<PreviewHeadingGeometry> preview = {{1, "Title", 0, 40}, {2, "Raw", 100, 120}, {2, "Middle", 300, 330}, {2, "End", 600, 630}};

    SyncMap map = SyncMap::fromHeadings(source, preview, 29, 1000.0);

    QVERIFY(map.isValid());
    QCOMPARE(map.anchorCount(), 3);

    // Headings line up; between them, linear interpolation.
    QCOMPARE(map.previewPositionAt(1.0), 0.0);
    QCOMPARE(map.previewPositionAt(10.0), 300.0);
    QCOMPARE(map.previewPositionAt(10.5), 315.0);
    QCOMPARE(map.previewPositionAt(20.0), 600.0);
    QCOMPARE(map.previewPositionAt(15.5), 465.0);
    QCOMPARE(map.sourceLineAt(630.0), 21.0);

    // Pinned document end.
    QCOMPARE(map.previewPositionAt(30.0), 1000.0);

    // No headings: still a valid, linear whole-document map.
    SyncMap linear = SyncMap::fromHeadings({}, {}, 9, 100.0);
    QVERIFY(linear.isValid());
    QCOMPARE(linear.anchorCount(), 0);
    QCOMPARE(linear.previewPositionAt(5.5), 50.0);
}

void ScrollSyncTest::metadataLineCount_data()
{
    QTest::addColumn<QString>("markdown");
    QTest::addColumn<int>("expected");

    QTest::newRow("none") << "# Title\n\nText" << 0;
    QTest::newRow("empty") << "" << 0;
    QTest::newRow("yaml front matter") << "---\ntitle: X\nauthor: Y\n---\n\n# Title" << 4;
    QTest::newRow("yaml closed by dots") << "---\ntitle: X\n...\n# Title" << 3;
    QTest::newRow("yaml crlf") << "---\r\ntitle: X\r\n---\r\n# Title" << 3;
    QTest::newRow("unclosed yaml") << "---\ntitle: X\n\n# Title" << 0;
    QTest::newRow("thematic break then blank") << "---\n\n# Title\n\n---\n" << 0;
    QTest::newRow("pandoc title block") << "% Title\n% Author\n% Date\n\n# Heading" << 3;
    QTest::newRow("pandoc title continuation") << "% Long\n  title\n% Author\n\nText" << 3;
}

void ScrollSyncTest::metadataLineCount()
{
    QFETCH(QString, markdown);
    QFETCH(int, expected);

    QCOMPARE(SourceHeadings::metadataLineCount(markdown), expected);
}

void ScrollSyncTest::sourceHeadingsFromAst_data()
{
    QTest::addColumn<QString>("markdown");
    QTest::addColumn<QString>("expected");

    QTest::newRow("atx and setext") << "# One\n\nSetext *two*\n------------\n\n### Three `code` ###\n"
                                    << "1:One:1-1 2:Setext two:3-4 3:Three code:6-6";
    QTest::newRow("nested headings excluded") << "# Top\n\n> # Quoted\n\n- # In list\n\n[^n]: Note\n\n    # In footnote\n\n## Next\n\n[^n]"
                                              << "1:Top:1-1 2:Next:11-11";
    QTest::newRow("yaml front matter excluded") << "---\ntitle: X\n---\n\n# Body\n"
                                                << "1:Body:5-5";
    QTest::newRow("pandoc title block excluded") << "% Title\nAuthor\n===\n\n# Body\n"
                                                 << "1:Body:5-5";
    QTest::newRow("raw inline html skipped") << "# A <span>b</span> c\n"
                                             << "1:A b c:1-1";
    QTest::newRow("empty heading") << "#\n\n## B\n"
                                   << "1::1-1 2:B:3-3";
}

void ScrollSyncTest::sourceHeadingsFromAst()
{
    QFETCH(QString, markdown);
    QFETCH(QString, expected);

    std::unique_ptr<MarkdownAST> ast(CmarkGfmAPI::instance()->parse(markdown, false));

    QCOMPARE(headingsToString(SourceHeadings::fromAst(ast.get(), markdown)), expected);
}

QTEST_GUILESS_MAIN(ScrollSyncTest)

#include "scrollsynctest.moc"

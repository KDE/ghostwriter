/*
 * SPDX-FileCopyrightText: 2018-2023 Megan Conkle <megan.conkle@kdemail.net>
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PREVIEWPROXY_H
#define PREVIEWPROXY_H

#include <QObject>
#include <QString>
#include <QVariantList>

namespace ghostwriter
{
/**
 * Web Channel Proxy to the HTML preview data. Object is shared between C++ and
 * JavaScript to pass the live preview's settings/data updates.
 */
class PreviewProxy : public QObject
{
    Q_OBJECT

public:
    /**
     * Constructor.
     */
    explicit PreviewProxy(QObject *parent = nullptr);

    /**
     * Destructor.
     */
    virtual ~PreviewProxy();

    /**
     * Sets the HTML contents of the live preview browser.
     */
    void setHtmlContent(const QString &html);

    /**
     * Returns the HTML contents of the live preview browser.
     */
    Q_INVOKABLE QString htmlContent() const;
    Q_PROPERTY(QString htmlContent READ htmlContent NOTIFY htmlChanged)

    /**
     * Sets the CSS style sheet of the live preview browser.
     */
    void setStyleSheet(const QString &css);

    /**
     * Returns the CSS style sheet used in the live preview browser.
     */
    Q_INVOKABLE QString styleSheet() const;
    Q_PROPERTY(QString styleSheet READ styleSheet NOTIFY styleSheetChanged)

    /**
     * Sets whether math rendering is enabled in the live preview.
     */
    void setMathEnabled(bool enabled);

    /**
     * Returns true if math rendering is enabled in the live preview,
     * false otherwise.
     */
    Q_INVOKABLE bool mathEnabled() const;
    Q_PROPERTY(bool mathEnabled READ mathEnabled NOTIFY mathToggled)

    /**
     * Sets whether scroll sync is enabled.  When enabled, the preview page
     * measures sync geometry after each render and reports it with
     * reportSyncGeometry().
     */
    void setScrollSyncEnabled(bool enabled);

    /**
     * Returns true if scroll sync is enabled, false otherwise.
     */
    Q_INVOKABLE bool scrollSyncEnabled() const;
    Q_PROPERTY(bool scrollSyncEnabled READ scrollSyncEnabled NOTIFY scrollSyncToggled)

    /**
     * Called by the preview page after each render with raw sync geometry
     * of every element carrying a source position, in document order.
     * blocks is a flat list, four entries per element: source position
     * string, depth (number of source-position ancestors), top and bottom
     * (document pixels).  contentHeight is the full document height.
     * Measurement only: all mapping is done on the Qt side.
     */
    Q_INVOKABLE void reportSyncGeometry(const QVariantList &blocks, double contentHeight);

    /**
     * Called by the preview page on user scroll input (scroll sync only).
     * kind is "wheel", "key" or "touch" (momentary), "press" (scrollbar
     * drag, autoscroll, selection drag) or "release" (end of a press).
     */
    Q_INVOKABLE void reportPreviewInput(const QString &kind);

    /**
     * Called by the preview page whenever it scrolls (scroll sync only)
     * with the document position at its sync point (viewport centre).
     * The page keeps at most one call in flight, latest wins.
     */
    Q_INVOKABLE void reportPreviewScroll(double centreY);

    /**
     * Called by the preview page after a render that carries no source
     * positions, with raw geometry of the headings that are direct children
     * of the preview root container, in document order.  headings is a
     * flat list, four entries per heading: level (1-6), text content, top
     * and bottom (document pixels).  contentHeight is the full document
     * height.  Measurement only: pairing is done on the Qt side.
     */
    Q_INVOKABLE void reportHeadingGeometry(const QVariantList &headings, double contentHeight);

signals:
    /**
     * Emitted when the HTML content changes.
     */
    void htmlChanged(const QString &html);

    /**
     * Emitted when the style sheet changes.
     */
    void styleSheetChanged(const QString &css);

    /**
     * Emitted when the math rendering is toggled.
     */
    void mathToggled(bool enabled);

    /**
     * Emitted when scroll sync is toggled.
     */
    void scrollSyncToggled(bool enabled);

    /**
     * Emitted when the preview page reports new sync geometry.
     */
    void syncGeometryReported(const QVariantList &blocks, double contentHeight);

    /**
     * Emitted when the preview page reports user scroll input.
     */
    void previewInputReported(const QString &kind);

    /**
     * Emitted when the preview page reports a scroll.
     */
    void previewScrollReported(double centreY);

    /**
     * Emitted when the preview page reports new heading geometry.
     */
    void headingGeometryReported(const QVariantList &headings, double contentHeight);

private:
    QString m_htmlContent;
    QString m_styleSheet;
    bool m_mathEnabled;
    bool m_scrollSyncEnabled;
};

} // namespace ghostwriter

#endif // PREVIEWPROXY_H

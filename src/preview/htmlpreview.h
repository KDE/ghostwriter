/*
 * SPDX-FileCopyrightText: 2014-2023 Megan Conkle <megan.conkle@kdemail.net>
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HTML_PREVIEW_H
#define HTML_PREVIEW_H

#include <QScopedPointer>
#include <QString>
#include <QWidget>

#include <optional>

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#include <QtWebEngineWidgets>
#else
#include <QtWebEngineWidgets/QWebEngineView>
#endif

#include "editor/markdowndocument.h"
#include "export/exporter.h"

namespace ghostwriter
{
/**
 * Live HTML Preview window.
 */
class HtmlPreviewPrivate;
class HtmlPreview : public QWebEngineView
{
    Q_OBJECT
    Q_DECLARE_PRIVATE(HtmlPreview)

public:
    /**
     * Constructor.  Takes text document to be rendered as HTML as
     * parameter.
     */
    HtmlPreview
    (
        MarkdownDocument *document,
        Exporter *exporter,
        QWidget *parent = nullptr
    );

    /**
     * Destructor.
     */
    virtual ~HtmlPreview();

    /**
     * Customize QtWebEngine context menu.
     */
    void contextMenuEvent(QContextMenuEvent *event) override;

    /**
     * Returns true if a sync map is available for the current render.
     */
    bool hasSyncMap() const;

    /**
     * Returns the fractional source line at the preview's sync point, as
     * last reported by the preview page, or nullopt if unknown (no sync
     * map, or no scroll reported since the page loaded).
     */
    std::optional<qreal> sourceLineAtSyncPoint() const;

    /**
     * Drops any queued (not yet dispatched) sync scroll of the preview,
     * e.g. because the preview has become the driving pane.
     */
    void cancelPendingSyncScroll();

signals:
    /**
     * Emitted when the sync map has been rebuilt from newly measured
     * preview geometry (i.e., after a render).
     */
    void syncMapChanged();

    /**
     * Emitted when the sync map is discarded (page reload, scroll sync
     * toggled).  No sync is possible until the next syncMapChanged().
     */
    void syncMapInvalidated();

    /**
     * Emitted when the user starts scroll input in the preview (scroll
     * sync only).  press is true for press-to-release input (scrollbar
     * drag, autoscroll), ended by userInputEnded(); false for momentary
     * input (wheel/touchpad, scroll keys, touch).
     */
    void userInput(bool press);

    /**
     * Emitted when press-to-release preview input ends.
     */
    void userInputEnded();

    /**
     * Emitted when the preview page reports that it scrolled (scroll sync
     * only), whatever the cause.
     */
    void scrolled();

public slots:
    /**
     * Call this method to re-render the HTML for the document.
     */
    void updatePreview();

    /**
     * Call this method to navigate to the HTML heading tag (h1 - h6)
     * having the given sequence number.  For example, to navigate to the
     * very first heading in the document, pass in a value of 1.  To go
     * to the second heading that appears in the document, pass in a value
     * of 2, etc.
     */
    void navigateToHeading(int headingSequenceNumber);

    /**
     * Call this method to set the HTML exporter used in
     * generating HTML from the Markdown document.
     */
    void setHtmlExporter(Exporter *exporter);

    /**
     * Call this method to change the CSS style sheet code.
     */
    void setStyleSheet(const QString &css);

    /**
     * Call this method to enable or disable math rendering.
     */
    void setMathEnabled(bool enabled);

    /**
     * Call this method to enable or disable scroll sync.  When enabled,
     * preview renders carry source positions and a sync map is built
     * from the measured preview geometry.  When disabled, the preview
     * behaves as if scroll sync did not exist.
     */
    void setScrollSyncEnabled(bool enabled);

    /**
     * Scrolls the preview so that its sync point (viewport centre) shows
     * the content at the given fractional source line (see SyncMap).
     * Does nothing if scroll sync is disabled or no sync map is available.
     * Scroll requests are coalesced, latest wins, with at most one
     * request in flight to the preview page.
     */
    void syncToSourceLine(qreal sourceLine);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    QScopedPointer<HtmlPreviewPrivate> d_ptr;

};
} // namespace ghostwriter

#endif

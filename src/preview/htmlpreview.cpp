/*
 * SPDX-FileCopyrightText: 2014-2024 Megan Conkle <megan.conkle@kdemail.net>
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFuture>
#include <QFutureWatcher>
#include <QMenu>
#include <QStack>
#include <QString>
#include <QTextStream>
#include <QVariant>
#include <QWebChannel>
#include <QtConcurrentRun>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#endif

#include "export/exporter.h"
#include "htmlpreview.h"
#include "logging.h"
#include "previewproxy.h"
#include "sandboxedwebpage.h"
#include "scrollsync/sourceheadings.h"
#include "scrollsync/syncmap.h"

#include <functional>
#include <optional>

namespace ghostwriter
{
class HtmlPreviewPrivate
{
    Q_DECLARE_PUBLIC(HtmlPreview)

public:
    HtmlPreviewPrivate(HtmlPreview *q_ptr)
        : q_ptr(q_ptr)
    {
        proxy = new PreviewProxy(q_ptr);
    }

    ~HtmlPreviewPrivate()
    {
        ;
    }

    HtmlPreview *q_ptr;

    MarkdownDocument *document;
    bool updateInProgress;
    bool updateAgain;
    PreviewProxy *proxy;
    QString baseUrl;
    QRegularExpression headingTagExp;
    Exporter *exporter;
    QString wrapperHtml;
    QFutureWatcher<QString> *futureWatcher;

    // Scroll sync.
    bool scrollSyncEnabled = false;
    SyncMap syncMap;
    int renderingLineCount = 0; // Source lines of the render in progress.
    int renderedLineCount = 0; // Source lines of the displayed render.
    QList<SourceHeading> renderingHeadings; // Top-level headings of the render in progress.
    QList<SourceHeading> renderedHeadings; // Top-level headings of the displayed render.
    bool syncScrollInFlight = false;
    std::optional<qreal> pendingSyncScroll;
    std::optional<qreal> previewSyncPoint; // Last reported centre (px).
    QElapsedTimer syncScrollTimer;

    void onHtmlReady();
    void onSyncGeometryReported(const QVariantList &blocks, double contentHeight);
    void onHeadingGeometryReported(const QVariantList &headings, double contentHeight);
    void rebuildSyncMap(const std::function<SyncMap()> &build);
    void requestSyncScroll(qreal previewPosition);
    void onLoadFinished(bool ok);

    /**
     * Sets the base directory path for determining resource
     * paths relative to the web page being previewed.
     * This method is called whenever the file path changes.
     */
    void updateBaseDir();
    /*
    * Sets the HTML contents to display, and creates a backup of the old
    * HTML for diffing to scroll to the first difference whenever
    * updatePreview() is called.
    */
    void setHtmlContent(const QString &html);

    static QString exportToHtml(const QString &text, Exporter *exporter, bool sourcePositionsEnabled);
};

HtmlPreview::HtmlPreview
(
    MarkdownDocument *document,
    Exporter *exporter,
    QWidget *parent
) : QWebEngineView(parent),
    d_ptr(new HtmlPreviewPrivate(this))
{
    Q_D(HtmlPreview);
    
    d->document = document;
    d->updateInProgress = false;
    d->updateAgain = false;
    d->exporter = exporter;
    d->proxy->setMathEnabled(d->exporter->supportsMath());

    d->baseUrl = "";

    this->setPage(new SandboxedWebPage(this));
    this->settings()->setDefaultTextEncoding("utf-8");
    this->settings()->setAttribute(
        QWebEngineSettings::LocalContentCanAccessFileUrls,
        true);
    this->settings()->setAttribute(
        QWebEngineSettings::LocalContentCanAccessRemoteUrls,
        true);
    this->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    this->page()->action(QWebEnginePage::Reload)->setVisible(false);
    this->page()->action(QWebEnginePage::ReloadAndBypassCache)
        ->setVisible(false);
    this->page()->action(QWebEnginePage::OpenLinkInThisWindow)
        ->setVisible(false);
    this->page()->action(QWebEnginePage::OpenLinkInNewWindow)
        ->setVisible(false);
    this->page()->action(QWebEnginePage::ViewSource)->setVisible(false);
    this->page()->action(QWebEnginePage::SavePage)->setVisible(false);
    QWebEngineProfile::defaultProfile()
        ->setHttpCacheType(QWebEngineProfile::NoCache);
    QWebEngineProfile::defaultProfile()->clearHttpCache();
    QWebEngineProfile::defaultProfile()->clearAllVisitedLinks();

    this->connect(
        this,
        &QWebEngineView::loadFinished,
        [d](bool ok) {
            d->onLoadFinished(ok);
        }
    );

    d->headingTagExp.setPattern("^[Hh][1-6]$");

    d->futureWatcher = new QFutureWatcher<QString>(this);
    this->connect(
        d->futureWatcher,
        &QFutureWatcher<QString>::finished,
        [d]() {
            d->onHtmlReady();
        }
    );

    this->connect(
        document,
        &MarkdownDocument::filePathChanged,
        [d]() {
            d->updateBaseDir();
        }
    );

    // Set zoom factor for Chromium browser to account for system DPI settings,
    // since Chromium assumes 96 DPI as a fixed resolution.
    //
    qreal horizontalDpi =
        QGuiApplication::primaryScreen()->logicalDotsPerInchX();
    this->setZoomFactor((horizontalDpi / 96.0));

    this->connect(d->proxy, &PreviewProxy::syncGeometryReported, this, [d](const QVariantList &blocks, double contentHeight) {
        d->onSyncGeometryReported(blocks, contentHeight);
    });
    this->connect(d->proxy, &PreviewProxy::previewInputReported, this, [this, d](const QString &kind) {
        if (!d->scrollSyncEnabled) {
            return;
        }

        if (QStringLiteral("release") == kind) {
            emit userInputEnded();
        } else {
            emit userInput(QStringLiteral("press") == kind);
        }
    });
    this->connect(d->proxy, &PreviewProxy::previewScrollReported, this, [this, d](double centreY) {
        if (!d->scrollSyncEnabled) {
            return;
        }

        d->previewSyncPoint = centreY;
        emit scrolled();
    });
    this->connect(d->proxy, &PreviewProxy::headingGeometryReported, this, [d](const QVariantList &headings, double contentHeight) {
        d->onHeadingGeometryReported(headings, contentHeight);
    });

    QWebChannel *channel = new QWebChannel(this);
    channel->registerObject(QStringLiteral("previewProxy"), d->proxy);
    this->page()->setWebChannel(channel);

    QFile wrapperHtmlFile(":/resources/preview.html");

    if (!wrapperHtmlFile.open(QFile::ReadOnly | QFile::Text)) {
        d->wrapperHtml = tr("Error loading resources/preview.html");
    } else {
        QTextStream stream(&wrapperHtmlFile);
        d->wrapperHtml = stream.readAll();
        wrapperHtmlFile.close();
    }

    // Set the base URL and load the preview using wrapperHtml above.
    d->updateBaseDir();
}

HtmlPreview::~HtmlPreview()
{
    Q_D(HtmlPreview);
    
    // Wait for thread to finish if in the middle of updating the preview.
    d->futureWatcher->waitForFinished();
}

void HtmlPreview::contextMenuEvent(QContextMenuEvent *event)
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QMenu *menu = page()->createStandardContextMenu();
#else
    QMenu *menu = createStandardContextMenu();
#endif

    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(event->globalPos());
}

void HtmlPreview::updatePreview()
{
    Q_D(HtmlPreview);
    
    if (d->updateInProgress) {
        d->updateAgain = true;
        return;
    }

    if (this->isVisible()) {
        // Some markdown processors don't handle empty text very well
        // and will err.  Thus, only pass in text from the document
        // into the markdown processor if the text isn't empty or null.
        //
        if (d->document->isEmpty()) {
            d->setHtmlContent("");
        } else if (nullptr != d->exporter) {
            QString text = d->document->toPlainText();

            if (!text.isNull() && !text.isEmpty()) {
                d->updateInProgress = true;
                d->renderingLineCount = text.count(QLatin1Char('\n')) + 1;

                // Source anchors for exporters without source positions.
                // The document is re-parsed on every change, so its AST
                // matches text.
                d->renderingHeadings = d->scrollSyncEnabled ? SourceHeadings::fromAst(d->document->markdownAST(), text) : QList<SourceHeading>();

                QFuture<QString> future = QtConcurrent::run(&HtmlPreviewPrivate::exportToHtml, text, d->exporter, d->scrollSyncEnabled);
                d->futureWatcher->setFuture(future);
            }
        }
    }
}

bool HtmlPreview::hasSyncMap() const
{
    Q_D(const HtmlPreview);

    return d->scrollSyncEnabled && d->syncMap.isValid();
}

void HtmlPreview::setScrollSyncEnabled(bool enabled)
{
    Q_D(HtmlPreview);

    if (enabled == d->scrollSyncEnabled) {
        return;
    }

    d->scrollSyncEnabled = enabled;
    d->syncMap = SyncMap();
    d->pendingSyncScroll.reset();
    d->previewSyncPoint.reset();
    d->proxy->setScrollSyncEnabled(enabled);
    emit syncMapInvalidated();

    // Re-render so that source positions are added or removed.
    updatePreview();
}

std::optional<qreal> HtmlPreview::sourceLineAtSyncPoint() const
{
    Q_D(const HtmlPreview);

    if (!d->scrollSyncEnabled || !d->syncMap.isValid() || !d->previewSyncPoint) {
        return std::nullopt;
    }

    return d->syncMap.sourceLineAt(*d->previewSyncPoint);
}

void HtmlPreview::cancelPendingSyncScroll()
{
    Q_D(HtmlPreview);

    d->pendingSyncScroll.reset();
}

void HtmlPreview::syncToSourceLine(qreal sourceLine)
{
    Q_D(HtmlPreview);

    if (!d->scrollSyncEnabled || !d->syncMap.isValid() || !isVisible()) {
        return;
    }

    d->requestSyncScroll(d->syncMap.previewPositionAt(sourceLine));
}

void HtmlPreview::navigateToHeading(int headingSequenceNumber)
{
    this->page()->runJavaScript
    (
        QString
        (
            "scrollToHeading(%1);"
        ).arg(headingSequenceNumber)
    );
}

void HtmlPreview::setHtmlExporter(Exporter *exporter)
{
    Q_D(HtmlPreview);
    
    d->exporter = exporter;
    d->setHtmlContent("");
    d->proxy->setMathEnabled(d->exporter->supportsMath());
    updatePreview();
}

void HtmlPreview::setStyleSheet(const QString &css)
{
    Q_D(HtmlPreview);

    d->proxy->setStyleSheet(css);
}

void HtmlPreview::setMathEnabled(bool enabled)
{
    Q_D(HtmlPreview);

    d->proxy->setMathEnabled(enabled);
}

void HtmlPreviewPrivate::onHtmlReady()
{
    Q_Q(HtmlPreview);

    renderedLineCount = renderingLineCount;
    renderedHeadings = renderingHeadings;
    setHtmlContent(futureWatcher->result());
    updateInProgress = false;

    if (updateAgain) {
        updateAgain = false;
        q->updatePreview();
    }

}

namespace
{
// The preview page reports geometry as a flat list, four entries per
// element: two element-specific values, then top and bottom (document
// pixels).  See PreviewProxy.
template<typename Geometry, typename Make>
QList<Geometry> unpackGeometry(const QVariantList &flat, Make make)
{
    QList<Geometry> geometry;
    geometry.reserve(flat.size() / 4);

    for (qsizetype i = 0; (i + 3) < flat.size(); i += 4) {
        geometry.append(make(flat[i], flat[i + 1], flat[i + 2].toReal(), flat[i + 3].toReal()));
    }

    return geometry;
}
} // namespace

void HtmlPreviewPrivate::onSyncGeometryReported(const QVariantList &blocks, double contentHeight)
{
    rebuildSyncMap([&]() {
        const auto geometry = unpackGeometry<PreviewBlockGeometry>(blocks, [](const QVariant &sourcePosition, const QVariant &depth, qreal top, qreal bottom) {
            return PreviewBlockGeometry{sourcePosition.toString(), depth.toInt(), top, bottom};
        });

        return SyncMap::fromSourcePositions(geometry, qMax(1, renderedLineCount), contentHeight);
    });
}

void HtmlPreviewPrivate::onHeadingGeometryReported(const QVariantList &headings, double contentHeight)
{
    rebuildSyncMap([&]() {
        const auto geometry = unpackGeometry<PreviewHeadingGeometry>(headings, [](const QVariant &level, const QVariant &text, qreal top, qreal bottom) {
            return PreviewHeadingGeometry{level.toInt(), text.toString(), top, bottom};
        });

        return SyncMap::fromHeadings(renderedHeadings, geometry, qMax(1, renderedLineCount), contentHeight);
    });
}

void HtmlPreviewPrivate::rebuildSyncMap(const std::function<SyncMap()> &build)
{
    Q_Q(HtmlPreview);

    if (!scrollSyncEnabled) {
        return;
    }

    QElapsedTimer timer;
    timer.start();

    syncMap = build();

    qCDebug(lcScrollSync) << "sync map rebuilt:" << syncMap.anchorCount() << "anchors," << renderedLineCount << "lines in" << (timer.nsecsElapsed() / 1000)
                          << "us";

    emit q->syncMapChanged();
}

void HtmlPreviewPrivate::requestSyncScroll(qreal previewPosition)
{
    Q_Q(HtmlPreview);

    // Latest wins: while a scroll is in flight, only remember the newest.
    if (syncScrollInFlight) {
        pendingSyncScroll = previewPosition;
        return;
    }

    syncScrollInFlight = true;
    syncScrollTimer.start();

    q->page()->runJavaScript(QStringLiteral("scrollSyncTo(%1);").arg(previewPosition, 0, 'f', 2), [this](const QVariant &) {
        syncScrollInFlight = false;
        qCDebug(lcScrollSync) << "preview scroll round trip" << (syncScrollTimer.nsecsElapsed() / 1000) << "us";

        if (pendingSyncScroll) {
            qreal next = *pendingSyncScroll;
            pendingSyncScroll.reset();
            requestSyncScroll(next);
        }
    });
}

void HtmlPreviewPrivate::onLoadFinished(bool ok)
{
    Q_Q(HtmlPreview);
    
    if (ok) {
        q->page()->runJavaScript(
            "document.documentElement.contentEditable = false;");
    }
}

void HtmlPreviewPrivate::updateBaseDir()
{
    Q_Q(HtmlPreview);
    
    if (!document->filePath().isNull() && !document->filePath().isEmpty()) {
        // Note that a forward slash ("/") is appended to the path to
        // ensure it works.  If the slash isn't there, then it won't
        // recognize the base URL for some reason.
        //
        baseUrl = QUrl::fromLocalFile(
            QFileInfo(document->filePath()).dir().absolutePath() 
                      + "/").toString();
    } else {
        this->baseUrl = "";
    }

    // A new page discards the old page's geometry and any scroll in flight.
    syncMap = SyncMap();
    syncScrollInFlight = false;
    pendingSyncScroll.reset();
    previewSyncPoint.reset();
    emit q->syncMapInvalidated();

    q->setHtml(wrapperHtml, QUrl(baseUrl));
    q->updatePreview();
}

void HtmlPreview::closeEvent(QCloseEvent *event)
{
    Q_UNUSED(event);
    Q_D(HtmlPreview);
    
    d->setHtmlContent("");
}

void HtmlPreviewPrivate::setHtmlContent(const QString &html)
{
    this->proxy->setHtmlContent(html);
}

QString HtmlPreviewPrivate::exportToHtml(const QString &text, Exporter *exporter, bool sourcePositionsEnabled)
{
    QString html;

    // Enable smart typography for preview, if available for the exporter.
    bool smartTypographyEnabled = exporter->smartTypographyEnabled();
    exporter->setSmartTypographyEnabled(true);

    // Export to HTML.  Source positions are for the preview's sync map
    // only; passing them per call keeps file export and Copy HTML clean.
    exporter->exportToHtml(text, html, sourcePositionsEnabled);

    // Put smart typography setting back to the way it was before
    // so that the last setting used during document export is remembered.
    //
    exporter->setSmartTypographyEnabled(smartTypographyEnabled);

    return html;
}
} // namespace ghostwriter

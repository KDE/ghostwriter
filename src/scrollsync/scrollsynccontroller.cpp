/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QElapsedTimer>
#include <QEvent>
#include <QScrollBar>

#include "editor/markdowneditor.h"
#include "logging.h"
#include "preview/htmlpreview.h"
#include "scrollsynccontroller.h"

namespace ghostwriter
{
ScrollSyncController::ScrollSyncController(MarkdownEditor *editor, HtmlPreview *preview, QObject *parent)
    : QObject(parent)
    , m_editor(editor)
    , m_preview(preview)
    , m_enabled(false)
    , m_machine([this]() {
        return m_clock.elapsed();
    })
{
    m_clock.start();
    m_pollTimer.setSingleShot(true);

    connect(&m_pollTimer, &QTimer::timeout, this, [this]() {
        execute(m_machine.poll());
    });

    // Relayout events come in bursts (resize drag, show/hide reflowing
    // both panes); handle them once per event loop turn.
    m_relayoutTimer.setSingleShot(true);
    m_relayoutTimer.setInterval(0);

    connect(&m_relayoutTimer, &QTimer::timeout, this, [this]() {
        const auto scope = m_relayoutIncludesPreview ? DrivingPaneStateMachine::Relayout::IncludesPreview : DrivingPaneStateMachine::Relayout::SourceOnly;
        m_relayoutIncludesPreview = false;

        if (m_enabled) {
            execute(m_machine.relayout(scope));
        }
    });

    // Not ready until the preview reports a sync map.
    m_machine.previewHidden();

    // Source pane: any user activity makes it driving.  Input events are
    // seen before they are handled; cursor and text changes also cover
    // activity from outside the editor widget (find/replace, outline).
    m_editor->installEventFilter(this);
    m_editor->viewport()->installEventFilter(this);
    m_editor->verticalScrollBar()->installEventFilter(this);
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &ScrollSyncController::onSourceActivity);
    connect(m_editor, &QPlainTextEdit::textChanged, this, &ScrollSyncController::onSourceActivity);

    connect(m_editor->verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
        if (m_enabled) {
            execute(m_machine.scrolled(Pane::Source));
        }
    });

    // Preview pane.
    connect(m_preview, &HtmlPreview::userInput, this, &ScrollSyncController::onPreviewInput);
    connect(m_preview, &HtmlPreview::userInputEnded, this, [this]() {
        if (m_enabled) {
            execute(m_machine.inputEnded());
        }
    });
    connect(m_preview, &HtmlPreview::scrolled, this, [this]() {
        if (m_enabled) {
            execute(m_machine.scrolled(Pane::Preview));
        }
    });
    connect(m_preview, &HtmlPreview::syncMapChanged, this, &ScrollSyncController::onSyncMapChanged);
    connect(m_preview, &HtmlPreview::syncMapInvalidated, this, &ScrollSyncController::updatePreviewReadiness);

    // Preview visibility and size.
    m_preview->installEventFilter(this);
}

ScrollSyncController::~ScrollSyncController()
{
}

void ScrollSyncController::setEnabled(bool enabled)
{
    m_enabled = enabled;
    m_pollTimer.stop();
    m_relayoutTimer.stop();
    m_relayoutIncludesPreview = false;

    // Start from the source pane, as it holds the caret, with no preview
    // state carried over; the preview is shown once it has a sync map.
    m_machine.previewHidden();
    m_preview->setScrollSyncEnabled(enabled);
    updatePreviewReadiness();
}

bool ScrollSyncController::eventFilter(QObject *watched, QEvent *event)
{
    if (m_enabled && (m_preview == watched)) {
        switch (event->type()) {
        case QEvent::Show:
        case QEvent::Hide:
            updatePreviewReadiness();
            requestRelayout(true);
            break;
        case QEvent::Resize:
            requestRelayout(true);
            break;
        default:
            break;
        }
    } else if (m_enabled) {
        switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::InputMethod:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
        case QEvent::TouchBegin:
        case QEvent::TouchUpdate:
            onSourceActivity();
            break;
        case QEvent::Resize:
            // Editor viewport: window resize, preview show/hide,
            // distraction-free toggle, editor margins.
            if (m_editor->viewport() == watched) {
                requestRelayout(false);
            }
            break;
        case QEvent::FontChange:
            // Editor font and zoom.
            if (m_editor == watched) {
                requestRelayout(false);
            }
            break;
        default:
            break;
        }
    }

    return QObject::eventFilter(watched, event);
}

void ScrollSyncController::onSyncMapChanged()
{
    if (!m_enabled) {
        return;
    }

    if (m_machine.previewVisible()) {
        execute(m_machine.previewContentChanged());
    } else {
        // First map for this page (or since shown): preview is ready.
        updatePreviewReadiness();
    }
}

void ScrollSyncController::updatePreviewReadiness()
{
    if (!m_enabled) {
        return;
    }

    const bool ready = m_preview->isVisible() && m_preview->hasSyncMap();

    if (ready == m_machine.previewVisible()) {
        return;
    }

    qCDebug(lcScrollSync) << "preview" << (ready ? "ready" : "hidden or loading");
    execute(ready ? m_machine.previewShown() : m_machine.previewHidden());
}

void ScrollSyncController::requestRelayout(bool includesPreview)
{
    m_relayoutIncludesPreview = m_relayoutIncludesPreview || includesPreview;

    if (!m_relayoutTimer.isActive()) {
        m_relayoutTimer.start();
    }
}

void ScrollSyncController::onSourceActivity()
{
    if (m_enabled) {
        execute(m_machine.userInput(Pane::Source));
    }
}

void ScrollSyncController::sourceNavigated()
{
    onSourceActivity();
}

void ScrollSyncController::onPreviewInput(bool press)
{
    if (!m_enabled) {
        return;
    }

    const bool takingOver = (Pane::Preview != m_machine.drivingPane());

    execute(m_machine.userInput(Pane::Preview, press ? DrivingPaneStateMachine::Input::Press : DrivingPaneStateMachine::Input::Momentary));

    // Queued sync scrolls of the preview would fight the user's input.
    if (takingOver && (Pane::Preview == m_machine.drivingPane())) {
        m_preview->cancelPendingSyncScroll();
        qCDebug(lcScrollSync) << "preview is now the driving pane";
    }
}

void ScrollSyncController::execute(Command command)
{
    switch (command) {
    case Command::SyncPreviewFromSource:
        syncPreviewFromSource();
        break;
    case Command::SyncSourceFromPreview:
        syncSourceFromPreview();
        break;
    case Command::Defer:
    case Command::None:
        break;
    }

    // (Re-)arm the deferred re-sync, if any is waiting on time.
    const std::optional<qint64> wait = m_machine.msUntilPoll();

    if (wait) {
        m_pollTimer.start(int(*wait));
    } else {
        m_pollTimer.stop();
    }
}

void ScrollSyncController::syncPreviewFromSource()
{
    // The state machine only asks for sync while the preview is ready.
    if (!m_enabled) {
        return;
    }

    QElapsedTimer timer;
    timer.start();

    // Sync point = vertical centre of the viewport.
    qreal sourceLine = m_editor->sourceLineAt(m_editor->viewport()->height() / 2);
    m_preview->syncToSourceLine(sourceLine);

    qCDebug(lcScrollSync) << "sync preview from source line" << sourceLine << ": lookup + bridge dispatch" << (timer.nsecsElapsed() / 1000) << "us";
}

void ScrollSyncController::syncSourceFromPreview()
{
    if (!m_enabled) {
        return;
    }

    const std::optional<qreal> sourceLine = m_preview->sourceLineAtSyncPoint();

    if (!sourceLine) {
        return;
    }

    QElapsedTimer timer;
    timer.start();

    {
        // The source pane's resulting scroll is not the user's.
        DrivingPaneStateMachine::SyncWriteGuard guard(m_machine, Pane::Source);
        m_editor->scrollToSourceLine(*sourceLine, m_editor->viewport()->height() / 2);
    }

    qCDebug(lcScrollSync) << "sync source from preview: source line" << *sourceLine << "in" << (timer.nsecsElapsed() / 1000) << "us";
}
} // namespace ghostwriter

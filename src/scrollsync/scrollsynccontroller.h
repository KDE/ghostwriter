/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCROLLSYNC_SCROLLSYNCCONTROLLER_H
#define SCROLLSYNC_SCROLLSYNCCONTROLLER_H

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include "drivingpane.h"

namespace ghostwriter
{
class MarkdownEditor;
class HtmlPreview;

/**
 * Wires scroll sync between the source pane and the preview pane.
 *
 * Feeds user input and scrolls of both panes into a
 * DrivingPaneStateMachine and executes its commands: the driving pane's
 * scrolls move the other pane so that both sync points (viewport centres)
 * show corresponding content.  Sync writes to the source pane are
 * bracketed by the state machine's re-entrancy guard.
 *
 * The preview counts as shown (ready) only while it is visible and has a
 * sync map for its current page; page reload or hiding makes it hidden.
 * Relayout (pane resize, editor font change) is coalesced to one
 * relayout() per event loop turn.
 */
class ScrollSyncController : public QObject
{
    Q_OBJECT

public:
    ScrollSyncController(MarkdownEditor *editor, HtmlPreview *preview, QObject *parent = nullptr);
    ~ScrollSyncController() override;

public slots:
    /**
     * Enables or disables scroll sync.  When disabled, neither pane is
     * touched and the preview behaves as without scroll sync.
     */
    void setEnabled(bool enabled);

    /**
     * Notifies that the user navigated the source pane by other means
     * than direct editor input (e.g. outline selection).  Makes the source
     * pane the driving pane even when the caret did not move.
     */
    void sourceNavigated();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    using Pane = DrivingPaneStateMachine::Pane;
    using Command = DrivingPaneStateMachine::Command;

    MarkdownEditor *m_editor;
    HtmlPreview *m_preview;
    bool m_enabled;
    QElapsedTimer m_clock;
    DrivingPaneStateMachine m_machine;
    QTimer m_pollTimer;
    QTimer m_relayoutTimer;
    // Whether the pending relayout burst includes the preview's layout.
    bool m_relayoutIncludesPreview = false;

    void onSourceActivity();
    void onPreviewInput(bool press);
    void onSyncMapChanged();
    void updatePreviewReadiness();
    void requestRelayout(bool includesPreview);
    void execute(Command command);
    void syncPreviewFromSource();
    void syncSourceFromPreview();
};
} // namespace ghostwriter

#endif // SCROLLSYNC_SCROLLSYNCCONTROLLER_H

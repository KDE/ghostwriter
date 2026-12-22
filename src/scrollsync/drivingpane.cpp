/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <utility>

#include "drivingpane.h"

namespace ghostwriter
{
using Command = DrivingPaneStateMachine::Command;
using Pane = DrivingPaneStateMachine::Pane;

DrivingPaneStateMachine::DrivingPaneStateMachine(Clock clock)
    : m_clock(std::move(clock))
{
}

Pane DrivingPaneStateMachine::drivingPane() const
{
    return m_driver;
}

bool DrivingPaneStateMachine::previewVisible() const
{
    return m_previewVisible;
}

bool DrivingPaneStateMachine::previewInputInProgress() const
{
    if (m_pressActive) {
        return true;
    }

    return m_lastMomentaryInput && ((m_clock() - *m_lastMomentaryInput) < InputWindowMs);
}

Command DrivingPaneStateMachine::userInput(Pane pane, Input input)
{
    if (isBeingWritten(pane)) {
        return Command::None;
    }

    if (Pane::Preview == pane) {
        // Hidden preview cannot take input; ignore stray reports.
        if (!m_previewVisible) {
            return Command::None;
        }

        m_driver = Pane::Preview;

        // New preview input supersedes any pending relayout burst.
        m_relayoutPending = false;

        if (Input::Press == input) {
            m_pressActive = true;
        } else {
            m_lastMomentaryInput = m_clock();
        }

        return Command::None;
    }

    // Source pane input.
    if (Pane::Source == m_driver) {
        return Command::None;
    }

    // Source takes over: preview input no longer matters, and syncing
    // the preview now also covers any deferred re-sync.
    m_driver = Pane::Source;
    clearPreviewInput();

    return m_previewVisible ? Command::SyncPreviewFromSource : Command::None;
}

Command DrivingPaneStateMachine::inputEnded()
{
    m_pressActive = false;
    return poll();
}

Command DrivingPaneStateMachine::scrolled(Pane pane)
{
    if (isBeingWritten(pane) || !m_previewVisible || (pane != m_driver)) {
        return Command::None;
    }

    return syncFrom(pane);
}

Command DrivingPaneStateMachine::previewContentChanged()
{
    if (!m_previewVisible) {
        return Command::None;
    }

    // Re-measure caused by relayout while the preview drives: the preview
    // stays the reference.
    if (m_relayoutPending) {
        m_relayoutPending = false;
        return Command::SyncSourceFromPreview;
    }

    if (previewInputInProgress()) {
        m_resyncDeferred = true;
        return Command::Defer;
    }

    return Command::SyncPreviewFromSource;
}

Command DrivingPaneStateMachine::relayout(Relayout scope)
{
    if (!m_previewVisible) {
        return Command::None;
    }

    if ((Pane::Preview == m_driver) && (Relayout::IncludesPreview == scope)) {
        // The preview's sync point is stale until it re-measures; re-sync
        // the source then.
        m_relayoutPending = true;
        return Command::None;
    }

    return syncFrom(m_driver);
}

Command DrivingPaneStateMachine::previewHidden()
{
    m_previewVisible = false;
    m_driver = Pane::Source;
    clearPreviewInput();

    return Command::None;
}

Command DrivingPaneStateMachine::previewShown()
{
    if (m_previewVisible) {
        return Command::None;
    }

    m_previewVisible = true;
    return Command::SyncPreviewFromSource;
}

Command DrivingPaneStateMachine::poll()
{
    if (!m_resyncDeferred) {
        return Command::None;
    }

    if (previewInputInProgress()) {
        return Command::Defer;
    }

    m_resyncDeferred = false;
    m_lastMomentaryInput.reset();

    return m_previewVisible ? Command::SyncPreviewFromSource : Command::None;
}

std::optional<qint64> DrivingPaneStateMachine::msUntilPoll() const
{
    if (!m_resyncDeferred || m_pressActive) {
        return std::nullopt;
    }

    if (!m_lastMomentaryInput) {
        return 0;
    }

    return qMax<qint64>(0, InputWindowMs - (m_clock() - *m_lastMomentaryInput));
}

void DrivingPaneStateMachine::beginSyncWrite(Pane pane)
{
    ++((Pane::Source == pane) ? m_sourceWrites : m_previewWrites);
}

void DrivingPaneStateMachine::endSyncWrite(Pane pane)
{
    int &writes = (Pane::Source == pane) ? m_sourceWrites : m_previewWrites;
    writes = qMax(0, writes - 1);
}

bool DrivingPaneStateMachine::isBeingWritten(Pane pane) const
{
    return ((Pane::Source == pane) ? m_sourceWrites : m_previewWrites) > 0;
}

void DrivingPaneStateMachine::clearPreviewInput()
{
    m_relayoutPending = false;
    m_pressActive = false;
    m_lastMomentaryInput.reset();
    m_resyncDeferred = false;
}

Command DrivingPaneStateMachine::syncFrom(Pane pane)
{
    return (Pane::Source == pane) ? Command::SyncPreviewFromSource : Command::SyncSourceFromPreview;
}
} // namespace ghostwriter

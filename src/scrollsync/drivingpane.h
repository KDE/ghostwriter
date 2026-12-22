/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCROLLSYNC_DRIVINGPANE_H
#define SCROLLSYNC_DRIVINGPANE_H

#include <QtGlobal>

#include <functional>
#include <optional>

namespace ghostwriter
{
/**
 * Decides which pane is the driving pane for scroll sync, and what sync
 * work each event calls for.  Pure logic (no widgets, no timers): the
 * caller feeds events in and executes the returned commands.  Time comes
 * from an injected clock so that the input window can be tested.
 *
 * Rules:
 *  - The driving pane changes only on user input, never on a scroll alone.
 *    Only the driving pane's scrolls propagate, so no echo suppression is
 *    needed.
 *  - Source pane user input that takes over driving syncs the preview at
 *    once (the source position is always current; a scroll it causes may
 *    arrive before the input is reported).
 *  - Preview input is in progress from press to release (scrollbar drag,
 *    autoscroll) or until InputWindowMs after the latest momentary input
 *    (wheel/touchpad, scroll keys, touch).
 *  - Preview content changing on its own re-syncs the preview from the
 *    source without changing the driving pane, deferred while preview
 *    input is in progress and then run once.
 *  - While the preview is hidden nothing is synced or queued; hiding makes
 *    the source pane driving and showing syncs once from the source.
 *  - Relayout re-syncs relative to the driving pane.  A relayout that
 *    includes the preview (preview resized or shown) while the preview
 *    drives waits for the preview's re-measure, which also carries its
 *    fresh sync point: that next preview content change re-syncs the
 *    source from the preview (without deferral, as the preview is not
 *    moved) instead of the preview from the source.  The burst ends with
 *    that content change, preview input, source pane takeover or hiding
 *    the preview.  A source-only relayout (editor font, zoom) never
 *    leaves a burst pending.
 *  - While a pane is being scrolled by sync (see beginSyncWrite()), its
 *    scroll and input events are ignored (synchronous re-entrancy guard).
 */
class DrivingPaneStateMachine
{
public:
    enum class Pane {
        Source,
        Preview
    };

    enum class Input {
        // Single event: wheel/touchpad, key, touch, typing, click.
        Momentary,
        // Start of press-to-release input: scrollbar drag, autoscroll.
        // Ended by inputEnded().
        Press
    };

    enum class Command {
        None,
        SyncPreviewFromSource,
        SyncSourceFromPreview,
        // A re-sync is pending until preview input ends.  Arm a timer for
        // msUntilPoll() (if any) and call poll(); the re-sync is also
        // returned by inputEnded() or poll() once input is over.
        Defer
    };

    enum class Relayout {
        // Only the source pane's layout changed (editor font, zoom).
        SourceOnly,
        // The preview's layout changed too (resized, shown); it re-measures
        // and reports a content change.
        IncludesPreview
    };

    // Monotonic time in milliseconds.
    using Clock = std::function<qint64()>;

    // How long momentary preview input stays in progress after its latest
    // event.
    static constexpr qint64 InputWindowMs = 150;

    explicit DrivingPaneStateMachine(Clock clock);

    Pane drivingPane() const;
    bool previewVisible() const;

    // True while preview user input is in progress (see class rules).
    bool previewInputInProgress() const;

    Command userInput(Pane pane, Input input = Input::Momentary);
    Command inputEnded();
    Command scrolled(Pane pane);

    Command previewContentChanged();
    Command relayout(Relayout scope);
    Command previewHidden();
    Command previewShown();

    // Returns the deferred re-sync once preview input is over, else None
    // (or Defer if still pending).
    Command poll();

    // Milliseconds until poll() should be called to run a deferred
    // re-sync, or nullopt if nothing is deferred or the deferral ends on
    // inputEnded() rather than with time.
    std::optional<qint64> msUntilPoll() const;

    // Synchronous re-entrancy guard: bracket a sync write to a pane.
    void beginSyncWrite(Pane pane);
    void endSyncWrite(Pane pane);

    class SyncWriteGuard
    {
    public:
        SyncWriteGuard(DrivingPaneStateMachine &machine, Pane pane)
            : m_machine(machine)
            , m_pane(pane)
        {
            m_machine.beginSyncWrite(m_pane);
        }

        ~SyncWriteGuard()
        {
            m_machine.endSyncWrite(m_pane);
        }

        SyncWriteGuard(const SyncWriteGuard &) = delete;
        SyncWriteGuard &operator=(const SyncWriteGuard &) = delete;

    private:
        DrivingPaneStateMachine &m_machine;
        Pane m_pane;
    };

private:
    Clock m_clock;
    Pane m_driver = Pane::Source;
    bool m_previewVisible = true;
    bool m_pressActive = false;
    std::optional<qint64> m_lastMomentaryInput;
    bool m_resyncDeferred = false;
    bool m_relayoutPending = false;
    int m_sourceWrites = 0;
    int m_previewWrites = 0;

    bool isBeingWritten(Pane pane) const;
    void clearPreviewInput();
    static Command syncFrom(Pane pane);
};
} // namespace ghostwriter

#endif // SCROLLSYNC_DRIVINGPANE_H

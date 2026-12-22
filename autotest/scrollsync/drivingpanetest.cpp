/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QtTest/QtTest>

#include "scrollsync/drivingpane.h"

using namespace ghostwriter;

using Machine = DrivingPaneStateMachine;
using Pane = Machine::Pane;
using Input = Machine::Input;
using Command = Machine::Command;
using Relayout = Machine::Relayout;

/**
 * Scripted event sequences for the driving-pane state machine, one per
 * protocol rule, driven by a fake clock.
 */
class DrivingPaneTest : public QObject
{
    Q_OBJECT

private slots:
    void init();

    // Driving pane changes only on user input.
    void startsWithSourceDriving();
    void scrollAloneNeverChangesDriver();
    void previewInputMakesPreviewDriving();
    void onlyDrivingPaneScrollsPropagate();
    void sourceInputTakesOverAndSyncsPreview();
    void repeatedSourceInputDoesNotResync();

    // Re-entrancy guard.
    void syncWriteToPaneIsIgnored();
    void syncWriteGuardNests();

    // Input in progress.
    void momentaryInputLastsInputWindow();
    void inputWindowExtendsWithEachEvent();
    void pressLastsUntilRelease();
    void sourceInputEndsPreviewInput();

    // Preview self-change and deferral.
    void previewContentChangeResyncsPreviewKeepingDriver();
    void previewContentChangeDeferredDuringMomentaryInput();
    void previewContentChangeDeferredDuringPress();
    void deferredResyncRunsOnce();

    // Hidden / shown.
    void hiddenPreviewDoesNoWork();
    void hidingPreviewMakesSourceDriving();
    void showingPreviewSyncsOnceFromSource();
    void hidingPreviewDropsDeferredResync();
    void reloadMakesSourceDrivingAndSyncsOnceWhenReady();

    // Relayout.
    void relayoutFollowsDrivingPane();
    void relayoutWithSourceDrivingResyncsPreviewAfterRemeasure();
    void relayoutWithPreviewDrivingKeepsPreviewAsReference();
    void relayoutRemeasureNotDeferredDuringPreviewInput();
    void sourceTakeoverEndsRelayoutBurst();
    void hidingPreviewEndsRelayoutBurst();
    void previewInputEndsRelayoutBurst();
    void sourceOnlyRelayoutLeavesNoBurstPending();

    // Regressions.
    void followerScrollAfterPreviewUpdateDoesNotFlipDriver();
    void previewScrollEchoWhileSourceDrivesIsIgnored();

    // Outline navigation (017).
    void outlineSelectMakesSourceDrivingAndSyncsPreview();

private:
    qint64 m_now = 0;
    Machine makeMachine();
};

void DrivingPaneTest::init()
{
    m_now = 1000;
}

Machine DrivingPaneTest::makeMachine()
{
    return Machine([this]() {
        return m_now;
    });
}

void DrivingPaneTest::startsWithSourceDriving()
{
    Machine m = makeMachine();
    QCOMPARE(m.drivingPane(), Pane::Source);
    QVERIFY(!m.previewInputInProgress());
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::scrollAloneNeverChangesDriver()
{
    Machine m = makeMachine();

    for (int i = 0; i < 5; i++) {
        QCOMPARE(m.scrolled(Pane::Preview), Command::None);
        QCOMPARE(m.drivingPane(), Pane::Source);
    }

    m.userInput(Pane::Preview);
    m_now += 1000;

    for (int i = 0; i < 5; i++) {
        QCOMPARE(m.scrolled(Pane::Source), Command::None);
        QCOMPARE(m.drivingPane(), Pane::Preview);
    }
}

void DrivingPaneTest::previewInputMakesPreviewDriving()
{
    Machine m = makeMachine();
    QCOMPARE(m.userInput(Pane::Preview, Input::Momentary), Command::None);
    QCOMPARE(m.drivingPane(), Pane::Preview);

    Machine p = makeMachine();
    QCOMPARE(p.userInput(Pane::Preview, Input::Press), Command::None);
    QCOMPARE(p.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::onlyDrivingPaneScrollsPropagate()
{
    Machine m = makeMachine();
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);
    QCOMPARE(m.scrolled(Pane::Preview), Command::None);

    m.userInput(Pane::Preview);
    QCOMPARE(m.scrolled(Pane::Preview), Command::SyncSourceFromPreview);
    QCOMPARE(m.scrolled(Pane::Source), Command::None);

    // Still driving long after input ended: driver persists until input.
    m_now += 60000;
    QCOMPARE(m.scrolled(Pane::Preview), Command::SyncSourceFromPreview);
}

void DrivingPaneTest::sourceInputTakesOverAndSyncsPreview()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m_now += 500;

    // E.g. click, typing, caret key, find/replace, outline select.
    QCOMPARE(m.userInput(Pane::Source), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Source);

    // Resulting scrolls (ensureCursorVisible, typewriter centring)
    // propagate.
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::repeatedSourceInputDoesNotResync()
{
    Machine m = makeMachine();
    QCOMPARE(m.userInput(Pane::Source), Command::None);
    QCOMPARE(m.userInput(Pane::Source), Command::None);
}

void DrivingPaneTest::syncWriteToPaneIsIgnored()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    QCOMPARE(m.scrolled(Pane::Preview), Command::SyncSourceFromPreview);

    {
        Machine::SyncWriteGuard guard(m, Pane::Source);
        // Executing the command scrolls the source pane synchronously.
        QCOMPARE(m.scrolled(Pane::Source), Command::None);
        QCOMPARE(m.userInput(Pane::Source), Command::None);
        QCOMPARE(m.drivingPane(), Pane::Preview);
        // The other pane is not guarded.
        QCOMPARE(m.scrolled(Pane::Preview), Command::SyncSourceFromPreview);
    }

    // After the write, source input takes over again.
    QCOMPARE(m.userInput(Pane::Source), Command::SyncPreviewFromSource);

    {
        Machine::SyncWriteGuard guard(m, Pane::Source);
        // Even when source drives, its own sync-caused scroll is ignored.
        QCOMPARE(m.scrolled(Pane::Source), Command::None);
    }

    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::syncWriteGuardNests()
{
    Machine m = makeMachine();
    m.beginSyncWrite(Pane::Source);
    m.beginSyncWrite(Pane::Source);
    m.endSyncWrite(Pane::Source);
    QCOMPARE(m.scrolled(Pane::Source), Command::None);
    m.endSyncWrite(Pane::Source);
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);

    // Unbalanced end is harmless.
    m.endSyncWrite(Pane::Source);
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::momentaryInputLastsInputWindow()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview, Input::Momentary);
    QVERIFY(m.previewInputInProgress());

    m_now += Machine::InputWindowMs - 1;
    QVERIFY(m.previewInputInProgress());

    m_now += 1;
    QVERIFY(!m.previewInputInProgress());
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::inputWindowExtendsWithEachEvent()
{
    Machine m = makeMachine();

    for (int i = 0; i < 10; i++) {
        m.userInput(Pane::Preview);
        m_now += 100;
        QVERIFY(m.previewInputInProgress());
    }

    m_now += Machine::InputWindowMs;
    QVERIFY(!m.previewInputInProgress());
}

void DrivingPaneTest::pressLastsUntilRelease()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview, Input::Press);
    m_now += 10000;
    QVERIFY(m.previewInputInProgress());
    QCOMPARE(m.scrolled(Pane::Preview), Command::SyncSourceFromPreview);

    QCOMPARE(m.inputEnded(), Command::None);
    QVERIFY(!m.previewInputInProgress());
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::sourceInputEndsPreviewInput()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview, Input::Press);
    m.userInput(Pane::Source);
    QVERIFY(!m.previewInputInProgress());

    Machine w = makeMachine();
    w.userInput(Pane::Preview, Input::Momentary);
    w.userInput(Pane::Source);
    QVERIFY(!w.previewInputInProgress());
}

void DrivingPaneTest::previewContentChangeResyncsPreviewKeepingDriver()
{
    Machine m = makeMachine();
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Source);

    // Preview driving but idle: content changed on its own (e.g. image
    // load), so the preview still re-syncs from the source.
    m.userInput(Pane::Preview);
    m_now += 1000;
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::previewContentChangeDeferredDuringMomentaryInput()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m_now += 50;

    QCOMPARE(m.previewContentChanged(), Command::Defer);
    QCOMPARE(m.msUntilPoll(), std::optional<qint64>(Machine::InputWindowMs - 50));
    QCOMPARE(m.poll(), Command::Defer);

    // More input pushes the deferral back.
    m.userInput(Pane::Preview);
    QCOMPARE(m.msUntilPoll(), std::optional<qint64>(Machine::InputWindowMs));

    m_now += Machine::InputWindowMs;
    QCOMPARE(m.msUntilPoll(), std::optional<qint64>(0));
    QCOMPARE(m.poll(), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::previewContentChangeDeferredDuringPress()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview, Input::Press);
    QCOMPARE(m.previewContentChanged(), Command::Defer);

    // Press: no timed poll; release ends it.
    QCOMPARE(m.msUntilPoll(), std::nullopt);
    m_now += 5000;
    QCOMPARE(m.poll(), Command::Defer);

    QCOMPARE(m.inputEnded(), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::deferredResyncRunsOnce()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    QCOMPARE(m.previewContentChanged(), Command::Defer);
    QCOMPARE(m.previewContentChanged(), Command::Defer);
    QCOMPARE(m.previewContentChanged(), Command::Defer);

    m_now += Machine::InputWindowMs;
    QCOMPARE(m.poll(), Command::SyncPreviewFromSource);
    QCOMPARE(m.poll(), Command::None);
    QCOMPARE(m.inputEnded(), Command::None);
    QCOMPARE(m.msUntilPoll(), std::nullopt);
}

void DrivingPaneTest::hiddenPreviewDoesNoWork()
{
    Machine m = makeMachine();
    QCOMPARE(m.previewHidden(), Command::None);
    QVERIFY(!m.previewVisible());

    QCOMPARE(m.scrolled(Pane::Source), Command::None);
    QCOMPARE(m.userInput(Pane::Source), Command::None);
    QCOMPARE(m.userInput(Pane::Preview), Command::None);
    QCOMPARE(m.drivingPane(), Pane::Source);
    QCOMPARE(m.previewContentChanged(), Command::None);
    QCOMPARE(m.relayout(Relayout::IncludesPreview), Command::None);
    QCOMPARE(m.poll(), Command::None);
    QCOMPARE(m.msUntilPoll(), std::nullopt);
}

void DrivingPaneTest::hidingPreviewMakesSourceDriving()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview, Input::Press);
    m.previewHidden();
    QCOMPARE(m.drivingPane(), Pane::Source);
    QVERIFY(!m.previewInputInProgress());
}

void DrivingPaneTest::showingPreviewSyncsOnceFromSource()
{
    Machine m = makeMachine();
    m.previewHidden();
    m.scrolled(Pane::Source);
    m.previewContentChanged();

    QCOMPARE(m.previewShown(), Command::SyncPreviewFromSource);
    QCOMPARE(m.previewShown(), Command::None);
    QCOMPARE(m.poll(), Command::None);
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::hidingPreviewDropsDeferredResync()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    QCOMPARE(m.previewContentChanged(), Command::Defer);
    m.previewHidden();

    m_now += 1000;
    QCOMPARE(m.poll(), Command::None);
    QCOMPARE(m.previewShown(), Command::SyncPreviewFromSource);
    QCOMPARE(m.poll(), Command::None);
}

void DrivingPaneTest::reloadMakesSourceDrivingAndSyncsOnceWhenReady()
{
    // Page reload / channel not ready counts as hidden until the new
    // page's sync map arrives, which counts as shown.
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    QCOMPARE(m.previewHidden(), Command::None);
    QCOMPARE(m.drivingPane(), Pane::Source);

    // Loading: no work, nothing queued.
    QCOMPARE(m.userInput(Pane::Source), Command::None);
    QCOMPARE(m.scrolled(Pane::Source), Command::None);
    QCOMPARE(m.relayout(Relayout::IncludesPreview), Command::None);
    QCOMPARE(m.previewContentChanged(), Command::None);
    QCOMPARE(m.msUntilPoll(), std::nullopt);

    // Ready: exactly one sync from the source.
    QCOMPARE(m.previewShown(), Command::SyncPreviewFromSource);
    QCOMPARE(m.poll(), Command::None);
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Source);
}

void DrivingPaneTest::relayoutFollowsDrivingPane()
{
    Machine m = makeMachine();
    QCOMPARE(m.relayout(Relayout::SourceOnly), Command::SyncPreviewFromSource);
    QCOMPARE(m.relayout(Relayout::IncludesPreview), Command::SyncPreviewFromSource);

    m.userInput(Pane::Preview);
    QCOMPARE(m.relayout(Relayout::SourceOnly), Command::SyncSourceFromPreview);
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::relayoutWithSourceDrivingResyncsPreviewAfterRemeasure()
{
    // Resize: relayout, then the preview re-measures (ResizeObserver).
    Machine m = makeMachine();
    QCOMPARE(m.relayout(Relayout::IncludesPreview), Command::SyncPreviewFromSource);
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
    QCOMPARE(m.scrolled(Pane::Preview), Command::None);
    QCOMPARE(m.drivingPane(), Pane::Source);
}

void DrivingPaneTest::relayoutWithPreviewDrivingKeepsPreviewAsReference()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m_now += 1000;

    // The preview's sync point is stale until it re-measures; its
    // re-measure within the burst re-syncs the source from the preview,
    // not the preview from the source.
    QCOMPARE(m.relayout(Relayout::IncludesPreview), Command::None);
    QCOMPARE(m.previewContentChanged(), Command::SyncSourceFromPreview);
    QCOMPARE(m.scrolled(Pane::Source), Command::None);
    QCOMPARE(m.drivingPane(), Pane::Preview);

    // Burst over: a later change on its own re-syncs the preview.
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::relayoutRemeasureNotDeferredDuringPreviewInput()
{
    // Re-syncing the source does not move the preview, so no deferral.
    Machine m = makeMachine();
    m.userInput(Pane::Preview, Input::Press);
    QCOMPARE(m.relayout(Relayout::IncludesPreview), Command::None);
    QCOMPARE(m.previewContentChanged(), Command::SyncSourceFromPreview);
    QCOMPARE(m.msUntilPoll(), std::nullopt);
    QCOMPARE(m.inputEnded(), Command::None);
}

void DrivingPaneTest::sourceTakeoverEndsRelayoutBurst()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m.relayout(Relayout::IncludesPreview);
    QCOMPARE(m.userInput(Pane::Source), Command::SyncPreviewFromSource);
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::hidingPreviewEndsRelayoutBurst()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m.relayout(Relayout::IncludesPreview);
    m.previewHidden();
    QCOMPARE(m.previewShown(), Command::SyncPreviewFromSource);
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::previewInputEndsRelayoutBurst()
{
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m.relayout(Relayout::IncludesPreview);
    m.userInput(Pane::Preview);
    m_now += 1000;
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::sourceOnlyRelayoutLeavesNoBurstPending()
{
    // Regression: an editor font change while the preview drives must not
    // make a later preview self-change (image load, MathJax) re-sync the
    // source instead of the preview.
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m_now += 1000;
    QCOMPARE(m.relayout(Relayout::SourceOnly), Command::SyncSourceFromPreview);
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
}

void DrivingPaneTest::followerScrollAfterPreviewUpdateDoesNotFlipDriver()
{
    // Source drives; an edit re-renders the preview, which re-syncs and
    // then reports its own scroll (re-render relayout + sync write).
    Machine m = makeMachine();
    QCOMPARE(m.userInput(Pane::Source), Command::None);
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);

    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
    QCOMPARE(m.scrolled(Pane::Preview), Command::None);
    m_now += 30;
    QCOMPARE(m.scrolled(Pane::Preview), Command::None);
    QCOMPARE(m.drivingPane(), Pane::Source);

    // Same with preview driving: the source's relayout scroll after an
    // update must not take over.
    m.userInput(Pane::Preview);
    m_now += 1000;
    QCOMPARE(m.previewContentChanged(), Command::SyncPreviewFromSource);
    QCOMPARE(m.scrolled(Pane::Source), Command::None);
    QCOMPARE(m.drivingPane(), Pane::Preview);
}

void DrivingPaneTest::previewScrollEchoWhileSourceDrivesIsIgnored()
{
    // Preview drove, source took over; late preview scroll reports (from
    // sync writes, delivered asynchronously) must not propagate.
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m.scrolled(Pane::Preview);
    QCOMPARE(m.userInput(Pane::Source), Command::SyncPreviewFromSource);

    for (int i = 0; i < 3; i++) {
        QCOMPARE(m.scrolled(Pane::Preview), Command::None);
    }

    QCOMPARE(m.drivingPane(), Pane::Source);
}

void DrivingPaneTest::outlineSelectMakesSourceDrivingAndSyncsPreview()
{
    // Under sync, an outline heading selection only moves the source
    // caret (cursorPositionChanged -> source user input); the preview is
    // not navigated directly but follows via sync.
    Machine m = makeMachine();
    m.userInput(Pane::Preview);
    m.scrolled(Pane::Preview);
    m_now += 1000;
    QCOMPARE(m.drivingPane(), Pane::Preview);

    QCOMPARE(m.userInput(Pane::Source), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Source);

    // The editor's resulting scroll keeps the preview following.
    QCOMPARE(m.scrolled(Pane::Source), Command::SyncPreviewFromSource);
    QCOMPARE(m.drivingPane(), Pane::Source);
}

QTEST_GUILESS_MAIN(DrivingPaneTest)

#include "drivingpanetest.moc"

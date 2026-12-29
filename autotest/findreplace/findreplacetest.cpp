/*
 * SPDX-FileCopyrightText: 2026 The ghostwriter authors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTest>

#include "findreplace.h"

using namespace ghostwriter;

/**
 * Unit test for the FindReplace class.
 */
class FindReplaceTest : public QObject
{
    Q_OBJECT

private:
    // Enters the search and replacement texts, with only the regular
    // expression option enabled as specified.
    static void setup(FindReplace &widget, const QString &find, const QString &replace, bool regex);

private slots:
    void initTestCase();
    void replaceAll_data();
    void replaceAll();
    void replaceAllIsSingleUndoStep();
    void findPreviousSkipsEmptyMatches();
};

void FindReplaceTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("ghostwriter-test");
    QCoreApplication::setApplicationName("findreplacetest");
}

void FindReplaceTest::setup(FindReplace &widget, const QString &find, const QString &replace, bool regex)
{
    for (QPushButton *button : widget.findChildren<QPushButton *>()) {
        if (button->isCheckable()) {
            button->setChecked(false);
        }
    }

    widget.showReplaceView();
    widget.findChild<QPushButton *>("regexButton")->setChecked(regex);

    // The find field is listed before the replace field in the layout.
    const QList<QLineEdit *> fields = widget.findChildren<QLineEdit *>();
    QCOMPARE(fields.size(), 2);
    fields.at(0)->setText(find);
    fields.at(1)->setText(replace);
}

void FindReplaceTest::replaceAll_data()
{
    QTest::addColumn<QString>("text");
    QTest::addColumn<QString>("find");
    QTest::addColumn<QString>("replace");
    QTest::addColumn<bool>("regex");
    QTest::addColumn<QString>("expected");

    QTest::newRow("plain text") << "one two one" << "one" << "1" << false << "1 two 1";
    QTest::newRow("replacement contains the search text") << "aa" << "a" << "aa" << false << "aaaa";
    QTest::newRow("regular expression") << "a1b22" << "[0-9]+" << "#" << true << "a#b#";

    // Expressions that can match an empty string used to search forever.
    QTest::newRow("possibly empty match") << "baac\n\nab" << "a*" << "x" << true << "bxc\n\nxb";
    QTest::newRow("always empty match") << "one\ntwo" << "^" << "x" << true << "one\ntwo";
    QTest::newRow("empty document") << "" << "a*" << "x" << true << "";
}

void FindReplaceTest::replaceAll()
{
    QFETCH(QString, text);
    QFETCH(QString, find);
    QFETCH(QString, replace);
    QFETCH(bool, regex);
    QFETCH(QString, expected);

    QPlainTextEdit editor;
    editor.setPlainText(text);

    QWidget window;
    FindReplace widget(&editor, &window);
    window.show();

    setup(widget, find, replace, regex);
    widget.replaceAll();

    QCOMPARE(editor.toPlainText(), expected);
}

void FindReplaceTest::replaceAllIsSingleUndoStep()
{
    QPlainTextEdit editor;
    editor.setPlainText("a b a b a");

    QWidget window;
    FindReplace widget(&editor, &window);
    window.show();

    setup(widget, "a", "xyz", false);
    widget.replaceAll();
    QCOMPARE(editor.toPlainText(), QString("xyz b xyz b xyz"));

    editor.undo();
    QCOMPARE(editor.toPlainText(), QString("a b a b a"));
}

void FindReplaceTest::findPreviousSkipsEmptyMatches()
{
    QPlainTextEdit editor;
    editor.setPlainText("xa\nyy");
    editor.moveCursor(QTextCursor::End);

    QWidget window;
    FindReplace widget(&editor, &window);
    window.show();

    setup(widget, "a*", "", true);
    widget.findPrevious();

    QCOMPARE(editor.textCursor().selectedText(), QString("a"));
}

QTEST_MAIN(FindReplaceTest)

#include "findreplacetest.moc"

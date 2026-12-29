/*
 * SPDX-FileCopyrightText: 2026 The ghostwriter authors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QLocale>
#include <QPlainTextEdit>
#include <QTest>
#include <QTextBlock>
#include <QTextLayout>

#include <Sonnet/Settings>
#include <Sonnet/Speller>

#include "spelling/spellcheckdecorator.h"

using namespace ghostwriter;

/**
 * Unit test for the SpellCheckDecorator class, using the Windows spell checker.
 * None of the settings changed here are saved.
 */
class SpellCheckTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void misspelledWordIsMarked_data();
    void misspelledWordIsMarked();
    void detectionKeepsChosenRegion();

private:
    QStringList markedWords(const QString &text);
};

QStringList SpellCheckTest::markedWords(const QString &text)
{
    QPlainTextEdit editor;
    SpellCheckDecorator decorator(&editor);
    editor.setPlainText(text);
    decorator.rehighlight();

    QStringList words;
    const QTextBlock block = editor.document()->firstBlock();

    for (const QTextLayout::FormatRange &range : block.layout()->formats()) {
        if (QTextCharFormat::SpellCheckUnderline == range.format.underlineStyle()) {
            words << text.mid(range.start, range.length);
        }
    }

    return words;
}

void SpellCheckTest::initTestCase()
{
    const QStringList available = Sonnet::Speller().availableLanguages();

    if (!available.contains("en-US") || !available.contains("en-GB")) {
        QSKIP("This test requires the Windows English spell checker.");
    }

    if (QLocale::English != QLocale::system().language()) {
        QSKIP("This test requires English as the Windows display format.");
    }
}

void SpellCheckTest::init()
{
    Sonnet::Settings settings;
    settings.setCheckerEnabledByDefault(true);
    settings.setAutodetectLanguage(true);
}

void SpellCheckTest::misspelledWordIsMarked_data()
{
    QTest::addColumn<bool>("detectLanguage");

    // This row must be first, while the default language is still the initial one.
    QTest::newRow("detection off") << false;
    QTest::newRow("detection on") << true;
}

/**
 * Sonnet's initial default language is that of the system in the format "en_US",
 * which is not a language name that Windows recognizes.
 */
void SpellCheckTest::misspelledWordIsMarked()
{
    QFETCH(bool, detectLanguage);

    Sonnet::Settings settings;
    settings.setAutodetectLanguage(detectLanguage);

    QCOMPARE(markedWords("This sentence has a mispeled word."), QStringList("mispeled"));
    QVERIFY(Sonnet::Speller().availableLanguages().contains(settings.defaultLanguage()));
}

/**
 * Language detection only knows that the text is English, and not which region's
 * spelling to use.
 */
void SpellCheckTest::detectionKeepsChosenRegion()
{
    const QString text("The colour of the picture is something that everyone in this town has noticed.");

    Sonnet::Settings settings;
    settings.setDefaultLanguage("en-US");
    QCOMPARE(markedWords(text), QStringList("colour"));

    settings.setDefaultLanguage("en-GB");
    QCOMPARE(markedWords(text), QStringList());
}

QTEST_MAIN(SpellCheckTest)

#include "spellchecktest.moc"

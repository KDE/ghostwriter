/*
 * SPDX-FileCopyrightText: 2026 The ghostwriter authors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QScopedPointer>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTextLayout>
#include <QTimer>

#include "documentmanager.h"
#include "editor/markdowndocument.h"
#include "editor/markdowneditor.h"
#include "markdown/markdownast.h"
#include "markdown/markdownnode.h"
#include "editor/colorscheme.h"

using namespace ghostwriter;

/**
 * Unit test for the DocumentManager class, with a focus on not losing the
 * user's text.
 */
class DocumentManagerTest : public QObject
{
    Q_OBJECT

private:
    QScopedPointer<QTemporaryDir> dir;
    QScopedPointer<MarkdownEditor> editor;
    QScopedPointer<DocumentManager> manager;

    // Answers for the message boxes and file dialogs expected to be shown.
    QList<QMessageBox::StandardButton> answers;
    QString fileDialogPath;
    int messageBoxCount = 0;
    QTimer dialogTimer;

    void answerDialog();
    QString createFile(const QString &name, const QByteArray &contents);
    static QByteArray contentsOf(const QString &path);
    void waitForSave();

    MarkdownDocument *document() const
    {
        return manager->document();
    }

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void openAndSave();
    void renameToSameNameKeepsFile();
    void renameReplacesOtherFile();
    void openPromptsOnlyOnceWhenDiscarding();
    void cancellingKeepsDocument();
    void failedSaveKeepsDocumentModified();
    void disablingAutoSaveKeepsChanges();
    void saveReadOnlyFile();
    void insertImageLink_data();
    void insertImageLink();
    void codeHighlightingIgnoresReplacedText();
    void footnoteReferenceIncludesBrackets();
};

void DocumentManagerTest::answerDialog()
{
    QWidget *widget = QApplication::activeModalWidget();

    if (auto *messageBox = qobject_cast<QMessageBox *>(widget)) {
        messageBoxCount++;
        QMessageBox::StandardButton answer = answers.isEmpty() ? QMessageBox::NoButton : answers.takeFirst();

        if (QAbstractButton *button = messageBox->button(answer)) {
            button->click();
        } else {
            messageBox->reject();
        }
    } else if (auto *fileDialog = qobject_cast<QFileDialog *>(widget)) {
        fileDialog->setOption(QFileDialog::DontConfirmOverwrite);
        fileDialog->selectFile(fileDialogPath);
        static_cast<QDialog *>(fileDialog)->setResult(QDialog::Accepted);
        QMetaObject::invokeMethod(fileDialog, "accept");
    }
}

QString DocumentManagerTest::createFile(const QString &name, const QByteArray &contents)
{
    const QString path = QDir(dir->path()).absoluteFilePath(name);
    QFile file(path);

    if (!file.open(QIODevice::WriteOnly) || (file.write(contents) != contents.size())) {
        qFatal("Could not create test file.");
    }

    return path;
}

QByteArray DocumentManagerTest::contentsOf(const QString &path)
{
    QFile file(path);

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return "<missing>";
    }

    return file.readAll();
}

void DocumentManagerTest::waitForSave()
{
    // Allow the asynchronous write to complete.
    QTest::qWait(200);
}

void DocumentManagerTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("ghostwriter-test");
    QCoreApplication::setApplicationName("documentmanagertest");
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);

    connect(&dialogTimer, &QTimer::timeout, this, &DocumentManagerTest::answerDialog);
    dialogTimer.start(20);
}

void DocumentManagerTest::init()
{
    dir.reset(new QTemporaryDir());
    QVERIFY(dir->isValid());

    answers.clear();
    messageBoxCount = 0;

    editor.reset(new MarkdownEditor(new MarkdownDocument(), ColorScheme()));
    manager.reset(new DocumentManager(editor.data()));
    manager->setFileBackupEnabled(false);
    manager->setDraftLocation(dir->filePath("drafts"));
}

void DocumentManagerTest::cleanup()
{
    manager.reset();
    editor.reset();
    dir.reset();
}

void DocumentManagerTest::openAndSave()
{
    const QString path = createFile("a.md", "hello");
    manager->openFileAt(Bookmark(path, 1000));
    QCOMPARE(editor->toPlainText(), QString("hello"));

    // A stored position past the end of the text is limited to the end.
    QCOMPARE(editor->textCursor().position(), 5);

    editor->insertPlainText(" world");
    QVERIFY(manager->save());
    waitForSave();

    QCOMPARE(contentsOf(path), QByteArray("hello world"));
    QVERIFY(!document()->isModified());
    QCOMPARE(messageBoxCount, 0);
}

void DocumentManagerTest::renameToSameNameKeepsFile()
{
    const QString path = createFile("a.md", "precious");
    manager->openFileAt(Bookmark(path));

    fileDialogPath = path;
    manager->rename();
    waitForSave();

    QCOMPARE(contentsOf(path), QByteArray("precious"));
    QCOMPARE(document()->filePath(), path);
    QCOMPARE(messageBoxCount, 0);
}

void DocumentManagerTest::renameReplacesOtherFile()
{
    const QString path = createFile("a.md", "mine");
    const QString otherPath = createFile("b.md", "other");
    manager->openFileAt(Bookmark(path));

    fileDialogPath = otherPath;
    manager->rename();
    waitForSave();

    QVERIFY(!QFile::exists(path));
    QCOMPARE(contentsOf(otherPath), QByteArray("mine"));
    QCOMPARE(document()->filePath(), otherPath);
    QVERIFY(!document()->isModified());
}

void DocumentManagerTest::openPromptsOnlyOnceWhenDiscarding()
{
    const QString path = createFile("a.md", "a");
    const QString otherPath = createFile("b.md", "b");
    manager->openFileAt(Bookmark(path));
    editor->insertPlainText("changed");

    answers = {QMessageBox::Discard, QMessageBox::Discard};
    manager->openFileAt(Bookmark(otherPath));

    QCOMPARE(messageBoxCount, 1);
    QCOMPARE(editor->toPlainText(), QString("b"));
    QCOMPARE(contentsOf(path), QByteArray("a"));
}

void DocumentManagerTest::cancellingKeepsDocument()
{
    const QString path = createFile("a.md", "a");
    const QString otherPath = createFile("b.md", "b");
    manager->openFileAt(Bookmark(path));
    editor->setTextCursor(QTextCursor(document()));
    editor->insertPlainText("changed ");

    answers = {QMessageBox::Cancel};
    manager->openFileAt(Bookmark(otherPath));
    QCOMPARE(editor->toPlainText(), QString("changed a"));

    answers = {QMessageBox::Cancel};
    manager->createUntitled();
    QCOMPARE(editor->toPlainText(), QString("changed a"));

    QCOMPARE(messageBoxCount, 2);
    QCOMPARE(document()->filePath(), path);
    QVERIFY(document()->isModified());
}

void DocumentManagerTest::failedSaveKeepsDocumentModified()
{
    const QString path = createFile("a.md", "original");
    manager->openFileAt(Bookmark(path));
    editor->setPlainText("changed");
    document()->setModified(true);

    // Windows does not allow replacing a file while it is open.
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));

    // Choose to save, followed by acknowledging the error message.
    answers = {QMessageBox::Save, QMessageBox::Ok};
    QVERIFY(!manager->close());

    QCOMPARE(messageBoxCount, 2);
    QCOMPARE(editor->toPlainText(), QString("changed"));
    QVERIFY(document()->isModified());
    QCOMPARE(file.readAll(), QByteArray("original"));
    file.close();

    // The document can be saved and closed once the file is no longer in use.
    answers = {QMessageBox::Save};
    QVERIFY(manager->close());
    QCOMPARE(contentsOf(path), QByteArray("changed"));
}

void DocumentManagerTest::disablingAutoSaveKeepsChanges()
{
    const QString path = createFile("a.md", "a");
    manager->openFileAt(Bookmark(path));
    manager->setAutoSaveEnabled(true);
    editor->insertPlainText("changed");

    QSignalSpy spy(manager.data(), &DocumentManager::documentModifiedChanged);
    manager->setAutoSaveEnabled(false);

    QVERIFY(document()->isModified());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toBool(), true);
}

void DocumentManagerTest::saveReadOnlyFile()
{
    const QString path = createFile("a.md", "a");
    QVERIFY(QFile::setPermissions(path, QFile::ReadOwner | QFile::ReadUser));

    if (QFileInfo(path).isWritable()) {
        QSKIP("The current user can write to read-only files.");
    }

    manager->openFileAt(Bookmark(path));
    QVERIFY(document()->isReadOnly());
    editor->setPlainText("changed");

    answers = {QMessageBox::Yes};
    QVERIFY(manager->save());
    waitForSave();

    QCOMPARE(messageBoxCount, 1);
    QCOMPARE(contentsOf(path), QByteArray("changed"));
}

void DocumentManagerTest::insertImageLink_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("expected");

    QTest::newRow("simple") << "image.png" << "![](image.png)";
    QTest::newRow("spaces") << "my image.png" << "![](<my image.png>)";
    QTest::newRow("parentheses") << "image(1).png" << "![](<image(1).png>)";
}

void DocumentManagerTest::insertImageLink()
{
    QFETCH(QString, name);
    QFETCH(QString, expected);

    manager->openFileAt(Bookmark(createFile("a.md", "")));
    fileDialogPath = createFile(name, "not really an image");
    editor->insertImage();

    QCOMPARE(editor->toPlainText(), expected);
}

/**
 * The first line of a code block must not be highlighted as the continuation of
 * code that used to be on the line above it, such as an unclosed comment.
 */
void DocumentManagerTest::codeHighlightingIgnoresReplacedText()
{
    const QString text = "a\n\n```cpp\nint a;\n```\n";
    const auto codeFormats = [](MarkdownEditor &editor) {
        editor.highlighter()->rehighlight();
        return editor.document()->findBlockByNumber(3).layout()->formats();
    };

    MarkdownEditor newEditor(new MarkdownDocument(), ColorScheme());
    newEditor.setPlainText(text);
    const auto expected = codeFormats(newEditor);
    QVERIFY(!expected.isEmpty());

    editor->setPlainText("```cpp\n/* unclosed\ncomment\nhere\n```\n");
    codeFormats(*editor);
    editor->setPlainText(text);

    QCOMPARE(codeFormats(*editor), expected);
}

/**
 * The brackets are highlighted along with the rest of the footnote reference.
 */
void DocumentManagerTest::footnoteReferenceIncludesBrackets()
{
    editor->setPlainText("ab [^one]\n\n[^one]: note\n");

    const MarkdownNode *paragraph = document()->markdownAST()->findBlockAtLine(1);
    QVERIFY(nullptr != paragraph);

    const MarkdownNode *reference = paragraph->lastChild();
    QVERIFY(nullptr != reference);
    QCOMPARE(reference->type(), MarkdownNode::FootnoteReference);
    QCOMPARE(reference->position(), 3);
    QCOMPARE(reference->length(), 6);
}

QTEST_MAIN(DocumentManagerTest)

#include "documentmanagertest.moc"

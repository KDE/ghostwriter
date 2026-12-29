/*
 * SPDX-FileCopyrightText: 2022-2023 Megan Conkle <megan.conkle@kdemail.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QDebug>
#include <QFile>
#include <QDir>
#include <QTextStream>
#include <QString>

#include "../../src/editor/asynctextwriter.h"

using namespace ghostwriter;

/**
 * Unit test for the AsyncTextWriter class.
 */
class AsyncTextWriterTest: public QObject
{
    Q_OBJECT

private:
    AsyncTextWriter::Encoding DefaultEncoding;
    AsyncTextWriter::Encoding Utf8Encoding;
    AsyncTextWriter::Encoding Utf16Encoding;

    /**
     * Write helper method (nominal cases).
     * Can use to specify different file name and encoding combinations.
     * Set successExpected parameter to verify whether the test is expected
     * to complete the write successfully (true) or else have an
     * error (false).
     */
    void runWriteTest(const QString &fileName,
        AsyncTextWriter::Encoding encoding,
        bool successExpected);

private slots:
    void initTestCase();
    void constructor1();
    void setFileName();
    void setEncoding();
    void emptyFileName();
    void nullFileName();
    void write();
    void writeToReadOnlyFile();
    void writeAlreadyInProgress();
    void writeFailureKeepsOriginalFile();
};

void AsyncTextWriterTest::runWriteTest(const QString &fileName,
        AsyncTextWriter::Encoding encoding,
        bool successExpected)
{
    bool writeCompleted = false;
    bool noErrors = true;
    QString expectedContents = "abcdefg\nxyz\n";
    QString actualContents;

    AsyncTextWriter::Encoding expectedEncoding = encoding;
    AsyncTextWriter writer(fileName);

    writer.setEncoding(encoding);

    this->connect(
        &writer,
        &AsyncTextWriter::writeComplete,
        [this, &writer, &writeCompleted]() {
            QCOMPARE(writer.writeInProgress(), false);
            writeCompleted = true;
        }
    );

    this->connect(
        &writer,
        &AsyncTextWriter::writeError,
        [this, &writer, &noErrors](const QString &err) {
            noErrors = false;
            qWarning() << QString("Error writing to file: ") + err;
        }
    );

    // Verify write is not in progress before call to write().
    QCOMPARE(writer.writeInProgress(), false);

    bool status = writer.write(expectedContents);
    QCOMPARE(status, true);

    // Give the thread time to complete the write.
    QThread::sleep(1);

    // Verify write is in progress before signals: are received.
    QVERIFY(writer.writeInProgress());

    // Force signal/event processing.
    qApp->processEvents();

    // Verify whether writeError() signal was received.
    QCOMPARE(noErrors, successExpected);

    // Verify whether writeCompleted() signal was received.
    QCOMPARE(writeCompleted, successExpected);

    // Verify write is no longer in progress.
    QCOMPARE(writer.writeInProgress(), false);

    if (successExpected) {
        QFile file(writer.fileName());
        bool fileReadable = file.open(QIODevice::ReadOnly | QIODevice::Text);

        QVERIFY(fileReadable);

        if (fileReadable) {
            QTextStream stream(&file);

            QString actualContents;
            actualContents = stream.readAll();

            // Verify encoding.
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
            QCOMPARE(stream.codec(), expectedEncoding);
#else
            QCOMPARE(stream.encoding(), expectedEncoding);
#endif

            file.close();

            // Verify file contents read from disk.
            QCOMPARE(actualContents, expectedContents);

            // Cleanup.
            file.remove();
        }
    }
}

void AsyncTextWriterTest::initTestCase()
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    Utf8Encoding = QTextCodec::codecForName("UTF-8");
    Utf16Encoding = QTextCodec::codecForName("UTF-16");
    DefaultEncoding = Utf8Encoding;
#else
    Utf8Encoding = QStringConverter::Utf8;
    Utf16Encoding = QStringConverter::Utf16;
    DefaultEncoding = Utf8Encoding;
#endif
}

/**
 * OBJECTIVE:
 *      Call constructor with file name (nominal case).
 *
 * INPUTS:
 *      - Valid file name and parent object passed to constructor.
 *
 * EXPECTED RESULTS:
 *      - Call to filename() returns the file passed to the constructor.
 *      - Call to encoding() returns default encoding.
 *      - Call to parent() returns parent object.
 */
void AsyncTextWriterTest::constructor1()
{
    QString fileName = "constructor.txt";
    QString expectedFileName = QFileInfo(fileName).absoluteFilePath();

    AsyncTextWriter writer(fileName, this);

    QCOMPARE(writer.fileName(), expectedFileName);
    QCOMPARE(writer.encoding(), DefaultEncoding);
    QCOMPARE(writer.parent(), this);
}

/**
 * OBJECTIVE:
 *      Call setFileName() (nominal case).
 *
 * INPUTS:
 *      - Valid old file name passed to constructor.
 *      - Valid new file name passed to setFileName().
 *
 * EXPECTED RESULTS:
 *      - Call to filename() before call to setFileName() returns the old file
 *        name.
 *      - Call to filename() after call to setFileName() returns the new file
 *        name.
 */
void AsyncTextWriterTest::setFileName()
{
    QString oldfileName = "oldname.txt";
    QString expectedFileName = QFileInfo(oldfileName).absoluteFilePath();

    AsyncTextWriter writer(oldfileName);
    QCOMPARE(writer.fileName(), expectedFileName);

    QString newFileName = "newname.txt";
    expectedFileName = QFileInfo(newFileName).absoluteFilePath();
    writer.setFileName(newFileName);
    QCOMPARE(writer.fileName(), expectedFileName);
}

/**
 * OBJECTIVE:
 *      Call setEncoding() (nominal case).
 *
 * INPUTS:
 *      - Valid new file name.
 *      - UTF-16 encoding.
 *
 * EXPECTED RESULTS:
 *      - Call to encoding() returns UTF-16.
 */
void AsyncTextWriterTest::setEncoding()
{
    QString fileName = "encodingtest.txt";
    AsyncTextWriter writer("encodingtest.txt");
    writer.setEncoding(Utf16Encoding);
    QCOMPARE(writer.encoding(), Utf16Encoding);
}

/**
 * OBJECTIVE:
 *      Call write() (nominal case).
 *
 * INPUTS:
 *      - Valid new file name.
 *      - String to write to the file.
 *      - UTF-8 encoding.
 *
 * EXPECTED RESULTS:
 *      - Write is NOT in progress before call to write().
 *      - Write is in progress after call to write() before writeComplete()
 *        signal is received.
 *      - write() returns true.
 *      - Write is NOT in progress after writeComplete() signal is received.
 *      - writeComplete() signal is received.
 *      - writeError() signal is NOT received.
 *      - File is created and written to successfully.
 *      - File contents match input string.
 *      - QTextStream detects UTF-8 encoding when reading the file.
 */
void AsyncTextWriterTest::write()
{
    runWriteTest("write.txt", Utf8Encoding, true);
}

/**
 * OBJECTIVE:
 *      Call write() with writer having empty file name (robustness case).
 *
 * INPUTS:
 *      Empty file name string.
 *
 * EXPECTED RESULTS:
 *      write() returns false.
 */
void AsyncTextWriterTest::emptyFileName()
{
    QString fileName = QString("");

    AsyncTextWriter writer(fileName);

    // Verify return value.
    QCOMPARE(writer.write("empty"), false);
}

/**
 * OBJECTIVE:
 *      Call write() with writer having null file name (robustness case).
 *
 * INPUTS:
 *      Null file name string.
 *
 * EXPECTED RESULTS:
 *      write() returns false.
 */
void AsyncTextWriterTest::nullFileName()
{
    QString fileName = QString();

    AsyncTextWriter writer(fileName);

    // Verify return value.
    QCOMPARE(writer.write("null"), false);
}

/**
 * OBJECTIVE:
 *      Attempt to write to a file whose permissions are read-only
 *      (robustness case).
 *
 * INPUTS:
 *      A file name that already exists on disk as read-only.
 *
 * EXPECTED RESULTS:
 *      A writeError() signal is received.
 */
void AsyncTextWriterTest::writeToReadOnlyFile()
{
    QString fileName = "readonly.txt";
    QFile file(fileName);

    if (file.exists()) {
        file.remove();
    }

    bool readOnlyFileCreated =
        file.open(QIODevice::WriteOnly | QIODevice::Truncate
            | QIODevice::Text | QIODeviceBase::NewOnly);

    if (!readOnlyFileCreated) {
        qCritical() << file.error();
    }
    // Verify file could be created.
    QVERIFY(readOnlyFileCreated);

    QTextStream stream(&file);

    stream << "This is a read-only file.";

    file.close();

    // Set file permissions to read-only.
    file.setPermissions(QFileDevice::ReadOwner |
        QFileDevice::ReadUser |
        QFileDevice::ReadGroup |
        QFileDevice::ReadOwner |
        QFileDevice::ReadOther);

    runWriteTest(fileName, Utf8Encoding, false);

    // Revert file permissions so file can be deleted.
    file.setPermissions(QFileDevice::WriteOwner |
        QFileDevice::WriteUser);

    // Cleanup.
    file.remove();
}

/**
 * OBJECTIVE:
 *      Attempt to write when a write is already in progress.
 *
 * INPUTS:
 *      First call to write() with initial text string.
 *      Second call to write() while first write is in progress
 *         with new text string.
 *
 * EXPECTED RESULTS:
 *      - First call to write() returns true.
 *      - Second call to write() returns true.
 *      - File is created and written to successfully.
 *      - File contents match input string of final write() call.
 */
void AsyncTextWriterTest::writeAlreadyInProgress()
{
    bool writeCompleted = false;
    bool noErrors = true;
    QString fileName = "inprogress.txt";
    QString expectedContents = "12345\n6789\n0";
    bool firstCallStatus;
    bool secondCallStatus;

    AsyncTextWriter writer(fileName);

    this->connect(
        &writer,
        &AsyncTextWriter::writeComplete,
        [this, &writer, &writeCompleted]() {
            writeCompleted = true;
        }
    );

    this->connect(
        &writer,
        &AsyncTextWriter::writeError,
        [this, &writer, &noErrors](const QString &err) {
            noErrors = false;
            qWarning() << QString("Error writing to file: ") + err;
        }
    );

    firstCallStatus = writer.write("Hello, world!\n");
    secondCallStatus = writer.write(expectedContents);

    // Give the thread time to complete the writes.
    QThread::sleep(1);

    // Force signal/event processing.
    qApp->processEvents();

    // Verify first call's return value.
    QCOMPARE(firstCallStatus, true);
    QCOMPARE(secondCallStatus, true);

    // Verify writeError() signal was NOT received.
    QVERIFY(noErrors);

    // Verify writeCompleted() signal was received.
    QVERIFY(writeCompleted);

    // Verify write is no longer in progress.
    QCOMPARE(writer.writeInProgress(), false);

    QFile file(writer.fileName());
    bool fileReadable = file.open(QIODevice::ReadOnly | QIODevice::Text);

    QVERIFY(fileReadable);

    if (fileReadable) {
        QString actualContents;
        QTextStream stream(&file);
        actualContents = stream.readAll();
        file.close();

        // Verify file contents read from disk.
        QCOMPARE(actualContents, expectedContents);

        // Cleanup.
        file.remove();
    }
}

/**
 * OBJECTIVE:
 *      Attempt to replace a file that is in use by another program (robustness
 *      case).
 *
 * INPUTS:
 *      - A file that already exists on disk, and that is held open such that it
 *        cannot be replaced.
 *
 * EXPECTED RESULTS:
 *      - A writeError() signal is received with an error message.
 *      - A writeComplete() signal is NOT received.
 *      - The original file is unchanged.
 */
void AsyncTextWriterTest::writeFailureKeepsOriginalFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString fileName = dir.filePath("inuse.txt");
    QFile file(fileName);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("original");
    file.close();

    AsyncTextWriter writer(fileName);
    QSignalSpy completeSpy(&writer, &AsyncTextWriter::writeComplete);
    QSignalSpy errorSpy(&writer, &AsyncTextWriter::writeError);

    // Windows does not allow replacing a file while it is open.
    QVERIFY(file.open(QIODevice::ReadOnly));

    QVERIFY(writer.write("changed"));
    writer.waitForFinished();

    QCOMPARE(completeSpy.count(), 0);
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(!errorSpy.at(0).at(0).toString().isEmpty());
    QCOMPARE(file.readAll(), QByteArray("original"));
}

QTEST_MAIN(AsyncTextWriterTest)
#include "asynctextwritertest.moc"

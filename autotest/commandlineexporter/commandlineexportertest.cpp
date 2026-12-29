/*
 * SPDX-FileCopyrightText: 2026 Chris Bryan <chrismbryan@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "export/commandlineexporter.h"
#include "export/exportformat.h"

using namespace ghostwriter;

/**
 * Uses an echo command as the "processor" so the output is the composed
 * argument list, letting tests assert which arguments were passed.
 *
 * Not plain `echo`: on Windows it is a cmd.exe builtin, which QProcess
 * cannot start.  CMake's own `-E echo` is portable and always present.
 */
static QString echoCommand(const QString &arguments)
{
    return QStringLiteral("\"%1\" -E echo %2").arg(QStringLiteral(CMAKE_COMMAND_PATH), arguments);
}

class CommandLineExporterTest : public QObject
{
    Q_OBJECT

private slots:
    void sourcePositionsArgument_data();
    void sourcePositionsArgument();
    void fileExportNeverGetsSourcePositions();
    void emptyTextDoesNotWaitForInput();
};

void CommandLineExporterTest::sourcePositionsArgument_data()
{
    QTest::addColumn<QString>("argument");
    QTest::addColumn<bool>("enabled");
    QTest::addColumn<bool>("expectFlag");

    QTest::newRow("supported, sync on") << "--sourcepos" << true << true;
    QTest::newRow("supported, sync off") << "--sourcepos" << false << false;
    QTest::newRow("unsupported, sync on") << QString() << true << false;
}

void CommandLineExporterTest::sourcePositionsArgument()
{
    QFETCH(QString, argument);
    QFETCH(bool, enabled);
    QFETCH(bool, expectFlag);

    CommandLineExporter exporter("echo");
    exporter.setHtmlRenderCommand(echoCommand("render"));
    exporter.setSourcePositionsArgument(argument);

    QString html;
    exporter.exportToHtml("text", html, enabled);

    QVERIFY2(html.startsWith("render"), qPrintable(html));
    QCOMPARE(html.contains("--sourcepos"), expectFlag);
}

void CommandLineExporterTest::fileExportNeverGetsSourcePositions()
{
    CommandLineExporter exporter("echo");
    exporter.addFileExportCommand(ExportFormat::HTML, echoCommand("export"));
    exporter.setSourcePositionsArgument("--sourcepos");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString out = dir.filePath("out.html");

    QString err;
    exporter.exportToFile(ExportFormat::HTML, QString(), "text", out, err);
    QVERIFY2(err.isNull(), qPrintable(err));

    QFile file(out);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString content = QString::fromUtf8(file.readAll());
    QVERIFY2(content.startsWith("export"), qPrintable(content));
    QVERIFY(!content.contains("--sourcepos"));
}

/**
 * The command must see the end of its input even if there is no text to write.
 * Otherwise, it waits for input until the export times out after 30 seconds.
 */
void CommandLineExporterTest::emptyTextDoesNotWaitForInput()
{
    // Windows' sort command reads all of its input before writing any output.
    CommandLineExporter exporter("sort");
    exporter.setHtmlRenderCommand("sort");

    QElapsedTimer timer;
    timer.start();

    QString html;
    exporter.exportToHtml("", html, false);

    QVERIFY2(html.isEmpty(), qPrintable(html));
    QVERIFY(timer.elapsed() < 10000);
}

QTEST_GUILESS_MAIN(CommandLineExporterTest)

#include "commandlineexportertest.moc"

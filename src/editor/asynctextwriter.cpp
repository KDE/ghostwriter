/*
 * SPDX-FileCopyrightText: 2022-2023 Megan Conkle <megan.conkle@kdemail.net>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <QApplication>
#include <QFileInfo>
#include <QFuture>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QtConcurrentRun>
#include <QTextStream>

#include "asynctextwriter.h"

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#define DEFAULT_STREAM_CODEC QTextCodec::codecForName("UTF-8")
#else
#define DEFAULT_STREAM_CODEC QStringConverter::Utf8;
#endif

namespace ghostwriter
{
class AsyncTextWriterPrivate
{
    Q_DECLARE_PUBLIC(AsyncTextWriter)

public:
    AsyncTextWriterPrivate(AsyncTextWriter *q_ptr) :
        q_ptr(q_ptr) { }
    ~AsyncTextWriterPrivate() { }

    AsyncTextWriter *q_ptr;
    QString fileName;
    AsyncTextWriter::Encoding encoding;
    QFutureWatcher<QString> *writeFutureWatcher = nullptr;
    bool writeInProgress = false;

    void initialize(const QString &fileName);

    /*
    * Writes the given text to the given file path, returning a null
    * string if successful, otherwise an error message.  Note that this
    * method is intended to be run in a separate thread from the main
    * Qt event loop, and should thus never interact with any widgets.
    */
    static QString writeToDisk(const QString &text,
        const QString &fileName,
        AsyncTextWriter::Encoding encoding);

    /*
    * Handles any errors or tidying up after an asynchronous save operation.
    */
    void onWriteCompleted();
};

AsyncTextWriter::AsyncTextWriter(const QString &fileName,
    QObject *parent) :
        QObject(parent),
        d_ptr(new AsyncTextWriterPrivate(this))
{
    Q_D(AsyncTextWriter);

    d->initialize(fileName);
}

AsyncTextWriter::~AsyncTextWriter()
{
    ;
}

QString AsyncTextWriter::fileName() const
{
    Q_D(const AsyncTextWriter);

    return d->fileName;
}

void AsyncTextWriter::setFileName(const QString &fileName)
{
    Q_D(AsyncTextWriter);

    d->fileName = QFileInfo(fileName).absoluteFilePath();
}

void AsyncTextWriter::setEncoding(AsyncTextWriter::Encoding encoding)
{
    Q_D(AsyncTextWriter);

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    if (nullptr == encoding) {
        d->encoding = DEFAULT_STREAM_CODEC;
        return;
    }
#endif

    d->encoding = encoding;
}

AsyncTextWriter::Encoding AsyncTextWriter::encoding() const
{
    Q_D(const AsyncTextWriter);

    return d->encoding;
}

bool AsyncTextWriter::writeInProgress() const
{
    Q_D(const AsyncTextWriter);

    return d->writeInProgress;
}

void AsyncTextWriter::waitForFinished()
{
    Q_D(const AsyncTextWriter);

    if (d->writeFutureWatcher->isRunning() || d->writeFutureWatcher->isStarted()) {
        d->writeFutureWatcher->waitForFinished();
    }

    qApp->processEvents();
}

bool AsyncTextWriter::write(const QString &text)
{
    Q_D(AsyncTextWriter);

    if (d->fileName.isNull() || d->fileName.isEmpty()) {
        return false;
    }

    if (d->writeFutureWatcher->isRunning()
            || d->writeFutureWatcher->isStarted()) {
        d->writeFutureWatcher->waitForFinished();
    }

    d->writeInProgress = true;

    QFuture<QString> future =
        QtConcurrent::run
        (
            &AsyncTextWriterPrivate::writeToDisk,
            text,
            d->fileName,
            d->encoding
        );

    d->writeFutureWatcher->setFuture(future);

    if (d->fileName.isNull() || d->fileName.isEmpty()) {
        return false;
    }

    return true;
}

void AsyncTextWriterPrivate::initialize(const QString &fileName)
{
    Q_Q(AsyncTextWriter);

    this->fileName = QFileInfo(fileName).absoluteFilePath();
    this->encoding = DEFAULT_STREAM_CODEC;
    this->writeFutureWatcher = new QFutureWatcher<QString>(q);

    q->connect(this->writeFutureWatcher,
        &QFutureWatcher<QString>::finished,
        [this]() {
            this->onWriteCompleted();
        }
    );
}

QString AsyncTextWriterPrivate::writeToDisk(const QString &text,
    const QString &fileName,
    AsyncTextWriter::Encoding encoding)
{
    QSaveFile file(fileName);
    file.setDirectWriteFallback(true);

    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        return file.errorString();
    }

    // Write contents to disk.
    QTextStream stream(&file);

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    stream.setCodec(encoding);
#else
    stream.setEncoding(encoding);
#endif

    stream << text;

    // Text is buffered by the stream, so flush it now.  Otherwise, write
    // errors (i.e., a full disk) would go unnoticed.
    stream.flush();

    if ((QTextStream::Ok != stream.status()) || (QFile::NoError != file.error())) {
        // Get the error string before cancelling, since cancelWriting()
        // replaces it.
        QString err = file.errorString();
        file.cancelWriting();
        return err;
    }

    // Commit changes (and close the file).  Note that the original file is
    // only replaced at this point, which can also fail.
    if (!file.commit()) {
        return file.errorString();
    }

    // All done!
    return QString();
}

void AsyncTextWriterPrivate::onWriteCompleted()
{
    Q_Q(AsyncTextWriter);

    QString err = this->writeFutureWatcher->result();

    this->writeInProgress = false;

    if (!err.isNull() && !err.isEmpty()) {
        emit q->writeError(err);
        return;
    }

    emit q->writeComplete();
}

} //namespace ghostwriter

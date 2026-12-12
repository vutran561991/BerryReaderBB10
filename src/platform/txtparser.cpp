#include "txtparser.h"

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QThread>

#include <string>

#include "core/epubpackage.h"
#include "core/importpolicy.h"
#include "core/txtsplitter.h"

using namespace berryreader::core;

namespace {

bool isCancelled(const QAtomicInt *cancel)
{
    return cancel && int(*cancel) != 0;
}

bool onUiThread()
{
    const QCoreApplication *app = QCoreApplication::instance();
    return app && QThread::currentThread() == app->thread();
}

std::string toStd(const QString &text)
{
    const QByteArray bytes = text.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

void fail(BookParseOutcome *outcome, ParseError error, const QString &detail)
{
    outcome->error = error;
    outcome->detail = detail;
}

/**
 * First pass: the encoding of the whole file. False when the file cannot be read or the
 * pass was cancelled (`outcome` then says which).
 */
bool detectEncoding(const QString &file, TextEncoding fallback, const QAtomicInt *cancel,
                    EncodingDetection *detection, BookParseOutcome *outcome)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        fail(outcome, kParseErrorInvalid, "cannot open the text file: " + in.errorString());
        return false;
    }
    EncodingDetector detector(fallback);
    QByteArray buffer(kImportChunkBytes, '\0');
    for (;;) {
        if (isCancelled(cancel)) {
            fail(outcome, kParseErrorCancelled, "cancelled");
            return false;
        }
        const qint64 got = in.read(buffer.data(), buffer.size());
        if (got < 0) {
            fail(outcome, kParseErrorInvalid, "cannot read the text file: " + in.errorString());
            return false;
        }
        if (got == 0) {
            break;
        }
        detector.add(buffer.constData(), static_cast<std::size_t>(got));
    }
    *detection = detector.finish();
    return true;
}

} // namespace

TxtParser::TxtParser(const StoragePaths &paths, TextEncoding fallback)
    : m_paths(paths)
    , m_fallback(fallback)
{
}

BookParseOutcome TxtParser::parse(const QString &bookFile, const QString &bookId,
                                  const QAtomicInt *cancel) const
{
    BookParseOutcome outcome;
    if (onUiThread()) {
        fail(&outcome, kParseErrorThread, "refused on the UI thread");
        return outcome;
    }
    const QFileInfo info(bookFile);
    if (!info.isFile() || info.isSymLink()) {
        fail(&outcome, kParseErrorInvalid, "the text file is missing");
        return outcome;
    }
    if (static_cast<long long>(info.size()) > kMaxTxtFileBytes) {
        fail(&outcome, kParseErrorTooLarge, "the text file is larger than the limit");
        return outcome;
    }
    if (m_paths.bookDirectory(bookId).isEmpty()) {
        fail(&outcome, kParseErrorUnpack, "not a valid book id");
        return outcome;
    }

    QElapsedTimer timer;
    timer.start();
    EncodingDetection detection;
    if (!detectEncoding(bookFile, m_fallback, cancel, &detection, &outcome)) {
        return outcome;
    }
    outcome.parseMs = timer.elapsed();
    if (detection.verdict == kVerdictBinary) {
        fail(&outcome, kParseErrorInvalid, "the file contains NUL bytes: not a text file");
        return outcome;
    }
    if (detection.verdict == kVerdictUnsupported) {
        fail(&outcome, kParseErrorInvalid, "UTF-32 text is not supported");
        return outcome;
    }

    outcome.model.metadata.title = titleFromFileName(toStd(info.fileName()));
    if (outcome.model.metadata.title.empty()) {
        outcome.model.warnings.push_back("no title: the file name is empty");
    }
    outcome.model.warnings.push_back(std::string("encoding ") + textEncodingName(detection.encoding) +
                                     (detection.fromBom ? " (byte order mark)" : ""));
    qDebug() << "[txt] parsed" << info.fileName() << "encoding" << textEncodingName(detection.encoding)
             << "bom" << detection.fromBom << "detect ms" << outcome.parseMs;
    return outcome;
}

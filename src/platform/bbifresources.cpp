#include "bbifresources.h"

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>
#include <QtGui/QImageReader>

#include <utility>

#include "bbifyield.h"
#include "core/sanitizepolicy.h"

using namespace berryreader::core;

namespace {

const int kJpegQuality = 85;

QString fromStd(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

} // namespace

BbifResourceWriter::BbifResourceWriter(const QString &unpackedRoot, const QString &stagingDir,
                                       const std::vector<std::string> &chapterPaths)
    : m_root(unpackedRoot)
    , m_staging(stagingDir)
    , m_unusable(0)
    , m_writeFailed(false)
    , m_cancel(0)
    , m_sink(0)
    , m_stopped(false)
{
    for (std::size_t i = 0; i < chapterPaths.size(); ++i) {
        m_chapters.insert(std::make_pair(chapterPaths[i], i));
    }
}

void BbifResourceWriter::setYield(const QAtomicInt *cancel, IBbifProgressSink *sink)
{
    m_cancel = cancel;
    m_sink = sink;
    m_stopped = false;
}

bool BbifResourceWriter::findChapter(const std::string &archivePath, std::size_t *spineIndex) const
{
    const std::map<std::string, std::size_t>::const_iterator it = m_chapters.find(archivePath);
    if (it == m_chapters.end()) {
        return false;
    }
    *spineIndex = it->second;
    return true;
}

unsigned long BbifResourceWriter::storeImage(const std::string &archivePath)
{
    const std::map<std::string, unsigned long>::const_iterator cached = m_cache.find(archivePath);
    if (cached != m_cache.end()) {
        return cached->second;
    }
    if (m_stopped || bbifStopped(m_cancel, m_sink)) {
        m_stopped = true;
        m_writeFailed = true;
        return kBbifNoResource;
    }
    if (m_entries.size() >= static_cast<std::size_t>(kMaxImagesPerBook)) {
        ++m_unusable;
        m_cache[archivePath] = kBbifNoResource;
        return kBbifNoResource;
    }
    const QString source = m_root + "/" + fromStd(archivePath);
    const QFileInfo info(source);
    if (!info.isFile() || info.isSymLink()) {
        ++m_unusable;
        m_cache[archivePath] = kBbifNoResource;
        return kBbifNoResource;
    }
    QImageReader reader(source);
    const QByteArray format = reader.format().toLower();
    const bool isJpeg = (format == "jpeg");
    if (!isJpeg && format != "png" && format != "gif") {
        ++m_unusable;
        m_cache[archivePath] = kBbifNoResource;
        return kBbifNoResource;
    }
    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0 ||
        static_cast<qint64>(size.width()) * size.height() >
            static_cast<qint64>(kMaxContentImagePixels)) {
        ++m_unusable;
        m_cache[archivePath] = kBbifNoResource;
        return kBbifNoResource;
    }
    int width = size.width();
    int height = size.height();
    const bool scale = fitWithin(size.width(), size.height(), kMaxContentImageEdge, &width, &height);
    const std::string ext = isJpeg ? "jpg" : (scale || format == "png" ? "png" : "gif");
    const std::size_t idx = m_entries.size();
    const QString relQ = QString("resources/i%1.%2")
        .arg(static_cast<uint>(idx), 4, 10, QLatin1Char('0'))
        .arg(QString::fromLatin1(ext.c_str()));
    const std::string rel = relQ.toStdString();
    const QString target = m_staging + "/" + relQ;
    if (!scale) {
        if (!QFile::copy(source, target)) {
            QFile::remove(target);
            m_writeFailed = true;
            return kBbifNoResource;
        }
    } else {
        reader.setScaledSize(QSize(width, height));
        const QImage decoded = reader.read();
        if (decoded.isNull()) {
            ++m_unusable;
            m_cache[archivePath] = kBbifNoResource;
            return kBbifNoResource;
        }
        const bool saved = isJpeg ? decoded.save(target, "JPEG", kJpegQuality)
                                  : decoded.save(target, "PNG");
        if (!saved) {
            QFile::remove(target);
            m_writeFailed = true;
            return kBbifNoResource;
        }
    }
    BbifResourceEntry entry;
    entry.id = static_cast<unsigned long>(idx);
    entry.path = rel;
    entry.mimeType = ext == "jpg" ? "image/jpeg" : (ext == "png" ? "image/png" : "image/gif");
    entry.width = width;
    entry.height = height;
    m_entries.push_back(entry);
    m_cache[archivePath] = entry.id;
    return entry.id;
}

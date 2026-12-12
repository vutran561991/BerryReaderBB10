#ifndef BERRYREADER_PLATFORM_BBIFFORMATADAPTERS_H
#define BERRYREADER_PLATFORM_BBIFFORMATADAPTERS_H

#include <QtCore/QAtomicInt>
#include <QtCore/QFile>
#include <QtCore/QString>

#include "bbifbuilder.h"
#include "core/bbifmanifest.h"
#include "core/bbifwriter.h"
#include "core/bookmodel.h"

/** QFile-backed BbifWriteSink streaming content.bin, content.idx, and styles.bin to staging. */
class FileBbifWriteSink : public berryreader::core::BbifWriteSink
{
public:
    FileBbifWriteSink();
    ~FileBbifWriteSink();

    bool open(const QString &stagingDir);
    void close();

    /**
     * Installs the yield check run before every content chunk (pause in place). A pause
     * blocks inside writeContent; a cancel makes it fail and sets stopped(), so the caller can
     * report "cancelled" instead of a write error.
     */
    void setYield(const QAtomicInt *cancel, IBbifProgressSink *sink);
    /** True when writeContent refused because the build was cancelled. */
    bool stopped() const { return m_stopped; }

    bool writeContent(const unsigned char *data, std::size_t size);
    bool writeContentHeaderAtStart(const unsigned char header[berryreader::core::kBbifHeaderBytes]);
    bool writeIndex(const unsigned char *data, std::size_t size);
    bool writeIndexHeaderAtStart(const unsigned char header[berryreader::core::kBbifIndexHeaderBytes]);
    bool writeStyles(const unsigned char *data, std::size_t size);

private:
    Q_DISABLE_COPY(FileBbifWriteSink)

    QFile m_content;
    QFile m_index;
    QString m_stylesPath;
    const QAtomicInt *m_cancel;
    IBbifProgressSink *m_sink;
    bool m_stopped;
};

/**
 * Streams a plain-text file (or PalmDOC text) through EncodingDetector + TextDecoder
 * into `writer` using TxtSplitter's 50 KB chapter boundaries (`part-0001`, `part-0002`, ...).
 */
berryreader::core::ParseError convertTxtToBbif(
    const QString &filePath, const QAtomicInt *cancel, IBbifProgressSink *sink,
    berryreader::core::BbifWriter *writer, berryreader::core::BbifManifest *manifest,
    QString *detail);

/**
 * Converts an unpacked EPUB or MOBI/KF8 package (OPF + NCX/NAV + XHTML chapters) into
 * `writer`, populating `manifest` and resolved `outToc` entries.
 */
berryreader::core::ParseError convertPackageToBbif(
    const QString &unpackedRoot, const std::string &opfPath, const QString &originalFile,
    const QString &stagingDir, const QAtomicInt *cancel, IBbifProgressSink *sink,
    berryreader::core::BbifWriter *writer, berryreader::core::BbifManifest *manifest,
    std::vector<berryreader::core::BbifTocEntry> *outToc, QString *detail);

#endif

#ifndef BERRYREADER_PLATFORM_BBIFRESOURCES_H
#define BERRYREADER_PLATFORM_BBIFRESOURCES_H

#include <QtCore/QAtomicInt>
#include <QtCore/QString>

#include <map>
#include <string>
#include <vector>

#include "core/bbifformat.h"
#include "core/bbifmanifest.h"

class IBbifProgressSink;

/**
 * Resolves and stores validated local image resources for BBIF conversion into
 * `<staging>/resources/` (JPEG, PNG, GIF only; bounded pixel count and edge size).
 */
class BbifResourceWriter
{
public:
    BbifResourceWriter(const QString &unpackedRoot, const QString &stagingDir,
                       const std::vector<std::string> &chapterPaths);

    /**
     * Installs the yield check run before each new image is processed (pause in
     * place). A pause blocks inside storeImage; a cancel makes it fail with writeFailed() and
     * stopped() both true, so the caller reports "cancelled" and not a write error.
     */
    void setYield(const QAtomicInt *cancel, IBbifProgressSink *sink);
    /** True when storeImage refused because the build was cancelled. */
    bool stopped() const { return m_stopped; }

    /** Stores or returns cached resourceId for `archivePath`; returns kBbifNoResource if unusable. */
    unsigned long storeImage(const std::string &archivePath);

    /** Resolves `archivePath` to its 0-based spine index; false if not in reading order. */
    bool findChapter(const std::string &archivePath, std::size_t *spineIndex) const;

    const std::vector<berryreader::core::BbifResourceEntry> &resources() const { return m_entries; }
    int imagesUnusable() const { return m_unusable; }
    bool writeFailed() const { return m_writeFailed; }

private:
    QString m_root;
    QString m_staging;
    std::map<std::string, unsigned long> m_cache;
    std::map<std::string, std::size_t> m_chapters;
    std::vector<berryreader::core::BbifResourceEntry> m_entries;
    int m_unusable;
    bool m_writeFailed;
    const QAtomicInt *m_cancel;
    IBbifProgressSink *m_sink;
    bool m_stopped;
};

#endif

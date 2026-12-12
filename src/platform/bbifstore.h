#ifndef BERRYREADER_PLATFORM_BBIFSTORE_H
#define BERRYREADER_PLATFORM_BBIFSTORE_H

#include <QtCore/QFile>
#include <QtCore/QString>

#include <string>
#include <vector>

#include "core/bbifanchor.h"
#include "core/bbifformat.h"
#include "core/bbifmanifest.h"
#include "core/bbifreader.h"
#include "storagepaths.h"

class SessionToken;

/**
 * Bounded random-access reader over a committed BBIF generation under
 * `<shared>/BBIF/<bookId>/<generation>/`. Does not load content.bin or content.idx
 * whole into memory, and exposes `IBbifChapterSource` for legacy anchor remapping.
 */
class BbifStore : public berryreader::core::IBbifChapterSource
{
public:
    explicit BbifStore(const StoragePaths &paths);
    ~BbifStore();

    /** Opens and validates manifest.json, toc.json, styles.bin, content.idx, and content.bin headers. */
    bool open(const QString &bookId, const QString &generation, QString *error = 0);
    void close();

    /**
     * Binds a session ticket: while `session` says `ticket` is no longer
     * current, readBlock(), readChunkAt() and verifyIntegrity() fail with "cancelled" instead
     * of reading, so a closed or switched book stops costing I/O. Null `session` turns it off.
     * The pointer is not owned and must outlive the store.
     */
    void bindSession(const SessionToken *session, int ticket);
    /** True when a bound session has moved on from the bound ticket. */
    bool isCancelled() const;

    bool isOpen() const { return m_open; }
    const QString &generationDir() const { return m_genDir; }
    const berryreader::core::BbifManifest &manifest() const { return m_manifest; }
    const std::vector<berryreader::core::BbifTocEntry> &toc() const { return m_toc; }
    const std::vector<berryreader::core::BbifStyleEntry> &styles() const { return m_reader.styles(); }
    const berryreader::core::BbifReader &reader() const { return m_reader; }

    /** Verifies every index record CRC and every chunk CRC in content.bin. */
    bool verifyIntegrity(QString *error = 0) const;

    bool readBlock(unsigned long blockId, berryreader::core::BbifBlockData *block,
                   QString *error = 0) const;
    bool readChunkAt(unsigned long long chunkFileOffset,
                     berryreader::core::BbifChunkHeader *header,
                     std::vector<berryreader::core::BbifBlockData> *blocks,
                     QString *error = 0) const;
    bool findBlockAtCodepoint(unsigned long chapterIndex, unsigned long codepointOffset,
                              berryreader::core::BbifIndexRecord *record) const;

    /** Validated full file path inside `<genDir>/resources/`, or empty if invalid/missing. */
    QString resourceFilePath(unsigned long resourceId) const;

    // IBbifChapterSource (for core::remapLegacyAnchor)
    std::size_t chapterCount() const;
    std::string chapterHref(std::size_t chapterIndex) const;
    std::string chapterContentHash(std::size_t chapterIndex) const;
    unsigned long chapterTotalCodepoints(std::size_t chapterIndex) const;
    bool visitChapterBlocks(std::size_t chapterIndex,
                            berryreader::core::IBbifSliceVisitor *visitor) const;

private:
    Q_DISABLE_COPY(BbifStore)

    class FileByteSource : public berryreader::core::BbifByteSource
    {
    public:
        FileByteSource() : m_size(0), m_session(0), m_ticket(0) {}
        /** Reads fail while `session` says `ticket` is stale (BbifStore::bindSession). */
        void bindSession(const SessionToken *session, int ticket)
        {
            m_session = session;
            m_ticket = ticket;
        }
        bool openFile(const QString &path);
        void closeFile();
        unsigned long long size() const;
        bool readAt(unsigned long long offset, std::size_t length, unsigned char *out);

    private:
        QFile m_file;
        unsigned long long m_size;
        const SessionToken *m_session;
        int m_ticket;
    };

    StoragePaths m_paths;
    bool m_open;
    const SessionToken *m_session;
    int m_ticket;
    QString m_genDir;
    FileByteSource m_contentSource;
    FileByteSource m_indexSource;
    berryreader::core::BbifReader m_reader;
    berryreader::core::BbifManifest m_manifest;
    std::vector<berryreader::core::BbifTocEntry> m_toc;
};

#endif

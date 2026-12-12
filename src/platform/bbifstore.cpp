#include "bbifstore.h"

#include <QtCore/QByteArray>
#include <QtCore/QFileInfo>

#include <cstring>

#include "core/importpolicy.h"
#include "sessiontoken.h"

using namespace berryreader::core;

namespace {

const qint64 kMaxJsonFileBytes = 4 * 1024 * 1024;

bool readTextFile(const QString &path, std::string *out)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size() > kMaxJsonFileBytes) {
        return false;
    }
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = in.readAll();
    out->assign(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    return true;
}

bool readBinaryFile(const QString &path, std::vector<unsigned char> *out, qint64 maxBytes)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || info.size() > maxBytes) {
        return false;
    }
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = in.readAll();
    out->assign(reinterpret_cast<const unsigned char *>(bytes.constData()),
                reinterpret_cast<const unsigned char *>(bytes.constData()) + bytes.size());
    return true;
}

void setErr(QString *error, const QString &msg)
{
    if (error != 0) {
        *error = msg;
    }
}

} // namespace

bool BbifStore::FileByteSource::openFile(const QString &path)
{
    closeFile();
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) {
        return false;
    }
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly)) {
        return false;
    }
    m_size = static_cast<unsigned long long>(info.size());
    return true;
}

void BbifStore::FileByteSource::closeFile()
{
    if (m_file.isOpen()) {
        m_file.close();
    }
    m_size = 0;
}

unsigned long long BbifStore::FileByteSource::size() const
{
    return m_size;
}

bool BbifStore::FileByteSource::readAt(unsigned long long offset, std::size_t length,
                                       unsigned char *out)
{
    if (!m_file.isOpen() || offset > m_size ||
        static_cast<unsigned long long>(length) > m_size - offset) {
        return false;
    }
    // Checked on every read: the lowest point every BBIF access passes through.
    if (m_session != 0 && !m_session->isCurrent(m_ticket)) {
        return false;
    }
    if (length == 0) {
        return true;
    }
    if (!m_file.seek(static_cast<qint64>(offset))) {
        return false;
    }
    std::size_t done = 0;
    while (done < length) {
        const qint64 got = m_file.read(reinterpret_cast<char *>(out + done),
                                       static_cast<qint64>(length - done));
        if (got <= 0) {
            return false;
        }
        done += static_cast<std::size_t>(got);
    }
    return true;
}

BbifStore::BbifStore(const StoragePaths &paths)
    : m_paths(paths)
    , m_open(false)
    , m_session(0)
    , m_ticket(0)
{
}

void BbifStore::bindSession(const SessionToken *session, int ticket)
{
    m_session = session;
    m_ticket = ticket;
    m_contentSource.bindSession(session, ticket);
    m_indexSource.bindSession(session, ticket);
}

bool BbifStore::isCancelled() const
{
    return m_session != 0 && !m_session->isCurrent(m_ticket);
}

BbifStore::~BbifStore()
{
    close();
}

bool BbifStore::open(const QString &bookId, const QString &generation, QString *error)
{
    close();
    const QString genDir = m_paths.optimizedGenerationDirectory(bookId, generation);
    if (genDir.isEmpty() || !QFileInfo(genDir).isDir()) {
        setErr(error, "BBIF generation directory missing or invalid");
        return false;
    }

    std::string manifestText;
    if (!readTextFile(genDir + "/manifest.json", &manifestText) ||
        !parseBbifManifest(manifestText, &m_manifest)) {
        setErr(error, "corrupt or unreadable manifest.json");
        return false;
    }
    std::string tocText;
    if (!readTextFile(genDir + "/toc.json", &tocText) || !parseBbifToc(tocText, &m_toc)) {
        setErr(error, "corrupt or unreadable toc.json");
        close();
        return false;
    }
    std::vector<unsigned char> stylesBytes;
    const qint64 kMaxStylesBytes = 4 * 1024 * 1024;
    if (!readBinaryFile(genDir + "/styles.bin", &stylesBytes, kMaxStylesBytes)) {
        setErr(error, "unreadable styles.bin");
        close();
        return false;
    }
    if (!m_contentSource.openFile(genDir + "/content.bin") ||
        !m_indexSource.openFile(genDir + "/content.idx")) {
        setErr(error, "unreadable content.bin or content.idx");
        close();
        return false;
    }
    if (!m_reader.open(&m_contentSource, &m_indexSource,
                       stylesBytes.empty() ? 0 : &stylesBytes[0], stylesBytes.size())) {
        setErr(error, "invalid BBIF binary header or styles CRC");
        close();
        return false;
    }
    if (m_manifest.blockCount != m_reader.contentHeader().totalBlocks ||
        m_manifest.chapterCount != m_reader.indexHeader().chapterCount) {
        setErr(error, "manifest counts do not match BBIF binary header");
        close();
        return false;
    }
    m_genDir = genDir;
    m_open = true;
    return true;
}

void BbifStore::close()
{
    m_open = false;
    m_genDir.clear();
    m_contentSource.closeFile();
    m_indexSource.closeFile();
    m_manifest = BbifManifest();
    m_toc.clear();
}

bool BbifStore::verifyIntegrity(QString *error) const
{
    if (!m_open) {
        setErr(error, "BBIF store is not open");
        return false;
    }
    if (!m_reader.verifyAllIntegrity()) {
        setErr(error, "BBIF CRC or structure verification failed");
        return false;
    }
    return true;
}

bool BbifStore::readBlock(unsigned long blockId, BbifBlockData *block, QString *error) const
{
    if (!m_open || !m_reader.readBlock(blockId, block)) {
        setErr(error, "failed to read BBIF block");
        return false;
    }
    return true;
}

bool BbifStore::readChunkAt(unsigned long long chunkFileOffset, BbifChunkHeader *header,
                            std::vector<BbifBlockData> *blocks, QString *error) const
{
    if (!m_open || !m_reader.readChunkAt(chunkFileOffset, header, blocks)) {
        setErr(error, "failed to read or verify BBIF chunk");
        return false;
    }
    return true;
}

bool BbifStore::findBlockAtCodepoint(unsigned long chapterIndex, unsigned long codepointOffset,
                                     BbifIndexRecord *record) const
{
    return m_open && m_reader.findBlockAtCodepoint(chapterIndex, codepointOffset, record);
}

QString BbifStore::resourceFilePath(unsigned long resourceId) const
{
    if (!m_open || resourceId >= m_manifest.resources.size()) {
        return QString();
    }
    const std::string &rel = m_manifest.resources[static_cast<std::size_t>(resourceId)].path;
    if (rel.find("resources/") != 0 || rel.find("..") != std::string::npos ||
        rel.find('\\') != std::string::npos) {
        return QString();
    }
    const QString full = m_genDir + "/" + QString::fromUtf8(rel.data(), static_cast<int>(rel.size()));
    return QFileInfo(full).isFile() ? full : QString();
}

std::size_t BbifStore::chapterCount() const
{
    return m_manifest.chapters.size();
}

std::string BbifStore::chapterHref(std::size_t chapterIndex) const
{
    return chapterIndex < m_manifest.chapters.size()
        ? m_manifest.chapters[chapterIndex].href
        : std::string();
}

std::string BbifStore::chapterContentHash(std::size_t chapterIndex) const
{
    return chapterIndex < m_manifest.chapters.size()
        ? m_manifest.chapters[chapterIndex].contentHash
        : std::string();
}

unsigned long BbifStore::chapterTotalCodepoints(std::size_t chapterIndex) const
{
    return chapterIndex < m_manifest.chapters.size()
        ? m_manifest.chapters[chapterIndex].codepoints
        : 0UL;
}

bool BbifStore::visitChapterBlocks(std::size_t chapterIndex, IBbifSliceVisitor *visitor) const
{
    if (!m_open || visitor == 0 || chapterIndex >= m_manifest.chapters.size()) {
        return false;
    }
    const BbifChapterEntry &ch = m_manifest.chapters[chapterIndex];
    if (ch.blockCount == 0) {
        return true;
    }
    unsigned long blockIdx = ch.firstBlock;
    const unsigned long endBlock = ch.firstBlock + ch.blockCount;
    while (blockIdx < endBlock) {
        BbifIndexRecord rec;
        if (!m_reader.readIndexRecord(blockIdx, &rec)) {
            return false;
        }
        BbifChunkHeader hdr;
        std::vector<BbifBlockData> chunkBlocks;
        if (!m_reader.readChunkAt(rec.chunkFileOffset, &hdr, &chunkBlocks)) {
            return false;
        }
        const unsigned long prevBlock = blockIdx;
        for (std::size_t i = 0; i < chunkBlocks.size() && blockIdx < endBlock; ++i) {
            if (chunkBlocks[i].blockId < blockIdx) {
                continue;
            }
            if (chunkBlocks[i].blockId != blockIdx) {
                return false;
            }
            BbifIndexRecord blkRec;
            if (!m_reader.readIndexRecord(blockIdx, &blkRec)) {
                return false;
            }
            BbifBlockSlice slice;
            slice.blockId = chunkBlocks[i].blockId;
            slice.cumCodepoints = blkRec.cumCodepoints;
            slice.codepointCount = blkRec.codepointCount;
            slice.text = chunkBlocks[i].text;
            if (!visitor->onBlock(slice)) {
                return false;
            }
            ++blockIdx;
        }
        if (blockIdx == prevBlock) {
            return false;
        }
    }
    return true;
}

#include "ziparchive.h"

#include <vector>

#include "unzip.h"

namespace berryreader {
namespace core {

namespace {

/**
 * Longest name copied out of the central directory. A longer name is replaced by a
 * placeholder of the same kind (too long), which the policy refuses anyway.
 */
const unsigned long kMaxCopiedNameBytes = 4096;

unzFile handle(void *file)
{
    return static_cast<unzFile>(file);
}

} // namespace

ZipArchive::ZipArchive()
    : m_file(0)
    , m_entryOpen(false)
    , m_declaredEntries(0)
{
}

ZipArchive::~ZipArchive()
{
    close();
}

bool ZipArchive::open(const std::string &path)
{
    close();
    unzFile file = unzOpen64(path.c_str());
    if (!file) {
        return false;
    }
    unz_global_info64 info;
    if (unzGetGlobalInfo64(file, &info) != UNZ_OK) {
        unzClose(file);
        return false;
    }
    m_file = file;
    m_declaredEntries = info.number_entry;
    return true;
}

void ZipArchive::close()
{
    if (!m_file) {
        return;
    }
    if (m_entryOpen) {
        unzCloseCurrentFile(handle(m_file));
        m_entryOpen = false;
    }
    unzClose(handle(m_file));
    m_file = 0;
    m_declaredEntries = 0;
}

bool ZipArchive::isOpen() const
{
    return m_file != 0;
}

unsigned long long ZipArchive::declaredEntries() const
{
    return m_declaredEntries;
}

ZipArchive::Step ZipArchive::first()
{
    if (!m_file) {
        return kStepError;
    }
    closeEntry();
    // minizip would try to read a header even when the archive states zero entries.
    if (m_declaredEntries == 0) {
        return kStepEnd;
    }
    return unzGoToFirstFile(handle(m_file)) == UNZ_OK ? kStepEntry : kStepError;
}

ZipArchive::Step ZipArchive::next()
{
    if (!m_file) {
        return kStepError;
    }
    closeEntry();
    const int result = unzGoToNextFile(handle(m_file));
    if (result == UNZ_OK) {
        return kStepEntry;
    }
    return result == UNZ_END_OF_LIST_OF_FILE ? kStepEnd : kStepError;
}

bool ZipArchive::locate(const std::string &name)
{
    if (!m_file) {
        return false;
    }
    closeEntry();
    // 1 = case-sensitive comparison in minizip.
    return unzLocateFile(handle(m_file), name.c_str(), 1) == UNZ_OK;
}

bool ZipArchive::header(ZipEntryHeader *out)
{
    if (!m_file) {
        return false;
    }
    unz_file_info64 info;
    if (unzGetCurrentFileInfo64(handle(m_file), &info, 0, 0, 0, 0, 0, 0) != UNZ_OK) {
        return false;
    }
    if (info.size_filename > kMaxCopiedNameBytes) {
        out->name.assign(kZipMaxNameBytes + 1, 'x');
    } else {
        // The name is copied with its exact length, so an embedded NUL stays visible to
        // the policy instead of silently shortening the name.
        std::vector<char> name(info.size_filename + 1, '\0');
        if (unzGetCurrentFileInfo64(handle(m_file), &info, &name[0],
                                    static_cast<uLong>(name.size()), 0, 0, 0, 0) != UNZ_OK) {
            return false;
        }
        out->name.assign(&name[0], info.size_filename);
    }
    out->versionMadeBy = info.version;
    out->flags = info.flag;
    out->method = info.compression_method;
    out->externalAttributes = info.external_fa;
    out->compressedSize = info.compressed_size;
    out->uncompressedSize = info.uncompressed_size;
    return true;
}

bool ZipArchive::openEntry()
{
    if (!m_file) {
        return false;
    }
    closeEntry();
    if (unzOpenCurrentFile(handle(m_file)) != UNZ_OK) {
        return false;
    }
    m_entryOpen = true;
    return true;
}

long ZipArchive::read(char *buffer, unsigned size)
{
    if (!m_file || !m_entryOpen) {
        return -1;
    }
    const int count = unzReadCurrentFile(handle(m_file), buffer, size);
    return count < 0 ? -1 : count;
}

bool ZipArchive::closeEntry()
{
    if (!m_file || !m_entryOpen) {
        return true;
    }
    m_entryOpen = false;
    return unzCloseCurrentFile(handle(m_file)) == UNZ_OK;
}

} // namespace core
} // namespace berryreader

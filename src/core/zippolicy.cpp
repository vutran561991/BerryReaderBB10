#include "zippolicy.h"

namespace berryreader {
namespace core {

namespace {

/** General purpose flag bits: 0 = traditional encryption, 6 = strong encryption. */
const unsigned long kFlagEncrypted = 0x0001;
const unsigned long kFlagStrongEncryption = 0x0040;

const unsigned long kMethodStored = 0;
const unsigned long kMethodDeflate = 8;

/** Host systems (high byte of "version made by") whose attributes hold a Unix mode. */
const unsigned long kHostUnix = 3;
const unsigned long kHostMacOsX = 19;

const unsigned long kUnixTypeMask = 0170000;
const unsigned long kUnixRegular = 0100000;
const unsigned long kUnixDirectory = 0040000;
const unsigned long kDosDirectory = 0x10;

const std::size_t kMaxLogNameBytes = 80;

bool isForbiddenNameByte(unsigned char c)
{
    if (c < 0x20 || c == 0x7f) {
        return true;
    }
    switch (c) {
    case '\\': case '"': case '*': case ':': case '<': case '>': case '?': case '|':
        return true;
    default:
        return false;
    }
}

/**
 * True for well-formed UTF-8: no overlong forms, no UTF-16 surrogates, nothing above
 * U+10FFFF. Names that are not UTF-8 (old code pages) could map two entries onto one
 * output file, so they are refused instead of being guessed.
 */
bool isValidUtf8(const std::string &text)
{
    std::size_t i = 0;
    const std::size_t size = text.size();
    while (i < size) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        if (lead < 0x80) {
            ++i;
            continue;
        }
        std::size_t length;
        unsigned long code;
        unsigned long minimum;
        if ((lead & 0xE0) == 0xC0) {
            length = 2; code = lead & 0x1F; minimum = 0x80;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3; code = lead & 0x0F; minimum = 0x800;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4; code = lead & 0x07; minimum = 0x10000;
        } else {
            return false;
        }
        if (i + length > size) {
            return false;
        }
        for (std::size_t k = 1; k < length; ++k) {
            const unsigned char next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0) != 0x80) {
                return false;
            }
            code = (code << 6) | (next & 0x3F);
        }
        if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            return false;
        }
        i += length;
    }
    return true;
}

/** Checks the components of a relative path (no leading or trailing '/'). */
bool hasSafeComponents(const std::string &path)
{
    std::string::size_type start = 0;
    for (;;) {
        const std::string::size_type slash = path.find('/', start);
        const std::string::size_type end = slash == std::string::npos ? path.size() : slash;
        const std::string component = path.substr(start, end - start);
        if (component.empty() || component == "." || component == ".." ||
            component.size() > kZipMaxComponentBytes) {
            return false;
        }
        if (slash == std::string::npos) {
            return true;
        }
        start = slash + 1;
    }
}

} // namespace

const char *zipErrorName(ZipError error)
{
    switch (error) {
    case kZipOk: return "ok";
    case kZipErrorOpen: return "open";
    case kZipErrorTooManyEntries: return "too_many_entries";
    case kZipErrorTotalTooLarge: return "total_too_large";
    case kZipErrorEntryTooLarge: return "entry_too_large";
    case kZipErrorRatio: return "ratio";
    case kZipErrorUnsafePath: return "unsafe_path";
    case kZipErrorDuplicate: return "duplicate";
    case kZipErrorSpecialFile: return "special_file";
    case kZipErrorEncrypted: return "encrypted";
    case kZipErrorUnsupportedMethod: return "unsupported_method";
    case kZipErrorCorrupt: return "corrupt";
    case kZipErrorDrm: return "drm";
    case kZipErrorWrite: return "write";
    case kZipErrorCancelled: return "cancelled";
    case kZipErrorThread: return "wrong_thread";
    }
    return "unknown";
}

ZipLimits::ZipLimits()
    : maxEntries(5000)
    , maxTotalBytes(200ULL * 1024 * 1024)
    , maxEntryBytes(20ULL * 1024 * 1024)
    , maxRatio(100)
    , ratioFloorBytes(64 * 1024)
{
}

ZipEntryHeader::ZipEntryHeader()
    : versionMadeBy(0)
    , flags(0)
    , method(0)
    , externalAttributes(0)
    , compressedSize(0)
    , uncompressedSize(0)
{
}

ZipError checkEntryName(const std::string &raw, std::string *path, bool *isDirectory)
{
    if (raw.empty() || raw.size() > kZipMaxNameBytes || raw[0] == '/') {
        return kZipErrorUnsafePath;
    }
    for (std::string::size_type i = 0; i < raw.size(); ++i) {
        if (isForbiddenNameByte(static_cast<unsigned char>(raw[i]))) {
            return kZipErrorUnsafePath;
        }
    }
    if (!isValidUtf8(raw)) {
        return kZipErrorUnsafePath;
    }
    const bool directory = raw[raw.size() - 1] == '/';
    const std::string relative = directory ? raw.substr(0, raw.size() - 1) : raw;
    if (relative.empty() || !hasSafeComponents(relative)) {
        return kZipErrorUnsafePath;
    }
    *path = relative;
    *isDirectory = directory;
    return kZipOk;
}

ZipError checkEntryType(unsigned long versionMadeBy, unsigned long externalAttributes,
                        bool *isDirectory)
{
    const unsigned long host = (versionMadeBy >> 8) & 0xFF;
    if (host == kHostUnix || host == kHostMacOsX) {
        const unsigned long type = ((externalAttributes >> 16) & 0xFFFF) & kUnixTypeMask;
        if (type == kUnixDirectory) {
            *isDirectory = true;
        } else if (type != 0 && type != kUnixRegular) {
            return kZipErrorSpecialFile;
        }
    }
    if (externalAttributes & kDosDirectory) {
        *isDirectory = true;
    }
    return kZipOk;
}

bool exceedsRatio(unsigned long long uncompressed, unsigned long long compressed,
                  const ZipLimits &limits)
{
    if (limits.maxRatio == 0 || uncompressed <= limits.ratioFloorBytes) {
        return false;
    }
    if (compressed == 0) {
        return true;
    }
    // Division instead of compressed * maxRatio, so a huge declared size cannot overflow.
    const unsigned long long allowed = uncompressed / limits.maxRatio;
    return allowed > compressed ||
           (allowed == compressed && uncompressed % limits.maxRatio != 0);
}

std::string foldAsciiCase(const std::string &text)
{
    std::string folded(text);
    for (std::string::size_type i = 0; i < folded.size(); ++i) {
        if (folded[i] >= 'A' && folded[i] <= 'Z') {
            folded[i] = static_cast<char>(folded[i] - 'A' + 'a');
        }
    }
    return folded;
}

std::string zipNameForLog(const std::string &raw)
{
    std::string out;
    for (std::string::size_type i = 0; i < raw.size() && out.size() < kMaxLogNameBytes; ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        out += (c >= 0x20 && c < 0x7f) ? static_cast<char>(c) : '?';
    }
    return out;
}

ZipScan::ZipScan(const ZipLimits &limits)
    : m_limits(limits)
    , m_entries(0)
    , m_total(0)
{
}

ZipError ZipScan::add(const ZipEntryHeader &header, std::string *path, bool *isDirectory)
{
    if (m_entries >= m_limits.maxEntries) {
        return kZipErrorTooManyEntries;
    }
    ++m_entries;
    std::string relative;
    bool directory = false;
    ZipError error = checkEntryName(header.name, &relative, &directory);
    if (error == kZipOk) {
        error = checkEntryType(header.versionMadeBy, header.externalAttributes, &directory);
    }
    if (error != kZipOk) {
        return error;
    }
    if (header.flags & (kFlagEncrypted | kFlagStrongEncryption)) {
        return kZipErrorEncrypted;
    }
    if (header.method != kMethodStored && header.method != kMethodDeflate) {
        return kZipErrorUnsupportedMethod;
    }
    if (directory && header.uncompressedSize != 0) {
        return kZipErrorCorrupt;
    }
    if (header.uncompressedSize > m_limits.maxEntryBytes) {
        return kZipErrorEntryTooLarge;
    }
    if (exceedsRatio(header.uncompressedSize, header.compressedSize, m_limits)) {
        return kZipErrorRatio;
    }
    if (header.uncompressedSize > m_limits.maxTotalBytes - m_total) {
        return kZipErrorTotalTooLarge;
    }
    error = addPath(relative, directory);
    if (error != kZipOk) {
        return error;
    }
    m_total += header.uncompressedSize;
    *path = relative;
    *isDirectory = directory;
    return kZipOk;
}

ZipError ZipScan::addPath(const std::string &path, bool isDirectory)
{
    const std::string folded = foldAsciiCase(path);
    if (m_files.count(folded) || (!isDirectory && m_directories.count(folded))) {
        return kZipErrorDuplicate;
    }
    // Every parent folder of the entry: none of them may be a file.
    std::string::size_type slash = folded.find('/');
    while (slash != std::string::npos) {
        const std::string parent = folded.substr(0, slash);
        if (m_files.count(parent)) {
            return kZipErrorDuplicate;
        }
        m_directories.insert(parent);
        slash = folded.find('/', slash + 1);
    }
    if (isDirectory) {
        m_directories.insert(folded);
    } else {
        m_files.insert(folded);
    }
    return kZipOk;
}

unsigned long ZipScan::entries() const
{
    return m_entries;
}

unsigned long long ZipScan::totalBytes() const
{
    return m_total;
}

ZipMeter::ZipMeter(const ZipLimits &limits)
    : m_limits(limits)
    , m_compressed(0)
    , m_declared(0)
    , m_entry(0)
    , m_total(0)
{
}

void ZipMeter::beginEntry(unsigned long long declaredCompressed,
                          unsigned long long declaredUncompressed)
{
    m_compressed = declaredCompressed;
    m_declared = declaredUncompressed;
    m_entry = 0;
}

ZipError ZipMeter::add(unsigned long long bytes)
{
    m_entry += bytes;
    m_total += bytes;
    if (m_entry > m_limits.maxEntryBytes) {
        return kZipErrorEntryTooLarge;
    }
    if (m_total > m_limits.maxTotalBytes) {
        return kZipErrorTotalTooLarge;
    }
    if (exceedsRatio(m_entry, m_compressed, m_limits)) {
        return kZipErrorRatio;
    }
    if (m_entry > m_declared) {
        return kZipErrorCorrupt;
    }
    return kZipOk;
}

ZipError ZipMeter::endEntry() const
{
    return m_entry == m_declared ? kZipOk : kZipErrorCorrupt;
}

unsigned long long ZipMeter::entryBytes() const
{
    return m_entry;
}

unsigned long long ZipMeter::totalBytes() const
{
    return m_total;
}

} // namespace core
} // namespace berryreader

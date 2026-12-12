#include "mobiunpack.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

#include "mobi.h"
#include "palmdb.h"

namespace berryreader {
namespace core {

namespace {

/**
 * libmobi's MOBI_NOTSET (UINT32_MAX). Spelled out because C++03 <stdint.h> only defines the
 * limit macros with __STDC_LIMIT_MACROS, which qcc's C++ build does not set.
 */
const std::size_t kMobiNotSet = 0xFFFFFFFFUL;

/** Closes the file on every exit path. */
class FileCloser
{
public:
    explicit FileCloser(std::FILE *file) : m_file(file) {}
    ~FileCloser()
    {
        if (m_file) {
            std::fclose(m_file);
        }
    }

private:
    FileCloser(const FileCloser &);
    FileCloser &operator=(const FileCloser &);

    std::FILE *m_file;
};

/** Frees the libmobi structures on every exit path. */
class MobiGuard
{
public:
    MobiGuard() : data(mobi_init()), rawml(0), text(0) {}
    ~MobiGuard()
    {
        std::free(text);
        if (rawml) {
            mobi_free_rawml(rawml);
        }
        if (data) {
            mobi_free(data);
        }
    }

    MOBIData *data;
    MOBIRawml *rawml;
    char *text;

private:
    MobiGuard(const MobiGuard &);
    MobiGuard &operator=(const MobiGuard &);
};

void fail(MobiUnpackResult *result, ParseError error, const std::string &detail)
{
    result->error = error;
    result->detail = detail;
}

/** Reads exactly `size` bytes at `offset`; false on a short read. */
bool readAt(std::FILE *file, unsigned long offset, unsigned char *buffer, std::size_t size)
{
    if (std::fseek(file, static_cast<long>(offset), SEEK_SET) != 0) {
        return false;
    }
    return std::fread(buffer, 1, size, file) == size;
}

std::string describeMobi(const char *stage, MOBI_RET ret)
{
    std::string text(stage);
    text += ": libmobi error ";
    const char digits[] = "0123456789";
    unsigned long value = static_cast<unsigned long>(ret);
    std::string number;
    do {
        number.insert(number.begin(), digits[value % 10]);
        value /= 10;
    } while (value != 0);
    return text + number;
}

/** "part" + 5 digits + "." + extension, the names libmobi's OPF uses (`%05zu`). */
std::string partName(const char *prefix, std::size_t uid, const char *extension)
{
    std::string digits;
    do {
        digits.insert(digits.begin(), static_cast<char>('0' + uid % 10));
        uid /= 10;
    } while (uid != 0);
    while (digits.size() < 5) {
        digits.insert(digits.begin(), '0');
    }
    return std::string(prefix) + digits + "." + extension;
}

/** Resources worth a file: images the content builder can use, and the rebuilt OPF and NCX. */
bool isKeptResource(MOBIFiletype type)
{
    return type == T_JPG || type == T_GIF || type == T_PNG || type == T_BMP || type == T_OPF ||
           type == T_NCX;
}

/** Gives one part to the sink, within kMaxMobiFiles; false (with `result` set) on failure. */
bool emit(MobiSink *sink, const std::string &name, const MOBIPart *part, MobiUnpackResult *result)
{
    if (sink->cancelled()) {
        fail(result, kParseErrorCancelled, "cancelled");
        return false;
    }
    if (result->files >= kMaxMobiFiles) {
        fail(result, kParseErrorTooLarge, "the book has more parts than the limit");
        return false;
    }
    if (!sink->writeFile(name, part->data, part->size)) {
        fail(result, kParseErrorUnpack, "cannot store " + name);
        return false;
    }
    ++result->files;
    result->bytes += static_cast<long long>(part->size);
    return true;
}

/** MOBI 6 and KF8: the rebuilt parts under the names the rebuilt OPF refers to. */
bool emitRawml(const MOBIRawml *rawml, MobiSink *sink, MobiUnpackResult *result)
{
    for (const MOBIPart *part = rawml->markup; part; part = part->next) {
        if (part->type != T_HTML) {
            ++result->skipped;
            continue;
        }
        if (!emit(sink, partName("part", part->uid, "html"), part, result)) {
            return false;
        }
    }
    // The first flow is the raw HTML the markup parts were cut from: the OPF does not list it.
    for (const MOBIPart *part = rawml->flow ? rawml->flow->next : 0; part; part = part->next) {
        if (part->type != T_CSS) {
            ++result->skipped;
            continue;
        }
        if (!emit(sink, partName("flow", part->uid, "css"), part, result)) {
            return false;
        }
    }
    for (const MOBIPart *part = rawml->resources; part; part = part->next) {
        if (!isKeptResource(part->type)) {
            ++result->skipped;
            continue;
        }
        const std::string name = partName("resource", part->uid,
                                          mobi_get_filemeta_by_type(part->type).extension);
        if (!emit(sink, name, part, result)) {
            return false;
        }
        if (part->type == T_OPF && result->packageFile.empty()) {
            result->packageFile = name;
        }
    }
    if (result->packageFile.empty()) {
        fail(result, kParseErrorInvalid, "libmobi rebuilt no package document");
        return false;
    }
    return true;
}

/** Steps before libmobi: size cap, header and record list, the DRM flag of record 0. */
bool precheck(std::FILE *file, PalmDatabase *db, MobiUnpackResult *result)
{
    if (std::fseek(file, 0, SEEK_END) != 0) {
        fail(result, kParseErrorInvalid, "cannot read the file size");
        return false;
    }
    const long fileSize = std::ftell(file);
    if (fileSize < 0) {
        fail(result, kParseErrorInvalid, "cannot read the file size");
        return false;
    }
    std::vector<unsigned char> head(kPalmHeaderBytes);
    if (static_cast<long long>(fileSize) > kMaxMobiFileBytes) {
        fail(result, kParseErrorTooLarge, "the file is larger than the MOBI limit");
        return false;
    }
    if (fileSize < static_cast<long>(kPalmHeaderBytes) || !readAt(file, 0, &head[0], head.size())) {
        fail(result, kParseErrorInvalid, "shorter than a Palm database header");
        return false;
    }
    const std::size_t listBytes = palmListBytes(&head[0], head.size());
    if (static_cast<long>(listBytes) <= fileSize) {
        head.resize(listBytes);
        if (!readAt(file, 0, &head[0], head.size())) {
            fail(result, kParseErrorInvalid, "cannot read the record list");
            return false;
        }
    }
    std::string detail;
    ParseError error = checkPalmDatabase(&head[0], head.size(), fileSize, db, &detail);
    if (error != kParseOk) {
        fail(result, error, detail);
        return false;
    }
    result->databaseName = db->name;
    unsigned char record0[kRecord0HeaderBytes];
    const std::size_t got = db->record0Size < kRecord0HeaderBytes ? 0 : kRecord0HeaderBytes;
    if (got != 0 && !readAt(file, db->record0Offset, record0, got)) {
        fail(result, kParseErrorInvalid, "cannot read record 0");
        return false;
    }
    error = checkRecord0(record0, got, *db, &detail);
    if (error != kParseOk) {
        fail(result, error, detail);
        return false;
    }
    return true;
}

} // namespace

ParseError parseErrorForMobi(int status)
{
    switch (status) {
    case MOBI_SUCCESS:
        return kParseOk;
    case MOBI_FILE_ENCRYPTED:
    case MOBI_DRM_PIDINV:
    case MOBI_DRM_KEYNOTFOUND:
    case MOBI_DRM_UNSUPPORTED:
    case MOBI_DRM_EXPIRED:
        return kParseErrorDrm;
    case MOBI_MALLOC_FAILED:
        return kParseErrorTooLarge;
    default:
        break;
    }
    return kParseErrorInvalid;
}

const char *mobiFlavourName(MobiFlavour flavour)
{
    switch (flavour) {
    case kMobiFlavourMobi6: return "mobi6";
    case kMobiFlavourKf8: return "kf8";
    case kMobiFlavourPalmDoc: return "palmdoc";
    }
    return "unknown";
}

MobiUnpackResult unpackMobi(const std::string &path, MobiSink *sink)
{
    MobiUnpackResult result;
    std::FILE *file = std::fopen(path.c_str(), "rb");
    if (!file) {
        fail(&result, kParseErrorInvalid, "cannot open the book file");
        return result;
    }
    const FileCloser closer(file);
    PalmDatabase db;
    if (!precheck(file, &db, &result)) {
        return result;
    }
    if (sink->cancelled()) {
        fail(&result, kParseErrorCancelled, "cancelled");
        return result;
    }

    // The same open file as the checks above: what libmobi reads is what was checked.
    MobiGuard mobi;
    if (!mobi.data) {
        fail(&result, kParseErrorTooLarge, "mobi_init failed");
        return result;
    }
    std::rewind(file);
    MOBI_RET ret = mobi_load_file(mobi.data, file);
    if (ret != MOBI_SUCCESS) {
        fail(&result, parseErrorForMobi(ret), describeMobi("load", ret));
        return result;
    }
    // Both halves of a hybrid file: the KF8 one is used, but either one encrypted means DRM.
    if (mobi_is_encrypted(mobi.data) || (mobi.data->next && mobi_is_encrypted(mobi.data->next))) {
        fail(&result, kParseErrorDrm, "the text is encrypted (DRM)");
        return result;
    }
    if (mobi_is_replica(mobi.data)) {
        fail(&result, kParseErrorInvalid, "Print Replica (a PDF inside) is not supported");
        return result;
    }
    const std::size_t maxText = mobi_get_text_maxsize(mobi.data);
    if (maxText == kMobiNotSet) {
        fail(&result, kParseErrorInvalid, "the text size in the header is not usable");
        return result;
    }
    if (static_cast<long long>(maxText) > kMaxMobiTextBytes) {
        fail(&result, kParseErrorTooLarge, "the text is larger than the MOBI limit");
        return result;
    }
    if (sink->cancelled()) {
        fail(&result, kParseErrorCancelled, "cancelled");
        return result;
    }

    if (db.kind == kPalmTextRead) {
        result.flavour = kMobiFlavourPalmDoc;
        mobi.text = static_cast<char *>(std::malloc(maxText + 1));
        if (!mobi.text) {
            fail(&result, kParseErrorTooLarge, "no memory for the text");
            return result;
        }
        std::size_t length = maxText;
        ret = mobi_get_rawml(mobi.data, mobi.text, &length);
        if (ret != MOBI_SUCCESS) {
            fail(&result, parseErrorForMobi(ret), describeMobi("text", ret));
            return result;
        }
        MOBIPart text;
        text.uid = 0;
        text.type = T_UNKNOWN;
        text.size = length;
        text.data = reinterpret_cast<unsigned char *>(mobi.text);
        text.next = 0;
        if (emit(sink, "text.txt", &text, &result)) {
            result.textFile = "text.txt";
        }
        return result;
    }

    result.flavour = mobi_is_kf8(mobi.data) ? kMobiFlavourKf8 : kMobiFlavourMobi6;
    result.hybrid = mobi_is_hybrid(mobi.data);
    mobi.rawml = mobi_init_rawml(mobi.data);
    if (!mobi.rawml) {
        fail(&result, kParseErrorTooLarge, "mobi_init_rawml failed");
        return result;
    }
    ret = mobi_parse_rawml_opt(mobi.rawml, mobi.data, true, false, true);
    if (ret != MOBI_SUCCESS) {
        fail(&result, parseErrorForMobi(ret), describeMobi("parse", ret));
        return result;
    }
    emitRawml(mobi.rawml, sink, &result);
    return result;
}

} // namespace core
} // namespace berryreader

#include "bbifmanifest.h"

#include <sstream>

#include "bbifformat.h"
#include "jsonvalue.h"

namespace berryreader {
namespace core {

namespace {

std::string jsonEscape(const std::string &text)
{
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(text.size() + 2);
    out += '"';
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20U) {
                out += "\\u00";
                out += kHex[(c >> 4) & 0x0FU];
                out += kHex[c & 0x0FU];
            } else {
                out += static_cast<char>(c);
            }
            break;
        }
    }
    out += '"';
    return out;
}

bool readUnsigned(const JsonValue &obj, const char *key, unsigned long *out)
{
    const JsonValue *m = obj.member(key);
    long long v = 0;
    if (m == 0 || !m->toInteger(&v) || v < 0) {
        return false;
    }
    *out = static_cast<unsigned long>(v);
    return true;
}

bool readInt(const JsonValue &obj, const char *key, int *out)
{
    const JsonValue *m = obj.member(key);
    long long v = 0;
    if (m == 0 || !m->toInteger(&v)) {
        return false;
    }
    *out = static_cast<int>(v);
    return true;
}

JsonLimits manifestLimits()
{
    JsonLimits limits;
    limits.maxBytes = 4 * 1024 * 1024;
    limits.maxDepth = 16;
    limits.maxValues = 200000;
    return limits;
}

} // namespace

BbifChapterEntry::BbifChapterEntry()
    : index(0), firstBlock(0), blockCount(0), codepoints(0)
{
}

BbifResourceEntry::BbifResourceEntry()
    : id(0), width(0), height(0)
{
}

BbifManifest::BbifManifest()
    : formatVersion(kBbifVersion)
    , offsetUnit(kOffsetUnitCodepoint)
    , chunkTargetBytes(kMaxBbifChunkTextBytes)
    , chapterCount(0)
    , blockCount(0)
{
}

BbifTocEntry::BbifTocEntry()
    : level(0), chapterIndex(0), blockId(0), codepointOffset(0)
{
}

std::string serializeBbifManifest(const BbifManifest &m)
{
    std::ostringstream out;
    out << "{\n"
        << "  \"formatVersion\": " << m.formatVersion << ",\n"
        << "  \"generation\": " << jsonEscape(m.generation) << ",\n"
        << "  \"sourceSha256\": " << jsonEscape(m.sourceSha256) << ",\n"
        << "  \"offsetUnit\": " << jsonEscape(m.offsetUnit) << ",\n"
        << "  \"chunkTargetBytes\": " << m.chunkTargetBytes << ",\n"
        << "  \"chapterCount\": " << m.chapterCount << ",\n"
        << "  \"blockCount\": " << m.blockCount << ",\n"
        << "  \"chapters\": [";
    for (std::size_t i = 0; i < m.chapters.size(); ++i) {
        const BbifChapterEntry &c = m.chapters[i];
        out << (i == 0 ? "\n" : ",\n")
            << "    {\"index\": " << c.index
            << ", \"href\": " << jsonEscape(c.href)
            << ", \"title\": " << jsonEscape(c.title)
            << ", \"firstBlock\": " << c.firstBlock
            << ", \"blockCount\": " << c.blockCount
            << ", \"codepoints\": " << c.codepoints
            << ", \"contentHash\": " << jsonEscape(c.contentHash) << "}";
    }
    out << (m.chapters.empty() ? "],\n" : "\n  ],\n")
        << "  \"resources\": [";
    for (std::size_t i = 0; i < m.resources.size(); ++i) {
        const BbifResourceEntry &r = m.resources[i];
        out << (i == 0 ? "\n" : ",\n")
            << "    {\"id\": " << r.id
            << ", \"path\": " << jsonEscape(r.path)
            << ", \"mime\": " << jsonEscape(r.mimeType)
            << ", \"width\": " << r.width
            << ", \"height\": " << r.height << "}";
    }
    out << (m.resources.empty() ? "],\n" : "\n  ],\n")
        << "  \"warnings\": [";
    for (std::size_t i = 0; i < m.warnings.size(); ++i) {
        out << (i == 0 ? "\n" : ",\n") << "    " << jsonEscape(m.warnings[i]);
    }
    out << (m.warnings.empty() ? "]\n}\n" : "\n  ]\n}\n");
    return out.str();
}

bool parseBbifManifest(const std::string &json, BbifManifest *out)
{
    if (out == 0) {
        return false;
    }
    JsonValue root;
    if (parseJson(json, manifestLimits(), &root) != kJsonOk || !root.isObject()) {
        return false;
    }
    unsigned long version = 0;
    if (!readUnsigned(root, "formatVersion", &version) || version != kBbifVersion) {
        return false;
    }
    BbifManifest m;
    m.formatVersion = static_cast<unsigned int>(version);
    m.generation = root.stringMember("generation");
    m.sourceSha256 = root.stringMember("sourceSha256");
    m.offsetUnit = root.stringMember("offsetUnit");
    if (m.generation.empty() || m.offsetUnit != kOffsetUnitCodepoint) {
        return false;
    }
    if (!readUnsigned(root, "chunkTargetBytes", &m.chunkTargetBytes) ||
        !readUnsigned(root, "chapterCount", &m.chapterCount) ||
        !readUnsigned(root, "blockCount", &m.blockCount)) {
        return false;
    }
    if (m.chapterCount > kMaxBbifChapters || m.blockCount > kMaxBlocksPerBook) {
        return false;
    }

    const JsonValue *chapters = root.member("chapters");
    if (chapters == 0 || !chapters->isArray() || chapters->size() > kMaxBbifChapters) {
        return false;
    }
    m.chapters.resize(chapters->size());
    for (std::size_t i = 0; i < chapters->size(); ++i) {
        const JsonValue &item = chapters->at(i);
        if (!item.isObject()) {
            return false;
        }
        BbifChapterEntry &c = m.chapters[i];
        if (!readUnsigned(item, "index", &c.index) ||
            !readUnsigned(item, "firstBlock", &c.firstBlock) ||
            !readUnsigned(item, "blockCount", &c.blockCount) ||
            !readUnsigned(item, "codepoints", &c.codepoints)) {
            return false;
        }
        c.href = item.stringMember("href");
        c.title = item.stringMember("title");
        c.contentHash = item.stringMember("contentHash");
    }

    const JsonValue *resources = root.member("resources");
    if (resources != 0) {
        if (!resources->isArray() || resources->size() > kMaxBbifResources) {
            return false;
        }
        m.resources.resize(resources->size());
        for (std::size_t i = 0; i < resources->size(); ++i) {
            const JsonValue &item = resources->at(i);
            if (!item.isObject()) {
                return false;
            }
            BbifResourceEntry &r = m.resources[i];
            if (!readUnsigned(item, "id", &r.id) ||
                !readInt(item, "width", &r.width) ||
                !readInt(item, "height", &r.height)) {
                return false;
            }
            r.path = item.stringMember("path");
            r.mimeType = item.stringMember("mime");
        }
    }

    const JsonValue *warnings = root.member("warnings");
    if (warnings != 0) {
        if (!warnings->isArray()) {
            return false;
        }
        for (std::size_t i = 0; i < warnings->size(); ++i) {
            if (warnings->at(i).isString()) {
                m.warnings.push_back(warnings->at(i).text());
            }
        }
    }
    *out = m;
    return true;
}

std::string serializeBbifToc(const std::vector<BbifTocEntry> &toc)
{
    std::ostringstream out;
    out << "[";
    for (std::size_t i = 0; i < toc.size(); ++i) {
        const BbifTocEntry &t = toc[i];
        out << (i == 0 ? "\n" : ",\n")
            << "  {\"level\": " << t.level
            << ", \"title\": " << jsonEscape(t.title)
            << ", \"href\": " << jsonEscape(t.href)
            << ", \"fragment\": " << jsonEscape(t.fragment)
            << ", \"chapterIndex\": " << t.chapterIndex
            << ", \"blockId\": " << t.blockId
            << ", \"codepointOffset\": " << t.codepointOffset << "}";
    }
    out << (toc.empty() ? "]\n" : "\n]\n");
    return out.str();
}

bool parseBbifToc(const std::string &json, std::vector<BbifTocEntry> *out)
{
    if (out == 0) {
        return false;
    }
    JsonValue root;
    if (parseJson(json, manifestLimits(), &root) != kJsonOk || !root.isArray()) {
        return false;
    }
    if (root.size() > kMaxBlocksPerBook) {
        return false;
    }
    std::vector<BbifTocEntry> entries(root.size());
    for (std::size_t i = 0; i < root.size(); ++i) {
        const JsonValue &item = root.at(i);
        if (!item.isObject()) {
            return false;
        }
        BbifTocEntry &t = entries[i];
        if (!readInt(item, "level", &t.level) ||
            !readUnsigned(item, "chapterIndex", &t.chapterIndex) ||
            !readUnsigned(item, "blockId", &t.blockId) ||
            !readUnsigned(item, "codepointOffset", &t.codepointOffset)) {
            return false;
        }
        t.title = item.stringMember("title");
        t.href = item.stringMember("href");
        t.fragment = item.stringMember("fragment");
    }
    *out = entries;
    return true;
}

} // namespace core
} // namespace berryreader

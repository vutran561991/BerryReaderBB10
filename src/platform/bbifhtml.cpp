#include "bbifhtml.h"
#include "bbifhtmlstate.h"

#include "core/anchor.h"

using namespace berryreader::core;

namespace {

class DocGuard
{
public:
    explicit DocGuard(htmlDocPtr doc) : m_doc(doc) {}
    ~DocGuard() { if (m_doc != 0) xmlFreeDoc(m_doc); }
    htmlDocPtr get() const { return m_doc; }

private:
    DocGuard(const DocGuard &);
    DocGuard &operator=(const DocGuard &);
    htmlDocPtr m_doc;
};

} // namespace

BbifHtmlChapterStats BbifHtmlWalker::convertChapter(
    const char *data, std::size_t size, const std::string &chapterPath,
    unsigned long chapterIndex, BbifResourceWriter *resources, BbifWriter *writer,
    std::vector<BbifWrittenAnchor> *anchors, std::vector<std::string> *warnings,
    const LinkTargets *targets)
{
    BbifHtmlChapterStats stats;
    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(data);
    const char *encoding = "UTF-8";
    std::size_t skip = 0;
    if (size >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        skip = 3;
    } else if (size >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
        encoding = "UTF-16LE";
        skip = 2;
    } else if (size >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
        encoding = "UTF-16BE";
        skip = 2;
    }
    if (size <= skip) {
        stats.ok = true;
        return stats;
    }
    if (size - skip > static_cast<std::size_t>(0x7fffffff)) {
        stats.detail = "chapter too large";
        return stats;
    }
    const int options = HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING |
                        HTML_PARSE_NONET | HTML_PARSE_NODEFDTD | HTML_PARSE_IGNORE_ENC;
    const DocGuard doc(htmlReadMemory(data + skip, static_cast<int>(size - skip), 0, encoding, options));
    if (doc.get() == 0) {
        stats.detail = "HTML parser failed";
        return stats;
    }
    BbifHtmlWalkerState state(chapterPath, chapterIndex, resources, writer, anchors, warnings, targets);
    state.walk(doc.get(), xmlDocGetRootElement(doc.get()), 0);
    state.finish();
    stats.writeFailed = state.writeFailed() || (resources != 0 && resources->writeFailed());
    stats.ok = !stats.writeFailed;
    stats.blocksWritten = state.blocksWritten();
    stats.tablesDegraded = state.tablesDegraded();
    stats.contentHash = contentVersionOf(state.chapterTextSample());
    return stats;
}

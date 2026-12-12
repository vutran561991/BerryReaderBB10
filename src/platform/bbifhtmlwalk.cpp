#include "bbifhtmlstate.h"

#include "core/epubpackage.h"
#include "core/sanitizepolicy.h"
#include "core/textshaping.h"

using namespace berryreader::core;

namespace {

const int kMaxWalkDepth = 300;
const std::size_t kMaxWarningsPerChapter = 8;

std::string lowerAscii(const char *s)
{
    std::string out(s ? s : "");
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] >= 'A' && out[i] <= 'Z') {
            out[i] = static_cast<char>(out[i] - 'A' + 'a');
        }
    }
    return out;
}

std::string attrVal(xmlDocPtr doc, xmlNodePtr node, const char *name)
{
    for (xmlAttrPtr a = node->properties; a != 0; a = a->next) {
        if (a->name != 0 && lowerAscii(reinterpret_cast<const char *>(a->name)) == name) {
            xmlChar *raw = xmlNodeListGetString(doc, a->children, 1);
            if (raw == 0) {
                return std::string();
            }
            const std::string v(reinterpret_cast<const char *>(raw));
            xmlFree(raw);
            return v;
        }
    }
    return std::string();
}

bool isDroppedElement(const std::string &tag)
{
    return tag == "script" || tag == "style" || tag == "iframe" || tag == "object" ||
           tag == "embed" || tag == "applet" || tag == "form" || tag == "input" ||
           tag == "button" || tag == "select" || tag == "textarea" || tag == "svg" ||
           tag == "math" || tag == "audio" || tag == "video" || tag == "canvas" ||
           tag == "head" || tag == "meta" || tag == "link" || tag == "base" || tag == "title";
}

bool isBlockElement(const std::string &tag, BbifBlockType *outType)
{
    if (tag == "p" || tag == "div" || tag == "section" || tag == "article" ||
        tag == "aside" || tag == "figcaption" || tag == "tr") {
        *outType = kBbifBlockParagraph;
        return true;
    }
    if (tag == "h1") { *outType = kBbifBlockHeading1; return true; }
    if (tag == "h2") { *outType = kBbifBlockHeading2; return true; }
    if (tag == "h3") { *outType = kBbifBlockHeading3; return true; }
    if (tag == "h4") { *outType = kBbifBlockHeading4; return true; }
    if (tag == "h5") { *outType = kBbifBlockHeading5; return true; }
    if (tag == "h6") { *outType = kBbifBlockHeading6; return true; }
    if (tag == "blockquote") { *outType = kBbifBlockQuote; return true; }
    if (tag == "li") { *outType = kBbifBlockListItem; return true; }
    if (tag == "pre") { *outType = kBbifBlockPreformatted; return true; }
    return false;
}

std::string cleanAltText(const std::string &raw)
{
    std::string out;
    for (std::size_t i = 0; i < raw.size() && out.size() < 512; ++i) {
        const unsigned char c = static_cast<unsigned char>(raw[i]);
        out += (c < 0x20U || c == 0x7FU) ? ' ' : raw[i];
    }
    return out;
}

} // namespace

BbifHtmlWalkerState::BbifHtmlWalkerState(
    const std::string &chapterPath, unsigned long chapterIndex,
    BbifResourceWriter *resources, BbifWriter *writer,
    std::vector<BbifWrittenAnchor> *anchors, std::vector<std::string> *warnings,
    const LinkTargets *targets)
    : m_chapterPath(chapterPath)
    , m_chapterIndex(chapterIndex)
    , m_resources(resources)
    , m_writer(writer)
    , m_anchors(anchors)
    , m_warnings(warnings)
    , m_targets(targets)
    , m_blocksWritten(0)
    , m_tablesDegraded(0)
    , m_writeFailed(false)
    , m_warnedTable(false)
    , m_warnedFootnote(false)
    , m_inBlock(false)
    , m_inPre(false)
    , m_inTableCell(false)
    , m_currentType(kBbifBlockParagraph)
    , m_currentFlags(0)
{
}

void BbifHtmlWalkerState::walk(xmlDocPtr doc, xmlNodePtr first, int depth)
{
    for (xmlNodePtr node = first; node != 0 && !m_writeFailed; node = node->next) {
        if (node->type == XML_TEXT_NODE || node->type == XML_CDATA_SECTION_NODE) {
            if (node->content != 0) {
                appendText(reinterpret_cast<const char *>(node->content));
            }
            continue;
        }
        if (node->type != XML_ELEMENT_NODE || node->name == 0) {
            continue;
        }
        const std::string tag = lowerAscii(reinterpret_cast<const char *>(node->name));
        if (isDroppedElement(tag)) {
            continue;
        }
        if (tag == "html" || tag == "body") {
            if (depth < kMaxWalkDepth) {
                walk(doc, node->children, depth + 1);
            }
            continue;
        }
        handleElement(doc, node, tag, depth);
    }
}

void BbifHtmlWalkerState::finish()
{
    flushBlock();
}

void BbifHtmlWalkerState::handleElement(xmlDocPtr doc, xmlNodePtr node, const std::string &tag,
                                        int depth)
{
    const std::string idAttr = attrVal(doc, node, "id");
    const std::string nameAttr = (tag == "a") ? attrVal(doc, node, "name") : std::string();
    const std::string anchorId = isSafeIdentifier(idAttr)
        ? idAttr
        : (isSafeIdentifier(nameAttr) ? nameAttr : std::string());

    if (tag == "table") {
        flushBlock();
        ++m_tablesDegraded;
        if (!m_warnedTable && m_warnings != 0 && m_warnings->size() < kMaxWarningsPerChapter) {
            m_warnings->push_back("table degraded to plain blocks in " + m_chapterPath);
            m_warnedTable = true;
        }
        BbifBlockData notice;
        notice.type = kBbifBlockTableFallbackNotice;
        notice.flags = kBlockDegraded;
        notice.text = "[Table]";
        if (!anchorId.empty()) {
            notice.anchors.push_back(BbifBlockAnchor(anchorId, 0));
        }
        emitBlock(notice);
        if (depth < kMaxWalkDepth) {
            walk(doc, node->children, depth + 1);
        }
        flushBlock();
        return;
    }
    if (tag == "aside" || attrVal(doc, node, "type").find("footnote") != std::string::npos ||
        attrVal(doc, node, "epub:type").find("footnote") != std::string::npos) {
        if (!m_warnedFootnote && m_warnings != 0 && m_warnings->size() < kMaxWarningsPerChapter) {
            m_warnings->push_back("footnote/aside rendered inline in " + m_chapterPath);
            m_warnedFootnote = true;
        }
    }
    if (tag == "hr") {
        flushBlock();
        BbifBlockData hr;
        hr.type = kBbifBlockHorizontalRule;
        if (!anchorId.empty()) {
            hr.anchors.push_back(BbifBlockAnchor(anchorId, 0));
        }
        emitBlock(hr);
        return;
    }
    if (tag == "br") {
        appendText(m_inPre ? "\n" : " ");
        return;
    }
    if (tag == "img") {
        const std::string src = attrVal(doc, node, "src");
        std::string resolved;
        if (m_resources != 0 && resolveHref(m_chapterPath, src, &resolved, 0)) {
            const unsigned long resId = m_resources->storeImage(resolved);
            if (resId != kBbifNoResource) {
                flushBlock();
                BbifBlockData img;
                img.type = kBbifBlockImage;
                img.resourceId = resId;
                img.text = cleanAltText(attrVal(doc, node, "alt"));
                if (!anchorId.empty()) {
                    img.anchors.push_back(BbifBlockAnchor(anchorId, 0));
                }
                emitBlock(img);
            }
        }
        return;
    }

    BbifBlockType blkType = kBbifBlockParagraph;
    if (isBlockElement(tag, &blkType)) {
        flushBlock();
        m_inBlock = true;
        m_currentType = blkType;
        m_currentFlags = (tag == "tr") ? kBlockDegraded : 0;
        m_inPre = (tag == "pre");
        if (!anchorId.empty()) {
            recordAnchor(anchorId);
        }
        if (depth < kMaxWalkDepth) {
            walk(doc, node->children, depth + 1);
        }
        flushBlock();
        m_inPre = false;
        return;
    }

    if (tag == "td" || tag == "th") {
        if (m_inTableCell && !m_currentText.empty()) {
            appendText(" | ");
        }
        m_inTableCell = true;
        if (!anchorId.empty()) {
            recordAnchor(anchorId);
        }
        if (depth < kMaxWalkDepth) {
            walk(doc, node->children, depth + 1);
        }
        return;
    }

    if (!anchorId.empty()) {
        recordAnchor(anchorId);
    }
    const std::size_t runStart = m_currentText.size();
    const unsigned int inlineFlags = inlineFlagsFor(tag);
    if (depth < kMaxWalkDepth) {
        walk(doc, node->children, depth + 1);
    }
    if (inlineFlags != 0 && m_currentText.size() > runStart) {
        BbifInlineRun run;
        run.byteOffset = static_cast<unsigned long>(runStart);
        run.byteLength = static_cast<unsigned long>(m_currentText.size() - runStart);
        run.flags = (tag == "code" || tag == "tt" || tag == "a" ||
                     tag == "sup" || tag == "sub") ? inlineFlags : 0U;
        run.styleId = styleIdForInline(tag);
        if (tag == "a") {
            resolveLinkTarget(attrVal(doc, node, "href"), &run);
            // Only a link that leads to a place in the book is drawn and tapped as one: a named
            // anchor and a link to the outside stay ordinary text.
            if (run.targetChapterIndex == kBbifNoChapter) {
                run.flags &= ~static_cast<unsigned int>(kInlineLink);
            }
        }
        m_currentRuns.push_back(run);
    }
}

unsigned int BbifHtmlWalkerState::inlineFlagsFor(const std::string &tag) const
{
    if (tag == "a") { return kInlineLink; }
    if (tag == "sup") { return kInlineSuperscript; }
    if (tag == "sub") { return kInlineSubscript; }
    if (tag == "code" || tag == "tt") { return kInlineCode; }
    if (tag == "b" || tag == "strong" || tag == "i" || tag == "em" ||
        tag == "u" || tag == "s" || tag == "del") {
        return 1U;
    }
    return 0U;
}

unsigned long BbifHtmlWalkerState::styleIdForInline(const std::string &tag)
{
    BbifStyleEntry style;
    if (tag == "b" || tag == "strong") { style.fontWeight = 1; }
    if (tag == "i" || tag == "em") { style.fontStyle = 1; }
    if (tag == "u") { style.textDecoration = 1; }
    if (tag == "s" || tag == "del") { style.textDecoration = 2; }
    return m_writer->addStyle(style);
}

void BbifHtmlWalkerState::resolveLinkTarget(const std::string &href, BbifInlineRun *run) const
{
    std::string path;
    std::string fragment;
    if (m_resources == 0 || !splitBookLink(m_chapterPath, href, &path, &fragment)) {
        return;
    }
    std::size_t chapter = m_chapterIndex;
    if (path != m_chapterPath && !m_resources->findChapter(path, &chapter)) {
        return;  // not a chapter of the reading order
    }
    setLinkTarget(static_cast<unsigned long>(chapter), fragment, m_targets, run);
}

void BbifHtmlWalkerState::recordAnchor(const std::string &id)
{
    if (!m_inBlock) {
        m_inBlock = true;
        m_currentType = kBbifBlockParagraph;
    }
    const unsigned long cp = static_cast<unsigned long>(codepointCount(m_currentText));
    m_currentAnchors.push_back(BbifBlockAnchor(id, cp));
}

void BbifHtmlWalkerState::appendText(const char *raw)
{
    if (raw == 0 || *raw == '\0') {
        return;
    }
    for (const char *p = raw; *p != '\0'; ++p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (m_inPre) {
            if (c >= 0x20U || c == '\n' || c == '\t') {
                m_currentText.push_back(*p);
            }
        } else if (c <= 0x20U || c == 0x7FU) {
            if (!m_currentText.empty() && m_currentText[m_currentText.size() - 1] != ' ') {
                m_currentText.push_back(' ');
            }
        } else {
            m_currentText.push_back(*p);
        }
    }
    if (!m_currentText.empty() && !m_inBlock) {
        m_inBlock = true;
        m_currentType = kBbifBlockParagraph;
    }
}

void BbifHtmlWalkerState::flushBlock()
{
    while (!m_inPre && !m_currentText.empty() &&
           m_currentText[m_currentText.size() - 1] == ' ') {
        m_currentText.erase(m_currentText.size() - 1);
    }
    if (!m_currentText.empty() || !m_currentAnchors.empty()) {
        BbifBlockData blk;
        blk.type = m_currentType;
        blk.flags = m_currentFlags;
        blk.text = m_currentText;
        for (std::size_t i = 0; i < m_currentRuns.size(); ++i) {
            if (m_currentRuns[i].byteOffset < blk.text.size()) {
                const std::size_t avail = blk.text.size() - m_currentRuns[i].byteOffset;
                if (m_currentRuns[i].byteLength > avail) {
                    m_currentRuns[i].byteLength = static_cast<unsigned long>(avail);
                }
                if (m_currentRuns[i].byteLength > 0) {
                    blk.inlineRuns.push_back(m_currentRuns[i]);
                }
            }
        }
        blk.anchors = m_currentAnchors;
        emitBlock(blk);
    }
    m_inBlock = false;
    m_inTableCell = false;
    m_currentType = kBbifBlockParagraph;
    m_currentFlags = 0;
    m_currentText.clear();
    m_currentRuns.clear();
    m_currentAnchors.clear();
}

void BbifHtmlWalkerState::emitBlock(const BbifBlockData &blk)
{
    if (!m_writer->addBlock(blk, m_anchors)) {
        m_writeFailed = true;
        return;
    }
    if (m_chapterText.size() < 4096 && !blk.text.empty()) {
        m_chapterText += blk.text;
    }
    ++m_blocksWritten;
}

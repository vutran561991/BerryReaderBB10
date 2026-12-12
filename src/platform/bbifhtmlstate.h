#ifndef BERRYREADER_PLATFORM_BBIFHTMLSTATE_H
#define BERRYREADER_PLATFORM_BBIFHTMLSTATE_H

#include <libxml/HTMLparser.h>
#include <libxml/tree.h>

#include <string>
#include <vector>

#include "bbifresources.h"
#include "core/bbifformat.h"
#include "core/bbifwriter.h"
#include "core/linktargets.h"

/** Internal libxml2 tree-walk accumulator for BbifHtmlWalker. */
class BbifHtmlWalkerState
{
public:
    BbifHtmlWalkerState(const std::string &chapterPath, unsigned long chapterIndex,
                        BbifResourceWriter *resources, berryreader::core::BbifWriter *writer,
                        std::vector<berryreader::core::BbifWrittenAnchor> *anchors,
                        std::vector<std::string> *warnings,
                        const berryreader::core::LinkTargets *targets);

    void walk(xmlDocPtr doc, xmlNodePtr first, int depth);
    void finish();

    unsigned long blocksWritten() const { return m_blocksWritten; }
    int tablesDegraded() const { return m_tablesDegraded; }
    bool writeFailed() const { return m_writeFailed; }
    const std::string &chapterTextSample() const { return m_chapterText; }

private:
    void handleElement(xmlDocPtr doc, xmlNodePtr node, const std::string &tag, int depth);
    unsigned int inlineFlagsFor(const std::string &tag) const;
    unsigned long styleIdForInline(const std::string &tag);
    void resolveLinkTarget(const std::string &href, berryreader::core::BbifInlineRun *run) const;
    void recordAnchor(const std::string &id);
    void appendText(const char *raw);
    void flushBlock();
    void emitBlock(const berryreader::core::BbifBlockData &blk);

    std::string m_chapterPath;
    unsigned long m_chapterIndex;
    BbifResourceWriter *m_resources;
    berryreader::core::BbifWriter *m_writer;
    std::vector<berryreader::core::BbifWrittenAnchor> *m_anchors;
    std::vector<std::string> *m_warnings;
    const berryreader::core::LinkTargets *m_targets;
    unsigned long m_blocksWritten;
    int m_tablesDegraded;
    bool m_writeFailed;
    bool m_warnedTable;
    bool m_warnedFootnote;
    bool m_inBlock;
    bool m_inPre;
    bool m_inTableCell;
    berryreader::core::BbifBlockType m_currentType;
    unsigned int m_currentFlags;
    std::string m_currentText;
    std::vector<berryreader::core::BbifInlineRun> m_currentRuns;
    std::vector<berryreader::core::BbifBlockAnchor> m_currentAnchors;
    std::string m_chapterText;
};

#endif

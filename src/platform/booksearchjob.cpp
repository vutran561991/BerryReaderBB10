#include "booksearchjob.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QVariantMap>

#include <vector>

#include "bbifstore.h"
#include "core/bbifanchor.h"
#include "core/bookprogress.h"

namespace core = berryreader::core;

namespace {

/** Characters of context on each side of a match in the snippet. */
const std::size_t kSnippetRadius = 40;
/** Results per posted batch. */
const int kBatchSize = 10;

QString fromUtf8(const std::string &text)
{
    return QString::fromUtf8(text.data(), static_cast<int>(text.size()));
}

/** Streams the blocks of one chapter and turns matches into result maps. */
class ChapterScan : public core::IBbifSliceVisitor
{
public:
    ChapterScan(const core::FoldedText &query, const core::BookProgress &progress,
                IBookSearchSink *sink, int spine, const QString &title, QVariantList *batch,
                BookSearchSummary *summary)
        : m_query(query), m_progress(progress), m_sink(sink), m_spine(spine), m_title(title),
          m_batch(batch), m_summary(summary), m_stop(false)
    {
    }

    bool stopped() const { return m_stop; }

    bool onBlock(const core::BbifBlockSlice &slice)
    {
        if (m_sink->shouldStop()) {
            m_summary->cancelled = true;
            m_stop = true;
            return false;
        }
        const std::size_t room = static_cast<std::size_t>(core::kMaxSearchResults) -
                                 static_cast<std::size_t>(m_summary->count);
        // One more than the room left, so "more matches exist" is known.
        std::vector<core::TextMatch> found;
        core::findAll(slice.text, m_query, room + 1, &found);
        for (std::size_t i = 0; i < found.size(); ++i) {
            if (static_cast<std::size_t>(m_summary->count) >= core::kMaxSearchResults) {
                m_summary->truncated = true;
                m_stop = true;
                return false;
            }
            const core::Snippet snippet =
                core::makeSnippet(slice.text, found[i].start, found[i].length, kSnippetRadius);
            QVariantMap result;
            result.insert("spineIndex", m_spine);
            result.insert("chapterTitle", m_title);
            result.insert("blockId", static_cast<qulonglong>(slice.blockId));
            result.insert("codepointOffset", static_cast<qulonglong>(found[i].start));
            result.insert("snippetHtml", fromUtf8(core::snippetToHtml(snippet)));
            result.insert("bookPermille", m_progress.bookPermilleAt(
                m_spine, slice.cumCodepoints + static_cast<unsigned long>(found[i].start)));
            m_batch->append(result);
            ++m_summary->count;
            if (m_batch->size() >= kBatchSize) {
                m_sink->onResults(*m_batch);
                m_batch->clear();
            }
        }
        return true;
    }

private:
    const core::FoldedText &m_query;
    const core::BookProgress &m_progress;
    IBookSearchSink *m_sink;
    int m_spine;
    QString m_title;
    QVariantList *m_batch;
    BookSearchSummary *m_summary;
    bool m_stop;
};

} // namespace

BookSearchSummary runBookSearch(const StoragePaths &paths, const QString &bookId,
                                const QString &generation, const core::FoldedText &query,
                                IBookSearchSink *sink)
{
    BookSearchSummary summary;
    QElapsedTimer clock;
    clock.start();
    BbifStore store(paths);
    QString error;
    if (!store.open(bookId, generation, &error)) {
        summary.error = "store: " + error;
        summary.elapsedMs = static_cast<int>(clock.elapsed());
        return summary;
    }
    summary.ok = true;
    const std::vector<core::BbifChapterEntry> &chapters = store.manifest().chapters;
    std::vector<unsigned long> codepoints;
    for (std::size_t i = 0; i < chapters.size(); ++i) {
        codepoints.push_back(chapters[i].codepoints);
    }
    const core::BookProgress progress(codepoints);

    QVariantList batch;
    for (std::size_t chapter = 0; chapter < chapters.size(); ++chapter) {
        if (sink->shouldStop()) {
            summary.cancelled = true;
            break;
        }
        ChapterScan scan(query, progress, sink, static_cast<int>(chapter),
                         fromUtf8(chapters[chapter].title), &batch, &summary);
        const bool completed = store.visitChapterBlocks(chapter, &scan);
        if (!completed && !scan.stopped()) {
            // A damaged chunk: keep what was found and say it ended early.
            summary.ok = false;
            summary.error = "unreadable chapter";
            break;
        }
        if (!batch.isEmpty()) {
            sink->onResults(batch);
            batch.clear();
        }
        if (scan.stopped()) {
            break;
        }
    }
    if (!batch.isEmpty()) {
        sink->onResults(batch);
    }
    summary.elapsedMs = static_cast<int>(clock.elapsed());
    return summary;
}

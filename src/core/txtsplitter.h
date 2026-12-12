#ifndef BERRYREADER_CORE_TXTSPLITTER_H
#define BERRYREADER_CORE_TXTSPLITTER_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <cstddef>
#include <string>

namespace berryreader {
namespace core {

/** Size of one pseudo-chapter of a TXT book, measured on the text it holds [about 50 KB]. */
const std::size_t kTxtChapterTargetBytes = 50 * 1024;

/** A line longer than this is cut after a space ... */
const std::size_t kTxtParagraphSoftBytes = 8 * 1024;
/** ... or, without a space, at a character boundary here, so one paragraph stays bounded. */
const std::size_t kTxtParagraphHardBytes = 16 * 1024;

/** Largest TXT file imported [GUESS: 50 MB]. */
const long long kMaxTxtFileBytes = 50LL * 1024 * 1024;

/** Most pseudo-chapters of one book [GUESS]; 2,000 chapters of 50 KB are 100 MB of text. */
const std::size_t kMaxTxtChapters = 2000;

/** The stable chapter key of a TXT chapter ("part-0001" for the first, anchors use it). */
std::string txtChapterHref(std::size_t index);

/** Receives the finished chapters of a TxtSplitter. */
class TxtChapterSink
{
public:
    virtual ~TxtChapterSink() {}

    /**
     * Stores chapter `index` (zero-based).
     * @param fragment  sanitised markup of the chapter: `<p>` elements with escaped text
     * @param charCount text characters (code points) of the chapter
     * @return false to stop (the file could not be written, or the caller was cancelled)
     */
    virtual bool chapter(std::size_t index, const std::string &fragment, unsigned long charCount) = 0;
};

/** Why a TxtSplitter stopped. */
enum TxtSplitStatus {
    kSplitOk,
    kSplitSinkStopped,     ///< The sink returned false.
    kSplitTooManyChapters  ///< More than kMaxTxtChapters chapters.
};

/**
 * Turns decoded text (UTF-8, from TextDecoder) into the chapters of a TXT book,
 * streaming: it is fed in chunks of any size and holds one line and one chapter at a time.
 *
 * Rules:
 *  - a line ends at LF, CRLF or a lone CR; every non-empty line becomes one `<p>` (blank lines
 *    only separate paragraphs and are dropped) [GUESS: a hard-wrapped text shows one paragraph
 *    per line; joining wrapped lines needs a heuristic that was not asked for];
 *  - spaces and tabs at both ends of a line are dropped; control characters are removed and the
 *    text is escaped (`& < >`), so the output is markup-safe whatever the file contains;
 *  - a line over kTxtParagraphSoftBytes is cut after the next space, and over
 *    kTxtParagraphHardBytes at the next character boundary;
 *  - a chapter ends at the first paragraph boundary at or after kTxtChapterTargetBytes.
 * The output is the fragment form of the BBIF text adapter (the text that
 * goes between `<main id="book">` and `</main>`).
 */
class TxtSplitter
{
public:
    explicit TxtSplitter(TxtChapterSink *sink);

    /** Reads the next chunk of UTF-8 text. False once the splitter has stopped (see status()). */
    bool add(const char *data, std::size_t size);

    /** Ends the text and hands over the last chapter. False when it has stopped. */
    bool finish();

    TxtSplitStatus status() const;
    /** Chapters handed to the sink so far. */
    std::size_t chapters() const;
    std::size_t paragraphs() const;

private:
    void endLine();
    bool flushChapter();

    TxtChapterSink *m_sink;
    TxtSplitStatus m_status;
    std::string m_line;
    std::string m_chapter;
    std::size_t m_chapterSource;   ///< Text bytes in the open chapter (before escaping).
    unsigned long m_chapterChars;
    std::size_t m_chapters;
    std::size_t m_paragraphs;
    bool m_skipLf;                 ///< The last byte was CR: a LF right after it belongs to it.
};

} // namespace core
} // namespace berryreader

#endif

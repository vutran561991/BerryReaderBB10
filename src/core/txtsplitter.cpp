#include "txtsplitter.h"

#include "sanitizepolicy.h"

namespace berryreader {
namespace core {

namespace {

bool isTrimmed(char c)
{
    return c == ' ' || c == '\t';
}

/** Code points of a UTF-8 text (bytes that are not continuation bytes). */
unsigned long countCodePoints(const std::string &text)
{
    unsigned long count = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
            ++count;
        }
    }
    return count;
}

} // namespace

std::string txtChapterHref(std::size_t index)
{
    std::string digits;
    std::size_t value = index + 1;
    do {
        digits.insert(digits.begin(), static_cast<char>('0' + value % 10));
        value /= 10;
    } while (value != 0);
    while (digits.size() < 4) {
        digits.insert(digits.begin(), '0');
    }
    return "part-" + digits;
}

TxtSplitter::TxtSplitter(TxtChapterSink *sink)
    : m_sink(sink)
    , m_status(kSplitOk)
    , m_chapterSource(0)
    , m_chapterChars(0)
    , m_chapters(0)
    , m_paragraphs(0)
    , m_skipLf(false)
{
}

TxtSplitStatus TxtSplitter::status() const
{
    return m_status;
}

std::size_t TxtSplitter::chapters() const
{
    return m_chapters;
}

std::size_t TxtSplitter::paragraphs() const
{
    return m_paragraphs;
}

bool TxtSplitter::add(const char *data, std::size_t size)
{
    for (std::size_t i = 0; i < size && m_status == kSplitOk; ++i) {
        const char c = data[i];
        if (m_skipLf) {
            m_skipLf = false;
            if (c == '\n') {
                continue;
            }
        }
        if (c == '\n') {
            endLine();
        } else if (c == '\r') {
            endLine();
            m_skipLf = true;
        } else {
            if (m_line.size() >= kTxtParagraphSoftBytes && c == ' ') {
                endLine();  // cut the long line at this space; the space itself is dropped
                continue;
            }
            if (m_line.size() >= kTxtParagraphHardBytes &&
                (static_cast<unsigned char>(c) & 0xC0) != 0x80) {
                endLine();  // no space found: cut at a character boundary
            }
            m_line.push_back(c);
        }
    }
    return m_status == kSplitOk;
}

bool TxtSplitter::finish()
{
    if (m_status != kSplitOk) {
        return false;
    }
    endLine();
    return m_status == kSplitOk && flushChapter();
}

void TxtSplitter::endLine()
{
    std::size_t begin = 0;
    std::size_t end = m_line.size();
    while (begin < end && isTrimmed(m_line[begin])) {
        ++begin;
    }
    while (end > begin && isTrimmed(m_line[end - 1])) {
        --end;
    }
    const std::string text = m_line.substr(begin, end - begin);
    m_line.clear();
    if (text.empty() || m_status != kSplitOk) {
        return;
    }
    const std::string escaped = escapeText(text);
    if (escaped.empty()) {
        return;  // only control characters
    }
    m_chapter += "<p>";
    m_chapter += escaped;
    m_chapter += "</p>\n";
    m_chapterSource += text.size();
    m_chapterChars += countCodePoints(text);
    ++m_paragraphs;
    if (m_chapterSource >= kTxtChapterTargetBytes) {
        flushChapter();
    }
}

bool TxtSplitter::flushChapter()
{
    if (m_chapter.empty()) {
        return true;
    }
    if (m_chapters >= kMaxTxtChapters) {
        m_status = kSplitTooManyChapters;
        return false;
    }
    const bool stored = m_sink->chapter(m_chapters, m_chapter, m_chapterChars);
    m_chapter.clear();
    m_chapterSource = 0;
    m_chapterChars = 0;
    if (!stored) {
        m_status = kSplitSinkStopped;
        return false;
    }
    ++m_chapters;
    return true;
}

} // namespace core
} // namespace berryreader

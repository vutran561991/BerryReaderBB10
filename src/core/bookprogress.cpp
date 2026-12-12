#include "bookprogress.h"

#include <algorithm>

namespace berryreader {
namespace core {

namespace {

typedef unsigned long long U64;

/** floor(value * 1000 / total); total must not be zero. 64-bit so long books never overflow. */
int permilleOf(unsigned long value, unsigned long total)
{
    const U64 p = (static_cast<U64>(value) * 1000ULL) / total;
    return p > 1000ULL ? 1000 : static_cast<int>(p);
}

} // namespace

BookProgress::BookProgress()
{
    m_prefix.push_back(0);
}

BookProgress::BookProgress(const std::vector<unsigned long> &chapterCodepoints)
    : m_chapters(chapterCodepoints)
{
    m_prefix.reserve(m_chapters.size() + 1);
    unsigned long sum = 0;
    m_prefix.push_back(0);
    for (std::size_t i = 0; i < m_chapters.size(); ++i) {
        sum += m_chapters[i];
        m_prefix.push_back(sum);
    }
}

std::size_t BookProgress::chapterCount() const
{
    return m_chapters.size();
}

unsigned long BookProgress::totalCodepoints() const
{
    return m_prefix.back();
}

bool BookProgress::known() const
{
    return m_prefix.back() > 0;
}

unsigned long BookProgress::before(int spine) const
{
    if (spine <= 0) {
        return 0;
    }
    const std::size_t index = static_cast<std::size_t>(spine);
    return index >= m_prefix.size() ? m_prefix.back() : m_prefix[index];
}

int BookProgress::bookPermille(int spine, int chapterPermille) const
{
    if (spine < 0) {
        spine = 0;
    }
    if (!known()) {
        return -1;
    }
    const int pm = chapterPermille < 0 ? 0 : (chapterPermille > 1000 ? 1000 : chapterPermille);
    unsigned long position = before(spine);
    if (static_cast<std::size_t>(spine) < m_chapters.size()) {
        position += static_cast<unsigned long>(
            (static_cast<U64>(m_chapters[static_cast<std::size_t>(spine)]) * static_cast<U64>(pm)) / 1000ULL);
    }
    return permilleOf(position, totalCodepoints());
}

int BookProgress::bookPermilleAt(int spine, unsigned long codepointInChapter) const
{
    if (spine < 0) {
        spine = 0;
    }
    if (!known()) {
        return -1;
    }
    unsigned long position = before(spine);
    if (static_cast<std::size_t>(spine) < m_chapters.size()) {
        const unsigned long length = m_chapters[static_cast<std::size_t>(spine)];
        position += codepointInChapter > length ? length : codepointInChapter;
    }
    return permilleOf(position, totalCodepoints());
}

bool BookProgress::locate(int permille, int *spine, unsigned long *codepointInChapter) const
{
    if (!known()) {
        return false;
    }
    const int pm = permille < 0 ? 0 : (permille > 1000 ? 1000 : permille);
    if (pm == 1000) {
        // The end: the last chapter that has text, at its last code point.
        for (std::size_t i = m_chapters.size(); i > 0; --i) {
            if (m_chapters[i - 1] > 0) {
                *spine = static_cast<int>(i - 1);
                *codepointInChapter = m_chapters[i - 1];
                return true;
            }
        }
        return false;  // unreachable: known() means some chapter has text
    }
    const unsigned long target = static_cast<unsigned long>(
        (static_cast<U64>(totalCodepoints()) * static_cast<U64>(pm)) / 1000ULL);
    // First prefix greater than the target, minus one: the chapter holding the target. Equal
    // prefixes (empty chapters) are stepped over because the greater one comes after them.
    const std::vector<unsigned long>::const_iterator it =
        std::upper_bound(m_prefix.begin(), m_prefix.end(), target);
    const std::size_t index = static_cast<std::size_t>(it - m_prefix.begin()) - 1;
    *spine = static_cast<int>(index);
    *codepointInChapter = target - m_prefix[index];
    return true;
}

} // namespace core
} // namespace berryreader

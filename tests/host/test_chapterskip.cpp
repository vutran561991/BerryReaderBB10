#include "doctest.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include "core/chapterskip.h"

using namespace berryreader::core;

namespace {

/** Block counts from a plain list; an index past the list reads as an empty chapter. */
class ListCounts : public ChapterBlockCounts {
public:
    explicit ListCounts(const std::vector<unsigned long> &counts) : m_counts(counts) {}
    virtual unsigned long blockCount(int chapter) const
    {
        return static_cast<std::size_t>(chapter) < m_counts.size() ? m_counts[chapter] : 0UL;
    }

private:
    std::vector<unsigned long> m_counts;
};

ListCounts make(unsigned long a, unsigned long b, unsigned long c, unsigned long d)
{
    std::vector<unsigned long> v;
    v.push_back(a);
    v.push_back(b);
    v.push_back(c);
    v.push_back(d);
    return ListCounts(v);
}

} // namespace

TEST_CASE("findReadableChapter returns the start chapter when it has blocks")
{
    const ListCounts c = make(5, 0, 7, 3);
    CHECK(findReadableChapter(c, 0, 1, 4) == 0);
    CHECK(findReadableChapter(c, 2, 1, 4) == 2);
    CHECK(findReadableChapter(c, 2, -1, 4) == 2);
}

TEST_CASE("findReadableChapter skips an empty first chapter forward")
{
    const ListCounts c = make(0, 0, 7, 3);
    CHECK(findReadableChapter(c, 0, 1, 4) == 2);
    CHECK(findReadableChapter(c, 1, 1, 4) == 2);
}

TEST_CASE("findReadableChapter skips an empty last chapter backward")
{
    const ListCounts c = make(5, 2, 0, 0);
    CHECK(findReadableChapter(c, 3, -1, 4) == 1);
    CHECK(findReadableChapter(c, 2, -1, 4) == 1);
}

TEST_CASE("findReadableChapter finds nothing past the last or before the first readable chapter")
{
    const ListCounts c = make(0, 4, 0, 0);
    CHECK(findReadableChapter(c, 2, 1, 4) == -1);
    CHECK(findReadableChapter(c, 3, 1, 4) == -1);
    CHECK(findReadableChapter(c, 0, -1, 4) == -1);
    CHECK(findReadableChapter(c, 0, 1, 4) == 1);
    CHECK(findReadableChapter(c, 3, -1, 4) == 1);
}

TEST_CASE("findReadableChapter reports none when every chapter is empty")
{
    const ListCounts c = make(0, 0, 0, 0);
    CHECK(findReadableChapter(c, 0, 1, 4) == -1);
    CHECK(findReadableChapter(c, 3, -1, 4) == -1);
    CHECK(findReadableChapter(c, 2, 1, 4) == -1);
}

TEST_CASE("findReadableChapter treats a direction of zero as forward")
{
    const ListCounts c = make(0, 6, 0, 1);
    CHECK(findReadableChapter(c, 0, 0, 4) == 1);
}

TEST_CASE("findReadableChapter refuses bad bounds")
{
    const ListCounts c = make(1, 1, 1, 1);
    CHECK(findReadableChapter(c, -1, 1, 4) == -1);
    CHECK(findReadableChapter(c, 4, 1, 4) == -1);
    CHECK(findReadableChapter(c, 0, 1, 0) == -1);
    CHECK(findReadableChapter(c, 0, 1, -3) == -1);
    // The walk never asks for a chapter at or past the count, even if the lookup would answer.
    CHECK(findReadableChapter(c, 3, 1, 3) == -1);
    CHECK(findReadableChapter(c, 2, 1, 3) == 2);
}

TEST_CASE("findReadableChapter handles a book with one chapter")
{
    std::vector<unsigned long> one(1, 4UL);
    const ListCounts full(one);
    CHECK(findReadableChapter(full, 0, 1, 1) == 0);
    CHECK(findReadableChapter(full, 0, -1, 1) == 0);

    std::vector<unsigned long> blank(1, 0UL);
    const ListCounts empty(blank);
    CHECK(findReadableChapter(empty, 0, 1, 1) == -1);
    CHECK(findReadableChapter(empty, 0, -1, 1) == -1);
}

TEST_CASE("openFailKindFromReason is the inverse of openFailReason")
{
    CHECK(openFailKindFromReason("no readable chapter") == kOpenFailNoReadableChapter);
    CHECK(openFailKindFromReason("layout failed") == kOpenFailLayout);
    CHECK(openFailKindFromReason("file damaged") == kOpenFailDamaged);
    CHECK(openFailKindFromReason("") == kOpenFailNone);
    CHECK(openFailKindFromReason("Layout failed") == kOpenFailNone);
    CHECK(openFailKindFromReason("cannot read chunk 3") == kOpenFailNone);
}

TEST_CASE("openFailReason gives the fixed reason strings")
{
    CHECK(std::strcmp(openFailReason(kOpenFailNoReadableChapter), "no readable chapter") == 0);
    CHECK(std::strcmp(openFailReason(kOpenFailLayout), "layout failed") == 0);
    CHECK(std::strcmp(openFailReason(kOpenFailDamaged), "file damaged") == 0);
    CHECK(std::strcmp(openFailReason(kOpenFailNone), "") == 0);
}

#include "doctest.h"

#include <vector>

#include "core/bookprogress.h"

using namespace berryreader::core;

namespace {

BookProgress make(unsigned long a, unsigned long b = 0, unsigned long c = 0, unsigned long d = 0)
{
    std::vector<unsigned long> chapters;
    chapters.push_back(a);
    if (b || c || d) {
        chapters.push_back(b);
    }
    if (c || d) {
        chapters.push_back(c);
    }
    if (d) {
        chapters.push_back(d);
    }
    return BookProgress(chapters);
}

} // namespace

TEST_CASE("an empty book knows nothing and never divides by zero")
{
    const BookProgress none;
    CHECK_FALSE(none.known());
    CHECK(none.chapterCount() == 0);
    CHECK(none.totalCodepoints() == 0);
    CHECK(none.bookPermille(0, 500) == -1);
    CHECK(none.bookPermilleAt(3, 10) == -1);
    int spine = 7;
    unsigned long cp = 9;
    CHECK_FALSE(none.locate(500, &spine, &cp));
    CHECK(spine == 7);
    CHECK(cp == 9);

    std::vector<unsigned long> zeros(3, 0UL);
    const BookProgress empty(zeros);
    CHECK(empty.chapterCount() == 3);
    CHECK_FALSE(empty.known());
    CHECK(empty.bookPermille(1, 1000) == -1);
    CHECK_FALSE(empty.locate(1000, &spine, &cp));
}

TEST_CASE("a single chapter maps its own permille one to one")
{
    const BookProgress p = make(2000);
    CHECK(p.known());
    CHECK(p.totalCodepoints() == 2000);
    CHECK(p.bookPermille(0, 0) == 0);
    CHECK(p.bookPermille(0, 250) == 250);
    CHECK(p.bookPermille(0, 1000) == 1000);
    CHECK(p.bookPermilleAt(0, 500) == 250);
}

TEST_CASE("chapters add up: permille is the share of all code points before the place")
{
    const BookProgress p = make(1000, 3000, 1000);  // total 5000
    CHECK(p.chapterCount() == 3);
    CHECK(p.bookPermille(0, 0) == 0);
    CHECK(p.bookPermille(0, 1000) == 200);
    CHECK(p.bookPermille(1, 0) == 200);
    CHECK(p.bookPermille(1, 500) == 500);
    CHECK(p.bookPermille(2, 0) == 800);
    CHECK(p.bookPermille(2, 1000) == 1000);
    CHECK(p.bookPermilleAt(1, 1500) == 500);
    CHECK(p.bookPermilleAt(1, 0) == 200);
}

TEST_CASE("out-of-range inputs are clamped")
{
    const BookProgress p = make(1000, 1000);
    CHECK(p.bookPermille(-5, 500) == 250);   // spine below 0 is chapter 0
    CHECK(p.bookPermille(0, -40) == 0);
    CHECK(p.bookPermille(0, 5000) == 500);
    CHECK(p.bookPermille(9, 500) == 1000);   // past the last chapter is the end
    CHECK(p.bookPermilleAt(9, 3) == 1000);
    CHECK(p.bookPermilleAt(-1, 77) == 38);  // chapter 0, 77 of 2000 code points
    CHECK(p.bookPermilleAt(0, 99999) == 500); // clamped to the chapter length
}

TEST_CASE("empty chapters add nothing and are never the answer of locate")
{
    std::vector<unsigned long> chapters;
    chapters.push_back(0);
    chapters.push_back(500);
    chapters.push_back(0);
    chapters.push_back(500);
    chapters.push_back(0);
    const BookProgress p(chapters);
    CHECK(p.totalCodepoints() == 1000);
    CHECK(p.bookPermille(1, 0) == 0);
    CHECK(p.bookPermille(2, 0) == 500);
    CHECK(p.bookPermille(3, 0) == 500);

    int spine = -1;
    unsigned long cp = 0;
    REQUIRE(p.locate(0, &spine, &cp));
    CHECK(spine == 1);
    CHECK(cp == 0);
    REQUIRE(p.locate(500, &spine, &cp));
    CHECK(spine == 3);  // chapter 2 is empty: the boundary belongs to the next chapter with text
    CHECK(cp == 0);
    REQUIRE(p.locate(1000, &spine, &cp));
    CHECK(spine == 3);  // the last chapter with text, not the empty one after it
    CHECK(cp == 500);
}

TEST_CASE("locate clamps, finds boundaries and ends at the last code point")
{
    const BookProgress p = make(1000, 3000, 1000);
    int spine = -1;
    unsigned long cp = 99;
    REQUIRE(p.locate(0, &spine, &cp));
    CHECK(spine == 0);
    CHECK(cp == 0);
    REQUIRE(p.locate(-20, &spine, &cp));
    CHECK(spine == 0);
    CHECK(cp == 0);
    REQUIRE(p.locate(200, &spine, &cp));
    CHECK(spine == 1);
    CHECK(cp == 0);
    REQUIRE(p.locate(199, &spine, &cp));
    CHECK(spine == 0);
    CHECK(cp == 995);
    REQUIRE(p.locate(500, &spine, &cp));
    CHECK(spine == 1);
    CHECK(cp == 1500);
    REQUIRE(p.locate(1000, &spine, &cp));
    CHECK(spine == 2);
    CHECK(cp == 1000);
    REQUIRE(p.locate(4000, &spine, &cp));
    CHECK(spine == 2);
    CHECK(cp == 1000);
}

TEST_CASE("locate and bookPermilleAt round-trip within one permille on a long book")
{
    std::vector<unsigned long> chapters;
    for (int i = 0; i < 40; ++i) {
        chapters.push_back(static_cast<unsigned long>(12000 + i * 777));
    }
    const BookProgress p(chapters);
    for (int pm = 0; pm <= 1000; pm += 7) {
        int spine = 0;
        unsigned long cp = 0;
        REQUIRE(p.locate(pm, &spine, &cp));
        const int back = p.bookPermilleAt(spine, cp);
        CHECK(back <= pm);
        CHECK(back >= pm - 1);
    }
}

TEST_CASE("locate on a tiny book still lands inside it and never moves forward of the target")
{
    const BookProgress p = make(3, 4);  // total 7, one code point is more than 100 permille
    for (int pm = 0; pm <= 1000; pm += 50) {
        int spine = 0;
        unsigned long cp = 0;
        REQUIRE(p.locate(pm, &spine, &cp));
        CHECK(spine >= 0);
        CHECK(spine < 2);
        CHECK(p.bookPermilleAt(spine, cp) <= pm);
    }
}

TEST_CASE("sums whose product with 1000 needs more than 32 bits do not overflow")
{
    std::vector<unsigned long> chapters;
    chapters.push_back(2000000000UL);
    chapters.push_back(2000000000UL);  // total 4e9 fits 32 bits; value * 1000 does not
    const BookProgress p(chapters);
    CHECK(p.bookPermille(1, 0) == 500);
    CHECK(p.bookPermilleAt(1, 1000000000UL) == 750);
    int spine = 0;
    unsigned long cp = 0;
    REQUIRE(p.locate(750, &spine, &cp));
    CHECK(spine == 1);
    CHECK(cp == 1000000000UL);
}

#include "doctest.h"

#include "core/bytesize.h"

using namespace berryreader::core;

TEST_CASE("sizes below 1 KB are bytes")
{
    CHECK(byteSizeParts(0).unit == kByteUnitB);
    CHECK(byteSizeParts(0).whole == 0);
    ByteSizeParts p = byteSizeParts(1023);
    CHECK(p.unit == kByteUnitB);
    CHECK(p.whole == 1023);
}

TEST_CASE("sizes below 1 MB are whole KB, rounded to nearest")
{
    ByteSizeParts p = byteSizeParts(1024);
    CHECK(p.unit == kByteUnitKB);
    CHECK(p.whole == 1);
    p = byteSizeParts(1536);   // 1.5 KB rounds up
    CHECK(p.whole == 2);
    p = byteSizeParts(240 * 1024);
    CHECK(p.unit == kByteUnitKB);
    CHECK(p.whole == 240);
}

TEST_CASE("a size that rounds to 1024 KB is 1.0 MB")
{
    const ByteSizeParts p = byteSizeParts(1024ULL * 1024ULL - 1ULL);
    CHECK(p.unit == kByteUnitMB);
    CHECK(p.whole == 1);
    CHECK(p.tenths == 0);
}

TEST_CASE("MB and GB carry one decimal")
{
    ByteSizeParts p = byteSizeParts(1024ULL * 1024ULL);
    CHECK(p.unit == kByteUnitMB);
    CHECK(p.whole == 1);
    CHECK(p.tenths == 0);
    p = byteSizeParts(1887437ULL);   // 1.8 MB
    CHECK(p.whole == 1);
    CHECK(p.tenths == 8);
    p = byteSizeParts(5ULL * 1024ULL * 1024ULL + 1024ULL * 1024ULL * 96ULL / 100ULL);   // 5.96 MB -> 6.0
    CHECK(p.unit == kByteUnitMB);
    CHECK(p.whole == 6);
    CHECK(p.tenths == 0);
    p = byteSizeParts(3ULL * 1024ULL * 1024ULL * 1024ULL);
    CHECK(p.unit == kByteUnitGB);
    CHECK(p.whole == 3);
    CHECK(p.tenths == 0);
}

TEST_CASE("a size that rounds to 1024 MB is 1.0 GB, and the largest value does not overflow")
{
    ByteSizeParts p = byteSizeParts(1024ULL * 1024ULL * 1024ULL - 1ULL);
    CHECK(p.unit == kByteUnitGB);
    CHECK(p.whole == 1);
    p = byteSizeParts(~0ULL);
    CHECK(p.unit == kByteUnitGB);
    CHECK(p.whole > 1000000ULL);
}

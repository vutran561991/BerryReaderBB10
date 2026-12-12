#include "doctest.h"

#include "core/perfformat.h"

using namespace berryreader::core;

TEST_CASE("formatPerfMs writes name and ms")
{
    CHECK(formatPerfMs("app_start_to_home", 1234) == "app_start_to_home ms=1234");
    CHECK(formatPerfMs("zero", 0) == "zero ms=0");
}

TEST_CASE("formatPerfLine writes fields in order and normalises spaces in the name")
{
    std::vector<PerfField> fields;
    fields.push_back(PerfField("used_kb", 52000));
    fields.push_back(PerfField("free_kb", 300));
    CHECK(formatPerfLine("home memory", fields) == "home_memory used_kb=52000 free_kb=300");
    CHECK(formatPerfLine("only", std::vector<PerfField>()) == "only");
}

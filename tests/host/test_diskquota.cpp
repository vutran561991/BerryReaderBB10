#include "doctest.h"

#include "core/diskquota.h"
#include "core/layoutcodec.h"

using namespace berryreader::core;

namespace {

const char *kId = "123e4567-e89b-12d3-a456-426614174000";

std::string layoutDir()
{
    return std::string("library/") + kId + "/cache/layout";
}

} // namespace

TEST_CASE("disk quota keeps everything while inside both caps")
{
    std::vector<DiskCacheFile> files;
    files.push_back(DiskCacheFile("a.blc", 100, 1));
    files.push_back(DiskCacheFile("b.blc", 100, 2));
    const DiskQuotaPlan plan = planDiskQuota(files, 1000, 10, "");
    CHECK(plan.evict.empty());
    CHECK(plan.totalBytes == 200);
    CHECK(plan.remainingBytes == 200);
    CHECK(plan.remainingFiles == 2);
}

TEST_CASE("disk quota evicts the oldest files first until the byte quota holds")
{
    std::vector<DiskCacheFile> files;
    files.push_back(DiskCacheFile("new.blc", 400, 30));
    files.push_back(DiskCacheFile("old.blc", 400, 10));
    files.push_back(DiskCacheFile("mid.blc", 400, 20));
    const DiskQuotaPlan plan = planDiskQuota(files, 800, 10, "");
    REQUIRE(plan.evict.size() == 1);
    CHECK(files[plan.evict[0]].name == "old.blc");
    CHECK(plan.remainingBytes == 800);
    CHECK(plan.remainingFiles == 2);
}

TEST_CASE("disk quota breaks age ties by name and honours the file cap")
{
    std::vector<DiskCacheFile> files;
    files.push_back(DiskCacheFile("b.blc", 1, 5));
    files.push_back(DiskCacheFile("a.blc", 1, 5));
    files.push_back(DiskCacheFile("c.blc", 1, 5));
    const DiskQuotaPlan plan = planDiskQuota(files, 1000, 2, "");
    REQUIRE(plan.evict.size() == 1);
    CHECK(files[plan.evict[0]].name == "a.blc");
    CHECK(plan.remainingFiles == 2);
}

TEST_CASE("disk quota never evicts the file just written, even when it alone is over quota")
{
    std::vector<DiskCacheFile> files;
    files.push_back(DiskCacheFile("fresh.blc", 5000, 1));
    files.push_back(DiskCacheFile("other.blc", 10, 99));
    const DiskQuotaPlan plan = planDiskQuota(files, 100, 10, "fresh.blc");
    REQUIRE(plan.evict.size() == 1);
    CHECK(files[plan.evict[0]].name == "other.blc");
    CHECK(plan.remainingBytes == 5000);
    CHECK(planDiskQuota(std::vector<DiskCacheFile>(), 0, 0, "").evict.empty());
}

TEST_CASE("only a book's cache/layout folder is a safe clean-up path")
{
    CHECK(isSafeLayoutCachePath(layoutDir()));
    CHECK(isSafeLayoutCachePath(layoutDir() + "/g1_3_lk1-abc.blc"));
    CHECK_FALSE(isSafeLayoutCachePath(""));
    CHECK_FALSE(isSafeLayoutCachePath("library"));
    CHECK_FALSE(isSafeLayoutCachePath(std::string("library/") + kId + "/cache"));
    CHECK_FALSE(isSafeLayoutCachePath(std::string("library/") + kId + "/original"));
    CHECK_FALSE(isSafeLayoutCachePath(std::string("library/") + kId + "/original/book.epub"));
    CHECK_FALSE(isSafeLayoutCachePath(std::string("library/") + kId + "/optimized/g1"));
    CHECK_FALSE(isSafeLayoutCachePath("library/not-an-id/cache/layout"));
    CHECK_FALSE(isSafeLayoutCachePath("db/cache/layout"));
    CHECK_FALSE(isSafeLayoutCachePath("fonts"));
    CHECK_FALSE(isSafeLayoutCachePath("covers"));
    CHECK_FALSE(isSafeLayoutCachePath(layoutDir() + "/../../original"));
    CHECK_FALSE(isSafeLayoutCachePath(layoutDir() + "/./x"));
    CHECK_FALSE(isSafeLayoutCachePath(layoutDir() + "//x"));
    CHECK_FALSE(isSafeLayoutCachePath("/" + layoutDir()));
    CHECK_FALSE(isSafeLayoutCachePath(layoutDir() + "/"));
    CHECK_FALSE(isSafeLayoutCachePath("library\\" + std::string(kId) + "\\cache\\layout"));
    CHECK_FALSE(isSafeLayoutCachePath("C:/" + layoutDir()));
}

TEST_CASE("db, fonts, covers and original are protected, and so is anything doubtful")
{
    CHECK(isProtectedStoragePath("db"));
    CHECK(isProtectedStoragePath("db/berryreader.sqlite"));
    CHECK(isProtectedStoragePath("fonts/custom-1/font.ttf"));
    CHECK(isProtectedStoragePath("covers/x/cover.jpg"));
    CHECK(isProtectedStoragePath(std::string("library/") + kId + "/original"));
    CHECK(isProtectedStoragePath(std::string("library/") + kId + "/original/book.epub"));
    CHECK(isProtectedStoragePath(""));
    CHECK(isProtectedStoragePath("../db"));
    CHECK(isProtectedStoragePath("/etc"));
    CHECK(isProtectedStoragePath("a\\b"));
    CHECK_FALSE(isProtectedStoragePath(layoutDir()));
    CHECK_FALSE(isProtectedStoragePath(layoutDir() + "/x.blc"));
    CHECK_FALSE(isProtectedStoragePath(std::string("library/") + kId));
    CHECK_FALSE(isProtectedStoragePath("library"));
    // A safe layout path is never a protected one.
    CHECK_FALSE(isProtectedStoragePath(layoutDir()));
}

TEST_CASE("layout cache file names are plain names with the .blc suffix")
{
    const LayoutCacheKey key("g20261201", 7, "lk1-0123456789abcdef");
    const std::string name = layoutCacheFileName(key);
    CHECK(name == "g20261201_7_lk1-0123456789abcdef.blc");
    CHECK(isLayoutCacheFileName(name));
    CHECK_FALSE(isLayoutCacheFileName(""));
    CHECK_FALSE(isLayoutCacheFileName(".blc"));
    CHECK_FALSE(isLayoutCacheFileName("a.txt"));
    CHECK_FALSE(isLayoutCacheFileName("a/b.blc"));
    CHECK_FALSE(isLayoutCacheFileName("a..blc"));
    CHECK_FALSE(isLayoutCacheFileName("a b.blc"));
    CHECK_FALSE(isLayoutCacheFileName(std::string(200, 'a') + ".blc"));
    // A key that could carry a path produces no name at all.
    CHECK(layoutCacheFileName(LayoutCacheKey("../x", 1, "lk1")).empty());
    CHECK(layoutCacheFileName(LayoutCacheKey("g1", 1, "a/b")).empty());
    CHECK(layoutCacheFileName(LayoutCacheKey("", 1, "lk1")).empty());
    CHECK(layoutCacheFileName(LayoutCacheKey("g1", 1, "")).empty());
}

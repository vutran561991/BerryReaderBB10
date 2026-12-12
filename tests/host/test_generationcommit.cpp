// Regression tests for the generation commit protocol (review of b95c352, item 1): a new BBIF
// generation used to become active, and the old ones were deleted, without being validated.
#include "doctest.h"

#include <set>
#include <string>
#include <vector>

#include "core/bbifreader.h"
#include "core/bbifwriter.h"
#include "core/durablecommit.h"
#include "core/generationcommit.h"
#include "core/queuerecovery.h"

using namespace berryreader::core;

namespace {

/** A book with generations on "disk" and one active generation in the "database". */
class FakeBook : public IGenerationCommit
{
public:
    FakeBook() : newIsValid(true), activateOk(true), cancelBeforeValidate(false),
                 cancelAfterValidate(false), validateCalls(0), validated(false) {}

    bool cancelled()
    {
        return validated ? cancelAfterValidate : cancelBeforeValidate;
    }
    bool validateNew()
    {
        ++validateCalls;
        validated = true;
        return newIsValid;
    }
    bool activate()
    {
        if (!activateOk) {
            return false;
        }
        active = "new";
        return true;
    }
    void discardNew() { dirs.erase("new"); }
    void pruneOthers()
    {
        std::set<std::string> keep;
        keep.insert(active);
        dirs = keep;
    }

    /** The active generation still opens: it is stored and its directory exists. */
    bool activeOpens() const { return dirs.count(active) == 1; }

    std::string active;
    std::set<std::string> dirs;
    bool newIsValid;
    bool activateOk;
    bool cancelBeforeValidate;
    bool cancelAfterValidate;
    int validateCalls;
    bool validated;
};

FakeBook bookWithOldGeneration()
{
    FakeBook b;
    b.active = "old";
    b.dirs.insert("old");
    b.dirs.insert("new");
    return b;
}

} // namespace

TEST_CASE("a valid new generation becomes active and the old one is removed")
{
    FakeBook b = bookWithOldGeneration();
    CHECK(commitGeneration(&b) == kGenerationCommitted);
    CHECK(b.active == "new");
    CHECK(b.activeOpens());
    CHECK(b.dirs.count("old") == 0);
    CHECK(b.validateCalls == 1);
}

TEST_CASE("a damaged new generation never replaces the working one")
{
    FakeBook b = bookWithOldGeneration();
    b.newIsValid = false;
    CHECK(commitGeneration(&b) == kGenerationInvalid);
    CHECK(b.active == "old");
    CHECK(b.activeOpens());
    CHECK(b.dirs.count("old") == 1);   // not pruned
    CHECK(b.dirs.count("new") == 0);   // the bad one is gone
}

TEST_CASE("a cancel before the commit keeps the old generation")
{
    FakeBook before = bookWithOldGeneration();
    before.cancelBeforeValidate = true;
    CHECK(commitGeneration(&before) == kGenerationCancelled);
    CHECK(before.validateCalls == 0);  // no time spent validating a cancelled task
    CHECK(before.active == "old");
    CHECK(before.activeOpens());
    CHECK(before.dirs.count("new") == 0);

    FakeBook after = bookWithOldGeneration();
    after.cancelAfterValidate = true;  // cancelled while the (long) validation ran
    CHECK(commitGeneration(&after) == kGenerationCancelled);
    CHECK(after.active == "old");
    CHECK(after.activeOpens());
    CHECK(after.dirs.count("new") == 0);
}

TEST_CASE("a failed switch keeps the old generation and removes the new one")
{
    FakeBook b = bookWithOldGeneration();
    b.activateOk = false;
    CHECK(commitGeneration(&b) == kGenerationActivateFailed);
    CHECK(b.active == "old");
    CHECK(b.activeOpens());
    CHECK(b.dirs.count("new") == 0);
}

namespace {

/** Hooks whose validation really reads a BBIF file pair, with the new files damaged or not. */
class RealBbifBook : public IGenerationCommit
{
public:
    RealBbifBook() : activated(false), pruned(false) {}
    bool cancelled() { return false; }
    bool validateNew()
    {
        BbifMemorySource content(newContent);
        BbifMemorySource index(newIndex);
        BbifReader reader;
        return reader.open(&content, &index, &newStyles[0], newStyles.size()) &&
               reader.verifyAllIntegrity();
    }
    bool activate() { activated = true; return true; }
    void discardNew() {}
    void pruneOthers() { pruned = true; }

    std::vector<unsigned char> newContent, newIndex, newStyles;
    bool activated;
    bool pruned;
};

} // namespace

TEST_CASE("validation catches a generation whose last chunk is corrupted")
{
    BbifMemorySink sink;
    BbifWriter writer(&sink);
    REQUIRE(writer.begin());
    REQUIRE(writer.beginChapter(0));
    BbifBlockData b;
    b.type = kBbifBlockParagraph;
    b.text = "A chapter that is written correctly and damaged afterwards.";
    REQUIRE(writer.addBlock(b));
    REQUIRE(writer.finish());

    RealBbifBook good;
    good.newContent = sink.contentBin;
    good.newIndex = sink.contentIdx;
    good.newStyles = sink.stylesBin;
    CHECK(commitGeneration(&good) == kGenerationCommitted);
    CHECK(good.activated);
    CHECK(good.pruned);

    RealBbifBook bad;
    bad.newContent = sink.contentBin;
    bad.newContent[bad.newContent.size() - 1] ^= 0x5A;   // flips a payload byte: CRC mismatch
    bad.newIndex = sink.contentIdx;
    bad.newStyles = sink.stylesBin;
    CHECK(commitGeneration(&bad) == kGenerationInvalid);
    CHECK_FALSE(bad.activated);   // the switch was never stored
    CHECK_FALSE(bad.pruned);      // and the old generation was never touched
}

// ---- Activation order and the safe sweep -------------------------------------

namespace {

/** Durable steps and commit hooks writing into one log, to prove the whole order. */
class OrderedCommit : public IGenerationCommit, public IDurableOps
{
public:
    OrderedCommit() : blocked(false), bookOpen(false), activeGen("g1-0000000000000001")
    {
        onDisk.push_back("g1-0000000000000001");
        onDisk.push_back("g1-0000000000000002");
    }

    bool cancelled() { return false; }
    bool validateNew() { log.push_back("validate"); return true; }
    bool activate() { log.push_back("db_update"); activeGen = "g1-0000000000000002"; return true; }
    void discardNew() { log.push_back("discard"); }
    void pruneOthers()
    {
        log.push_back("prune");
        const GenerationSweep plan = planGenerationSweep(activeGen, onDisk,
                                                         std::set<std::string>(), bookOpen);
        removed = plan.toRemove;
        blocked = plan.blocked;
    }

    bool syncFiles() { log.push_back("sync_files"); return true; }
    DirSyncResult syncDirectories() { log.push_back("sync_directories"); return kDirSyncDone; }
    bool renameIntoPlace() { log.push_back("rename"); return true; }
    DirSyncResult syncParent() { log.push_back("sync_parent"); return kDirSyncDone; }

    std::vector<std::string> log;
    std::vector<std::string> onDisk;
    std::vector<std::string> removed;
    bool blocked;
    bool bookOpen;
    std::string activeGen;
};

} // namespace

TEST_CASE("the whole order is fsync files, fsync directories, rename, fsync parent, validate, DB, prune")
{
    OrderedCommit c;
    CHECK(runDurableCommit(&c, true).result == kDurableOk);
    CHECK(commitGeneration(&c) == kGenerationCommitted);
    const char *expected[] = {"sync_files", "sync_directories", "rename", "sync_parent",
                              "validate", "db_update", "prune"};
    REQUIRE(c.log.size() == 7);
    for (size_t i = 0; i < 7; ++i) {
        CHECK(c.log[i] == expected[i]);
    }
}

TEST_CASE("the old generation is removed only after the database update")
{
    OrderedCommit c;
    CHECK(commitGeneration(&c) == kGenerationCommitted);
    REQUIRE(c.removed.size() == 1);
    CHECK(c.removed[0] == "g1-0000000000000001");   // the previous one
    CHECK_FALSE(c.blocked);
    // The active generation (the new one) is never in the removal list.
    for (size_t i = 0; i < c.removed.size(); ++i) {
        CHECK(c.removed[i] != c.activeGen);
    }
}

TEST_CASE("nothing is removed while the book is open in the reader")
{
    OrderedCommit c;
    c.bookOpen = true;
    CHECK(commitGeneration(&c) == kGenerationCommitted);
    CHECK(c.blocked);
    CHECK(c.removed.empty());
}

TEST_CASE("a failed validation or switch does not reach the sweep")
{
    FakeBook bad = bookWithOldGeneration();
    bad.newIsValid = false;
    CHECK(commitGeneration(&bad) == kGenerationInvalid);
    CHECK(bad.dirs.count("old") == 1);

    FakeBook noSwitch = bookWithOldGeneration();
    noSwitch.activateOk = false;
    CHECK(commitGeneration(&noSwitch) == kGenerationActivateFailed);
    CHECK(noSwitch.dirs.count("old") == 1);
}

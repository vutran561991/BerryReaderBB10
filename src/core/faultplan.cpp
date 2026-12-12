#include "faultplan.h"

#include <cctype>
#include <cstddef>

#include "jobdecision.h"

namespace berryreader {
namespace core {

namespace {

const char *const kNames[kFaultPointCount] = {
    "none",
    "no_free_space",
    "staging_write",
    "source_read",
    "commit_before_sync",
    "commit_before_rename",
    "commit_after_rename",
    "before_db",
    "in_db_transaction"
};

std::string trimmed(const std::string &text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

} // namespace

const char *faultPointName(FaultPoint point)
{
    if (point < 0 || point >= kFaultPointCount) {
        return "?";
    }
    return kNames[point];
}

bool faultPointFromName(const std::string &name, FaultPoint *point)
{
    for (int i = 0; i < kFaultPointCount; ++i) {
        if (name == kNames[i]) {
            *point = static_cast<FaultPoint>(i);
            return true;
        }
    }
    return false;
}

bool faultPointIsCrash(FaultPoint point)
{
    return point >= kFaultCommitBeforeSync && point < kFaultPointCount;
}

bool faultPointToCommitPoint(FaultPoint point, CommitPoint *commit)
{
    switch (point) {
    case kFaultCommitBeforeSync: *commit = kPointBeforeSync; return true;
    case kFaultCommitBeforeRename: *commit = kPointBeforeRename; return true;
    case kFaultCommitAfterRename: *commit = kPointAfterRename; return true;
    case kFaultBeforeDb:
    case kFaultInDbTransaction: *commit = kPointBeforeDb; return true;
    default: return false;
    }
}

FaultTrigger::FaultTrigger()
    : m_point(kFaultNone), m_skip(0), m_armed(false), m_fired(false)
{
}

void FaultTrigger::arm(FaultPoint point, int skip)
{
    m_point = point;
    m_skip = skip < 0 ? 0 : skip;
    m_armed = point != kFaultNone;
    m_fired = false;
}

void FaultTrigger::reset()
{
    m_point = kFaultNone;
    m_skip = 0;
    m_armed = false;
    m_fired = false;
}

bool FaultTrigger::hit(FaultPoint point)
{
    if (!m_armed || point != m_point) {
        return false;
    }
    if (m_skip > 0) {
        --m_skip;
        return false;
    }
    m_armed = false;
    m_fired = true;
    return true;
}

bool parseFaultMarker(const std::string &text, FaultMarker *marker)
{
    const std::string clean = trimmed(text);
    if (clean.empty()) {
        return false;
    }
    std::string name = clean;
    std::string layout;
    const std::size_t space = clean.find_first_of(" \t");
    if (space != std::string::npos) {
        name = clean.substr(0, space);
        layout = trimmed(clean.substr(space));
    }
    FaultMarker parsed;
    if (!faultPointFromName(name, &parsed.point) || !faultPointIsCrash(parsed.point)) {
        return false;
    }
    if (layout.empty() || layout == "first") {
        parsed.rebuild = false;
    } else if (layout == "rebuild") {
        parsed.rebuild = true;
    } else {
        return false;
    }
    *marker = parsed;
    return true;
}

CrashState expectedStateAfterCrash(FaultPoint point)
{
    CommitPoint commit = kPointBeforeSync;
    if (!faultPointToCommitPoint(point, &commit)) {
        return CrashState();
    }
    return expectedStateAfterKill(commit);
}

RecoveryExpectation expectedAfterRecovery(FaultPoint, bool hadActiveGeneration, int attemptsBefore)
{
    RecoveryExpectation expectation;
    expectation.bookState = kBookQueued;
    expectation.attemptsAfter = clampAttempts(attemptsBefore) + 1;
    expectation.oldGenerationKept = hadActiveGeneration;
    return expectation;
}

} // namespace core
} // namespace berryreader

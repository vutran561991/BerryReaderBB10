#include "renderscheduler.h"

#include <limits>

namespace berryreader {
namespace core {

bool isSpeculativePriority(int priority)
{
    return priority < kPrioLayoutVisible;
}

const char *priorityName(int priority)
{
    switch (priority) {
    case kPrioIdle: return "idle";
    case kPrioPreloadNextChapter: return "preload-next-chapter";
    case kPrioPreloadPrev: return "preload-prev";
    case kPrioPreloadNext: return "preload-next";
    case kPrioLayoutVisible: return "layout-visible";
    case kPrioInputVisible: return "input-visible";
    default: break;
    }
    return "unknown";
}

PerformanceProfile profileFromText(const std::string &text)
{
    return text == "eco" ? kProfileEco : kProfileBalanced;
}

const char *profileName(PerformanceProfile profile)
{
    return profile == kProfileEco ? "eco" : "balanced";
}

ProfileLimits profileLimits(PerformanceProfile profile)
{
    ProfileLimits limits;  // balanced defaults
    if (profile == kProfileEco) {
        limits.preloadAheadPages = 1;
        limits.preloadBehindPages = 0;
        limits.preloadNextWindow = true;   // still needed so a chunk edge is not a stall
        limits.preloadPrevWindow = false;
        limits.preloadNextChapter = false;
        limits.slideAnimation = false;
        limits.maxQueuedTasks = 16;
        limits.maxSpeculativeTasks = 2;
    }
    return limits;
}

bool slideAnimationAllowed(PerformanceProfile profile, bool userToggle, bool pagedMode)
{
    return userToggle && !pagedMode && profileLimits(profile).slideAnimation;
}

const char *preloadKindName(int kind)
{
    switch (kind) {
    case kPreloadPageNext: return "page-next";
    case kPreloadPagePrev: return "page-prev";
    case kPreloadWindowNext: return "window-next";
    case kPreloadWindowPrev: return "window-prev";
    case kPreloadChapterNext: return "chapter-next";
    default: break;
    }
    return "unknown";
}

namespace {

/** Appends a request keeping the plan sorted by priority, most urgent first (stable). */
void addRequest(PreloadPlan *plan, int kind, int priority)
{
    int at = plan->count;
    while (at > 0 && plan->items[at - 1].priority < priority) {
        plan->items[at] = plan->items[at - 1];
        --at;
    }
    plan->items[at] = PreloadRequest(kind, priority);
    ++plan->count;
}

} // namespace

PreloadPlan planPreload(const ProfileLimits &limits, const PreloadSituation &s)
{
    PreloadPlan plan;
    const bool forward = s.lastDir >= 0;
    // The side being read towards is more urgent than the side already read.
    const int nextPrio = forward ? kPrioPreloadNext : kPrioPreloadPrev;
    const int prevPrio = forward ? kPrioPreloadPrev : kPrioPreloadNext;

    if (s.paged) {
        if (limits.preloadAheadPages > 0 && s.pagesAfter > 0) {
            addRequest(&plan, kPreloadPageNext, nextPrio);
        }
        if (limits.preloadBehindPages > 0 && s.pagesBefore > 0) {
            addRequest(&plan, kPreloadPagePrev, prevPrio);
        }
    }
    const bool nearEnd = s.pagesAfter <= kPreloadEdgePages;
    const bool nearStart = s.pagesBefore <= kPreloadEdgePages;
    if (nearEnd && s.windowHasNext && limits.preloadNextWindow) {
        addRequest(&plan, kPreloadWindowNext, nextPrio);
    }
    // The previous window is only worth the work when the reader is going backwards.
    if (!forward && nearStart && s.windowHasPrev && limits.preloadPrevWindow) {
        addRequest(&plan, kPreloadWindowPrev, prevPrio);
    }
    if (nearEnd && !s.windowHasNext && s.hasNextChapter && limits.preloadNextChapter) {
        addRequest(&plan, kPreloadChapterNext, kPrioPreloadNextChapter);
    }
    return plan;
}

RenderScheduler::RenderScheduler()
    : m_profile(kProfileBalanced)
    , m_limits(profileLimits(kProfileBalanced))
    , m_nextId(0)
    , m_nextSeq(0)
{
}

void RenderScheduler::setProfile(PerformanceProfile profile)
{
    m_profile = profile;
    m_limits = profileLimits(profile);
}

std::size_t RenderScheduler::visibleCount() const
{
    return m_tasks.size() - speculativeCount();
}

std::size_t RenderScheduler::speculativeCount() const
{
    std::size_t n = 0;
    for (std::size_t i = 0; i < m_tasks.size(); ++i) {
        if (isSpeculativePriority(m_tasks[i].priority)) {
            ++n;
        }
    }
    return n;
}

std::size_t RenderScheduler::countAt(int priority) const
{
    std::size_t n = 0;
    for (std::size_t i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks[i].priority == priority) {
            ++n;
        }
    }
    return n;
}

void RenderScheduler::removeAt(std::size_t index, std::vector<unsigned long> *dropped)
{
    if (dropped) {
        dropped->push_back(m_tasks[index].id);
    }
    m_tasks.erase(m_tasks.begin() + static_cast<std::ptrdiff_t>(index));
}

std::size_t RenderScheduler::findVictim() const
{
    // The least urgent speculative task, the oldest among equals.
    std::size_t victim = m_tasks.size();
    for (std::size_t i = 0; i < m_tasks.size(); ++i) {
        const SchedulerTask &t = m_tasks[i];
        if (!isSpeculativePriority(t.priority)) {
            continue;
        }
        if (victim == m_tasks.size() || t.priority < m_tasks[victim].priority ||
            (t.priority == m_tasks[victim].priority && t.seq < m_tasks[victim].seq)) {
            victim = i;
        }
    }
    return victim;
}

unsigned long RenderScheduler::push(int priority, int session, unsigned long group,
                                    unsigned flags, std::vector<unsigned long> *dropped)
{
    if (priority < kPrioIdle) {
        priority = kPrioIdle;
    }
    if (priority > kPrioInputVisible) {
        priority = kPrioInputVisible;
    }
    if (group != 0) {
        for (std::size_t i = 0; i < m_tasks.size(); ++i) {
            if (m_tasks[i].group == group) {
                removeAt(i, dropped);
                ++m_stats.replaced;
                break;
            }
        }
    }
    const bool speculative = isSpeculativePriority(priority);
    if (speculative && speculativeCount() >= m_limits.maxSpeculativeTasks) {
        const std::size_t victim = findVictim();
        if (victim == m_tasks.size() || m_tasks[victim].priority >= priority) {
            ++m_stats.rejected;
            return 0;
        }
        removeAt(victim, dropped);
        ++m_stats.evicted;
    }
    if (m_tasks.size() >= m_limits.maxQueuedTasks) {
        // Only speculative work may be pushed out, and never by other speculative work.
        const std::size_t victim = speculative ? m_tasks.size() : findVictim();
        if (victim == m_tasks.size()) {
            ++m_stats.rejected;
            return 0;
        }
        removeAt(victim, dropped);
        ++m_stats.evicted;
    }
    SchedulerTask task;
    task.id = ++m_nextId;
    task.priority = priority;
    task.session = session;
    task.group = group;
    task.flags = flags;
    task.seq = ++m_nextSeq;
    m_tasks.push_back(task);
    ++m_stats.pushed;
    if (m_tasks.size() > m_stats.maxDepth) {
        m_stats.maxDepth = m_tasks.size();
    }
    return task.id;
}

bool RenderScheduler::pop(int currentSession, SchedulerTask *out,
                          std::vector<unsigned long> *dropped)
{
    cancelStale(currentSession, dropped);
    if (m_tasks.empty()) {
        return false;
    }
    // A barrier holds back everything that arrived after it.
    unsigned long limitSeq = std::numeric_limits<unsigned long>::max();
    for (std::size_t i = 0; i < m_tasks.size(); ++i) {
        if ((m_tasks[i].flags & kTaskBarrier) != 0 && m_tasks[i].seq < limitSeq) {
            limitSeq = m_tasks[i].seq;
        }
    }
    std::size_t best = m_tasks.size();
    for (std::size_t i = 0; i < m_tasks.size(); ++i) {
        const SchedulerTask &t = m_tasks[i];
        if (t.seq > limitSeq) {
            continue;
        }
        if (best == m_tasks.size() || t.priority > m_tasks[best].priority ||
            (t.priority == m_tasks[best].priority && t.seq < m_tasks[best].seq)) {
            best = i;
        }
    }
    if (best == m_tasks.size()) {
        return false;  // unreachable: the barrier itself always qualifies
    }
    if (out) {
        *out = m_tasks[best];
    }
    m_tasks.erase(m_tasks.begin() + static_cast<std::ptrdiff_t>(best));
    ++m_stats.popped;
    return true;
}

std::size_t RenderScheduler::cancelSpeculative(std::vector<unsigned long> *dropped)
{
    std::size_t n = 0;
    std::size_t i = 0;
    while (i < m_tasks.size()) {
        if (isSpeculativePriority(m_tasks[i].priority)) {
            removeAt(i, dropped);
            ++n;
        } else {
            ++i;
        }
    }
    m_stats.droppedSpeculative += static_cast<unsigned long>(n);
    return n;
}

std::size_t RenderScheduler::cancelStale(int currentSession, std::vector<unsigned long> *dropped)
{
    std::size_t n = 0;
    std::size_t i = 0;
    while (i < m_tasks.size()) {
        if ((m_tasks[i].flags & kTaskKeepWhenStale) == 0 && m_tasks[i].session != currentSession) {
            removeAt(i, dropped);
            ++n;
        } else {
            ++i;
        }
    }
    m_stats.droppedStale += static_cast<unsigned long>(n);
    return n;
}

std::size_t RenderScheduler::clear(std::vector<unsigned long> *dropped)
{
    const std::size_t n = m_tasks.size();
    while (!m_tasks.empty()) {
        removeAt(m_tasks.size() - 1, dropped);
    }
    return n;
}

} // namespace core
} // namespace berryreader

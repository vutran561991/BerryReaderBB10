#ifndef BERRYREADER_CORE_RENDERSCHEDULER_H
#define BERRYREADER_CORE_RENDERSCHEDULER_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).
// The priority queue that orders the native reader's background work
// (visible layout/render and input before speculative preloading), the Eco/Balanced profile
// and the preload planner. The scheduler is a plain data structure: it owns no thread, takes no
// lock and reads no clock. The platform worker pool (src/platform/nativeworkerpool.*) wraps it
// in a mutex and runs the tasks one at a time, so nothing here ever waits or spins.

#include <cstddef>
#include <string>
#include <vector>

namespace berryreader {
namespace core {

/**
 * Task priority; a larger value runs first. Everything from kPrioLayoutVisible up is "visible"
 * work (the page the reader is looking at or the input that changes it); everything below is
 * speculative and may be cancelled at any time.
 */
enum TaskPriority {
    kPrioIdle = 0,
    kPrioPreloadNextChapter = 1,
    kPrioPreloadPrev = 2,
    kPrioPreloadNext = 3,
    kPrioLayoutVisible = 4,
    kPrioInputVisible = 5
};

/** Number of distinct priorities (array size for per-priority counters). */
const int kPriorityCount = 6;

/** True for the speculative priorities (preloads and idle work). */
bool isSpeculativePriority(int priority);

/** Short English name of a priority for logs ("input-visible"), or "unknown". */
const char *priorityName(int priority);

/** The user-facing performance profile (`reader.performanceProfile`). */
enum PerformanceProfile {
    kProfileBalanced = 0,  ///< Default: preload around the page, animate scroll steps.
    kProfileEco = 1        ///< Less preloading and no slide animation (battery and heat).
};

/** "eco" gives kProfileEco, anything else (including empty) kProfileBalanced. */
PerformanceProfile profileFromText(const std::string &text);

/** "balanced" or "eco". */
const char *profileName(PerformanceProfile profile);

/**
 * What a profile allows. These are bounds, not targets: nothing here makes the reader do
 * more work than it needs. A global CPU/thermal governor (resourcegovernor.h) is not modelled here.
 */
struct ProfileLimits {
    ProfileLimits()
        : preloadAheadPages(1), preloadBehindPages(1), preloadNextWindow(true),
          preloadPrevWindow(true), preloadNextChapter(true), slideAnimation(true),
          maxQueuedTasks(32), maxSpeculativeTasks(4)
    {
    }

    int preloadAheadPages;         ///< Rendered frames kept ready after the current page.
    int preloadBehindPages;        ///< Rendered frames kept ready before the current page.
    bool preloadNextWindow;        ///< Lay out the next chunk window near the end of this one.
    bool preloadPrevWindow;        ///< Lay out the previous chunk window when reading backwards.
    bool preloadNextChapter;       ///< Lay out the start of the next chapter near the chapter end.
    bool slideAnimation;           ///< Animate scroll-mode page steps.
    std::size_t maxQueuedTasks;    ///< Queue capacity (all priorities).
    std::size_t maxSpeculativeTasks;  ///< Most queued speculative tasks.
};

/** Limits of a profile (balanced: 1 page each way, everything on; eco: 1 page ahead only). */
ProfileLimits profileLimits(PerformanceProfile profile);

/**
 * Whether a page step is animated (slid) instead of jumping at once: only in scroll mode, only
 * when the user turned the smooth page step on (default off) and only when the profile allows
 * animations (Eco never does, even with the toggle on).
 */
bool slideAnimationAllowed(PerformanceProfile profile, bool userToggle, bool pagedMode);

/** What speculative work could be done for the page on screen. */
enum PreloadKind {
    kPreloadPageNext = 0,    ///< Render the next page's frame.
    kPreloadPagePrev,        ///< Render the previous page's frame.
    kPreloadWindowNext,      ///< Read and lay out the next chunk window.
    kPreloadWindowPrev,      ///< Read and lay out the previous chunk window.
    kPreloadChapterNext,     ///< Read and lay out the start of the next chapter.
    kPreloadKindCount
};

/** Short English name of a preload kind for logs, or "unknown". */
const char *preloadKindName(int kind);

/** Pages left within this many of an end make the neighbouring window worth preparing. */
const int kPreloadEdgePages = 2;

/** The reader state the planner looks at (everything is a count or a flag, no book data). */
struct PreloadSituation {
    PreloadSituation()
        : paged(true), lastDir(1), pagesAfter(0), pagesBefore(0), windowHasNext(false),
          windowHasPrev(false), hasNextChapter(false)
    {
    }

    bool paged;            ///< Page mode (frames can be preloaded) or scroll mode.
    int lastDir;           ///< Direction of the last move: < 0 backwards, otherwise forwards.
    long pagesAfter;       ///< Pages (screens) left after the current one inside the laid-out window.
    long pagesBefore;      ///< Pages (screens) before the current one inside the laid-out window.
    bool windowHasNext;    ///< Another chunk window follows this one in the chapter.
    bool windowHasPrev;    ///< Another chunk window precedes this one in the chapter.
    bool hasNextChapter;   ///< A chapter follows the current one.
};

/** One wanted preload. */
struct PreloadRequest {
    PreloadRequest() : kind(kPreloadPageNext), priority(kPrioPreloadNext) {}
    PreloadRequest(int k, int p) : kind(k), priority(p) {}

    int kind;      ///< A PreloadKind.
    int priority;  ///< The TaskPriority to queue it with.
};

/** The preloads wanted now, most urgent first. */
struct PreloadPlan {
    PreloadPlan() : count(0) {}

    PreloadRequest items[kPreloadKindCount];
    int count;
};

/**
 * Decides which speculative work is worth queueing. The direction of the last move gives its
 * side the higher priority (next before previous when reading forwards, the other way round
 * when reading backwards); the next chapter always comes last. Nothing is wanted for a side
 * the profile switches off or that has nothing to show.
 */
PreloadPlan planPreload(const ProfileLimits &limits, const PreloadSituation &situation);

/** A queued unit of work: an id the pool maps to its job, plus ordering data. */
struct SchedulerTask {
    SchedulerTask() : id(0), priority(0), session(0), group(0), flags(0), seq(0) {}

    unsigned long id;        ///< Never 0 for a real task.
    int priority;            ///< A TaskPriority.
    int session;             ///< Ticket of the book session the task was created for.
    unsigned long group;     ///< Non-zero: a newer task of the same group replaces this one.
    unsigned flags;          ///< kTaskKeepWhenStale | kTaskBarrier.
    unsigned long seq;       ///< Arrival order; smaller is older.
};

/** The task still matters after its session ended (a style change, closing a book). */
const unsigned kTaskKeepWhenStale = 1U;
/**
 * No later task may overtake this one (opening a book or chapter): everything queued after a
 * barrier waits for it, whatever its priority.
 */
const unsigned kTaskBarrier = 2U;

/** Counters of what the scheduler did (diagnostics and self-tests). */
struct SchedulerStats {
    SchedulerStats()
        : pushed(0), popped(0), replaced(0), rejected(0), droppedStale(0), droppedSpeculative(0),
          evicted(0), maxDepth(0)
    {
    }

    unsigned long pushed;
    unsigned long popped;
    unsigned long replaced;            ///< Replaced by a newer task of the same group.
    unsigned long rejected;            ///< Refused: queue or speculative cap full.
    unsigned long droppedStale;        ///< Removed because their session ended.
    unsigned long droppedSpeculative;  ///< Removed by cancelSpeculative().
    unsigned long evicted;             ///< Speculative tasks pushed out by a more urgent one.
    std::size_t maxDepth;              ///< Largest queue length seen.
};

/**
 * Bounded priority queue of task ids. The most urgent task pops first, the oldest first among
 * equals. A task of a finished session is dropped instead of popped (unless it is flagged
 * kTaskKeepWhenStale). Every method that removes tasks appends their ids to `dropped` so the
 * caller can free what it attached to them.
 *
 * Not thread safe: the owner serialises access.
 */
class RenderScheduler
{
public:
    /** Balanced limits. */
    RenderScheduler();

    /** Switches the profile; queued tasks stay (the new caps apply to the next push). */
    void setProfile(PerformanceProfile profile);
    PerformanceProfile profile() const { return m_profile; }
    const ProfileLimits &limits() const { return m_limits; }

    /**
     * Queues a task.
     *
     * A task with a non-zero `group` replaces any queued task of that group. A speculative task
     * is refused when the speculative cap is full and nothing less urgent can make room; any
     * task is refused when the queue is full and no speculative task can make room (visible
     * work is never evicted).
     *
     * @param priority a TaskPriority (clamped)
     * @param session  ticket of the book session the task belongs to
     * @param group    0 for none
     * @param flags    kTaskKeepWhenStale and/or kTaskBarrier
     * @param dropped  receives ids of tasks removed to make room or replaced (may be null)
     * @return the new task id, or 0 when refused
     */
    unsigned long push(int priority, int session, unsigned long group, unsigned flags,
                       std::vector<unsigned long> *dropped);

    /**
     * Takes the task to run next: stale tasks are dropped first, then the most urgent task
     * that no barrier holds back.
     * @param currentSession the session that is current now
     * @return false when nothing is runnable
     */
    bool pop(int currentSession, SchedulerTask *out, std::vector<unsigned long> *dropped);

    /** Removes every speculative task. @return how many */
    std::size_t cancelSpeculative(std::vector<unsigned long> *dropped);

    /** Removes every task of an ended session (except kTaskKeepWhenStale). @return how many */
    std::size_t cancelStale(int currentSession, std::vector<unsigned long> *dropped);

    /** Removes everything (shutdown). @return how many */
    std::size_t clear(std::vector<unsigned long> *dropped);

    std::size_t size() const { return m_tasks.size(); }
    /** Queued tasks at or above kPrioLayoutVisible. */
    std::size_t visibleCount() const;
    /** Queued tasks below kPrioLayoutVisible. */
    std::size_t speculativeCount() const;
    /** Queued tasks of one priority. */
    std::size_t countAt(int priority) const;
    const SchedulerStats &stats() const { return m_stats; }

private:
    std::size_t findVictim() const;
    void removeAt(std::size_t index, std::vector<unsigned long> *dropped);

    PerformanceProfile m_profile;
    ProfileLimits m_limits;
    std::vector<SchedulerTask> m_tasks;
    unsigned long m_nextId;
    unsigned long m_nextSeq;
    SchedulerStats m_stats;
};

} // namespace core
} // namespace berryreader

#endif

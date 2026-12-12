#ifndef BERRYREADER_DEVTOOLS_SELFTESTSTRESSPARTS_H
#define BERRYREADER_DEVTOOLS_SELFTESTSTRESSPARTS_H

// Debug builds only (BR_DEVTOOLS). Shared pieces of the stress self-test.

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantMap>
#include <QtCore/QWaitCondition>

#include "core/renderdiag.h"
#include "platform/nativereaderengine.h"
#include "platform/nativeworkerpool.h"
#include "platform/sessiontoken.h"

class BbifStore;
class PerfProbe;

/** A synthetic book on disk: what NativeReaderEngine::openBook needs. */
struct StressBook {
    QString bookId;
    QString generation;
    QStringList chapterHrefs;
};

/**
 * Receives the frames the engine emits (direct connection, so on the worker thread) and keeps the
 * last position. Only numbers and the generation id are kept, never page pixels or text.
 */
class StressFrameSink : public QObject
{
    Q_OBJECT

public:
    struct Frame {
        Frame() : page(0), pages(0), spine(0), blockId(0), codepoint(0), damaged(false) {}
        int page;
        int pages;
        int spine;
        qulonglong blockId;
        qulonglong codepoint;
        QString generation;
        bool damaged;
        /** Edge the move hit: "none", "start" or "end" (what ReadingSession::onMoved reacts to). */
        QString edge;
    };

    StressFrameSink() : m_count(0), m_failCount(0) {}
    /** Frames received so far. */
    int count() const;
    Frame last() const;
    /** Open failures received so far (NativeReaderEngine::openFailed). */
    int failCount() const;
    /** Reason of the last open failure (an engine message, never book text); empty if none. */
    QString lastFailure() const;
    /** Waits until count() exceeds `previous`. @return false on timeout */
    bool waitForFrame(int previous, int timeoutMs);

public Q_SLOTS:
    void onFrame(int token, const QByteArray &rgbaPixels, const QVariantMap &meta);
    void onOpenFailed(int token, const QString &reason);

private:
    mutable QMutex m_mutex;
    QWaitCondition m_cond;
    Frame m_last;
    int m_count;
    int m_failCount;
    QString m_failReason;
};

/** One worker pool + engine + frame sink, the same wiring NativeReaderViewport uses. */
class StressRig
{
public:
    StressRig(const QString &root, int width, int height);
    ~StressRig();

    /** Starts a new session and queues the open of a book (barrier job). @return false when refused */
    bool queueOpen(const StressBook &book);
    /** queueOpen() and wait for the first frame. */
    bool open(const StressBook &book, int timeoutMs);
    /** Queues one page step in the current session. */
    void queueMove(int dir);
    /** Queues a style change from a style map (see styleMap()). */
    void queueStyle(const QVariantMap &style);
    /** Applies a style and waits for its frame and for the queue to drain. */
    bool applyStyle(const QVariantMap &style, int timeoutMs);
    /** Waits for every queued job, preloads included. */
    bool idle(int timeoutMs) { return pool.waitForIdle(timeoutMs); }
    /**
     * Page step; returns the microseconds until its frame was emitted, or -1 on timeout.
     * Like ReadingSession::onMoved, a step past the edge of the chapter then opens the next
     * (or previous) chapter, which is not part of the returned time. At the first or last chapter
     * of the book the step stays at the edge.
     */
    long long timedMove(int dir, int timeoutMs);
    /**
     * Emulates ReadingSession::goToNeighbour: opens `spine` through the engine's chapter-open
     * slot (on its last page when `atEnd`) and waits for its frame.
     */
    bool openChapter(int spine, bool atEnd, int timeoutMs);

    SessionToken session;
    NativeWorkerPool pool;
    NativeReaderEngine engine;
    StressFrameSink sink;
    /** Chapters of the book opened last (0 before the first open). */
    int chapterCount;
};

/** The style map NativeReaderEngine::setStyle takes, with the given changes to the defaults. */
QVariantMap styleMap(int fontSize, const char *theme, bool paged);

/** Elapsed microseconds of a started timer. */
inline long long micros(const QElapsedTimer &t) { return t.nsecsElapsed() / 1000; }

/**
 * Parts of the stress run that need the engine; each returns an empty string on success or the
 * reason of the first failure and appends measured facts to `notes`.
 */
QString stressTurns(const QString &root, const StressBook &big, PerfProbe *perf,
                    berryreader::core::RenderDiag *diag, QStringList *notes);
QString stressReflow(const QString &root, const StressBook &big, QStringList *notes);
QString stressSwitches(const QString &root, const StressBook &a, const StressBook &b,
                       PerfProbe *perf, QStringList *notes);
QString stressRecovery(const QString &root, const StressBook &big, QStringList *notes);

/** Layout-only parts (no engine): begin/middle/end window timing, a huge paragraph, the fixtures. */
QString stressPositions(const BbifStore &store, PerfProbe *perf, QStringList *notes);
QString stressHuge(PerfProbe *perf, QStringList *notes);
QString stressFixtures(QStringList *notes);

#endif

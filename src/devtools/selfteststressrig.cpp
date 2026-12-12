#include "selfteststressparts.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QMutexLocker>

#include "core/readercommand.h"
#include "core/renderscheduler.h"

namespace core = berryreader::core;

int StressFrameSink::count() const
{
    QMutexLocker lock(&m_mutex);
    return m_count;
}

StressFrameSink::Frame StressFrameSink::last() const
{
    QMutexLocker lock(&m_mutex);
    return m_last;
}

int StressFrameSink::failCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_failCount;
}

QString StressFrameSink::lastFailure() const
{
    QMutexLocker lock(&m_mutex);
    return m_failReason;
}

void StressFrameSink::onOpenFailed(int token, const QString &reason)
{
    Q_UNUSED(token);
    QMutexLocker lock(&m_mutex);
    m_failReason = reason;
    ++m_failCount;
}

bool StressFrameSink::waitForFrame(int previous, int timeoutMs)
{
    QMutexLocker lock(&m_mutex);
    QElapsedTimer waited;
    waited.start();
    while (m_count <= previous) {
        const qint64 left = timeoutMs - waited.elapsed();
        if (left <= 0 || !m_cond.wait(&m_mutex, static_cast<unsigned long>(left))) {
            return m_count > previous;
        }
    }
    return true;
}

void StressFrameSink::onFrame(int token, const QByteArray &rgbaPixels, const QVariantMap &meta)
{
    Q_UNUSED(token);
    Q_UNUSED(rgbaPixels);
    QMutexLocker lock(&m_mutex);
    m_last.page = meta.value("page").toInt();
    m_last.pages = meta.value("pages").toInt();
    m_last.spine = meta.value("spineIndex").toInt();
    m_last.blockId = meta.value("blockId").toULongLong();
    m_last.codepoint = meta.value("codepointOffset").toULongLong();
    m_last.generation = meta.value("generation").toString();
    m_last.damaged = meta.value("damaged", true).toBool();
    m_last.edge = meta.value("edge").toString();
    ++m_count;
    m_cond.wakeAll();
}

StressRig::StressRig(const QString &root, int width, int height)
    : session(1)
    , pool(&session)
    , engine(root, QCoreApplication::applicationDirPath() + "/assets/fonts", &session)
    , chapterCount(0)
{
    engine.setWorkerPool(&pool);
    pool.start(QThread::NormalPriority);
    engine.moveToThread(&pool);
    QObject::connect(&engine, SIGNAL(openFailed(int, QString)), &sink,
                     SLOT(onOpenFailed(int, QString)), Qt::DirectConnection);
    // Direct: the sink runs on the engine thread and only stores numbers under its mutex.
    QObject::connect(&engine, SIGNAL(frameRendered(int, QByteArray, QVariantMap)), &sink,
                     SLOT(onFrame(int, QByteArray, QVariantMap)), Qt::DirectConnection);
    const int t = session.current();
    pool.submit(new SlotCallJob(&engine, "setViewportSize", t, width, height),
                core::kPrioLayoutVisible, t, kGroupViewport, core::kTaskKeepWhenStale);
}

StressRig::~StressRig()
{
    // Joins the worker first, so the engine is never destroyed while it still runs a job.
    pool.stopAndWait();
    engine.shutdown();
}

bool StressRig::queueOpen(const StressBook &book)
{
    const int t = session.advance();
    chapterCount = book.chapterHrefs.size();
    QVariantMap params;
    params.insert("bookId", book.bookId);
    params.insert("generation", book.generation);
    params.insert("chapterHrefs", book.chapterHrefs);
    params.insert("spineIndex", 0);
    return pool.submit(new SlotCallJob(&engine, "openBook", t, QVariant(params)),
                       core::kPrioLayoutVisible, t, 0, core::kTaskBarrier) != 0;
}

bool StressRig::open(const StressBook &book, int timeoutMs)
{
    const int before = sink.count();
    return queueOpen(book) && sink.waitForFrame(before, timeoutMs);
}

void StressRig::queueMove(int dir)
{
    const int t = session.current();
    pool.submit(new SlotCallJob(&engine, "move", t, dir), core::kPrioInputVisible, t);
}

void StressRig::queueStyle(const QVariantMap &style)
{
    const int t = session.current();
    pool.submit(new SlotCallJob(&engine, "setStyle", t, QVariant(style)),
                core::kPrioLayoutVisible, t);
}

bool StressRig::applyStyle(const QVariantMap &style, int timeoutMs)
{
    const int before = sink.count();
    queueStyle(style);
    return sink.waitForFrame(before, timeoutMs) && idle(timeoutMs);
}

bool StressRig::openChapter(int spine, bool atEnd, int timeoutMs)
{
    const int before = sink.count();
    const int t = session.advance();
    QVariantMap params;
    params.insert("spineIndex", spine);
    params.insert("hasRestore", false);
    params.insert("atEnd", atEnd);
    params.insert("fragment", QString());
    if (pool.submit(new SlotCallJob(&engine, "goToChapter", t, QVariant(params)),
                    core::kPrioLayoutVisible, t, 0, core::kTaskBarrier) == 0) {
        return false;
    }
    return sink.waitForFrame(before, timeoutMs);
}

long long StressRig::timedMove(int dir, int timeoutMs)
{
    const int before = sink.count();
    QElapsedTimer clock;
    clock.start();
    queueMove(dir);
    if (!sink.waitForFrame(before, timeoutMs)) {
        return -1;
    }
    const long long us = micros(clock);
    // The session turns an edge of the chapter into the neighbour chapter; the engine does not.
    const StressFrameSink::Frame f = sink.last();
    if (f.edge == QLatin1String("end") && f.spine + 1 < chapterCount) {
        if (!openChapter(f.spine + 1, false, timeoutMs)) {
            return -1;
        }
    } else if (f.edge == QLatin1String("start") && f.spine > 0) {
        if (!openChapter(f.spine - 1, true, timeoutMs)) {
            return -1;
        }
    }
    return us;
}

QVariantMap styleMap(int fontSize, const char *theme, bool paged)
{
    const core::ReaderStyle def;
    QVariantMap map;
    map.insert("fontSize", fontSize);
    map.insert("lineHeightPct", def.lineHeightPct);
    map.insert("marginPx", def.marginPx);
    map.insert("align", QString::fromLatin1(def.align.c_str()));
    map.insert("paper", QString::fromLatin1(theme));  // legacy ids are mapped by the engine
    map.insert("paged", paged);
    return map;
}

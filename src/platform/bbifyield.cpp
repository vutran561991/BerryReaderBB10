#include "bbifyield.h"

#include <QtCore/QMutexLocker>

using berryreader::core::kYieldCancel;
using berryreader::core::kYieldWait;

bool bbifStopped(const QAtomicInt *cancel, IBbifProgressSink *sink)
{
    if (cancel && int(*cancel) != 0) {
        return true;
    }
    return sink != 0 && !sink->waitIfPaused(cancel);
}

BbifPauseSink::BbifPauseSink()
    : m_waiting(false)
{
#ifdef BR_DEVTOOLS
    m_clock.start();
#endif
}

void BbifPauseSink::pause()
{
    QMutexLocker lock(&m_mutex);
    m_gate.requestPause();
    m_attention = 1;
}

void BbifPauseSink::resume()
{
    QMutexLocker lock(&m_mutex);
    m_gate.resume();
    if (!m_gate.isCancelled()) {
        m_attention = 0;
    }
    m_wake.wakeAll();
}

void BbifPauseSink::cancel()
{
    QMutexLocker lock(&m_mutex);
    m_gate.cancel();
    m_attention = 1;
    m_wake.wakeAll();
}

bool BbifPauseSink::isPaused() const
{
    QMutexLocker lock(&m_mutex);
    return m_gate.isPaused();
}

bool BbifPauseSink::isCancelled() const
{
    QMutexLocker lock(&m_mutex);
    return m_gate.isCancelled();
}

unsigned long BbifPauseSink::pauseCount() const
{
    QMutexLocker lock(&m_mutex);
    return m_gate.pauseCount();
}

bool BbifPauseSink::isWaiting() const
{
    QMutexLocker lock(&m_mutex);
    return m_waiting;
}

BbifCheckpoint BbifPauseSink::lastCheckpoint() const
{
    QMutexLocker lock(&m_mutex);
    return m_last;
}

void BbifPauseSink::onProgress(const BbifCheckpoint &checkpoint)
{
    QMutexLocker lock(&m_mutex);
    m_last = checkpoint;
}

#ifdef BR_DEVTOOLS
void BbifPauseSink::beginExternalWait()
{
    m_gaps.onWaitBegin(static_cast<long long>(m_clock.nsecsElapsed() / 1000));
}

void BbifPauseSink::endExternalWait()
{
    m_gaps.onWaitEnd(static_cast<long long>(m_clock.nsecsElapsed() / 1000));
}
#endif

bool BbifPauseSink::waitIfPaused(const QAtomicInt *cancel)
{
#ifdef BR_DEVTOOLS
    const long long nowUs = static_cast<long long>(m_clock.nsecsElapsed() / 1000);
#endif
    // Lock-free fast path: the builder reaches this point very often (per text line, per chunk).
    if (int(m_attention) == 0) {
#ifdef BR_DEVTOOLS
        m_gaps.onYield(nowUs);
#endif
        return !(cancel && int(*cancel) != 0);
    }

    QMutexLocker lock(&m_mutex);
    if (m_gate.poll() == kYieldWait && !(cancel && int(*cancel) != 0)) {
#ifdef BR_DEVTOOLS
        m_gaps.onWaitBegin(nowUs);
#endif
        m_waiting = true;
        while (m_gate.poll() == kYieldWait && !(cancel && int(*cancel) != 0)) {
            m_wake.wait(&m_mutex, kWakeMs);
        }
        m_waiting = false;
#ifdef BR_DEVTOOLS
        m_gaps.onWaitEnd(static_cast<long long>(m_clock.nsecsElapsed() / 1000));
#endif
    }
#ifdef BR_DEVTOOLS
    else {
        m_gaps.onYield(nowUs);
    }
#endif
    return m_gate.poll() != kYieldCancel && !(cancel && int(*cancel) != 0);
}

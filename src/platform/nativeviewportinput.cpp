// Input, animation and scheduling plumbing of NativeReaderViewport (UI thread;
// split from nativereaderviewport.cpp to keep each translation unit small).
//
// Flow of one input: move()/scrollBy() -> core::InputCoalescer -> pumpInput() sends at most one
// input job to the worker pool; when its frame is shown and the job reports finished, the next
// command is taken. While the worker is busy the scroll deltas that arrive merge into one, and
// page steps queue in order (never merged, never dropped unless the bounded queue is full).
#include "nativereaderviewport.h"

#include <QtCore/QDebug>

#include "governorcontrol.h"
#include "nativereaderengine.h"

namespace core = berryreader::core;

unsigned long NativeReaderViewport::submitCommand(const char *slot, int priority,
                                                  const QVariant &a0, const QVariant &a1,
                                                  const QVariant &a2, unsigned long group,
                                                  unsigned flags, int tag)
{
    SlotCallJob *job = new SlotCallJob(m_engine, slot, a0, a1, a2);
    job->setTag(tag);
    // The pool owns the job from here on (and deletes it when it refuses it).
    return m_pool.submit(job, priority, m_token, group, flags);
}

void NativeReaderViewport::resetInput()
{
    // A new session: waiting input belonged to the old page, and the old input job (if any)
    // is dropped by the pool as stale, so it will never report back.
    m_input.clear();
    m_anim.cancel();
    m_animTimer.stop();
    m_inputInFlight = false;
    m_inFlightTag = 0;
#ifdef BR_DEVTOOLS
    m_latency.clear();
#endif
    m_slideInputMs = -1;
    m_slideFirstTick = false;
}

void NativeReaderViewport::pumpInput()
{
    if (m_inputInFlight || !m_pageReady) {
        return;
    }
    core::InputCommand cmd;
    if (!m_input.pop(&cmd)) {
        return;
    }
    // Tags are 1..: 0 means "no notification" to the pool.
    m_nextInputTag = (m_nextInputTag % 1000000) + 1;
    const int tag = m_nextInputTag;
    const char *slot = cmd.kind == core::kInputStep ? "move" : "scrollBy";
    // The tag rides to the engine and back on the frame, so the sample belongs to this input.
    const unsigned long id = submitCommand(slot, core::kPrioInputVisible, m_token, cmd.value,
                                           tag, 0, 0, tag);
    if (id == 0) {
        // Refused (queue full): keep the command and retry when the next job finishes, so a
        // page step is never lost. A merged scroll and a step are put back in order at the front.
        qWarning() << "[native] input job refused by the worker queue; kept for retry";
        m_input.pushFront(cmd);
        return;
    }
    m_inputInFlight = true;
    m_inFlightTag = tag;
#ifdef BR_DEVTOOLS
    // The clock starts when the input was received (queue wait included), not when it was sent.
    m_latency.sent(tag, cmd.receivedMs);
#endif
}

void NativeReaderViewport::onJobFinished(int tag)
{
    if (tag != m_inFlightTag) {
        return;  // a job of an earlier session
    }
    m_inputInFlight = false;
    m_inFlightTag = 0;
    pumpInput();
}

void NativeReaderViewport::move(int dir)
{
    if (!m_pageReady) {
        return;
    }
    // The viewport input path feeds the resource governor: a page turn pauses the queue briefly.
    GovernorControl::instance().notePageTurn();
    // Off by default (the animation can lag): without the user's toggle a step is an immediate
    // jump with no timer. Eco never animates.
    const bool slide = core::slideAnimationAllowed(m_profile, m_smoothPageStep, m_style.paged);
    if (slide) {
        startSlide(dir);
        return;
    }
    if (!m_input.pushStep(dir, m_clock.elapsed())) {
        // Only when more than kMaxQueuedInputCommands steps wait: the worker is far behind.
        qWarning() << "[native] page step refused: input queue full";
        return;
    }
    pumpInput();
}

void NativeReaderViewport::scrollBy(int deltaY)
{
    if (!m_pageReady || deltaY == 0) {
        return;
    }
    GovernorControl::instance().noteScroll();   // scrolling pauses the processing queue's governor
    if (m_anim.active()) {
        // A finger takes over from a running slide: what is left of the slide lands first, so
        // the page step the user asked for is not lost, and the superseded animation ends now.
        m_input.pushScroll(m_anim.finish());
        m_animTimer.stop();
    }
    m_input.pushScroll(deltaY, m_clock.elapsed());
    pumpInput();
}

void NativeReaderViewport::startSlide(int dir)
{
    // The same distance NativeReaderEngine::move() scrolls for a step: 90% of the viewport.
    const int step = (m_viewHeight * 9) / 10;
    const int distance = (dir < 0 ? -1 : 1) * (step > 20 ? step : 20);
    if (!m_anim.active()) {
        // The sample of a slide is taken from this input to the first frame that moves; the
        // slide's own length (and its later frames) is not input latency.
        m_slideInputMs = m_clock.elapsed();
        m_slideFirstTick = true;
    }
    m_anim.start(distance, m_clock.elapsed());
    if (!m_animTimer.isActive()) {
        m_animTimer.start();   // runs only until the slide has finished
    }
}

void NativeReaderViewport::onAnimationTick()
{
    const int delta = m_anim.advance(m_clock.elapsed());
    if (delta != 0) {
        m_input.pushScroll(delta, m_slideFirstTick ? m_slideInputMs : -1);
        m_slideFirstTick = false;
        pumpInput();
    }
    if (!m_anim.active()) {
        m_animTimer.stop();
    }
}

void NativeReaderViewport::setSmoothPageStep(bool on)
{
    if (on == m_smoothPageStep) {
        return;
    }
    m_smoothPageStep = on;
    if (!on && m_anim.active()) {
        // Turned off in the middle of a slide: land at once instead of leaving it half done.
        m_input.pushScroll(m_anim.finish());
        m_animTimer.stop();
        pumpInput();
    }
}

void NativeReaderViewport::setPerformanceProfile(const QString &profile)
{
    const core::PerformanceProfile next = core::profileFromText(
        std::string(profile.toLatin1().constData()));
    if (next == m_profile) {
        return;
    }
    m_profile = next;
    m_pool.setProfile(next);
    if (!core::slideAnimationAllowed(next, m_smoothPageStep, false) && m_anim.active()) {
        // Eco does not animate: a running slide lands at once.
        m_input.pushScroll(m_anim.finish());
        m_animTimer.stop();
        pumpInput();
    }
    qDebug() << "[native] performance profile" << core::profileName(next);
}

QString NativeReaderViewport::performanceProfile() const
{
    return QString::fromLatin1(core::profileName(m_profile));
}

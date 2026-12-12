#include "inputcontroller.h"

#include <QtCore/QDebug>
#include <bb/cascades/ActionMenuVisualState>
#include <bb/cascades/Page>

#include "governorcontrol.h"
#include "platform/ireaderviewport.h"
#include "volumekeys.h"

namespace core = berryreader::core;

InputController::InputController(IReaderViewport *viewport, VolumeKeys *volumeKeys, QObject *parent)
    : QObject(parent)
    , m_viewport(viewport)
    , m_viewportObj(viewport ? viewport->asQObject() : 0)
    , m_dialogOpen(false)
    , m_fieldFocused(false)
    , m_wasCaptured(false)
    , m_swipesEnabled(false)
    , m_chromeYield(false)
    , m_touching(false)
    , m_downX(0)
    , m_downY(0)
    , m_downAt(0)
{
    m_clock.start();
    // Connected once for the whole app. VolumeKeys only emits while "Volume keys" is on.
    connect(volumeKeys, SIGNAL(volumeUp()), this, SLOT(onVolumeUp()));
    connect(volumeKeys, SIGNAL(volumeDown()), this, SLOT(onVolumeDown()));
}

bool InputController::dialogOpen() const
{
    return m_dialogOpen;
}

void InputController::setDialogOpen(bool open)
{
    if (open != m_dialogOpen) {
        m_dialogOpen = open;
        refreshCapture();
    }
}

bool InputController::fieldFocused() const
{
    return m_fieldFocused;
}

void InputController::setFieldFocused(bool focused)
{
    if (focused != m_fieldFocused) {
        m_fieldFocused = focused;
        refreshCapture();
    }
}

bool InputController::captured() const
{
    return core::isInputCaptured(readerOnTop(), m_dialogOpen, m_fieldFocused);
}

bool InputController::readerOnTop() const
{
    return !m_reader.isNull() && m_reader == m_top;
}

void InputController::registerReader(QObject *page)
{
    m_reader = page;
    refreshCapture();
}

void InputController::unregisterReader(QObject *page)
{
    // A page destroyed after the next one registered must not unregister the new one.
    if (m_reader == page) {
        m_reader = 0;
        m_chromeYield = false;
    }
    refreshCapture();
}

bool InputController::isActionMenuOpen(QObject *page) const
{
    const bb::cascades::Page *p = qobject_cast<bb::cascades::Page *>(page);
    return p != 0 && p->actionMenuVisualState() != bb::cascades::ActionMenuVisualState::Hidden;
}

void InputController::setTopPage(QObject *page)
{
    m_top = page;
    // The page on top is the resource governor's context (library idle, reading, settings).
    GovernorControl::instance().setTopPage(page ? page->objectName() : QString());
    refreshCapture();
}

void InputController::setControlMap(const core::ControlMap &map)
{
    m_map = map;
    // A key held while the mapping changes must not repeat the old action.
    m_gate.reset();
}

void InputController::setChromeYield(bool yield)
{
    m_chromeYield = yield;
}

void InputController::setSwipesEnabled(bool enabled)
{
    m_swipesEnabled = enabled;
    qDebug() << "[input] swipes enabled:" << enabled;
}

void InputController::refreshCapture()
{
    const bool now = captured();
    if (now == m_wasCaptured) {
        return;
    }
    m_wasCaptured = now;
    // A key held while the reader loses the input must not leave a stuck state behind.
    m_gate.reset();
    m_touching = false;
    qDebug() << "[input] captured:" << now;
    emit captureChanged();
}

void InputController::keyPressed(int key, bool shift)
{
    core::ControlInput input = core::ControlSpace;
    if (!core::controlForKey(key, shift, &input)) {
        return;
    }
    const core::ReaderAction action = m_map.actionFor(input);
    if (action == core::ReaderActionNone) {
        return;
    }
    if (!captured()) {
        qDebug() << "[input] key" << key << "ignored: not captured";
        return;
    }
    // Auto-repeat of a held key: only page moves repeat (no chapter skipping, no flicker).
    if (m_gate.isHeld(core::InputSourceSpace) && !core::actionRepeats(action)) {
        return;
    }
    if (m_gate.press(core::InputSourceSpace, m_clock.elapsed())) {
        perform(action, core::InputSourceSpace);
    }
}

void InputController::keyReleased(int key)
{
    if (key == core::kKeySpace) {
        m_gate.release(core::InputSourceSpace);
    }
}

void InputController::onVolumeUp()
{
    onVolume(true);
}

void InputController::onVolumeDown()
{
    onVolume(false);
}

void InputController::onVolume(bool up)
{
    if (!captured()) {
        qDebug() << "[input] volume key ignored: not captured";
        return;
    }
    const core::ReaderAction action = m_map.actionFor(core::controlForVolume(up));
    if (action == core::ReaderActionNone) {
        qDebug() << "[input] volume key: no action";
        return;
    }
    const core::InputSource source = up ? core::InputSourceVolumeUp : core::InputSourceVolumeDown;
    if (m_gate.tap(source, m_clock.elapsed())) {
        perform(action, source);
    }
}

void InputController::touchDown(int x, int y)
{
    m_touching = captured();
    m_downX = x;
    m_downY = y;
    m_downAt = m_clock.elapsed();
}

void InputController::touchUp(int x, int y, int width, int pageX, int pageY)
{
    if (!m_touching) {
        return;
    }
    m_touching = false;
    const core::PointerResult result =
        core::classifyPointer(m_downX, m_downY, x, y, m_clock.elapsed() - m_downAt, width);
    // A link wins over the tap zone under it, even a zone with no action.
    if (result.kind == core::PointerTap && pageX >= 0 && pageY >= 0 && m_viewportObj &&
        m_viewport && m_viewport->hasLinkAt(pageX, pageY)) {
        if (m_gate.tap(core::InputSourceTap, m_clock.elapsed())) {
            qDebug() << "[nav] link from tap";
            m_viewport->followLinkAt(pageX, pageY);
        }
        return;
    }
    // Overlay chrome on screen: any tap only dismisses it (touch zones yield to visible chrome).
    if (m_chromeYield && result.kind == core::PointerTap) {
        if (m_gate.tap(core::InputSourceTap, m_clock.elapsed())) {
            qDebug() << "[nav] chrome from tap (zones yield)";
            emit chromeToggleRequested();
        }
        return;
    }
    const core::ReaderAction action =
        result.hasControl ? m_map.actionFor(result.control) : core::ReaderActionNone;
    if (action == core::ReaderActionNone) {
        return;
    }
    const core::InputSource source =
        result.kind == core::PointerSwipe ? core::InputSourceSwipe : core::InputSourceTap;
    // Swipes stay off until the device check shows what the Passport keyboard sends.
    if (source == core::InputSourceSwipe && !m_swipesEnabled) {
        return;
    }
    if (m_gate.tap(source, m_clock.elapsed())) {
        perform(action, source);
    }
}

void InputController::touchCancel()
{
    m_touching = false;
}

void InputController::perform(core::ReaderAction action, core::InputSource source)
{
    switch (action) {
    case core::ReaderActionPrev:
    case core::ReaderActionNext: {
        const int dir = action == core::ReaderActionPrev ? -1 : 1;
        qDebug() << "[nav] move" << dir << "from" << core::inputSourceName(source);
        if (m_viewportObj && m_viewport) {
            m_viewport->move(dir);
        }
        // Taps and swipes already reach the chrome through their own path; only key paging asks
        // for the hide (chapter steps do not).
        if (source == core::InputSourceSpace || source == core::InputSourceVolumeUp ||
            source == core::InputSourceVolumeDown) {
            emit chromeHideRequested();
        }
        return;
    }
    case core::ReaderActionPrevChapter:
    case core::ReaderActionNextChapter: {
        const int dir = action == core::ReaderActionPrevChapter ? -1 : 1;
        qDebug() << "[nav] chapter" << dir << "from" << core::inputSourceName(source);
        emit chapterStepRequested(dir);
        return;
    }
    case core::ReaderActionToggleChrome:
        qDebug() << "[nav] chrome from" << core::inputSourceName(source);
        emit chromeToggleRequested();
        return;
    case core::ReaderActionNone:
        break;
    }
}

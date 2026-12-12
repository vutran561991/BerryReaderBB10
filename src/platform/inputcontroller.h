#ifndef BERRYREADER_PLATFORM_INPUTCONTROLLER_H
#define BERRYREADER_PLATFORM_INPUTCONTROLLER_H

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>

#include "core/controlmap.h"
#include "core/inputgate.h"
#include "core/inputmap.h"

class IReaderViewport;
class VolumeKeys;

/**
 * Turns input into reader actions (remappable): Space, Shift+Space,
 * volume short presses, the three tap zones and (behind a device check) swipes. Which action
 * an input gives comes from the core::ControlMap that ControlSettings hands over
 * (setControlMap; the default is the built-in mapping), so a change applies to the next input.
 * The mapping and the throttle live in src/core (inputmap, controlmap, inputgate); this class
 * only gathers events and performs the action: a page move through IReaderViewport::move() (a
 * page turn, or a scroll by 90% of the viewport), a chapter step through the
 * chapterStepRequested() signal (ReadingSession), or chromeToggleRequested() (the reader page
 * toggles fullscreen). A held key repeats page moves only (core::actionRepeats).
 *
 * Input is captured only while the reader page is the top page of the NavigationPane and
 * no dialog is open and no text field has focus (core::isInputCaptured). Otherwise events
 * are dropped without a move.
 *
 * One instance lives for the whole app, on the UI thread, and is connected to VolumeKeys
 * once in the constructor. Nothing in a QML scene is connected to the volume signals, so a
 * scene rebuild (language change) cannot leave a dangling or doubled connection; the pages
 * are tracked with QPointer and a destroyed page simply stops counting.
 */
class InputController : public QObject
{
    Q_OBJECT
    /** True while a dialog is open over the reader (QML sets it around every dialog). */
    Q_PROPERTY(bool dialogOpen READ dialogOpen WRITE setDialogOpen NOTIFY captureChanged)
    /** True while a text field has focus (QML sets it from the field's focus). */
    Q_PROPERTY(bool fieldFocused READ fieldFocused WRITE setFieldFocused NOTIFY captureChanged)
    /** True while the reader page is on top and nothing else takes the input. */
    Q_PROPERTY(bool captured READ captured NOTIFY captureChanged)

public:
    /** Connects to the volume key signals. Neither pointer is owned. */
    InputController(IReaderViewport *viewport, VolumeKeys *volumeKeys, QObject *parent = 0);

    bool dialogOpen() const;
    void setDialogOpen(bool open);
    bool fieldFocused() const;
    void setFieldFocused(bool focused);
    bool captured() const;

    /** The reader page announces itself when it is created. Replaces an earlier page. */
    Q_INVOKABLE void registerReader(QObject *page);
    /** The reader page leaves; ignored when another page registered meanwhile. */
    Q_INVOKABLE void unregisterReader(QObject *page);
    /** The NavigationPane reports its top page (0 for an empty stack). */
    Q_INVOKABLE void setTopPage(QObject *page);

    /** A key went down (called from the page's KeyListener). Space and Shift+Space move. */
    Q_INVOKABLE void keyPressed(int key, bool shift);
    /** A key went up: the next press of it counts as a new press. */
    Q_INVOKABLE void keyReleased(int key);

    /** A finger touched the reader (window coordinates, pixels). */
    Q_INVOKABLE void touchDown(int x, int y);
    /**
     * The finger lifted; `width` is the width of the reader area. (`pageX`, `pageY`) is the same
     * point inside the page view, -1 when the finger was not on it. A tap on a link of the page
     * follows the link; anything else may move (tap zone).
     */
    Q_INVOKABLE void touchUp(int x, int y, int width, int pageX, int pageY);
    /** The touch was cancelled (for example a scroll took over). */
    Q_INVOKABLE void touchCancel();

    /**
     * While the reader shows its overlay chrome, touch zones yield: a tap (not on a
     * link) only asks the page to hide the chrome (chromeToggleRequested) and never turns a page.
     * The reader page sets it when the chrome appears or disappears; it is cleared when the page
     * unregisters.
     */
    Q_INVOKABLE void setChromeYield(bool yield);

    /** The action of every input (ControlSettings). Takes effect with the next input. */
    void setControlMap(const berryreader::core::ControlMap &map);

    /**
     * DEVICE CHECK: swipes are off until a Passport keyboard swipe is seen to reach the
     * app as an event. When on, a mostly horizontal touch move
     * turns the page. Off by default: it would otherwise fight the drag that scrolls the page.
     */
    Q_INVOKABLE void setSwipesEnabled(bool enabled);

    /**
     * True when `page` is a Cascades Page whose action menu is not Hidden. QML cannot read the
     * `newActionMenuVisualState` signal argument on SDK 10.3.1 (its enum type is not a registered
     * metatype, so it arrives as undefined); the typed getter is read here instead.
     */
    Q_INVOKABLE bool isActionMenuOpen(QObject *page) const;

Q_SIGNALS:
    void captureChanged();
    /** An input asked for the previous (-1) or next (1) chapter, at its top. */
    void chapterStepRequested(int direction);
    /** An input asked to show or hide the chrome (fullscreen on the reader page). */
    void chromeToggleRequested();
    /** A page was turned with a key (Space or a volume button): hide the chrome (fullscreen). */
    void chromeHideRequested();

private Q_SLOTS:
    void onVolumeUp();
    void onVolumeDown();

private:
    bool readerOnTop() const;
    void refreshCapture();
    void onVolume(bool up);
    void perform(berryreader::core::ReaderAction action, berryreader::core::InputSource source);

    berryreader::core::ControlMap m_map;

    IReaderViewport *m_viewport;
    QPointer<QObject> m_viewportObj;
    QPointer<QObject> m_reader;
    QPointer<QObject> m_top;
    bool m_dialogOpen;
    bool m_fieldFocused;
    bool m_wasCaptured;
    bool m_swipesEnabled;
    bool m_chromeYield;

    berryreader::core::InputGate m_gate;
    QElapsedTimer m_clock;

    bool m_touching;
    int m_downX;
    int m_downY;
    qint64 m_downAt;
};

#endif

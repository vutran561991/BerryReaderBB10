#ifndef BERRYREADER_CORE_CONTROLMAP_H
#define BERRYREADER_CORE_CONTROLMAP_H

// Platform-independent core: standard C++03 only (no Qt, no BB10 headers).

#include <string>

#include "inputmap.h"

namespace berryreader {
namespace core {

/** Stored control text longer than this is damaged: the defaults are used. */
const std::size_t kMaxControlTextBytes = 512;

/** Stable name of an input for storage and QML ("space", "tapLeft", ...); "" when out of range. */
const char *controlInputName(ControlInput input);
/** Input for a stored name; false (input untouched) for an unknown name. */
bool controlInputFromName(const std::string &name, ControlInput *input);

/**
 * Stable name of an action for storage and QML: "none", "prevPage", "nextPage", "prevChapter",
 * "nextChapter", "toggleChrome"; "" when out of range.
 */
const char *readerActionName(ReaderAction action);
/** Action for a stored name; false (action untouched) for an unknown name. */
bool readerActionFromName(const std::string &name, ReaderAction *action);

/**
 * Whether a held key repeats the action (one move per InputGate repeat interval). Only page
 * moves repeat; a held key must not skip chapters or flicker the chrome [GUESS].
 */
bool actionRepeats(ReaderAction action);

/**
 * Which action each input gives ("customizable controls"). Starts with the default
 * mapping (defaultActionFor). Stored as text, one `input=action` pair per input separated by
 * commas, by name, so the order of the enums never matters to stored data.
 */
class ControlMap
{
public:
    /** The default mapping. */
    ControlMap();

    /** Action of `input`; none when out of range. */
    ReaderAction actionFor(ControlInput input) const;

    /** Gives `input` the action. False (nothing changed) when either is out of range. */
    bool set(ControlInput input, ReaderAction action);

    /** True when every input has its default action. */
    bool isDefault() const;

    /** Every input in enum order: "space=nextPage,shiftSpace=prevPage,...". */
    std::string toText() const;

    /**
     * Reads stored text leniently: each known `input=action` pair is applied to the defaults;
     * unknown inputs or actions, empty parts and a missing input keep the default. Text longer
     * than kMaxControlTextBytes is ignored as a whole (the defaults).
     */
    static ControlMap fromText(const std::string &text);

    bool operator==(const ControlMap &other) const;
    bool operator!=(const ControlMap &other) const;

private:
    ReaderAction m_actions[kControlInputCount];
};

} // namespace core
} // namespace berryreader

#endif

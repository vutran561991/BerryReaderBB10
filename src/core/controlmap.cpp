#include "controlmap.h"

namespace berryreader {
namespace core {

namespace {

const char *const kInputNames[kControlInputCount] = {
    "space", "shiftSpace", "volumeUp", "volumeDown", "tapLeft", "tapCentre", "tapRight",
    "swipeLeft", "swipeRight"
};

const char *const kActionNames[kReaderActionCount] = {
    "none", "prevPage", "nextPage", "prevChapter", "nextChapter", "toggleChrome"
};

bool validInput(ControlInput input)
{
    const int value = static_cast<int>(input);
    return value >= 0 && value < kControlInputCount;
}

bool validAction(ReaderAction action)
{
    const int value = static_cast<int>(action);
    return value >= 0 && value < kReaderActionCount;
}

/** Applies one "input=action" part; anything malformed or unknown is skipped. */
void applyPair(const std::string &pair, ControlMap *map)
{
    const std::string::size_type eq = pair.find('=');
    if (eq == std::string::npos) {
        return;
    }
    ControlInput input = ControlSpace;
    ReaderAction action = ReaderActionNone;
    if (controlInputFromName(pair.substr(0, eq), &input) &&
        readerActionFromName(pair.substr(eq + 1), &action)) {
        map->set(input, action);
    }
}

} // namespace

const char *controlInputName(ControlInput input)
{
    return validInput(input) ? kInputNames[input] : "";
}

bool controlInputFromName(const std::string &name, ControlInput *input)
{
    for (int i = 0; i < kControlInputCount; ++i) {
        if (name == kInputNames[i]) {
            *input = static_cast<ControlInput>(i);
            return true;
        }
    }
    return false;
}

const char *readerActionName(ReaderAction action)
{
    return validAction(action) ? kActionNames[action] : "";
}

bool readerActionFromName(const std::string &name, ReaderAction *action)
{
    for (int i = 0; i < kReaderActionCount; ++i) {
        if (name == kActionNames[i]) {
            *action = static_cast<ReaderAction>(i);
            return true;
        }
    }
    return false;
}

bool actionRepeats(ReaderAction action)
{
    return action == ReaderActionPrev || action == ReaderActionNext;
}

ControlMap::ControlMap()
{
    for (int i = 0; i < kControlInputCount; ++i) {
        m_actions[i] = defaultActionFor(static_cast<ControlInput>(i));
    }
}

ReaderAction ControlMap::actionFor(ControlInput input) const
{
    return validInput(input) ? m_actions[input] : ReaderActionNone;
}

bool ControlMap::set(ControlInput input, ReaderAction action)
{
    if (!validInput(input) || !validAction(action)) {
        return false;
    }
    m_actions[input] = action;
    return true;
}

bool ControlMap::isDefault() const
{
    return *this == ControlMap();
}

std::string ControlMap::toText() const
{
    std::string text;
    for (int i = 0; i < kControlInputCount; ++i) {
        if (i > 0) {
            text += ',';
        }
        text += kInputNames[i];
        text += '=';
        text += kActionNames[m_actions[i]];
    }
    return text;
}

ControlMap ControlMap::fromText(const std::string &text)
{
    ControlMap map;
    if (text.size() > kMaxControlTextBytes) {
        return map;
    }
    std::string::size_type start = 0;
    while (start <= text.size()) {
        std::string::size_type end = text.find(',', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        applyPair(text.substr(start, end - start), &map);
        start = end + 1;
    }
    return map;
}

bool ControlMap::operator==(const ControlMap &other) const
{
    for (int i = 0; i < kControlInputCount; ++i) {
        if (m_actions[i] != other.m_actions[i]) {
            return false;
        }
    }
    return true;
}

bool ControlMap::operator!=(const ControlMap &other) const
{
    return !(*this == other);
}

} // namespace core
} // namespace berryreader

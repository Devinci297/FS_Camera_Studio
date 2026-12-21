#include "xp_keys.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace fscs::xplane {

namespace be = host::backend_event;

std::string keyToken(unsigned char vk) {
    if ((vk >= XPLM_VK_A && vk <= XPLM_VK_Z) || (vk >= XPLM_VK_0 && vk <= XPLM_VK_9)) return std::string(1, static_cast<char>(vk));
    if (vk >= XPLM_VK_NUMPAD0 && vk <= XPLM_VK_NUMPAD9) return "VK_NUMPAD" + std::to_string(vk - XPLM_VK_NUMPAD0);
    if (vk >= XPLM_VK_F1 && vk <= XPLM_VK_F24) return "VK_F" + std::to_string(vk - XPLM_VK_F1 + 1);
    switch (vk) {
        case XPLM_VK_LEFT: return "VK_LEFT";
        case XPLM_VK_RIGHT: return "VK_RIGHT";
        case XPLM_VK_UP: return "VK_UP";
        case XPLM_VK_DOWN: return "VK_DOWN";
        case XPLM_VK_SPACE: return "VK_SPACE";
        case XPLM_VK_RETURN: case XPLM_VK_ENTER: case XPLM_VK_NUMPAD_ENT: return "VK_RETURN";
        case XPLM_VK_TAB: return "VK_TAB";
        case XPLM_VK_BACK: return "VK_BACK";
        case XPLM_VK_INSERT: return "VK_INSERT";
        case XPLM_VK_DELETE: return "VK_DELETE";
        case XPLM_VK_HOME: return "VK_HOME";
        case XPLM_VK_END: return "VK_END";
        case XPLM_VK_PRIOR: return "VK_PRIOR";
        case XPLM_VK_NEXT: return "VK_NEXT";
        case XPLM_VK_MULTIPLY: return "VK_MULTIPLY";
        case XPLM_VK_ADD: return "VK_ADD";
        case XPLM_VK_SUBTRACT: return "VK_SUBTRACT";
        case XPLM_VK_DECIMAL: return "VK_DECIMAL";
        case XPLM_VK_DIVIDE: return "VK_DIVIDE";
        case XPLM_VK_SEMICOLON: return "VK_SEMICOLON";
        case XPLM_VK_EQUAL: return "VK_PLUS";
        case XPLM_VK_COMMA: return "VK_COMMA";
        case XPLM_VK_MINUS: return "VK_MINUS";
        case XPLM_VK_PERIOD: return "VK_PERIOD";
        case XPLM_VK_SLASH: return "VK_SLASH";
        case XPLM_VK_BACKQUOTE: return "VK_TILDE";
        case XPLM_VK_LBRACE: return "VK_LBRACKET";
        case XPLM_VK_RBRACE: return "VK_RBRACKET";
        case XPLM_VK_BACKSLASH: return "VK_BACKSLASH";
        case XPLM_VK_QUOTE: return "VK_QUOTE";
        default: return {};
    }
}

void KeyInput::setDefinitions(const std::vector<std::string>& definitions) {
    releaseAll();
    defs_.assign(definitions.size(), Def{});
    shiftDef_ = zoomIn_ = zoomOut_ = -1;
    int shiftRank = 4;  // VK_SHIFT first, then the left and the right Shift alone
    for (std::size_t i = 0; i < definitions.size(); ++i) {
        const std::string& d = definitions[i];
        const int index = static_cast<int>(i);
        if (d == "sim:ZOOM_IN") { if (zoomIn_ < 0) zoomIn_ = index; continue; }
        if (d == "sim:ZOOM_OUT") { if (zoomOut_ < 0) zoomOut_ = index; continue; }
        const int rank = d == "VK_SHIFT" ? 1 : d == "VK_LSHIFT" ? 2 : d == "VK_RSHIFT" ? 3 : 0;
        if (rank) {
            if (rank < shiftRank) { shiftRank = rank; shiftDef_ = index; }
            continue;
        }
        if (d.compare(0, 9, "joystick:") == 0) continue;
        Def def;
        std::size_t start = 0;
        bool ok = true;
        while (ok && start <= d.size()) {
            const std::size_t end = d.find('+', start);
            std::string t = d.substr(start, end == std::string::npos ? std::string::npos : end - start);
            start = end == std::string::npos ? d.size() + 1 : end + 1;
            if (t == "VK_LCONTROL" || t == "VK_RCONTROL" || t == "VK_CONTROL") def.mods |= Ctrl;
            else if (t == "VK_LMENU" || t == "VK_RMENU" || t == "VK_MENU") def.mods |= Alt;
            else if (t == "VK_LSHIFT" || t == "VK_RSHIFT" || t == "VK_SHIFT") def.mods |= Shift;
            else if (def.key.empty() && !t.empty()) {
                if (t.size() == 1) t[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(t[0])));
                def.key = t;
            } else ok = false;  // two-key chords are not offered in X-Plane
        }
        if (ok) defs_[i] = def;
    }
}

int KeyInput::find(const std::string& key, unsigned mods) const {
    for (std::size_t i = 0; i < defs_.size(); ++i)
        if (defs_[i].key == key && defs_[i].mods == mods) return static_cast<int>(i);
    return -1;
}

bool KeyInput::onKey(unsigned char vk, XPLMKeyFlags flags, bool cameraActive) {
    if (flags & xplm_UpFlag) {
        const auto it = held_.find(vk);
        if (it == held_.end()) return false;
        const std::size_t index = it->second;
        held_.erase(it);
        send(index, false);
        return true;
    }
    if (!(flags & xplm_DownFlag)) return held_.count(vk) > 0;  // a repeat of a key we hold
    if (held_.count(vk)) return true;                         // auto-repeat: still held
    const std::string key = keyToken(vk);
    if (key.empty()) return false;
    unsigned mods = 0;
    if (flags & xplm_ControlFlag) mods |= Ctrl;
    if (flags & xplm_OptionAltFlag) mods |= Alt;
    if (flags & xplm_ShiftFlag) mods |= Shift;
    int index = find(key, mods);
    if (index < 0 && (mods & Shift)) index = find(key, mods & ~Shift);  // Shift + W still moves (Shift: faster)
    if (index < 0) return false;
    // Plain keys belong to X-Plane unless the module shows a camera; Ctrl / Alt chords are the module's always.
    if (!cameraActive && !(defs_[static_cast<std::size_t>(index)].mods & (Ctrl | Alt))) return false;
    held_[vk] = static_cast<std::size_t>(index);
    send(static_cast<std::size_t>(index), true);
    return true;
}

void KeyInput::modifiers(XPLMKeyFlags flags) {
    const bool down = (flags & xplm_ShiftFlag) != 0;
    if (down == shiftDown_) return;
    shiftDown_ = down;
    if (shiftDef_ >= 0) send(static_cast<std::size_t>(shiftDef_), down);
}

bool KeyInput::wheel(double clicks) {
    const int index = clicks > 0 ? zoomIn_ : zoomOut_;
    if (index < 0 || !std::isfinite(clicks) || clicks == 0) return false;
    // One event per callback, even for a fast wheel. Bound unusually large device reports.
    const double count = std::min(std::abs(clicks), 64.);
    sink_(be::InputEvent{static_cast<std::size_t>(index), true, 1, false, count});
    return true;
}

void KeyInput::releaseAll() {
    for (const auto& [vk, index] : held_) send(index, false);
    held_.clear();
    if (shiftDown_ && shiftDef_ >= 0) send(static_cast<std::size_t>(shiftDef_), false);
    shiftDown_ = false;
}

}  // namespace fscs::xplane

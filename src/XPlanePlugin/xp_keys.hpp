#pragma once
// XP Camera Studio: the profile's keyboard bindings and the mouse wheel zoom, as in MSFS. In MSFS the module maps its
// key definitions ("W", "VK_LCONTROL+VK_LMENU+1", "VK_SHIFT", "sim:ZOOM_IN") through SimConnect; X-Plane has no such
// mapping, so this class reads X-Plane's key sniffer (the host checks for text focus before forwarding keys) and
// turns the keys into the module's InputEvents by definition index. Keys it uses are kept from X-Plane:
//  - plain keys (WASD, Q/E, arrows, ...) only while the module shows one of its cameras, so they fly the aircraft
//    otherwise;
//  - chords with Ctrl or Alt (Ctrl + Alt + 1, ...) at any time, as in MSFS.
// Shift held alone (move faster) is read each frame from X-Plane's live modifier keys: a sniffer sees no modifier
// presses. The wheel (xp_mouse.hpp) arrives as the zoom definitions' pulses.

#include "backend.hpp"

#include <XPLMDefs.h>
#include <XPLMDisplay.h>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace fscs::xplane {

// The module's key token for an X-Plane virtual key ("W", "7", "VK_LEFT", "VK_F5"), or "" for none.
std::string keyToken(unsigned char vk);

class KeyInput {
public:
    explicit KeyInput(std::function<void(host::BackendEvent)> sink) : sink_(std::move(sink)) {}

    // The module's mapped definitions, in index order (index = position).
    void setDefinitions(const std::vector<std::string>& definitions);
    // One sniffed key. cameraActive: the module shows one of its cameras. Returns true to keep the key from X-Plane.
    bool onKey(unsigned char vk, XPLMKeyFlags flags, bool cameraActive);
    // Every frame: X-Plane's live modifier keys (XPLMGetModifierKeys), for the Shift definitions.
    void modifiers(XPLMKeyFlags flags);
    // Wheel clicks (positive away from the user: zoom in). Returns true when a zoom definition took them.
    bool wheel(double clicks);
    bool wheelBound() const { return zoomIn_ >= 0 && zoomOut_ >= 0; }
    // The key is down and one of the definitions has it.
    bool holds(unsigned char vk) const { return held_.count(vk) > 0; }
    // Everything held goes up (the plugin is stopping, or the definitions change).
    void releaseAll();

private:
    enum Mod : unsigned { Ctrl = 1, Alt = 2, Shift = 4 };
    struct Def {
        std::string key;  // key token, upper case
        unsigned mods = 0;
    };
    int find(const std::string& key, unsigned mods) const;
    void send(std::size_t index, bool down) { sink_(host::backend_event::InputEvent{index, down, down ? 1u : 0u, false}); }

    std::function<void(host::BackendEvent)> sink_;
    std::vector<Def> defs_;          // parsed key definitions, by index (empty key: not a key definition)
    int shiftDef_ = -1, zoomIn_ = -1, zoomOut_ = -1;
    bool shiftDown_ = false;
    std::map<unsigned char, std::size_t> held_;  // virtual key -> the definition it pressed
};

}  // namespace fscs::xplane

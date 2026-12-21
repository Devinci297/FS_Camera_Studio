#include "xp_mouse.hpp"

#include <cmath>

namespace fscs::xplane {

namespace be = host::backend_event;

void MouseLook::fitScreen() {
    int left = 0, top = 0, right = 0, bottom = 0;
    XPLMGetScreenBoundsGlobal(&left, &top, &right, &bottom);
    XPLMSetWindowGeometry(window_, left, top, right, bottom);
}

bool MouseLook::ensureWindow() {
    if (window_) return true;
    XPLMCreateWindow_t p{};
    p.structSize = sizeof(p);
    XPLMGetScreenBoundsGlobal(&p.left, &p.top, &p.right, &p.bottom);
    p.visible = 0;
    p.drawWindowFunc = &MouseLook::onDraw;
    p.handleMouseClickFunc = &MouseLook::onClick;
    p.handleRightClickFunc = &MouseLook::onRightClick;
    p.handleMouseWheelFunc = &MouseLook::onWheel;
    p.handleCursorFunc = &MouseLook::onCursor;
    p.handleKeyFunc = &MouseLook::onKey;
    p.refcon = this;
    p.decorateAsFloatingWindow = xplm_WindowDecorationNone;
    p.layer = xplm_WindowLayerFlightOverlay;  // below the editor and the mini
    window_ = XPLMCreateWindowEx(&p);
    return window_ != nullptr;
}

// The window is there while mouse look is on or the module shows a camera (for the wheel).
void MouseLook::show() {
    if (!window_) return;
    const bool visible = enabled_ || active_;
    if (visible) fitScreen();
    if ((XPLMGetWindowIsVisible(window_) != 0) != visible) XPLMSetWindowIsVisible(window_, visible ? 1 : 0);
}

void MouseLook::setEnabled(bool enabled) {
    if (enabled == enabled_) return;
    enabled_ = enabled;
    if (enabled && !ensureWindow()) {
        enabled_ = false;
        sink_(be::NativeMouseMapping{false});
        return;
    }
    if (!enabled && held_) {
        held_ = false;
        sink_(be::NativeMouseButton{false});
    }
    show();
    sink_(be::NativeMouseMapping{enabled});
}

void MouseLook::setActive(bool active, bool outside) {
    outside_ = outside;
    if (active == active_) return;
    active_ = active;
    if (active) ensureWindow();
    show();
}

XPLMCursorStatus MouseLook::onCursor(XPLMWindowID, int x, int y, void* refcon) {
    auto* self = static_cast<MouseLook*>(refcon);
    if (self && self->active_ && self->onFlightHover) self->onFlightHover(x, y, self->outside_);
    return xplm_CursorDefault;
}

int MouseLook::onWheel(XPLMWindowID, int, int, int wheel, int clicks, void* refcon) {
    auto* self = static_cast<MouseLook*>(refcon);
    if (!self || !self->active_ || wheel != 0 || clicks == 0) return 0;  // wheel 1: horizontal
    const auto trace = [&](const char* what) { if (self->onWheelTrace) self->onWheelTrace(clicks, what); };
    // Cockpit: Alt + wheel goes on to the knob under the mouse.
    if (!self->outside_ && (XPLMGetModifierKeys() & xplm_OptionAltFlag)) {
        trace("passed to the cockpit (Alt held)");
        return 0;
    }
    const bool used = self->onZoom && self->onZoom(clicks);
    trace(used ? "zoom" : "no zoom binding in the profile: passed on");
    return used ? 1 : 0;
}

void MouseLook::destroy() {
    if (window_) XPLMDestroyWindow(window_);
    window_ = nullptr;
    enabled_ = held_ = active_ = false;
}

int MouseLook::onClick(XPLMWindowID, int, int, XPLMMouseStatus, void*) { return 0; }  // left clicks pass through

int MouseLook::onRightClick(XPLMWindowID, int x, int y, XPLMMouseStatus status, void* refcon) {
    auto* self = static_cast<MouseLook*>(refcon);
    if (!self || !self->enabled_) return 0;
    if (status == xplm_MouseDown) {
        self->held_ = true;
        self->lastX_ = x;
        self->lastY_ = y;
        self->sink_(be::NativeMouseButton{true});
        return 1;
    }
    if (!self->held_) return 0;
    const int dx = x - self->lastX_, dy = y - self->lastY_;
    self->lastX_ = x;
    self->lastY_ = y;
    // Screen y grows upwards in X-Plane; the module's mouse y, as in MSFS, grows downwards.
    if (dx) self->sink_(be::NativeMouseAxis{true, static_cast<std::int32_t>(std::lround(dx * kCountsPerBoxel))});
    if (dy) self->sink_(be::NativeMouseAxis{false, static_cast<std::int32_t>(std::lround(-dy * kCountsPerBoxel))});
    if (status == xplm_MouseUp) {
        self->held_ = false;
        self->sink_(be::NativeMouseButton{false});
    }
    return 1;
}

}  // namespace fscs::xplane

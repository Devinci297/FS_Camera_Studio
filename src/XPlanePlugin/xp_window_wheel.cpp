#include "xp_window_wheel.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

namespace fscs::xplane {

static_assert(WHEEL_DELTA == 120);
struct WheelWindowProc {
    static LRESULT CALLBACK handle(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data) {
        auto& self = *reinterpret_cast<WindowWheel*>(data);
        if (msg == WM_MOUSEWHEEL && GetForegroundWindow() == hwnd) {
            ++self.reports_;
            const POINT at{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (WindowFromPoint(at) == hwnd &&
                self.input_.offer(GET_WHEEL_DELTA_WPARAM(w), at.x, at.y, GetTickCount64(),
                                  (GetKeyState(VK_MENU) & 0x8000) != 0)) {
                ++self.accepted_;
                return 0;  // Handled once. Do not also feed it through the SDK's integer wheel.
            }
        } else if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd, handle, id);
            self.window_ = nullptr;
            self.input_.reset();
        } else if (msg == WM_KILLFOCUS || msg == WM_CANCELMODE) {
            self.input_.reset();
        } else if (msg == WM_MOUSELEAVE || msg == WM_LBUTTONDOWN || msg == WM_ENTERMENULOOP) {
            self.input_.leave();
        }
        return DefSubclassProc(hwnd, msg, w, l);
    }
};

void WindowWheel::attach() {
    HWND window = GetActiveWindow();
    if (!window || GetForegroundWindow() != window) {
        input_.leave();
        return;
    }
    if (window_ != window) {
        // Only X-Plane's own main window on this thread. Other windows use the normal SDK path.
        wchar_t name[64]{};
        DWORD pid = 0;
        if (GetWindowThreadProcessId(window, &pid) != GetCurrentThreadId() || pid != GetCurrentProcessId() ||
            !GetClassNameW(window, name, 64) || lstrcmpW(name, L"X-System") != 0) return;
        detach();
        if (!SetWindowSubclass(window, WheelWindowProc::handle, reinterpret_cast<UINT_PTR>(this),
                               reinterpret_cast<DWORD_PTR>(this))) return;
        window_ = window;
    }
}

void WindowWheel::hover(bool outside) {
    if (!window_ || window_ != GetForegroundWindow()) {
        input_.leave();
        return;
    }
    POINT at{};
    if (GetCursorPos(&at)) input_.hover(at.x, at.y, GetTickCount64(), outside);
}

void WindowWheel::detach() {
    if (window_) RemoveWindowSubclass(static_cast<HWND>(window_), WheelWindowProc::handle, reinterpret_cast<UINT_PTR>(this));
    window_ = nullptr;
    reports_ = accepted_ = 0;
    input_.reset();
}

}  // namespace fscs::xplane

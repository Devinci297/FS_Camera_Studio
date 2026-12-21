#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace fscs::xplane {

// Only a fresh hit on the flight overlay authorizes direct scrolling at that screen position.
// Combine reports within a single frame, preserving signed partial detents and bounding a large burst.
class WheelBuffer {
public:
    void hover(int x, int y, std::uint64_t now, bool outside) {
        x_ = x;
        y_ = y;
        hoverTime_ = now;
        outside_ = outside;
        armed_ = true;
    }
    void leave() { armed_ = false; }
    void reset() { leave(); pending_ = 0; }
    bool offer(int delta, int x, int y, std::uint64_t now, bool alt) {
        if (!armed_ || !delta || (!outside_ && alt) || now - hoverTime_ > 150 ||
            std::abs(x - x_) > 6 || std::abs(y - y_) > 6) return false;
        pending_ = std::clamp(pending_ + delta, -64 * 120, 64 * 120);
        return true;
    }
    int take() { return std::exchange(pending_, 0); }
private:
    int x_ = 0, y_ = 0, pending_ = 0;
    std::uint64_t hoverTime_ = 0;
    bool outside_ = false, armed_ = false;
};

#ifdef _WIN32
// Owned by the simulator thread. The window callback only buffers deltas. All SDK work stays in the flight loop.
class WindowWheel {
public:
    WindowWheel() = default;
    WindowWheel(const WindowWheel&) = delete;
    WindowWheel& operator=(const WindowWheel&) = delete;
    ~WindowWheel() { detach(); }
    void attach();
    void hover(bool outside);
    void leave() { input_.leave(); }
    int take() { return input_.take(); }
    unsigned takeReports() { return std::exchange(reports_, 0u); }
    unsigned takeAccepted() { return std::exchange(accepted_, 0u); }
    void detach();
    bool attached() const { return window_ != nullptr; }
private:
    friend struct WheelWindowProc;
    void* window_ = nullptr;
    unsigned reports_ = 0, accepted_ = 0;
    WheelBuffer input_;
};
#endif

}  // namespace fscs::xplane

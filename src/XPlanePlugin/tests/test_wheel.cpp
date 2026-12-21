#include "test.hpp"
#include "xp_window_wheel.hpp"

using fscs::xplane::WheelBuffer;

TEST_CASE("window wheel: partial reports arrive next frame, including a change of direction") {
    WheelBuffer input;
    input.hover(-860, 344, 100, false);
    CHECK(input.offer(1, -860, 344, 101, false));
    CHECK_EQ(input.take(), 1);
    for (int i = 0; i < 4; ++i) CHECK(input.offer(-15, -859, 343, 102 + i, false));
    CHECK_EQ(input.take(), -60);
    CHECK_EQ(input.take(), 0);
    CHECK(input.offer(240, -860, 344, 108, false));
    CHECK(input.offer(-120, -860, 344, 109, false));
    CHECK_EQ(input.take(), 120);
}

TEST_CASE("window wheel: only handle a recent flight hover, preserve panels and cockpit knob input") {
    WheelBuffer input;
    CHECK(!input.offer(120, 0, 0, 0, false));
    input.hover(420, 370, 100, false);
    CHECK(!input.offer(120, 420, 370, 101, true));
    CHECK(!input.offer(120, 420, 250, 102, false));
    CHECK(!input.offer(120, 420, 370, 300, false));
    CHECK_EQ(input.take(), 0);
    input.hover(420, 370, 310, true);
    CHECK(input.offer(120, 420, 370, 315, true));
    input.leave();
    CHECK(!input.offer(-120, 420, 370, 320, false));
    CHECK_EQ(input.take(), 120);
    input.hover(420, 370, 330, true);
    CHECK(input.offer(-120, 420, 370, 340, false));
    input.reset();
    CHECK_EQ(input.take(), 0);
    CHECK(!input.offer(120, 420, 370, 342, false));
}

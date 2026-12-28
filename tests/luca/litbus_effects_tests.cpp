// The scene effects of LITBUS_WIN32.exe, as far as they need no game: what their constructors compute.

#include "check.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/tasks/litbus_rolls.hpp"

namespace luca_tests {

void litbusEffectsTests() {
    using namespace nyan::luca;
    // The bars of the last roll's song: 5114 ms each, one of them half as long. As 0x567510 fills the table.
    CHECK_EQ(LitbusLastRoll::beat(0), 21787);
    CHECK_EQ(LitbusLastRoll::beat(8), 62699);
    CHECK_EQ(LitbusLastRoll::beat(18), 113839);
    CHECK_EQ(LitbusLastRoll::beat(19), 116396);
    CHECK_EQ(LitbusLastRoll::beat(22), 131738);
    CHECK_EQ(LitbusLastRoll::beat(40), 223790);
    // The scripts' milliseconds: cut, also below 0.
    CHECK_EQ(LitbusEffect::framesOf(1000), 60);
    CHECK_EQ(LitbusEffect::framesOf(16), 0);
    CHECK_EQ(LitbusEffect::framesOf(-1010), -60);

    // 0x432f40: a plain colour goes from all it holds, also from the middle of its fall; not while it waits to rise.
    Fader<int> colour;
    colour.leave(10);
    CHECK(colour.state == Fader<int>::Off);
    colour.state = Fader<int>::Rising, colour.delay = 5.0f;
    colour.leave(10);
    CHECK(colour.state == Fader<int>::Rising);
    colour.delay = 0.0f;
    colour.leave(10);
    CHECK(colour.state == Fader<int>::Falling && colour.edgeLength == 10.0f && colour.edgeElapsed == 0.0f);
    colour.edgeElapsed = 4.0f;
    colour.leave(-1);  // the length it has
    CHECK(colour.state == Fader<int>::Falling && colour.edgeLength == 10.0f && colour.edgeElapsed == 0.0f);
    colour.leave(0);
    CHECK(colour.state == Fader<int>::Off);
}

}  // namespace luca_tests

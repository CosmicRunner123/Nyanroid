// The movements of pictures (image_motion.hpp): made-up movements whose courses were read off the exes' own functions, which
// an interpreter ran on the same numbers. LUNARiA.exe and AIR.exe give Kanon.exe's.

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "check.hpp"
#include "nyan/luca/image_motion.hpp"

namespace {

using namespace nyan::luca;

struct Course {
    std::string name;  // what, and its easing or wave
    std::vector<float> values;
};

// clang-format off
const std::vector<Course> kKanon = {
    {"fade 1", {2.25f, 9.0f, 20.2500019f, 36.0f, 56.25f, 81.0000076f, 100.0f, 100.0f}},
    {"fade 2", {27.7500038f, 51.0f, 69.75f, 84.0000076f, 93.75f, 98.9999924f, 100.0f, 100.0f}},
    {"fade 3", {4.5f, 18.0f, 40.5000038f, 68.0f, 87.5f, 97.9999924f, 100.0f, 100.0f}},
    {"move 1", {10.0f, 11.9386578f, 17.7546291f, 27.447916f, 41.0185165f, 58.4664345f, 79.7916641f, 110.0f, 110.0f}},
    {"scissor 1", {0.0f, 19.0f, 77.0f, 173.0f, 308.0f, 482.0f, 694.0f, 1000.0f, 1000.0f}},
    {"move 2", {10.0f, 35.9780083f, 58.078701f, 76.3020859f, 90.6481552f, 101.116905f, 107.708336f, 110.0f, 110.0f}},
    {"scissor 2", {0.0f, 258.0f, 478.0f, 659.0f, 802.0f, 906.0f, 972.0f, 1000.0f, 1000.0f}},
    {"move 3", {10.0f, 13.8773146f, 25.5092583f, 44.8958321f, 70.7962952f, 91.7337952f, 104.916664f, 110.0f, 110.0f}},
    {"scissor 3", {0.0f, 43.0f, 173.0f, 390.0f, 638.0f, 803.0f, 881.0f, 1000.0f, 1000.0f}},
    {"move 4", {10.0f, 11.9386578f, 17.754631f, 27.447916f, 41.0185204f, 58.4664268f, 79.7916641f, 110.0f, 110.0f}},
    {"scissor 4", {0.0f, 19.0f, 77.0f, 173.0f, 308.0f, 482.0f, 694.0f, 1000.0f, 1000.0f}},
    {"move 5", {10.0f, 35.9780083f, 58.0787086f, 76.3020859f, 90.6481552f, 101.116905f, 107.708336f, 110.0f, 110.0f}},
    {"scissor 5", {0.0f, 258.0f, 478.0f, 659.0f, 802.0f, 906.0f, 972.0f, 1000.0f, 1000.0f}},
    {"move 6", {10.0f, 34.0393524f, 50.3240776f, 58.8541679f, 60.870369f, 67.8495331f, 82.5833359f, 110.0f, 110.0f}},
    {"scissor 6", {0.0f, 234.0f, 381.0f, 442.0f, 472.0f, 585.0f, 784.0f, 1000.0f, 1000.0f}},
    {"move 7", {10.0f, 13.8773146f, 25.5092583f, 44.8958321f, 70.7962952f, 91.7337952f, 104.916664f, 110.0f, 110.0f}},
    {"scissor 7", {0.0f, 43.0f, 173.0f, 390.0f, 638.0f, 803.0f, 881.0f, 1000.0f, 1000.0f}},
    {"turn 1", {0.0f, 7.71604919f, 30.8641968f, 69.4444427f, 123.456787f, 192.90123f, 277.777771f, 378.086426f, 40.0f}},
    {"turn 2", {0.0f, 103.395058f, 191.358017f, 263.888885f, 320.987671f, 362.654327f, 388.888885f, 399.691345f, 40.0f}},
    {"zoom 0", {1.0f, 1.16666663f, 1.55555558f, 1.94444442f, 2.33333349f, 2.72222233f, 3.0f, 3.0f}},
    {"zoom 1", {1.0f, 1.01388884f, 1.15432096f, 1.4459877f, 1.88888884f, 2.4830246f, 3.0f, 3.0f}},
    {"zoom 2", {1.0f, 1.31944442f, 1.95679009f, 2.44290113f, 2.77777767f, 2.96141958f, 3.0f, 3.0f}},
    {"zoom 3", {1.0f, 1.0f, 1.00028837f, 1.01736498f, 1.20796204f, 1.99962628f, 3.0f, 3.0f}},
    {"zoom 4", {1.0f, 1.62877011f, 2.64733553f, 2.96030331f, 2.99879885f, 2.99999857f, 3.0f, 3.0f}},
    {"zoom 6", {1.0f, 1.30555558f, 1.80246913f, 1.99691367f, 2.11111116f, 2.52160501f, 3.0f, 3.0f}},
    {"zoom 7", {1.0f, 1.02777779f, 1.30864191f, 1.89197528f, 2.55555558f, 2.92283964f, 3.0f, 3.0f}},
    {"zoom 10", {1.0f, 1.02777779f, 1.30864191f, 1.89197528f, 2.55555558f, 2.92283964f, 3.0f, 3.0f}},
    {"zoom back 0", {1.0f, 1.16666663f, 1.55555558f, 1.94444442f, 2.33333349f, 2.72222233f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 1", {1.0f, 1.01388884f, 1.15432096f, 1.4459877f, 1.88888884f, 2.4830246f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 2", {1.0f, 1.31944442f, 1.95679009f, 2.44290113f, 2.77777767f, 2.96141958f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 3", {1.0f, 1.0f, 1.00028837f, 1.01736498f, 1.20796204f, 1.99962628f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 4", {1.0f, 1.62877011f, 2.64733553f, 2.96030331f, 2.99879885f, 2.99999857f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 6", {1.0f, 1.02777779f, 1.30864191f, 1.89197528f, 2.55555558f, 2.92283964f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 7", {1.0f, 1.03515625f, 1.390625f, 2.12890625f, 2.609375f, 2.96484375f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 10", {1.0f, 1.02777779f, 1.30864191f, 1.89197528f, 2.55555558f, 2.92283964f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"shake 0", {2.85714293f, 5.71428585f, 8.5714283f, 8.5714283f, 5.71428585f, 2.85714293f, 0.0f, -2.85714293f,
      -5.71428585f, -8.5714283f, -8.5714283f, -5.71428585f}},
    {"shake 1", {4.33883762f, 7.81831503f, 9.74927902f, 9.74927902f, 7.8183136f, 4.3388381f, 0.0f, -4.33883762f,
      -7.81831646f, -9.74927998f, -9.74927807f, -7.81831646f}},
    {"shake 2", {9.00968838f, 6.23489809f, 2.22520971f, -2.22520947f, -6.23489952f, -9.00968838f, -10.0f, -9.00968838f,
      -6.23489618f, -2.22520542f, 2.22521496f, 6.23489666f}},
    {"shake 3", {2.85714293f, 5.71428585f, 8.5714283f, 8.5714283f, 5.71428585f, 2.85714293f, 0.0f, 2.85714293f, 5.71428585f,
      8.5714283f, 8.5714283f, 5.71428585f}},
    {"shake 4", {1.88255072f, 6.11260366f, 9.50484467f, 9.50484371f, 6.11260509f, 1.88254976f, 0.0f, 1.88255131f,
      6.11260653f, 9.50484657f, 9.50484371f, 6.11260176f}},
    {"shake 5", {8.90915775f, 9.87463951f, 7.16941833f, 2.83057904f, 0.125360489f, 1.09084344f, 5.00000381f, 8.90915775f,
      9.87463951f, 7.16941452f, 2.83058047f, 0.125359893f}},
    {"quake 0", {10.2426405f, 5.99999952f, 1.75735855f, 0.0f, 1.75736094f, 6.00000095f, 10.2426405f, 12.0f, 10.2426376f,
      6.0f, 1.75735807f, 0.0f, 1.53768957f, 4.50000143f, 6.40165234f, 6.0f, 3.84098983f, 1.49999893f, 0.219669402f, 0.0f,
      0.0f, 0.0f}},
    {"quake 1", {4.2426405f, 6.0f, 4.2426405f, 0.0f, -4.24264145f, -6.0f, -4.24263906f, 0.0f, 4.2426405f, 6.0f, 4.24263763f,
      0.0f, -4.24264193f, -6.0f, -4.2426405f, 0.0f, 4.24264336f, 6.0f, 4.24263906f, 0.0f, -4.24264479f, -6.0f}},
};
const std::vector<Course> kCartagra = {
    {"fade 1", {2.76300907f, 10.8993406f, 23.9593983f, 41.2214737f, 61.7316513f, 84.3565521f, 100.0f, 100.0f}},
    {"fade 2", {23.3445396f, 45.3990517f, 64.9448013f, 80.9016953f, 92.3879547f, 98.768837f, 100.0f, 100.0f}},
    {"fade 3", {5.44967031f, 20.6107368f, 42.1782761f, 65.4508514f, 85.3553391f, 97.5528336f, 100.0f, 100.0f}},
    {"move 1", {10.0f, 23.9583321f, 37.9166641f, 51.875f, 65.8333282f, 79.7916641f, 93.75f, 110.0f, 110.0f}},
    {"scissor 1", {0.0f, 138.0f, 277.0f, 416.0f, 555.0f, 694.0f, 833.0f, 1000.0f, 1000.0f}},
    {"move 2", {10.0f, 12.3822517f, 19.4160652f, 30.7679863f, 45.8998413f, 64.0942688f, 84.4886856f, 110.0f, 110.0f}},
    {"scissor 2", {0.0f, 23.0f, 93.0f, 206.0f, 357.0f, 538.0f, 741.0f, 1000.0f, 1000.0f}},
    {"move 3", {10.0f, 31.7521839f, 52.4731407f, 71.1805267f, 86.9874725f, 99.1445923f, 107.075546f, 110.0f, 110.0f}},
    {"scissor 3", {0.0f, 216.0f, 422.0f, 608.0f, 766.0f, 887.0f, 965.0f, 1000.0f, 1000.0f}},
    {"turn 1", {0.0f, 0.000238418579f, 0.0576734543f, 1.34501457f, 11.5463734f, 54.6302605f, 167.207413f, 357.065979f,
      40.0f}},
    {"turn 2", {0.0f, 200.074722f, 329.467072f, 383.59256f, 397.80191f, 399.878235f, 399.998962f, 400.0f, 40.0f}},
    {"zoom 0", {1.0f, 1.16666663f, 1.55555558f, 1.94444442f, 2.33333349f, 2.72222233f, 3.0f, 3.0f}},
    {"zoom 1", {1.0f, 1.01711023f, 1.18738437f, 1.52544534f, 2.0f, 2.56712079f, 3.0f, 3.0f}},
    {"zoom 2", {1.0f, 1.26105237f, 1.84523654f, 2.35118055f, 2.7320509f, 2.9525919f, 3.0f, 3.0f}},
    {"zoom 3", {1.0f, 1.0f, 1.00028837f, 1.01736498f, 1.20796204f, 1.99962628f, 3.0f, 3.0f}},
    {"zoom 4", {1.0f, 1.62877011f, 2.64733553f, 2.96030331f, 2.99879885f, 2.99999857f, 3.0f, 3.0f}},
    {"zoom 6", {1.0f, 1.2588191f, 1.7660445f, 1.99619472f, 2.13397455f, 2.57738161f, 3.0f, 3.0f}},
    {"zoom 7", {1.0f, 1.03407419f, 1.35721231f, 1.91284418f, 2.5f, 2.9063077f, 3.0f, 3.0f}},
    {"zoom 10", {1.0f, 1.03407419f, 1.35721231f, 1.91284418f, 2.5f, 2.9063077f, 3.0f, 3.0f}},
    {"zoom back 0", {1.0f, 1.16666663f, 1.55555558f, 1.94444442f, 2.33333349f, 2.72222233f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 1", {1.0f, 1.01711023f, 1.18738437f, 1.52544534f, 2.0f, 2.56712079f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 2", {1.0f, 1.26105237f, 1.84523654f, 2.35118055f, 2.7320509f, 2.9525919f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 3", {1.0f, 1.0f, 1.00028837f, 1.01736498f, 1.20796204f, 1.99962628f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 4", {1.0f, 1.62877011f, 2.64733553f, 2.96030331f, 2.99879885f, 2.99999857f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 6", {1.0f, 1.03407419f, 1.35721231f, 1.91284418f, 2.5f, 2.9063077f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 7", {1.0f, 1.03515625f, 1.390625f, 2.12890625f, 2.609375f, 2.96484375f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"zoom back 10", {1.0f, 1.03407419f, 1.35721231f, 1.91284418f, 2.5f, 2.9063077f, 2.88888884f, 2.5f, 2.11111116f,
      1.72222221f, 1.33333337f, 1.0f, 1.0f}},
    {"shake 0", {2.85714293f, 5.71428585f, 8.5714283f, 8.5714283f, 5.71428585f, 2.85714293f, 0.0f, -2.85714293f,
      -5.71428585f, -8.5714283f, -8.5714283f, -5.71428585f}},
    {"shake 1", {4.33883762f, 7.81831503f, 9.74927902f, 9.74927902f, 7.8183136f, 4.3388381f, 0.0f, -4.33883762f,
      -7.81831646f, -9.74927998f, -9.74927807f, -7.81831646f}},
    {"shake 2", {9.00968838f, 6.23489809f, 2.22520971f, -2.22520947f, -6.23489952f, -9.00968838f, -10.0f, -9.00968838f,
      -6.23489618f, -2.22520542f, 2.22521496f, 6.23489666f}},
    {"shake 3", {2.85714293f, 5.71428585f, 8.5714283f, 8.5714283f, 5.71428585f, 2.85714293f, 0.0f, 2.85714293f, 5.71428585f,
      8.5714283f, 8.5714283f, 5.71428585f}},
    {"shake 4", {1.88255072f, 6.11260366f, 9.50484467f, 9.50484371f, 6.11260509f, 1.88254976f, 0.0f, 1.88255131f,
      6.11260653f, 9.50484657f, 9.50484371f, 6.11260176f}},
    {"shake 5", {8.90915775f, 9.87463951f, 7.16941833f, 2.83057904f, 0.125360489f, 1.09084344f, 5.00000381f, 8.90915775f,
      9.87463951f, 7.16941452f, 2.83058047f, 0.125359893f}},
    {"quake 0", {9.60247517f, 5.24999952f, 1.42785382f, 0.0f, 1.20818567f, 3.75000048f, 5.7614851f, 6.0f, 4.48115396f, 2.25f,
      0.549174428f, 0.0f, 0.329504907f, 0.750000238f, 0.64016521f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
    {"quake 1", {4.11005783f, 5.625f, 3.84489298f, 0.0f, -3.5797286f, -4.875f, -3.31456184f, 0.0f, 3.04939795f, 4.125f,
      2.78423095f, 0.0f, -2.51906872f, -3.375f, -2.25390267f, 0.0f, 1.98873901f, 2.625f, 1.72357213f, 0.0f, -1.45840919f,
      -1.875f}},
};
// clang-format on

struct Player {
    MotionRules rules;
    MotionFrame frame;
    void tick(double step) {
        frame.time += step;
        frame.step = step;
    }
};

// The movement named, played for as many frames as there are values.
std::vector<float> play(const MotionRules& rules, const std::string& name, size_t count) {
    Player p{rules, {}};
    std::vector<float> values;
    const size_t space = name.rfind(' ');
    const std::string what = name.substr(0, space);
    const int kind = std::stoi(name.substr(space + 1));
    const auto run = [&](double step, auto&& each) {
        for (size_t i = 0; i < count; ++i) {
            p.tick(step);
            values.push_back(each());
        }
    };
    if (what == "fade") {
        Fader<float> fader;
        fader.state = Fader<float>::Holding;
        fader.glide(100.0f, 10, kind);
        run(1.5, [&] { return fader.step(p.frame, rules), fader.held; });
    } else if (what == "move") {
        Place place;
        place.put(10.0f, 20.0f);
        Move move;
        move.set(place, rules, 110.5f, -30.0f, 9, 0);
        move.kind = static_cast<int16_t>(kind);
        run(1.25, [&] { return move.step(p.frame, rules, 1.25, false, Move::Hold::None, false, place), place.x.held; });
    } else if (what == "scissor") {
        RectMove moves;
        std::array<int16_t, 4> rect{};
        moves.corner.toX = 1000.0f, moves.corner.toY = 700.0f;
        moves.corner.frames = 9, moves.corner.kind = static_cast<int16_t>(kind);
        run(1.25, [&] { return moves.step(p.frame, rules, 1.25, false, false, rect), static_cast<float>(rect[0]); });
    } else if (what == "turn") {
        Turn turn;
        turn.set(400.0f, 30.0f, 40.0f, 9);
        turn.easing = kind;
        run(1.25, [&] { return turn.step(p.frame, rules), turn.nowAngle; });
    } else if (what == "zoom" || what == "zoom back") {
        Zoom zoom;
        zoom.set(p.frame, 3.0f, 0.5f, 100.0f, 50.0f, 9, 1, kind, what != "zoom", 0);
        run(1.75, [&] { return zoom.step(p.frame, rules), zoom.now.x; });
    } else if (what == "shake") {
        Shake shake;
        shake.set(false, 21, 3, 10.0f, -4.0f, 0.0f, kind, 0);
        run(1.0, [&] { return shake.step(p.frame, rules), shake.x; });
    } else if (what == "quake") {
        Shake shake;
        shake.setQuake(rules, kind, 8, 12.0f, 3, 3, 2, 0.0f);
        run(1.0, [&] { return shake.step(p.frame, rules), shake.x; });
    }
    return values;
}

void courses(const char* exe, const MotionRules& rules, const std::vector<Course>& table) {
    for (const Course& course : table) {
        const std::vector<float> mine = play(rules, course.name, course.values.size());
        CHECK_EQ(mine.size(), course.values.size());
        for (size_t i = 0; i < mine.size(); ++i) {
            // Sines may differ in the last bit.
            if (std::fabs(mine[i] - course.values[i]) <= 2e-6f * std::max(50.0f, std::fabs(mine[i]))) continue;
            std::printf("FAIL %s, %s, frame %zu: %g, should be %g\n", exe, course.name.c_str(), i + 1, double(mine[i]), double(course.values[i]));
            ++luca_tests::failures;
            break;
        }
    }
}

void rulesOfTheOthers() {
    const MotionRules air = MotionRules::air(), lunaria = MotionRules::lunaria();
    CHECK(air.curves == MotionRules::Curves::Parabola && air.moveKinds == MotionRules::MoveKinds::Decimal);
    CHECK(air.spinByTime && !lunaria.spinByTime);
    // A turn without an end, on a display of 120 Hz.
    MotionFrame frame;
    frame.step = 0.5;
    Turn turn;
    turn.spin = 350.0f;
    turn.step(frame, air);
    CHECK_EQ(turn.nowAngle, 175.0f);
    turn = {};
    turn.spin = 350.0f;
    turn.step(frame, lunaria);
    turn.step(frame, lunaria);
    CHECK_EQ(turn.nowAngle, 340.0f);
}

void keeping() {
    // A fall after a rise that was not to be cut short: skipping cuts it with CARTAGRA.exe's rules only.
    for (const bool drops : {false, true}) {
        const MotionRules rules = drops ? MotionRules::cartagra() : MotionRules::kanon();
        MotionFrame frame;
        Fader<int> alpha;
        alpha.skips = true;
        alpha.glideKept(255, 4);
        frame.time = 1.0;
        alpha.step(frame, rules);
        alpha.fall(20, rules);
        CHECK_EQ(alpha.keep, drops ? 0 : 1);
        frame.skipping = true;
        frame.time = 2.0;
        alpha.step(frame, rules);
        CHECK_EQ(alpha.state, drops ? int(Fader<int>::Off) : int(Fader<int>::Falling));
    }
    // A plain move has a kind of its own where kinds are bits.
    Place place;
    Move move;
    move.set(place, MotionRules::cartagra(), 5.0f, 5.0f, 3, 0);
    CHECK_EQ(move.kind, 1);
    move = {};
    move.set(place, MotionRules::kanon(), 5.0f, 5.0f, 3, 0);
    CHECK_EQ(move.kind, 0);
}

// LITBUS_WIN32.exe: whole numbers of frames, sines for the curves.
void wholeMotions() {
    const MotionRules rules = MotionRules::littleBusters();
    MotionFrame frame;
    frame.step = 1.0;
    Turn turn;
    turn.set(90.0f, 0.0f, 0.0f, 2);
    turn.step(frame, rules);
    CHECK_EQ(turn.nowAngle, 0.0f);
    turn.step(frame, rules);
    CHECK_EQ(turn.nowAngle, 45.0f);
    turn.step(frame, rules);
    CHECK_EQ(turn.nowAngle, 90.0f);
    // Half of 5 frames is 2.
    turn = {};
    turn.pend(5, 0, 10.0f, false);
    turn.step(frame, rules);
    CHECK_EQ(turn.frames, 2.0f);
    // Skipping stops one with a number of swings; its length stays, and it swings on (exe).
    turn = {};
    turn.pend(20, 2, 10.0f, false);
    turn.step(frame, rules);
    frame.skipping = true;
    turn.step(frame, rules);
    CHECK_EQ(turn.swings, 0);
    CHECK_EQ(turn.swing, 10);
    frame.skipping = false;
    turn.step(frame, rules);
    turn.step(frame, rules);
    CHECK(turn.frames > 0.0f);
    // SCALE's curve is three sines, one inside the other.
    Zoom zoom;
    zoom.set(frame, rules, 2.0f, 2.0f, 0.0f, 0.0f, 10, 0, 2, false, 0);
    for (int i = 0; i < 6; ++i) zoom.step(frame, rules);
    float t = 5.0f;
    for (int i = 0; i < 3; ++i) t = std::fabs(std::sin(t * 3.1415927f / 20.0f)) * 10.0f;
    CHECK(std::fabs(zoom.now.x - (1.0f + t / 10.0f)) < 1e-5f);
}

}  // namespace

namespace luca_tests {

void motionTests() {
    courses("Kanon.exe", MotionRules::kanon(), kKanon);
    courses("CARTAGRA.exe", MotionRules::cartagra(), kCartagra);
    rulesOfTheOthers();
    keeping();
    wholeMotions();
}

}  // namespace luca_tests

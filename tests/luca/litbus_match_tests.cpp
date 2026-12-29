// The match and the small games of LITBUS_WIN32.exe, as far as they need no game: their rules and arithmetic, on made-up numbers.

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

#include "check.hpp"
#include "nyan/luca/litbus_match_rules.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_match.hpp"
#include "nyan/luca/tasks/litbus_meeting.hpp"
#include "nyan/luca/tasks/litbus_sculptures.hpp"
#include "nyan/luca/tasks/litbus_swing.hpp"

namespace luca_tests {
namespace {

using namespace nyan::luca;

struct Variables final : MatchRules::Variables {
    std::map<int, int32_t> values;
    int32_t read(int number) const override {
        const auto found = values.find(number);
        return found == values.end() ? 0 : found->second;
    }
    void write(int number, int32_t value) override { values[number] = value; }
};

void rules() {
    Variables v;
    RandomGenerator random(5), twin(5);
    const MatchRules::Tables tables{std::vector<int32_t>(53), std::vector<int32_t>(9)};
    MatchRules match(v, random, tables);

    // Who bats and who stands where: nine places of each team; one who is in neither list leaves the numbers as they were.
    for (int i = 0; i < 9; ++i) {
        v.values[0x17ec + i] = 8 - i, v.values[0x17fe + i] = (i + 3) % 9;
        v.values[0x17ec + 9 + i] = 10 + i, v.values[0x17fe + 9 + i] = 18 - i;
    }
    v.values[0x17d3] = 2, v.values[0x17d3 + 1] = 12;
    match.findPlayer(0, 0);
    CHECK_EQ(v.read(0x17e2), 6);
    CHECK_EQ(v.read(0x17e7), 8);
    match.findPlayer(1, 1);
    CHECK_EQ(v.read(0x17e2 + 1), 2);
    CHECK_EQ(v.read(0x17e7 + 1), 6);
    match.findPlayer(1, 0);
    CHECK_EQ(v.read(0x17e2), 6);

    // The second throw: by the stroke, once, and only after strokes of the kinds 4 to 14. It draws nothing.
    v.values[0x1849] = 4, v.values[0x184a] = 2, v.values[0x184c] = 9;
    match.run(30);
    CHECK_EQ(v.read(0x184c), 3);
    CHECK_EQ(v.read(0x174), 1);
    v.values[0x184a] = 3;
    match.run(30);
    CHECK_EQ(v.read(0x184c), 3);
    v.values[0x174] = 0, v.values[0x1849] = 15;
    match.run(30);
    CHECK_EQ(v.read(0x184c), 3);
    v.values[0x174] = 0, v.values[0x1849] = 5, v.values[0x184a] = 21, v.values[0x184d] = 6;
    match.run(30);
    CHECK_EQ(v.read(0x184c), 3);
    v.values[0x174] = 0, v.values[0x184d] = 5;
    match.run(30);
    CHECK_EQ(v.read(0x184c), 5);

    // Numbers that are no function do nothing.
    const auto before = v.values;
    for (const int function : {0, 5, 7, 31, 99}) match.run(function);
    CHECK(v.values == before);
    CHECK_EQ(random.next(), twin.next());

    // Where only plain throws are allowed, the kind is 0 and nothing is drawn.
    v.values[0x160] = 1, v.values[0x155 + 1] = 1, v.values[0x1845] = 4;
    match.run(3);
    CHECK_EQ(v.read(0x1845), 0);
    CHECK_EQ(random.next(), twin.next());
}

void match() {
    CHECK_EQ(LitbusMatch::digitsOf(0).count, 1);
    CHECK_EQ(LitbusMatch::digitsOf(9).count, 1);
    CHECK_EQ(LitbusMatch::digitsOf(10).count, 2);
    const auto digits = LitbusMatch::digitsOf(1207);  // no more than three of them
    CHECK_EQ(digits.count, 3);
    CHECK((digits.value == std::array<int, 3>{2, 0, 7}));

    const LitbusMatch::Arc arc{2500, 100, 1};
    CHECK_EQ(LitbusMatch::endOf(arc, 800), 200);
    CHECK_EQ(LitbusMatch::heightOf(arc, 0, 0, 200), 0.0f);
    CHECK(std::abs(LitbusMatch::heightOf(arc, 100, 0, 200) - 100.0f) < 0.01f);
    CHECK(std::abs(LitbusMatch::heightOf(arc, 200, 0, 200)) < 0.01f);
    // The exe's own pi (0x7bf930): what is left at the end is that float's own error.
    CHECK_EQ(LitbusMatch::heightOf(arc, 200, 0, 200), static_cast<float>(std::sin(static_cast<double>(3.14159274f))) * 100.0f);

    const auto flight = LitbusMatch::flightOf(0, 200, 100, 10);
    CHECK_EQ(flight.windowX, 333);
    CHECK_EQ(flight.windowToX, 493);
    CHECK_EQ(flight.windowY, 296);
    CHECK_EQ(flight.x, -10);
    CHECK_EQ(flight.y, 76);
    CHECK_EQ(flight.toX, 210);
    CHECK_EQ(flight.time, 800);
    CHECK_EQ(LitbusMatch::flightOf(13, 200, 100, 10).toX, -46);  // cut towards 0
    CHECK_EQ(LitbusMatch::flightOf(19, 200, 100, 10).windowY, 0x68);

    CHECK_EQ(LitbusMatch::pictureOf(0, 0, 0), 0x7d63);
    CHECK_EQ(LitbusMatch::pictureOf(5, 0, 0), 0);
    CHECK_EQ(LitbusMatch::pictureOf(0, 1, 0), 0);
    CHECK_EQ(LitbusMatch::pictureOf(12, 1, 1), 0x7d0d);
    CHECK_EQ(LitbusMatch::pictureOf(12, 1, 2), 0);
    CHECK_EQ(LitbusMatch::pictureOf(19, 0, 0), 0);
}

void meeting() {
    using Cell = LitbusMeeting::Cell;
    // In the upper row the two middle cells are one position.
    const LitbusMeeting::Neighbours field{2, 3, 3, 4, 5, 6, 7, 8, 2, 3, 9, 4, 5, 6, 7, 8};
    CHECK_EQ(LitbusMeeting::positionAt({3, 1}, false, field), 8);
    CHECK_EQ(LitbusMeeting::positionAt({2, 0}, true, field), 9);
    CHECK((LitbusMeeting::sideways({0, 1}, -1, 5, true, false, field) == Cell{4, 1}));
    CHECK((LitbusMeeting::sideways({0, 1}, -1, 5, false, false, field) == Cell{3, 1}));
    CHECK((LitbusMeeting::sideways({4, 1}, 1, 5, true, false, field) == Cell{0, 1}));
    CHECK((LitbusMeeting::sideways({0, 0}, 1, 2, false, false, field) == Cell{1, 0}));
    CHECK((LitbusMeeting::sideways({1, 0}, 1, 3, false, false, field) == Cell{3, 0}));

    CHECK((LitbusMeeting::sideways({3, 0}, -1, 4, false, false, field) == Cell{2, 0}));
    int position = 5;
    CHECK((LitbusMeeting::upDown({1, 1}, 1, position, 8) == Cell{1, 0}));
    CHECK((LitbusMeeting::upDown({1, 0}, -1, position, 8) == Cell{1, 1}));
    CHECK_EQ(position, 5);
    // The two who stay: first from one to the other, then out to the field if there is a ninth player.
    position = 0;
    CHECK((LitbusMeeting::upDown({-1, -1}, 1, position, 9) == Cell{-1, -1}));
    CHECK_EQ(position, 1);
    CHECK((LitbusMeeting::upDown({-1, -1}, 1, position, 9) == Cell{1, 0}));
    CHECK((LitbusMeeting::upDown({-1, -1}, 1, position, 8) == Cell{-1, -1}));
    CHECK_EQ(position, 0);
    // From the two who stay, with somebody else chosen still: that one counts as the second (0x5875b0).
    position = 4;
    CHECK((LitbusMeeting::upDown({-1, -1}, 1, position, 9) == Cell{1, 0}));
    CHECK_EQ(position, 4);
    CHECK((LitbusMeeting::upDown({-1, -1}, -1, position, 9) == Cell{-1, -1}));
    CHECK_EQ(position, 0);

    CHECK_EQ(LitbusMeeting::rowFor(120.0f, 100.0f, 4, 9), 0);
    CHECK_EQ(LitbusMeeting::rowFor(121.0f, 100.0f, 4, 9), 4);
    CHECK_EQ(LitbusMeeting::rowFor(5000.0f, 100.0f, -1, 9), 8);
}

void sculptures() {
    using Game = LitbusSculptures;
    using From = Game::Choice::From;
    // Three pieces: a main one, one that needs it and not the third, and the third, which must not be there.
    const std::vector<int32_t> numbers{1, -1, -1, -1, -1, -1, 1, 0, 0, 0, 2, 0, -1, 2, -1, -1, 1, 1, 0, 0, 4, -1, -1, -1, -1, -1, 2, 2, 7, 9};
    const auto parts = Game::partsFrom(numbers);
    CHECK_EQ(parts.size(), size_t{3});
    CHECK_EQ(parts[2].x, 7);
    CHECK_EQ(parts[1].without[0], 2);
    Game::There there{};
    CHECK(Game::mayCome(parts, there, 0));
    CHECK(!Game::mayCome(parts, there, 1));
    CHECK(!Game::mayCome(parts, there, 2));
    there[0] = true;
    CHECK(!Game::mayCome(parts, there, 0));
    CHECK(Game::mayCome(parts, there, 1));
    CHECK(Game::mayCome(parts, there, 2));
    CHECK(!Game::complete(parts, there));
    there[1] = true;
    CHECK(Game::complete(parts, there));
    there[2] = true;
    CHECK(!Game::complete(parts, there));

    // How many numbers a choice takes.
    const std::array<int32_t, 2> chances{0, 100};
    RandomGenerator random(9), twin(9);
    CHECK(Game::choose(0, 0, 0, 0, chances, random).from == From::None);
    auto choice = Game::choose(4, 0, 0, 1, chances, random);  // nothing else to come: one draw
    CHECK(choice.from == From::Free);
    CHECK_EQ(choice.index, twin.next() % 4);
    choice = Game::choose(4, 1, 3, 0, chances, random);  // never: the chance, then the piece
    twin.next();
    CHECK(choice.from == From::Free);
    CHECK_EQ(choice.index, twin.next() % 4);
    choice = Game::choose(4, 1, 3, 1, chances, random);  // always
    twin.next();
    CHECK(choice.from == From::Extra);
    CHECK_EQ(choice.index, twin.next() % 3);
    CHECK(Game::choose(4, 1, 0, 1, chances, random).from == From::None);
    twin.next();
    CHECK(Game::choose(0, 0, 3, 1, chances, random).from == From::Extra);
    twin.next();
    CHECK_EQ(random.next(), twin.next());

    CHECK_EQ(Game::resultOf(19), 0);
    CHECK_EQ(Game::resultOf(20), 1);
    CHECK_EQ(Game::resultOf(35), 2);
    CHECK_EQ(Game::resultOf(44), 3);
    CHECK_EQ(Game::resultOf(45), 4);
    CHECK((Game::orderOf(3) == std::array<int, 3>{1, 2, 0}));
    CHECK_EQ(Game::roomFor(1, 3), 0u);
    CHECK(Game::roomFor(1, 4) != 0);
}

void swing() {
    using Game = LitbusSwing;
    CHECK_EQ(Game::resultOf(270, 301), 0);
    CHECK_EQ(Game::resultOf(269, 300), 1);
    CHECK_EQ(Game::resultOf(94, 94), 1);
    CHECK_EQ(Game::resultOf(93, 243), 3);
    CHECK_EQ(Game::resultOf(243, 93), 4);
    CHECK_EQ(Game::resultOf(93, 242), 2);

    RandomGenerator random(3), twin(3);
    Game::Gauge gauge;
    gauge.step(1, random);
    const int period = twin.next() % 18 * 2 + 24;
    CHECK_EQ(gauge.period, period);
    CHECK_EQ(gauge.value, 0);
    int top = 0;
    for (int i = 1; i < period; ++i) gauge.step(1, random), top = std::max(top, gauge.value);
    CHECK_EQ(top, 301);
    CHECK_EQ(gauge.passed, 0);
    gauge.value = 301;
    CHECK_EQ(gauge.shown(), 300);
    gauge.step(1, random);  // each way up and down has its own time
    CHECK_EQ(gauge.period, twin.next() % 18 * 2 + 24);
}

}  // namespace

void litbusMatchTests() {
    rules();
    match();
    meeting();
    sculptures();
    swing();
}

}  // namespace luca_tests

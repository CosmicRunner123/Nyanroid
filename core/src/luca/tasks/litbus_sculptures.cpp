// Putting four things together in Little Busters! English Edition: tasks/litbus_sculptures.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_sculptures.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kSheet = 0x63c7, kBody = 0x63ce, kAnswer = 0x63ca, kCursor = 0x63cf, kBoard = 0x63cb, kDigits = 0x63cd;
constexpr int kTitle = 0x6442, kHelp = 0x63c5, kEnd = 0x63c8;
constexpr int kFirstSound = 0x3141f, kLastSound = 0x314a1;
constexpr int kNewBodySound = 0x314a1, kExtraSound = 0x31422;
constexpr int kFirstVoice = 0x3142b;  // of the remarks: theirs lie one behind the other

constexpr int kVarResult = 0x1775;
constexpr int kStep = 216;            // from place to place
constexpr int kAll = 60;              // so many are taken in a game: 0x58cac0
constexpr float kPi = 3.1415927f;     // 0x7bf930

// The remarks: for each the texts of its forms, Japanese and English, UTF-16. 0x58fe00.
struct Form {
    uint32_t japanese = 0, english = 0;
};
constexpr std::array<std::array<Form, 5>, 0x34> kRemarks{{
    {{{0x7a690c, 0x7a6940}, {0x7a699c, 0x7a69d0}, {0x7a690c, 0x7a6940}}},  // 0
    {{{0x7a6a34, 0x7a6a60}, {0x7a6aa4, 0x7a6ad0}}},  // 1
    {{{0x7a6b1c, 0x7a6b48}, {0x7a6b94, 0x7a6bc0}}},  // 2
    {{{0x7a6c18, 0x7a6c40}, {0x7a6c98, 0x7a6cc0}, {0x7a6c98, 0x7a6cc0}}},  // 3
    {{{0x7a6d24, 0x7a6d48}, {0x7a6d24, 0x7a6d48}}},  // 4
    {{{0x7a6da0, 0x7a6dd0}, {0x7a6e34, 0x7a6e68}, {0x7a6e34, 0x7a6e68}}},  // 5
    {{{0x7a6ed4, 0x7a6f08}, {0x7a6f64, 0x7a6f08}}},  // 6
    {{{0x7a6f94, 0x7a6f08}, {0x7a6fc0, 0x7a6ff0}}},  // 7
    {{{0x7a7060, 0x7a7098}, {0x7a710c, 0x7a7098}}},  // 8
    {{{0x7a7144, 0x7a7164}, {0x7a719c, 0x7a7164}, {0x7a719c, 0x7a71bc}, {0x7a71ec, 0x7a720c}, {0x7a719c, 0x7a71bc}}},  // 9
    {{{0x7a7240, 0x7a7268}, {0x7a72bc, 0x7a72e8}, {0x7a72bc, 0x7a72e8}}},  // 10
    {{{0x7a7348, 0x7a7380}, {0x7a7348, 0x7a7380}}},  // 11
    {{{0x7a73f4, 0x7a7420}, {0x7a7484, 0x7a74b0}, {0x7a7484, 0x7a74b0}}},  // 12
    {{{0x7a751c, 0x7a7558}, {0x7a75c0, 0x7a75f8}, {0x7a75c0, 0x7a75f8}}},  // 13
    {{{0x7a765c, 0x7a75f8}, {0x7a765c, 0x7a7690}}},  // 14
    {{{0x7a7700, 0x7a7738}, {0x7a7700, 0x7a7738}}},  // 15
    {{{0x7a77b0, 0x7a77e0}, {0x7a7830, 0x7a7860}}},  // 16
    {{{0x7a78d0, 0x7a78f8}, {0x7a78d0, 0x7a78f8}}},  // 17
    {{{0x7a7950, 0x7a7980}, {0x7a79f0, 0x7a7a20}, {0x7a79f0, 0x7a7a20}}},  // 18
    {{{0x7a7a98, 0x7a7ad0}, {0x7a7b2c, 0x7a7ad0}}},  // 19
    {{{0x7a7b60, 0x7a7b90}, {0x7a7b60, 0x7a7b90}, {0x7a7b60, 0x7a7bf0}}},  // 20
    {{{0x7a7c54, 0x7a7c80}, {0x7a7ce8, 0x7a7d18}}},  // 21
    {{{0x7a7d80, 0x7a7db0}, {0x7a7d80, 0x7a7db0}}},  // 22
    {{{0x7a7e00, 0x7a7e30}, {0x7a7e80, 0x7a7eb0}}},  // 23
    {{{0x7a7f04, 0x7a7f30}, {0x7a7f7c, 0x7a7fa8}}},  // 24
    {{{0x7a7ff0, 0x7a8038}, {0x7a7ff0, 0x7a8038}}},  // 25
    {{{0x7a80c8, 0x7a8100}, {0x7a80c8, 0x7a8100}}},  // 26
    {{{0x7a8168, 0x7a8198}}},  // 27
    {{{0x7a81f4, 0x7a8228}, {0x7a81f4, 0x7a8228}}},  // 28
    {{{0x7a8284, 0x7a82b0}, {0x7a8308, 0x7a8338}}},  // 29
    {{{0x7a83a0, 0x7a83d0}, {0x7a83a0, 0x7a83d0}}},  // 30
    {{{0x7a8438, 0x7a8468}, {0x7a8438, 0x7a8468}}},  // 31
    {{{0x7a84b8, 0x7a84e0}, {0x7a84b8, 0x7a84e0}}},  // 32
    {{{0x7a8530, 0x7a854c}, {0x7a8530, 0x7a854c}}},  // 33
    {{{0x7a8588, 0x7a85b8}, {0x7a8608, 0x7a8638}}},  // 34
    {{{0x7a869c, 0x7a86c8}, {0x7a869c, 0x7a86c8}}},  // 35
    {{{0x7a8730, 0x7a8758}, {0x7a8730, 0x7a8758}}},  // 36
    {{{0x7a87b4, 0x7a87f0}, {0x7a87b4, 0x7a87f0}}},  // 37
    {{{0x7a8874, 0x7a88a0}, {0x7a8874, 0x7a8900}}},  // 38
    {{{0x7a8960, 0x7a8990}, {0x7a8960, 0x7a8990}}},  // 39
    {{{0x7a8a00, 0x7a8a38}, {0x7a8a00, 0x7a8a38}}},  // 40
    {{{0x7a8ac4, 0x7a8af0}, {0x7a8ac4, 0x7a8af0}}},  // 41
    {{{0x7a8b34, 0x7a8b70}, {0x7a8bdc, 0x7a8b70}}},  // 42
    {{{0x7a8c14, 0x7a6940}, {0x7a8c40, 0x7a6940}, {0x7a8c6c, 0x7a6940}}},  // 43
    {{{0x7a6c18, 0x7a6c40}, {0x7a6c98, 0x7a6cc0}, {0x7a6c98, 0x7a6cc0}}},  // 44
    {{{0x7a8c98, 0x7a8cc0}, {0x7a8d08, 0x7a8d30}}},  // 45
    {{{0x7a8d80, 0x7a8db8}, {0x7a8e38, 0x7a8db8}}},  // 46
    {{{0x7a8e6c, 0x7a8ea0}, {0x7a8e6c, 0x7a8ea0}}},  // 47
    {{{0x7a8ef8, 0x7a8f28}, {0x7a8ef8, 0x7a8f28}}},  // 48
    {{{0x7a8f7c, 0x7a8fb0}, {0x7a8f7c, 0x7a8fb0}, {0x7a8f7c, 0x7a8fb0}}},  // 49
    {{{0x7a900c, 0x7a9040}, {0x7a900c, 0x7a9040}, {0x7a900c, 0x7a9040}}},  // 50
    {{{0x7a9098, 0x7a90d0}, {0x7a9138, 0x7a90d0}}},  // 51
}};

bool alone(const Keys& keys, uint64_t wanted) { return (keys.held & ~wanted) == 0 && keys.isPressed(wanted); }  // 0x434290

int countThere(const LitbusSculptures::There& there, int from, int count) {
    return static_cast<int>(std::count(there.begin() + from, there.begin() + from + count, true));
}

bool fades(const Image& image) {  // 0x462670
    return image.stateNow() != -1 && image.alpha.edgeLength != 0.0f && image.visible;
}

}  // namespace

LitbusSculptures::LitbusSculptures(Engine& engine)
    : LitbusEffect(engine), things_(engine), board_(engine), titles_(engine), pieces_(engine) {
    shade_.skips = true;  // 0x10270e8
    stepsItself(shade_);
    if (!engine.exe) return;
    const ExeImage& exe = *engine.exe;
    parts_ = partsFrom(readExeNumbers(exe, little_busters::kSculptureParts));
    chances_ = readExeNumbers(exe, little_busters::kSculptureChances);
    room_ = readExeNumbers(exe, little_busters::kSculptureRoom);
    cuts_ = LitbusCuts(exe, little_busters::kSculptureCuts);
}

// ---- arithmetic

std::vector<LitbusSculptures::Part> LitbusSculptures::partsFrom(std::span<const int32_t> n) {
    std::vector<Part> parts;
    for (size_t i = 0; i + 10 <= n.size(); i += 10)
        parts.push_back({n[i], {n[i + 1], n[i + 2]}, {n[i + 3], n[i + 4], n[i + 5]}, n[i + 6], n[i + 7], n[i + 8], n[i + 9]});
    return parts;
}

bool LitbusSculptures::complete(Parts parts, const There& there) {
    for (size_t i = 0; i < parts.size(); ++i)
        if ((parts[i].wanted == 1 && !there[i]) || (parts[i].wanted == 2 && there[i])) return false;
    return true;
}

bool LitbusSculptures::mayCome(Parts parts, const There& there, int part) {
    const auto isThere = [&](int32_t i) { return there[static_cast<size_t>(i)]; };
    const auto mainThere = [&] {
        for (size_t i = 0; i < parts.size(); ++i)
            if (parts[i].group == 1 && there[i]) return true;
        return false;
    };
    const Part& p = parts[static_cast<size_t>(part)];
    if (isThere(part) || p.cut < 0) return false;
    for (const int32_t i : p.needs)
        if (i >= 0 && !isThere(i)) return false;
    for (const int32_t i : p.without)
        if (i >= 0 && isThere(i)) return false;
    if (p.group == 1) return !mainThere();
    if (p.group == 2 || p.group == 4 || p.group == 5) return mainThere();
    return true;
}

LitbusSculptures::Verdict LitbusSculptures::judge(int kind, Parts parts, const There& t, RandomGenerator& random) {
    // All that come by themselves are there and a main one, but it is not complete.
    const auto mainAlone = [&] {
        bool main = false;
        for (size_t i = 0; i < parts.size(); ++i) {
            if (parts[i].group == 0 && !t[i]) return false;
            if (parts[i].group == 1 && t[i]) main = true;
        }
        return main;
    };
    const auto coin = [&](int first) { return Verdict{first + (random.next() & 1), false}; };
    const auto wrong = [](int remark) { return Verdict{remark, false}; };
    if (kind == 0) {  // 0x58f8d0
        const int extra = countThere(t, 11, 9);
        if (!t[0] && !t[1] && !t[2] && !t[11]) return wrong(0);
        if (complete(parts, t)) return {9, true};
        if (mainAlone()) return wrong(0xf + random.next() % 6);
        if (extra >= 8) return wrong(0xd);
        if (!t[0] && !t[1] && !t[2]) return wrong(0xa);
        if (!t[0]) return wrong(1);
        if (!t[1]) return wrong(2);
        if (!t[2]) return wrong(0xe);
        if (!t[3] && !t[13]) return wrong(3);
        if (t[7]) return wrong(6);
        if (t[8]) return wrong(7);
        if (t[9] && t[10]) return wrong(8);
        if (extra >= 5) return wrong(0xc);
        if (t[3] && !t[4] && !t[5] && !t[6]) return wrong(4);
        if (!t[3] || !t[4] || !t[5] || !t[6]) return wrong(5);
        return extra >= 3 ? wrong(0xc) : coin(0x11);
    }
    if (kind == 1) {  // 0x58f407
        if (!t[0] && !t[1] && !t[2]) return wrong(0x15);
        if (complete(parts, t)) return {0x21, true};
        if (mainAlone()) return wrong(0x25 + random.next() % 6);
        if (countThere(t, 9, 8) >= 7) return wrong(0x24);
        if (!t[0] && !t[2] && t[3]) return wrong(0x22);
        if (!t[0] || !t[1]) return wrong(0x16);
        if (!t[2]) return wrong(0x17);
        if (!t[3]) return coin(0x18);
        if (t[4]) return wrong(0x20);
        if (t[5]) return wrong(0x1b);
        if (t[6]) return coin(0x1c);
        if (t[7]) return coin(0x1e);
        return wrong(t[8] ? 0x1a : 0x23);
    }
    if (kind != 2) return {};
    const int extra = countThere(t, 7, 13);  // 0x58ee31
    if (!t[0] && extra == 0) return wrong(0x2b);
    if (complete(parts, t)) return {9, true};
    if (t[0] && t[1] && t[2] && t[4] && t[5] && t[6]) return coin(0xf);
    if (extra >= 10) return wrong(0xd);
    if (!t[0]) return wrong(0xa);
    // (0x58f159 asks for the first piece once more and would say 0x2c without it.)
    if (t[1] && !t[2]) return wrong(extra > 0 ? 0x2e : 0x2d);
    if (t[3]) return wrong(0x33);
    if (extra == 0) {  // the last piece: good enough
        if (countThere(t, 4, 3) >= 2) return {0x32, true};
        for (const auto& [piece, remark] : {std::pair{size_t{4}, 0x2f}, std::pair{size_t{5}, 0x30}, std::pair{size_t{6}, 0x31}})
            if (t[piece]) return {remark, true};
    }
    return extra >= 7 ? wrong(0xc) : coin(0x11);
}

LitbusSculptures::Choice LitbusSculptures::choose(int free, int attached, int extra, int passed, std::span<const int32_t> chances,
                                                  RandomGenerator& random) {
    using From = Choice::From;
    if (free > 0) {
        if (attached == 0 && extra == 0) return {From::Free, random.next() % free};
        const int32_t chance = passed >= 0 && passed < static_cast<int>(chances.size()) ? chances[static_cast<size_t>(passed)] : 0;
        if (random.next() % 100 >= chance) return {From::Free, random.next() % free};
        return extra > 0 ? Choice{From::Extra, random.next() % extra} : Choice{};
    }
    // Of the extra ones only the first can come, as one more among the attached.
    const int count = attached + (extra > 0 ? 1 : 0);
    if (count == 0) return {};
    const int index = random.next() % count;
    return index < attached ? Choice{From::Attached, index} : Choice{From::Extra, 0};
}

std::array<int, 3> LitbusSculptures::orderOf(int number) {
    constexpr std::array<std::array<int, 3>, 6> kOrders{{{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}}};
    return kOrders[static_cast<size_t>(number)];
}

int LitbusSculptures::resultOf(int score) { return score < 20 ? 0 : score < 35 ? 1 : score < 40 ? 2 : score < 45 ? 3 : 4; }

uint32_t LitbusSculptures::roomFor(int kind, int part) {
    if (kind == 0) return part >= 7 && part <= 9 ? 0x896838 : 0;
    if (kind == 1) return part >= 4 && part <= 7 ? 0x896828 : part == 8 ? 0x8967e8 : 0;
    if (kind != 2) return 0;
    return part == 9 ? 0x8967c8 : part == 13 ? 0x8967ac : part == 16 ? 0x896790 : part == 19 ? 0x896774 : 0;
}

// ---- the start

void LitbusSculptures::listFiles(FileList& files) {
    files.add(FileKind::Images, kTitle);
    for (int id = kHelp; id <= kCursor; ++id) files.add(FileKind::Images, id);
    for (int id = kFirstSound; id <= kLastSound; ++id) files.add(FileKind::Effects, id);
}

void LitbusSculptures::letGo() {
    cursor_ = digitTens_ = digitOnes_ = scoreBoard_ = nullptr;
    cutOuts_ = {};
    for (PlaceOf& place : places_) {
        for (ImageRef*& part : place.parts) {
            if (part) part->drop();
            part = nullptr;  // they are pieces_', which is empty after the end
        }
        place.kind = place.voice = place.channel = 0;
        place.waits = place.taken = false;
        place.body = place.answer = nullptr;
        place.left = 0;
    }
}

void LitbusSculptures::onStart() {
    left_ = (engine_.width - 960) / 2;
    top_ = 0;  // [0xf5e918]
    hold();
    drawn_ = false;
    if (Image& date = engine_.screen().picture(4, 0); date.stateNow() != -1) slideY(date, -0xa0, 20);  // [0xee00f4]
    letGo();
    random_.seed(seedNow());
    for (size_t i = 0; i < order_.size(); i += 3) std::ranges::copy(orderOf(random_.next() % 6), order_.begin() + static_cast<ptrdiff_t>(i));
    next_ = score_ = taken_ = 0;
    chosen_ = -1;
    takesInput = true;
    tasks().findActive();
    shade_.put(0x40);
    shade_.rise(30);
    pressed_.fill(-1);
    script().marks.windowBusy = 1;
    script().marks.filmRuns = true;
    bodies_.unlink();
    field_.unlink();
    field_.add(0, {64.0f, 192.0f, 864.0f, 192.0f});
    engine_.messageWin().close(20, false);
}

void LitbusSculptures::openPictures() {
    Image& timeBoard = open(board_, kBoard);  // +0xcb0
    scoreBoard_ = &board_.add(timeBoard);
    digitTens_ = &open(board_, kDigits);
    digitOnes_ = &open(board_, kDigits);
    pieces_.updates = false;  // the task's own array of pictures, in no list (0x58b4e0): only what draws them moves them on
    for (int i = 0; i < kPlaces; ++i) {
        PlaceOf& place = places_[static_cast<size_t>(i)];
        place.body = &open(things_, kBody);
        place.answer = &open(things_, kAnswer);
        TouchAreas::Area area;
        area.id = i;
        area.box = [body = place.body] { return TouchAreas::Box{body->left(), body->top(), body->width, body->height}; };
        bodies_.add(std::move(area));
        for (ImageRef*& part : place.parts)
            part = &pieces_.addRef();
    }
    cursor_ = &open(things_, kCursor);
    Image& sheet = open(things_, kSheet);
    for (size_t i = 0; i < cutOuts_.size(); ++i) {
        cutOuts_[i] = &things_.add(sheet);
        cuts_.set(*cutOuts_[i], little_busters::kSculptureCuts.address, static_cast<int>(i));
    }
    drawn_ = true;

    timeBoard.setSource(0.0f, 91.0f, 299.0f, 155.0f);
    timeBoard.setPlace(0x376, -155);
    showAs(timeBoard, 20, 0, 0);
    slideY(timeBoard, 0, 20);
    scoreBoard_->setSource(0.0f, 0.0f, 213.0f, 87.0f);
    scoreBoard_->setPlace(0x76, -87);
    showAs(*scoreBoard_, 20, 0, 0);
    slideY(*scoreBoard_, 0, 20);
    showAs(*digitTens_, 20, 0, 0);
    showAs(*digitOnes_, 20, 0, 0);
}

void LitbusSculptures::title() {
    Image &name = open(titles_, kTitle), &help = open(titles_, kHelp);
    name.delay = 15;  // +0x58c
    showAs(name, 30, 0, 0);
    name.setPlace(0, Image::kMiddle);
    help.delay = 15;
    showAs(help, 0, 0, 0);
    help.setPlace(engine_.width, Image::kMiddle);
    slideX(help, 0, 30);
    waitWhileMoving(titles_, false);
    const Input& input = *engine_.input;
    while (!input.keys.isPressed(bits(Key::Decide, Key::Space)) && !input.pointers.firstPress()) Fiber::yield();
    name.fadeOut(30);
    help.fadeOut(30);
    waitWhileMoving(titles_, false);
}

// ---- the game

void LitbusSculptures::main() {
    script().marks.swipe = 0;  // 0x58be5b
    openPictures();
    title();
    Fiber::yield();  // 0x58c7d0: the loop for the press was left in its middle ([+0x9c0] stays), so the next one waits a frame
    appear();
    for (;;) {
        // One place without anything that could still come waits; when all do, the game is over.
        if (taken_ >= kAll || std::ranges::all_of(places_, &PlaceOf::waits)) break;
        quietVoices();
        newBodies();
        nextPart();
        if (input()) {
            for (PlaceOf& place : places_) clear(place);
            fadeOutAll(things_, 30);
            shade_.fall(30);
            setVariable(kVarResult, 0);
            return finish();
        }
        Fiber::yield();
    }
    Fiber::yield();
    result();
    finish();
}

void LitbusSculptures::bodyAt(PlaceOf& place, int number, int frames) {
    place.body->setPlace(left_ + 0x40 + kStep * number, top_ + 0x84);
    showAs(*place.body, frames, 0, 0);
    slideY(*place.body, top_ + 0xc0, 20);
}

void LitbusSculptures::nextKind(PlaceOf& place) {
    place.kind = order_[static_cast<size_t>(next_)];
    next_ = (next_ + 1) % static_cast<int>(order_.size());
}

void LitbusSculptures::appear() {  // 0x58c833: one after the other, in any order
    std::array<bool, kPlaces> done{};
    for (int delay = 0; delay < kPlaces * 12; delay += 12) {
        int number = random_.next() & 3;
        while (done[static_cast<size_t>(number)]) number = random_.next() & 3;
        done[static_cast<size_t>(number)] = true;
        PlaceOf& place = places_[static_cast<size_t>(number)];
        if (isThere(*place.body)) continue;
        bodyAt(place, number, 30);
        place.body->delay = delay;
        nextKind(place);
        place.waits = false;
    }
    showAs(*cursor_, 20, 0, 0);
    putCursor();
    shines_ = clock() + 15;
    // (The exe sets no time for the pieces here, only [+0x779f8], which nobody reads: the first piece comes without a pause.)
}

void LitbusSculptures::putCursor() {
    if (chosen_ >= 0) cursor_->setPlace(left_ + kStep * chosen_ + 0x40, top_ + 0xc0);
}

void LitbusSculptures::quietVoices() {
    MessageWin& window = engine_.messageWin();
    if (!window.texts[0].hasText()) return;
    bool speaks = false;
    for (PlaceOf& place : places_) {
        if (place.voice == 0) continue;
        SoundChannel& channel = engine_.sound->effect(place.channel);
        const int id = !channel.busy() ? 0 : channel.requestedId() != 0 ? channel.requestedId() : channel.id();
        if (channel.busy() && id == place.voice) speaks = true;
        else place.voice = 0;
    }
    if (speaks) return;
    window.textsOff();
    window.nameShown = 0;
}

void LitbusSculptures::newBodies() {
    for (int i = 0; i < kPlaces; ++i) {
        PlaceOf& place = places_[static_cast<size_t>(i)];
        if (isThere(*place.body)) continue;  // 0x58cbd7: the frames count only when the last one is gone
        if (place.left > 0) {
            place.left -= frameStep();
            continue;
        }
        place.left = 0;
        if (isThere(*place.answer)) {
            place.answer->delay = 12;
            place.answer->fadeOut(12);
        }
        place.body->place[2].y.put(0.0f);  // +0x238
        bodyAt(place, i, 20);
        nextKind(place);
        place.waits = place.taken = false;
        playSound(kNewBodySound);
    }
}

LitbusSculptures::There LitbusSculptures::there(const PlaceOf& place) const {
    There there{};
    for (size_t i = 0; i < there.size(); ++i) there[i] = isThere(*place.parts[i]);
    return there;
}

LitbusSculptures::Parts LitbusSculptures::partsOf(int kind) const {
    const auto from = static_cast<size_t>(kind) * kParts;
    return from + kParts <= parts_.size() ? Parts(parts_).subspan(from, kParts) : Parts();
}

void LitbusSculptures::nextPart() {
    struct Found {
        int place = 0, part = 0;
    };
    std::vector<Found> free, attached, extra;
    std::array<int, kPlaces> freeHere;
    freeHere.fill(-1);
    const int above = random_.next() % 30 + 10;  // how far a piece falls
    for (int i = 0; i < kPlaces; ++i) {
        PlaceOf& place = places_[static_cast<size_t>(i)];
        const Parts parts = partsOf(place.kind);
        if (parts.empty()) continue;
        const There lies = there(place);
        const bool moving = std::ranges::any_of(place.parts, [](const ImageRef* part) { return slides(*part); });
        const int pause = complete(parts, lies) && place.kind != 2 ? 600 : 400;
        if (!isThere(*place.body) || slides(*place.body) || moving || milliseconds() - place.since < pause || place.taken) continue;  // 0x58d0ec, 0x58d1af: the movement alone
        place.since = milliseconds();
        place.waits = true;
        freeHere[static_cast<size_t>(i)] = 0;
        for (int n = 0; n < kParts; ++n) {
            if (!mayCome(parts, lies, n)) continue;
            const Part& row = parts[static_cast<size_t>(n)];
            if (row.cut >= static_cast<int>(cutOuts_.size())) continue;  // (the exe would read on behind them)
            ImageRef& part = *place.parts[static_cast<size_t>(n)];
            part.refer(*cutOuts_[static_cast<size_t>(row.cut)]);
            part.parent = place.body;
            part.setPlace(row.x * 960 / 800, row.y * 960 / 800 + above);
            (row.group == 0 ? free : row.group >= 4 ? extra : attached).push_back({i, n});
            if (row.group == 0) ++freeHere[static_cast<size_t>(i)];
            place.waits = false;
        }
    }
    int passed = 0;
    for (size_t i = 0; i < places_.size(); ++i) passed += freeHere[i] == 0 || places_[i].waits;
    const Choice choice = choose(static_cast<int>(free.size()), static_cast<int>(attached.size()), static_cast<int>(extra.size()), passed,
                                 chances_, random_);
    if (choice.from == Choice::From::None) return;
    const Found found = (choice.from == Choice::From::Free ? free : choice.from == Choice::From::Extra ? extra : attached)[static_cast<size_t>(choice.index)];
    PlaceOf& place = places_[static_cast<size_t>(found.place)];
    makeRoom(place, found.part);
    ImageRef& part = *place.parts[static_cast<size_t>(found.part)];
    showAs(part, 8, 0, 0);
    slideYTo(part, part.place[0].y.value() - static_cast<float>(above), 12);
    partSound(found.place, found.part);
}

void LitbusSculptures::makeRoom(PlaceOf& place, int part) {
    const uint32_t from = roomFor(place.kind, part);
    if (from == 0) return;
    const auto width = static_cast<float>(engine_.width);  // +0x9ac
    for (size_t at = (from - little_busters::kSculptureRoom.address) / 4; at + 3 <= room_.size() && room_[at] >= 0; at += 3) {
        Image& other = *place.parts[static_cast<size_t>(room_[at])];
        if (!isThere(other)) continue;
        const float dx = static_cast<float>(room_[at + 1]) * width / 800.0f, dy = static_cast<float>(room_[at + 2]) * width / 800.0f;
        other.moveSlotTo(0, other.place[0].x.value() + dx, other.place[0].y.value() + dy, 12, 0);  // 0x45d310
    }
}

void LitbusSculptures::partSound(int place, int part) {
    const auto play = [&](int channel, int id) {  // 0x46b4a0
        SoundChannel::Request request;
        request.id = id;
        engine_.sound->effect(channel).play(request);
    };
    const bool free = !engine_.sound->effect(0).busy();
    if (part >= 11) {  // (the exe has room for three kinds in a row here: 29 to 37, 45 to 57)
        if (free) play(0, kExtraSound + random_.next() % 3);
    } else if (place == 0) {
        if (free) play(0, kFirstSound + random_.next() % 3);
    } else {
        play(place, 0x31423 + 2 * place + (random_.next() & 1));
    }
}

bool LitbusSculptures::mayTake(const PlaceOf& place) const {
    return isThere(*place.body) && !slides(*place.body) && !fades(*place.body) && !place.taken;
}

bool LitbusSculptures::input() {
    if (fades(*cursor_)) return false;
    Input& input = *engine_.input;
    Pointers& pointers = input.pointers;
    const auto under = [&](const TouchAreas& areas, int i) { return pointers[i].used ? -1 : areas.at(pointers[i].position); };  // 0x4ff580
    bool onOne = false;
    for (int i = 0; i < kPlaces; ++i) {
        const Pointer& pointer = pointers[i];
        if (pointer.pressCount == 1 && !pointer.used && !pointer.usedPress) {  // 0x4fdd10
            pressed_[static_cast<size_t>(i)] = under(bodies_, i);
            chosen_ = -1;
        }
    }
    for (int i = 0; i < kPlaces; ++i)
        if (pointers.down(i) && under(bodies_, i) >= 0) onOne = true;
    const auto step = [&](int by) {
        input.hideCursor();
        shines_ = clock() + 15;
        chosen_ += by;
        if (chosen_ < 0) chosen_ = kPlaces - 1;
        if (chosen_ >= kPlaces) chosen_ = 0;
    };
    if (input.keys.isRepeated(bit(Key::Left))) step(-1);
    if (input.keys.isRepeated(bit(Key::Right))) step(1);
    if (input.keys.isPressed(bits(Key::PadX, Key::Escape, Key::W)) || input.mouse.right.clicked() ||
        (!onOne && under(field_, 0) < 0 && pointers.flicksUp()))
        return asked();
    for (int i = 0; i < kPlaces; ++i) {
        int& pressed = pressed_[static_cast<size_t>(i)];
        if (pressed < 0 || !mayTake(places_[static_cast<size_t>(pressed)])) continue;
        if (pointers.down(i)) pointers.use(i);
        take(pressed);
        pressed = -1;
    }
    if (input.keys.isPressed(bits(Key::Decide, Key::Space)) && chosen_ >= 0 && mayTake(places_[static_cast<size_t>(chosen_)])) take(chosen_);
    if (chosen_ >= 0) cursor_->visible = true;
    putCursor();
    for (int i = 0; i < kPlaces; ++i)
        if (!pointers.down(i)) pressed_[static_cast<size_t>(i)] = -1;
    return false;
}

bool LitbusSculptures::asked() {
    Dialog& dialog = engine_.dialog();
    Input& input = *engine_.input;
    dialog.shadeFade.put(0xa0);  // 0x58ddce: in the colour that the last question left, none at first (exe)
    dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, {0x7a67f8, 0x7a67e0, 0}));
    dialog.slideY = static_cast<float>(engine_.height);
    if (input.pointers.down(0)) input.pointers.use(0);
    if (input.mouse.right.held) input.mouse.right.used = true;
    input.keys.used |= input.keys.held;
    while (dialog.startedWithParents()) Fiber::yield();
    return dialog.answer == 1;
}

void LitbusSculptures::take(int number) {
    PlaceOf& place = places_[static_cast<size_t>(number)];
    place.taken = true;
    for (PlaceOf& other : places_) other.voice = other.channel = 0;
    ++taken_;
    const Verdict verdict = judge(place.kind, partsOf(place.kind), there(place), random_);
    if (verdict.remark >= 0) say(place, verdict.remark);
    if (verdict.right) {
        showAs(*place.answer, 12, 0, 0);
        place.answer->setMiddle(place.body->place[0].x.value() + static_cast<float>(place.body->canvasWidth() / 2),
                                static_cast<float>(place.body->canvasHeight() / 2 + 0xc0));
        ++score_;
    }
    if (fades(*place.body) || slides(*place.body)) return;
    place.body->fadeOut(20);
    slideY(*place.body, 0x48, 20);
    for (ImageRef* part : place.parts) {
        if (!isThere(*part)) continue;
        part->leavesAtEnd = true;
        part->fadeOut(20);
    }
    place.left = random_.next() % 30 + 10;
}

void LitbusSculptures::say(PlaceOf& place, int remark) {
    if (remark < 0 || remark >= static_cast<int>(kRemarks.size())) return;
    // How many forms there are; the voices of all of them follow one another.
    const auto formsOf = [](int n) {
        return static_cast<int>(std::ranges::count_if(kRemarks[static_cast<size_t>(n)], [](const Form& form) { return form.japanese != 0; }));
    };
    int voice = kFirstVoice;
    for (int n = 0; n < remark; ++n) voice += formsOf(n);
    const int forms = formsOf(remark), form = forms > 1 ? random_.next() % forms : 0;
    voice += form;
    const int channel = engine_.scriptSounds().pickEffect(0);  // 0x488f20
    ScriptSounds::Effect effect;                               // 0x4329b0
    effect.channel = channel;
    effect.id = voice;
    engine_.scriptSounds().playEffect(effect);
    place.voice = voice;
    place.channel = channel;
    const Form& text = kRemarks[static_cast<size_t>(remark)][static_cast<size_t>(form)];
    const auto from = [&](uint32_t address) { return utf8ToUtf16(engine_.exe->wideString(address)); };
    static_cast<EarlyMessageWin&>(engine_.messageWin()).showRemark({from(text.japanese), from(text.english), {}});
}

void LitbusSculptures::clear(PlaceOf& place) {
    if (!isThere(*place.body)) return;
    for (ImageRef* part : place.parts) {
        if (!isThere(*part)) continue;
        part->leavesAtEnd = true;
        part->fadeOut(30);
    }
}

// ---- the end

void LitbusSculptures::result() {
    setVariable(kVarResult, resultOf(score_));
    for (PlaceOf& place : places_) clear(place);
    fadeOutAll(things_, 30);
    engine_.messageWin().textsOff();
    waitWhileMoving(things_, false);
    Image& over = open(titles_, kEnd);
    showAs(over, 30, 0, 0);
    over.setPlace(Image::kMiddle, Image::kMiddle);
    waitWhileMoving(titles_, false);
    const Input& input = *engine_.input;
    for (;;) {
        Fiber::yield();
        if (alone(input.keys, bit(Key::PadR1))) return;
        if (alone(input.keys, bits(Key::Decide, Key::Space)) || input.pointers.tapped(0)) break;
    }
    fadeOutAll(titles_, 30);
    fadeOutAll(board_, 30);
    shade_.fall(30);
}

void LitbusSculptures::finish() {  // 0x58e18c
    waitWhileMoving(things_, false);
    waitWhileMoving(board_, false);
    script().startReadingAhead();
    letGo();
    Input& input = *engine_.input;
    input.pointers.use(0);
    input.mouse.useAll();
    input.mouse.ignorePosition = true;
    goOn();
    if (Image& date = engine_.screen().picture(4, 0); date.stateNow() != -1) slideY(date, 0, 20);
    script().marks.filmRuns = false;
    script().marks.windowBusy = 0;
}

void LitbusSculptures::onEnd() {
    letGo();
    script().marks.filmRuns = false;
    script().marks.windowBusy = 0;
}

// ---- drawing

void LitbusSculptures::draw(DrawStep step) {
    if (step != DrawStep::Scene || !drawn_ || engine_.images->framesStandStill) return;  // [0xee00e2], 0x58e8d8
    if (const int shade = valueOf(shade_); shade != 0) plate(0, std::min(shade, 0xff));
    if (scoreBoard_) {
        const float x = scoreBoard_->place[0].x.value() + 142.0f, y = scoreBoard_->place[0].y.value() + 35.0f;
        const auto digit = [&](Image* image, int value, float at) {
            if (!image) return;
            image->setSource(0.0f, static_cast<float>(value * 48), 50.0f, 48.0f);
            image->setPlace(at, y);
        };
        digit(digitTens_, score_ / 10, x - 50.0f);
        digit(digitOnes_, score_ % 10, x);
    }
    const auto shine = [](Image& image, int value) {  // 0x576e90
        image.params.color2 = value == 0 ? 0 : static_cast<uint32_t>(std::min(value, 0xff)) << 24 | 0xffffff;
    };
    for (PlaceOf& place : places_)
        if (place.body) shine(*place.body, 0);
    if (cursor_) {
        if (chosen_ < 0) {
            cursor_->visible = false;
        } else {
            int light = 0xff;
            if (const auto passed = static_cast<int32_t>(clock() - shines_); passed >= 0)
                light = static_cast<int>(static_cast<float>(std::cos(static_cast<double>(static_cast<float>(passed) * kPi / 15.0f))) * 127.0f + 128.0f);
            shine(*cursor_, light);
            if (Image* body = places_[static_cast<size_t>(chosen_)].body; body && isThere(*body) && !slides(*body))
                shine(*body, static_cast<int>(static_cast<float>(light) / 1.5f));
        }
    }
    things_.draw();
    board_.draw();
    titles_.draw();
    for (PlaceOf& place : places_)
        for (ImageRef* part : place.parts)
            if (part) part->draw(0xff);
}

}  // namespace nyan::luca

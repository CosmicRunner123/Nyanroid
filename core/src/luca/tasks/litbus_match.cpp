// The baseball match of Little Busters! English Edition: tasks/litbus_match.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_match.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace nyan::luca {
namespace {

using F = Fader<int>;

constexpr uint32_t kCutsAt = 0x804648;  // little_busters::kMatchCuts
constexpr int kBlackPicture = 65001;

// The states that are not the script's.
constexpr int kGivesUp = 998, kGoesBack = 999, kKeeps = 998;

// Variables of the match. A team is 0 (the player's) or 1; the side that bats is kVarHalf.
constexpr int kVarMarkA = 0x15b, kVarNoLastMark = 0x15c, kVarHalf = 0x15e, kVarTeam = 0x15f;
constexpr int kVarMayGiveUp = 0x3f4, kVarOpponents = 0x3f3;
constexpr int kVarNoNinth = 0x17d2, kVarOrder = 0x17ec, kVarPosition = 0x17fe, kVarTurn = 0x1812, kVarScore = 0x1816, kVarInnings = 0x1818;
constexpr int kVarInning = 0x182a, kVarStrikes = 0x182b, kVarBalls = 0x182c, kVarOuts = 0x182d, kVarRunnerPlace = 0x182d, kVarRunnerStep = 0x1834;
constexpr int kVarMarkTeam = 0x1861, kVarMarkB = 0x1862, kVarShown = 0x1863;
constexpr int kVarIsShown = 0x55f1, kVarGaveUp = 0x4e21, kVarAbility = 0x56a6;

constexpr int kFlights = 20;  // states 300 to 319

}  // namespace

LitbusMatch::LitbusMatch(Engine& engine) : LitbusEffect(engine), field_(engine), ball_(engine), call_(engine), result_(engine) {
    // 0x57cd70: +0x9d0, +0x9de, +0x9e2, +0x9e9, +0x9ec, +0x9ed, +0x9ef
    usesPhases = true;
    rule(TaskRule::NoSaving) = true;
    rule(TaskRule::NoRewinding) = true;
    rule(TaskRule::PlainMessage) = true;
    rule(TaskRule::NoLog) = true;
    rule(TaskRule::OneTextColour) = true;
    rule(TaskRule::NoMenus) = true;
    black_.skips = leaves_.skips = true;  // [+0xf28], [+0xf90]
    stepsItself(black_);
    stepsItself(leaves_);
    if (engine.exe) {
        cuts_ = readExeNumbers(*engine.exe, little_busters::kMatchCuts);
        places_ = readExeNumbers(*engine.exe, little_busters::kMatchRunners);
        curves_ = readExeNumbers(*engine.exe, little_busters::kMatchCurves);
    }
}

void LitbusMatch::onStart() {
    // (+0xb30 = 1: the first list follows the skipping.)
    field_.followsSkipping = 1;
    drawn_ = false;
    lamps_ = true;
    curve_ = -1;
    player_ = pose_ = -1;
    openStep_ = running_ = 0;  // +0x9f8, +0x9fc, by 0x57cf40
    random_.seed(seedNow());
}

// ---- arithmetic

int LitbusMatch::pictureOf(int player, int pose, int opponents) {
    struct Row {
        int pose;
        std::array<uint8_t, 10> picture;  // from 0x7d00 on, 0 = none
    };
    static constexpr Row kRows[] = {
        {0, {0x63, 0x3e, 0x6d, 0x26, 0x1b, 0, 0x57, 0x4a, 0x2f, 0x41}},
        {6, {0x61, 0x3d, 0x6a, 0x2c, 0x22, 0, 0x5a, 0x56, 0x37, 0x45}},
        {8, {0x63, 0x3e, 0x6c, 0x28, 0x23, 0, 0x57, 0x4d, 0x30, 0x44}},
        {9, {0x65, 0x3d, 0x6c, 0x2b, 0x1f, 0, 0x5a, 0x4e, 0x33, 0x49}},
        {10, {0x60, 0x40, 0x6e, 0x28, 0x23, 0, 0x57, 0x4a, 0x32, 0x47}},
        {13, {0x62, 0x3d, 0x6c, 0x2e, 0x1d, 0, 0x5a, 0x50, 0x35, 0x46}},
        {14, {0x63, 0x3e, 0x6d, 0x26, 0x1b, 0, 0x57, 0x4a, 0x2f, 0x41}},
        {15, {0x61, 0x3f, 0x6e, 0x2d, 0x1f, 0, 0x5a, 0x54, 0x37, 0x46}},
        {16, {0x5d, 0x3a, 0x6b, 0x28, 0x1c, 0, 0x5b, 0x4c, 0x31, 0x41}},
        {17, {0x64, 0x3d, 0x6a, 0x2a, 0x21, 0, 0x5a, 0x55, 0x37, 0x49}},
        {18, {0x61, 0x3d, 0x6d, 0x2b, 0x21, 0, 0x5a, 0x51, 0x37, 0x49}},
        {21, {0x63, 0x3b, 0x6c, 0x2b, 0x21, 0, 0x5c, 0x4a, 0x30, 0x45}},
        {22, {0x63, 0x3e, 0x6d, 0x2d, 0x1f, 0, 0x58, 0x52, 0x38, 0x45}},
        {25, {0x5f, 0x3e, 0x6d, 0x2d, 0x24, 0, 0x58, 0x4a, 0x32, 0x41}},
        {26, {0x5f, 0x3e, 0x6d, 0x2d, 0x24, 0, 0x58, 0x4a, 0x32, 0x41}},
        {27, {0x62, 0x3b, 0x6c, 0x2a, 0x21, 0, 0x59, 0x4f, 0x36, 0x49}},
        {28, {0x65, 0x3e, 0x69, 0x27, 0x1e, 0, 0x5a, 0x53, 0x33, 0x43}},
        {29, {0x5f, 0x39, 0x6a, 0x2d, 0x1a, 0, 0x58, 0x4a, 0x32, 0x42}},
        {30, {0x63, 0x3c, 0x6a, 0x2d, 0x20, 0, 0x58, 0x4a, 0x30, 0x42}},
        {33, {0x5e, 0x3a, 0x6e, 0x29, 0x25, 0, 0x5b, 0x4b, 0x34, 0x48}},
        {34, {0x66, 0x3a, 0x6b, 0x28, 0x24, 0, 0x5b, 0x4a, 0x34, 0x48}},
        {35, {0x5d, 0x39, 0x6a, 0x26, 0x1a, 0, 0x5b, 0x4c, 0x31, 0x44}},
        {36, {0x67, 0x3d, 0x6c, 0x2b, 0x21, 0, 0x5a, 0x50, 0x37, 0x46}},
        {37, {0x68, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {48, {0x67, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
        {49, {0, 0, 0, 0, 0, 0, 0x5c, 0, 0, 0}},
    };
    if (player >= 10 && player < 19) return opponents == 0 || opponents == 1 ? 0x7d08 + (player - 10) * 2 + opponents : 0;
    if (player < 0 || player >= 10) return 0;
    for (const Row& row : kRows)
        if (row.pose == pose) return row.picture[static_cast<size_t>(player)] != 0 ? 0x7d00 + row.picture[static_cast<size_t>(player)] : 0;
    return 0;
}

float LitbusMatch::heightOf(const Arc& arc, int32_t passed, int32_t began, int32_t until) {
    const float angle = static_cast<float>(passed - began) * 3.14159274f / static_cast<float>(until - began) * static_cast<float>(arc.halfTurns);
    return static_cast<float>(std::sin(static_cast<double>(angle))) * static_cast<float>(arc.height);  // 0x58157e
}

LitbusMatch::Flight LitbusMatch::flightOf(int number, int w, int h, int d) {
    // The window's places are given for a screen of 960 x 544.
    const auto window = [](int from, int to, int y) {
        Flight f;
        f.windowX = 640 * from / 960, f.windowToX = 640 * to / 960, f.windowY = 360 * y / 544;
        return f;
    };
    const auto percent = [](int part, int of) { return of * part / 100; };
    const auto way = [](Flight f, int field, int ball, int x, int y, int toX, int frames, int time, bool easesOut = false) {
        f.field = field, f.ball = ball, f.x = x, f.y = y, f.toX = toX, f.frames = frames, f.time = time, f.easesOut = easesOut;
        return f;
    };
    switch (number) {
        case 0: return way(window(500, 740, 448), 0, 1, -d, percent(76, h), w + d, 48, 800);              // 0x57dc88
        case 1: return way(window(500, 740, 72), 4, 1, percent(45, w), d + h, percent(120, w), 48, 800, true);  // 0x57ddc6
        case 2: return way(window(500, 740, 448), 0, 0, -d, percent(76, h), w + d, 60, 1000, true);       // 0x57def1
        case 3: return way(window(500, 740, 72), 4, 1, percent(57, w), percent(57, h), percent(82, w), 60, 1000);  // 0x57e003
        case 4: return way(window(780, 540, 72), 4, 1, percent(80, w), d + h, percent(51, w), 60, 1000);  // 0x57e11f
        case 5: return way(window(780, 540, 448), 0, 0, w + d, percent(76, h), -d, 60, 1000, true);       // 0x57e234
        case 6: return way(window(780, 540, 448), 0, 0, w + d, percent(76, h), -d, 60, 1000);             // 0x57e346
        case 7: return way(window(780, 540, 448), 0, 0, w + d, percent(76, h), -d, 36, 600);              // 0x57e446
        case 8: return way(window(780, 540, 448), 0, 0, percent(117, w), percent(76, h), -d, 24, 400);    // 0x57e546
        case 9: return way(window(780, 540, 388), 3, 0, percent(117, w), percent(50, h), -d, 24, 400);    // 0x57e652
        case 10: return way(window(780, 540, 388), 3, 0, percent(117, w), percent(50, h), -d, 12, 200);   // 0x57e75e
        case 11: return way(window(780, 540, 72), 4, 1, percent(80, w), percent(140, h), percent(51, w), 78, 1300);  // 0x57e86a
        case 12: return way(window(1000, 760, 72), 4, 1, percent(88, w), percent(140, h), percent(8, w), 84, 1400);  // 0x57e98e
        case 13: return way(window(720, 480, 72), 4, 1, w - d, percent(140, h), percent(-23, w), 78, 1300);  // 0x57eaaf
        case 14: return way(window(720, 480, 72), 4, 1, d + w, percent(92, h), percent(-17, w), 36, 600);    // 0x57ebc6
        case 15: return way(window(600, 360, 72), 4, 1, percent(115, w), percent(92, h), percent(-28, w), 72, 1200);  // 0x57ece2
        case 16: return way(window(472, 232, 72), 4, 1, percent(108, w), percent(92, h), percent(-37, w), 84, 1400);  // 0x57ee0b
        case 17: return way(window(632, 392, 448), 1, 0, w + d, percent(88, h), -d, 48, 800);             // 0x57ef27
        case 18: return way(window(552, 232, 448), 2, 0, percent(131, w), percent(88, h), -d, 96, 1600);  // 0x57f027
        case 19: {                                                                                       // 0x57f136
            Flight f = way(window(500, 740, 0), 3, 0, percent(-28, w), percent(50, h), percent(115, w), 24, 400);
            f.windowY = 0x68;
            return f;
        }
        default: return {};
    }
}

LitbusMatch::Digits LitbusMatch::digitsOf(int32_t value) {
    if (value >= 100) return {{value / 100 % 10, value / 10 % 10, value % 10}, 3};
    if (value >= 10) return {{value / 10, value % 10, 0}, 2};
    return {{value, 0, 0}, 1};
}

// ---- cuts

LitbusMatch::Cut LitbusMatch::cut(uint32_t table, int row) const {
    const int64_t at = (static_cast<int64_t>(table) - kCutsAt) / 2 + int64_t{row} * 4;
    if (at < 0 || at + 4 > static_cast<int64_t>(cuts_.size())) return {};
    const int32_t* const c = &cuts_[static_cast<size_t>(at)];
    return {c[0], c[1], c[2], c[3]};
}

void LitbusMatch::setCut(Image& image, uint32_t table, int row) const {
    const Cut c = cut(table, row);
    image.setSource(static_cast<float>(c.u), static_cast<float>(c.v), static_cast<float>(c.w), static_cast<float>(c.h));
}

void LitbusMatch::drawCut(Image& sheet, uint32_t table, int row, float x, float y, uint32_t colour) const {
    const Cut c = cut(table, row);
    sheet.prepare();
    DrawParams params = sheet.params;
    params.color.fill(colour);
    const float w = static_cast<float>(c.w), h = static_cast<float>(c.h);
    engine_.canvas->drawRect(params, x, y, w, h, static_cast<float>(c.u), static_cast<float>(c.v), w, h);
}

uint32_t LitbusMatch::whiteAs(const Image& image) { return (image.params.color[0] & 0xff000000u) | 0xffffffu; }

// ---- files

void LitbusMatch::listState(FileList& list, int state, int player, int pose) const {
    const auto add = [&](int from, int to) {
        for (int id = from; id <= to; ++id) list.add(FileKind::Images, id);
    };
    switch (state) {
        case 0:
            add(0x7d01, 0x7d07);
            add(0x7d6f, 0x7d7b);
            add(0x7d99, 0x7da3);
            add(0x7d89, 0x7d8c);
            add(0x7da4, 0x7da7);
            [[fallthrough]];
        case 10: add(0x7da8, 0x7daa); [[fallthrough]];
        case 20: add(0x7d04, 0x7d04); break;
        case 200:
        case 201:
        case 205:
            if (const int id = pictureOf(player, pose, variable(kVarOpponents)); id != 0) add(id, id);
            break;
        case 400: add(0x7d7c, 0x7d88); break;
        default: break;
    }
}

void LitbusMatch::letGo(int state) {
    FileList list;
    listState(list, state, player_, pose_);
    list.complete(*engine_.loader);
    for (const FileList::Entry& e : list.entries()) engine_.loader->release(e.kind, e.id);
}

void LitbusMatch::scriptCommandAhead(ScriptVm&, ScriptVm& look) {
    Context& walker = *look.asContext();
    const int state = walker.operands().i16();
    int player = 0, pose = 0;
    if (state == 200 || state == 201) {
        player = walker.value();
        pose = walker.value();
        walker.write(kVarShown, player);  // in the walk's own variables
    } else if (state == 205) {
        pose = walker.value();
        player = walker.read(kVarShown);
    }
    FileList list;
    listState(list, state, player, pose);
    list.requestOnly(*engine_.loader);
}

// ---- the script's states

void LitbusMatch::startFromScript(ScriptVm& vm) {
    Context& context = *vm.asContext();
    state_ = context.operands().i16();
    files.clear(*engine_.loader);
    if (state_ == 0) {
        listState(files, 0, 0, 0);
        if (!startedWithParents()) {
            files.complete(*engine_.loader);
            start();
        }
        hold();
        return;
    }
    if (state_ == kKeeps) return keepScript(context);
    if (!startedWithParents()) return;
    // The files of a state come first; until they are there the script says its command again.
    if (!runState(vm)) {
        vm.repeat();
        letRun();
    }
}

bool LitbusMatch::runState(ScriptVm& vm) {
    Context& context = *vm.asContext();
    std::array<int32_t, 3> args{};
    switch (state_) {
        case 200:
        case 201: args[0] = context.value(), args[1] = context.value(); break;
        case 400: args[0] = context.value(), args[1] = context.value(), args[2] = context.value(); break;
        case 10:
        case 20:
        case 205:
        case 230: args[0] = context.value(); break;
        default: break;
    }
    const int player = state_ == 205 ? player_ : args[0], pose = state_ == 205 ? args[0] : args[1];
    {
        FileList list;
        listState(list, state_, player, pose);
        if (!list.empty() && !list.allLoaded(*engine_.loader)) {
            list.requestOnly(*engine_.loader);
            return false;
        }
    }
    const auto runs = [&] {
        running_ = state_;
        hold();
    };
    if (state_ >= 300 && state_ < 300 + kFlights) {
        const int number = state_ - 300;
        const Flight cuts = flightOf(number, 0, 0, 0);
        windowOpens(cuts.field, cuts.ball);
        showBall(flightOf(number, windowW_, windowH_, ballW_), number);
        hold();
        return true;
    }
    switch (state_) {
        case -2:
        case -1:
            // (Three counters of the states that lie ready are cleared: [0xee8929], [0xee56dc], [0x9c4c7c].)
            if (state_ == -1 && kept_) takeKept(false);
            else script().history.count = script().history.place = 0;
            if (state_ == -1) kept_ = false;
            running_ = -1;
            break;
        case 1: black_.fall(30); break;
        case 2:
            black_.put(255);
            black_.rise(30);
            runs();
            break;
        case 10:
            showAs(*board_, 30, 0, 0);
            board_->setPlace(engine_.width, (windowTop() - board_->canvasHeight()) / 2);
            slideX(*board_, (engine_.width - static_cast<int>(board_->width)) / 2, 30);
            if (args[0] == 2) lamps_ = false;
            boardSince_ = clock();
            running_ = 10;
            break;
        case 15:
            if (clock() - boardSince_ < 20) return false;
            board_->fadeOut(30);
            slideX(*board_, -static_cast<int>(board_->width), 30);
            runs();
            break;
        case 20: {
            const int which = args[0];
            showAs(*word_, 0, 0, 0);
            setCut(*word_, 0x804db0, which);
            const Cut c = cut(0x804db0, which);
            word_->setCentre(static_cast<float>(c.w / 2), static_cast<float>(c.h));
            word_->setPlace(engine_.width / 2, 0x148);
            if (which == 0x10 || which == 0x11) {
                if (isThere(*results_)) word_->setPlace(engine_.width / 2, which == 0x10 ? 0x110 : 0xa6);
            } else if (which == 0xc) {
                word_->setPlace(engine_.width / 2, 0x110);
                results_->setPlace(0, 0xb0);
                resultMiddle_->setPlace((engine_.width - static_cast<int>(resultMiddle_->width)) / 2, static_cast<int>(results_->place[0].y.value()) + 0x60);
                showAs(*results_, 0, 0, 0);
                showAs(*resultMiddle_, 0, 0, 0);
            }
            break;
        }
        case 21:
            word_->fadeOut(1);
            if (isThere(*results_)) results_->fadeOut(1), resultMiddle_->fadeOut(1);
            break;
        case 30: showPlayers(); break;
        case 200:
        case 201: {
            const int id = pictureOf(player, pose, variable(kVarOpponents));
            player_ = player, pose_ = pose;
            if (id != 0) {
                if (!cutIn_->open(id)) return false;
                setVariable(kVarShown, player_);
                showAs(*cutIn_, 0, 0, 0);
                cutIn_->setPlace(state_ == 200 ? -engine_.width : engine_.width, 0);
                slideX(*cutIn_, 0, 12);
                cutIn_->move[0].kind = 2;
                cutIn_->leavesAtEnd = true;
                runs();
            }
            showName(player_);
            break;
        }
        case 202:
        case 203:
        case 204:
            slideX(*cutIn_, state_ == 202 ? -engine_.width : engine_.width, 20);
            cutIn_->move[0].kind = 1;
            cutIn_->fadeOut(20);
            player_ = -1;
            runs();
            showName(-1);
            break;
        case 205: {
            if (player_ < 0) break;
            pose_ = pose;
            const int id = pictureOf(player_, pose_, variable(kVarOpponents));
            if (id == 0) break;
            if (!cutIn_->open(id)) return false;
            showAs(*cutIn_, 0, 0, 0);
            cutIn_->setPlace(0, 0);
            cutIn_->leavesAtEnd = true;
            break;
        }
        case 220:
            cutIn_->fadeOut(0);
            player_ = -1;
            break;
        case 230:
            setVariable(kVarIsShown, player_ == args[0] ? 1 : 0);
            letRun();
            break;
        case 400: return callOut(vm, args[0], args[1], args[2]);
        default: break;
    }
    return true;
}

// 30: the board above the field, the line-up at the right, the score.
void LitbusMatch::showPlayers() {
    showAs(*inning_, 0, 0, 0);
    inning_->setPlace(-0x100, 0x15);
    slideX(*inning_, 4, 12);
    showAs(*half_, 0, 0, 0);
    half_->setPlace(-0xd8, 0x18);
    slideX(*half_, 0x2c, 12);
    showAs(*list_, 0, 0, 0);
    list_->setPlace(engine_.width, 0x65);
    slideX(*list_, engine_.width - static_cast<int>(list_->width), 12);
    lineUp();
    if (!isThere(*scorePlate_)) {
        showAs(*scorePlate_, 0, 0, 0);
        scorePlate_->setPlace(-0xa6, 0x19);
        slideX(*scorePlate_, 0x8e, 12);
        const float y = scorePlate_->place[0].y.value();
        showAs(*scoreLine_, 0, 0, 0);
        scoreLine_->setPlaceMixed(-0x130, y + 45.0f);
        slideX(*scoreLine_, 4, 12);
        showAs(*scoreSide_, 0, 0, 0);
        scoreSide_->setPlaceMixed(-0xa6, y + 44.0f);
        slideX(*scoreSide_, 0x8e, 12);
    }
    setCut(*scoreSide_, 0x804820, variable(kVarHalf));
}

// The plate with a player's name comes in from the left; without one it goes.
void LitbusMatch::showName(int player) {
    const std::array<Image*, 6> parts{plate_, name_, order_, position_, kana_, nameLine_};
    const auto shift = [](Image& image, float by) { image.moveSlotTo(0, image.place[0].x.value() + by, image.place[0].y.value(), 12, 0); };
    if (player < 0) {
        for (Image* part : parts) {
            shift(*part, -270.0f);
            part->fadeOut(12);
        }
        return;
    }
    int order = 0, position = 0;
    for (int i = 0; i < 18; ++i) {
        if (variable(kVarOrder + i) == player) order = i % 9;
        if (variable(kVarPosition + i) == player) position = i % 9;
    }
    const auto comes = [&](Image& image, int from, int y, int to) {
        showAs(image, 0, 0, 0);
        image.setPlace(from, y);
        slideX(image, to, 12);
    };
    comes(*plate_, -0x10a, 0x65, 4);
    setCut(*name_, 0x804cc8, player);
    comes(*name_, -0xf5, 0x87, 0x19);
    setCut(*order_, 0x804c30, order);
    comes(*order_, -0xa6, 0xb5, 0x68);
    setCut(*position_, 0x804be8, position);
    comes(*position_, -0x7a, 0xb5, 0x94);
    // These two end at the same column however wide they are.
    const auto ends = [&](Image& image, uint32_t table, int right, int y) {
        setCut(image, table, player);
        showAs(image, 0, 0, 0);
        image.setPlace(right - static_cast<int>(image.width), y);
        shift(image, 270.0f);
    };
    ends(*kana_, 0x804ab8, -0x48, 0x86);
    ends(*nameLine_, 0x804b50, -0x1c, 0x93);
}

void LitbusMatch::lineUp() {
    const int team = variable(kVarTeam);
    const float x = list_->place[0].x.value(), y = list_->place[0].y.value();
    const int left = static_cast<int>(x), top = static_cast<int>(y);
    for (int i = 0; i < 9; ++i) {
        const auto n = static_cast<size_t>(i);
        if (i == 8 && team == 1 && variable(kVarNoNinth) == 0) {
            rowNames_[n]->visible = rowNumbers_[n]->visible = rowPositions_[n]->visible = false;
            continue;
        }
        const int player = variable(kVarOrder + 9 * team + i);
        const auto put = [&](Image& image, uint32_t table, int row, int dx, int dy) {
            image.visible = list_->visible;
            setCut(image, table, row);
            image.setPlace(left + 10 + dx, top + 23 + 26 * i + dy);
        };
        put(*rowNames_[n], 0x804a20, player, 0, 0);
        put(*rowNumbers_[n], 0x8048e8, i, 26, 4);
        put(*rowPositions_[n], 0x804830, player, 69, 3);
    }
    const int turn = variable(kVarTurn + team);
    cursor_->visible = list_->visible;
    if (turn >= 0 && turn < 9) cursor_->setPlace(x, rowNames_[static_cast<size_t>(turn)]->place[0].y.value() + 3.0f);  // 0x582668

    static constexpr std::array<std::array<int, 2>, 5> kBases{{{68, 330}, {105, 301}, {68, 273}, {31, 301}, {68, 330}}};  // 0x582796 on: x, y
    for (int i = 0; i < 5; ++i) {
        const auto n = static_cast<size_t>(i);
        int step = variable(kVarRunnerStep + i);
        int player = variable(kVarOrder + 9 * team + variable(kVarRunnerPlace + i));
        if (i == 0) {  // the batter; he is seen once he runs
            if (step == 0) step = -1;
            player = variable(kVarOrder + 9 * team + turn);
        }
        if (i == 4) --step;
        Image& runner = *runners_[n];
        runner.visible = step >= 0 && list_->visible;
        runner.setPlace(x + static_cast<float>(kBases[n][0]), y + static_cast<float>(kBases[n][1]));  // 0x4533f0
        runner.setColor(static_cast<int>(list_->params.color[0] >> 24), 0xff, 0xff, 0xff);
        if (step < 0) continue;
        const int64_t at = (0x804930 - int64_t{kCutsAt}) / 2 + int64_t{player} * 6;
        if (at < 0 || at + 6 > static_cast<int64_t>(cuts_.size())) continue;
        const int32_t* const c = &cuts_[static_cast<size_t>(at)];  // 0x454600: its centre and the cut
        runner.setSource(static_cast<float>(c[2]), static_cast<float>(c[3]), static_cast<float>(c[4]), static_cast<float>(c[5]));
        runner.setCentre(static_cast<float>(c[0]), static_cast<float>(c[1]));
        const auto place = static_cast<size_t>(step + 4 * i) * 2;
        if (place + 1 < places_.size()) runner.setPlace2(places_[place], places_[place + 1]);
    }
}

// ---- the ball

void LitbusMatch::windowOpens(int field, int ball) {
    showAs(*window_, 24, 0, 0);
    setCut(*window_, 0x804d88, field);
    windowRegion_->setPlace(4, 4);
    windowRegion_->setSize(static_cast<int>(window_->width) - 8, static_cast<int>(window_->height) - 8);
    showAs(*windowRegion_, 0, 0, 0);
    showAs(*flying_, 24, 0, 0);
    setCut(*flying_, 0x804d78, ball);
    window_->move[0].kind = 1;
    flying_->move[0].kind = 0;
    height_ = 0.0f;
    const Cut c = cut(0x804d88, field);
    windowW_ = c.w, windowH_ = c.h;
    ballW_ = cut(0x804d78, ball).w;
}

void LitbusMatch::showBall(const Flight& flight, int curve) {
    window_->setPlace(flight.windowX, flight.windowY);
    slideX(*window_, flight.windowToX, 24);
    flying_->setMiddle(flight.x, flight.y);
    slideX(*flying_, flight.toX, flight.frames);
    flying_->move[0].delay = 24;
    if (flight.easesOut) flying_->move[0].kind = 1;
    // 0x57cb90; the last state's curve comes first in the exe.
    curve_ = (kFlights - 1 - curve) * 4;
    arc_ = 0;
    curveSince_ = milliseconds();
    curveTime_ = flight.time;
    arcBegan_ = 0;
    running_ = 300;
    ballWait_ = 12;
}

void LitbusMatch::ballMoves() {
    if (curve_ < 0) return;
    const auto at = static_cast<size_t>(curve_ + arc_) * 3;
    if (at + 3 > curves_.size()) return;
    const Arc arc{curves_[at], curves_[at + 1], curves_[at + 2]};
    const auto passed = static_cast<int32_t>(milliseconds() - curveSince_);
    const int32_t until = endOf(arc, curveTime_);
    if (passed < until) {
        height_ = heightOf(arc, passed, arcBegan_, until);
        return;
    }
    height_ = 0.0f;
    arcBegan_ = until;
    ++arc_;
    if (at + 3 >= curves_.size() || curves_[at + 3] == 0) curve_ = -1;
}

// True when the ball has arrived.
bool LitbusMatch::ballEnds() {
    if (hurried()) {
        curveSince_ -= 66;
        window_->speed = windowRegion_->speed = flying_->speed = 5;
    }
    if (ballWait_ != 0) {
        --ballWait_;
        if (hurried()) ballWait_ -= 4;
        ballWait_ = std::max(ballWait_, 0);
        curveSince_ = milliseconds();
        return false;
    }
    if (flying_->move[0].delay != 0) curveSince_ = milliseconds();
    else ballMoves();
    if (static_cast<int32_t>(milliseconds() - curveSince_) < curveTime_) return false;
    const int frames = hurried() ? 0 : 1;
    window_->fadeOut(frames);
    windowRegion_->fadeOut(frames);
    flying_->fadeOut(frames);
    return true;
}

// ---- 400: somebody calls out: his picture with lines that rush by, and a text over it for so many ms.

bool LitbusMatch::callOut(ScriptVm& vm, int kind, int32_t ms, int text) {
    callGround_->open(0x7d7c + kind);
    callSheet_->open(0x7d87 + kind);
    callRegion_->open(kBlackPicture);
    const std::vector<int32_t> texts = engine_.exe ? readExeNumbers(*engine_.exe, little_busters::kMatchNames) : std::vector<int32_t>();
    const int picture = text >= 0 && text < static_cast<int>(texts.size()) ? texts[static_cast<size_t>(text)] : 0;
    callText_->open(picture);
    callUntil_ = milliseconds() + ms;
    callSheet_->params.depthMode = 1;
    callGround_->width = static_cast<float>(engine_.width);
    callGround_->setPlace(0, 0x96);
    showAs(*callGround_, 0, 0, 0);
    callRegion_->color.fill(0);
    callRegion_->parent = callGround_;
    callRegion_->setPlace(0, 0);
    callRegion_->setSize(static_cast<int>(callGround_->width), static_cast<int>(callGround_->height) - 2);
    callRegion_->depthStep = 1;
    showAs(*callRegion_, 0, 0, 0);
    const int length = cut(0x804d60, 0).w, high = static_cast<int>(callGround_->height) - 2;
    const auto random = [this](int n) { return n == 0 ? 0 : random_.next() % n; };  // 0x4f1840
    for (size_t i = 0; i < lines_.size(); ++i) {
        ImageRef& line = *lines_[i];
        line.follow(*callSheet_);
        setCut(line, 0x804d60, i < 12 ? 0 : i < 14 ? 1 : 2);
        line.parent = callGround_;
        const int y = random(high);
        const int x = random(engine_.width + length) - length;
        line.setPlace(x, y);
        line.params.depthMode = line.place[0].y.value() + static_cast<float>(static_cast<int>(line.height)) >= static_cast<float>(high) ? 1 : 0;
        showAs(line, 0, 0, 0);
    }
    showAs(*callText_, 0, 0, 0);
    callText_->setPlaceMixed(Image::kMiddle, callGround_->place[0].y.value() + 1.0f);
    const float x = callText_->place[0].x.value(), y = callText_->place[0].y.value();
    callText_->setPlace(x - 600.0f, y);
    callText_->moveSlotTo(0, x, y, framesOf(static_cast<int>(callUntil_ - milliseconds())), 0);  // 0x45dec0
    script().marks.holdsReadingAhead = true;  // 0x8bbf75
    callText_->move[0].kind = 2;
    callText_->smooth = 1;
    running_ = 400;
    hold();
    return true;
}

void LitbusMatch::callOutMoves() {
    if (hurried()) {
        callUntil_ -= 66;
        callText_->speed = 5;
    }
    const int length = cut(0x804d60, 0).w, high = static_cast<int>(callGround_->height);
    for (size_t i = 0; i < lines_.size(); ++i) {
        ImageRef& line = *lines_[i];
        auto& place = line.place[0];
        place.x.put(place.x.held + (i < 12 ? 6.25f : i < 14 ? 9.090909f : 14.285714f));
        if (place.x.value() < static_cast<float>(engine_.width)) continue;
        place.x.put(static_cast<float>(-length));
        place.y.put(static_cast<float>(high != 0 ? random_.next() % high : 0));
        line.params.depthMode = place.y.value() + static_cast<float>(static_cast<int>(line.height)) >= static_cast<float>(high - 2) ? 1 : 0;
    }
    if (milliseconds() < callUntil_) return;
    if (!hurried() && engine_.sound->effect(7).busy()) return;  // [0xa68210]
    for (ImageRef* line : lines_) line->drop();
    for (Image* image : {callGround_, callRegion_, callSheet_, callText_}) image->drop();
    letGo(state_);
    goOn();
    script().marks.holdsReadingAhead = false;
    // (The state stays, and so does all this in every frame until the script asks for the next one: exe.)
}

// ---- its life

bool LitbusMatch::onOpen() {
    if (openStep_ == 0) {
        cutIn_ = &field_.add();
        plate_ = &open(field_, 0x7d6f);
        name_ = &open(field_, 0x7d71);
        kana_ = &open(field_, 0x7d72);
        nameLine_ = &open(field_, 0x7d74);
        order_ = &open(field_, 0x7d77);
        position_ = &open(field_, 0x7d79);
        plateDigits_ = &open(field_, 0x7d76);
        list_ = &open(field_, 0x7d99);
        cursor_ = &open(field_, 0x7da0);
        cursor_->setSource(0.0f, 0.0f, 10.0f, 16.0f);
        for (size_t i = 0; i < 9; ++i) {
            rowNames_[i] = &open(field_, 0x7d9d);
            rowNumbers_[i] = &open(field_, 0x7da1);
            rowPositions_[i] = &open(field_, 0x7d9e);
        }
        for (Image*& runner : runners_) runner = &open(field_, 0x7da3);
        lampSheet_ = &open(field_, 0x7d7b);
        half_ = &open(field_, 0x7d8a);
        inning_ = &open(field_, 0x7d8c);
        scorePlate_ = &open(field_, 0x7da4);
        scorePlate_->setSource(0.0f, 0.0f, 108.0f, 45.0f);
        scoreLine_ = &open(field_, 0x7da5);
        scoreLine_->setSource(0.0f, 0.0f, 200.0f, 3.0f);
        scoreSide_ = &open(field_, 0x7da6);
        scoreDigits_ = &open(field_, 0x7da7);
        board_ = &open(field_, 0x7da8);
        board_->setSource(0.0f, 0.0f, 380.0f, 143.0f);
        boardDigits_ = &open(field_, 0x7daa);

        window_ = &open(ball_, 0x7d07);
        windowRegion_ = &open(ball_, kBlackPicture);
        windowRegion_->color.fill(0);
        windowRegion_->parent = window_;
        windowRegion_->depthStep = 1;
        flying_ = &open(ball_, 0x7d06);
        flying_->parent = window_;
        flying_->params.depthMode = 1;
        callGround_ = &ball_.add();
        callSheet_ = &ball_.add();

        callRegion_ = &open(call_, kBlackPicture);
        for (ImageRef*& line : lines_) line = &call_.addRef();
        callText_ = &call_.add();

        results_ = &open(result_, 0x7d01);
        resultMiddle_ = &open(result_, 0x7d02);
        resultMiddle_->setSource(0.0f, 0.0f, 269.0f, 81.0f);
        resultDigits_ = &open(result_, 0x7d03);
        word_ = &open(result_, 0x7d04);

        black_.put(255);
        recordPicture(0, 0, 0x20, 0, 0);
        engine_.screen().startDraw(0, 0, -1, -1, -1, false);
        ++openStep_;
        drawn_ = true;
        return true;
    }
    if (openStep_ == 1) {
        if (stillMoves(field_)) return true;
        goOn();
        ++openStep_;
    }
    return false;  // (without +0xa50: the next phase begins in the next frame)
}

bool LitbusMatch::wantsToGiveUp() const {
    if (variable(kVarMayGiveUp) == 0 || running_ >= kGivesUp || running_ < 0) return false;
    const Input& input = *engine_.input;
    if (!input.keys.isPressed(bits(Key::PadX, Key::Escape, Key::W)) && !input.pointers.flicksUp() && !input.mouse.right.clicked()) return false;
    return !engine_.dialog().startedWithParents() && !engine_.script().context().notAtEnd && running_ != 300;
}

void LitbusMatch::giveUp() {
    Dialog& dialog = engine_.dialog();
    Input& input = *engine_.input;
    dialog.shadeFade.put(0xb4);  // 0x58075c: in the colour that the last question left, none at first (exe)
    dialog.ask(Dialog::kQuestion, exeTexts(*engine_.exe, {0x7a2afc, 0x7a2aec, 0}));
    input.keys.used |= input.keys.held;
    input.mouse.useAll();
    input.mouse.ignorePosition = true;
    dialog.slideY = static_cast<float>(engine_.height);
    if (input.pointers.down(0)) input.pointers.use(0);
    resumes_ = running_;
    running_ = kGivesUp;
}

bool LitbusMatch::onContinue() {
    if (wantsToGiveUp()) giveUp();
    switch (running_) {
        case 2:
            if (changes(black_)) break;
            word_->fadeOut(1);
            if (isThere(*results_)) {
                for (Image* image : {results_, resultMiddle_}) image->fadeOut(1);
            }
            cutIn_->fadeOut(1);  // 0x5809fc: with or without results
            goOn();
            running_ = 0;
            for (Image* image : {scorePlate_, scoreLine_, scoreSide_, list_, inning_, half_, plate_, name_, order_, position_, kana_}) image->fadeOut(0);
            nameLine_->fadeOut(1);
            break;
        case 10:
        case 15:
            if (hurried()) board_->speed = 5;
            if (changesInAnyWay(*board_)) break;
            if (running_ == 15) goOn();
            running_ = 0;
            break;
        case -1:
            if (valueOf(black_) != 255) {
                black_.put(255);
                black_.rise(30);
            }
            running_ = -2;
            [[fallthrough]];
        case -2:
            if (changes(black_)) break;
            drawn_ = false;
            engine_.screen().showPicture(kBlackPicture, 1);
            return false;
        case 200:
        case 201:
        case 202:
        case 203:
        case 204:
            if (stillMoves(field_)) break;
            goOn();
            running_ = 0;
            break;
        case 300:
            if (!ballEnds()) break;
            running_ = 0;
            goOn();
            break;
        case 400: callOutMoves(); break;
        case kGivesUp:
            if (engine_.dialog().startedWithParents()) break;
            if (engine_.dialog().answer != 1) {
                running_ = resumes_;
                break;
            }
            leaves_.put(255);
            leaves_.rise(30);
            running_ = kGoesBack;
            [[fallthrough]];
        case kGoesBack:
            hold();
            clearMarks();
            if (changes(leaves_)) break;
            drawn_ = false;
            engine_.screen().showPicture(kBlackPicture, 1);
            if (kept_) takeKept(true);
            kept_ = false;
            keptBytes_.clear();
            if (engine_.messageWin().startedWithParents()) engine_.messageWin().end();
            if (engine_.selectWin().startedWithParents()) engine_.selectWin().end();
            return false;
        default: break;
    }
    return true;
}

bool LitbusMatch::onClose() {
    script().startReadingAhead();
    goOn();
    engine_.screen().showPicture(script().context().records.picture(0, 0).picture, 30);
    return false;
}

// ---- the scenario as it was

// The state of this moment, then both ways back, as a save has them. (The exe keeps them in 0x209 slots and 0x2800 bytes.)
void LitbusMatch::keepScript(Context& context) {
    kept_ = true;
    SaveWriter out;
    SavedState::write(engine_, context, out, SavedState::Tasks::Without);
    script().writeUndo(out);
    script().writeHistory(out);
    out.u32(static_cast<uint32_t>(script().context().historySinceUndo));
    keptBytes_ = out.take();
}

void LitbusMatch::takeKept(bool andScreen) {
    Script& s = script();
    SaveReader in(keptBytes_);
    const size_t length = keptBytes_.size() >= 2 ? static_cast<size_t>(keptBytes_[0] | keptBytes_[1] << 8) : 0;
    if (andScreen) {
        SavedState state;
        const ByteSpan own = in.bytes(std::min(length, in.remaining()));
        state.bytes.assign(own.begin(), own.end());
        s.restore(state, true);
        s.context().fetch();
        s.setVariable(kVarGaveUp, 1);
        hold();
    } else {
        in.skip(std::min(length, in.remaining()));
    }
    s.forgetWaysBack();
    s.readUndo(in);
    s.readHistory(in);
    s.context().historySinceUndo = in.i32();
}

void LitbusMatch::writeState(Bytes& out) {
    SaveWriter own;
    own.u32(static_cast<uint32_t>(kept_ ? keptBytes_.size() : 0));
    if (kept_) {
        own.bytes(keptBytes_);
        // The variables that no save has otherwise, those from 22001 on.
        Context& context = script().context();
        const int count = context.variables.counts().temporary;
        own.u32(static_cast<uint32_t>(count * 4));
        for (int i = 0; i < count; ++i) own.u32(static_cast<uint32_t>(context.read(22001 + i)));
    }
    const Bytes& bytes = own.data();
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void LitbusMatch::readState(ByteReader& in) {
    const int32_t size = in.remaining() >= 4 ? in.i32() : 0;
    if (size <= 0 || static_cast<size_t>(size) > in.remaining()) return;
    const ByteSpan kept = in.span(static_cast<size_t>(size));
    keptBytes_.assign(kept.begin(), kept.end());
    kept_ = true;
    const int32_t length = in.remaining() >= 4 ? in.i32() : 0;
    if (length >= 4000) return;
    for (int32_t i = 0; i < length / 4 && in.remaining() >= 4; ++i) script().context().write(22001 + i, in.i32());
}

// ---- drawing

void LitbusMatch::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Message) return plate(0, valueOf(leaves_));
    if (!drawn_) return;
    if (drawStep == DrawStep::SceneOver) {
        ball_.draw();
        call_.draw();
        engine_.canvas->clipRect(0, 0, 0, 0);
        result_.draw();
        engine_.canvas->clipRect(0, 0, 0, 0);
        plate(0, valueOf(black_));
        return;
    }
    if (drawStep != DrawStep::Scene) return;
    lineUp();
    setCut(*half_, 0x804810, variable(kVarHalf));
    setCut(*inning_, 0x8047e8, variable(kVarInning));
    field_.draw();
    flying_->place[2].y.put(height_);
    drawLamps();
    const auto at = [](const Image& image, int slotY) { return static_cast<int>(slotY != 0 ? image.place[0].y.value() : image.place[0].x.value()); };
    if (isThere(*plate_) && player_ >= 0) {
        for (int i = 0; i < 7; ++i) drawPlayerNumber(variable(kVarAbility + 20 * i + player_), at(*plate_, 0) + 0xba, at(*plate_, 1) + 0x88 + 27 * i);
    }
    if (isThere(*scorePlate_)) {
        drawScore(variable(kVarScore), at(*scorePlate_, 0) - 1, at(*scorePlate_, 1) + 0xe);
        drawScore(variable(kVarScore + 1), at(*scorePlate_, 0) + 0x3f, at(*scorePlate_, 1) + 0xe);
    }
    drawBoard();
    drawResult();
}

void LitbusMatch::drawPlayerNumber(int32_t value, int x, int y) {
    std::string digits = std::to_string(value);
    if (digits.size() < 3) digits.insert(0, 3 - digits.size(), ' ');  // "%3d", 0x79f74c
    for (const char c : digits) {
        if (c >= '0' && c <= '9') drawCut(*plateDigits_, 0x804c78, c - '0', static_cast<float>(x), static_cast<float>(y), 0xffffffff);
        x += 14;
    }
}

void LitbusMatch::drawScore(int32_t value, int x, int y) {
    std::string digits = std::to_string(value);
    if (digits.size() < 2) digits.insert(0, 1, ' ');  // "%2d", 0x7a6044
    for (const char c : digits) {
        if (c >= '0' && c <= '9') drawCut(*scoreDigits_, value < 100 ? 0x804798 : 0x804748, c - '0', static_cast<float>(x), static_cast<float>(y), 0xffffffff);
        x += value < 100 ? 24 : 16;
    }
}

void LitbusMatch::drawBoard() {
    if (!isThere(*board_)) return;
    const int inning = variable(kVarInning), half = variable(kVarHalf);
    for (int side = 0; side < 2; ++side) {
        // Of the inning that is on, only the first side's number, once the other side bats.
        for (int i = 0; i <= inning; ++i)
            if (i < inning || (half == 1 && side == 0)) drawBoardNumber(variable(kVarInnings + 5 * side + i), side, i);
        drawBoardNumber(variable(kVarScore + side), side, 5);
    }
    const float x = board_->place[0].x.value() + 105.0f - 4.0f, y = board_->place[0].y.value() + 47.0f - 1.0f + 50.0f;
    const uint32_t colour = whiteAs(*board_);
    const float column = static_cast<float>(inning * 47 - 47);
    if (variable(kVarMarkA) != 0 && variable(kVarMarkTeam) == 1) drawCut(*boardDigits_, 0x804650, 0, column + x, y, colour);
    if (inning == 4 && half == 1 && variable(kVarNoLastMark) == 0) drawCut(*boardDigits_, 0x804648, 0, x + 188.0f, y, colour);
    if (variable(kVarMarkB) != 0) drawCut(*boardDigits_, 0x804650, 0, column + x, y, colour);
}

void LitbusMatch::drawBoardNumber(int32_t value, int side, int column) {
    static constexpr std::array<int, 3> kOffset{0, -3, -2}, kStep{22, 14, 9};
    const Digits digits = digitsOf(value);
    const auto size = static_cast<size_t>(digits.count - 1);
    const float x = board_->place[0].x.value() + 105.0f, y = static_cast<float>(side * 50) + (board_->place[0].y.value() + 47.0f);
    for (int i = 0; i < digits.count; ++i) {
        const float left = static_cast<float>(i * kStep[size] + kOffset[size]) + (static_cast<float>(column * 47) + x);
        drawCut(*boardDigits_, 0x804658, digits.value[static_cast<size_t>(i)] + static_cast<int>(size) * 10, left, y, whiteAs(*board_));
    }
}

void LitbusMatch::drawResult() {
    if (!isThere(*results_)) return;
    const int x = static_cast<int>(resultMiddle_->place[0].x.value()), y = static_cast<int>(results_->place[0].y.value()) + 0x92;
    drawResultNumber(variable(kVarScore), x, y);
    drawResultNumber(variable(kVarScore + 1), x + 0xa7, y);
}

void LitbusMatch::drawResultNumber(int32_t value, int x, int y) {
    const Digits digits = digitsOf(value);
    const int step = digits.count == 3 ? 0x22 : 0x33;
    x += 0x33 - step * digits.count / 2;
    for (int i = 0; i < digits.count; ++i)
        drawCut(*resultDigits_, 0x804e40, digits.value[static_cast<size_t>(i)] + (digits.count == 3 ? 10 : 0), static_cast<float>(x + i * step), static_cast<float>(y), whiteAs(*results_));
}

void LitbusMatch::drawLamps() {
    if (!lamps_ || !isThere(*list_)) return;
    const float x = list_->place[0].x.value() + 141.0f + 32.0f, y = list_->place[0].y.value();
    const auto row = [&](int number, int most, int which, float down) {
        const int count = std::min(variable(number), most);
        for (int i = 0; i < count; ++i) drawCut(*lampSheet_, 0x8048d0, which, x + static_cast<float>(i * 13), y + down, whiteAs(*list_));
    };
    row(kVarBalls, 3, 1, 279.0f);
    row(kVarStrikes, 2, 0, 301.0f);
    row(kVarOuts, 2, 2, 323.0f);
}

}  // namespace nyan::luca

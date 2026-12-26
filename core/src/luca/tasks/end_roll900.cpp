#include "nyan/luca/tasks/end_roll900.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kMusic = 100025;
constexpr float kMusicVolume = 1.4375f;
constexpr int kWhitePicture = 65000;
constexpr int kGlideFrames = 28;

// Milliseconds: the exe has the products, all of them multiples of one length of the music.
constexpr float kGlideTime = 0x1.dc30c4p+8f;    // 476.19
constexpr float kTextTime = 0x1.dc30c4p+9f;     // 952.38
constexpr float kLongText = 0x1.dc30c4p+10f;    // 1904.76
constexpr float kHold = 0x1.dc30c4p+11f;        // 3809.52
constexpr float kLongHold = 0x1.652494p+12f;    // 5714.29
constexpr float kLongestHold = 0x1.299e7cp+13f; // 9523.81
constexpr float kOneFrame = 0x1.0aaaaap+4f;     // 16.6667
constexpr float kBeforeWhite = 0x1.0bdb6ep+14f; // 17142.86
constexpr float kWhiteTime = 10000.0f;
constexpr float kWhiteHold = 0x1.a0aaacp+11f;   // 3333.33

constexpr double kUnitMs = 16.66670036315918;  // 0x14049cdc8

// The pictures in their order; the last one goes by the operand. Then the pairs of text.
constexpr int kPictures[] = {0xd, 0x36, 0x30, 0x44, 5, 0x2c, 0x1d};
constexpr int kLastPictures[] = {0x3fb, 0x42f, 0x7e};
constexpr int kFirstText = 0x6257;
constexpr int kTexts = 15;
constexpr int kTextKind = 9;  // of the transition; the last text just appears
}  // namespace

EndRoll900::EndRoll900(Engine& engine) : AirTimedRoll(engine) {}

// Slot 38, AIR.exe 0x14035c830.
void EndRoll900::startFromScript(ScriptVm& vm) {
    if (engine_.motion.replay >= 1 || engine_.motion.quiet) return;
    kind_ = vm.asContext()->operands().i16();
    startRoll(vm);
}

// Slot 31, AIR.exe 0x14035c9c0.
void EndRoll900::listFiles(FileList& files) {
    for (const int picture : kPictures) listPictures(files, {picture});
    for (const int picture : kLastPictures) listPictures(files, {picture});
    for (int i = 0; i < kTexts; ++i) listPictures(files, {kFirstText + i});
}

// Slot 1, AIR.exe 0x14035cb20.
void EndRoll900::beforeFibers() {
    if (holdsScript < 1 || coverRuns()) return;
    if (cancelled()) {
        darken();
        leave(kind_ == 2);
    }
    if (decided()) {
        if (!engine_.script().mayShorten()) darken();
        leave(kind_ == 2);
    }
    timer_ = static_cast<float>(static_cast<double>(timer_) + engine_.clock->units());
}

// Written out twice in slot 1. The last of the three endings also has the block's messages count as read.
void EndRoll900::leave(bool markTexts) {
    holdsScript = kOver;
    if (!markTexts) return;
    Context& context = engine_.script().context();
    for (int i = 0; i <= context.shown.index; ++i) {
        const int32_t number = context.shown.numbers[static_cast<size_t>(i)];
        if (number >= 0) context.machine().readFlags.mark(context.scriptNumber(), number);
    }
}

// Slot 12, MAIN, AIR.exe 0x14035ce90.
void EndRoll900::main() {
    constexpr float kWindowGoes = 240.0f;  // 0x14049d174
    begin();
    if (holdsScript >= 0) {
        playMusic(kMusic, 0, kMusicVolume);
        while (engine_.sound->music().position() < 0) Fiber::yield();
    }
    emptyScene();
    wait_ = 0.0f;
    shiftX_ = shiftY_ = 0;
    timer_ = 0.0f;
    for (bool first = true;; first = false) {
        if (holdsScript < 0) break;
        if (!first) Fiber::yield();  // the frame in which slot 1 ends it still runs through the rest here
        const auto elapse = [&] {
            wait_ = static_cast<float>(static_cast<double>(wait_) - engine_.clock->units() * kUnitMs);
        };
        if (timer_ >= kWindowGoes && engine_.messageWin().startedWithParents()) engine_.messageWin().close(30, true);
        elapse();
        if (wait_ > 0.0f) continue;
        wait_ = 0.0f;
        if (screenOpens()) continue;
        runStep();
        elapse();  // the new time counts from this frame on
    }
    finish(true);
}

void EndRoll900::waitFor(float wait) {
    wait_ = wait;
    ++holdsScript;
}

void EndRoll900::drawFor(float wait, int kind) {
    wait_ = wait;
    draw(static_cast<int>((wait_ / 1000.0f) * 60.0f), kind);
    ++holdsScript;
}

void EndRoll900::showPicture(int picture) {
    load(1, picture);
    draw(1);
    ++holdsScript;
    wait_ = kOneFrame;
}

void EndRoll900::showText(int picture) {
    load(4, picture);
    drawFor(kTextTime, kTextKind);
}

void EndRoll900::clear(std::initializer_list<int> pictures, float wait, int kind) {
    initPictures(pictures);
    drawFor(wait, kind);
}

void EndRoll900::coverSides(int left, int right) {
    load(2, kWhitePicture, left, 0);
    load(3, kWhitePicture, right, 0);
    const std::array<float, 4> half{0.0f, 0.0f, static_cast<float>(width / 2), static_cast<float>(height)};
    engine_.screen().picture(0, 2).asked.source = half;
    engine_.screen().picture(0, 3).asked.source = half;
    drawFor(kGlideTime);
}

void EndRoll900::coverEnds(int top, int bottom) {
    load(2, kWhitePicture, 0, top);
    load(3, kWhitePicture, 0, bottom);
    const std::array<float, 4> half{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height / 2)};
    engine_.screen().picture(0, 2).asked.source = half;
    engine_.screen().picture(0, 3).asked.source = half;
    drawFor(kGlideTime);
}

void EndRoll900::glide(int x, int y) {
    wait_ = kGlideTime;
    moveFrames_ = kGlideFrames;
    Screen& screen = engine_.screen();
    for (int i = 1; i <= 3; ++i) {
        const Image& image = screen.picture(0, i);
        // The other coordinate goes to 0, where it is.
        const int toX = x != 0 ? static_cast<int>(image.left() + static_cast<float>(x)) : 0;
        const int toY = y != 0 ? static_cast<int>(image.top() + static_cast<float>(y)) : 0;
        screen.move(0, i, 0, 0, moveFrames_, toX, toY, 0);
    }
    draw(moveFrames_);
    ++holdsScript;
}

// The switch in 0x14035ce90. Every ten steps show one picture; the counter also goes through steps that only wait.
void EndRoll900::runStep() {
    const int w = width, h = height;
    switch (holdsScript) {
        case 0:
            wait_ = kBeforeWhite;
            holdsScript = 1;
            break;
        case 1:
            load(0, kWhitePicture);
            drawFor(kWhiteTime);
            holdsScript = 0x65;
            break;
        case 0x65:
            wait_ = kWhiteHold;
            holdsScript = 2;
            break;

        case 2: showPicture(0xd); break;
        case 3:
            shiftX_ = 158;
            shiftY_ = 0;
            coverSides(-158, w - shiftX_);
            break;
        case 4: glide(shiftX_, 0); break;
        case 5: showText(0x6257); break;
        case 6: waitFor(kHold); break;
        case 7: clear({4}, kTextTime); break;
        case 8: showText(0x6258); break;
        case 9: waitFor(kLongHold); break;
        case 0xa: clear({4}, kTextTime); break;
        case 0xb: clear({1, 2, 3}, kTextTime, 3); break;

        case 0xc: showPicture(0x36); break;
        case 0xd:
            shiftX_ = 0;
            shiftY_ = 254;
            coverEnds(-254, h - shiftY_);
            break;
        case 0xe: glide(0, shiftY_); break;
        case 0xf: showText(0x6259); break;
        case 0x10: waitFor(kHold); break;
        case 0x11: clear({4}, kTextTime); break;
        case 0x12: showText(0x625a); break;
        case 0x13: waitFor(kLongHold); break;
        case 0x14: clear({4}, kTextTime); break;
        case 0x15: clear({1, 2, 3}, kTextTime, 9); break;

        case 0x16: showPicture(0x30); break;
        case 0x17:
            shiftX_ = 79;
            shiftY_ = 0;
            coverSides(shiftX_ - w / 2, w / 2 + shiftX_);
            break;
        case 0x18: glide(-shiftX_, 0); break;
        case 0x19: showText(0x625b); break;
        case 0x1a: waitFor(kHold); break;
        case 0x1b: clear({4}, kTextTime); break;
        case 0x1c: showText(0x625c); break;
        case 0x1d: waitFor(kLongestHold); break;
        case 0x1e: clear({4}, kTextTime); break;
        case 0x1f: clear({1, 2, 3}, kTextTime, 1); break;

        case 0x20: showPicture(0x44); break;
        case 0x21:
            shiftX_ = 0;
            shiftY_ = 133;
            coverEnds(shiftY_ - h / 2, h / 2 + shiftY_);
            break;
        case 0x22: glide(0, -shiftY_); break;
        case 0x23: showText(0x625d); break;
        case 0x24: waitFor(kHold); break;
        case 0x25: clear({4}, kTextTime); break;
        case 0x26: showText(0x625e); break;
        case 0x27: waitFor(kLongHold); break;
        case 0x28: clear({4}, kTextTime); break;
        case 0x29: clear({1, 2, 3}, kTextTime, 7); break;

        case 0x2a: showPicture(5); break;
        case 0x2b:
            shiftX_ = 79;
            shiftY_ = 0;
            coverSides(-79, w - shiftX_);
            break;
        case 0x2c: glide(shiftX_, 0); break;
        case 0x2d: showText(0x625f); break;
        case 0x2e: waitFor(kHold); break;
        case 0x2f: clear({4}, kTextTime); break;
        case 0x30: showText(0x6260); break;
        case 0x31: waitFor(kLongHold); break;
        case 0x32: clear({4}, kTextTime); break;
        case 0x33: clear({1, 2, 3}, kTextTime, 3); break;

        case 0x34: showPicture(0x2c); break;
        case 0x35:
            shiftX_ = 0;
            shiftY_ = 186;
            coverEnds(-186, h - shiftY_);
            break;
        case 0x36: glide(0, shiftY_); break;
        case 0x37: showText(0x6261); break;
        case 0x38: waitFor(kHold); break;
        case 0x39: clear({4}, kTextTime); break;
        case 0x3a: showText(0x6262); break;
        case 0x3b: waitFor(kLongHold); break;
        case 0x3c: clear({4}, kTextTime); break;
        case 0x3d: clear({1, 2, 3}, kTextTime, 9); break;

        case 0x3e: showPicture(0x1d); break;
        case 0x3f:
            shiftX_ = 92;
            shiftY_ = 0;
            coverSides(shiftX_ - w / 2, w / 2 + shiftX_);
            break;
        case 0x40: glide(-shiftX_, 0); break;
        case 0x41: showText(0x6263); break;
        case 0x42: waitFor(kHold); break;
        case 0x43: clear({4}, kTextTime); break;
        case 0x44: showText(0x6264); break;
        case 0x45: waitFor(kLongHold); break;
        case 0x46: clear({4}, kTextTime); break;
        case 0x47: clear({1, 2, 3}, kTextTime, 1); break;

        case 0x48:
            if (kind_ >= 0 && kind_ <= 2) load(1, kLastPictures[kind_]);
            wait_ = kLongText;
            draw(114);
            ++holdsScript;
            break;
        case 0x49:
            if (kind_ == 0 || kind_ == 2) {
                shiftY_ = 88;
                shiftX_ = 0;
            } else if (kind_ == 1) {
                shiftY_ = 196;
                shiftX_ = 0;
            }
            coverEnds(shiftY_ - h / 2, h / 2 + shiftY_);
            break;
        case 0x4a: {
            wait_ = kTextTime;
            moveFrames_ = 57;
            Screen& screen = engine_.screen();
            screen.move(0, 1, 0, 0, moveFrames_, 0, -shiftY_, 0);
            for (int i = 2; i <= 3; ++i) {
                const int y = static_cast<int>(screen.picture(0, i).top() - static_cast<float>(shiftY_));
                screen.move(0, i, 0, 0, moveFrames_, 0, y, 0);
            }
            draw(moveFrames_);
            ++holdsScript;
            break;
        }
        case 0x4b:
            load(4, 0x6265);
            drawFor(kTextTime);
            break;
        case 0x4c: waitFor(kHold); break;
        case 0x4d: clear({1, 2, 3}, kLongText); break;
        case 0x4e: waitFor(kHold); break;
        case 0x4f: clear({4}, kLongText); break;
        case 0x50: waitFor(kTextTime); break;
        default:
            wait_ = kHold;
            allBlack(static_cast<int>((wait_ / 1000.0f) * 60.0f));
            holdsScript = kOver;
            break;
    }
}

}  // namespace nyan::luca

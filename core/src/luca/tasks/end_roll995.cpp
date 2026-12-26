#include "nyan/luca/tasks/end_roll995.hpp"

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
constexpr int kMusic = 100026;
constexpr float kMusicVolume = 1.6875f;
constexpr int kStill = 0x476;
constexpr int kWhitePicture = 65000;
constexpr int kTall = 0x6250;
constexpr int kBehind = 0x6253;
constexpr int kLast = 0x6256;
constexpr int kTallEnd = -11588;   // where the tall one's upper edge goes
constexpr int kBehindAt = 5823;    // how far below the screen's lower edge the other starts
constexpr int kBehindEnd = -5765;
constexpr int kGlide = 17220;      // frames: 287 s
constexpr int kLastStep = 50;      // from 1 to here the player can end it
}  // namespace

EndRoll995::EndRoll995(Engine& engine) : AirTimedRoll(engine) {}

// Slot 38, AIR.exe 0x14035ef30.
void EndRoll995::startFromScript(ScriptVm& vm) {
    kind_ = vm.asContext()->operands().i16();
    if (engine_.motion.replay >= 1 || engine_.motion.quiet) return;
    startRoll(vm);
}

// Slot 31, AIR.exe 0x14035efd0.
void EndRoll995::listFiles(FileList& files) { listPictures(files, {kTall, kBehind, kLast, kStill}); }

// Slot 1, AIR.exe 0x14035f020.
void EndRoll995::beforeFibers() {
    if (holdsScript < 1 || holdsScript > kLastStep || coverRuns()) return;
    if (cancelled()) {
        darken();
        holdsScript = kOver;
    }
    if (decided()) {
        if (!engine_.script().mayShorten()) darken();
        holdsScript = kOver;
    }
}

// Slot 12, MAIN, AIR.exe 0x14035f270.
void EndRoll995::main() {
    begin();
    // (The music counts as heard already here; playMusic() says it again.)
    emptyScene();
    wait_ = 0.0f;
    holdsScript = 100;
    for (bool first = true;; first = false) {
        if (holdsScript < 0) break;
        if (!first) Fiber::yield();  // the frame in which slot 1 ends it still runs through the rest here
        if (wait_ > 0.0f) {
            wait_ = static_cast<float>(static_cast<double>(wait_) - engine_.clock->units());
        } else if (!screenOpens()) {
            runStep();
        }
    }
    finish(false);
}

// The switch in 0x14035f270. Its times are in 1/60 s.
void EndRoll995::runStep() {
    switch (holdsScript) {
        case 100:
            engine_.messageWin().close(120, true);
            wait_ = 120.0f;
            ++holdsScript;
            break;
        case 101:
            wait_ = 60.0f;
            holdsScript = 102;
            break;
        case 102:
            playMusic(kMusic, 0, kMusicVolume);
            load(0, kStill);
            draw(240);
            wait_ = 240.0f;
            holdsScript = 0;
            break;
        case 0:
            wait_ = 540.0f;
            holdsScript = 1;
            break;
        case 1:
            load(0, kWhitePicture);
            draw(900);
            ++holdsScript;
            wait_ = 900.0f;
            break;
        case 2:
            wait_ = 120.0f;
            holdsScript = 3;
            break;
        case 3:
            load(1, kTall, 0, height);
            load(2, kBehind, 0, height + kBehindAt);
            draw(0);
            ++holdsScript;
            break;
        case 4:
            moveFrames_ = kGlide;
            engine_.screen().move(0, 1, 0, 0, kGlide, 0, kTallEnd, 0);
            engine_.screen().move(0, 2, 0, 0, moveFrames_, 0, kBehindEnd, 0);
            draw(moveFrames_);
            ++holdsScript;
            wait_ = static_cast<float>(moveFrames_);
            break;
        case 5:
            load(1, kLast);
            draw(120);
            ++holdsScript;
            wait_ = 120.0f;
            break;
        case 6:
            wait_ = 540.0f;
            holdsScript = 7;
            break;
        case 7:
            initPictures({1});
            draw(120);
            ++holdsScript;
            wait_ = 120.0f;
            break;
        case 8:
            if (engine_.sound->music().busy()) break;
            allBlack(120);
            holdsScript = kOver;
            break;
        default: break;
    }
}

}  // namespace nyan::luca

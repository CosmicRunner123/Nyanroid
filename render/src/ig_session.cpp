#include "nyan/render/ig_session.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <tuple>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include "ig/movie_out.hpp"
#include "ig/renderer.hpp"
#include "ig/sound_out.hpp"
#include "nyan/common/error.hpp"
#include "nyan/cs2/cursor_image.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/host.hpp"
#include "nyan/ig/pe_image.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/render/display_clock.hpp"

namespace nyan::render {

namespace {

// The MK_ bits of the word OnMouseDown / OnMouseUp take (the button word after the event; Himorogi's KeyDown /
// KeyUp rebuild it from GetKeyState for Shift and Ctrl: L 1, R 2, Shift 4, Ctrl 8, M 0x10; vm.md 1).
constexpr uint32_t kMkLeft = 1, kMkRight = 2, kMkShift = 4, kMkControl = 8, kMkMiddle = 0x10;

// The pacer's period (SetMaxFPS(55), FLOWERS.exe 0x401c21; Himorogi 0x100091f0 stores 0x3E80000 / fps, 16.16 ms).
constexpr double kPeriodMs = (0x3E80000u / 55u) / 65536.0;
// fitted: Windows' default keyboard repeat (delay setting 1, about 500 ms; speed 31, about 30 a second), the
// WM_KEYDOWN repeats a held Ctrl or Shift sends; Himorogi's KeyDown forwards each one as a new button word.
constexpr uint32_t kRepeatDelayMs = 500, kRepeatMs = 33;

// The resource `type` / `id` of a PE file (the first language), as FindResource gives it; empty when it has none.
Bytes peResource(const ig::PeImage& pe, uint32_t type, uint32_t id) {
    const Bytes& b = pe.bytes();
    if (b.size() < 0x40) return {};
    const size_t nt = readLE32(&b[0x3c]);
    // The PE32 optional header's data directory 2 (resources).
    if (nt + 24 + 96 + 3 * 8 > b.size()) return {};
    const uint32_t rsrc = readLE32(&b[nt + 24 + 96 + 2 * 8]);
    if (!rsrc) return {};
    auto at = [&](uint32_t rva, size_t n) -> const uint8_t* {
        const std::optional<size_t> o = pe.offsetOf(pe.imageBase() + rva);
        return o && *o + n <= b.size() ? &b[*o] : nullptr;
    };
    // One level of IMAGE_RESOURCE_DIRECTORY: the entry with this id (or the first, for the language), as an
    // offset into the resource section with its subdirectory bit.
    auto find = [&](uint32_t dir, std::optional<uint32_t> want) -> std::optional<uint32_t> {
        const uint8_t* d = at(rsrc + dir, 16);
        if (!d) return std::nullopt;
        const size_t n = size_t{readLE16(d + 12)} + readLE16(d + 14);
        for (size_t i = 0; i < n; ++i) {
            const uint8_t* e = at(rsrc + dir + 16 + 8 * static_cast<uint32_t>(i), 8);
            if (!e) return std::nullopt;
            const uint32_t name = readLE32(e);
            if (!want || (!(name & 0x80000000u) && name == *want)) return readLE32(e + 4);
        }
        return std::nullopt;
    };
    std::optional<uint32_t> e = find(0, type);
    if (!e || !(*e & 0x80000000u)) return {};
    e = find(*e & 0x7fffffffu, id);
    if (!e || !(*e & 0x80000000u)) return {};
    e = find(*e & 0x7fffffffu, std::nullopt);
    if (!e || (*e & 0x80000000u)) return {};
    const uint8_t* entry = at(rsrc + *e, 8);  // IMAGE_RESOURCE_DATA_ENTRY: data RVA, size
    if (!entry) return {};
    const uint32_t size = readLE32(entry + 4);
    const uint8_t* data = at(readLE32(entry), size);
    return data ? Bytes(data, data + size) : Bytes{};
}

// FLOWERS.exe's cursor `id` as Himorogi's SetMouseCursor loads it (0x10003d8d..0x10003da5: LoadImageW(the exe,
// id & 0xffff, IMAGE_CURSOR, 0, 0, LR_SHARED)): the RT_GROUP_CURSOR directory (12) names its images in RT_CURSOR (1),
// each the hotspot's two words and a DIB with its AND mask. Which image: inferred, LoadImage's choice
// (LookupIconIdFromDirectoryEx: the size SM_CXCURSOR, here every image's 32 x 32, and the deepest colour not above
// the display's, a 32-bit desktop). nullopt for an id the exe does not hold (LoadImageW fails: the class cursor stays
// the arrow, 0x10003db2).
std::optional<cs2::CursorImage> exeCursor(const ig::PeImage& exe, uint16_t id) {
    const Bytes group = peResource(exe, 12, id);
    if (group.size() < 6) return std::nullopt;
    const size_t count = readLE16(&group[4]);
    uint32_t best = 0;
    int bestBits = -1;
    for (size_t k = 0; k < count && 6 + 14 * (k + 1) <= group.size(); ++k) {
        const uint8_t* e = &group[6 + 14 * k];  // width, height (doubled), planes, bit count, bytes, id: words
        const int bits = readLE16(e + 6);
        if (bits <= 32 && bits > bestBits) {
            bestBits = bits;
            best = readLE16(e + 12);
        }
    }
    if (bestBits < 0) return std::nullopt;
    const Bytes res = peResource(exe, 1, best);
    if (res.size() < 4 + 40) return std::nullopt;
    // As a .cur file (ICONDIR, one ICONDIRENTRY with the hotspot, the DIB at offset 22) for the cursor decoder.
    Bytes cur(22, 0);
    cur[2] = 2;
    cur[4] = 1;
    cur[6] = static_cast<uint8_t>(readLE32(&res[4 + 4]));
    cur[7] = static_cast<uint8_t>(static_cast<int32_t>(readLE32(&res[4 + 8])) / 2);
    cur[10] = res[0], cur[11] = res[1];  // the hotspot x
    cur[12] = res[2], cur[13] = res[3];  // y
    const uint32_t size = static_cast<uint32_t>(res.size() - 4);
    for (int k = 0; k < 4; ++k) cur[14 + k] = static_cast<uint8_t>(size >> (8 * k));
    cur[18] = 22;
    cur.insert(cur.end(), res.begin() + 4, res.end());
    return cs2::decodeCursorFile(cur);
}

// The host's own timing of its frames (Nyanroid's, not the PC's): every 2 s of calls to frame(), the time between
// calls (the display's pace), the CPU time of the game's steps and of the draw (with the pictures decoded or uploaded
// in it), and how many calls took longer than the pacer's period; logged as one line when any call in the window
// took longer than two periods (a frame a player sees missed).
struct FrameTiming {
    using Clock = std::chrono::steady_clock;
    Clock::time_point windowStart{}, lastCall{};
    int calls = 0, steps = 0, longCalls = 0;
    double worst = 0, stepSum = 0, stepMax = 0, drawSum = 0, drawMax = 0, gapMax = 0;
    double loadMs = 0;
    int loads = 0;

    template <class Say>
    void add(Clock::time_point start, Clock::time_point stepped, Clock::time_point drawn, int n, Say&& say) {
        const auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
        if (calls == 0) windowStart = start;
        const double step = ms(stepped - start), draw = ms(drawn - stepped);
        const double gap = lastCall == Clock::time_point{} ? 0 : ms(start - lastCall);
        lastCall = start;
        ++calls;
        steps += n;
        stepSum += step;
        drawSum += draw;
        stepMax = std::max(stepMax, step);
        drawMax = std::max(drawMax, draw);
        gapMax = std::max(gapMax, gap);
        if (step + draw > kPeriodMs) ++longCalls;
        worst = std::max(worst, step + draw);
        const double span = ms(drawn - windowStart);
        if (span < 2000) return;
        if (worst > 2 * kPeriodMs) {
            char line[256];
            std::snprintf(line, sizeof line,
                          "frame timing: %d calls, %d steps in %.0f ms; step avg %.2f max %.2f ms, draw avg %.2f max "
                          "%.2f ms, longest gap %.1f ms, %d over %.1f ms; pictures loaded %d in %.1f ms",
                          calls, steps, span, stepSum / calls, stepMax, drawSum / calls, drawMax, gapMax, longCalls,
                          kPeriodMs, loads, loadMs);
            say(line);
        }
        *this = FrameTiming{};
        lastCall = start;
    }
};

// Innocent Grey's Session (the four Flowers games): an ig::Game stepped once per 55 fps frame as Himorogi's
// thread loop runs UpdateFrame (vm.md 1), drawn by igr::Renderer, with the platform's input given to Script.dll's
// exports as the exe's window procedure and Himorogi pass it on, Sound.dll's streams heard through the mixer
// (igr::SoundOut), Movie.dll's movies decoded into the movie layer and heard on the Movie bus (igr::MovieOut). The
// app's buttons and menu act through the game's own window buttons and exit menu (host.hpp); the story's place is
// kept in a resume file of the PC's save format while the app is in the background.
class IgSession final : public Session {
public:
    IgSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer, Options options)
        : files_(std::make_shared<ig::GameFiles>(std::move(folder))),
          game_(std::make_unique<ig::Game>(files_)),
          options_(std::move(options)),
          sound_(mixer),
          movie_(*files_, mixer) {
        movie_.setLog([this](const std::string& m) { say(m); });
        // The game's save/ files (config.dat, savedataNN.dat) in the session's save folder, flat; with none, in
        // memory for this run. Then Initialize, which reads config.dat over the defaults (Hiver 0x1000bf7e).
        if (!options_.saveDirectory.empty())
            game_->setSaveStore(std::make_shared<ig::DirectorySaveStore>(options_.saveDirectory));
        // The player's fonts before Initialize: its interpreter constructor makes the window's text layers
        // (FUN_1001b840), which take their font then, as the PC's CreateFontIndirect finds the installed faces.
        loadFonts();
        game_->initialize();
        // FLOWERS.exe: its window's title and start-up facts, and later its cursors.
        if (std::unique_ptr<RandomAccessFile> f = files_->folder().open("FLOWERS.exe")) {
            exe_ = std::make_shared<std::optional<ig::PeImage>>(ig::PeImage::parse(f->readAll()));
            if (*exe_) startup_ = ig::readExeStartup(**exe_);
        }
        resumeAtStart();
        // The thumbnails the save code asks for (Game::thumbnail): the renderer reads them back. Asked during
        // UpdateFrame, on the thread that draws.
        game_->setThumbnailSource([this](int capture, int width, int height) {
            return renderer().thumbnail(capture, width, height);
        });
        // A picture given to a layer is decoded from then on (Renderer::prefetch; once the renderer exists, on the
        // thread that draws).
        game_->setPictureLoaded([this](const std::string& path) {
            if (renderer_) renderer_->prefetch(path);
        });
        last_ = clockNow();
        display_.start(last_);
    }
    // The host ends the session only when the player leaves the game (the app's Exit Game, the game's own quit, the
    // desktop window closed); a process the system ends in the background never gets here. Leaving is the PC's quit,
    // after which the game starts at its logos: the story's place is not kept (the global data was written by the
    // suspend() before it, as the PC's quit writes config.dat).
    ~IgSession() override {
        try {
            forgetResume();
        } catch (const std::exception&) {
        }
    }

    Engine engine() const override { return Engine::InnocentGrey; }
    ig::Game& game() { return *game_; }
    // The window's title as FLOWERS.exe makes it (CreateWindowExW's, 0x401ffb: P "FLOWERS", E "FLOWERS 2", A "FLOWERS 3",
    // H its Japanese title); without the exe, the GOG release's name.
    std::string title() const override {
        if (startup_ && !startup_->windowTitle.empty()) return startup_->windowTitle;
        return std::string("Flowers - Le Volume Sur ") + ig::volumeName(game_->volume());
    }
    int screenWidth() const override { return igr::kFrameW; }
    int screenHeight() const override { return igr::kFrameH; }
    void setLog(std::function<void(const std::string&)> log) override {
        log_ = std::move(log);
        if (!log_) return;
        // What was noticed before there was a log (the fonts, the config).
        const std::vector<std::string> pending = std::move(pendingLog_);
        pendingLog_.clear();
        for (const auto& m : pending) log_(m);
    }

    void frame(int width, int height, GLuint target) override {
        // Himorogi's pacer (FUN_1000d620): one UpdateFrame per period; when it is 250 ms or more behind it starts
        // its schedule again instead of catching up.
        const auto now = clockNow();
        const auto gapStart = last_;
        const double passed = refreshed(display_, now) * 1000;
        behind_ += passed;
        last_ = now;
        if (behind_ >= 250) {
            // The time given up passes on the PC's movie clock all the same (the graph runs on the sound's clock), so a
            // playing movie's pictures keep up with its sound. Not when the app was held (suspend(), or releaseHeld() for
            // the app menu: Android pauses the sound with both, so the movie's sound did not move on either) nor across a
            // gap of seconds. The hold counts if it came during the gap or in the second before it: GameActivity pauses
            // the sound in the event that calls releaseHeld(), and the GL thread can still draw a few frames before the
            // menu stops it.
            const bool held = heldAt_ + std::chrono::seconds(1) >= gapStart;
            if (!held && behind_ < 2000) movie_.skip(behind_ - kPeriodMs);
            behind_ = kPeriodMs;
        }
        // (Smooth motion shows the time itself, so its frames need not keep to the refreshes.)
        const double period = display_.period() * 1000;
        // A display once seen to be faster stays so through a spell of missed refreshes, which look like a slower one:
        // the pictures between are what keeps the motion even there, and going to and fro would show. (fitted: 2 s)
        if (period > 0 && period < 0.97 * kPeriodMs) slowFor_ = 0, faster_ = true;
        else if (faster_ && (slowFor_ += passed) > 2000) faster_ = false;
        const bool faster = faster_;
        int due = framesDue(behind_, passed, kPeriodMs, smooth_ && faster ? 0 : period, sinceStep_), steps = 0;
        while (due-- > 0 && !quit_) {
            step();
            ++steps;
            behind_ -= kPeriodMs;
            // One slice of a long frame per call (Game::frameOpen): the window keeps being drawn while the loop runs.
            if (game_->frameOpen()) break;
        }
        const auto stepped = std::chrono::steady_clock::now();
        if (smooth_) {
            // Only a display faster than the game has refreshes between its frames. The margin (fitted) is what the
            // measured refresh may be off by: a 60 Hz one is 8 % faster than the 55 frames a second. A refresh right on
            // a frame is a mix too: a motion's unrounded place there can be some pixels from the rounded one, and
            // showing now one and now the other would shake.
            renderBetween(width, height, faster ? std::max(static_cast<float>(behind_ / kPeriodMs), 1.0f / 64) : 0.0f,
                          target);
        } else {
            renderFrame(width, height, target);
        }
        if (steps == 0 && renderer_) renderer_->uploadAhead();
        timing_.add(now, stepped, std::chrono::steady_clock::now(), steps, [this](const std::string& m) { say(m); });
    }

    void step() override {
        if (quit_) return;
        // The PC's frame thread has not left an earlier UpdateFrame (a hang, or the dispatcher's message box it waits
        // in): nothing runs and nothing new is presented. renderFrame keeps drawing Game::frame(), the last finished
        // frame, under the serial the renderer has it by (drawn then if smooth motion showed only mixes of it): the
        // window keeps its last picture.
        if (game_->hung() || game_->messageBoxOpen()) return;
        const auto started = std::chrono::steady_clock::now();
        if (game_->frameOpen()) {
            // A long frame (Game::frameOpen): the step function's loop runs on in the same frame, with nothing
            // presented. The PC's timeGetTime moved on while it ran: the ops of the loop read it, and so does the rest
            // of the frame once the loop leaves (the sound updates' ramps and fades, Himorogi's transition step), as
            // after the message box. The clock moves on by the real time since the frame's last slice began.
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(started - openSince_);
            game_->clock().advance(static_cast<uint32_t>(ms.count()));
            openSince_ += ms;
        } else {
            openSince_ = started;
            // The movie at this frame's time: the picture its draw shows, IsComplete for its logic.
            movie_.beforeFrame(*game_);
        }
        // UpdateFrame, then the pacer's wait: the game's clock (timeGetTime) moves on by one period.
        if (!game_->updateFrame()) {
            // The run flag cleared (the quit dialog, the exit menu), or a fault that ends the PC's process
            // (fault.hpp): either way the host closes the game.
            quit_ = true;
            if (game_->crashed()) say("the game crashed, as it does on the PC: " + game_->diagnostics().crash);
            forgetResume();  // quit through the game (or ended): the next start is a fresh one, as on the PC
        } else if (game_->frozen()) {
            frozenNow();
            return;
        }
        afterStep();
    }

    // The frame stopped inside UpdateFrame: said once, the rest of the step waits (for ever after a hang; until the
    // player answers the message box; until the step's loop of a long frame leaves).
    void frozenNow() {
        report();
        if (game_->hung()) deferred_.clear();  // the window thread waits for good: its queued messages never run
        const ig::Diagnostics& d = game_->diagnostics();
        if (game_->hung() && !hangSaid_) {
            hangSaid_ = true;
            say("the game hung, as it does on the PC (its window keeps the last picture until it is closed): " +
                d.hang);
        }
        if (game_->messageBoxOpen()) {
            boxOpenedAt_ = std::chrono::steady_clock::now();
            say("the game shows a message box and waits for it, as on the PC: " + d.messageBoxCaption + ": " +
                d.messageBox);
        }
    }

    // Nyanroid's read-ahead (nothing seen or heard changes, only how long a first read takes): whenever the
    // interpreter has moved, the files the next instructions name (Game::upcomingFiles) are read ahead, the
    // pictures also decoded (Renderer::prefetch), the sounds kept as bytes (GameFiles::prefetch). The storage a
    // player's game folder is on (a memory card through Android's storage framework) reads about 60 MB a second,
    // so a background picture alone takes some 40 ms to read.
    void readAhead() {
        const ig::Interpreter& in = game_->interp();
        if (in.pc == aheadPc_ && in.scriptName == aheadScript_) return;
        aheadPc_ = in.pc;
        aheadScript_ = in.scriptName;
        constexpr size_t kInstructions = 48;
        for (const std::string& path : game_->upcomingFiles(kInstructions)) {
            const size_t dot = path.rfind('.');
            const std::string ext = dot == std::string::npos ? std::string() : path.substr(dot);
            if (ext == ".ogg") files_->prefetch(path, ig::inspectOgg);
            else if (renderer_) renderer_->prefetch(path);
        }
    }

    // The rest of a step after its UpdateFrame returned.
    void afterStep() {
        // The frame has ended: a window thread that waited for its lock (Game::windowThreadWaiting) runs the messages
        // Windows queued for the window meanwhile, in order.
        std::vector<std::function<void()>> queued = std::move(deferred_);
        deferred_.clear();
        for (auto& fn : queued) toWindow(std::move(fn));
        // MoveMouseCursor (Himorogi 0x10003b60) put the system's pointer at the frame point through the mapped rect
        // (SetCursorPos at 0x10003bf5); the WM_MOUSEMOVE that follows (FLOWERS.exe 0x401ddb) reaches MouseMove
        // (0x10009d60), which keeps that client point for the next KeyDown / KeyUp word (0x1004f4a4 / 0x1004f4a8) and
        // gives OnMouseMove its frame point (GetPosFrameBuffer). The host's own pointer is not moved here.
        if (game_->host.cursorMoved) warpedPointer(game_->host.cursorX, game_->host.cursorY);
        // What UpdateFrame did to Sound.dll's streams, to the mixer, at the frame's time.
        sound_.update(game_->sound, game_->now());
        // What it did to the movie layer (SetImage, Play, Stop, DestroyLayer).
        movie_.afterFrame(*game_);
        game_->clock().tick();
        ++frames_;
        // The held Ctrl / Shift: a key repeat when Windows would send one (with Alt down and no Ctrl, a WM_SYSKEYDOWN
        // the exe does not pass on).
        if (modifierHeld() && !systemKeys() && game_->now() >= nextRepeat_) {
            sendWord();
            nextRepeat_ = game_->now() + kRepeatMs;
        }
        // A click's press was latched by this frame: the release follows (OnMouseUp, the word without it).
        if (releaseNext_) {
            word_ &= ~releaseNext_;
            releaseNext_ = 0;
            sendWord();
        }
        report();
        // A window button the host pressed for the player and the buttons did not take (host.hpp), and the story's
        // place.
        ig::afterHostFrame(*game_);
        trackPlace();
        readAhead();
        // The frame-end captures (the transition snapshot, GetFrameImage) are of this frame's picture, so it is
        // drawn now even if it is never shown.
        const ig::Frame& f = game_->frame();
        if (f.captureSnapshot || f.captureFrame) renderer().execute(f, frames_);
    }

    void renderFrame(int width, int height, GLuint target) override {
        renderer().execute(game_->frame(), frames_);
        renderer_->present(width, height, target, shownEnlargeMode());
        const auto [lms, ln] = renderer_->takeLoadTime();
        timing_.loadMs += lms;
        timing_.loads += ln;
        viewW_ = width;
        viewH_ = height;
    }

    // Smooth motion (ig/smooth.hpp). Presentation only: the steps, the frames they draw and the captures taken of them
    // are the same with it on or off.
    bool supportsSmoothMotion() const override { return true; }
    bool smoothMotion() const override { return smooth_; }
    void setSmoothMotion(bool on) override {
        smooth_ = on;
        plannedFor_ = UINT64_MAX;
    }
    void renderBetween(int width, int height, float f, GLuint target) override {
        shown_ = static_cast<double>(frames_);
        // (A frozen game shows its last frame: the plan was for the frame that did not finish.)
        if (!smooth_ || game_->frozen() || !(f >= 1.0f / 64)) {
            renderFrame(width, height, target);
            return;
        }
        shown_ = static_cast<double>(frames_) + std::min(f, 1.0f);
        // The frame itself is not drawn where the mix is all that is seen of it: one pass over the picture for each
        // refresh, not two for those the game steps on. (A frame something is copied from was drawn in its step.)
        renderer().prepare(game_->frame(), frames_);
        if (plannedFor_ != frames_) {
            plannedFor_ = frames_;
            // Not in the middle of a long frame, nor before the first.
            const ig::Frame* next = frames_ != 0 && !game_->frameOpen() ? preview_.next(*game_) : nullptr;
            plan_ = next ? ig::planBetween(game_->frame(), *next) : ig::BetweenPlan{};
        }
        // (The next frame's draws wait for their pictures, not the display for them: one that is not there yet comes with
        // its frame.)
        std::erase_if(plan_.entering, [&](const auto& e) { return !renderer_->ready({e.op}); });
        if (!plan_.moves() || (plan_.begins && !renderer_->ready(plan_.nextOps))) {
            renderFrame(width, height, target);
            return;
        }
        renderer_->drawBetween(game_->frame(), plan_, std::min(f, 1.0f));
        renderer_->presentBetween(width, height, target, shownEnlargeMode());
        const auto [lms, ln] = renderer_->takeLoadTime();
        timing_.loadMs += lms;
        timing_.loads += ln;
        viewW_ = width;
        viewH_ = height;
    }

    uint64_t frameNumber() const override { return frames_; }
    double shownFrame() const override { return smooth_ ? shown_ : static_cast<double>(frames_); }

    void pointerMove(float x, float y) override {
        cursorShape_ = game_->host.cursor;  // WM_SETCURSOR: the class cursor shown again over the client area
        toFrame(x, y, x_, y_);
        toWindow([this, fx = x_, fy = y_] { game_->mouseMove(fx, fy); });  // OnMouseMove: the position only
    }

    void mouseButton(int button, bool down, float x, float y) override {
        pointerMove(x, y);
        const uint32_t bit = button == 1 ? kMkLeft : button == 3 ? kMkRight : button == 2 ? kMkMiddle : 0;
        if (!bit) return;
        // A click reaches the game on the button's release, as a press the next frame latches and a release
        // after it (so that a touch that turns into a gesture never clicks, cancelPress).
        if (down) {
            pending_ |= bit;
            return;
        }
        if (!(pending_ & bit)) return;
        pending_ &= ~bit;
        word_ |= bit;
        releaseNext_ |= bit;
        sendWord();  // OnMouseDown(word, x, y)
    }

    void wheel(int steps) override {
        // WM_MOUSEWHEEL: FLOWERS.exe passes (short) HIWORD(wParam), the wheel delta, 120 a notch (0x401e63..0x401e6e),
        // to Himorogi's MouseWheel (0x10009db0), which hands it to OnMouseWheel as it is.
        if (steps) toWindow([this, steps] { game_->mouseWheel(steps * 120); });
    }

    void key(int vk, bool down) override {
        // FLOWERS.exe's window procedure (0x401cc0, the same code in all four exes; its table 0x401eb8 for messages
        // 0x100..0x106): WM_KEYDOWN / WM_KEYUP go to Himorogi's KeyDown / KeyUp (0x401d6d / 0x401d83). A system
        // keystroke does not: WM_SYSKEYDOWN (0x401d94) with VK_RETURN calls ChangeWindowMode(GetWindowMode() == 0)
        // (0x401db0..0x401dbc), with VK_F4 Exit (0x401da2), with any other key DefWindowProc (0x401d06); WM_SYSKEYUP is
        // DefWindowProc's. inferred (the WM_SYSKEYDOWN documentation; ReactOS's win32k makes the same test): Windows
        // sends a key as a system one for F10 and for any key while Alt is down and Ctrl is not, with the key's own
        // state already changed. Alt itself never reaches the game: as a system key it goes to DefWindowProc, and with
        // Ctrl down KeyDown(VK_MENU) changes nothing (Himorogi reads only Shift and Ctrl, Script.dll's OnKeyDown only
        // Enter and Space). Not followed: DefWindowProc's menu mode after a lone Alt (the window has no menu bar).
        if (vk == 0x12) {
            altKey_ = down;
            return;
        }
        if (vk == 0x10 || vk == 0x11) {
            // Himorogi KeyDown / KeyUp (0x10009dd0 / 0x10009ea0): for Shift and Ctrl the MK_ word from the keys'
            // state goes through OnMouseDown first. The repeats while held come from step().
            bool& held = vk == 0x10 ? shiftKey_ : ctrlKey_;
            if (held == down) return;
            held = down;
        }
        if (vk == 0x79 || systemKeys()) {
            // ChangeWindowMode's argument is read when the window thread runs the message (a queued one after the
            // frame that held it up).
            if (down && vk == 0x0d) toWindow([this] { game_->changeWindowMode(game_->windowMode() == 0 ? 1 : 0); });
            else if (down && vk == 0x73) toWindow([this] { game_->requestExit(); });  // Exit (0x10009f70): OnExit
            return;
        }
        if (vk == 0x10 || vk == 0x11) modifierChanged();
        if (down) toWindow([this, vk] { game_->keyDown(static_cast<uint32_t>(vk)); });
        else toWindow([this, vk] { game_->keyUp(static_cast<uint32_t>(vk)); });
    }

    // The window lost the focus: the Alt it had may come up in another window (Windows gives the thread the keys'
    // state again when it comes back).
    void windowActive(bool active) override {
        if (!active) altKey_ = false;
    }

    void cancelPress() override { pending_ = 0; }

    // The quit dialog is the game's own picture; the one window of its own is the dispatcher's message box
    // (Game::messageBox: MessageBoxW, MB_OK).
    std::optional<Dialog> dialog() override {
        if (!game_->messageBoxOpen()) return std::nullopt;
        const ig::Diagnostics& d = game_->diagnostics();
        Dialog box;
        box.serial = d.messageBoxes;
        box.title = d.messageBoxCaption;
        box.message = d.messageBox;
        box.type = 0;
        return box;
    }
    void answerDialog(bool, const std::string&) override {
        if (!game_->messageBoxOpen() || quit_) return;
        // The time the box was up passed on the PC's timeGetTime: the rest of the frame and every later one read it.
        const auto open = std::chrono::steady_clock::now() - boxOpenedAt_;
        game_->clock().advance(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(open).count()));
        if (!game_->closeMessageBox()) {
            quit_ = true;
            if (game_->crashed()) say("the game crashed, as it does on the PC: " + game_->diagnostics().crash);
            forgetResume();
        } else if (game_->frozen()) {
            frozenNow();  // a hang after the box (a fast-forward's box comes back: frozenNow says so)
            return;
        }
        afterStep();
    }

    // The app's skip and auto buttons are the window's (FUN_10025600's buttons 4 and 5): on, a press of the game's
    // button, taken when the buttons next run (host.hpp; Hiver's toggles in the choice and the search, the click
    // sound, I+0x2738 / +0x2734 as the button stores them); off, what turns them off on the PC, a click, which the
    // frame's draw takes and clears (FUN_1000b170: a right click in every state; game.cpp drawFrame).
    void setSkip(bool on) override { readingMode(ig::HostButton::Skip, game_->interp().skip, on); }
    void setAuto(bool on) override { readingMode(ig::HostButton::Auto, game_->interp().autoMode, on); }
    // The held-key skip is Ctrl.
    void setForceSkip(bool on) override {
        if (forceSkip_ == on) return;
        forceSkip_ = on;
        modifierChanged();
    }

    // The app menu's story items (Return to Title, Settings) are offered only where they would be taken: the story
    // runs (host.hpp storyRuns: not a menu, the title, the boot, the extras or the credits) and the window's buttons
    // run now (windowButtonsRun: the window shown, between lines, no quit dialog), as the PC's buttons answer.
    bool inStory() const override { return !quit_ && ig::storyRuns(*game_) && ig::windowButtonsRun(*game_); }
    // Return to Title: the window's exit menu (button 13) with "Return to Title" picked, as the player's clicks
    // would; the game's confirm box asks the player. Refused where the buttons do not run now (between lines, a
    // menu, the quit dialog), as the PC's buttons do not answer there.
    bool returnToTitle() override { return !quit_ && ig::hostReturnToTitle(*game_); }
    // Settings: the window's settings button (12; Printemps' 11): the config screen over the story, back to it on
    // its EXIT. Refused as Return to Title is.
    bool openSettings() override { return !quit_ && ig::pressWindowButton(*game_, ig::HostButton::Settings, false); }
    // The app goes to the background (or closes): the global data written as the DLL writes it when the game is
    // quit (save/config.dat, Game::writeConfig: the title's EXIT, the exit menu's and the quit dialog's quit), and
    // the story's place kept in Nyanroid's resume file (host.hpp kResumeFile), never in the player's savedataNN.dat:
    // the save the player could make now, or else the last one they could have made (a wait, a menu opened over the
    // story). The next session starts there if this process is ended meanwhile; back in this one, the file goes
    // after a moment of play (resumeKeptFor_). Nothing after the game quit, crashed or hung (the PC's process
    // writes nothing then either), and no place outside a story (the title, the extras).
    // The sound is left alone here and at releaseHeld and windowActive: the platform pauses its output when the
    // app goes to the background, and Sound.dll's buffers are DSBCAPS_GLOBALFOCUS (0x8000 in the flags at
    // 0x1000ab48), heard on when the window loses the focus. The streams stop when the session ends (~SoundOut).
    void suspend() override {
        heldAt_ = std::chrono::steady_clock::now();
        if (quit_ || game_->crashed() || game_->hung()) {
            forgetResume();
            return;
        }
        // Mid-frame (the dispatcher's message box, a long frame) the block is as the frame left it so far: the
        // PC's process ended there would write nothing.
        if (!game_->frozen()) game_->writeConfig();
        std::optional<Bytes> place = ig::placeSaveable(*game_) ? ig::keepPlace(*game_) : std::nullopt;
        if (!place) place = kept_;
        if (!place) {
            forgetResume();
            return;
        }
        if (game_->saveStore().write(ig::kResumeFile, *place)) {
            resumeWritten_ = true;
            framesSinceSuspend_ = 0;
        }
    }
    void releaseHeld() override {
        // The app menu takes over (GameActivity pauses the sound and the frames until it closes).
        heldAt_ = std::chrono::steady_clock::now();
        pending_ = releaseNext_ = 0;
        shiftKey_ = ctrlKey_ = forceSkip_ = altKey_ = false;
        if (word_) {
            word_ = 0;
            sendWord();
        }
        toWindow([this] { game_->keyUp(0x0d); });
    }
    bool quitRequested() const override { return quit_; }

    // The pointer as the exe's window shows it: its class cursor, IDC_ARROW (null here) until Script.dll's
    // SetMouseCursor (Hiver only) puts one of FLOWERS.exe's cursors in its place (Himorogi 0x10003d60: SetClassLongW
    // GCL_HCURSOR; 0 puts the arrow back). A class cursor is shown when the pointer next moves over the window
    // (WM_SETCURSOR), so the shape follows the request at the next pointer move, or at MoveMouseCursor's.
    const Cursor* cursor() override {
        if (cursorShape_ <= 0) return nullptr;
        if (cursorShape_ != cursorBuilt_) {
            cursorBuilt_ = cursorShape_;
            cursorImage_ = Cursor{};
            if (exe_ && *exe_) {
                if (std::optional<cs2::CursorImage> c = exeCursor(**exe_, static_cast<uint16_t>(cursorShape_))) {
                    cursorImage_ = Cursor{++cursorSerial_, c->width, c->height, std::move(c->argb), c->hotX, c->hotY};
                }
            }
        }
        return cursorImage_.argb.empty() ? nullptr : &cursorImage_;
    }

    std::vector<std::string> languages() const override { return {}; }
    int language() const override { return 0; }
    void setLanguage(int) override {}

    // --- The desktop host's part of FLOWERS.exe's window (ig_session.hpp) ---
    const std::optional<ig::ExeStartup>& startup() const { return startup_; }
    // WM_CLOSE: the exe's window procedure calls Exit (0x401cc0 case 0x10), which sends OnExit: the quit dialog. A
    // window whose thread waits for good (a hang) does not answer: Windows ends it (true: the host closes).
    bool closeWindow() {
        if (quit_ || game_->hung() || game_->crashed()) return true;
        toWindow([this] { game_->requestExit(); });
        return false;
    }
    // Alt+Enter's ChangeWindowMode(GetWindowMode() == 0) (0x401db0..0x401dbc), as key() sends it.
    void toggleWindowMode() {
        toWindow([this] { game_->changeWindowMode(game_->windowMode() == 0 ? 1 : 0); });
    }
    std::optional<std::pair<int, int>> takePointerWarp() {
        std::optional<std::pair<int, int>> w = warp_;
        warp_.reset();
        return w;
    }

private:
    // A resume file the last session left (suspend()): read once, and the story taken up there as the title's load
    // would (host.hpp resumePlace). The file goes at once, so a fault in the restore cannot bring it back.
    void resumeAtStart() {
        std::optional<Bytes> file = game_->saveStore().read(ig::kResumeFile);
        if (!file) return;
        game_->saveStore().remove(ig::kResumeFile);
        if (game_->crashed() || game_->state() != ig::states::Logos) return;  // the start itself failed
        try {
            if (ig::resumePlace(*game_, *file)) {
                say("resumed the story where the app went to the background");
                // Kept as the last place a save could be made, so a suspend before the resumed story reaches its
                // next one writes it back rather than nothing (trackPlace replaces it there).
                kept_ = std::move(*file);
            } else {
                say("resume file ignored: not a save of this game");
            }
        } catch (const std::exception& e) {
            say(std::string("resume failed, starting afresh: ") + e.what());
            game_ = std::make_unique<ig::Game>(files_);
            if (!options_.saveDirectory.empty())
                game_->setSaveStore(std::make_shared<ig::DirectorySaveStore>(options_.saveDirectory));
            loadFonts(false);  // the fresh game's own copy of the player's fonts, as at the start
            game_->initialize();
        }
    }

    // After each frame: the last place a save could have been made (kept_), taken when the game comes to a new one
    // (another state, script or save point); dropped at the title and the boot, where no story runs. A resume file
    // written by suspend() goes after kResumeKeptFrames frames of play: the app came back in the same process.
    void trackPlace() {
        if (resumeWritten_ && ++framesSinceSuspend_ >= kResumeKeptFrames) forgetResume();
        if (pendingMode_ != 0 && game_->text.hostButton == 0 &&
            ig::pressWindowButton(*game_, static_cast<ig::HostButton>(pendingMode_), true)) {
            pendingMode_ = 0;
        }
        const uint8_t s = game_->state();
        const ig::Volume v = game_->volume();
        if (s == ig::states::Logos || s == ig::states::Title || s == ig::stateFor(v, ig::StateKind::SecondBoot) ||
            s == ig::stateFor(v, ig::StateKind::SecondBootGf)) {
            if (kept_) {
                kept_.reset();
                forgetResume();
            }
            return;
        }
        if (!ig::placeSaveable(*game_)) return;
        auto key = std::make_tuple(s, game_->interp().resume, game_->interp().scriptName);
        if (kept_ && key == keptKey_) return;
        keptKey_ = std::move(key);
        if (std::optional<Bytes> place = ig::keepPlace(*game_)) kept_ = std::move(place);
    }

    void forgetResume() {
        if (resumeWritten_) game_->saveStore().remove(ig::kResumeFile);
        resumeWritten_ = false;
    }

    // The app's skip / auto button (setSkip / setAuto).
    void readingMode(ig::HostButton button, uint8_t current, bool on) {
        ig::TextState& t = game_->text;
        if (on) {
            // Outside a story (the logos, the title: the desktop's --auto at the start) the press waits for one.
            if (current == 0 && !ig::pressWindowButton(*game_, button, true)) pendingMode_ = static_cast<uint8_t>(button);
            return;
        }
        if (pendingMode_ == static_cast<uint8_t>(button)) pendingMode_ = 0;
        if (t.hostButton == static_cast<uint8_t>(button)) {  // not taken yet: withdrawn
            t.hostButton = 0;
            t.hostButtonWaits = false;
        }
        // The click turns the mode off in the next frame's draw, which clears the input: it reaches nothing else.
        // Not while the quit dialog is up (its logic, before the draw, would take the click).
        if (current == 0 || game_->exitRequested() || game_->frozen()) return;
        word_ |= kMkRight;
        releaseNext_ |= kMkRight;
        sendWord();
    }

    igr::Renderer& renderer() {
        if (!renderer_) {
            renderer_ = std::make_unique<igr::Renderer>(*files_, options_.textureBudgetBytes);
            renderer_->setLog([this](const std::string& m) { say(m); });
            renderer_->setMovie(&movie_.texture());
        }
        return *renderer_;
    }

    void say(const std::string& m) {
        if (log_) log_(m);
        else pendingLog_.push_back(m);
    }

    bool modifierHeld() const { return shiftKey_ || ctrlKey_ || forceSkip_; }
    // Keys are system keystrokes (WM_SYSKEYDOWN / WM_SYSKEYUP): Alt down without Ctrl (the skip button's held Ctrl
    // counting as Ctrl).
    bool systemKeys() const { return altKey_ && !(ctrlKey_ || forceSkip_); }

    // The enlarge mode the frame is shown by: the game's in full screen (GetWindowMode() == 1), as Himorogi maps it
    // over the display (H:FUN_100041d0); in a window the PC's client is the frame's own size, which a view of another
    // size shows fitted (1).
    int shownEnlargeMode() const { return game_->windowMode() == 1 ? game_->host.enlargeMode : 1; }

    // MoveMouseCursor's frame point and back (0x10003b60, then GetPosFrameBuffer 0x10003ae0): x * mapped width /
    // frame width + the mapped left (signed, the client point) and the client point to the frame.
    void warpedPointer(int fx, int fy) {
        int cx = fx, cy = fy;
        if (viewW_ > 0 && viewH_ > 0) {
            const igr::MappedRect r = igr::mappedRect(viewW_, viewH_, shownEnlargeMode());
            cx = r.left + mulDiv(r.width, fx, igr::kFrameW);
            cy = r.top + mulDiv(r.height, fy, igr::kFrameH);
            fx = fromClient(cx, r.left, r.width, igr::kFrameW);
            fy = fromClient(cy, r.top, r.height, igr::kFrameH);
        }
        x_ = fx;
        y_ = fy;
        cursorShape_ = game_->host.cursor;
        toWindow([this, fx = x_, fy = y_] { game_->mouseMove(fx, fy); });  // OnMouseMove (0x10009d60 -> Script.dll)
        // SetCursorPos's client point, for a host that moves its own pointer there (the desktop's).
        if (viewW_ > 0 && viewH_ > 0) warp_ = std::make_pair(cx, cy);
    }
    // a * b / c as the DLL's IMUL / IDIV: the product's low 32 bits, divided signed (truncated).
    static int mulDiv(int a, int b, int c) {
        const int32_t p = static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b));
        return c != 0 ? p / c : 0;
    }
    // GetPosFrameBuffer (0x10003ae0) on one axis: frame size * (client - mapped left) / mapped size, in 32 bits.
    static int fromClient(int client, int mappedLeft, int mappedSize, int frameSize) {
        return mulDiv(frameSize, static_cast<int>(static_cast<uint32_t>(client) - static_cast<uint32_t>(mappedLeft)),
                      mappedSize);
    }

    void modifierChanged() {
        sendWord();
        nextRepeat_ = game_->now() + kRepeatDelayMs;
    }

    // The button word as Windows gives it with the next mouse event: the buttons the game was told of and the
    // modifier keys held now.
    void sendWord() {
        const uint32_t w = word_ | (shiftKey_ ? kMkShift : 0) | (ctrlKey_ || forceSkip_ ? kMkControl : 0);
        toWindow([this, w, fx = x_, fy = y_] { game_->mouseButtons(w, fx, fy); });
    }

    // A message the exe's window procedure passes to the game (Himorogi's exports, ChangeWindowMode, Exit): run now,
    // or, while the window thread waits in NotifyFrameBuffer for the frame lock a frozen frame holds
    // (Game::windowThreadWaiting: after Alt+Enter, or the WM_USER the last frame posted), kept in Windows' queue and run
    // when the frame ends (afterStep); during a hang never (the PC's window does not respond).
    void toWindow(std::function<void()> fn) {
        if (!game_->windowThreadWaiting()) {
            fn();
            return;
        }
        if (!game_->hung()) deferred_.push_back(std::move(fn));
    }

    // Framebuffer pixels to frame pixels: Himorogi's GetPosFrameBuffer (0x10003ae0), frameW * (x - mapped.left) /
    // mappedW (signed division), with the mapped rect the renderer presents to.
    void toFrame(float x, float y, int& fx, int& fy) const {
        const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
        if (viewW_ <= 0 || viewH_ <= 0) {
            fx = ix, fy = iy;
            return;
        }
        const igr::MappedRect r = igr::mappedRect(viewW_, viewH_, shownEnlargeMode());
        fx = r.width > 0 ? fromClient(ix, r.left, r.width, igr::kFrameW) : ix;
        fy = r.height > 0 ? fromClient(iy, r.top, r.height, igr::kFrameH) : iy;
    }

    // What the run noticed since the last frame, to the log (unhandled opcodes and states once each).
    void report() {
        ig::Diagnostics& d = game_->diagnostics();
        for (; errorsSeen_ < d.errors.size(); ++errorsSeen_) say("error: " + d.errors[errorsSeen_]);
        for (; warningsSeen_ < d.warnings.size(); ++warningsSeen_) say("warning: " + d.warnings[warningsSeen_]);
        if (d.missingAssets.size() != missingSeen_.size()) {
            for (const auto& m : d.missingAssets) {
                if (missingSeen_.insert(m).second) say("missing " + m);
            }
        }
        for (const auto& [op, n] : d.unhandledOps) {
            if (opsSeen_.insert(op).second) say(fmt("unhandled opcode %02x", op));
        }
        for (const auto& [st, n] : d.unhandledStates) {
            if (statesSeen_.insert(st).second) say(fmt("unhandled state %02x", st));
        }
    }

    static std::string fmt(const char* f, unsigned v) {
        char b[64];
        std::snprintf(b, sizeof b, f, v);
        return b;
    }

    // The faces the game's text layers ask for (the five LOGFONTs the interpreter's constructor fills and the save
    // screens' slot font, read from its Script.dll, and Hiver's fan-patch spoof face): those its own font/ folder
    // (added by the Game) lacks are looked for in the font folders, and only the files that hold one of them are
    // kept.
    void loadFonts(bool report = true) {
        struct Want {
            std::string face;
            uint8_t charset;
        };
        std::vector<Want> wanted;
        auto want = [&](std::string face, uint8_t charset) {
            if (!face.empty() && face[0] == '@') face.erase(0, 1);  // a vertical face is its horizontal one
            if (face.empty()) return;
            for (const auto& w : wanted) {
                if (w.face == face) return;
            }
            if (game_->fonts().find(face, charset)) return;
            wanted.push_back({face, charset});
        };
        const ig::FontPatches& patches = game_->fontPatches();
        if (patches.spoof) {
            want(patches.spoofFace, patches.spoofCharset);
        } else {
            for (int k = 0; k <= static_cast<int>(ig::LogFont::SaveSlot); ++k) {
                const ig::FontRequest r = ig::logFont(*game_, static_cast<ig::LogFont>(k));
                want(r.face, r.charset);
            }
        }
        for (const auto& dir : options_.fontDirectories) {
            if (wanted.empty()) break;
            std::error_code ec;
            std::vector<std::filesystem::path> files;
            for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
                std::string ext = entry.path().extension().string();
                for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                if (ext == ".ttf" || ext == ".ttc" || ext == ".otf") files.push_back(entry.path());
            }
            std::sort(files.begin(), files.end());
            for (const auto& path : files) {
                if (wanted.empty()) break;
                auto f = FdFile::open(path.string());
                if (!f) continue;
                Bytes data = f->readAll();
                ig::FontLibrary probe;
                try {
                    probe.add(data);
                } catch (const std::exception&) {
                    continue;
                }
                const size_t before = wanted.size();
                std::erase_if(wanted, [&](const Want& w) { return probe.find(w.face, w.charset) != nullptr; });
                if (wanted.size() != before) game_->addFont(std::move(data));
            }
        }
        for (const auto& w : wanted) {
            if (!report) break;
            say("font \"" + w.face + "\" not found: its text is not drawn (add the font to a fonts folder)");
        }
    }

    std::shared_ptr<ig::GameFiles> files_;
    std::unique_ptr<ig::Game> game_;
    Options options_;
    std::unique_ptr<igr::Renderer> renderer_;
    igr::SoundOut sound_;
    igr::MovieOut movie_;  // the renderer draws its texture (and reads nothing of it when it is destroyed)
    std::function<void(const std::string&)> log_;
    std::vector<std::string> pendingLog_;
    std::chrono::steady_clock::time_point last_;
    double behind_ = 0;
    // Smooth motion: on; the display's refresh; the look at the next frame, and what moves towards it from the frame
    // it was made for.
    bool smooth_ = false;
    double shown_ = 0;
    DisplayClock display_;
    int sinceStep_ = 0;  // framesDue's
    bool faster_ = false;  // the display is faster than the game, and for how long (ms) it has not looked so
    double slowFor_ = 0;
    ig::FramePreview preview_;
    ig::BetweenPlan plan_;
    uint64_t plannedFor_ = UINT64_MAX;
    FrameTiming timing_;
    uint32_t aheadPc_ = UINT32_MAX;  // where readAhead() last looked from
    std::string aheadScript_;
    // When suspend() or releaseHeld() last ran (the platform held the sound too); min(): never.
    std::chrono::steady_clock::time_point heldAt_ = std::chrono::steady_clock::time_point::min();
    uint64_t frames_ = 0;
    bool quit_ = false;
    bool hangSaid_ = false;
    std::chrono::steady_clock::time_point boxOpenedAt_;
    // When the open long frame's last slice began (Game::frameOpen), and the window's messages queued behind the frame
    // lock (toWindow).
    std::chrono::steady_clock::time_point openSince_;
    std::vector<std::function<void()>> deferred_;
    int viewW_ = 0, viewH_ = 0;
    int x_ = 0, y_ = 0;          // the pointer in frame pixels
    uint32_t word_ = 0;          // the buttons the game was told are down
    uint32_t pending_ = 0;       // pressed, not yet released (no click yet)
    uint32_t releaseNext_ = 0;   // clicked: released after the next frame
    bool shiftKey_ = false, ctrlKey_ = false, forceSkip_ = false, altKey_ = false;
    // The cursor shown (SetMouseCursor's id as of the last pointer move; -1 and 0 the arrow), the one built, its
    // picture, and FLOWERS.exe read once.
    int cursorShape_ = -1, cursorBuilt_ = -1;
    Cursor cursorImage_;
    uint32_t cursorSerial_ = 0;
    std::shared_ptr<std::optional<ig::PeImage>> exe_;  // null without FLOWERS.exe
    std::optional<ig::ExeStartup> startup_;
    std::optional<std::pair<int, int>> warp_;  // MoveMouseCursor's client point, until the host takes it
    // The story's place: the last save the player could have made (trackPlace) and what it was taken at; whether
    // suspend() wrote the resume file, and the frames since.
    static constexpr uint64_t kResumeKeptFrames = 30;
    std::optional<Bytes> kept_;
    std::tuple<uint8_t, uint32_t, std::string> keptKey_;
    bool resumeWritten_ = false;
    uint64_t framesSinceSuspend_ = 0;
    uint8_t pendingMode_ = 0;  // a skip / auto press asked for outside a story (HostButton), until one runs
    uint32_t nextRepeat_ = 0;
    size_t errorsSeen_ = 0, warningsSeen_ = 0;
    std::set<std::string> missingSeen_;
    std::set<uint8_t> opsSeen_, statesSeen_;
};

}  // namespace

ig::Game& igGame(Session& session) { return static_cast<IgSession&>(session).game(); }

std::optional<ig::ExeStartup> igExeStartup(Session& session) { return static_cast<IgSession&>(session).startup(); }

bool igCloseWindow(Session& session) { return static_cast<IgSession&>(session).closeWindow(); }

void igToggleWindowMode(Session& session) { static_cast<IgSession&>(session).toggleWindowMode(); }

bool igFullScreen(Session& session) { return static_cast<IgSession&>(session).game().windowMode() == 1; }

std::optional<std::pair<int, int>> igTakePointerWarp(Session& session) {
    return static_cast<IgSession&>(session).takePointerWarp();
}

bool igFirstInstance(const std::string& mutexName) {
    // CreateMutexW(NULL, TRUE, name) and GetLastError() == ERROR_ALREADY_EXISTS (0x4019cf..0x4019f4): one name per
    // user session (the four games share theirs). A lock file named after it stands in for the mutex, held until the
    // process ends.
    static int held = -1;
    if (held >= 0) return true;
    std::string hex;
    for (unsigned char ch : mutexName) {
        static const char* digits = "0123456789abcdef";
        hex += digits[ch >> 4];
        hex += digits[ch & 15];
    }
    const char* dir = std::getenv("XDG_RUNTIME_DIR");
    const std::string path = std::string(dir && *dir ? dir : "/tmp") + "/nyanroid-ig-" + hex + ".lock";
    const int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return true;  // no lock to be had: as if first
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return false;
    }
    held = fd;
    return true;
}

std::unique_ptr<Session> createIgSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer, Session::Options options) {
    return std::make_unique<IgSession>(std::move(folder), mixer, std::move(options));
}

}  // namespace nyan::render

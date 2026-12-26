#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/engine.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/render/display_clock.hpp"
#include "nyan/render/gl.hpp"

namespace nyan::audio {
class Mixer;
}

namespace nyan::render {

// A running game as the front ends (desktop, Android) drive it, whatever its engine: steps it
// against real time and draws it, takes raw device input, and runs the reading modes and the app
// menu. Each engine implements it (CatSystem2: GameSession); createSession() makes the one for a
// game folder. GL-thread only (except the mixer, which is thread-safe).
class Session {
public:
    struct Options {
        size_t textureBudgetBytes = 384u * 1024 * 1024;
        Bytes fallbackFont;  // used if the game ships no font
        std::string fallbackFontFile;  // the same as a file, read only when it is needed
        Bytes takeFallbackFont() {
            if (fallbackFont.empty() && !fallbackFontFile.empty()) {
                if (auto f = FdFile::open(fallbackFontFile)) return f->readAll();
            }
            return std::move(fallbackFont);
        }
        std::string saveDirectory;  // this game's saves; empty = not kept between runs
        std::vector<std::string> fontDirectories;  // extra fonts (Windows system fonts the user supplied)
    };

    // A dialog the game waits on (on PC a window of its own: text entry, a question), which the
    // platform shows.
    struct Dialog {
        uint32_t serial = 0;    // changes with each new dialog
        bool input = false;     // text entry (else a message)
        std::string title;      // text entry: the prompt
        std::string message;    // message: its text
        std::string value;      // text entry: the starting text
        int32_t maxChars = 0;   // text entry: length limit in characters (UTF-16 units; 0: none)
        int32_t type = 0;       // message: 0 OK only, 1 OK / Cancel, 2 yes / no
        bool cancel = true;     // text entry: whether it can be cancelled
    };

    virtual ~Session() = default;

    virtual Engine engine() const = 0;
    // The game's name (for the window title) and its virtual screen size.
    virtual std::string title() const = 0;
    virtual int screenWidth() const = 0;
    virtual int screenHeight() const = 0;
    // Where the engine's messages go (unhandled commands, missing assets, ...).
    virtual void setLog(std::function<void(const std::string&)> log) = 0;

    // Advances to the current real time (at most a few frames) and renders.
    virtual void frame(int width, int height, GLuint target = 0) = 0;
    // Advances exactly one simulation frame (for captures/tests).
    virtual void step() = 0;
    // Draws the current state without advancing time.
    virtual void renderFrame(int width, int height, GLuint target = 0) = 0;
    // The game's frame counter (60 Hz), which captures and scripted input are timed by.
    virtual uint64_t frameNumber() const = 0;

    // The moment of the game the picture last shown is of, in game frames: frameNumber(), and with smooth motion the
    // part of the way to the next. For measuring how evenly motion is shown.
    virtual double shownFrame() const { return static_cast<double>(frameNumber()); }
    // The clock frame() reads (steady_clock's now); a test gives its own, to run a display's refreshes in its own time.
    using Time = std::chrono::steady_clock::time_point;
    void setClock(std::function<Time()> clock) { clock_ = std::move(clock); }
    // When the coming frame()'s picture will be on the display, and the display's period in seconds, where the host knows
    // (PresentPlan). The game then moves by the time between its pictures on the display instead of the time between the
    // calls. For that one call; a frame() without it goes by the calls.
    void showAt(Time shown, double period) { showing_ = Showing{shown, period}; }
    // The display's period alone, where only that is known (0: not known).
    void setDisplayPeriod(double period) { displayPeriod_ = period; }

    // Smooth motion: at each display refresh between two of the game's frames, frame() shows the
    // picture that far between them (the engine's own states, not an image guess), so motion follows
    // the display's rate (90, 120, 144 Hz ...). Presentation only: the game steps, decides and saves
    // exactly as without it. Off by default; an engine without it says so and ignores the switch.
    virtual bool supportsSmoothMotion() const { return false; }
    virtual void setSmoothMotion(bool on) { (void)on; }
    virtual bool smoothMotion() const { return false; }
    // Draws the state `f` (0 .. 1) of the way from the current frame towards the next, as smooth
    // motion shows it between frames (without smooth motion, or at 0: renderFrame). For captures and
    // tests; it never advances the game.
    virtual void renderBetween(int width, int height, float f, GLuint target = 0) {
        (void)f;
        renderFrame(width, height, target);
    }

    // Raw device input, interpreted through the game's own key bindings. Coordinates are
    // framebuffer pixels. Mouse buttons use engine codes: 1 left, 3 right.
    virtual void pointerMove(float x, float y) = 0;
    virtual void mouseButton(int button, bool down, float x, float y) = 0;
    virtual void wheel(int steps) = 0;            // > 0 up (away from the user), < 0 down
    virtual void key(int vk, bool down) = 0;      // Windows virtual-key code
    virtual void cancelPress() = 0;               // drop a pressed button without clicking (touch gestures)
    // A dialog the game is waiting on, if any, and the player's answer to it (OK / yes, and for
    // text entry the text entered).
    virtual std::optional<Dialog> dialog() = 0;
    virtual void answerDialog(bool ok, const std::string& valueUtf8 = {}) = 0;

    // Reading modes: skip (read text), auto, and force skip (the held-key skip: unread text too).
    virtual void setSkip(bool on) = 0;
    virtual void setAuto(bool on) = 0;
    virtual void setForceSkip(bool on) = 0;

    // The app's menu (Android Back), standing in for the original's window menu bar.
    // True while the story runs, where Return to Title and Settings apply.
    virtual bool inStory() const = 0;
    // Return to Title: the story ends and the game shows its title. False if no story runs.
    virtual bool returnToTitle() = 0;
    // Settings: the game's own options screen, over the story. False if it can't.
    virtual bool openSettings() = 0;
    // The app is closing or going to the background: keep the story's place and the global data.
    virtual void suspend() = 0;
    // Forgets keys and buttons held when input went elsewhere (the app menu took over the touch).
    virtual void releaseHeld() = 0;
    // The game's window gained or lost the focus (the desktop window; on Android, suspend() is the
    // app going to the background). Engines that don't care ignore it.
    virtual void windowActive(bool active) { (void)active; }
    // True once the game asked to quit (Quit Game on its title screen).
    virtual bool quitRequested() const = 0;

    // The languages the game ships, as it names them (empty for single-language games), the one
    // in use, and choosing one, which is kept as the game's own options screen would keep it.
    virtual std::vector<std::string> languages() const = 0;
    virtual int language() const = 0;
    virtual void setLanguage(int index) = 0;

    // The game's own mouse cursor as its engine would show it now, for a front end that draws a
    // pointer of its own (Android's virtual cursor): ARGB pixels (0xAARRGGBB, rows top-down) in the
    // game's virtual pixels and the hotspot; the serial changes with the picture. Null: the
    // system's arrow, which is also what an engine without cursors of its own gives.
    struct Cursor {
        uint32_t serial = 0;
        int width = 0, height = 0;
        std::vector<uint32_t> argb;
        int hotX = 0, hotY = 0;
    };
    virtual const Cursor* cursor() { return nullptr; }

protected:
    Time clockNow() const { return clock_ ? clock_() : std::chrono::steady_clock::now(); }
    // The seconds of game time the frame() called at `now` stands for since the last one.
    double refreshed(DisplayClock& clock, Time now) {
        // (Only smooth motion is paced: without it a told time or period changes nothing.)
        clock.remember(smoothMotion());
        const auto s = std::exchange(showing_, std::nullopt);
        if (!smoothMotion()) return clock.advance(now);
        if (s) return clock.show(now, s->at, s->period);
        clock.setKnownPeriod(displayPeriod_);
        return clock.advance(now);
    }

private:
    struct Showing {
        Time at;
        double period;
    };
    std::function<Time()> clock_;
    std::optional<Showing> showing_;
    double displayPeriod_ = 0;
};

// Creates the session for the game in `folder`, of the engine detectEngine() finds there.
// `mixer` may be null (no sound). Throws nyan::Error if there is no such engine or the game
// fails to load.
std::unique_ptr<Session> createSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer,
                                       Session::Options options);

// The fonts the game in `folder` names that are neither its own nor in `fontDirectories` (a
// Windows system font such as MS Gothic that the player has not added), so that the platform's
// font would stand in for them; empty when it has what it needs. Any thread; it does not start
// the game. Only CatSystem2 games name such fonts before they run.
std::vector<std::string> missingFonts(const GameFolder& folder, const std::vector<std::string>& fontDirectories);

}  // namespace nyan::render

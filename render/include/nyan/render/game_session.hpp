#pragma once

#include <chrono>
#include <memory>

#include "nyan/audio/mixer.hpp"
#include "nyan/cs2/game.hpp"
#include "nyan/render/display_clock.hpp"
#include "nyan/render/session.hpp"
#include "nyan/render/stage_renderer.hpp"

namespace nyan::render {

// CatSystem2's Session: a running cs2::Game plus its renderer. Steps the 60 Hz simulation against
// real time, turns pointer input into advance/choose actions, and draws.
class GameSession final : public Session {
public:
    GameSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer, Options options);

    cs2::Game& game() { return *game_; }
    StageRenderer& renderer() { return *renderer_; }

    Engine engine() const override { return Engine::CatSystem2; }
    // startup.xml's title and screen size.
    std::string title() const override { return game_->config().title; }
    int screenWidth() const override { return game_->config().width; }
    int screenHeight() const override { return game_->config().height; }
    void setLog(std::function<void(const std::string&)> log) override { game_->player().log = std::move(log); }

    void frame(int width, int height, GLuint target = 0) override;
    void step() override;
    void renderFrame(int width, int height, GLuint target = 0) override;
    uint64_t frameNumber() const override { return game_->player().framesRun(); }

    // Smooth motion: the story's pictures, planes, transitions, characters' poses and particles at the moment itself
    // (cs2::Moment), what the FE scripts draw on its way to the next frame where that is foreseen (cs2::MenusAhead), all
    // else as at the frame. Presentation only: the steps, and all that is kept of the frames, are the same
    // with it on or off.
    bool supportsSmoothMotion() const override { return true; }
    bool smoothMotion() const override { return smooth_; }
    void setSmoothMotion(bool on) override;
    void renderBetween(int width, int height, float f, GLuint target = 0) override;
    double shownFrame() const override { return static_cast<double>(frameNumber()) + between_; }
    // Commits whose start picture was not there when they came, for tests: none are known.
    uint64_t missedStarts() const { return missedStarts_; }
    // Frames drawn unseen, for what is kept of them (settle), for tests and measuring.
    uint64_t settledFrames() const { return settled_; }

    // Input goes through the game's own key bindings (startup.xml KEYCUSTOMIZE).
    void pointerMove(float x, float y) override;
    const Cursor* cursor() override;
    void mouseButton(int button, bool down, float x, float y) override;
    void wheel(int steps) override;
    void key(int vk, bool down) override;
    void pointerUp(float x, float y);   // a left click (press + release)
    void cancelPress() override;
    void advance();
    void choose(size_t index);
    // The dialog of the FE screen that has the input (`input_text`, `messagebox`).
    std::optional<Dialog> dialog() override;
    void answerDialog(bool ok, const std::string& valueUtf8 = {}) override;

    // True once the game's flow script has finished (Quit Game on the title screen).
    bool quitRequested() const override { return game_->quitRequested(); }

    void setSkip(bool on) override { skipping_ = on; }
    // The front end's own force skip (the desktop app's --skip-to), not the game's key: it passes
    // everything, whatever sscript's skip test would say (see forceSkipOn).
    void setForceSkip(bool on) override { frontForceSkip_ = on; }
    void setAuto(bool on) override { auto_ = on; }

    // The story is the scene engine running (not the flow's title and menu screens).
    bool inStory() const override { return game_->sceneRunning(); }
    // System > Return to Title: the story ends and the game's flow shows its title.
    bool returnToTitle() override;
    void releaseHeld() override;
    // The game window gaining or losing the focus (WM_ACTIVATE on PC; see the .cpp).
    void windowActive(bool active) override;
    // Autosaves the story's place and writes global data.
    void suspend() override;
    // The game's in-game system menu (where its options are).
    bool openSettings() override;
    bool skipping() const { return skipModeOn() || forceSkipOn() || jumping_; }

    // startup.xml <language>. The one in use is the story text's (`lang_text_main`); choosing one
    // sets both languages and writes global data.
    std::vector<std::string> languages() const override;
    int language() const override { return game_->conf("lang_text_main", 0); }
    void setLanguage(int index) override;

private:
    // The cursor() handed out, and the game's picture it was made from.
    Cursor cursor_;
    const cs2::CursorImage* cursorFrom_ = nullptr;
    // Where input goes: an engine/menu FE screen, or the story (message window and scene).
    cs2::FesInstance* activeScreen();
    // Does what sscript does with the story's request of this number; false if it passes it on.
    bool storyAction(int action);
    bool slotOn(int action) const;  // the window button behind the action (sscript's slots) is on
    // The held Force Skip key as sscript's skip test counts it now (Game::forceSkipCounts), or the
    // front end's own force skip.
    bool forceSkipOn() const;
    // Skip mode as the same test counts it now (Game::skipModeCounts): where it does not, skip mode
    // stays on without skipping.
    bool skipModeOn() const;
    void storyInput(int code, bool mouse, bool down);
    void systemRequest(int32_t n);
    // The Auto button / key: starts auto, or speeds it up (adv.xml etc/automag), or stops it.
    void autoRequest();
    // Skip and auto around a screen the scene runs (`fes` / `fesjs` / `fex`), after each tick.
    void screenModes();
    // Grabs the scene for the next save's thumbnail (before a menu covers it).
    void captureThumbnail();

    std::unique_ptr<cs2::Game> game_;
    std::unique_ptr<StageRenderer> renderer_;
    bool skipping_ = false;
    bool auto_ = false;
    bool forceSkip_ = false;   // Force Skip key held
    int confirmKey_ = 0;       // the Confirm key held (0: none): its repeats are no press to the FE scripts
    bool confirmTaken_ = false;  // a screen or the window took that press: its repeats are not the story's either
    bool frontForceSkip_ = false;  // setForceSkip
    bool focusLost_ = false;   // the window lost the focus: the next step stops skip and auto
    // What a `fex` screen keeps for its return (sscript's m[0x84454] skip, m[0x2ba38] auto, the
    // auto level m[0x84444]).
    bool fexSkip_ = false, fexAuto_ = false;
    int32_t fexAutoLevel_ = 1;
    bool thumbnailHeld_ = false;  // a screen's `_SYS_FEXSEL_CAPTURE` picture waits for the save
    // A click (or a pick) waiting for the next step, which runs it before the tick (see step()).
    bool advancePending_ = false;
    int64_t choicePending_ = -1;
    // The renderer's window settings from the window script, after the step's lines have run.
    void syncRenderer();
    bool jumping_ = false;     // Skip to Next Option running
    // Skip to Next Option as sscript runs it (0x091b9e): the screen holds 16 frames, fades to black
    // over 16, the story runs on to the stop, and the screen fades back in over 16.
    enum class JumpPhase { None, Hold, Out, Run, In };
    static constexpr uint32_t kJumpFadeFrames = 16;
    JumpPhase jumpPhase_ = JumpPhase::None;
    uint32_t jumpFrame_ = 0;
    void stepJump();
    float jumpFade(float part = 0) const;
    bool jumpTurnsNext() const;  // its phase ends with the next step
    float fade(float part) const;
    const cs2::MenusAhead& menusAhead() const;
    bool windowHidden_ = false;
    uint64_t textStart_ = 0;  // when the text now shown went up: a new message shows the window again
    float mouseVX_ = 0, mouseVY_ = 0;
    int mousePending_ = 0;
    // At a choice screen a press it did not take goes to the window's buttons or the story
    // (selectButton); the release follows the press there. WindowOver: the window's entry ranked
    // over the choice screen's there, so the choice screen never saw the press.
    enum class SelectPress { None, Window, WindowOver, Story };
    SelectPress selectPress_[8] = {};
    void selectButton(int button, bool down, bool right);
    // At a choice, the window's scripts hold the input entry over the choice screen's at the
    // pointer (both have one there; see selectButton).
    bool windowOverSelect(bool press);
    // A press that came with the pointer's arrival (a touch) waits one update, so the FE screen
    // under it has seen the hover first, as with a mouse (see mouseButton).
    bool pointerMoved_ = false;
    struct HeldButton {
        int button;
        bool down;
        float x, y;
        bool move = false;  // a pointer move that came after a held press
    };
    std::vector<HeldButton> heldButtons_;
    void deliverButton(int button, bool down, float x, float y);
    void applyPointer(float x, float y);
    void markInputTargets();
    uint32_t skipWait_ = 0;  // frames until the next skipped message  // story: button pressed, acting on its release
    DisplayClock display_;
    int sinceStep_ = 0;  // framesDue's
    double accumulator_ = 0;
    // Smooth motion: on; how far past the frame the last picture was (0: the frame itself); `owed_`: the
    // frame up now has only been shown by pictures between it and the next (settle); `drawn_`: the commit
    // it was drawn whole of since the last step.
    bool smooth_ = false, owed_ = false;
    std::optional<uint64_t> drawn_;
    float between_ = 0;
    bool passed_ = false;  // a picture past the frame is up: none before it comes until the next step
    int viewW_ = 0, viewH_ = 0;  // the last picture's size
    uint64_t missedStarts_ = 0, settled_ = 0;
    bool movesNow() const;
    void draw(int width, int height, GLuint target, float part, bool settling = false);
    void settle();
    bool wholeNeeded() const;
    uint64_t preparedSerial_ = 0;  // the list loadAhead last gave the renderer
    void loadAhead();
};

}  // namespace nyan::render

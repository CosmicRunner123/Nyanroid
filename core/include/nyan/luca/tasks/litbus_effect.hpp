#pragma once

// What the scene effects of LITBUS_WIN32.exe have in common: tasks its scripts start with TASK, which show a few pictures over the
// scene, let them move and tell the script when it may go on. The compiler has written most of it out in every one of them; the
// address names one place where it can be read. Addresses without a name are LITBUS_WIN32.exe's.

#include <cmath>
#include <cstdint>
#include <utility>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Context;
class Engine;
class Script;

// The exe takes both of a double and rounds what comes out: 0x752d50, 0x754290.
inline float cosineOf(float angle) { return static_cast<float>(std::cos(static_cast<double>(angle))); }
inline float sineOf(float angle) { return static_cast<float>(std::sin(static_cast<double>(angle))); }

class LitbusEffect : public Task {
public:
    // 53 (slot 44): a load doesn't bring it back: it ends. 0x499c60. Those that stay as they are say so themselves.
    bool rebuild() override;
    // 78 (slot 60, 0x548d50): the script's walk ahead has found this task's command: its files are read before it comes.
    void scriptCommand(ScriptVm& walker) override;
    // Which files a command that lies ahead will need; what it says is in its operands, not in the task yet.
    virtual void filesAhead(OperandReader& /*operands*/, FileList& list) { listFiles(list); }
    // The same for those that also ask the variables, which are the walk's own.
    virtual void filesOfWalk(Context& walker, FileList& list);

    // ---- arithmetic
    // Milliseconds of a script in frames of 1/60 s, cut towards 0. In 0x555380.
    static int framesOf(int ms) { return ms * 60 / 1000; }

protected:
    explicit LitbusEffect(Engine& engine);

    // listFiles() with another value in one of the task's own fields: the command ahead is not the one that runs.
    template <class T>
    void listWith(T& field, T value, FileList& list) {
        std::swap(field, value);
        listFiles(list);
        std::swap(field, value);
    }

    Script& script() const;
    // The player hurries, 0x42eac0; a jump runs, 0x42f0a0; the script has the input, 0x439460.
    bool hurried() const;
    bool jumping() const;
    bool focused() const;
    bool english() const;
    // The clocks: 1/60 s since the start [0x8bbfa0], those of this frame [0x8bbf8c], and milliseconds [0x8bbfc8].
    int64_t clock() const;
    int frameStep() const;
    int64_t milliseconds() const;
    uint32_t seedNow() const;  // for a RandomGenerator; the exe's come from the performance counter

    // The script goes on, 0x4be5c0; it stands still until then [0xee0c75].
    void goOn();
    void hold();
    void holdFrom(ScriptVm& vm);     // and this frame's loop ends: one write to both bytes, +0xe4 and +0xe5
    void letRun();  // it need not stand still
    // Script::waiting for this frame [0xee893d].
    void waits();
    // What the player asked for has been done: [0x8bbf68] and [0x8bbf64]; everything he asked for: 0x42f0c0.
    void clearHurry();
    void clearMarks();
    // The keys of the scene: slot 1, 0x54a140 without the script's focus, 0x54b500 with it; 0x548f80 with the key for the language;
    // 0x554160 with going on, too. The language's key alone: 0x5517c0; without focus 0x5509c0.
    void wholeKey();
    void wholeKeyFocused();
    void wholeAndLanguageKeys();
    void lettersKeys();
    void languageKeyFocused();
    void languageKey();
    // A tap or the key that goes on.
    bool goOnPressed() const;
    bool tapped() const;

    // The files the task needs: asked for; false: not all can be had yet, so the script says its command again. In 0x5527c0.
    bool askForFiles(ScriptVm& script);
    // Once more from the top, or for the first time. In 0x5dadc0.
    void startAgain();

    // The player goes back a message, and the task ends with it: true, and then nothing more is to be done. 0x42ed00, 0x4bf660.
    bool goesBack();

    // ---- in the task's own fiber
    void pass();  // one pass of a waiting loop begins: FiberTask::waitedOnce
    void passed() { waitedOnce = false; }
    static bool stillMoves(const ImageList& list);  // 0x460940
    static bool stillMoves(const Image& image);     // the same of one picture
    static bool cellsRun(const Image& image);
    // Frame by frame until the pictures stand; with orHurried until the player hurries.
    void waitWhileMoving(const ImageList& list, bool orHurried);
    void waitWhileFading(const Image& image, bool orHurried);
    // The player hurries and the script has the input; or a jump runs.
    bool cut() const { return focused() && hurried(); }
    bool cutOrJumping() const { return cut() || jumping(); }
    static bool isThere(const Image& image);  // shown, and not one that still waits to appear
    static bool slides(const Image& image);   // a movement from one place to another runs, 0x462840
    static bool zooms(const Image& image);
    static bool changesInAnyWay(const Image& image);  // 0x4b9a40: it is seen, and anything about it runs, a wait before it, too
    bool screenChanges() const;               // the scene's picture is changing to another one
    void waitFrames(int frames);  // of 1/60 s, or until the player hurries: 0x555220
    void waitUntilChanged();      // until the scene's picture has changed

    // ---- pictures
    Image& open(ImageList& list, int id);      // 0x460f60; it has to be there
    // How each picture appears: Image::show() of this exe. `strips`: how wide what it appears in is. 0x4588c0.
    static void showAs(Image& image, int frames, int kind, int strips);
    // Those there are, and those to come, follow the player's skipping. 0x461b50.
    static void followSkipping(ImageList& list);
    static void fadeOutAll(ImageList& list, int frames);  // 0x460be0
    void slideX(Image& image, int x, int frames);         // 0x45daa0
    void slideY(Image& image, int y, int frames);         // 0x45dbe0
    void slideYBy(Image& image, int by, int frames);      // 0x45d730
    void slideYTo(Image& image, float y, int frames);     // 0x45e020
    // The scenario's layers move the list's pictures, too: they lie in the first one. 0x4618e0.
    void useSceneLayers(ImageList& list);
    // A turn about a point of the picture, at once. 0x45e7d0.
    static void turnTo(Image& image, float degrees, int x, int y);

    void turnOver(Image& image, float degrees, int x, int y, int frames, int easing, int startDelay);  // from where it is
    // Its size about a point of the picture: at once, and from what it is now. 0x484990.
    static void zoomAt(Zoom& zoom, float sx, float sy, float x, float y);
    void zoomOver(Zoom& zoom, float sx, float sy, float x, float y, int frames, int easing, int startDelay);
    // An empty one takes a picture: waits for its file.
    void take(Image& image, int id);

    // A fader is a part of its task (cFade, a cObjectLink): once all tasks have run it takes its step (its slot 2, 0x499440, out
    // of 0x439840), and from the first time on no more when somebody reads it (+0x41). So main() sees what the last frame left.
    void stepsItself(Fader<int>& fader);
    void stepsItself(Fader<float>& fader);
    int valueOf(Fader<int>& fader) const;  // 0x433a50
    int stateOf(Fader<int>& fader) const;
    template <typename T>
    bool changes(Fader<T>& fader) const;  // it rises, falls or goes to another value
    // One colour over the whole screen, 0x433b60.
    void plate(uint32_t rgb, int alpha) const;

    // ---- sound and scene
    void playSound(int id);                 // one of the free channels, once, as loud as it is: in 0x5cf0a0
    void playSystemSound(int id);
    // The scenario's records get this picture alone, and nothing on the screen changes yet. 0x48dfa0.
    void recordPicture(int layer, int number, int picture, int x, int y);
    void clearRecords(int layer, int number);  // 0x48e320
    void recordOnly(int picture);           // [0xee1660]: the first record alone, for what is restored after a jump
    void drawRecords(int frames, int kind = -1);  // 0x5170b0(frames, kind, -1, -1, -1): DRAW, with the date and the background
    int32_t variable(int number) const;     // 0x44b740
    void setVariable(int number, int32_t value);  // 0x44b960
    int windowTop() const;                  // [0xf5e8e4]: above it no message window
    int messageY() const;                   // where the window stands now: [0xc3e790]

    Engine& engine_;
};

// One that lives in numbered states which the script asks for one by one: "TASK n, state". What runs is kept in a save as one byte,
// the state + 1 (0 = closed), and comes back with it.
class LitbusStateEffect : public LitbusEffect {
public:
    using LitbusEffect::LitbusEffect;
    void startFromScript(ScriptVm& script) override;  // 38: i16 state, 0x57b960
    void writeState(Bytes& out) override;             // 49: 0x5d61a0
    void readState(ByteReader& in) override;          // 50: 0x5d61f0
    bool rebuild() override;                          // 53: 0x5d6230

protected:
    int state_ = 0;  // what runs; startWithMode() sets it
    int saved_ = 0;  // what a state being read has said
};

}  // namespace nyan::luca

#pragma once

// The end rolls of LITBUS_WIN32.exe, one class for each song. The song's own position is their clock, in steps of 1/59.94 s; a
// machine without sound counts by itself. Cancel, Decide and a tap end them at once. What they have in common with the scene
// effects: tasks/litbus_effect.hpp.

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class Image;
class ImageRef;

// What the compiler has written out in all of them.
class LitbusRoll : public LitbusEffect {
public:
    explicit LitbusRoll(Engine& engine);
    void onStart() override;                          // the first part of 0x55f720
    void afterFibers() override;                      // 0x560220, 0x5619b0, 0x563c20
    void onSleep() override { slept_ = true; }        // slot 47
    bool rebuild() override { return Task::rebuild(); }  // a load leaves it alone
    void startFromScript(ScriptVm& script) override;  // 0x55f570
    void filesAhead(OperandReader& in, FileList& list) override { listWith(number_, int32_t{in.i16()}, list); }  // 0x55f5f0, 0x5609f0

protected:
    static constexpr double kStepsPerSecond = 59.94;  // 0x7bf938

    // What was heard before stops, the pointer goes, and the song begins: in 0x55f820. False: it can't be heard.
    void silence();
    void begin(int song);
    // The scene's picture changes to this one within 600 frames; true once it has.
    void changeScene(int picture, bool silentGoesOn);
    // Another step of the clock. A machine without sound begins `silentFrom` steps after the start.
    void tick(double silentFrom);
    bool covered() const { return cover_.state != Fader<int>::Off && !(cover_.state == Fader<int>::Rising && cover_.delay != 0.0f); }  // 0x432fb0
    // Frame by frame while nothing ends it. For a while loop: false at once if something has.
    bool goesOn();
    void nextTurn();
    // The song has broken off: black, or white, over everything.
    void endWithSong();
    void takeKeys();
    void pointerBack();
    void closing(ImageList& list);                          // the pointer comes back, and the pictures go
    void stopMusic(int frames);                             // 0x432940
    void giveBack();                                        // the marks and the options' level
    static void fadeAfter(Image& image, int wait, int frames);

    int32_t number_ = 0;       // the script's operand
    bool shown_ = false;
    double now_ = 0.0;         // steps since the song began, less `offset_`
    double offset_ = 0.0;
    double unset_ = 0.0;       // now_ before the first step
    bool withSong_ = false;
    Fader<int> cover_;

private:
    double startedAt_ = 0.0;   // ms
    int32_t savedVolume_ = 0;  // the options' level of the music
    bool looped_ = false;      // +0x9c0
    bool running_ = false;     // the player may end it
    bool cursorGoes_ = false;
    bool slept_ = false;
};

// Pages of names that go up one behind the other. class cED00.
class LitbusNameRoll final : public LitbusRoll {
public:
    explicit LitbusNameRoll(Engine& engine);
    void listFiles(FileList& list) override;  // 0x55f330
    void prepareDraw() override;  // 0x560330
    void onStart() override;      // 0x55f720
    void main() override;         // 0x55f820
    void draw(DrawStep step) override;  // 0x560480

private:
    ImageList list_;            // +0xa58
    std::vector<Image*> pages_;  // +0xb08
    int32_t length_ = 0;        // +0xb38: steps
    int32_t way_ = 0;           // +0xb40: steps the pages move for
};

// Lines that fly in from the right, one below the other, and go up. class cED01.
class LitbusLineRoll final : public LitbusRoll {
public:
    explicit LitbusLineRoll(Engine& engine);
    void listFiles(FileList& list) override;  // 0x560720
    void prepareDraw() override;  // 0x561ac0
    void onStart() override;      // 0x560b20
    void main() override;         // 0x560d00
    void draw(DrawStep step) override;  // 0x561df0
    void onEnd() override;              // 0x561e60
    void resetFields() override;        // the pictures are gone: prepareDraw() of the next time comes before they are there again

    // Where a line stands on its page, and how high it is.
    struct Line {
        int32_t page, y, height;
    };
    static std::vector<Line> lines(bool english);  // 0x802f78, 0x8021c8

private:
    static constexpr int kSlots = 24;
    static constexpr int kLineHeight = 36;
    struct Slot {
        ImageRef* image = nullptr;  // +0xb98
        float leftAt = -1.0f;       // +0xce4: how far the roll was when the line stood
    };
    float wayNow() const;

    ImageList list_;             // +0xac8
    std::vector<Image*> pages_;  // +0xb78
    Image* mark_ = nullptr;      // +0xb94: it turns
    std::array<Slot, kSlots> slots_{};
    std::vector<Line> lines_;
    int32_t length_ = 0;         // +0xc00
    float turn_ = 0.0f;          // +0xc50: degrees
    int32_t whole_ = 0;          // +0xc54: all the lines' heights
    float bottom_ = 0.0f;        // +0xc70
};

// Seven scenes with names that slide in, then pages of names. classes cED02 and cED04: the same code twice.
class LitbusSceneRoll final : public LitbusRoll {
public:
    struct Entry {
        int32_t strip, from, place;  // below 0: none; the side it comes from: right, left, below, above; its middle
    };
    struct Rules {
        int length;       // steps
        int song;
        int back, sign;   // pictures: behind everything; what stands at the right
        int pages, pagesEnglish;
        int signAt, whiteAt, sceneLeaves, sceneEnds;  // steps
        int stays;        // a strip, frames
        std::array<int, 7> scenes;
        // By the script's operand; the last ones are for every other number.
        struct Set {
            int number;
            std::array<Entry, 14> entries;
        };
        std::span<const Set> sets;
    };
    static const Rules& first();   // cED02
    static const Rules& second();  // cED04

    LitbusSceneRoll(Engine& engine, bool second);
    void listFiles(FileList& list) override;  // 0x562160, 0x564dd0
    void prepareDraw() override;  // 0x563d30, 0x5666a0
    void onStart() override;      // 0x562640, 0x565100
    void main() override;         // 0x562700, 0x5651c0
    void draw(DrawStep step) override;  // 0x563e40
    void onEnd() override;              // 0x563f10

private:
    static constexpr int kPages = 6;
    struct Strip {
        ImageRef* image = nullptr;                // +0xd98
        std::array<ImageRef*, 2> echoes{};        // +0xda0, +0xda8: where it was 2 and 4 frames ago
        int32_t frame = 0;                        // +0xdb0
        Entry entry{-1, 0, 0};                    // +0xdb8
        std::array<float, 4> before{};            // +0xdc0, +0xdc8, +0xdd0, +0xdd8
    };
    void beginScene();
    bool sceneRuns();       // state 4
    void move(Strip& strip);  // 0x564090, 0x5667a0

    const Rules& rules_;
    ImageList under_, over_;     // +0xad0, +0xb80
    std::array<Image*, kPages> pages_{};  // +0xc30
    Image* back_ = nullptr;      // +0xc50
    Image* page_ = nullptr;      // +0xc54
    Image* sign_ = nullptr;      // +0xc58
    Image* top_ = nullptr;       // +0xc5c
    Image* bottom_ = nullptr;    // +0xc60
    std::array<Image*, 4> sides_{};  // +0xc68
    Image* sheet_ = nullptr;     // +0xd94
    std::array<Strip, 2> strips_{};
    Fader<int> white_;           // +0xcb4
    int32_t rest_ = 0;           // +0xc7c
    int32_t scene_ = 0;          // +0xd84
};

// The end of a chapter: lines that come and go over a sky that sinks, with a voice. class cSeen4003.
class LitbusChapterEnd final : public LitbusEffect {
public:
    explicit LitbusChapterEnd(Engine& engine);
    void onScriptInit() override { end(); }           // 49, 0x49d240
    void prepareDraw() override;                      // 0x55b500
    void onStart() override;                          // 0x55aad0
    void main() override;                             // 0x55ab00
    void afterFibers() override;                      // 0x5517c0
    void draw(DrawStep step) override;                // 0x54d860
    void listFiles(FileList& list) override;          // 0x55a9f0
    void startFromScript(ScriptVm& script) override;  // 0x555c70

private:
    void hurryOn(Image& image);
    void passFrames(int frames);

    ImageList list_;     // +0xa58
    int32_t line_ = 0;   // +0xb34
    int32_t wait_ = 0;   // +0xb44: frames
};

// The last one: a film made of pictures that move, with the words of the song below them. Its clock is the song's position in ms.
// class cED05.
class LitbusLastRoll final : public LitbusRoll {
public:
    explicit LitbusLastRoll(Engine& engine);
    void listFiles(FileList& list) override;  // 0x567a90
    void startFromScript(ScriptVm& script) override;  // 0x567a40
    void onStart() override;                  // 0x567b30
    void main() override;                     // 0x567cb0
    void beforeFibers() override;             // 0x567b90
    void afterFibers() override;              // 0x569d20
    void draw(DrawStep step) override;        // 0x56a0f0

    static constexpr int kBeat = 5114, kFirstBeat = 21787;  // ms
    static int beat(int number);              // where each of the 41 bars begins: filled in 0x567510

private:
    // One leaf that falls from the right to the left: a part of 0xe0 bytes, 0x56a4b0.
    struct Leaf {
        bool falls = false;
        float x = 0.0f, y = 0.0f, byX = 0.0f, byY = 0.0f;
        float angle = 0.0f;  // +0x9c
        float speed = 0.0f;  // +0x98
        float size = 0.0f;   // +0xc8
        int64_t since = 0;   // +0x90: ms
        Fader<int> alpha;    // +0x0c
    };
    void begin(Leaf& leaf);                   // 0x56a630
    void draw(Leaf& leaf, int alpha);         // 0x56a890
    void goFrom(Leaf& leaf, int degrees);
    bool stage();                              // the states of main
    void changePicture();                     // the one that shows goes on under the next one and fades
    void slideUp(Image& image, int fromMs, int toMs);
    void swingIn(size_t number, double since);
    void drift();                             // those that have come go on sinking
    void cutOut(int number);
    void words();                             // 0x569d20

    ImageList list_, over_;                   // +0xa58, +0xb08
    std::array<Image*, 2> shows_{};           // +0xbb8, +0xbbc
    ImageRef* before_ = nullptr;              // +0xbc0
    Image* front_ = nullptr;                  // +0xbc4
    std::array<Image*, 3> swings_{};          // +0xbc8
    Image* still_ = nullptr;                  // +0xbd4
    std::array<Image*, 2> sheets_{};          // +0xbd8, +0xbdc
    std::array<ImageRef*, 4> cuts_{};         // +0xbe0
    ImageRef* shrinks_ = nullptr;             // +0xbf0
    std::array<Image*, 2> lines_{};           // +0xbf4, +0xbf8
    Image* title_ = nullptr;                  // +0xbfc
    Image* leafSheet_ = nullptr;              // +0x1af4
    std::array<Leaf, 64> leaves_;             // +0x1af0
    Fader<int> leafAlpha_, white_;            // +0x1af8, +0xc84
    double at_ = 0.0;                         // +0x10c8
    RandomGenerator random_;                  // +0x1128
    int state_ = 0, count_ = 0;               // +0x9fc, +0x10e8
    int line_ = 0, credit_ = 0;               // +0x1114, +0x111c
    bool lineShown_ = false, creditShown_ = false;
    float shrunk_ = 1.0f;                     // +0x110c / +0x1110
    bool plays_ = false;                      // +0x1b61
};

}  // namespace nyan::luca

#pragma once

// The gun fights of LITBUS_WIN32.exe, whose addresses these are where no name stands: a clock with somebody behind its hours
// (litbus_gun_clock.hpp), a shooting range (litbus_gun_range.hpp), a duel (litbus_gun_duel.hpp) and three small ones
// (litbus_gun_small.hpp). They share their big words, which fly in letter by letter, and the voices whose words stand over the scene:
// class cMgGs, 0x5e57c0.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

// Where the letters of the big words stand and how they jump, for the tests.
namespace gun_words {

struct Cut {
    int16_t u, v, width, height;
};
struct Word {
    int picture;
    Cut bar;                // the bar below them
    std::vector<Cut> letters;
    int gapA, gapB;         // a gap comes before these letters; -1 = none
    int gap;
    int frames;             // how long a letter flies in
};
// 0x5e3ea0: 0 the fight begins, 1 it is over, 2 all are hit, 3 a long one, 4 the player has lost.
const Word& word(int kind);
constexpr int kWords = 5;
int widthOf(const Word& word);  // with the gaps

// 0x5e4370, phase 5: how high a letter jumps so many frames after its turn has come.
float jump(int frames);

// The number of a voice's words, or -1. 0x5e4ff0.
int textOf(int voice);
constexpr int kTexts = 400;

struct SpokenText {
    std::u16string japanese, english;
};
// The words of the voices, as a script file of nothing but them has them. 0x5e4cd0.
std::vector<SpokenText> readTexts(ByteSpan script);

}  // namespace gun_words

// The good news of the range and the duel: how large its picture stands there, so many milliseconds after it has come. In 0x5f0fd8,
// 0x5fbea0.
struct GunNewsSize {
    int next = 0;  // key
    int from = 0, to = 0;
    float before = 5.0f, after = 5.0f;
    int easing = 0;
    bool runs = false;
    float at(int now);  // only while it runs
};

// Which column the n-th of those who shoot back stands in, of as many as `used` has. 0x5e8ce0, 0x5ef461.
int gunColumnOf(int number, int before, std::span<bool> used, RandomGenerator& random);

// What a shot can meet: a picture on the screen, as a part of a sheet, turned about a point of its own. In 0x5f43d0, 0x5fe290.
struct ShotTarget {
    int left = 0, top = 0, width = 0, height = 0;
    int sourceX = 0, sourceY = 0, sheetWidth = 0;
    float angle = 0.0f, centreX = 0.0f, centreY = 0.0f;  // degrees
};
// Five by five points about the aim: one of them has to lie on something of the picture (`pixels`: four bytes each, the last one is
// its strength), or only inside its edges.
bool shotMeets(const ShotTarget& target, std::span<const uint8_t> pixels, float aimX, float aimY, bool edgesOnly);

// 0x80c0e8: the beaten ones, from the farthest row to the nearest: centre, place in the picture, size.
extern const std::array<std::array<int, 6>, 6> kFallenCuts;

class LitbusGuns : public LitbusEffect {
public:
    void init() override;  // slot 9, 0x5e5890

protected:
    explicit LitbusGuns(Engine& engine);

    // ---- the words
    void takeLetters(ImageList& list);  // in 0x5e6830: the sheet, sixteen letters and the bar
    void showWord(int kind);            // 0x5e3ea0
    void stepWord();                    // 0x5e4370
    bool wordRuns() const { return wordPhase_ != 0; }
    int wordPhase_ = 0;                 // +0xaa8

    // ---- the voices
    void makeTexts();             // 0x5e4e90
    void speak(int voice);        // 0x5e4ff0: as the script's voices
    void speakBeside(int voice);  // 0x5e5080: on one of the free channels; 0 = nothing
    void drawSpoken();            // 0x5e5110
    void forgetSpoken();          // 0x5e53a0
    int spoken_ = 0;              // +0x1260

    // ---- what they do alike
    void begin();  // slot 12: the input, no skipping
    void over();   // slot 35 and the end
    // The place on the map where the player stands has been cleared. 0x5e5470.
    void clearCell();
    void countWin();                                   // 0x5e5430
    // The script reads on from here: what it had read ahead is forgotten. 0x4c1510.
    void readAheadAgain();
    void playMusic(int id);                            // in 0x5e6d9a: over and over, and it counts as heard
    void stopMusic(int frames);                        // 0x432940
    bool pressed(uint64_t keys) const;
    bool shotAsked() const;                            // decide or one of the two shoulder buttons, or a click or touch
    // Where the player points. 0x5ea430.
    std::array<float, 2> pointer() const;
    void showCursor();  // 0x4ef0b0(0)
    static void middleAt(Image& image, float x, float y);  // 0x453b60
    void whiten(Image& image, int amount) const;           // 0x576e90
    void playList(Image& image, const Image::ListKey* keys, const Image::ListPart* parts) const;  // 0x45ec00
    static void slideToX(Image& image, float x, int frames);  // 0x45dec0
    void quake(float size);                                   // 0x46adc0(1, 6, size, 0, 1, 1) on the scene
    void lifeBar(Image& bar) const;                           // variable 8003 of 1000
    void playShot(Image& image) const;                        // 0x8066f4, 0x80679c
    static ShotTarget shotAt(const Image& image, float angle);
    static void cutOut(Image& image, const std::array<int, 6>& cut);  // 0x454600
    void moveAlong(Image& image, std::span<const MoveKey> keys) const;  // 0x45e290; they stay where they are

    // ---- those who are left shoot back, alike at the clock (0x5e8ce0) and on the range (0x5ef351)
    void takeShooters(ImageList& list, int count);  // with what the player sees when he is hit
    void showShooters(std::span<bool> columns);
    void letShoot();
    bool shotsFly();  // false: it is over
    virtual int painVoice() { return 0; }
    virtual void tired() {}               // before the player's life changes
    virtual void showLife(int life) = 0;
    int shooterCount() const { return static_cast<int>(shooters_.size()); }
    Fader<int> red_;                      // one colour over the scene when he is hit

    // ---- the player's strength comes back, alike on the range and in the duel
    // The gun follows the player's aim. In 0x5edec0, 0x5fa0a0.
    void holdGun(Image& cross, Image& gun, float x, float y) const;
    std::array<float, 2> insideOf(float x, float y) const;  // where he can aim
    // Each hit he takes gives him something, too. In 0x5efd4a (which only sees when it is just enough) and 0x5fd6b0.
    void gather(int amount, bool onlyJust);
    void bringNews(int x);                                  // the words and the picture
    bool newsStands() const;                                // and has got its size
    void growNews();                                        // in slot 2
    void drawHearts(Image& heart, const Image& frame, bool beating, bool ofRange);
    Image* news_ = nullptr;
    int newsVoice_ = 0;
    int64_t newsSince_ = 0, strongSince_ = 0;
    int beat_ = -1;
    virtual void goodNews();                                // 0x5f49e0
    RandomGenerator chance_;                                // 0xf2b740

    RandomGenerator random_;

private:
    GunNewsSize newsSize_;
    std::array<MoveKey, 5> newsWay_{};  // 0x897c38, 0x897d08
    void showTexts(int voice);
    float letterAt(size_t letter) const;

    std::array<ImageRef*, 16> letters_{};  // +0xa5c
    Image* sheet_ = nullptr;               // +0xa58
    ImageRef* bar_ = nullptr;              // +0xa9c
    std::vector<Image*> shooters_;
    std::vector<float> startY_;
    Image* hurt_ = nullptr;
    int wordLeft_ = 0;                     // +0xaa0
    int wordKind_ = 0;                     // +0xaa4
    int64_t wordSince_ = 0;                // +0xac8

    std::array<Text, 2> texts_;                      // +0xb70, their names +0xad0
    std::vector<gun_words::SpokenText> spokenTexts_;  // 0xa660f0
};

}  // namespace nyan::luca

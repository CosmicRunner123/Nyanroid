#pragma once

// The page a battle of Little Busters! is fought on (class cBattle, the object 0xf99910): the two fighters, their bars, the drums from
// which each draws a thing, what is said, blows and shaking, the end. The scripts run the fight; every BATTLE command tells the page
// what to show next. The one thing the page decides itself is which thing a drum stops at: it goes into the script's variables.
// Addresses are LITBUS_WIN32.exe's; so are offsets, in the object.

#include <array>
#include <memory>
#include <string>

#include "nyan/luca/battle_show.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_dialogs.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class LitbusBattle final : public LitbusEffect, public LitbusNames {
public:
    explicit LitbusBattle(Engine& engine);

    void startFromScript(ScriptVm& script) override;  // 0x56c1a0: every BATTLE command
    // A look ahead comes to a BATTLE: its files are asked for, and what it would write to variables is written for the walk. True: the
    // walk ends here. 0x56f950.
    bool ahead(Context& walker);
    // The files of a command, with the operands behind its number. 0x56b3e0.
    void filesOf(int command, Context& c, FileList& files);

    void init() override;           // 0x56b2b0
    void beforeFibers() override;   // 0x574da0
    void onStart() override;        // 0x56fbf0
    bool onOpen() override;         // 0x56fef0
    bool onContinue() override;     // 0x572390
    bool onClose() override;        // 0x574e50
    void draw(DrawStep step) override;  // 0x5750c0
    void resetFields() override;
    bool rebuild() override;

    // LitbusNames
    std::u16string itemName(int item, int language) const override;
    int itemColour(int item) const override;
    std::u16string titleOf(int person, int language) const override;

private:
    enum Side : int { kLeft = 0, kRight = 1 };
    // +0x9fc. Those of a command have its number.
    enum State : int {
        kIdle = 0,
        kLeaves = 1,
        kLettersMove = 2,
        kDrumsRun = 10,
        kDrumsStop = 11,
        kDrumsDone = 12,
        kScrollFirst = 101,    // the oldest line goes, then the new ones come
        kFirstLines = 102,
        kScrollMore = 103,
        kFullLine = 104,       // the third line is full to the end: once more
        kScrollLast = 105,
        kWaits = 111,          // and 112
        kAsksToGiveUp = 121,   // and 122: kWaits + 10
        kPicturesMove = 200,
        kCounts = 400,
        kGauge = 420,
        kVictory = 500,
        kBreaks = 510,
    };

    // ---- the commands (litbus_battle.cpp)
    bool talks() const { return reveal_.running() || scrolling_; }
    // The two things most commands wait for; false: said again in the next frame.
    bool victimStands(Context& c);
    bool nothingSaid(Context& c);
    void say(Context& c, bool numbers);           // 101, 102; 103
    bool gather(Context& c, bool numbers);        // what is to be said; false: nothing
    void lettersCome(int kind);                   // 0x57aba0
    void lettersRun();                            // 0x57ae80
    void drumsBegin();                            // 10
    void groundFor(int who);                      // 0x5760e0
    int attackerPicture(Context& c, int person, int pose, int weapon) const;  // 0x57b3b0
    int victimPicture(Context& c, int person, int pose, int weapon) const;    // 0x57b290
    int portrait(Context& c, int person, int side) const;                     // 0x57b460
    int attackerOf(Context& c, int side, int pose) const;
    int victimOf(Context& c, int side, int pose) const;
    void put(Image& image, int id);               // the picture, with the scene's tone curve
    void attackerStands(int id);
    void victimStandsAt(int id);
    void victimSlides(int from, int by);
    void blow(Context& c);                        // 300
    void cutsOver(Image& image, const BattleCuts& cuts);  // 0x45ec00
    void flash();                                 // 301 and 302 with 3
    void countBegins(Context& c);                 // 400
    void victoryBegins();                         // 500
    void thingBreaks();                           // 510
    int below(int most);                          // 0x4f1840

    // ---- frame by frame (litbus_battle_run.cpp)
    void runPrivateScripts();
    void autoModeKeys();
    void shake();
    void moveThird(Image& image, float x, float y);
    void whiten(Image& image, int white);
    void nextWholeMode();                         // [0x8bbf68] = 0 or 1, by its key
    void drumsRun();
    void drumsStop();
    void thingChosen(int side, int step);
    void drumsDone();
    void waitDone();
    void askToGiveUp();
    void givenUp();
    void linesScroll();                           // 101 to 105
    bool playerGoesOn();
    bool scrolls();                               // +0x36d4; true: still
    void goesOnIfHurried();                       // the next command says something, too
    void countOne();
    void gaugeOne();
    bool victoryRuns();                           // 0x5761c0
    void countDownAuto();
    bool nextPressed() const;                     // the keys that go on, the wheel, a tap
    bool nextPressedWithWhole() const;            // without the wheel, but with the key for the whole message
    void hideMark();
    void hideDescriptions();
    void playShout();
    void idle();                                  // state 0, and the script goes on
    void showThing(int side, bool atOnce);
    void placeName(int side, int language);

    // ---- drawing (litbus_battle_draw.cpp)
    void drawBars();
    void drawDescriptions();
    void drawSaid();
    void drawDrum(int side);
    void drawNumbers();
    void drawNumber(int value, int x, int y);     // 0x57b4f0
    void drawStocks();
    void drawStock(int side);

    void makeTexts();
    void openPictures();
    void placePictures();
    std::u16string wide(uint32_t address) const;
    std::u16string wideAt(uint32_t table, int index) const;
    std::u16string description(int side, int language) const;  // 0x57aad0
    int speed() const;
    Text& said() { return says_[english() ? 1 : 0]; }
    Text& nameText(int side, int language) { return names_[static_cast<size_t>(side * 2 + language)]; }
    Text& descriptionText(int side, int language) { return descriptions_[static_cast<size_t>(side * 2 + language)]; }
    static void hideLines(Text& text, int from, int to);

    int state_ = kIdle;
    Context* script_ = nullptr;                   // +0x3718: the context whose command has opened the page
    ImageList scene_, front_;                     // +0xb50, +0xc00
    BattleLook look_;
    bool looked_ = false;

    // Of scene_ but for those marked: they are in front_.
    Image* sheet_ = nullptr;                      // +0xf5c
    Image* victim_ = nullptr;                     // +0xf98
    Image* attacker_ = nullptr;                   // +0xf9c
    ImageRef* top_ = nullptr;                     // +0xf2c
    Image* turn_ = nullptr;                       // +0xf30: which turn it is
    std::array<Image*, 2> portraits_{};           // +0xf34
    std::array<Image*, 2> personNames_{};         // +0xf3c
    std::array<Image*, 2> rankPlates_{};          // +0xf44
    std::array<Image*, 2> ranks_{};               // +0xf4c
    std::array<ImageRef*, 2> barFrames_{}, bars_{}, barGrounds_{};  // +0x1d90, +0x1da0, +0x1d98
    ImageRef* bottom_ = nullptr;                  // +0x1da8
    Image* ground_ = nullptr;                     // +0xf54: three forms
    Image* groundFrame_ = nullptr;                // +0xf58
    ImageRef* mark_ = nullptr;                    // +0xfa0: it waits for the player
    Image* blow_ = nullptr;                       // +0xfa4
    std::array<ImageRef*, 2> drumGrounds_{};      // +0xf60
    std::array<ImageRef*, 2> drumRings_{};        // +0xf68, front_
    std::array<ImageRef*, 2> drumPlates_{};       // +0xf70, front_
    std::array<ImageRef*, 2> descriptionBoxes_{};  // +0xf78
    std::array<ImageRef*, 2> boxes_{};            // +0xf80: never shown
    std::array<ImageRef*, 2> plates_{};           // +0xf88
    ImageRef* digits_ = nullptr;                  // +0xf90
    Image* countArrow_ = nullptr;                 // +0xf94
    std::array<Image*, 2> things_{};              // +0xfa8
    Image* hearts_ = nullptr;                     // +0x1db4
    Image* letterSheet_ = nullptr;                // +0x1db8, front_
    std::array<ImageRef*, 6> letters_{};          // +0x1dbc, front_
    std::array<std::array<Image*, battle_drum::kPlaces>, 2> hands_{};  // +0x1df8
    Image* stockPlate_ = nullptr;                 // +0x1dac
    Image* stockDigits_ = nullptr;                // +0x1db0
    Image* banner_ = nullptr;                     // +0x1ee8, front_, and so are all that follow
    Image* petals_ = nullptr;                     // +0x1ef0
    std::array<ImageRef*, 18> petal_{};           // +0x1f0c, +0x1f3c, +0x1f44: 12, 2 and 4 of three kinds
    Image* victoryWord_ = nullptr;                // +0x1eec
    Image* victoryStar_ = nullptr;                // +0x1efc
    Image* victoryFlash_ = nullptr;               // +0x1f00
    Image* broken_ = nullptr;                     // +0x1f04

    Image cursor_;                                // 0xa96050
    Image letterIcons_;                           // of the texts
    std::array<Text, 2> says_;                    // +0x2f88: by language, as all texts are
    std::array<Text, 4> names_;                   // +0xfb0
    std::array<Text, 4> descriptions_;            // +0x37f8
    TextReveal reveal_;                           // +0x3678
    bool shows_ = false;                          // +0x3710
    Fader<int> black_, white_;                    // +0x3724, +0x378c
    TouchAreas areas_;                            // +0xec0

    // What moves
    int letterKind_ = 0;                          // +0x36e8
    int letterStep_ = 0;                          // +0x36ec: 1 they come, 2 stand, 3 are to go, 4 go
    int letterCount_ = 0;                         // +0x36f4
    int64_t lettersSince_ = 0;                    // +0x3708
    int64_t lettersAt_ = -1;                      // the frame lettersRun() has been in
    std::array<std::u16string, 2> toSay_;         // +0x1f80
    int shout_ = 0;                               // +0x2f80: the voice of what is said next
    bool scrolling_ = false;                      // +0x9dc4
    int scrolled_ = 0;                            // +0x36d4: pixels
    int autoLeft_ = 0;                            // +0x36e0: frames until the auto mode goes on
    struct Shaking {
        const std::vector<BattleShake>* steps = nullptr;
        size_t at = 0;
        int64_t since = 0;
        void begin(const std::vector<BattleShake>& what, int64_t now) { steps = &what, at = 0, since = now; }
    };
    Shaking victimShakes_, groundShakes_, thingShakes_;  // +0xa58, +0xa5c, +0x1f70

    RandomGenerator random_;                      // 0xf2b740, seeded at each start
    bool drumsTurn_ = false;                      // +0x6b6a
    std::array<float, 2> drumPlace_{}, drumSpeed_{};  // +0x6b50, +0x6b58
    std::array<bool, 2> drumStopped_{};           // +0x6b68
    int drumsLeft_ = 0;                           // +0x6b6c
    std::array<int, 2> drumWaits_{};              // +0x371c
    std::array<std::unique_ptr<Context>, 2> private_;  // +0x6b88: each runs a script of the thing chosen

    int countSide_ = -1, countRow_ = -1, countSign_ = 0, countLeft_ = 0;  // +0x6b70..+0x6b7c
    int64_t countSince_ = 0;                      // +0x6b80
    int gauge_ = 0, gaugeGoal_ = 0;               // +0x9db8, +0x9dbc
    int victoryStep_ = 0;                         // +0x1f54
    int64_t victorySince_ = 0, flashSince_ = 0;   // +0x1f68, +0x1f60
    std::array<MoveKey, 6> starWay_{};            // 0x895ae0
};

}  // namespace nyan::luca

#pragma once

// The batting practice of LITBUS_WIN32.exe: the page itself (class cPt, object 0x102d390), the explanations over it (cPtEvent,
// 0xfaa008) and what everybody has learned, shown afterwards (cPtParameterUp, 0x1032428 + 0xf30). What happens on the field is
// in litbus_practice_field.hpp, what of it is seen where in litbus_practice_scene.hpp; here pictures, sounds, texts and the player's
// input belong to it. Addresses are LITBUS_WIN32.exe's.

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/litbus_practice_field.hpp"
#include "nyan/luca/litbus_practice_menu.hpp"
#include "nyan/luca/litbus_practice_scene.hpp"
#include "nyan/luca/litbus_practice_words.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/tasks/little_busters_games.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class LitbusPractice;
namespace practice {
struct Films;
}

// Pages with a picture and a text in the message window, one after another.
class LitbusPracticeEvent final : public LitbusEffect {
public:
    explicit LitbusPracticeEvent(Engine& engine);
    // 0x5c5660, 0x594cb0
    void show(LitbusPractice& practice, std::vector<practice::EventPage> pages);
    void listFiles(FileList& list) override;            // 0x5c55b0
    void beforeFibers() override { wholeKey(); }        // 0x54a140
    void onStart() override;                            // 0x5c5770
    void main() override;                               // 0x5c5790
    void draw(DrawStep step) override;                  // 0x5c6430
    bool rebuild() override { return false; }           // the plain one

private:
    void write(const practice::EventPage& page, bool always);
    bool goesOn();

    LitbusPractice* practice_ = nullptr;
    std::vector<practice::EventPage> pages_;            // +0x558c, +0x568c
    size_t page_ = 0;                                   // +0x5690
    ImageList list_;                                    // +0xac8
    Image* picture_ = nullptr;                          // +0xb78
    std::array<Text, 2> texts_;                         // +0xb80
    bool windowOpen_ = false;                           // +0x5588
};

// The bars with everybody's abilities, which grow by what the practice has given.
class LitbusPracticeGrowth final : public LitbusEffect {
public:
    explicit LitbusPracticeGrowth(Engine& engine);
    void startFromScript(ScriptVm& script) override;    // 0x5c6820
    void scriptCommand(ScriptVm& script) override;      // 0x5c6930
    void listFiles(FileList& list) override;            // 0x5c66c0
    static void listFiles(FileList& list, int light);   // 0x5c66e0
    void beforeFibers() override;                       // 0x5c6aa0
    void onStart() override;                            // 0x5c6a60
    void main() override;                               // 0x5c6b20
    void draw(DrawStep step) override;                  // 0x5c7cb0
    void onEnd() override;                              // 0x5c8550

private:
    struct Row {
        int who = 0;                                    // +0xf30
        Image* plate = nullptr;                         // +0xc2c
        std::array<Image*, practice::kAbilityKinds> numbers{}, words{};  // +0xc60, +0xd78
    };
    void book(int ability, int who);                    // 0x5c8620
    void drawNumber(int value, int x, int y, int alpha);  // 0x5c8560
    bool present(int who) const;

    int light_ = 0;                                     // +0xe98
    ImageList list_, growing_;                          // +0xac8, +0xb78
    Image *ground_ = nullptr, *letters_ = nullptr;      // +0xc28, +0xc54
    std::vector<Row> rows_;                             // +0xf2c
    Fader<int> black_;                                  // +0xea0
    bool drawn_ = false;                                // +0xe9c
};

class LitbusPractice final : public LitbusEffect, public practice::Host, public LittleBustersGames::Practice {
public:
    explicit LitbusPractice(Engine& engine);
    ~LitbusPractice() override;

    // ---- the script's commands
    void party(Context& context, int day, int light, int part) override;          // PT, 0x595090
    void partyFunction(Context& context, int day, int light, int part) override;  // PTFUNC, 0x5c5210
    bool partyAhead(Context& walker, int day, int light, int part) override;      // 0x59b010

    // ---- the task
    void listFiles(FileList& list) override;            // 0x5951b0
    static void listFiles(FileList& list, int day, int light, int part);  // 0x5951e0
    void onStart() override;                            // 0x5956c0
    bool onOpen() override;                             // 0x595f20
    bool onContinue() override;                         // 0x596980
    bool onClose() override;                            // 0x597ea0
    void pause(bool stands);
    void draw(DrawStep step) override;                  // 0x598be0
    void onEnd() override;                              // 0x59afc0
    bool rebuild() override { return false; }           // the plain one

    // Who is there, also when the page is over: [0x1032134] + 0x88 who.
    bool present(int who) const { return field_ && who >= 0 && who < practice::kFigures && field_->figures[static_cast<size_t>(who)].present; }
    bool over() const { return !field_ || field_->over; }  // +0x491d
    int light() const { return field_ ? field_->light : 0; }
    const practice::Words& words() const { return *words_; }

    // ---- what the field asks for
    bool pageAbove() override;
    bool looping(int slot) override;
    void stopLoop(int slot) override;
    bool speaking() override;
    void playAtOnce(int sound) override;
    void cutVoice() override;
    void tell(const practice::Speech& speech) override;
    void showEvent(std::vector<practice::EventPage> pages) override;
    void showGuide(int slot, int cell) override;
    void hideWords() override;
    void hideGuide(int slot) override;
    int32_t variable(int number) override { return LitbusEffect::variable(number); }
    void setVariable(int number, int32_t value) override { LitbusEffect::setVariable(number, value); }

private:
    enum State { kPlay = 0, kFilesOfGrowth = 1, kDarkens = 2, kMenuComes = 10, kMenu = 11, kChosen = 12, kHolds = 13, kAsks = 20, kAsked = 21 };

    void begin();                                       // 0x59c270
    void step(const practice::Input& in);               // 0x59c390
    void steer(const practice::Input& in);              // the first part of it
    void play(const practice::Sound& sound);
    practice::Input read();
    void takeHold();                                    // where a finger or the mouse has come down
    int buttonAt(float x, float y) const;               // 0x4ff6f0
    int zoneAt(float x, float y) const;                 // the same with another list
    bool menuAsked();
    void menuOpens();
    void menuCloses(bool slides);
    void menuFrame();
    void menuPictures();                                // the last part of 0x598be0
    void openPictures();
    Image& openAt(int offset, int picture);
    void follow(int offset);                            // the picture of a slot, as Scene has it
    void drawSpeech();
    void clearWords();
    static void wear(Image& image, const practice::Sprite& sprite, practice::Sprite& last);

    RandomGenerator random_, otherRandom_;              // +0x1ae0; the same of the object at 0x106cc30, which only counts
    bool otherSeeded_ = false;
    std::unique_ptr<practice::Field> field_;
    std::unique_ptr<practice::Scene> scene_;
    std::unique_ptr<practice::Words> words_;
    std::unique_ptr<practice::Films> films_;

    // The pictures of the slots 0xc68 to 0x1008, and what they show now.
    struct Shown {
        Image* image = nullptr;
        practice::Sprite last;
    };
    std::array<Shown, (practice::Scene::kEnd - practice::Scene::kFirst) / 4> shown_;
    std::unique_ptr<ImageList> list_, menuList_;        // +0xa9c, +0xbfc and +0xbb8
    std::array<Text, 2> texts_;                         // +0x12f8
    int speechLeft_ = 0;                                // +0x12f0
    bool voiceWaits_ = false;                           // 0xa64e28

    int step_ = 0;                                      // +0x9f8
    int state_ = kPlay;                                 // +0x9fc
    int closing_ = 0;                                   // +0xa00
    bool drawn_ = false;                                // +0x24a8
    bool paused_ = false;                               // +0x9e8: its pictures stand still
    Fader<int> black_, shade_;                          // +0x1a10, +0x1a78

    int zone_ = -1, touched_ = -1, letGo_ = 0;          // +0x1288, +0x128c, +0x12d4
    int64_t steeredAt_ = 0;                             // +0x1280
    float holdX_ = 0, holdZ_ = 0, flingX_ = 0, flingZ_ = 0;  // +0x126c to +0x1278

    Image* ground_ = nullptr;                           // +0x1000
    std::array<Image*, practice::Menu::kButtons> buttons_{}, lit_{};  // +0x100c, +0x104c
    std::array<practice::Menu::Area, practice::Menu::kButtons> areas_{};  // +0x108c
    practice::Menu menu_;                               // +0x1290, +0x1294, +0x5a58
    int64_t blinkFrom_ = 0;                             // +0x12a0
    int chosenLeft_ = 0;                                // +0x1298
    bool byKeys_ = false;                               // +0x12c8
    bool snaps_ = false;                                // +0x5fc0

    std::array<int, 256> loops_{};                      // +0x5ad0: 1 and 2 on the channel before it, 0x594bd0
};

}  // namespace nyan::luca

#pragma once

// The title of LITBUS_WIN32.exe (task::cTitleMenu, vtable 0x79fdbc, object 0xf72150): one of three looks, by how much the player
// has read, with a row of buttons and in the third look a second one for the two ways to begin. When a story starts, and when
// nobody touches anything for twenty seconds, lights fly over it (early_title_lights.hpp). Its own class, for it shares little with
// the later exes' (title_menu.hpp) but its place among the tasks and the picture that stands in for it under its pages.
//
// Not here: ScrSelect and LabelSelect, two of its children, and the keys that lead to them, for the developers alone.

#include <array>
#include <vector>

#include "nyan/luca/tasks/early_title_lights.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

class EarlyTitleMenu : public TitleMenu {
public:
    // Which picture and which buttons: +0x5ebc.
    enum Look : int { First = 0, Second = 1, Third = 2 };
    static Look lookFor(bool readSecond, bool readThird) { return readThird ? Third : readSecond ? Second : First; }

    // A row of buttons; `usable` says which of them are there. The cursor stays at the ends. In 0x53cdc0.
    static int stepLeft(int cursor, const std::vector<bool>& usable);
    static int stepRight(int cursor, const std::vector<bool>& usable);

    explicit EarlyTitleMenu(Engine& engine);
    ~EarlyTitleMenu() override;

    void forgetPlace() override { cursor_ = 0; }
    void playMusic() override;
    void playTrack(int id, int delayMs = 0) override;
    void retakePicture(bool onlyIfPointerChanged) override;

    void init() override;               // 9, 0x53b750
    void main() override;               // 10, 0x53bdc0
    void onStart() override;            // 12, 0x53bce0
    void beforeFibers() override;  // 1, 0x49dba0: the key for the language
    void frameStartSecond() override;   // 17, 0x53bcb0
    void prepareDraw() override;        // 3, 0x540dd0
    void draw(DrawStep step) override;  // 14, 0x540f00
    void onEnd() override;              // 20, 0x541600
    void listFiles(FileList& files) override;  // 24, 0x53b8f0
    void onLanguageChange() override {}        // 32, 0x541620: a mark nothing reads
    void onBackToTitle() override {}
    void queueFiles() override { Task::queueFiles(); }
    void requestFiles() override { Task::requestFiles(); }
    void writeSave(Bytes&) override {}
    void readSave(ByteReader&) override {}

private:
    class Cover;  // task::cTitleMenu::cStartEffect
    friend class Cover;

    enum class Row : int { Start, Load, Options, Pictures, Music, Keyword, Exit };
    struct Button {
        Image* plain = nullptr;
        Image* lit = nullptr;
        FiberTask* task = nullptr;
        int mode = kUnset;
        uint64_t label = 0;  // the place of the name in the exe: the script it starts
    };
    static constexpr int kStays = -1;

    void open();                        // 0x53bdc0, step 0
    void appear();                      // the second look's first time
    int useButtons();                   // 0x53cdc0: the chosen button of the column
    int input();                        // one frame of it: the button, or kStays
    bool moved(int before);
    int decide();                       // -1: the second row opened
    void startStory();                  // the end of 0x53cdc0
    void fadeToBlack();
    void lightsUntilBlackFalls();
    void whiteOut();
    void pauseBeforeWhite();            // 0x53ae60
    void idle();                        // the lights while nobody is there
    void closeSecondRow();
    void blinkFor();
    void leave(const Button& button);
    void comeBack();                    // step 1
    void layOut();                      // 0x5456d0
    void addButton(int column, const std::vector<int>& place, const std::vector<int>& lit);  // 0x546280
    void beginLights(int passed, int length);
    void drawLights();
    void mouseToCursor();               // 0x541470
    void playStart(bool full);
    bool skipAsked();
    bool busy(Fader<int>& fader);
    int valueOf(Fader<int>& fader);
    void fadeOut(Image* image);
    void fadeIn(Image* image);
    std::vector<bool> usable() const;
    std::vector<Button>& row() { return buttons_[static_cast<size_t>(column_)]; }
    TouchAreas& areas() { return areas_[static_cast<size_t>(column_)]; }
    double counter() const;

    std::unique_ptr<Cover> cover_;               // +0x5ec8
    ImageList back_, front_;                     // +0xa60, +0xb10
    std::array<std::vector<Button>, 2> buttons_; // +0xdcc
    std::array<TouchAreas, 2> areas_;            // +0xcdc
    std::array<Image*, 2> marks_{};              // +0xdc0: beside the row
    std::array<Image*, 2> bars_{};               // +0x9e64: under the rows of the third look
    Image *light_ = nullptr, *night_ = nullptr, *corner_ = nullptr;  // +0xabd4, +0xadd8, +0xaddc
    Image* newStart_ = nullptr;                  // +0xade0
    std::array<int, 2> cursors_{};               // +0x5c78
    int cursor_ = 0;                             // +0x5eb0: when the story began
    int look_ = First;                           // +0x5ebc
    int column_ = 0;                             // +0x5cf8 at rest
    Fader<float> rowsUp_;                        // +0x5d60: 1 when the second row has come
    Fader<int> white_, black_;                   // +0x5ddc, +0x5e44
    double glowSince_ = 0.0, marksSince_ = 0.0;  // +0x5c80, +0x5b50
    int blink_ = 0;                              // +0x5c70
    bool appeared_ = false;                      // +0x9e70
    bool lightsFly_ = false, lightGoesRound_ = false;  // +0xabd0, +0xabd1
    EarlyTitleLights lights_;
};

}  // namespace nyan::luca

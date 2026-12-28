#pragma once

// What stands around a battle of Little Busters! (the battle itself: litbus_battle.hpp): who meets whom, the two small windows with the
// rank beside the scene, and the list of all ranks. Addresses are LITBUS_WIN32.exe's; so are offsets, in the object.

#include <array>
#include <string>

#include "nyan/luca/battle_show.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Context;

// The page of that class, whether it is open or not; nullptr if the game has none.
template <typename Page>
Page* battlePage(Engine& engine);

// The two windows: whose turn it is to be asked, with their ranks (class cBtRankWin, the object 0xf98d68). The variables 0x401 and
// 0x402 say which of them is there, 0x1981 and 0x1982 who is in it; so a load can bring them back.
class LitbusRankWindow final : public LitbusEffect {
public:
    explicit LitbusRankWindow(Engine& engine);

    void startFromScript(ScriptVm& script) override;  // 0x57b960
    // 0 only opens it, 1 and 2 the left and the right one come, 3 and 4 they go, 10 both that the variables name. 0x57b980.
    void startWithMode(int mode) override;
    void listFiles(FileList& files) override;         // 0x57b890
    void filesOfWalk(Context& walker, FileList& files) override;  // 0x57bf80
    void onStart() override;                          // 0x57c0b0
    bool onOpen() override;                           // 0x57c0f0
    bool onContinue() override;                       // 0x57c1c0
    bool onClose() override;                          // 0x57c260
    void onEnd() override { goesOnAtEnd_ = false; }   // 0x57c2f0
    void draw(DrawStep step) override;                // 0x57c2c0
    void resetFields() override;
    bool rebuild() override;                          // 0x57c300

    void refresh();                                   // 0x57c5a0: as the variables say
    void leaveSideways();                             // 0x57c9c0: a versus page begins
    void fade();                                      // 0x57ca90: the ranks' page begins
    // The files of a mode, for whoever reads `c`'s script. 0x57b8b0.
    void filesOf(int mode, Context& c, FileList& files) const;

private:
    int pictureOf(int side, Context& c) const;  // 0x57c460, 0x57c500
    int frames() const;                               // 18, or none while the state is put back
    void shows(int side, bool standsAgain);
    void takePicture(int side);
    int home(int side) const;                         // where the window stands
    static bool there(const Image& image) { return isThere(image); }

    ImageList list_;                                  // +0xac8
    std::array<Image*, 2> windows_{};                 // +0xb78
    std::array<Image*, 2> plates_{};                  // +0xb80
    std::array<BattleLetters::Cut, 15> cuts_{};       // 0x8045b0
    bool cutsRead_ = false;
    int mode_ = 0;                                    // +0xb90
    bool made_ = false;                               // +0xb94
    bool goesOnAtEnd_ = false;                        // +0xba0
    int state_ = 0;                                   // +0x9fc
};

// Who meets whom, before a battle (class cBattleVS, the object 0xfa4b88).
class LitbusBattleVs final : public LitbusEffect {
public:
    explicit LitbusBattleVs(Engine& engine);

    void startFromScript(ScriptVm& script) override;  // 0x5796c0
    void listFiles(FileList& files) override;         // 0x579420
    void filesOfWalk(Context& walker, FileList& files) override;  // 0x5797e0
    void onStart() override;                          // 0x579910
    void beforeFibers() override { languageKey(); }   // 0x5517c0
    bool onOpen() override;                           // 0x579970
    bool onContinue() override;                       // 0x57a6c0
    bool onClose() override;                          // 0x57a840
    void onEnd() override { black_ = 0; }             // 0x57aa80
    void draw(DrawStep step) override;                // 0x57a860
    void resetFields() override;

    void filesOf(Context& c, FileList& files) const;  // 0x579440
    // The battle is one for the ranks, whose plates are shown, here and on the battle's page. It stays when the page has closed.
    bool ranked() const { return ranked_ == 1; }      // +0xb7c

private:
    int portrait(int person, Context& c) const;
    void makeTexts();
    void open();
    void begins();
    void comes(int side);                             // 0 the right one, above; 1 the left one, below
    int64_t passed() const { return clock() - since_; }

    ImageList list_;                                  // +0xac8
    Image* sheet_ = nullptr;                          // +0xb90
    std::array<ImageRef*, 4> bars_{};                 // +0xb94: the ground, above, below, the line
    Image* sign_ = nullptr;                           // +0xba4
    std::array<Image*, 2> portraits_{}, names_{}, plates_{}, ranks_{};  // +0xba8, +0xbb0, +0xbb8 and +0xbc0, +0xbbc and +0xbc4
    std::array<std::array<Text, 2>, 2> titles_;       // +0xbc8, +0x12b8: by side and language
    int ranked_ = 0;
    int holds_ = 0;                                   // +0xb80
    int64_t since_ = 0;                               // +0xb88
    int black_ = 0;                                   // +0x19b0
    bool made_ = false;                               // +0x19b4
    int channel_ = 0;                                 // +0x19b8
    int state_ = 0;                                   // +0x9fc
};

// All ranks, the first three large (class cBattleRanking, the object 0xfa36d8). Two of the persons may be marked: those who have met.
class LitbusBattleRanking final : public LitbusEffect {
public:
    explicit LitbusBattleRanking(Engine& engine);

    void startFromScript(ScriptVm& script) override;  // 0x577210
    void listFiles(FileList& files) override;         // 0x5771a0
    void onStart() override;                          // 0x5773c0
    void main() override;                             // 0x5773e0
    void draw(DrawStep step) override;                // 0x5785a0
    void resetFields() override;

private:
    int personAt(int place) const;                    // 0x576ee0; -1 = nobody
    void open();
    void makeTitles();
    void drawRow(int place);                          // 0x5786d0

    ImageList list_;                                  // +0xa58
    ImageList badges_;                                // +0xb08
    Image* sheet_ = nullptr;                          // +0xbb8
    std::array<ImageRef*, 2> plates_{};               // +0xbbc, +0xbc8: a large and a small one
    std::array<Image*, 3> portraits_{};               // +0xbcc
    std::array<ImageRef*, 11> rows_{};                // +0xc04
    std::array<Image*, 2> badge_{}, numbers_{}, changes_{};  // +0xc30, +0xc38, +0xc40
    std::array<Text, 2> titles_;                      // +0xda0
    Fader<int> black_;                                // +0xc68
    bool shows_ = false;                              // +0xc58
    int first_ = -1, second_ = -1, changed_ = 0;      // +0x1490, +0x1494, +0x1498
    int count_ = 0;                                   // +0x14a8
    int64_t since_ = 0;                               // +0x14a0
};

}  // namespace nyan::luca

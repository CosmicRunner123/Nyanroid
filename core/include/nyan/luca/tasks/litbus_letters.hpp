#pragma once

// The lettering of Little Busters! English Edition: texts that are pictures. Every number is one of LITBUS_WIN32.exe, whose
// addresses these are; the pictures' ids are its own, too. What they share: tasks/litbus_effect.hpp.

#include <array>

#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

// Text pictures of 16 rows, one over another in the file, that run by as the text appears. class cMoji.
class LitbusMoji final : public LitbusEffect {
public:
    explicit LitbusMoji(Engine& engine);
    void onStart() override;                          // 0x552ac0
    void startFromScript(ScriptVm& script) override;  // 0x5527c0
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x5529f0
    bool onOpen() override;                           // 0x552b20
    bool onContinue() override;                       // 0x552df0
    bool onClose() override;                          // 0x5532c0
    void beforeFibers() override;                     // 0x5533f0
    void draw(DrawStep step) override;                // 0x5534c0
    void onEnd() override {}
    void resetFields() override;                      // 0x553350
    void onPictureShown() override { end(); }  // 0x49d240: a new scene takes the text away

    static constexpr int kRows = 16;

private:
    void hurryLineOver();
    bool opened(Image& image) const;
    void showRows(Image& image, int frames, int rowMs);
    void lastRow(Image& image);

    ImageList list_;
    Image* first_ = nullptr;   // +0xb78
    Image* second_ = nullptr;  // +0xb7c: comes in the first one's place
    int number_ = 0, ms_ = 0, kind_ = 0, next_ = 0, plateAlpha_ = 0;  // +0xb80, b84, b8c, b90, ba4
    int appearing_ = 0;        // +0xba0
    int openStep_ = 0;         // +0x9f8
    Fader<int> plate_;         // +0xba8
};

// Up to four lines one below another. class cMojiKm.
class LitbusMojiKm final : public LitbusEffect {
public:
    explicit LitbusMojiKm(Engine& engine);
    void onStart() override;                          // 0x553900
    void startFromScript(ScriptVm& script) override;  // 0x553740
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x5529f0
    bool onOpen() override;                           // 0x553ae0
    bool onContinue() override;                       // 0x553cd0
    bool onClose() override;                          // 0x554120
    void beforeFibers() override { lettersKeys(); }   // 0x554160
    void draw(DrawStep step) override;                // 0x554230
    void resetFields() override;                      // 0x554130

private:
    ImageList list_;
    std::array<Image*, 4> lines_{};  // +0xb78
    int last_ = 0, number_ = 0, ms_ = 0, below_ = 0;  // +0xb88, b8c, b90, b9c
    int openStep_ = 0;               // +0x9f8
};

// One text that fades in, stands for four seconds and goes. class cMojiKm9510.
class LitbusMojiKm9510 final : public LitbusEffect {
public:
    explicit LitbusMojiKm9510(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x554460
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x554530
    void main() override;                             // 0x554630
    void beforeFibers() override { lettersKeys(); }   // 0x554160
    void draw(DrawStep step) override;                // 0x554230

private:
    ImageList list_;
    int kind_ = 0, number_ = 0;  // +0xb7c, +0xb80
};

// The lines of a text one after another, in place. class cMojiKm9510_03.
class LitbusMojiKm951003 final : public LitbusEffect {
public:
    explicit LitbusMojiKm951003(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x554b80
    void listFiles(FileList& files) override;         // 0x554af0
    void main() override;                             // 0x554d50
    void beforeFibers() override { lettersKeys(); }   // 0x554160
    void draw(DrawStep step) override;                // 0x554230

private:
    ImageList list_;
    int text_ = 0;  // +0xc28
};

// One picture for a given time. class cMojiSs.
class LitbusMojiSs final : public LitbusEffect {
public:
    explicit LitbusMojiSs(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x555380
    void filesAhead(OperandReader& in, FileList& list) override { listWith(number_, int{in.i16()}, list); }  // 0x555490
    void listFiles(FileList& files) override;
    void main() override;                             // 0x5555d0
    void beforeFibers() override { lettersKeys(); }   // 0x554160
    void draw(DrawStep step) override;                // 0x54d860

private:
    ImageList list_;
    int number_ = 0, in_ = 0, hold_ = 0, out_ = 0;  // +0xb18 on
};

// A leader like that of a film, cell by cell. class cMojiSsFilm.
class LitbusMojiSsFilm final : public LitbusEffect {
public:
    explicit LitbusMojiSsFilm(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x555800
    void listFiles(FileList& files) override;         // 0x5557e0
    void main() override;                             // 0x5558b0
    void beforeFibers() override { lettersKeys(); }   // 0x554160
    void draw(DrawStep step) override;                // 0x54d860

private:
    ImageList list_;
    int number_ = 0;  // +0xb18
};

// A text that is written letter by letter. class cMojiSsKuro.
class LitbusMojiSsKuro final : public LitbusEffect {
public:
    explicit LitbusMojiSsKuro(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x555c70
    void listFiles(FileList& files) override;         // 0x555c10
    void main() override;                             // 0x555d10
    void beforeFibers() override { lettersKeys(); }   // 0x554160
    void draw(DrawStep step) override;                // 0x54d860

    // How much of the text is there after so many frames, in pixels.
    static int writtenJapanese(int frames) { return (frames / 20 + 1) * 28; }
    static int writtenEnglish(int frames);

private:
    ImageList list_;
};

// The same in two halves, from cells; a new language changes them at once. class cMojiSsKuro2.
class LitbusMojiSsKuro2 final : public LitbusEffect {
public:
    explicit LitbusMojiSsKuro2(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x555c70
    void listFiles(FileList& files) override;         // 0x556280
    void main() override;                             // 0x556470
    void beforeFibers() override;                     // 0x5562f0
    void draw(DrawStep step) override;                // 0x54d860

private:
    void cells(int first, int last, int ms);
    void waitForCells();

    ImageList list_;
    Image* text_ = nullptr;  // +0xb08
    int half_ = 0;           // +0xb24: the cell the first half ends with
    int part_ = 0;           // +0x9fc
    bool cut_ = false;       // +0xb9d
};

// 33 lines that come and go, each at its time. class cMojiYk.
class LitbusMojiYk final : public LitbusEffect {
public:
    explicit LitbusMojiYk(Engine& engine);
    void onScriptInit() override { end(); }  // 49, 0x49d240
    void startFromScript(ScriptVm& script) override;  // 0x555c70
    void listFiles(FileList& files) override;         // 0x556920
    void main() override;                             // 0x5569d0
    void beforeFibers() override { lettersKeys(); }   // 0x554160
    void draw(DrawStep step) override;                // 0x54d860

    static constexpr int kLines = 33;
    // A place all lines of a group have, of 640 x 448, and when they come: every 180 frames from `first` on.
    struct Group { int lines, x, y, first; };
    static constexpr std::array<Group, 10> kGroups{{{2, 320, 224, 0},
                                                    {3, 400, 149, 480},
                                                    {4, 200, 37, 930},
                                                    {2, 120, 224, 1050},
                                                    {2, 480, 298, 1830},
                                                    {2, 160, 261, 2220},
                                                    {5, 240, 336, 540},
                                                    {6, 280, 373, 1440},
                                                    {6, 360, 112, 1470},
                                                    {1, 320, 224, 2880}}};

private:
    ImageList list_;
};

// A page of up to six lines over the darkened scene, with voices. class cTnr.
class LitbusTnr final : public LitbusEffect {
public:
    explicit LitbusTnr(Engine& engine);
    void onStart() override;                          // 0x55b9f0
    void startFromScript(ScriptVm& script) override;  // 0x55b750
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x55b890
    bool onOpen() override;                           // 0x55ba10
    bool onContinue() override;                       // 0x55bb00
    bool onClose() override;                          // 0x55bf10
    void afterFibers() override;                      // 0x55bf40
    void draw(DrawStep step) override;                // 0x55c030

private:
    bool cutShort() const { return focused() && hurried(); }

    ImageList list_;
    std::array<Image*, 6> lines_{};  // +0xb78
    int number_ = 0, voice_ = 0, line_ = 0, rest_ = 0;  // +0xb90, b98, b9c, ba0
    int openStep_ = 0;               // +0x9f8
    int64_t complete_ = 0;           // +0xc10
    Fader<int> plate_;               // +0xba4
};

// The name of who speaks a voice, for a while. class cVcName.
class LitbusVcName final : public LitbusEffect {
public:
    explicit LitbusVcName(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x55c840
    void filesAhead(OperandReader& in, FileList& list) override { listWith(number_, int{in.i16()}, list); }  // 0x55c890
    void listFiles(FileList& files) override;         // 0x55c820
    void main() override;                             // 0x55c9f0
    void draw(DrawStep step) override;                // 0x554230

private:
    ImageList list_;
    int number_ = 0;  // +0xb80
};

// A picture that slides in over a plate and waits for the player. class cTuAn.
class LitbusTuAn final : public LitbusEffect {
public:
    explicit LitbusTuAn(Engine& engine);
    void startFromScript(ScriptVm& script) override;         // 0x55c160
    void listFiles(FileList& files) override;                // 0x55c0a0
    void main() override;                                    // 0x55c1d0
    void beforeFibers() override { languageKeyFocused(); }  // 0x5517c0
    void draw(DrawStep step) override;                       // 0x54d860

private:
    ImageList list_;
};

}  // namespace nyan::luca

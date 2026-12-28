#pragma once

// What LITBUS_WIN32.exe tells and asks the player inside the story: the day of the calendar, a saying, a question with two or three
// buttons, a notice. What they have in common: tasks/litbus_effect.hpp.

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

// The day begins: the month's sheet, the day of the week and the date. class cCalender.
class LitbusCalender final : public LitbusEffect {
public:
    explicit LitbusCalender(Engine& engine);
    void startFromScript(ScriptVm& script) override;           // 0x548cd0
    void listFiles(FileList& list) override;                   // 0x548d50
    void main() override;                                      // 0x548ff0
    void beforeFibers() override { wholeAndLanguageKeys(); }   // 0x548f80
    void draw(DrawStep step) override;                         // 0x549660
    bool rebuild() override;                                   // 0x499c60

private:
    void wait(int frames);  // 0x5494c0

    ImageList list_;
    Image* date_ = nullptr;  // +0xb10
    bool hurry_ = false;     // +0xb14: the player had asked for more already
    Fader<int> black_;       // +0xb18
};

// A saying: its picture drifts, light runs over it, and its words appear. class cMeigen.
class LitbusMeigen final : public LitbusEffect {
public:
    explicit LitbusMeigen(Engine& engine);
    void startFromScript(ScriptVm& script) override;        // 0x550e40
    void filesAhead(OperandReader& in, FileList& list) override { listWith(which_, int{in.i16()}, list); }  // 0x550eb0
    void listFiles(FileList& list) override;
    void onStart() override;                                // 0x550fe0
    void main() override;                                   // 0x551060
    void beforeFibers() override { wholeKeyFocused(); }     // 0x54b500
    void afterFibers() override { languageKey(); }          // 0x5517c0
    void draw(DrawStep step) override;                      // 0x5517e0
    bool rebuild() override;

private:
    void finishAll();
    bool asked() const { return focused() && (goOnPressed() || tapped()); }

    ImageList list_;
    Image* ground_ = nullptr;  // +0xb78
    Image* light_ = nullptr;   // +0xb7c
    Image* words_ = nullptr;   // +0xb80
    Fader<int> black_;         // +0xb84
    bool drawn_ = false;       // +0xbec
    int which_ = 0;            // +0xbf0
    int time_ = 0;             // +0xbf8
};

// A question whose answers are buttons. The answer goes into a variable. class cInfoSelect.
class LitbusInfoSelect final : public LitbusEffect {
public:
    explicit LitbusInfoSelect(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x54ec00
    void filesAhead(OperandReader& in, FileList& list) override { listWith(kind_, int{in.i16()}, list); }  // 0x54ece0
    void listFiles(FileList& list) override;          // 0x54eb60
    void onStart() override;                          // 0x54ee10
    void main() override;                             // 0x54ee20
    void afterFibers() override { languageKey(); }    // 0x5509c0
    void draw(DrawStep step) override;                // 0x5509d0

private:
    struct Area {
        int x = 0, y = 0, w = 0, h = 0;
    };
    void makeButtons();
    int areaAt(float x, float y) const;  // 0x4ff6f0
    enum class Turn { GoOn, Taken, Leave };
    Turn choosing();                     // one frame of it
    void choose(int which, bool sounds);
    int glow(float angle) const;

    ImageList list_, litList_;
    Image* ground_ = nullptr;             // +0xc28
    std::array<Image*, 3> buttons_{};     // +0xc38
    std::array<Image*, 3> lit_{};         // +0xc44
    std::array<Area, 3> areas_{};         // +0xc50
    int kind_ = 0;                        // +0xcbc
    int current_ = 0, count_ = 0;         // +0xcc0, +0xcc4
    int64_t since_ = 0;                   // +0xcc8
    bool pressedOn_ = false;              // +0xcd0
};

// The names the notices speak of; the battles' tables have them. A task that knows them has this as a base.
class LitbusNames {
public:
    virtual ~LitbusNames() = default;
    virtual std::u16string itemName(int item, int language) const = 0;  // 0xf9deec + 12 item
    virtual int itemColour(int item) const = 0;                         // 0xf9deea
    virtual std::u16string titleOf(int person, int language) const = 0;  // 0x57b5e0
};

// A notice: a line or two in a frame over the scene. class cPopup.
class LitbusPopup final : public LitbusEffect {
public:
    explicit LitbusPopup(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x558e50
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x559480
    void listFiles(FileList& list) override;          // 0x558de0
    void onStart() override;                          // 0x559a10
    bool onOpen() override;                           // 0x559a40
    bool onContinue() override;                       // 0x559d70
    bool onClose() override;                          // 0x55a1b0
    void onEnd() override;                            // 0x55a370
    void draw(DrawStep step) override;                // 0x55a200
    bool rebuild() override;

private:
    enum class Stay { UntilRead = 0, ForTime = 1, Open = 2 };
    using Words = std::array<std::u16string, 2>;  // Japanese, English
    void tell(int sound, const Words& words, bool goesOn, int ms);  // 0x5596d0, 0x5597b0
    void write(const Words& words);
    std::u16string filled(std::u16string_view form, std::initializer_list<std::u16string> values) const;
    std::u16string wide(uint32_t address) const;
    std::u16string textAt(uint32_t table, int index) const;
    const LitbusNames* names() const;
    void musicTo(float volume, int frames);
    void stopSounds();
    void letGoOfMusic();

    Image letters_;
    std::array<Text, 2> texts_;  // +0xb78, +0xef0
    Fader<int> there_;           // +0x1268
    int left_ = 0;               // +0x133c
    int sound_ = 0;              // +0x1340
    float music_ = 1.0f;         // +0x12d0: what it was
    int64_t since_ = 0;          // +0x1348
    int time_ = 0;               // +0x1350
    Stay stay_ = Stay::UntilRead;  // +0x1354
    bool goesOn_ = false;        // +0x1358: the script does not wait
};

}  // namespace nyan::luca

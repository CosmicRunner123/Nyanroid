#pragma once

// Pictures of LITBUS_WIN32.exe that tell the player something and go again: a mission, the name of an episode, the values of a
// person. What they have in common: tasks/litbus_effect.hpp. The scenes themselves are in tasks/litbus_scenes.hpp.

#include <cstdint>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class Image;

// A bar across the screen with a line of text that slides in from the right and out to the left. class cMission.
class LitbusMission final : public LitbusEffect {
public:
    explicit LitbusMission(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x551b40
    void filesAhead(OperandReader& in, FileList& list) override { listWith(number_, int{in.i16()}, list); }  // 0x551bb0
    void listFiles(FileList& list) override;          // 0x551af0
    void onStart() override;                          // 0x551d10
    void main() override;                             // 0x551d50
    void beforeFibers() override { wholeKeyFocused(); }  // 0x54b500
    void draw(DrawStep step) override;                // 0x552530
    void onEnd() override;                            // 0x552560

private:
    int middleOf(const Image& image) const;  // between the top and the message window

    ImageList list_;
    bool drawn_ = false;  // +0xbe8
    int number_ = 0;      // +0xbec
    Fader<int> fader_;    // +0xb80: nothing shows it
};

// The picture of an episode with its name; then all turns white. class cEpisodeIn.
class LitbusEpisodeIn final : public LitbusEffect {
public:
    explicit LitbusEpisodeIn(Engine& engine);
    void onScriptInit() override { end(); }  // 49, 0x49d240
    void startFromScript(ScriptVm& script) override;  // 0x5497d0
    void filesAhead(OperandReader& in, FileList& list) override { listWith(number_, int{in.i16()}, list); }  // 0x549860
    void listFiles(FileList& list) override;          // 0x5497a0
    void main() override;                             // 0x5499c0
    void beforeFibers() override { wholeAndLanguageKeys(); }  // 0x548f80
    void draw(DrawStep step) override;                // 0x549dc0

private:
    ImageList list_;
    Fader<int> white_;           // +0xb10
    int number_ = 0, ms_ = 0;    // +0xb7c, +0xb80
};

// The scene's extra knowledge: a panel, a gauge and five marks that hop. class cExInfo.
class LitbusExInfo final : public LitbusEffect {
public:
    explicit LitbusExInfo(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x55c160
    void listFiles(FileList& list) override;          // 0x5d1ca0
    void onStart() override;                          // 0x5d1e10
    void main() override;                             // 0x5d1e30
    bool rebuild() override { return Task::rebuild(); }  // 0x438fb0: a load does not end it
    void beforeFibers() override { languageKey(); }   // 0x5509c0
    void draw(DrawStep step) override;                // 0x5d2490

private:
    ImageList list_, marks_;  // +0xa58, +0xb08: the second one is drawn by hand
    Image* title_ = nullptr;  // +0xbbc
    Image* mark_ = nullptr;   // +0xbc0
    bool drawn_ = false, marked_ = false;  // +0xbc8, +0xbd8
    int64_t since_ = 0;       // +0xbd0
};

}  // namespace nyan::luca

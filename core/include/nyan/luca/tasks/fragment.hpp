#pragma once

// Splinters that fall or rise over the scene (class task::cFragment, LUNARiA.exe vtable 0x14049e9f0, object 0x1417822f0, code from
// 0x14035ac70): a picture of the scenario made of up to 128 small ones, in eleven groups that move each in its own way. Its operand
// says which: large ones falling, or many small ones rising with light of their own.

#include <array>
#include <memory>
#include <vector>

#include "nyan/luca/context.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/siglus_weather.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class Fragment : public ImageLinkedTask {
public:
    explicit Fragment(Engine& engine);  // 0x140020230

    void init() override;                                 // 11: 0x14035acb0
    void main() override;                                 // 12: 0x14035ad70
    void draw(DrawStep step) override;                    // 18: 0x140355b00
    void listFiles(FileList& files) override;             // 31: 0x14035acf0
    void startFromScript(ScriptVm& script) override;      // 38: 0x14035ad20. After the place: i8 mode

    static constexpr int kPictures = 128;
    enum Mode : int { kFalling = 1, kRising = 2 };  // another number: nothing, the task closes

    // One group: which pictures it moves and what SiglusWeather::begin() is told.
    struct Group {
        int first, count;  // of the pictures
        int cell, periodY, scale;
    };
    static const std::array<Group, 11> kFallingGroups;
    static const std::array<Group, 5> kRisingGroups;

private:
    ImageList list_;                          // +0xe20
    std::array<Image*, kPictures> pictures_{};  // +0x1078
    std::vector<SiglusWeather> groups_;       // +0x1478
    std::unique_ptr<TaskValue> mode_;         // +0x1b58
};

}  // namespace nyan::luca

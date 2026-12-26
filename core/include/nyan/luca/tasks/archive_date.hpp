#pragma once

// A date and a time in figures cut from two pictures, over the scene (class task::cArchiveDate, LUNARiA.exe vtable 0x14049ddd8,
// object 0x14177a3f0, code from 0x140354b80): one of the scenario's pictures. The script gives both as texts.

#include <array>
#include <string>
#include <string_view>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class ArchiveDate : public ImageLinkedTask {
public:
    explicit ArchiveDate(Engine& engine);  // 0x14001fe60

    void main() override;                             // 12: 0x140355400
    void draw(DrawStep step) override;                // 18: 0x140355b00
    void listFiles(FileList& files) override;         // 31: 0x140354bc0
    // 38: 0x140354bf0. After the place two texts, which are not kept in a saved state (exe).
    void startFromScript(ScriptVm& script) override;

    static constexpr int kPictures = 32;
    // One row of figures: up to `count` of them, from picture `first` on.
    struct Row {
        int first, count;
        int sheet;  // eleven cells side by side: 0 to 9 and one for every other character
        int x, step;
        float y;
    };
    static const Row kDate, kTime;

private:
    // Waits for the sheet at every figure. The texts are taken byte by byte.
    void lay(const Row& row, std::string_view text);

    ImageList list_;                            // +0xe20
    std::array<Image*, kPictures> pictures_{};  // +0x1078
    std::string date_;                          // +0x1178
    std::string time_;                          // +0x11a0
};

}  // namespace nyan::luca

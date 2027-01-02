#pragma once

// Faults of an old film over the scene: specks, scratches and stripes (class task::cEFFNoise, LUNARiA.exe vtable 0x14049e3a8, object
// 0x14177f5f0, code from 0x140356c30): one of the scenario's pictures. 70 moments of up to 16 pieces of one sheet follow each
// other, each for 1/30 s, again and again.

#include <array>
#include <cstdint>
#include <span>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class EFFNoise : public ImageLinkedTask {
public:
    static constexpr int kSheet = 0x634e;
    // Data: SummerPocketsRB.exe has a task of this name whose TASK command names a place, too, and the game the very same sheet.
    static constexpr int kSheetOfSummerPockets = 0x6429;
    static constexpr int kSheetOfKousai = 0xea67;  // KOUSAI_TOSHI.exe 0x1403bb7a0
    // dimScript: in the script of this number it is half as strong (KOUSAI_TOSHI.exe: 2).
    explicit EFFNoise(Engine& engine, int sheet = kSheet, int dimScript = -1);  // 0x1400200e0

    void main() override;                      // 12: 0x140356ca0
    void draw(DrawStep step) override;         // 18: 0x140355b00
    void listFiles(FileList& files) override;  // 31: 0x140356c80
    // 38 (0x140356c90) is ImageLinkedTask's: the place alone.

    static constexpr int kPictures = 16;
    static constexpr int kMoments = 70;
    // On the screen, and which part of the sheet.
    struct Piece {
        int16_t x, y, u, v, width, height;
    };
    // What is seen after `time` 60ths of a second.
    static std::span<const Piece> moment(float time);

private:
    int sheet_, dimScript_;
    ImageList list_;                            // +0xe20
    std::array<Image*, kPictures> pictures_{};  // +0x1078
};

}  // namespace nyan::luca

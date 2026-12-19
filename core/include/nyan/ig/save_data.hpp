#pragma once

// The save files' own state (save_data.cpp; step 6, the savedata agent's): the state blob, save/savedataNN.dat,
// the load sequence, the quick save and load, the thumbnails (with their renderer side,
// render/src/ig/renderer_saves.cpp). Private notes innocentgrey-trace/save-format.md. The calls the screens make
// are in screens.hpp. Owned by that file; Game holds one (Game::saveData).

#include <array>
#include <cstdint>

#include "nyan/common/bytes.hpp"

namespace nyan::ig {

struct SaveData {
    // The live blob (sh 0x109d3348, sp 0x10474358, se 0x109cb568, sa 0x109cc5e8; .bss, so zero at the start):
    // the writer fills it (serializeState), the date goes into it (stampSaveDate), and the load screen's action
    // and the quick load Read the file into it before the restore runs on it. A Read that gets no bytes (the
    // Seek past the end that a bfSize near 2^32 makes, which the size test lets through because its sum wraps)
    // leaves what it held, and that is what is restored. Empty: all zero (not yet written).
    Bytes liveBlob;

    // Printemps' interpreter bytes that only its blob writer FUN_100176e0 and restore FUN_10017ed0 touch
    // (save-format.md 4.3; no other part has them). The others' blobs have no such bytes.
    // I+0x813 (B+0x317e3; save 10017b1c, restore 100183a2): nothing initialises it (the interpreter is
    // operator new'd without a memset, 1000a047). Guess: 0, a fresh heap block's bytes (save-format.md open
    // question 8); a load gives it the file's byte.
    uint8_t byte813 = 0;
    // The op 62 block's bytes no op writes (op_62.md): I+0x19cc (sh +0x17f8; B+0x326eb), which the
    // interpreter's constructor zeroes (FUN_10018760 100192d5), and I+0x19e0..+0x19e2 (B+0x326fc..+0x326fe) and
    // I+0x19f0 (B+0x32700), which nothing initialises (Guess: 0, as byte813).
    uint8_t panel19cc = 0;
    std::array<uint8_t, 3> panel19e0{};
    uint8_t panel19f0 = 0;
};

}  // namespace nyan::ig

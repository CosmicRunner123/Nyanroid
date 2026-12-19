#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/game_files.hpp"

namespace nyan::ig {

// A script (.s in script.iga) as the interpreter runs it: the archive entry's bytes with every byte
// NOTed by Script.dll's loader (Printemps 0x1001a340, NOT at 0x1001a4fc; Ete 0x10019ee0; Automne
// 0x1001a2f0; Hiver 0x1001d660, NOT at 0x1001d81c). The loader keeps a NUL after the last byte.
Bytes decodeScript(ByteSpan entry);

// Where an instruction's trailing string takes its length from, as each handler reads it. The
// string starts at pc + byte 1 (the header length) in every case.
enum class StringLength : uint8_t {
    None,
    Byte2,  // op 1d
    Byte3,  // ops 00, 02, 0f, 10, 12, 3f, 9c, ae, b4
    Byte7,  // ops 22, 27, 28
    Byte8,  // ops 25, 2d
};

// How a handler leaves the instruction besides falling through to pc + length (+ string).
enum class Flow : uint8_t {
    Next,         // always the next instruction
    Jump,         // always base + u32 at `targetAt` (op 0d)
    JumpIf,       // base + u32 at `targetAt` when its test holds, else the next instruction
    JumpTable,    // base + u32 at 4 + 4 * index (op 60: the hotspot picked on the search screen)
    LoadScript,   // starts another script (op 02), unless an ending replay is running
    Stall,        // returns the same pc: the instruction runs again on every later call
};

struct OpcodeInfo {
    uint8_t op = 0;
    const char* name = "";  // Nyanroid's name for it: the DLLs carry none
    StringLength string = StringLength::None;
    Flow flow = Flow::Next;
    uint8_t targetAt = 0;  // where the u32 jump target is (Jump, JumpIf; a choice item's target too)
    Volume since = Volume::Printemps;  // the first volume whose dispatcher has a case for it
};

// The opcode's handler in `volume`'s dispatcher; nullptr when the dispatcher has no case for it (its
// default shows a "Not Found ScrNo" message box and leaves pc where it is). Dispatchers: Printemps
// 0x1001a5d0 (00..ba), Ete 0x1001a170 (..be), Automne 0x1001a580 (..c1), Hiver 0x1001d8f0 (..c1).
const OpcodeInfo* opcodeInfo(Volume volume, uint8_t op);
// Every opcode any of the four dispatchers handles, in order.
const std::vector<OpcodeInfo>& allOpcodes();

// One instruction: [op][length][fields up to length][string].
struct Instruction {
    size_t offset = 0;
    uint8_t op = 0;
    uint8_t length = 0;  // byte 1
    size_t stringOffset = 0;
    size_t stringLength = 0;
    size_t next = 0;  // where the handler's fall-through goes
    const OpcodeInfo* info = nullptr;
};

// Decodes the instruction at `pc` the way `volume`'s handler steps over it. Hiver as installed:
// its fan patch (the GOG release's d3d9.dll with config.json, "flowers_engine_fixes") replaces op
// 00's handler (Script.dll 0x1001efd0) with one that measures the text: next = pc + byte 1 +
// ((strlen + 4) & ~3) instead of byte 3 (d3d9.dll 0x1001dcca..0x1001dcdb), for lines over 255
// bytes. Throws nyan::Error for an opcode the dispatcher lacks or an instruction running past the end.
Instruction decodeInstruction(Volume volume, ByteSpan script, size_t pc);

// The u32 jump targets an instruction can take (offsets from the start of its script): op 0d,
// 06..0b, 3b, 5f, 64, a choice item (1d), op 60's table.
std::vector<uint32_t> jumpTargets(const Instruction& ins, ByteSpan script);

}  // namespace nyan::ig

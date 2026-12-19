#include "nyan/ig/script.hpp"

#include <array>
#include <cstring>
#include <string>

#include "nyan/common/error.hpp"

namespace nyan::ig {

namespace {

using S = StringLength;
using F = Flow;
constexpr Volume P = Volume::Printemps, E = Volume::Ete, A = Volume::Automne;

// Every case of the four dispatchers, traced in each handler of each Script.dll (the addresses and
// fields are in the private trace notes; the next-pc rules are the handlers' own: pc + byte 1, plus
// the string's length where one follows). The eleven empty cases return pc unchanged.
const std::vector<OpcodeInfo> kOpcodes = {
    {0x00, "Text", S::Byte3},
    {0x01, "EndRoute"},
    {0x02, "LoadScript", S::Byte3, F::LoadScript},
    {0x04, "SetVar"},
    {0x05, "AddVar"},
    {0x06, "JumpIfEqual", S::None, F::JumpIf, 0x0c},
    {0x07, "JumpIfNotEqual", S::None, F::JumpIf, 0x0c},
    {0x08, "JumpIfGreater", S::None, F::JumpIf, 0x0c},
    {0x09, "JumpIfLess", S::None, F::JumpIf, 0x0c},
    {0x0a, "JumpIfGreaterOrEqual", S::None, F::JumpIf, 0x0c},
    {0x0b, "JumpIfLessOrEqual", S::None, F::JumpIf, 0x0c},
    {0x0c, "MessageId"},
    {0x0d, "Jump", S::None, F::Jump, 4},
    {0x0e, "Wait"},
    {0x0f, "EventPicture", S::Byte3},
    {0x10, "Background", S::Byte3},
    {0x11, "ClearSprites"},
    {0x12, "Sprite", S::Byte3},
    {0x13, "SpritePlace"},
    {0x14, "ShowScene"},
    {0x16, "ColourBackground"},
    {0x1b, "Choose"},
    {0x1c, "ChoiceBegin"},
    {0x1d, "ChoiceItem", S::Byte2, F::Next, 4},
    {0x1e, "SetConfigTable"},
    {0x21, "SetEndingFlag"},
    {0x22, "PlayBgm", S::Byte7},
    {0x23, "StopBgm"},
    {0x24, "FadeOutBgm"},
    {0x25, "FadeInBgm", S::Byte8},
    {0x27, "Voice", S::Byte7},
    {0x28, "PlaySe", S::Byte7},
    {0x29, "StopSe"},
    {0x2a, "StopVoice"},
    {0x2c, "FadeOutSe"},
    {0x2d, "FadeInSe", S::Byte8},
    {0x2e, "Empty2e", S::None, F::Stall},
    {0x2f, "Empty2f", S::None, F::Stall},
    {0x33, "PendingPair"},
    {0x34, "Empty34", S::None, F::Stall},
    {0x35, "SaveIconFlash"},
    {0x36, "SetSystemByte"},
    {0x3a, "CreditsSkipRule"},
    {0x3b, "JumpIfEndingFlag", S::None, F::JumpIf, 4},
    {0x3f, "BacklogText", S::Byte3},
    {0x40, "WindowVisible"},
    {0x48, "RemoveSprite"},
    {0x4a, "Empty4a", S::None, F::Stall},
    {0x4b, "Empty4b", S::None, F::Stall},
    {0x4c, "NewPage"},
    {0x4d, "PageWindowFade"},
    {0x50, "Shake"},
    {0x51, "StopShake"},
    {0x54, "ClickWait"},
    {0x57, "SaveConfig"},
    {0x59, "Byte59"},
    {0x5a, "Halt"},
    {0x5b, "MapFlag"},
    {0x5d, "Search"},
    {0x5e, "SearchReset"},
    {0x5f, "JumpIfSearchFlag", S::None, F::JumpIf, 4},
    {0x60, "SearchJump", S::None, F::JumpTable},
    {0x61, "SetSearchFlag"},
    {0x62, "Op62Panel"},
    {0x63, "Op63Wait"},
    {0x64, "JumpIfResult", S::None, F::JumpIf, 4},
    {0x66, "NoteAdd"},
    {0x67, "NotePortrait"},
    {0x68, "NoteGender"},
    {0x69, "NoteJob"},
    {0x6a, "NoteRelation"},
    {0x6b, "NoteVariant"},
    {0x6e, "ProofAdd"},
    {0x72, "TweenFrom"},
    {0x73, "TweenTo"},
    {0x74, "TweenStart"},
    {0x75, "TweenFinish"},
    {0x76, "Empty76", S::None, F::Stall},
    {0x77, "Empty77", S::None, F::Stall},
    {0x78, "CorrelationChart"},
    {0x79, "RelationshipChart"},
    {0x7b, "ProofCell"},
    {0x7c, "ProofAcquisition"},
    {0x7d, "ProofCategory"},
    {0x81, "PanCg"},
    {0x83, "Flash"},
    {0x84, "WaitSe"},
    {0x8b, "SearchResume"},
    {0x9c, "SpriteCg", S::Byte3},
    {0xa8, "Emptya8", S::None, F::Stall},
    {0xa9, "Emptya9", S::None, F::Stall},
    {0xaa, "Emptyaa", S::None, F::Stall},
    {0xac, "Emptyac", S::None, F::Stall},
    {0xae, "ShowCg", S::Byte3},
    {0xaf, "HideCg"},
    {0xb0, "AnimationClear"},
    {0xb1, "Animation"},
    {0xb2, "Movie"},
    {0xb3, "Credits"},
    {0xb4, "ExtraSprite", S::Byte3},
    {0xb5, "Nop"},
    {0xb6, "TextMode"},
    {0xb7, "Byteb7"},
    {0xb8, "Byteb8"},
    {0xb9, "Diary"},
    {0xba, "EndFastForward"},
    {0xbb, "BgmVolumeDown", S::None, F::Next, 0, E},
    {0xbc, "BgmVolumeUp", S::None, F::Next, 0, E},
    {0xbd, "SeVolumeDown", S::None, F::Next, 0, E},
    {0xbe, "SeVolumeUp", S::None, F::Next, 0, E},
    {0xbf, "TweenStartList", S::None, F::Next, 0, A},
    {0xc0, "TweenFinishList", S::None, F::Next, 0, A},
    {0xc1, "EffectFlag", S::None, F::Next, 0, A},
};

const std::array<const OpcodeInfo*, 256>& byOpcode() {
    static const std::array<const OpcodeInfo*, 256> table = [] {
        std::array<const OpcodeInfo*, 256> t{};
        for (const auto& o : kOpcodes) t[o.op] = &o;
        return t;
    }();
    return table;
}

std::string hex2(unsigned v) {
    char b[8];
    std::snprintf(b, sizeof b, "%02x", v & 0xff);
    return b;
}

}  // namespace

Bytes decodeScript(ByteSpan entry) {
    Bytes out(entry.begin(), entry.end());
    for (auto& b : out) b = static_cast<uint8_t>(~b);
    return out;
}

const OpcodeInfo* opcodeInfo(Volume volume, uint8_t op) {
    const OpcodeInfo* info = byOpcode()[op];
    if (!info || static_cast<int>(volume) < static_cast<int>(info->since)) return nullptr;
    return info;
}

const std::vector<OpcodeInfo>& allOpcodes() { return kOpcodes; }

Instruction decodeInstruction(Volume volume, ByteSpan script, size_t pc) {
    // Each error names its class (fault.hpp; Game::dispatch records it as the error and state 6). `script` is the
    // loaded file without the loader's NUL, so "past the end" is past the bytes the file holds.
    // B: the instruction's bytes lie past the loader's buffer, in the heap (another block, free space, an unmapped
    // page): the PC reads them and may run on or fault.
    if (pc >= script.size()) fail("script: pc " + std::to_string(pc) + " is past the end (B: heap contents)");
    Instruction ins;
    ins.offset = pc;
    ins.op = script[pc];
    ins.info = opcodeInfo(volume, ins.op);
    // D: the dispatcher's default case (above its bound, sh 0x1001d919 `CMP EAX,0xc1; JA`, or a table entry with no
    // case): its message box (sh 0x1001e215; sp, se, sa the same) and the same pc back, so the box comes back on every
    // later step. Game::dispatch opens the box (Game::messageBox) before it decodes; this error is for the other
    // readers of a script (the listings).
    if (!ins.info) {
        fail("script: opcode " + hex2(ins.op) + " at " + std::to_string(pc) + " has no handler in " +
             volumeName(volume) + " (D: the dispatcher's message box)");
    }
    if (script.size() - pc < 4)
        fail("script: instruction at " + std::to_string(pc) + " runs past the end (B: heap contents)");
    ins.length = script[pc + 1];
    if (ins.info->flow == Flow::Stall) {
        // The handler leaves pc where it is; the listing steps over the header.
        ins.stringOffset = pc + ins.length;
        ins.next = pc + ins.length;
        return ins;
    }
    auto byteAt = [&](size_t k) -> size_t {
        if (script.size() - pc <= k)
            fail("script: instruction at " + std::to_string(pc) + " runs past the end (B: heap contents)");
        return script[pc + k];
    };
    ins.stringOffset = pc + ins.length;
    switch (ins.info->string) {
    case StringLength::None: break;
    case StringLength::Byte2: ins.stringLength = byteAt(2); break;
    case StringLength::Byte3: ins.stringLength = byteAt(3); break;
    case StringLength::Byte7: ins.stringLength = byteAt(7); break;
    case StringLength::Byte8: ins.stringLength = byteAt(8); break;
    }
    if (volume == Volume::Hiver && ins.op == 0x00) {
        // The fan patch's TextCommand (d3d9.dll 0x1001d900): the text's own length, NUL-padded to 4.
        size_t n = 0;
        while (ins.stringOffset + n < script.size() && script[ins.stringOffset + n] != 0) ++n;
        ins.stringLength = (n + 4) & ~size_t{3};
    }
    ins.next = pc + ins.length + ins.stringLength;
    if (ins.next > script.size()) {
        fail("script: instruction " + hex2(ins.op) + " at " + std::to_string(pc) +
             " runs past the end (B: heap contents)");
    }
    // C: Nyanroid's check. The PC steps by the length byte whatever it is (0 with no text runs the instruction
    // again) and runs on; no installed script has one.
    if (ins.length < 4) {
        fail("script: instruction " + hex2(ins.op) + " at " + std::to_string(pc) + " has a length byte under 4 "
             "(C: Nyanroid's check)");
    }
    return ins;
}

std::vector<uint32_t> jumpTargets(const Instruction& ins, ByteSpan script) {
    std::vector<uint32_t> out;
    auto u32At = [&](size_t at) -> std::optional<uint32_t> {
        if (at + 4 > script.size() || at + 4 > ins.offset + ins.length + ins.stringLength) return std::nullopt;
        return readLE32(&script[at]);
    };
    if (ins.info->flow == Flow::Jump || ins.info->flow == Flow::JumpIf || ins.op == 0x1d) {
        if (auto t = u32At(ins.offset + ins.info->targetAt)) out.push_back(*t);
    } else if (ins.info->flow == Flow::JumpTable) {
        // The handler copies 0x15 dwords (sh 0x10023112): the header and 20 targets.
        for (size_t i = 0; i < 20; ++i) {
            if (auto t = u32At(ins.offset + 4 + 4 * i)) out.push_back(*t);
        }
    }
    return out;
}

}  // namespace nyan::ig

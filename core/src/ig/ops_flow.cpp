// The flow part: variables, jumps, script loading, the end of a route, the timed wait, the persistent
// flags in the config block, and the opcodes that only store a byte. Traced in all four Script.dlls
// (private notes innocentgrey-trace/op_XX.md, vm.md); addresses are Hiver's unless a game is named.

#include <cstddef>
#include <limits>

#include "nyan/ig/interp_bytes.hpp"
#include "nyan/ig/game.hpp"

namespace nyan::ig {

namespace {

using states::Run;

// Ops 06..0b (Hiver FUN_1001e520 06, e580 07, e640 08, e5e0 09, e6a0 0a, e700 0b; the same 0x54-byte
// handler in all four games, Jcc at handler + 0x3a): var[u32 at +4] (no bound) against the s32 at +8,
// a signed compare; on success base + the u32 at +0xc, else pc + byte 1. State 2 on both paths.
template <typename Test>
OpHandler jumpIf(Test test) {
    return [test](Game& g, const Instruction& ins) -> uint32_t {
        const int32_t v = g.readVar(g.u32(ins, 4));
        g.setState(Run);
        return test(v, g.s32(ins, 8)) ? g.u32(ins, 0xc) : Game::next(ins);
    };
}

// The ending-flag table in the config block: Hiver 0x1007b104 (+0x14c), the older games +0x14b
// (Printemps 0x1006fea3, Ete 0x10073f03, Automne 0x10074f83).
size_t endingFlags(const Game& g) { return g.configOffset(0x14c, 0x14b); }

// flag[(s8) index]: ops 21 and 3b sign-extend byte 2 (MOVSX, Hiver 0x10021756, 0x10021843) and add it to
// the table with no bound, so -1..-128 reach the bytes before the table (still inside the block: no fault). The
// flag's config offset (read with configByte, stored with setConfigByte).
size_t endingFlag(const Game& g, int8_t index) {
    return static_cast<size_t>(static_cast<std::ptrdiff_t>(endingFlags(g)) + index);
}

// The black fade layer of op 01's replay path. FUN_1000bd30 (Hiver; Ete FUN_1000b6c0 on S+0x3c8 / +0x3cc,
// Automne FUN_1000b890): when the layer S+0x410 exists it is destroyed and S+0x410 = 0 (0x1000bd36..0x1000bd4c);
// the alpha S+0x414 = 0 on both paths (0x1000bd59 with a layer, 0x1000bd64 without; Ete 1000b6e9 / 1000b6f4,
// Automne 1000b8b9 / 1000b8c4). Then (Hiver 0x1001f86f..0x1001f8cc, Ete 0x1001c013.., Automne
// 0x1001c47f..0x1001c4eb) a 1280 x 720 layer (L"D3D9Layer" in buffering mode 3, the default class in 1..2) is
// stored at S+0x410 and filled opaque black: FillRectLayer(layer, NULL, 0xff000000).
void blackFadeLayer(Game& g) {
    g.clearFadeLayer();  // the old layer gone (if any; a script's number there: wildFadeLayerUse) and the alpha 0
    g.fadeLayer.present = true;
    g.fadeLayer.width = 0x500;
    g.fadeLayer.height = 0x2d0;
    g.fadeLayer.fill = 0xff000000u;
}

}  // namespace

void registerFlow(Registry& r, Volume v) {
    // 01 EndRoute (Hiver FUN_1001f7d0, Automne FUN_1001c3f0, Ete FUN_1001bf80, Printemps FUN_1001c3b0):
    // next = pc + byte 1 on every path; the new state does not run the interpreter.
    r.op(0x01, [v](Game& g, const Instruction& ins) -> uint32_t {
        Interpreter& in = g.interp();
        // Hiver only: skip and auto off first (0x1001f7e8 / 0x1001f7ee), on both paths.
        if (v == Volume::Hiver) in.skip = in.autoMode = 0;
        if (in.replay == 0) {
            // Normal play (Hiver 0x1001f8f6..0x1001f94f). The second boot sequence's byte: config + 0xd2
            // (Hiver 0x1007b08a, Ete 0x10073e8a, Automne 0x10074f0a; set by op 57); Printemps tests ending
            // flag 1, config + 0x14c (0x1006fea4, 0x1001c42e; set by op 21).
            const size_t boot = v == Volume::Printemps ? 0x14c : 0xd2;
            if (g.configByte(boot) != 0) {
                g.logosAfterEnding = 1;  // S+0x18ca (Printemps +0x1876, Ete +0x1882), 0x1001f905
                g.setTransitionType(0);
                g.beginTransition(3000);  // 0xbb8, 0x1001f917
                g.setState(states::Logos);
            } else {
                g.setTransitionType(0);
                g.beginTransition(3000);  // 0x1001f93d
                g.setState(states::Title);
            }
            return Game::next(ins);
        }
        // The ending replay from the extras' ending view (I+0x1b0 != 0; set to 1 only by the view code:
        // Ete 0x10032cb3 / 0x10032da8, Automne 0x100331c3 / 0x100332b8, Hiver 0x10037856 / 0x10037fb3 /
        // 0x100380dd; Printemps never sets it, so its path is dead).
        g.setTransitionType(0);   // Hiver 0x1001f802 (Ete 0x1001bfa7, Automne 0x1001c417, Printemps 0x1001c3d0)
        g.beginTransition(1000);  // 0x3e8, Hiver 0x1001f80d
        const uint8_t view = stateFor(v, StateKind::EndingView);  // 0x23
        if (v == Volume::Hiver) {
            g.sound.releaseBgm(g);  // the BGM object only (0x1001f813..0x1001f83f)
            if (static_cast<int8_t>(in.replay) >= 2) {  // signed `CMP 2; JL`, 0x1001f845 / 0x1001f84d
                // No Hiver code stores 2 or more to I+0x1b0, so this path is dead; kept as the code has it.
                g.resetInterpreter();  // FUN_1001d470 (0x1001f851)
                g.setState(view);      // 0x1001f85f
                return Game::next(ins);
            }
            // No reset on this path: I+0x1b0 stays 1 for the ending view.
            blackFadeLayer(g);  // 0x1001f86a..0x1001f8cc
            g.viewFlag2 = 1;    // S+0x423b2 (0x1001f8dc)
            g.viewFlag1 = 1;    // S+0x423b1 (0x1001f8e2)
            g.setState(view);   // 0x1001f8e8
            return Game::next(ins);
        }
        // Printemps, Ete, Automne: the interpreter reset first (Printemps FUN_10019db0 0x1001c3e4, Ete
        // FUN_10019d60 0x1001bfbd, Automne FUN_1001a160 0x1001c42d), then the BGM object released (Printemps
        // 0x1001c3e9..0x1001c412, Ete 0x1001bfc2.., Automne 0x1001c432..0x1001c45b).
        g.resetInterpreter();
        g.sound.releaseBgm(g);
        if (v == Volume::Printemps) {
            g.setState(0x2a);  // 0x1001c425: a state with no case in Printemps
            return Game::next(ins);
        }
        // Ete 0x1001bff5, Automne 0x1001c465: `CMP [I+0x1b0], 2; JNZ`. The reset has just stored 0 there, so
        // the black-layer path always runs; kept as the code has it.
        if (in.replay == 2) {
            g.setState(view);  // Automne 0x1001c478
            return Game::next(ins);
        }
        blackFadeLayer(g);  // Ete FUN_1000b6c0, layer S+0x3c8 (0x1001c075); Automne FUN_1000b890, S+0x410 (0x1001c4e5)
        g.viewFlag2 = 1;    // Ete S+0x4236a (0x1001c08b), Automne S+0x423b2 (0x1001c4fb)
        g.viewFlag1 = 1;    // Ete S+0x42369 (0x1001c091), Automne S+0x423b1 (0x1001c501)
        g.setState(view);   // Ete 0x1001c097, Automne 0x1001c507
        return Game::next(ins);
    });

    // 02 LoadScript (Hiver FUN_1001e760, Automne FUN_1001b3e0, Ete FUN_1001af70, Printemps FUN_1001b370; the
    // same body in all four). The n = byte 3 name bytes are copied into a zeroed 0x104-byte buffer and the
    // loader takes strlen of it (Hiver 0x1001e7b8..0x1001e7dc, 0x1001d6e1): textOf, the bytes up to the first
    // NUL (n <= 255 < 0x104, so the memset's zeros always end it). The loader's memcpy of that strlen into the
    // 0x80-byte script name G+0x31eac (sp G+0x323d8, se G+0x31e64) has no bound: a name of 0x80 bytes or more
    // runs on into the extra name right after it (n <= 255 stops short of the variables), and the PC runs on.
    // Modelled exactly by Game::loadScript's store (storeName); the name the loader opens is the whole n bytes.
    // In an ending replay
    // (I+0x1b0 != 0, tested in all four: Hiver 0x1001e7a9, Printemps 0x1001b3b9) the load is skipped and
    // next = pc + byte 1 + n. State 2 on both paths (0x1001e7f0).
    r.op(0x02, [](Game& g, const Instruction& ins) -> uint32_t {
        g.setState(Run);
        if (g.interp().replay != 0) return Game::next(ins);
        g.loadScript(g.textOf(ins));
        return 0;  // the loader's return: the new buffer's start
    });

    // 04 SetVar (inline, Hiver 1001d98b): var[u16 at +2] = dword at +4.
    r.op(0x04, [](Game& g, const Instruction& ins) -> uint32_t {
        g.writeVar(g.u16(ins, 2), g.s32(ins, 4));
        g.setState(Run);
        return Game::next(ins);
    });
    // 05 AddVar (Hiver FUN_1001e4e0): var[u16 at +2] += dword at +4, a 32-bit wrap-around add (0x1001e505).
    r.op(0x05, [](Game& g, const Instruction& ins) -> uint32_t {
        // A read, then a store to the same dword (ADD [mem], reg): one place, so the fault (if any) is the read's.
        const uint16_t index = g.u16(ins, 2);
        g.writeVar(index, static_cast<int32_t>(static_cast<uint32_t>(g.readVar(index)) + g.u32(ins, 4)));
        g.setState(Run);
        return Game::next(ins);
    });
    r.op(0x06, jumpIf([](int32_t a, int32_t b) { return a == b; }));  // JNZ skips
    r.op(0x07, jumpIf([](int32_t a, int32_t b) { return a != b; }));  // JZ
    r.op(0x08, jumpIf([](int32_t a, int32_t b) { return a > b; }));   // JLE
    r.op(0x09, jumpIf([](int32_t a, int32_t b) { return a < b; }));   // JGE
    r.op(0x0a, jumpIf([](int32_t a, int32_t b) { return a >= b; }));  // JL
    r.op(0x0b, jumpIf([](int32_t a, int32_t b) { return a <= b; }));  // JG

    // 0d Jump (inline, Hiver 1001d95e): base + u32 at +4 (byte 1 unused).
    r.op(0x0d, [](Game& g, const Instruction& ins) -> uint32_t {
        g.setState(Run);
        return g.u32(ins, 4);
    });

    // 0e Wait (Hiver FUN_10021550, Automne FUN_1001e170, Ete FUN_1001dab0, Printemps FUN_1001dc90): the
    // duration in ms goes to I+0x21fc (0x1002156b) first; under fast-forward (I+0x2130) state 2 and no
    // wait (0x10021584), else sub-state 0 (0x10021592) and state 5 (0x10021599).
    r.op(0x0e, [](Game& g, const Instruction& ins) -> uint32_t {
        Interpreter& in = g.interp();
        in.waitDuration = g.u32(ins, 4);
        if (in.fastForward) {
            g.setState(Run);
        } else {
            in.waitSub = 0;
            g.setState(states::Wait);
        }
        return Game::next(ins);
    });
    // State 5 (Hiver FUN_10026cf0, Automne FUN_10022a70, Ete FUN_100222e0, Printemps FUN_10021fc0; the same
    // code in all four), on the signed sub-state byte I+0x223d:
    // 0: start = timeGetTime (0x10026da7), sub-state 1.
    // 1: the wait goes on while ((now - start) * 0xff) / duration < 0xff (unsigned subtract, IMUL, CDQ,
    //    IDIV, signed JGE: 0x10026d34..0x10026d4c), no left click (0x10b2b53c), no Ctrl (0x10b2b540), the
    //    latched wheel >= 0 (JL, 0x10026d64) and the skip test FUN_1001e4a0 is 0; otherwise the input is
    //    cleared (bits 4/1/0, raw word, raw wheel, latched wheel: 0x10026d71..0x10026d8f) and sub-state 2.
    // 2: sub-state 0 and state 2 (0x10026d17..0x10026d23). Any other value: nothing.
    // The IDIV of sub-state 1: Hiver 0x10026d41, Automne 0x10022ac1, Ete 0x10022331, Printemps 0x10022011.
    const char* idiv = v == Volume::Hiver     ? "sh 0x10026d41"
                       : v == Volume::Automne ? "sa 0x10022ac1"
                       : v == Volume::Ete     ? "se 0x10022331"
                                              : "sp 0x10022011";
    r.state(states::Wait, [idiv](Game& g) {
        Interpreter& in = g.interp();
        if (in.waitSub == 0) {
            in.waitStart = g.now();
            in.waitSub = 1;
        } else if (in.waitSub == 1) {
            const int32_t duration = static_cast<int32_t>(in.waitDuration);
            // (A zero duration faults whatever the start holds: the start is read for the others.)
            const uint32_t start = duration == 0 ? 0u : stampTime(g, in.waitStart, "state 5's wait (I+0x22a0)");
            const int32_t scaled = static_cast<int32_t>((g.now() - start) * 0xffu);
            if (duration == 0 || (duration == -1 && scaled == std::numeric_limits<int32_t>::min())) {
                // A: IDIV by 0, or INT_MIN / -1, raises #DE (no guard in any of the four DLLs), and nothing
                // catches it on Himorogi's frame thread: the process ends. Not in the data: op 0e's durations
                // are 1..23974 ms.
                g.crash("op 0e's wait divides " + std::to_string(scaled) + " by " + std::to_string(duration) +
                        ": the IDIV at " + idiv + " is a divide fault (#DE): the game ends");
            }
            const bool running = scaled / duration < 0xff && !g.input().left && !g.input().ctrl &&
                                 g.input().wheel >= 0 && !g.skipping();
            if (running) return;
            g.clearInput();
            in.waitSub = 2;
        } else if (in.waitSub == 2) {
            in.waitSub = 0;
            g.setState(Run);
        }
    });

    // 1e SetConfigTable (Hiver FUN_10021700): table[b2 * 30 + b3] = 1 at config + 0xd4 (older + 0xd3), both
    // bytes unsigned, no bound (0x10021725). Nothing in the four DLLs reads the table: it only reaches
    // config.dat with the block.
    r.op(0x1e, [](Game& g, const Instruction& ins) -> uint32_t {
        g.setConfigByte(g.configOffset(0xd4, 0xd3) + size_t{g.u8(ins, 2)} * 30 + g.u8(ins, 3), 1);
        g.setState(Run);
        return Game::next(ins);
    });

    // 21 SetEndingFlag (Hiver FUN_10021740, Automne FUN_1001e350, Ete FUN_1001dc90, Printemps FUN_1001de70):
    // flag[(s8)b2] = 1 (0x1002175b), config + 0 = (GetWindowMode() == 1) (0x10021762, `CMP EAX,1; SETZ`) and
    // save/config.dat written whole (0x1002176e..0x1002179e): the core's writeConfig; state 2 (0x100217ac).
    r.op(0x21, [](Game& g, const Instruction& ins) -> uint32_t {
        g.setConfigByte(endingFlag(g, g.s8(ins, 2)), 1);
        g.writeConfig();
        g.setState(Run);
        return Game::next(ins);
    });

    // 36 SetSystemByte (inline, Hiver 1001dd5a): the last 0x2c bytes of the config block, table[b2] = b3
    // (b2 unsigned, no bound: 0x2c and above write past the block). No file write of its own. Past the block
    // (b2 0x2c..0xff: Hiver 0x1008ba8c..0x1008bb5f, sa 0x1008590c.., se 0x1008488c.., sp 0x1008082c..) lie the
    // quit dialog's previous and chosen bytes, then bytes nothing in the DLL references: the PC writes them and
    // runs on, and so does setConfigByte (globals.hpp writeDataByte: QuitDialog's fields, the rest kept).
    r.op(0x36, [](Game& g, const Instruction& ins) -> uint32_t {
        g.setConfigByte(Game::kConfigSize - 0x2c + g.u8(ins, 2), g.u8(ins, 3));
        g.setState(Run);
        return Game::next(ins);
    });

    // 3a CreditsSkipRule: Automne (1001addd) and Hiver (1001e163) store b2 at I+0x4f8, read only by the
    // second credits state (Automne 0x29 FUN_10014770, Hiver 0x2a FUN_10017570). Printemps and Ete only
    // copy the dword to an unread global.
    r.op(0x3a, [v](Game& g, const Instruction& ins) -> uint32_t {
        if (v == Volume::Automne || v == Volume::Hiver) g.interp().creditsEnding = g.u8(ins, 2);
        g.setState(Run);
        return Game::next(ins);
    });

    // 3b JumpIfEndingFlag (Hiver FUN_10021830): flag[(s8)b2] == 1 exactly (0x1002184c) jumps to base + u32
    // at +4, else pc + byte 1; state 2 on both paths.
    r.op(0x3b, [](Game& g, const Instruction& ins) -> uint32_t {
        const bool set = g.configByte(endingFlag(g, g.s8(ins, 2))) == 1;
        g.setState(Run);
        return set ? g.u32(ins, 4) : Game::next(ins);
    });

    // 57 SaveConfig (Hiver FUN_100217c0, Automne FUN_1001e3d0, Ete FUN_1001dd10, Printemps FUN_1001def0).
    r.op(0x57, [v](Game& g, const Instruction& ins) -> uint32_t {
        g.setState(Run);
        // Hiver's case block skips the whole instruction in an ending replay (0x1001de6d, into op b5's tail).
        if (v == Volume::Hiver && g.interp().replay != 0) return Game::next(ins);
        const size_t flags = endingFlags(g);
        if (v == Volume::Ete) {
            bool all = true;  // flags 1..5 all non-zero (0x1001dd23..0x1001dd4e)
            for (int i = 1; i <= 5; ++i) all = all && g.configByte(flags + i) != 0;
            if (all) g.setConfigByte(0xd2, 1);  // 1001dd50
        } else if (v == Volume::Automne) {
            if (g.configByte(flags + 1) != 0) g.setConfigByte(0xd2, 1);  // 1001e3ec
        } else if (v == Volume::Hiver) {
            g.setConfigByte(0xd2, g.u8(ins, 2));  // 100217d3
        }
        g.writeConfig();  // config + 0 = (GetWindowMode() == 1) (0x100217d9) and save/config.dat
        return Game::next(ins);
    });

    // 59 / b7 / b8: byte 3 into an interpreter byte that nothing reads except the save writer (59: I+0x1e7,
    // 1001e193; b7: I+0x63e, 1001e133, saved only by Printemps; b8: I+0x1e6, 1001dda7, also snapshotted).
    r.op(0x59, [](Game& g, const Instruction& ins) -> uint32_t {
        g.interp().byte59 = g.u8(ins, 3);
        g.setState(Run);
        return Game::next(ins);
    });
    r.op(0xb7, [](Game& g, const Instruction& ins) -> uint32_t {
        g.interp().byteB7 = g.u8(ins, 3);
        g.setState(Run);
        return Game::next(ins);
    });
    r.op(0xb8, [](Game& g, const Instruction& ins) -> uint32_t {
        g.interp().byteB8 = g.u8(ins, 3);
        g.setState(Run);
        return Game::next(ins);
    });

    // 5a Halt (inline, Hiver 1001db7f): state 6 (1001db95). State 6 has no case in any of the four state
    // switches (entry 6 = the default block): nothing runs until a load or the title. (D: the DLL's own halt;
    // Nyanroid's B and C stops borrow the state.)
    r.op(0x5a, [](Game& g, const Instruction& ins) -> uint32_t {
        g.setState(states::Halt);
        return Game::next(ins);
    });
    r.state(states::Halt, [](Game&) {});

    // b5 Nop (inline, Hiver 1001db1c).
    r.op(0xb5, [](Game& g, const Instruction& ins) -> uint32_t {
        g.setState(Run);
        return Game::next(ins);
    });

    // ba EndFastForward (inline, Hiver 1001de96): clears the fast-forward flag I+0x2130 (1001deac), so the
    // step function's loop ends after it.
    r.op(0xba, [](Game& g, const Instruction& ins) -> uint32_t {
        g.interp().fastForward = false;
        g.setState(Run);
        return Game::next(ins);
    });

    // c1 EffectFlag (Automne FUN_1001e110, Hiver FUN_100214f0; Printemps' and Ete's dispatchers stop at
    // 0xba / 0xbe): S+0x404 = b3, or 0 under fast-forward (0x10021506..0x10021531). Nothing in either DLL
    // reads S+0x404.
    if (v == Volume::Automne || v == Volume::Hiver) {
        r.op(0xc1, [](Game& g, const Instruction& ins) -> uint32_t {
            g.effectFlag = g.interp().fastForward ? 0 : g.u8(ins, 3);
            g.setState(Run);
            return Game::next(ins);
        });
    }

    // The eleven empty cases (2e 2f 34 4a 4b 76 77 a8 a9 aa ac): the dispatcher jumps straight to its
    // exit (Hiver 0x1001e21b, Automne 0x1001ae95, Ete 0x1001aa39, Printemps 0x1001ae50) with pc unchanged,
    // so the instruction runs again on every later call (under fast-forward, without end). No shipped
    // script uses them.
    for (uint8_t op : {0x2e, 0x2f, 0x34, 0x4a, 0x4b, 0x76, 0x77, 0xa8, 0xa9, 0xaa, 0xac}) {
        r.op(op, [](Game&, const Instruction& ins) -> uint32_t { return static_cast<uint32_t>(ins.offset); });
    }
}

}  // namespace nyan::ig

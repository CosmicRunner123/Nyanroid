#pragma once

// The interpreter object I as the DLL's bytes (Hiver I = DAT_10b2b4f4, a `new` of 0x28a8 bytes with no memset, sh
// 0x1000a81d / 0x10051419; Automne 0x28a0, Ete 0x2880, Printemps 0x2a00). Nyanroid keeps I's fields apart, as
// members of Interpreter and the parts' states; this view maps every offset 0 .. size onto them, so that a store or a
// read that lands on a field by an overrun (op 1d's length byte, op 48's slot stores, op 9c's layer slot, the menu's
// arrays past four options, the restore's voice copy, the ruby arrays past their end, a sound name past its buffer, op
// b9's diary past its counter, an option text read before the first slot) changes or reads exactly the member the PC's
// byte is part of.
//
// Every byte of I is one of these (interp_bytes.cpp's tables, per game, read in the four DLLs: the constructor store
// by store (sh FUN_1001b840, sa FUN_10018630, se FUN_10018240, sp FUN_10018760), the resets (sh FUN_1001d470 /
// FUN_1001cf00, sa FUN_1001a160, se FUN_10019d60, sp FUN_10019db0) and every instruction naming the offset):
//   a member Nyanroid keeps     its little-endian bytes at the DLL's width (exact both ways);
//   a late member               a member only code after the constructor and the reset stores (Late<T>, or the
//                               part's own flag): the heap's bytes (B) until its first store, exact after;
//   a constant                  the constructor's (or the reset's) bytes no other code stores: exact; a store keeps
//                               the byte (Interpreter::bytes), which its readers then take through the view (the
//                               LOGFONTs: interpLogFont; the bar's records: ops_text.cpp barDword); the reset's own
//                               constants read its zero again after it;
//   a heap byte                 no code stores it: B until an overrun stores one, exact after (Interpreter::bytes);
//   a freed pointer             the gap's dwords every reset frees unless zero: zero (exact); a non-zero store B;
//   a timeGetTime value         (Stamp, late.hpp) the constructor's or the reset's zero: exact; the code's stamp: B
//                               to read (the PC's clock), exact for its own readers (stampTime); an overrun's bytes
//                               kept, exact, and B for a reader that subtracts them from timeGetTime;
//   the current line            I+0x524's 0x100 bytes once op 00, op 3f, a restore or a snapshot filled them
//                               (TextState::lineKnown), exact, its bytes past the NUL kept (lineTail); B before;
//   a heap pointer              B (an address the binaries do not settle), but where it is null (exact 0), and a
//                               store the next use makes exact (named in the table);
//   the face names              the constructor's wsprintfW of the DLL's own string (no arguments): its WCHARs and
//                               NUL, exact; B where the format holds a directive that takes an argument (the
//                               caller's stack), or the output reaches 1024 WCHARs (user32's limit); a store kept, read
//                               by interpLogFont when a layer is next made with that LOGFONT;
//   another view's run          the option window (optionWindowByte), the menu's fields (choiceMenuByte), the sound
//                               names, the map flags, the layer run (a layer's pointer: 0 or B), the ruby slot
//                               arrays (TextState::rubyWords: a number exact, a ruby layer's pointer B), the notebook's
//                               data (NotebookState), ops 5f / 61 / 64's reach over the search and op 62..64 fields
//                               (ops_misc.cpp searchReachByte: a live layer pointer's byte, and a byte only op 61
//                               stores before its first store, B).
// Past the block: B (the heap's memory after it). Every byte of each block lies in the map (testStop3_port checks the
// four games offset by offset), so the view's "outside the map" C is unreachable.
// Nyanroid's own stops left (C): none. The five mode bytes (I+0x27b8..0x27bc: opened in game, skip, auto and
// Hiver's stashes) are bytes in Nyanroid too, each reader making the DLL's test at its site (game.hpp Interpreter),
// so any value stored there is exact.
// No read is C. (Members Nyanroid starts at 0 by Guess where the PC holds the heap's bytes, and which the parts' own
// code reads as such, the view reads the same: the notebook's data, Printemps' I+0x813 and op 62 block bytes, the
// search fields the older games' resets do not store; state_misc.hpp, save_data.hpp.)
//
// The API other parts use (the ruby dwords from I+0x1b0 and a sound name's overrun are reads and stores through it):
//   interpByte(g, off)           the PC's byte, or why it is not known (class B or C) — never throws;
//   interpStoreStop(g, off, v)   "" when a store of v there is modelled exactly, else the message (with its class);
//   setInterpByte(g, off, v)     the store (call interpStoreStop first: a stop throws, the error and state 6);
//   readInterpByte / storeInterpBytes   the same, throwing the class's error at the first byte that stops.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "nyan/ig/font.hpp"
#include "nyan/ig/game_files.hpp"
#include "nyan/ig/late.hpp"

namespace nyan::ig {

class Game;

// How a store reaches I (the pc dword's case: an opcode's store into it is overwritten by the step loop's store of the
// opcode's return, sh 0x1001d8ac / 0x1001d8d9, so it leaves no trace; any other store into it is read by the step).
enum class InterpStore : uint8_t { Plain, ByOpcode };

struct InterpByte {
    bool known = false;  // `value` is the PC's byte
    uint8_t value = 0;
    bool read = false;   // code reads this byte after the constructor (a heap address stored over it reaches a read)
    bool stored = false; // code after the constructor stores it, though nothing reads it (a heap address stored over
                         // it is changed by that store)
    std::string name;    // what lies there
    char cls = 'B';      // when !known: 'B' or 'C'
    std::string why;     // when !known: the message, with its class
};

// The interpreter's size (its `new`): sp 0x2a00, se 0x2880, sa 0x28a0, sh 0x28a8.
uint32_t interpSize(Volume volume);
// The button bar's records, which the constructor SetRects and the bar's draws and hit tests read (ops_text.cpp
// reads them through this view): `count` records of 16 bytes each from `cells` (source x, y, w, h), `dest` (left,
// top, 0, 0) and `hit` (left, top, right, bottom). Hiver I+0x2328 / 0x23f8 / 0x24c8 (13), Automne 0x2324.. (13), Ete
// 0x2304.. (13), Printemps 0x24b4 / 0x2574 / 0x2634 (12).
struct InterpBar {
    uint32_t cells = 0, dest = 0, hit = 0;
    int count = 0;
};
InterpBar interpBar(Volume volume);
// I + off as the PC holds it (off past the block: B).
InterpByte interpByte(Game& game, uint32_t off);
// "" when a store of `value` at I + off is modelled exactly; else the message (with its class: B, or C where
// Nyanroid keeps the field in a form the byte cannot reach).
std::string interpStoreStop(Game& game, uint32_t off, uint8_t value, InterpStore how = InterpStore::Plain);
// The store (interpStoreStop first; a stop is thrown: the error and state 6).
void setInterpByte(Game& game, uint32_t off, uint8_t value, InterpStore how = InterpStore::Plain);
// The byte, or the error and state 6 with its class (`what` names the read); a little-endian dword of them.
uint8_t readInterpByte(Game& game, uint32_t off, const std::string& what);
uint32_t readInterpDword(Game& game, uint32_t off, const std::string& what);
// One store of `bytes` at I + off (one MOV or a copy): every byte checked first, then all stored; the first stop is
// thrown (`what` names the store) and nothing is stored.
void storeInterpBytes(Game& game, uint32_t off, const std::vector<uint8_t>& bytes, const std::string& what,
                      InterpStore how = InterpStore::Plain);
// The same for bytes at offsets of their own (a copy that skips some): (I offset, value), in the store's order.
void storeInterpBytes(Game& game, const std::vector<std::pair<uint32_t, uint8_t>>& bytes, const std::string& what,
                      InterpStore how = InterpStore::Plain);
// A timeGetTime field's value for a reader that subtracts it from timeGetTime (`what` names the reader, with its
// address): Nyanroid's clock at the code's last stamp; any other content (the heap's bytes, a zero, an overrun's bytes)
// is the error and state 6 (B: the difference is then the PC's absolute timeGetTime, which the binaries do not settle).
uint32_t stampTime(Game& game, const Stamp& stamp, const std::string& what);
// A stray layer's dword (op 9c's, SceneState::strayLayers, at I + off): recordStray when op 9c stores the pointer;
// strayOverwritten gives the bytes of it (bit k: byte k) the DLL's own code has stored into since (a late member's
// store, a timeGetTime stamp, the reset's zeros): there the pointer's bytes are gone, the layer left allocated.
void recordStray(Game& game, uint32_t off);
uint8_t strayOverwritten(Game& game, uint32_t off);
// SetFont from one of I's LOGFONTs (`which`: LogFont's value: 0 the text, 1 the page, 2 / 3 the horizontal / vertical
// ruby, 4 op 62's), when a layer is made with it (the message, name, option and backlog layers, the page layer, the
// ruby layers, op 62's layer): D3D9Font reads lfHeight, lfItalic and lfFaceName
// (draw-font.md 4.1). `base` (the constructor's LOGFONT) while no overrun has stored into its bytes; else the height
// and face as the view holds them (an unknown byte is thrown with its class; a non-zero lfItalic, or a face with no NUL
// in its 32 WCHARs, B).
FontRequest interpLogFont(Game& game, int which, FontRequest base);
// Why a ruby layer's heap address the PC stores over the dword at I + off (ops_text.cpp setRubyDword, slot 60 on) is
// not modelled: B where a byte lies past the block, holds a stray layer's pointer or is one code reads later (it then
// reads part of the address); else C (Nyanroid keeps no ruby layer there; no slot reaches such a dword).
std::string interpPointerStop(Game& game, uint32_t off);
// The interpreter reset's share (sh FUN_1001d470, sa FUN_1001a160, se FUN_10019d60, sp FUN_10019db0): the constants
// it stores again (a byte an overrun reached reads the reset's zero after it).
void resetInterpBytes(Game& game);

}  // namespace nyan::ig

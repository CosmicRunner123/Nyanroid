#pragma once
// Script.dll's .bss globals that handlers read past their own fields: the opcodes' header copies, and the engine
// globals after them that op 60's unchecked index reaches; and the rest of .data as the DLL holds it, for the
// unbounded indices that reach it (readDataByte / writeDataByte, below).
//
// Every real handler of the four Script.dlls (P 95, E 99, A 102, H 102) first copies the leading bytes of its
// instruction to a global of its own, a struct the size of its header (one to five dwords, op 51's five bytes, op
// 81's 7 and op 60's 21 dwords with REP MOVSD), before any branch: e.g. Hiver op 4d 0x10023903..0x1002390d to
// 0x10b2b1a4, op 72 0x10020d93..0x10020db8 to 0x10b2b298, op 60 0x1002311e to 0x10b2b150, and the dispatcher's
// own cases (0d, 04, 33, b5, 5a, 5b, b3, 36, b8, b0, ba, 68, 7b, 7c, 7d, 78, 79, b7, 3a, 59) at their first
// instructions. The handlers read their own copies only where their fields are; three read past them: op 25 reads
// op 22's byte 3 (Hiver 0x10022728, 0x100227ad), ops bf and c0 their slot lists by a count (FUN_100211a0,
// FUN_10021340), op 60 its table by the search's index. The copies sit together in .bss (Hiver 0x10b2afb8..
// 0x10b2b48f after the search mask's buffer, the others one block), among them the choice particles and their
// clock (ChoiceState); after them the engine's own globals: the screen objects' pointers, the state block, the
// sound objects, the input the exports and the latch write, and (Printemps, Ete, Automne) the static CRT's.
//
// DllGlobals keeps a byte image of that block as the handlers' copies leave it, written by the dispatcher
// (Game::dispatch) for the op it runs; readGlobalDword answers a read anywhere from the block to op 60's last
// entry, from the image, the choice part's particles and the core's and parts' state for the engine globals.
//
// The rest of .data (readDataByte / writeDataByte: the unbounded config, read-flag and seen-flag offsets, op 36
// past the block, the restore's strlen and the writer's name copy past the save blob) is laid out the same way in
// all four DLLs, from the config block's end E (Hiver 0x1008ba8c, Automne 0x1008590c, Ete 0x1008488c, Printemps
// 0x1008082c; every reference in the four asm dumps read):
//   E, E+1          the quit dialog's previous and chosen button bytes (QuitDialog::previous / chosen)
//   E+2..E+0x103    no reference (zero; a store lands and nothing reads it)
//   E+0x104..+0x143 the 16 overlay slots' layer pointers (Game::overlays; 0 for an empty slot, Overlay::wild)
//   E+0x144..+0x34b SHGetSpecialFolderPathW(0, buffer, CSIDL_PERSONAL, 0)'s WCHAR[260] in all four (Initialize:
//                   memset of its first 0x104 bytes, then the call; never read: Hiver 1000bf55..1000bf73, Printemps
//                   1000b5c5..1000b5e3, Ete 1000b875..1000b893, Automne 1000baa5..1000bac3): the player's Documents
//                   folder (B) until a store
//   E+0x34c..+0x36b the quit dialog's two RECTs (QuitDialog::rects; Hiver: set at 1000c009 / 1000c02f, the glide's
//                   reads 1000c220.., the buttons' PtInRect loop 1000c2af..)
//   E+0x36c..       the load screen's ten slot caches, then the save screen's ten (DllGlobals::slotCache), then
//                   the live save blob (SaveData::liveBlob), each the blob's size
//   Hiver: the header copies of ops 01, 81, 84, 78, b9 (0x10a49f8c..0x10a49fb7), the search mask's buffer
//   (SearchState::mask, 0x10a49fb8..0x10b2afb7); then the copy block and the engine globals above.
// Before the config block lie the static CRT's and the module's initialised data (the CRT's locale, stdio and
// heap state, the stack cookie, the delay-load import slots, the game's constant tables), and after op 60's last
// entry (and Hiver's four CRT globals the tail holds: ___libm_error_support's pair, the SSE2 flag, __piob) the CRT's
// .bss (globals.cpp's outer ranges, from every reference the DLL makes there). A read: the file's byte where no code
// stores (a relocated one B), a store of the script's where one landed, B in the runtime's state. A store: lands on a
// byte with no reference and in the game's constant tables (whose readers in Nyanroid take it: liveImageByte); B on
// the stack cookie and the delay-load slots; C (Nyanroid runs none of the static runtime) on the runtime's other
// state and its constants.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/game_files.hpp"

namespace nyan::ig {

class Game;

// One handler's header copy: the first `bytes` bytes of its instruction to the global at `va`.
struct HeaderCopy {
    uint8_t op;
    uint32_t va;
    uint8_t bytes;
};

class DllGlobals {
public:
    DllGlobals() = default;
    explicit DllGlobals(Volume volume);

    // The copy op's handler makes on entry (Game::dispatch, before the handler): `bytes` bytes from the instruction's
    // start at `pc` in the loaded script (with its NUL). Bytes past the buffer's end are the heap after the loader's
    // block (Hiver FUN_1001d660 1001d7c3..1001d7dc: operator new(size + 1), zeroed, the file read into it): the
    // image marks them unknown. An op without a copy (an empty case, Hiver's op 00 as installed) changes nothing.
    void copyHeader(uint8_t op, ByteSpan script, size_t pc);
    // The image's range [begin, end): the header-copy block.
    uint32_t begin() const { return main_.begin; }
    uint32_t end() const { return main_.begin + static_cast<uint32_t>(main_.bytes.size()); }
    bool inImage(uint32_t va) const { return main_.holds(va); }
    // A byte of the block or of Hiver's low copies; nullopt for one copied from past the script's end (heap
    // contents). Elsewhere: nullopt.
    std::optional<uint8_t> byte(uint32_t va) const;
    // A byte stored into the block or Hiver's low copies; elsewhere: nothing.
    void setByte(uint32_t va, uint8_t value);
    // Hiver's copies below the search mask's buffer (ops 01, 81, 84, 78, b9: 0x10a49f8c..0x10a49fb7; empty in
    // the others, whose copies all lie in the block).
    bool inLowCopies(uint32_t va) const { return low_.holds(va); }
    // The global an op's handler copies its header to (0 for none) and its size.
    uint32_t copyAddress(uint8_t op) const { return copies_[op].va; }
    uint8_t copySize(uint8_t op) const { return copies_[op].bytes; }

    // The choice particles' arrays and their clock in this game's block (ChoiceParticle; 48 entries of 16 bits).
    struct ParticleArrays {
        uint32_t size, phase, step, clock, x, y, kind;
    };
    const ParticleArrays& particles() const { return particles_; }

    // A byte of a .data global no code of the DLL reads, or one Nyanroid keeps as the DLL's byte only here: the
    // stored byte, nullopt before any store (the caller knows the byte the global starts with).
    std::optional<uint8_t> shadow(uint32_t va) const;
    void setShadow(uint32_t va, uint8_t value) { shadow_[va] = value; }
    // The DLL's own store of zero over [va, va + n) (the stored bytes forgotten: the global's start value is 0).
    void clearShadow(uint32_t va, uint32_t n);

    // The slot caches (the load screen's at E + 0x36c, the save screen's after it; the blob's size each): the
    // bytes the slot reader left (memset 0, then the file's blob), kept after the screen closes as the global is.
    // Empty: all zero (not yet read).
    std::array<Bytes, 10>& slotCache(bool load) { return load ? loadCache_ : saveCache_; }
    const std::array<Bytes, 10>& slotCache(bool load) const { return load ? loadCache_ : saveCache_; }

    // A null object pointer of the engine's (a screen object's) a store of the script's made non-null: the dword the
    // stores left (0: none). wildScreen / wildScreenUse.
    uint32_t wild(uint32_t va) const {
        const auto it = wild_.find(va);
        return it == wild_.end() ? 0 : it->second;
    }
    void setWild(uint32_t va, uint32_t value) {
        if (value == 0) wild_.erase(va);
        else wild_[va] = value;
    }

    // Printemps', Ete's and Automne's writable .add (the localiser's two face strings, +0 and +0x30): its bytes as
    // the run leaves them, from the file's at the load. Read by the constructors' wsprintfW of a LOGFONT's face
    // (Game::liveFace). Empty in Hiver (no .add).
    void loadAdd(const GameFiles& files, Volume volume);
    bool inAdd(uint32_t rva) const { return rva >= addRva_ && rva - addRva_ < add_.size(); }
    uint8_t addByte(uint32_t rva) const { return add_[rva - addRva_]; }
    void setAddByte(uint32_t rva, uint8_t value) { add_[rva - addRva_] = value; }

private:
    struct Image {
        uint32_t begin = 0;
        Bytes bytes;
        std::vector<uint8_t> unknown;  // 1: a byte copied from past the script's end
        bool holds(uint32_t va) const { return va >= begin && va - begin < bytes.size(); }
    };
    Image main_, low_;
    std::array<HeaderCopy, 256> copies_{};
    ParticleArrays particles_{};
    std::unordered_map<uint32_t, uint8_t> shadow_;
    std::unordered_map<uint32_t, uint32_t> wild_;
    std::array<Bytes, 10> loadCache_, saveCache_;
    uint32_t addRva_ = 0;
    Bytes add_;
};

// A dword of Script.dll's globals at `va`, from the header-copy block to op 60's last entry (Hiver 0x10b2b550,
// Automne 0x10a43758, Ete 0x10a426c8, Printemps 0x104a7228): `known` with the value the DLL holds there now, or
// not with `what` it is (a heap address, heap bytes) for the caller's diagnosed fault. Little-endian, as the DLL's
// MOV reads it; a dword across two globals takes each byte from its own.
struct GlobalDword {
    bool known = false;
    uint32_t value = 0;
    std::string what;
};
GlobalDword readGlobalDword(const Game& game, uint32_t va);
// One byte of the same range; nullopt where the DLL holds a heap value.
std::optional<uint8_t> readGlobalByte(const Game& game, uint32_t va);

// One byte written over the globals from the block's start (Hiver's search mask read past its buffer, 0x10b2afb8..):
// the image, a particle's or the clock's byte, an engine global's (writeDataByte's rule). False where that rule
// does not land the store exactly (a heap pointer, a value a bool field cannot hold, the CRT's), which the caller
// diagnoses.
bool writeGlobalByte(Game& game, uint32_t va, uint8_t value);

// Any byte of Script.dll's .data at `va` (the preferred base 0x10000000) as the DLL holds it now: `value`, or none
// with the class ('B': a value the binaries do not settle, a heap address; 'C': a global Nyanroid keeps apart, not
// as the DLL's bytes) and `why` (what lies there). The layout is the comment at the top of this file.
struct DataRead {
    std::optional<uint8_t> value;
    char cls = 0;
    std::string why;
};
DataRead readDataByte(const Game& game, uint32_t va);
// The DLL's byte store there: `done` where Nyanroid's field for the global changes as the PC's byte does (the game
// runs on as the PC does), else the class and why (the caller stops: the error and state 6).
struct DataStore {
    bool done = false;
    char cls = 0;
    std::string why;
};
DataStore writeDataByte(Game& game, uint32_t va, uint8_t value);

// A byte / dword of Script.dll's image as the DLL's code reads it at this point of the run, for Nyanroid's readers
// of the game's constant tables (the char* tables of names, the text-speed and gauge tables, the extras' tables): in
// .data, the byte as the run has left it (readDataByte; a store of the script's into one of the game's tables lands
// there, writeDataByte); in the older games' .add, its live byte; elsewhere the file's. A dword the loader relocated
// is the file's (Nyanroid takes the image's pointers relative to its own base) until a store of the script's changes
// one of its bytes: its value then follows where Script.dll was loaded. Throws nyan::Error (B) for a byte the
// binaries do not settle (readDataByte's), and for such a dword; nullopt where the file has no byte.
std::optional<uint8_t> liveImageByte(const Game& game, uint32_t va);
std::optional<uint32_t> liveImageDword(const Game& game, uint32_t va);
// An entry of one of those char* tables as the DLL's code takes it: liveImageDword, image-relative while no store
// changed it. An entry a store of the script's set in full (one that held NULL) is the address stored: below 0x10000
// it is returned (the caller's NULL test, or its access violation: A); from there up what lies there follows where
// the modules are loaded (throws nyan::Error, B).
std::optional<uint32_t> liveTablePointer(const Game& game, uint32_t va);
// The string such an entry points to (liveTablePointer, then Game::dllString): "" for NULL, as Nyanroid's callers take
// it; an entry from 1 to 0xffff is an access violation in the DLL's first read of the string (A: Game::crash, `use`
// naming that read).
std::string liveTableString(const Game& game, uint32_t va, const std::string& use);

// The typing's end (Hiver 10029455..10029469, sp 100244fe..10024512, se 1002499d..100249b1, sa 10025155..10025169):
// four dwords after the interpreter's pointer and the byte after the quit dialog's sub-state zeroed. Nothing else
// in the DLL references them; a store there lasts until this.
void clearTypedGlobals(Game& game);

// A screen object's pointer (state `state`'s, globals.cpp's tail tables) a store of the script's made non-null while
// the object does not exist: its dword (the stored bytes, 0 elsewhere); 0 when none. The DLL then takes the object
// as there: the enter pass makes none (`pointer == 0` fails), and the pointer's first use reads through it
// (wildScreenUse). A store onto the pointer of an object that exists (a heap address) is B at the store.
uint32_t wildScreen(const Game& game, uint8_t state);
// Whether the frame draw (Hiver FUN_1000b170's screen switch) has a case for the state; else its frame function is
// the first to read through the pointer when the state is current.
bool screenDrawCase(Volume v, uint8_t state);
// The first read through that pointer at a use: the exit pass's destructor (state != v) or its free, the frame
// draw's case or the frame function (state == v), the teardown's destructor. Ends the game (A: Game::crash) where
// some byte of that read is no-access for every placement, else throws nyan::Error (B); a free is B (the heap's).
// Does nothing when the pointer is 0.
enum class ScreenPointerUse { Exit, Draw, Frame, Teardown };
void wildScreenUse(Game& game, uint8_t state, ScreenPointerUse use);

// The frame layer's and the quit layers' pointers (heap addresses FLOWERS.exe and Initialize made) a store of the
// script's changed: the store lands (the stored bytes; the others stay the heap's), and their next use reads through
// them: UpdateFrame's SetVisible through the dialog's layer (every frame, after the latch and the dialog's logic:
// `layer != 0` then [layer + 0x3c]), the frame draw (the frame layer), the quit dialog's draw (the frame layer, the
// dialog's layer, the button layer in sub-states 1 and 2 with a button chosen), Terminate's DestroyLayer (the two
// quit layers). Ends the game (A:
// Game::crash) where that read is no-access for every value the pointer can hold, else throws nyan::Error (B). Does
// nothing for a pointer no store changed.
enum class LayerPointerUse { Visible, FrameDraw, QuitDraw, Teardown };
void layerPointerUse(Game& game, LayerPointerUse use);

// A math error in Script.dll's static CRT (e.g. log10 of 0 or less: se 0x1005fffd / 0x1005ffbb, then
// ___libm_error_support): nothing while its flag is 0 (the default handler leaves the result); a flag a store of the
// script's made non-zero (the tail's Libm pair; Hiver's past op 60's last entry, 0x10b2b554) throws nyan::Error (B).
// `site` names the caller.
void libmErrorSupport(Game& game, const std::string& site);

// The DLL's own store of 0 or 1 into its bool bytes (the run flag, the exit request, the latch's five bytes): a raw
// byte a store of the script's left there (any value lands: storeBool in globals.cpp) is replaced.
enum class BoolBytes { Run, Exit, Latch };
void boolBytesStored(Game& game, BoolBytes which);

// Printemps' FUN_1000b540 (the load screen's restore 1000ce41; also the teardown 1000a311): with config + 0x155 set
// it deletes 0x104a7154 (operator delete 0x10046cb4) and frees 0x104a7158 (free 0x1004761e) when non-zero, then
// zeroes both. Nothing in the DLL sets them, so only a script's store through an unbounded index (writeDataByte)
// makes one non-zero: the CRT heap is then handed a block it never gave out, which the binaries do not settle (B).
// Throws nyan::Error (B) in that case; else zeroes them as the DLL does. Also called by Game::teardown (Terminate's
// S teardown, 1000a311).
void printempsFreeObjects(Game& game);

}  // namespace nyan::ig

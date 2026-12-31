#pragma once

#include <array>
#include <cstdint>
#include <limits>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/image_layer.hpp"

namespace nyan::luca {

class SaveReader;
class SaveWriter;
struct SlotFormat;
enum class LucaGame;

// What the script last said about each picture and each layer. The screen is made from it when a game is loaded or gone
// back in, so a save holds these records and nothing of the screen itself. Offsets are Kanon.exe's.

// How the exes' records differ. A record is saved as it lies in the exe's memory.
struct RecordForm {
    int layers = 32, savedLayers = 8;  // of all layers, the first 8 that are in use
    int groups = 9;
    int perGroup = 10;                 // pictures in a group; Data: LOOPERS' scripts use 0 to 39
    int layerSize = 0x60, pictureSize = 0x88;
    // The centre a picture is scaled about is kept (CARTAGRA.exe 0x1401e1ce0, LUNARiA.exe 0x14017d5a0).
    bool keepsScaleCentre = false;
    // UVWH: all four as f32 (the same two); else the size alone, as s16.
    bool sourceAsFloats = false;
    // Or all four as s16 (HarmoniaFHD.exe 0x140199ea0).
    bool sourceAsShorts = false;
    // CUSTOMMOVE's data has 8 bytes (LUNARiA.exe), so the entry for a slot is 16 bytes long.
    bool wideCustomMoves = false;
    // Two slots with room for each, 16 bytes of data in both: KOUSAI_TOSHI.exe 0x1401c2bb0, 0x140337aa0.
    bool twoCustomMoves = false;
    // Taking a custom move away clears its data, too (CARTAGRA.exe 0x14035bd60).
    bool customEndClearsData = false;
    // A custom move puts a layer in use (CARTAGRA.exe 0x14035bd60, LUNARiA.exe 0x1402e4bd0).
    bool customUsesLayer = false;
    // Summer Pockets: bytes nobody has read the use of, behind the scissor (guess: the place), and the flags' order.
    int unknownBytes = 0;
    int shownBit = 1, scrollBit = 2;  // in the byte of flags
    // LITBUS_WIN32.exe: whole numbers in another order (its 0x3c and 0x5c bytes, 0x4924f0 and 0x492490), scales in hundredths. A save
    // holds the first 0x34 and 0x48 of them, which are the sizes above. Its motions have kinds of their own: 1 MOVE going round and
    // MCMOVE, 2 MCARC, 4 MCSHAKE, 5 MCFADE, 6 and 7 PEND (7 stays when skipped), 8 RASTER, 9 SPLINE, 10 and 11 SCALECOSSIN (11 with
    // a sine), 12 SG_QUAKE, 13 SHAKELIST, 14 a list of pictures. `x` and `y` are the two numbers behind the frames, `a` and `b`
    // the two behind those.
    bool early = false;

    static RecordForm kanon() { return {}; }
    static RecordForm cartagra();
    static RecordForm lunaria();
    static RecordForm air();
    static RecordForm summerPockets();
    static RecordForm littleBusters();
    static RecordForm loopers();
    static RecordForm harmonia();
    static RecordForm snowGlobe();
    static RecordForm kousaiToshi();
};
RecordForm recordFormFor(LucaGame game);  // Kanon's for an unknown one

inline constexpr float kNotGiven = std::numeric_limits<float>::quiet_NaN();
inline constexpr uint16_t kHalfOne = 0x3c00;  // 1 as a 16-bit float, as the records keep colours

// A movement without an end; one that ends is not kept, only where it leads to. `kind`: 1 MOVE or MCMOVE going round, 2 MOVE
// kinds 30 to 39, 3 ARC mode 2 and MCARC, 4 ARC mode 3, 5 and 6 SCALE modes 2 and 3, 7 | wave << 4 MCSHAKE, 8 MCFADE, 9 and 10
// PEND, 11 RASTER, 12 SPLINE, 13 and 14 SCALECOSSIN, 15 QUAKE, 16 SHAKELIST; | slot << 5 for MOVE and SCALE.
struct PictureMotion {
    float a = 0.0f, b = 0.0f;
    uint16_t kind = 0, frames = 0;
    float x = 0.0f, y = 0.0f;
    uint32_t unused = 0;  // +0x14: neither set nor cleared by any exe
};
struct LayerMotion {
    uint16_t kind = 0, frames = 0;
    int16_t a = 0, b = 0;
    float x = 0.0f, y = 0.0f;
};
struct CustomMoveRecord {
    uint16_t id = 0;
    uint64_t data = 0;  // 4 bytes without RecordForm::wideCustomMoves
    uint64_t more = 0;  // the 8 bytes behind them, with RecordForm::twoCustomMoves
};

struct PictureRecord {
    std::array<PictureMotion, 2> motion;                 // +0x00: the second is used when the first is taken
    std::array<float, 3> x{}, y{};                       // +0x30, +0x3c: of each slot, in the script's pixels
    std::array<uint8_t, 4> level{};                      // +0x48: COLORLEVEL r, g, b and how much
    uint16_t picture = 0;                                // +0x4c: 0 = none
    int16_t turn = 0;                                    // +0x4e: ROT in the plane, % 360
    int16_t delay = 0;                                   // +0x50
    CustomMoveRecord custom;                             // +0x54
    CustomMoveRecord custom2;                            // the second slot's, with RecordForm::twoCustomMoves
    int16_t scaleCentreX = 0, scaleCentreY = 0;          // only with keepsScaleCentre
    int16_t order = 0;                                   // +0x5c: in the group
    std::array<float, 4> source{};                       // UVWH x, y, w, h; +0x5e: w and h alone, so x and y stay 0 in such a game
    float scaleX = 1.0f, scaleY = 1.0f;                  // +0x64
    std::array<uint16_t, 3> tone{kHalfOne, kHalfOne, kHalfOne};  // +0x6c
    uint16_t saturation = kHalfOne, contrast = 0;        // +0x72
    uint8_t alpha = 255;                                 // +0x76
    int8_t layer = 0;                                    // +0x77
    int8_t mask = 0;                                     // +0x78: 100 + n = the picture of the same number in group n is its mask
    uint8_t sepia = 0;                                   // +0x79
    std::array<int16_t, 4> scissor{};                    // +0x7a
    std::array<uint8_t, 4> unknown{};                    // Summer Pockets
    uint8_t flip = 0;                                    // +0x82, 5 bits: 1 mirrored in x, 2 in y
    uint8_t blend = 0;                                   // +0x82, 3 bits: BMODE
    uint8_t maskGroup = 15;                              // +0x83, 4 bits: MASK, 15 = none
    uint8_t centreMode = 0;                              // +0x83, 4 bits: SCALE's
    // +0x84. shown: DISP. scrolls: EVSCROLL moves it. maskKind: MASK's kind. updated: last changed by IMAGEUPDATE.
    bool negative = false, shown = true, scrolls = true, maskKind = false, updated = false;
    uint8_t otherFlags = 0;                              // the bits of that byte that have no name here
    uint8_t curve = 0;                                   // +0x85: TONECURVE
    // RecordForm::early: TONE as bytes (LITBUS_WIN32.exe +0x13), the group whose picture of the same number it hangs on (0 = none, +0x30), a byte
    // nobody was seen to use (+0x2e).
    std::array<uint8_t, 3> tint{0xff, 0xff, 0xff};
    uint8_t parent = 0, unknownByte = 0;
    uint8_t shaken = 0;                                  // +0x86: a shake or arc with an end was started and no STOP came since

    // ---- not saved
    int group = -1, index = -1;                          // +0x88
    int32_t scaleAskedX = 0, scaleAskedY = 0;            // RecordForm::early: +0x34, +0x38, SCALE's numbers once more
    float newScaleX = kNotGiven, newScaleY = kNotGiven;  // +0x90: SCALE since the last DRAW
    float newCentreX = 0.0f, newCentreY = 0.0f;          // +0x98
    int newBlend = kUnset;                               // +0xa0: for the next picture
    int16_t newAlpha = -1;                               // +0xa4: since the last DRAW
    int16_t newSepia = -1, newNegative = -1;             // +0xa6: for the next picture

    // Everything but its own place. The exe then tells the running tasks the place (cTask slot 76, Kanon.exe 0x14015f010) while a
    // state is put back; that is the caller's business. Kanon.exe 0x140181510, CARTAGRA.exe 0x1401e1ce0, LUNARiA.exe
    // 0x14017d5a0, AIR.exe 0x140182d90.
    void reset();
    // What was set since the last DRAW becomes the record's.
    void commit(const RecordForm& form);
    // CUSTOMMOVE, id 0 takes it away. The record has room for slot 0 only: slot 1 falls on the fields behind it (exe slip).
    // LUNARiA.exe keeps only some of its ids, by a list of its own (0x1402e4bd0): the caller's business.
    void setCustomMove(int slot, uint16_t id, const RecordForm& form);
    // The data of a slot that the record has room for; else nothing.
    void setCustomData(int slot, uint64_t data, uint64_t more, const RecordForm& form);

    Bytes save(const RecordForm& form) const;
    // Fewer bytes than the form has leave the rest as it is, more are dropped.
    void load(ByteSpan bytes, const RecordForm& form);
    // RecordForm::early: all 0x3c bytes as they lie in the exe's memory.
    Bytes memory() const;
    void setMemory(ByteSpan bytes);
};

struct LayerRecord {
    int32_t picture = 0;                                 // +0x00: IMAGELOAD's, a plain colour's number (COLORBG_SET)
    std::array<LayerMotion, 2> motion;                   // +0x04
    int16_t x = 0, y = 0;                                // +0x24
    int16_t baseX = 0, baseY = 0;                        // +0x28
    int16_t width = 0, height = 0;                       // +0x2c
    uint16_t unknown = 0;                                // +0x30: neither reset nor read where it was looked for
    int16_t alpha = 255;                                 // +0x32
    int16_t spinFrames = 0;                              // +0x34: MCROT
    std::array<int16_t, 3> turn{};                       // +0x36: ROT x, y, z, % 360
    std::array<int16_t, 4> scissor{};                    // +0x3c
    float scaleX = 1.0f, scaleY = 1.0f;                  // +0x44
    int16_t scaleCentreX = 0, scaleCentreY = 0;          // +0x4c
    CustomMoveRecord custom;                             // +0x50
    CustomMoveRecord custom2;                            // the second slot's, with RecordForm::twoCustomMoves
    uint8_t centreMode = 0;                              // +0x58, 4 bits: SCALE's
    bool shown = true, negative = false;                 // +0x58, 0x10 and 0x20
    uint8_t otherFlags = 0;                              // the two bits behind them
    uint16_t saturation = kHalfOne, contrast = 0;        // +0x5a: 16-bit floats
    uint8_t sepia = 0;                                   // +0x5e
    uint8_t shaken = 0;                                  // +0x5f: as a picture's

    // ---- not saved
    bool used = false;                                   // +0x60
    int16_t homeX = 0, homeY = 0;                        // +0x64: where reset() puts it

    // forLoading: as the reader of a state does it. Else a layer that had a sepia stays in use, so that its end is saved.
    // Kanon.exe 0x1401b11d0; the readers 0x140186480, LUNARiA.exe 0x140182610.
    void reset(bool forLoading = false);
    // The same, but the place stays: LITBUS_WIN32.exe 0x491530.
    void resetLook();
    void setCustomMove(int slot, uint16_t id, const RecordForm& form);
    void setCustomData(int slot, uint64_t data, uint64_t more, const RecordForm& form);

    Bytes save(const RecordForm& form) const;
    void load(ByteSpan bytes, const RecordForm& form);
    // RecordForm::early: all 0x5c bytes as they lie in the exe's memory.
    Bytes memory() const;
    void setMemory(ByteSpan bytes);
};

class ScreenRecords {
public:
    explicit ScreenRecords(const RecordForm& form);

    std::array<LayerRecord, 32> layers;

    const RecordForm& form() const { return form_; }
    // Fails for a place that the game has not.
    PictureRecord& picture(int group, int index);
    const PictureRecord& picture(int group, int index) const;

    void reset(bool forLoading = false);
    // At every DRAW and WIPE, and at a WAIT while a state is put back: Kanon.exe 0x140198d70, CARTAGRA.exe 0x1401f9440, LUNARiA.exe in
    // 0x140194610, AIR.exe 0x14019a650.
    void commit();
    // The first thing a DRAW does, and the end of a jump: scales still to come count from now on, with their centres; the last group
    // is left out. Kanon.exe in 0x140198630 and 0x1401f96a0, CARTAGRA.exe 0x1401f9180, LUNARiA.exe 0x140194610, AIR.exe 0x140199cd0.
    void takeScales();

    // Their part of a script state: Kanon.exe in 0x140181a90 and 0x140186480, CARTAGRA.exe 0x1401e21f0 and 0x1401e6aa0, LUNARiA.exe
    // 0x14017db40 and 0x140182610, AIR.exe 0x140183290 and 0x140187c50. A layer beyond the eighth in use is not written; the
    // exe notes that in its log. (Its writer can also fill up to 8 layers and 14 pictures, to measure the largest state.)
    void write(SaveWriter& out) const;
    void read(SaveReader& in);
    static void skip(SaveReader& in);  // the same bytes, for nothing

private:
    RecordForm form_;
    std::array<std::array<PictureRecord, 40>, 10> pictures_;
};

}  // namespace nyan::luca

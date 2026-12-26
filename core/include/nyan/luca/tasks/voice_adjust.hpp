#pragma once

// The volume of each character's sample voice (class task::cOptionsSampleVoiceAdjust, Kanon.exe vtable 0x14049d130, object
// 0x14167e6b0; CARTAGRA.exe object 0x141808f60; a child of the options in all four exes).
//
// For a player the task is two lists of numbers: INIT reads them from the table _samplevoice_volume, and the menus' voices
// (Kanon.exe 0x1402f2dd0) play a character's sample so much louder or softer. Its window, in which the developers set
// these numbers while listening, is not ported: only a hint of the options' page Voice opens it (Kanon.exe 0x14030e900,
// CARTAGRA.exe 0x140372040), and that hint is hidden in every frame unless the developers' switch is on (Kanon.exe
// 0x14030f260 with 0x140583b0c, CARTAGRA.exe 0x140372af0 with 0x1405c1de8, LUNARiA.exe 0x14030e100, AIR.exe 0x14030e9e0),
// which only words on the command line set (Kanon.exe 0x1402b7310, and F9 once they did: 0x1402db560). Not ported, by
// address in Kanon.exe: slot 12 MAIN 0x14030f4b0, slot 18 0x14030ff10, and 0x140310050, 0x1403102a0, 0x140310ae0,
// 0x140311d10, 0x140311e60, 0x140312020, 0x140312400, 0x140312790, 0x1403130a0.

#include <array>
#include <cstdint>

#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class SampleVoiceAdjust : public Task {
public:
    static constexpr size_t kCharacters = 0x100;  // the room of each list

    explicit SampleVoiceAdjust(Engine& engine);

    // 11: Kanon.exe 0x14030f3e0, CARTAGRA.exe 0x1403735f0, LUNARiA.exe 0x14030e350, AIR.exe 0x14030eb60: the same in all four.
    void init() override;

    // What INIT does with the table's bytes: a number for each of `characters`, 0 where the table ends before it; nothing
    // at all for an empty table. In 0x14030f3e0.
    static void readTable(const Bytes& table, int characters, std::array<int32_t, kCharacters>& first, std::array<int32_t, kCharacters>& second);

    // By the character's number in _voice_param. In quarters of a decibel, as the menus' voices use it (Kanon.exe
    // 0x1402f2f2e: times 0.25 / 20 as a power of ten). Kanon.exe and AIR.exe have no table: all 0.
    std::array<int32_t, kCharacters> fromTable{};  // +0x4968 (CARTAGRA.exe +0x4ab0): as read; the window goes back to these
    std::array<int32_t, kCharacters> volume{};     // +0x4d68 (CARTAGRA.exe +0x4eb0): as used

private:
    Engine& engine_;
};

}  // namespace nyan::luca

#pragma once

// The sound part's own state (ops_sound.cpp): the fields its opcodes and states keep, with the
// Script.dll offsets they mirror. Owned by that part; Game holds one.
//
// Three layers, as the games have them:
// - Sound.dll's streams (SoundChannel): plugin/Sound.dll is the same file in all four games. Its
//   CreateSoundInstance (0x100012a0) opens a path through a manager (0x10001e80) that keeps one entry
//   per path and hands every handle on the same path the same stream (and keeps the last 0x20 released
//   entries for reuse); the stream is a DirectSound ring buffer fed by an Ogg decoder (0x10009890) on a
//   notification thread (0x1000b9f0).
// - Script.dll's 0x1c-byte sound objects (SoundObject): the BGM, the system SE, the two SE slots and
//   the voice, each holding a Sound.dll handle and a volume fade.
// - The interpreter's sound fields: the names (so a catch-up restore and the saves can restart them),
//   the loop flags, the script volume percentages and their ramps, the fade times.
// Offsets are Hiver's (interpreter I = DAT_10b2b4f4) with the other games' where they differ.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/late.hpp"

namespace nyan::ig {

class Game;

// One Sound.dll stream (a manager entry: decoder + player), indexed by its manager id (the word at
// handle+0x30; a new entry takes the lowest id not in use, 0x1000215d..0x100021ac, so an index is
// reused once its entry has been closed). The session's mixer plays these (render/src/ig/sound_out.cpp),
// telling a reused index by its path and playStart.
struct SoundChannel {
    // The manager's map (+8) holds this entry. False for an index never used or whose entry the cache
    // closed (0x1000239a..0x100024ca: decoder and player deleted, the id erased).
    bool open = false;
    // The path CreateSoundInstance was given ("bgm/<name>.ogg"); the manager looks a new path up among
    // its entries first (0x10001ec0..0x10001f28, compared over 0x80 characters) and reuses a match.
    std::string path;
    // Handles open on it (entry +0xc). At 0 the manager keeps the entry cached for reuse
    // (0x10002320); it stays stopped (DestroySoundInstance stops it first, 0x10001490).
    uint32_t refs = 0;

    // --- The decoded stream (Ogg decoder 0x100099e0: 16-bit PCM in a WAVEFORMATEX at +0x24) ---
    uint32_t rate = 0;            // nSamplesPerSec (decoder +0x28)
    uint16_t channels = 0;        // nChannels (+0x26)
    uint16_t blockAlign = 0;      // channels * 2 (+0x30)
    uint32_t bytesPerSecond = 0;  // nAvgBytesPerSec = rate * blockAlign (+0x2c)
    uint32_t lengthMs = 0;        // decoder +0x330: pcm total * blockAlign * 1000 / bytesPerSecond
    uint32_t dataBytes = 0;       // decoder vtbl+0x18 (0x10009f30 -> 0x1000a000): the bytes a play streams
    uint32_t segmentBytes = 0;    // player +0x30: one notification segment, (rate * 3 * blockAlign) >> 4
                                  // rounded up to blockAlign (0x1000abfe..0x1000ac32); the buffer is 16
    // The file's bytes as the decoder keeps them: its open reads the file whole into its buffer (+4,
    // 0x10009a29..) and libvorbis decodes from that memory (+0x48 data, +0x4c size, +0x50 position). The
    // mixer's streams share them (the bytes stay with a stream that is still sounding after the entry closed).
    std::shared_ptr<const Bytes> data;

    // --- The player (0x1000a8d0, vtable 0x10036004) ---
    // The DirectSound buffer exists: made by the first Play (0x1000256b), state -1 before. Never for 3 or more
    // channels (see playSound in ops_sound.cpp).
    bool created = false;
    bool playing = false;    // Play started it and nothing stopped it since (see playingAt)
    bool loop = false;       // player +0x60: -1 = loop forever (Play 0x1000b3d8), 0 = once
    uint32_t playStart = 0;  // the virtual clock when Play (re)started it from the beginning
    int32_t volume = 100;    // the last SetVolume argument as Sound.dll clamps it, 0..100 (0x1000b6fe..0x1000b73a)
    // IDirectSoundBuffer::SetVolume's value, attenuationOf(volume); a new buffer plays at 0 (full volume).
    int32_t attenuation = 0;
    // Sound.dll's SetVolume curve (0x1000b6c0): trunc(log10(v / 100.0) * 20 * 100) for v = volume clamped to
    // 0..100, held to -10000..0 (so 0 gives -10000): the DLL's 101 values, computed with its own log10 (see
    // ops_sound.cpp), whatever the host's libm.
    static int32_t attenuationOf(int32_t volume);

    // The notification position P at which the thread stops a one-shot play: the end of the segment holding
    // the stream's last byte, at least one segment (0x1000ba89..0x1000bad3), one byte early on every 16th
    // notification (the last notification position is 16 * segment - 1, 0x1000ad74).
    uint64_t stopByte() const;
    // dsound.dll's play cursor lags its LEAP voice's read position by its "Maximum latency" (a buffer without
    // DSBCAPS_TRUEPLAYPOSITION, as Sound.dll's 0x8188 is): (rate * 30 / 1000) * blockAlign bytes, 30 ms unless
    // HKCU\Software\Microsoft\Multimedia\DirectSound "Maximum latency" says otherwise, held to half the buffer
    // rounded down to a frame (D:0x10056ca8..0x10056d59); the cursor is the voice position less that, wrapped,
    // and never moves back (D:0x10055ada..0x10055b14). These are those bytes as frames.
    uint64_t latencyFrames() const;
    // Whether the buffer still plays at `now` (DSBSTATUS_PLAYING): until the voice has read stopFrames() frames,
    // at the stream's rate from playStart. LEAP calls dsound's notification check after each processing pass
    // (D:0x10057970, the second entry of the buffer's callback table D:0x10002280); it reads the voice position
    // (D:0x100579c7) and signals P when P lies in [previous cursor, new cursor) (D:0x10057a0c..0x10057a3e), and
    // Sound.dll's thread wakes on the event and calls Stop at once (0x1000ba2c, 0x1000bad3). Not modelled: LEAP
    // moves the position a processing pass at a time, its passes paced by the audio device's period (typically
    // 10 ms) at a phase not tied to the game's clock, so on the PC the stop lands within about a pass either
    // side of this; and the thread's wake-up.
    bool playingAt(uint32_t now) const;
    // GetState (player vtbl+0x2c, 0x1000b570): -1 no buffer yet, 2 playing, 1 stopped.
    int state(uint32_t now) const;
    // How many bytes of the stream have played at `now` (for the mixer; a loop wraps at dataBytes).
    uint64_t playedBytes(uint32_t now) const;

    // --- What a play sounds like (the mixer plays these; see render/src/ig/sound_out.cpp) ---
    // The decoded frames one pass puts in the buffer: dataBytes / blockAlign. The segment fill (0x1000bb10)
    // reads up to +0x5c, Play's copy of vtbl+0x18's bytes (0x1000b3b7..0x1000b3bf; 0x1000bc27..0x1000bc89),
    // and a loop rewinds the decoder to 0 at +0x58, the same bytes (0x1000b3d2..0x1000b3d5,
    // 0x1000bb8a..0x1000bbf8): the frames past them (the ms rounding of lengthMs drops up to 1 ms of the
    // file) are never heard, and a loop's period is these.
    uint64_t passFrames() const;
    // A one-shot: the frames the voice reads before the thread stops the buffer. The cursor, a whole number of
    // frames behind the voice, must pass P: stopByte() / blockAlign + 1 + latencyFrames(). Those after
    // passFrames() are silence: the rest of a segment after the stream's end is memset to +0x68
    // (0x1000bce9..0x1000bd07), 0 for 16-bit samples (0x1000abfb), and the segments after it are filled the
    // same way, each about 14 segments before the voice reaches it (notification i refills segment i - 1).
    uint64_t stopFrames() const;
    // The linear gain the buffer's SetVolume(attenuation) gives the mixer: gainOf(attenuation).
    double amplitude() const { return gainOf(attenuation); }
    // dsound.dll's conversion (the reference SysWOW64 copy; D: its addresses). IDirectSoundBuffer::SetVolume
    // (D:0x1003dad0) refills the buffer's volume block (D:0x10024c14: the volume held to -10000..0), whose
    // factor comes from D:0x10022ec0: 0xffff for 0 and up; else k = (attenuation + 5) / 10 (IDIV, toward zero)
    // held to -964..-1 and the dword at D:0x10012aa0 + 4 * k, a table of 0.1 dB steps, floor(65536 * 10^(k / 200))
    // (every entry checked against the DLL), 0 at -964. The factor becomes a float gain by
    // (float)factor * (1 / 65535.0f) (D:0x10057c3c..0x10057c54). So the default voice (-1204) plays at -11.9 dB,
    // not 10^(-1204 / 2000)'s -12.04, and -9645 and below are silent. The host's pow cannot change a factor: the
    // nearest 65536 * 10^(k / 200) comes to an integer is 1.8e-7 of it (k = -105), far above a double's error.
    // dsound multiplies the gain into each output channel's row of the buffer's mix matrix (D:0x10057be0: the
    // factor times the channel's pan factor, 1.0 at pan 0, which a buffer without DSBCAPS_CTRLPAN keeps) and
    // hands the matrix to the audio engine (its +0x14 call), which scales the float samples by it; the speaker map
    // (D:0x10057d90 -> D:0x10067b0e) sends a stereo stream's channels to the front left and right at 1.0. The
    // engine's float mixing and output conversion are the system's; Nyanroid's mixer multiplies the same gain.
    static float gainOf(int32_t attenuation);

    // One sample as ov_read hands it to the buffer (libvorbisfile in Sound.dll, 0x10015e50 with word 2 and sgned
    // 1, the loops at 0x10015fc2..0x10015ff0 and 0x10016036..): FLD the float, FMUL 32768.0f (0x1002fb40; exact),
    // FSTP / FLD double, FISTP dword (round to nearest, ties to even, the threads' default control word), then
    // held to -32768..32767. A value FISTP cannot hold (2^31 and beyond either way, or NaN) stores the integer
    // indefinite 0x80000000, which the clamp makes -32768.
    static int16_t pcm16(float sample);
};

// Script.dll's sound object (operator new(0x1c); the constructors only zero +0x14, +0x15, +0x18 and
// +0x10, e.g. Hiver op 22 10022595..100225a0; +4, +8, +0xc are read only while a fade is on).
struct SoundObject {
    bool exists = false;          // its global pointer is set (see SoundState::objects)
    uint32_t fadeTarget = 0;      // +0x04: the fade's full volume
    uint32_t fadeStart = 0;       // +0x08: timeGetTime() when the fade started
    uint32_t fadeDuration = 0;    // +0x0c: ms (an unsigned DIV divisor)
    uint32_t volume = 0;          // +0x10: the volume Script.dll last set (0..100 scale)
    bool fadeIn = false;          // +0x14
    bool fadeOut = false;         // +0x15
    int channel = -1;             // +0x18: the Sound.dll handle, as the index of its stream; -1 = none
};

struct SoundState {
    // --- Called by other parts (keep these declarations; implement them in ops_sound.cpp) ---
    // Whether the voice object exists and has not finished playing (Sound.dll's state, on the clock).
    bool voicePlaying(const Game& game) const;
    // Stop and free the voice as op 2a does (Hiver FUN_10001000 on the voice object 0x10b2b4e4).
    void stopVoice(Game& game);
    // Stop and free the BGM as op 23 does.
    void stopBgm(Game& game);
    // The BGM object released and nothing else (op 01's replay path, Hiver 0x1001f813..0x1001f83f, Ete
    // 0x1001bfc2.., Automne 0x1001c432.., Printemps 0x1001c3e9..): handle+8, FUN_10001000, the global = 0.
    // The name, the "BGM on" byte and the percentage stay.
    void releaseBgm(Game& game);
    // Start a BGM as op 22 does (bgm/<name>.ogg).
    // (As the title, the credits and the music room do it, e.g. Hiver 10016a1a..10016aab: the volume is
    // the config BGM volume, not op 22's script percentage, and no name is recorded for a restore.)
    void playBgm(Game& game, const std::string& name, bool loop);
    // Start a sound effect in an SE slot as op 28 does (se/<name>.ogg).
    void playSe(Game& game, int slot, const std::string& name, bool loop);

    // --- More entry points for other parts (read in the DLLs; see ops_sound.cpp) ---
    // The voice object exists (Hiver DAT_10b2b4e4 != 0): the auto waits test this before voiceFinished.
    bool voiceObjectExists() const;
    // Hiver FUN_10015fb0: the voice's handle exists and reports stopped (GetState == 1). A voice whose
    // file failed to open (no handle) never finishes. Only meaningful while the voice object exists.
    bool voiceFinished(const Game& game) const;
    // The message window's voice replay (button 2): Hiver FUN_10025360, Printemps FUN_10020db0, Ete
    // FUN_10021090, Automne FUN_10021810: op 27's play without its catch-up and skip tests.
    void replayVoice(Game& game);
    // The backlog's voice replay of an entry's name (Hiver FUN_10002c10, Printemps, Ete and Automne
    // FUN_10002b50, from the backlog screen): the prefix slot of `name`, the voice stopped and freed,
    // then, unless config + 1 is 1 (Hiver 10002cdc, Printemps 0x1006fd59 / Ete 0x10073db9 / Automne
    // 0x10074e39 at 10002bfb), voice/<name>.ogg played once at the character's volume. The
    // interpreter's voice name is not touched.
    void playBacklogVoice(Game& game, const std::string& name);
    // memset(I+0x277, 0, 0x80) (Printemps I+0x2cf, 0x100 bytes), as the text part's line ends do (Hiver
    // 10028cae, 100295a0, 100296f3, 10029807, 10029ef2, 10029ff9, 1001f768, 1001b166): the name the
    // replay button, the backlog and a restore read. Op 27 is the buffer's only writer.
    void clearVoiceName(Game& game);
    // The voice name's own 0x80 bytes (Printemps 0x100) up to their first NUL, as the backlog copies them
    // (Hiver 1001f233..1001f27b) and window button 2 tests their first byte (100257a5). voiceName() reads
    // on into the next buffer as strlen would.
    std::string voiceNameField(const Game& game) const;
    // A system SE (menus, title, quit dialog) on the system object (Hiver 0x10b2b4d4, Printemps
    // 0x104a7190, Ete 0x10a42634, Automne 0x10a436d8): e.g. Hiver 10001a5c..10001b0f.
    void playSystemSe(Game& game, const std::string& name);
    // Stop and free one SE slot (as Hiver 100108dd..1001092f does for both).
    void stopSe(Game& game, int slot);
    // Stop and free the system SE object without starting another (state 7's pick, Hiver
    // 0x10028620..0x1002863d: FUN_10015d50, FUN_10001000, DAT_10b2b4d4 = 0).
    void stopSystemSe(Game& game);
    // A fade-out of the BGM object from `volume` over `ms` (Automne FUN_10013990, EAX = volume: +0x10 = +4 =
    // volume, +0xc = ms, fade-in 0, fade-out 1, +8 = timeGetTime()); the per-frame fade runs it. The helper
    // does not test the object (its caller does): without one the DLL would fault.
    void fadeOutBgm(Game& game, int32_t volume, uint32_t ms);
    // Hiver FUN_10015b10: BGM object +0x10 = volume and SetVolume (the music room uses it).
    void setBgmVolume(Game& game, int32_t volume);
    // The sound part of the restore after a catch-up or a load (Hiver FUN_1002ddc0 1002ddfb..1002e01b,
    // Printemps FUN_10028f80, Ete FUN_10029320, Automne FUN_10029ab0): the scene's rebuild runs it first.
    void restore(Game& game);
    // The sound share of FUN_1001cf00 (Hiver; Ete FUN_100198f0, Automne FUN_10019cf0, the sound stores of
    // Printemps FUN_10019db0): the voice freed and its name cleared, both SE slots freed with their names
    // and (Hiver) loop flags. Back-to-previous-choice runs it on its own.
    void clearScene(Game& game);
    // The sound fields of the interpreter reset (Hiver FUN_1001d470 and the FUN_1001cf00 it calls;
    // Printemps FUN_10019db0, Ete FUN_10019d60 / FUN_100198f0, Automne FUN_1001a160 / FUN_10019cf0):
    // clearScene() and FUN_1001d470's percentages, loop flag and ramps. Run through Registry::reset.
    void resetInterpreter(Game& game);
    // The boot-logo screen's constructor (state 0) zeroes the BGM, system SE, SE and unused pointers
    // without stopping or freeing them (Hiver 1000f23d..1000f255, Printemps 1000e438..1000e450, Ete
    // 1000e7e8..1000e800, Automne 1000ea18..1000ea30): their streams play on, held by no object.
    void dropObjects();

    // --- For Script.dll's own screens (step 6) ---
    // The system SE object exists (Hiver DAT_10b2b4d4 != 0, Printemps 0x104a7190, Ete 0x10a42634, Automne 0x10a436d8).
    bool systemSeExists() const;
    // Hiver FUN_10015d90 on the system SE object (the menus' "wait for the click sound", e.g. 1000d860..1000d86c,
    // 100101de..100101f2): its handle exists and GetState (handle+0xc) is 1. The older games test it inline. False
    // with no handle (a file that did not open never finishes) and with no object (some DLL callers test the
    // object first, 100101e3; those that do not, 1000d860, would fault: their callers must test systemSeExists).
    bool systemSeFinished(const Game& game) const;
    // A voice the screens play with their own volume (the voice view, the config screen's samples, the comic's
    // hotspots): the voice object stopped and freed, a new one, voice/<name>.ogg, Play once, +0x10 = volume and
    // SetVolume, as op 27's start (Hiver 10021c1d..10021c92) with the caller's volume. The interpreter's voice name
    // is not touched.
    void playVoice(Game& game, const std::string& name, int32_t volume);
    // The voice object's +0x10 = volume and SetVolume on its handle (the config screen's sliders and SETUP DEFAULT
    // on a sample that is still held, finished or not). Nothing without a voice object.
    void setVoiceVolume(Game& game, int32_t volume);
    // A character's voice volume as op 27 computes it: config + 0x18 + 4 * slot times the voice master (config +
    // 0x14) / 100 (Hiver 10021c64..10021c81), the slot from voiceSlotOf.
    int32_t characterVoiceVolume(const Game& game, uint32_t slot) const;
    // The character slot of a voice name, as op 27 finds it (Hiver 10021b23..10021b80; the prefix tables).
    uint32_t voiceSlotOf(Game& game, const std::string& name);
    // Op 27's start without its tests (the replay button's and the backlog's tail): a new voice object, voice/<name>
    // .ogg, Play once, the character's volume. The caller stops and frees the old voice first (stopVoice).
    void startCharacterVoice(Game& game, uint32_t slot, const std::string& name);
    // Stop and free any of the six objects (handle+8 when the handle is set, FUN_10001000, the global = 0: e.g. op
    // 22 10022552..1002257b). Nothing when it does not exist.
    void stopAndFreeObject(Game& game, SoundObject& object);
    // +0x10 is the caller's; this is SetVolume on the object's handle when it has one (handle+0x1c).
    void setHandleVolume(SoundObject& object, int32_t volume);

    // --- Sound.dll ---
    // The manager's entries by id (its map at +8).
    std::vector<SoundChannel> channels;
    // The ids whose last handle was destroyed, oldest first (the manager's list at +0x2c: release
    // 0x10002320 appends an id when its count reaches 0, a reopen of the path takes it out again,
    // 0x10001f63..0x10001fea). Past kCacheLimit entries the oldest is closed (0x100023a0..0x100024ca).
    std::vector<uint16_t> cache;
    static constexpr size_t kCacheLimit = 0x20;  // manager +0x28, set by its constructor (0x10001b2e)

    // --- Script.dll's object pointers, in their address order (every game keeps them adjacent) ---
    // 0 BGM          Hiver DAT_10b2b4d0 (Printemps DAT_104a718c, Ete DAT_10a42630, Automne DAT_10a436d4)
    // 1 system SE    0x10b2b4d4 (0x104a7190, 0x10a42634, 0x10a436d8): op 84's table base (slot -1)
    // 2, 3 SE slots  0x10b2b4d8, 0x10b2b4dc (0x104a7194, 0x10a42638, 0x10a436dc)
    // 4 (never set)  0x10b2b4e0: only cleared (1000f24f)
    // 5 voice        0x10b2b4e4 (DAT_104a71a0, DAT_10a42644, DAT_10a436e8)
    static constexpr size_t kBgm = 0, kSystemSe = 1, kSe0 = 2, kVoice = 5;
    std::array<SoundObject, 6> objects{};
    SoundObject& bgm() { return objects[kBgm]; }
    SoundObject& se(int slot) { return objects[kSe0 + slot]; }
    SoundObject& voice() { return objects[kVoice]; }

    // --- The interpreter's name buffers, one block in their memory order (memset + memcpy as the
    // handlers do, so a name longer than its buffer runs into the next one as in the DLL) ---
    // Hiver/Automne/Ete: BGM I+0x1f7 (0x80), voice I+0x277 (0x80), SE slot s I+0x2f7 + s*0x80 (0x80);
    // Hiver also the SE loop flags I+0x3f7 + s. Printemps: BGM I+0x1cf, voice I+0x2cf, SE I+0x3cf +
    // s*0x100, each 0x100 bytes. The block starts at the BGM name.
    std::array<uint8_t, 0x400> names{};
    // Up to the NUL; a name that overran the block reads on through the interpreter's next fields (the byte view).
    // `game.sound` is this object.
    std::string bgmName(Game& game) const;
    std::string voiceName(Game& game) const;
    std::string seName(Game& game, int slot) const;
    // Hiver only: I+0x3f7 + slot, op 28's / 2d's byte 3 (the restore relaunches a slot only if it is 1).
    // In the other games names[0x200] is part of an SE name: call this for Hiver only.
    uint8_t seLoopFlag(int slot) const { return names[0x200 + static_cast<size_t>(slot)]; }

    // --- Interpreter fields (Ete, Automne and Hiver; Printemps has none of the percentages) ---
    uint8_t bgmLoop = 1;          // I+0x1e1: op 22's byte 3 (ctor 1001b9ff = 1, reset 1001d5d7)
    int32_t bgmPercent = 100;     // I+0x1bc: the script BGM volume % (ctor 1001b9f3, reset 1001d521)
    int32_t bgmRampStart = 0;     // I+0x1c0 (ops bb/bc)
    int32_t bgmRampTarget = 0;    // I+0x1c4
    Stamp bgmRampTime;            // I+0x1c8: timeGetTime() at the ramp's start (late.hpp: no constructor or reset
                                  // store)
    uint8_t bgmRampMode = 0;      // I+0x1cc: 1 up (bc), 2 down (bb), 0 off
    int32_t sePercent = 100;      // I+0x1d0: the slot-1 SE volume % (ctor 1001b9f9, reset 1001d527)
    int32_t seRampStart = 0;      // I+0x1d4 (ops bd/be)
    int32_t seRampTarget = 0;     // I+0x1d8
    Stamp seRampTime;             // I+0x1dc (the same)
    uint8_t seRampMode = 0;       // I+0x1e0: 1 up (be), 2 down (bd)
    // Bytes only ever written in Script.dll (kept for saves): "BGM on" I+0x2598 (Printemps +0x26f4, Ete
    // +0x2574, Automne +0x2594) and "SE on" I+0x2599 (+0x26f5, +0x2575, +0x2595).
    // Late (late.hpp): no constructor or reset stores them; until their first store they hold the heap's bytes.
    Late<uint8_t> bgmOn;
    Late<uint8_t> seOn;
    // The fade/ramp durations, ms: BGM I+0x259c (Printemps +0x26f8, Ete +0x2578, Automne +0x2598; ops
    // 24, 25, bb, bc), SE I+0x25a0 (+0x26fc, +0x257c, +0x259c; ops 2c, 2d, bd, be).
    Late<uint32_t> bgmFadeTime;  // (late, as the two bytes)
    Late<uint32_t> seFadeTime;
    // Op 84's slot + 1, read as a signed byte by state 0x11: I+0x25a4 (+0x2700, +0x2580, +0x25a0).
    Late<uint8_t> waitSlot;  // (late, as the two bytes)
    // (Op 22's header copy, whose byte 3 op 25 reads as its loop flag, is the core's: Game::globals.)

    // --- Nyanroid ---
    // The voice prefix tables as found in the player's Script.dll (op 27's handler; tables.md 9, 17).
    // Each table's address and count; its entries are read as the run has left them (voiceSlot).
    struct VoicePrefixes {
        struct Table {
            uint32_t va = 0, count = 0;
        };
        bool loaded = false;
        Table main;  // compared when the op 36 flag is 0 (the only table before Hiver)
        Table alt;   // Hiver's 10-entry table, compared when the flag is set
        uint32_t defaultIndex = 0;      // the slot when no prefix matches
        size_t flagOffset = 0;          // the op 36 flag byte's config-block offset (Hiver)
    };
    VoicePrefixes prefixes;
};

// a * b / 100 as Script.dll computes its volumes: a 32-bit IMUL, then the signed division by 100 (0x51eb851f, SAR 5
// and the sign fix, e.g. op 22 100225ea..1002260c), which truncates toward zero.
int32_t volumePercent(int32_t a, int32_t b);

}  // namespace nyan::ig

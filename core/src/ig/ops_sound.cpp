// The sound part: BGM, sound effects and voices (ops 22..2d, 84, bb..be), the SE wait (state 0x11) and
// the per-frame fades and ramps UpdateFrame runs after the state machine. Traced in all four
// Script.dlls (private notes innocentgrey-trace/op_XX.md, vm.md, tables.md) and in plugin/Sound.dll,
// the same file in all four games (read here: CreateSoundInstance 0x100012a0, the handle's functions
// 0x10001520..0x100016f0, the manager 0x10001e80..0x100028a0, the DirectSound player 0x1000a8d0 and
// its notification thread 0x1000b9f0, the Ogg decoder 0x10009890). Script.dll addresses are Hiver's
// unless a game is named.
//
// Headless: a sound is state. Each Sound.dll stream (SoundChannel) keeps its file, loop flag, volume,
// start time and its length from the Ogg file, so whether it still plays is known on the virtual
// clock; the session plays the streams through the mixer (render/src/ig/sound_out.cpp). The opcodes'
// statuses are at their registrations (the end of the file).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <optional>

#include "nyan/common/error.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/interp_bytes.hpp"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace nyan::ig {

namespace {

using states::Run;

// --- Per-game constants ---

// The path builders' strings "bgm/", ".ogg", "se/", "voice/", read from the player's Script.dll
// (Hiver 0x1006f900/0x1006f908/0x1006f910/0x1006f914; op_22.md, op_27.md, op_28.md).
struct PathStrings {
    uint32_t bgm, ogg, se, voice;
};
PathStrings pathStrings(Volume v) {
    switch (v) {
    case Volume::Printemps: return {0x1006448c, 0x10064494, 0x1006449c, 0x100644a0};
    case Volume::Ete: return {0x100685f4, 0x100685fc, 0x10068604, 0x10068608};
    case Volume::Automne: return {0x10069568, 0x10069570, 0x10069578, 0x1006957c};
    case Volume::Hiver: break;
    }
    return {0x1006f900, 0x1006f908, 0x1006f910, 0x1006f914};
}

// Op 27's handler, where the voice prefix tables are found (Printemps FUN_1001e1e0, Ete FUN_1001e040,
// Automne FUN_1001e6d0, Hiver FUN_10021ab0).
uint32_t voiceHandler(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x1001e1e0;
    case Volume::Ete: return 0x1001e040;
    case Volume::Automne: return 0x1001e6d0;
    case Volume::Hiver: break;
    }
    return 0x10021ab0;
}

// The config block's address (game.hpp), to turn an absolute operand into a config offset.
uint32_t configAddress(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x1006fd58;
    case Volume::Ete: return 0x10073db8;
    case Volume::Automne: return 0x10074e38;
    case Volume::Hiver: break;
    }
    return 0x1007afb8;
}

// Where the names sit in SoundState::names (see state_sound.hpp): each buffer's size (the memset),
// the voice and SE offsets, the modelled block's size, and the block's I offset.
struct NameLayout {
    size_t buffer, voice, se, size;
    uint32_t base;
};
NameLayout nameLayout(Volume v) {
    if (v == Volume::Printemps) return {0x100, 0x100, 0x200, 0x400, 0x1cf};  // I+0x1cf, +0x2cf, +0x3cf
    return {0x80, 0x80, 0x100, size_t{v == Volume::Hiver ? 0x202u : 0x200u}, 0x1f7};  // I+0x1f7, +0x277, +0x2f7
}
size_t seNameOffset(Volume v, int slot) {
    const NameLayout l = nameLayout(v);
    return l.se + static_cast<size_t>(slot) * l.buffer;
}

// The config block's dwords, at the same offsets in all four games: BGM +0xc (Hiver DAT_1007afc4,
// Printemps DAT_1006fd64, Ete DAT_10073dc4, Automne DAT_10074e44), SE +0x10 (DAT_1007afc8, ...fd68,
// ...3dc8, ...4e48), voice master +0x14 (DAT_1007afcc), the per-character voice volumes +0x18 + 4 * slot
// (0x1007afd0). The config reset puts 30, 50, 50 and 50 (game.cpp).
// C (Nyanroid's check): the offsets are constants and a voice slot of at most 10 (0x40), inside the block.
int32_t configDword(Game& g, size_t offset) {
    if (offset + 4 > g.config().size()) fail(g.where() + ": config dword past the block");
    return static_cast<int32_t>(readLE32(&g.config()[offset]));
}
int32_t bgmConfig(Game& g) { return configDword(g, 0x0c); }
int32_t seConfig(Game& g) { return configDword(g, 0x10); }

// a * b / 100 as the handlers compute it: a 32-bit IMUL, then the signed division by 100 through
// 0x51eb851f, SAR 5 and the sign fix (e.g. op 22 100225ea..1002260c), which truncates toward zero.
int32_t percentOf(int32_t a, int32_t b) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)) / 100;
}

// Sound.dll's player SetVolume (vtbl+0x38, 0x1000b6c0) as a table of its 101 results. The argument is
// clamped to 0..100 with signed compares (0x1000b6fe..0x1000b73a); FILD, FDIV by 100.0 (0x1000b73d..0x1000b746);
// the CRT's _CIlog10 (0x1002c940); FMUL 20.0, FMUL 100.0 (0x10036060, 0x10036068), FSTP double
// (0x1000b751..0x1000b75d); 0 when that is zero, positive or NaN (FCOMP / TEST AH,0x41, 0x1000b760..0x1000b777),
// -10000 below -10000 (FCOMP / TEST AH,5 / JP, 0x1000b779..0x1000b7b6); _ftol2_sse truncates toward zero
// (0x1002c850: CVTTSD2SI once SSE2 is found, 0x100121a7; else FISTP corrected toward zero) and
// IDirectSoundBuffer::SetVolume gets it (vtbl+0x3c, 0x1000b7ef).
// _CIlog10 takes Intel's SSE2 routine (0x1002ca50..0x1002cbc5) when the CRT found SSE2 (0x1004a114, set by
// 0x10016d0c) and the MXCSR and x87 exception masks are all set (0x1002c94c..0x1002c974); else the x87 FYL2X
// (0x1002c9bf). log10(0) goes to the error path (0x1002cc2b: -inf, error 8, which ___libm_error_support at
// 0x10016a55 leaves unchanged), so 0 gives -10000. The table was computed from that routine transcribed instruction
// for instruction with its own tables (the DLL's .rdata 0x10036080..0x10036990), for the thread's control word
// 0x27f; the same 101 values come out with the x87 precision at 24 or 64 bits (D3D9's FPU change, which happens
// on the thread that made the device, not on Himorogi's script thread that calls this) and with the x87 FYL2X
// path, and from glibc's log10 (Intel's routine differs from it by one ulp at 15 inputs, never across an integer:
// apart from the exact -4000, -2000 and 0 of 1, 10 and 100, the nearest any x comes to an integer is 0.0031, at
// 86). So the table holds whatever the CPU and the control word.
constexpr int16_t kAttenuation[101] = {
    -10000, -4000, -3397, -3045, -2795, -2602, -2443, -2309, -2193, -2091, -2000, -1917, -1841, -1772, -1707,
    -1647,  -1591, -1539, -1489, -1442, -1397, -1355, -1315, -1276, -1239, -1204, -1170, -1137, -1105, -1075,
    -1045,  -1017, -989,  -962,  -937,  -911,  -887,  -863,  -840,  -817,  -795,  -774,  -753,  -733,  -713,
    -693,   -674,  -655,  -637,  -619,  -602,  -584,  -567,  -551,  -535,  -519,  -503,  -488,  -473,  -458,
    -443,   -429,  -415,  -401,  -387,  -374,  -360,  -347,  -334,  -322,  -309,  -297,  -285,  -273,  -261,
    -249,   -238,  -227,  -215,  -204,  -193,  -183,  -172,  -161,  -151,  -141,  -131,  -120,  -111,  -101,
    -91,    -81,   -72,   -63,   -53,   -44,   -35,   -26,   -17,   -8,    0};

}  // namespace

int32_t SoundChannel::attenuationOf(int32_t volume) { return kAttenuation[std::clamp(volume, 0, 100)]; }

namespace {

bool equalsIgnoreCase(const std::string& a, const std::string& b) {
    // _stricmp in the C locale folds A..Z.
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        auto lower = [](unsigned char c) { return c >= 'A' && c <= 'Z' ? static_cast<unsigned char>(c + 32) : c; };
        if (lower(static_cast<unsigned char>(a[i])) != lower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

// --- Sound.dll ---

// The Ogg decoder's open (0x100099e0) and the player's set-up (0x1000aae0), as numbers.
// The sample count: Sound.dll takes libvorbisfile's ov_pcm_total(-1) (0x10009c64), which for one
// logical stream is the last granule position less the first page's starting granule; stb_vorbis's
// stream length is the last granule position. They agree on every bgm, se and voice file of the four
// games (all single-stream, stereo, 44100 Hz, all starting at granule 0: checked file by file against
// libvorbisfile); a file starting elsewhere, or a chained file, would differ, and none exists.
// A file that opens and does not decode is not an error in the DLL: ov_open_callbacks (0x10014260) or
// ov_seekable (0x10014e30) failing makes the decoder's open throw into its own catch (0x10009cae), the
// manager deletes the decoder (0x100022aa..0x10002301) and CreateSoundInstance returns 0
// (0x10001301..0x10001319): the sound is silently absent and nothing stops. It is recorded as a warning
// (Diagnostics::warnings), which ends nothing.
struct OggFacts {
    bool vorbis = false;
    stb_vorbis_info info{};
    uint32_t samples = 0;
};
OggFacts oggFacts(const Bytes& data) {
    OggFacts f;
    int err = 0;
    stb_vorbis* vorbis = stb_vorbis_open_memory(data.data(), static_cast<int>(data.size()), &err, nullptr);
    if (!vorbis) return f;
    f.vorbis = true;
    f.info = stb_vorbis_get_info(vorbis);
    f.samples = stb_vorbis_stream_length_in_samples(vorbis);
    stb_vorbis_close(vorbis);
    return f;
}

bool readOgg(Game& g, const std::string& path, const RandomAccessFile& file, SoundChannel& c) {
    // (Read ahead: the bytes are in memory and looked over already, GameFiles::prefetch.)
    const HeldFile* held = dynamic_cast<const HeldFile*>(&file);
    std::shared_ptr<const Bytes> data;
    try {
        data = held ? held->bytes() : std::make_shared<const Bytes>(file.readAll());
    } catch (const std::exception& e) {
        g.diagnostics().warnings.push_back(path + ": unreadable (" + e.what() + "); Sound.dll makes no sound");
        return false;
    }
    const OggFacts f = held && held->facts() ? *static_cast<const OggFacts*>(held->facts().get()) : oggFacts(*data);
    if (!f.vorbis) {
        g.diagnostics().warnings.push_back(path + ": not an Ogg Vorbis stream; Sound.dll makes no sound");
        return false;
    }
    const stb_vorbis_info& info = f.info;
    const uint32_t samples = f.samples;
    c.data = std::move(data);  // the decoder's buffer (+4)

    c.rate = info.sample_rate;
    c.channels = static_cast<uint16_t>(info.channels);
    c.blockAlign = static_cast<uint16_t>(c.channels * 2);  // 0x10009bfb: channels << 1, 16-bit samples
    c.bytesPerSecond = c.rate * c.blockAlign;              // 0x10009c2f
    // A zero rate would give the length -1 (0x10009fbb) and a buffer the player cannot make; stb_vorbis
    // refuses such a header already (VORBIS_invalid_setup), so this only guards the divisions below.
    if (c.bytesPerSecond == 0) return false;
    // +0x330 = pcm total * blockAlign (32-bit IMUL, 0x10009c7e), then to ms (0x10009f90: * 1000 / rate
    // in 64 bits, the low dword kept).
    const uint32_t pcmBytes = samples * c.blockAlign;
    c.lengthMs = static_cast<uint32_t>(uint64_t{pcmBytes} * 1000 / c.bytesPerSecond);
    // vtbl+0x18: back to bytes (0x1000a02e..0x1000a053) rounded down to a whole sample (0x1000a063..0x1000a06c).
    c.dataBytes = static_cast<uint32_t>(uint64_t{c.lengthMs} * c.bytesPerSecond / 1000) &
                  ~static_cast<uint32_t>(c.blockAlign - 1);
    // The segment: (rate * 3 * blockAlign) >> 4, rounded up to blockAlign (0x1000abfe..0x1000ac32).
    uint32_t segment = (c.rate * 3 * c.blockAlign) >> 4;
    if (const uint32_t rem = segment % c.blockAlign) segment += c.blockAlign - rem;
    c.segmentBytes = segment;
    return true;
}

// CreateSoundInstance (0x100012a0): a handle on the manager's stream for `path` (the stream's index),
// or -1 for the 0 it returns when the file does not open.
int createSound(Game& g, SoundState& s, const std::string& path) {
    // The manager (0x10001e80) looks the path up among its entries first, cached ones included
    // (0x10001eca..0x10001f28, wcsncmp over 0x80 characters), and takes one more reference
    // (0x10001f2e..0x10001f50); a cached entry leaves the cache (0x10001f63..0x10001fea). Only one
    // entry per path can exist (a new one is made only when none matches).
    const std::string key = path.substr(0, 0x80);
    for (size_t i = 0; i < s.channels.size(); ++i) {
        SoundChannel& c = s.channels[i];
        if (!c.open || c.path.substr(0, 0x80) != key) continue;
        ++c.refs;
        s.cache.erase(std::remove(s.cache.begin(), s.cache.end(), static_cast<uint16_t>(i)), s.cache.end());
        return static_cast<int>(i);
    }
    // Otherwise a decoder by the extension (".ogg": 0x10002072..0x100020d6) opens the file with
    // Himorogi OpenStream(path, 1) and reads it whole (0x10009a29); a failure frees it and
    // CreateSoundInstance returns 0 (0x10002141..0x10002157, 0x10001301..0x10001319). The manager never
    // keeps a failed open, so the next call tries the file again.
    auto file = g.open(path);
    if (!file) return -1;
    SoundChannel c;
    c.path = path;
    if (!readOgg(g, path, *file, c)) return -1;
    c.open = true;
    c.refs = 1;  // 0x10002218..0x10002249: the new entry, one reference
    // Its id: the lowest one not in the map (0x1000215d..0x100021ac).
    size_t id = 0;
    while (id < s.channels.size() && s.channels[id].open) ++id;
    if (id == s.channels.size()) s.channels.push_back(std::move(c));
    else s.channels[id] = std::move(c);
    return static_cast<int>(id);
}

// handle+8 (0x10001570 -> manager 0x10002600): stops the buffer if it plays (GetState == 2,
// 0x10002655..0x10002678).
void stopSound(Game& g, SoundState& s, int ch) {
    SoundChannel& c = s.channels[static_cast<size_t>(ch)];
    if (c.state(g.now()) != 2) return;
    c.playing = false;
    if (g.tracing()) g.trace("sound: stop " + c.path);
}

// DestroySoundInstance (0x100013c0 -> 0x10001490): handle+8, then the manager's release (0x10002320):
// one reference less (0x1000236a..0x1000237b); at 0 the id joins the cache (0x10002385..0x10002395);
// while the cache holds more than 0x20 ids, the oldest entry is closed, its decoder and player deleted
// and its id erased (0x1000239a..0x100024ca). A later open of that path reads the file again.
void destroySound(Game& g, SoundState& s, int ch) {
    stopSound(g, s, ch);
    SoundChannel& c = s.channels[static_cast<size_t>(ch)];
    if (!c.open || c.refs == 0) return;  // a live handle always holds a reference
    if (--c.refs == 0) s.cache.push_back(static_cast<uint16_t>(ch));
    while (s.cache.size() > SoundState::kCacheLimit) {
        s.channels[s.cache.front()] = SoundChannel{};
        s.cache.erase(s.cache.begin());
    }
}

// handle+4 (0x10001530 -> manager 0x100024e0): the first play makes the DirectSound buffer (player
// vtbl+4, 0x1000256b..0x100025b2); then only a stopped buffer plays (GetState == 1,
// 0x100025b4..0x100025d6), and Play (0x1000b300) rewinds the decoder and the buffer to the start, and
// loops for ever when asked (+0x60 = -1, 0x1000b3d8..0x1000b3e3).
void playSound(Game& g, SoundState& s, int ch, bool loop) {
    SoundChannel& c = s.channels[static_cast<size_t>(ch)];
    if (!c.created) {
        // The set-up (0x1000aae0) asks CreateSoundBuffer (0x1000ac75) for a WAVEFORMATEXTENSIBLE of the file's
        // channel count with dwChannelMask 3 (0x1000abb8). dsound.dll refuses 3 or more channels whose mask has
        // fewer bits set (D:0x100552d3, E_INVALIDARG); the set-up returns 1 (0x1000ac7e..0x1000ac94) and the
        // manager returns before Play (0x100025ac..0x100025b2). Every play tries again: no buffer, no sound,
        // GetState -1 for ever. (One channel: see sound_out.cpp.)
        if (c.channels > 2) return;
        c.created = true;
    }
    if (c.state(g.now()) != 1) return;
    c.playing = true;
    c.loop = loop;
    c.playStart = g.now();
    if (g.tracing()) g.trace("sound: play " + c.path + (loop ? " loop" : ""));
}

// handle+0x1c (0x10001680 -> 0x10002770 -> player vtbl+0x38, 0x1000b6c0): nothing before the buffer
// exists (0x1000b6eb..0x1000b6f9).
void setSoundVolume(SoundState& s, int ch, int32_t volume) {
    SoundChannel& c = s.channels[static_cast<size_t>(ch)];
    if (!c.created) return;
    c.volume = std::clamp(volume, 0, 100);
    c.attenuation = SoundChannel::attenuationOf(volume);
}

// --- Script.dll's sound objects ---

// operator new(0x1c) and the stores after it (+0x15, +0x14, +0x18, +0x10 = 0).
void newObject(SoundObject& o) {
    o = SoundObject{};
    o.exists = true;
}

// FUN_10001000 (Automne, Hiver; FUN_100017f0 in Printemps, Ete): if the handle is set, handle+8,
// DestroySound and +0x18 = 0; then the object is freed (its global is cleared by the caller).
void freeObject(Game& g, SoundState& s, SoundObject& o) {
    if (o.channel >= 0) {
        stopSound(g, s, o.channel);
        destroySound(g, s, o.channel);
    }
    o = SoundObject{};
}

// What every caller does before replacing an object (e.g. op 22 10022552..1002257b): if the object
// exists, handle+8 on its handle, then FUN_10001000, then the global = 0.
void stopAndFree(Game& g, SoundState& s, SoundObject& o) {
    if (!o.exists) return;
    if (o.channel >= 0) stopSound(g, s, o.channel);
    freeObject(g, s, o);
}

// The path builders + CreateSound: BGM FUN_10015970 (Printemps FUN_100135a0, Ete FUN_100135e0,
// Automne FUN_10013810), SE FUN_10015bd0 (FUN_100137c0, FUN_10013870, FUN_10013a60), voice
// FUN_10015e30 (FUN_10013a00, FUN_10013ab0, FUN_10013ca0): prefix + the name up to its NUL + ".ogg";
// a handle already on the object is stopped and destroyed; CreateSound's handle (0 when the file did
// not open) goes to +0x18.
void loadObject(Game& g, SoundState& s, SoundObject& o, uint32_t prefix, const std::string& name) {
    const std::string path = g.dllString(prefix) + name + g.dllString(pathStrings(g.volume()).ogg);
    if (o.channel >= 0) {
        stopSound(g, s, o.channel);
        destroySound(g, s, o.channel);
        o.channel = -1;
    }
    o.channel = createSound(g, s, path);
}

// handle+4 and handle+0x1c through an object: each call is skipped when the handle is 0.
void playObject(Game& g, SoundState& s, SoundObject& o, bool loop) {
    if (o.channel >= 0) playSound(g, s, o.channel, loop);
}
void setObjectVolume(SoundState& s, SoundObject& o, int32_t volume) {
    if (o.channel >= 0) setSoundVolume(s, o.channel, volume);
}

// --- The interpreter's names ---

// memset(buffer, 0, size), then memcpy(buffer, the instruction's string, its length byte: up to 255 bytes, no
// bound; e.g. op 28 10021f87..10021fc6). A string longer than the buffer runs into the next name as in the DLL, and
// past the block (Hiver, Automne, Ete: an SE slot 1 name longer than the block's rest, 0x80 bytes, Hiver's 0x82 with
// its loop flags; up to I+0x475) over the interpreter's next fields, the map flags. Every byte is stored through the
// byte view (interp_bytes.hpp), so the overrun changes them as the PC's does (exact there; a byte the view could not
// place would stop the copy with its class, the error and state 6). Printemps' block (0x400 bytes) holds any such
// copy. No shipped name is longer than its buffer.
void setName(Game& g, SoundState& s, size_t offset, const std::string& bytes) {
    const NameLayout l = nameLayout(g.volume());
    std::fill_n(s.names.begin() + static_cast<std::ptrdiff_t>(offset), l.buffer, uint8_t{0});
    if (offset + bytes.size() <= l.size) {
        std::copy(bytes.begin(), bytes.end(), s.names.begin() + static_cast<std::ptrdiff_t>(offset));
        return;
    }
    storeInterpBytes(g, l.base + static_cast<uint32_t>(offset), std::vector<uint8_t>(bytes.begin(), bytes.end()),
                     "a sound name's copy");
}

void clearName(Game& g, SoundState& s, size_t offset) {
    std::fill_n(s.names.begin() + static_cast<std::ptrdiff_t>(offset), nameLayout(g.volume()).buffer, uint8_t{0});
}

// The name as the loaders take it: up to its NUL (strlen, e.g. 10015c2f..10015c3b), past the block (a name that
// overran it, setName) on through the interpreter's next fields as the byte view holds them (a byte it does not know:
// the error and state 6 with its class).
std::string nameAt(Game& g, size_t offset) {
    const NameLayout l = nameLayout(g.volume());
    const SoundState& s = g.sound;
    std::string out;
    size_t i = offset;
    for (; i < l.size && s.names[i] != 0; ++i) out += static_cast<char>(s.names[i]);
    if (i < l.size) return out;
    for (uint32_t o = l.base + static_cast<uint32_t>(i);; ++o) {
        const uint8_t b = readInterpByte(g, o, "a sound name's strlen");
        if (b == 0) return out;
        out += static_cast<char>(b);
    }
}

// --- Voices ---

// The prefix tables, found in op 27's handler as tables.md 17 describes (rule PREFIX): a
// MOV r32,[idx*4 + table] (8B /r, ModRM mod 00 rm 100, SIB scale 4 base 101), a CALL _stricmp within
// 16 bytes, then CMP idx,imm8 (83 F8+idx) within 24 bytes giving the entries compared; a MOV idx,imm32
// (B8+idx) within 8 bytes after a loop's CMP is the slot when nothing matches (the index register is
// the SIB's, so the SIB byte BD of Hiver's second load right after the first loop is not taken for
// it). Hiver has two tables and picks one with CMP byte [op 36 flag 0],reg8 / JZ (38 /r mod 00 rm 101,
// 74 rel8): the JZ target is the flag-0 loop. Printemps 1001e270 (8, default 8 at 1001e28f), Ete
// 1001e0d0 (8, 8 at 1001e0ef), Automne 1001e760 (8, 8 at 1001e77f), Hiver 10021b40 (10) and 10021b61
// (8), default 10 (10021b80), flag 0x1008ba60 (10021b2f). Checked on the four DLLs with a scratch copy
// of this scan.
SoundState::VoicePrefixes& voicePrefixes(Game& g, SoundState& s) {
    SoundState::VoicePrefixes& p = s.prefixes;
    if (p.loaded) return p;
    p.loaded = true;
    const auto& dll = g.files().scriptDll();
    if (!dll) return p;
    const uint32_t start = voiceHandler(g.volume());
    std::array<uint8_t, 0x100> code{};
    for (size_t i = 0; i < code.size(); ++i) code[i] = dll->read8(start + static_cast<uint32_t>(i)).value_or(0);
    auto dword = [&](size_t at) { return readLE32(&code[at]); };

    struct Found {
        uint32_t at, table, count;
    };
    std::vector<Found> found;
    for (size_t a = 0; a + 7 <= code.size();) {
        if (code[a] == 0x8b && (code[a + 1] & 0xc7) == 0x04 && (code[a + 2] & 0xc7) == 0x85) {
            const uint8_t idx = (code[a + 2] >> 3) & 7;  // the SIB's index register
            size_t call = 0, cmp = 0;
            for (size_t c = a + 7; c < a + 7 + 16 && c + 5 <= code.size() && !call; ++c)
                if (code[c] == 0xe8) call = c;
            for (size_t d = call + 5; call && d < call + 5 + 24 && d + 3 <= code.size() && !cmp; ++d)
                if (code[d] == 0x83 && code[d + 1] == 0xf8 + idx) cmp = d;
            if (cmp) {
                found.push_back({start + static_cast<uint32_t>(a), dword(a + 3), code[cmp + 2]});
                for (size_t e = cmp + 3; e < cmp + 3 + 8 && e + 5 <= code.size(); ++e) {
                    if (code[e] == 0xb8 + idx) {
                        p.defaultIndex = dword(e + 1);
                        break;
                    }
                }
                a = cmp + 3;
                continue;
            }
        }
        ++a;
    }
    auto readTable = [&](const Found& f) { return SoundState::VoicePrefixes::Table{f.table, f.count}; };
    bool ok = found.size() == 1;
    if (found.size() == 1) {
        p.main = readTable(found[0]);
    } else if (found.size() == 2) {
        // Hiver: the flag test; its JZ goes to the loop used while the flag is 0.
        for (size_t a = 0; a + 8 <= code.size() && !ok; ++a) {
            if (code[a] == 0x38 && (code[a + 1] & 0xc7) == 0x05 && code[a + 6] == 0x74) {
                const uint32_t flagZero =
                    start + static_cast<uint32_t>(a) + 8 + static_cast<uint32_t>(static_cast<int8_t>(code[a + 7]));
                const size_t zero = found[0].at == flagZero ? 0 : found[1].at == flagZero ? 1 : 2;
                if (zero == 2) break;
                p.flagOffset = dword(a + 2) - configAddress(g.volume());
                p.main = readTable(found[zero]);
                p.alt = readTable(found[1 - zero]);
                ok = true;
            }
        }
    }
    // C (Nyanroid's check): the scan's pattern holds in the four installed DLLs; another DLL is not one of the games.
    if (!ok) g.diagnostics().errors.push_back("plugin/Script.dll: op 27's voice prefix tables were not found");
    return p;
}

// The character slot of a voice name: the name's first dword with its fourth byte zeroed
// (10021b23..10021b2b), _stricmp'd against the table (10021b40..10021b80).
uint32_t voiceSlot(Game& g, SoundState& s, const std::string& name) {
    const SoundState::VoicePrefixes& p = voicePrefixes(g, s);
    const std::string key = name.substr(0, 3);
    const bool alt = p.alt.count != 0 && g.configByte(p.flagOffset) != 0;
    const SoundState::VoicePrefixes::Table& table = alt ? p.alt : p.main;
    for (uint32_t i = 0; i < table.count; ++i) {
        // Each entry as the run has left it (globals.hpp liveTablePointer). One a store of the script's made NULL is
        // _stricmp's invalid parameter (sh 10051623..10051638: _invalid_parameter, no handler set: __invoke_watson
        // ends the process); 1..0xffff its compare's access violation.
        const uint32_t entry = table.va + 4 * i;
        const uint32_t ptr = liveTablePointer(g, entry).value_or(0);
        if (ptr < 0x10000) {
            char at[16];
            std::snprintf(at, sizeof at, "0x%08x", entry);
            g.crash("op 27's voice prefix entry at " + std::string(at) + " is " + std::to_string(ptr) +
                    " since a store of the script's: _stricmp " +
                    (ptr == 0 ? "takes it as an invalid parameter, and __invoke_watson ends the process"
                              : "reads it, an access violation"));
        }
        if (equalsIgnoreCase(key, g.dllString(ptr))) return i;
    }
    return p.defaultIndex;
}

// Op 27 after the skip test, and the voice replays' tails (10021c1d..10021c92, 1002542c..100254a6,
// the backlog's 10002ce9..10002d6a): a new object, voice/<name>.ogg, Play once, volume = the
// character's volume * master / 100 (config +0x18 + 4 * slot, +0x14), stored at +0x10.
void startVoice(Game& g, SoundState& s, uint32_t slot, const std::string& name) {
    SoundObject& o = s.voice();
    newObject(o);
    loadObject(g, s, o, pathStrings(g.volume()).voice, name);
    playObject(g, s, o, false);
    const int32_t volume = percentOf(configDword(g, 0x18 + 4 * size_t{slot}), configDword(g, 0x14));
    o.volume = static_cast<uint32_t>(volume);
    setObjectVolume(s, o, volume);
}

// --- BGM and SE starts ---

// Stop and free the BGM, a new object, bgm/<name>.ogg, Play(loop), +0x10 = volume and SetVolume
// (op 22 10022552..1002261d, op 25 10022756..100227d5, the restore 1002ddfb..1002dedc, the credits
// 10016a1a..10016aab).
void startBgm(Game& g, SoundState& s, const std::string& name, bool loop, int32_t volume) {
    SoundObject& o = s.bgm();
    stopAndFree(g, s, o);
    newObject(o);
    loadObject(g, s, o, pathStrings(g.volume()).bgm, name);
    playObject(g, s, o, loop);
    o.volume = static_cast<uint32_t>(volume);
    setObjectVolume(s, o, volume);
}

// Op 28 after its catch-up test (10022016..100220ea): stop and free the slot, a new object,
// se/<name>.ogg, Play(loop), +0x10 = the config SE volume and SetVolume.
void startSe(Game& g, SoundState& s, int slot, bool loop, int32_t volume) {
    SoundObject& o = s.se(slot);
    stopAndFree(g, s, o);
    newObject(o);
    loadObject(g, s, o, pathStrings(g.volume()).se, s.seName(g, slot));
    playObject(g, s, o, loop);
    o.volume = static_cast<uint32_t>(volume);
    setObjectVolume(s, o, volume);
}

// --- Faults and errors ---

// The handlers index their two-entry arrays with no check (op 28 10022019, op 29 10022141): another slot reads and
// writes the globals beside the two SE pointers (0x10b2b4d8 + 4 * slot: the BGM's, the system SE's, the pointer at
// 0x10b2b4e0, the voice's, then the input and state globals) and the interpreter fields beside the SE names.
// B (memory the binaries do not settle): whether the pointer read there is NULL, an object or another global's
// value, and what the stop and free call through, is the run's own; the PC may crash or run on with those fields
// overwritten. The scripts use 0 and 1 only (op_28.md, op_29.md): Nyanroid's error and state 6.
bool badSlot(Game& g, int slot) {
    if (slot == 0 || slot == 1) return false;
    g.diagnostics().errors.push_back(g.where() + ": SE slot " + std::to_string(slot) +
                                     " is outside the two the DLL has");
    g.setState(states::Halt);
    return true;
}

// The unsigned DIVs of the per-frame fades and ramps, per game: the BGM fade-in / fade-out (FUN_10015b30), the SE's
// (FUN_10015db0), the BGM ramp up / down and the SE ramp up / down (Printemps has no ramps).
struct DivSites {
    uint32_t bgmIn, bgmOut, seIn, seOut, bgmUp, bgmDown, seUp, seDown;
};
DivSites divSites(Volume v) {
    switch (v) {
    case Volume::Printemps: return {0x1001373e, 0x10013778, 0x1001399a, 0x100139d4, 0, 0, 0, 0};
    case Volume::Ete:
        return {0x100137be, 0x100137f8, 0x10013a4a, 0x10013a84, 0x1002e065, 0x1002e0f5, 0x1002e185, 0x1002e215};
    case Volume::Automne:
        return {0x100139de, 0x10013a18, 0x10013c3a, 0x10013c74, 0x1002e1f5, 0x1002e285, 0x1002e315, 0x1002e3a5};
    case Volume::Hiver: break;
    }
    return {0x10015b4e, 0x10015b88, 0x10015dca, 0x10015e04, 0x100332b5, 0x10033345, 0x100333d5, 0x10033465};
}

// A: an unsigned DIV by a zero duration in a fade or ramp is an integer-divide fault (#DE) for every input that gets
// there (the DIV runs whenever the fade's flag or the ramp's mode is set). It is in UpdateFrame's tail on Himorogi's
// frame thread, where nothing catches it (no try block, no filter, no vectored handler): the process ends. The
// scripts never use 0 (op_24.md, op_bb.md).
[[noreturn]] void divideFault(Game& g, const char* what, uint32_t at) {
    char a[16];
    std::snprintf(a, sizeof a, "0x%08x", at);
    g.crash(std::string(what) + " divides by a zero duration: the DIV at " + a + " faults (#DE): the game ends");
}

// --- The per-frame work after the state machine ---

// FUN_10015b30 (the BGM object) and FUN_10015db0 (each SE slot), one code in all four games (Printemps
// FUN_10013720 / FUN_10013980, Ete FUN_100137a0 / FUN_10013a30, Automne FUN_100139c0 / FUN_10013c20).
// v = (now - start) * full / duration: a 32-bit IMUL and an unsigned DIV; the end test is signed.
void fadeObject(Game& g, SoundState& s, SoundObject& o) {
    const DivSites at = divSites(g.volume());
    const bool bgm = &o == &s.bgm();
    if (o.fadeIn) {  // 10015b37
        if (o.fadeDuration == 0) divideFault(g, "a fade-in", bgm ? at.bgmIn : at.seIn);
        const uint32_t full = o.fadeTarget;
        uint32_t v = (g.now() - o.fadeStart) * full / o.fadeDuration;  // 10015b3d..10015b4e
        if (static_cast<int32_t>(v) > static_cast<int32_t>(full)) {  // 10015b51..10015b5a
            o.volume = full;
            v = full;
            o.fadeIn = false;
        }
        setObjectVolume(s, o, static_cast<int32_t>(v));  // 10015b5e..10015b6a
        return;
    }
    if (o.fadeOut) {  // 10015b71
        if (o.fadeDuration == 0) divideFault(g, "a fade-out", bgm ? at.bgmOut : at.seOut);
        const uint32_t full = o.volume;
        uint32_t v = (g.now() - o.fadeStart) * full / o.fadeDuration;  // 10015b77..10015b88
        if (static_cast<int32_t>(v) > static_cast<int32_t>(full)) {  // 10015b8b..10015b91
            v = full;
            o.fadeOut = false;
        }
        // The volume reaches 0 and the sound plays on, silent: nothing here stops it.
        setObjectVolume(s, o, static_cast<int32_t>(full - v));  // 10015b95..10015ba3
    }
}

// The script percentage ramps: BGM up FUN_10033290 / down FUN_10033320 (Ete FUN_1002e040 / FUN_1002e0d0,
// Automne FUN_1002e1d0 / FUN_1002e260), SE slot 1 up FUN_100333b0 / down FUN_10033440 (Ete FUN_1002e160
// / FUN_1002e1f0, Automne FUN_1002e2f0 / FUN_1002e380). Up: start + (now - t0) * (target - start) /
// time; down: start - (now - t0) * (start - target) / time; a 32-bit IMUL and an unsigned DIV, the
// end test signed (up JL 100332d1, down JG 10033361). Then +0x10 = percent * config / 100 and SetVolume.
// The start time t0 is the ops' timeGetTime (interp_bytes.hpp stampTime: anything else there, the heap's bytes or an
// overrun's, is B).
void ramp(Game& g, bool bgm, int32_t& percent, int32_t start, int32_t target, const Stamp& t0, uint32_t time,
          uint8_t& mode, bool up) {
    if (time == 0) {
        const DivSites at = divSites(g.volume());
        divideFault(g, "a volume ramp", bgm ? (up ? at.bgmUp : at.bgmDown) : (up ? at.seUp : at.seDown));
    }
    const uint32_t span = up ? static_cast<uint32_t>(target) - static_cast<uint32_t>(start)
                             : static_cast<uint32_t>(start) - static_cast<uint32_t>(target);
    const uint32_t from = stampTime(g, t0, std::string("the ") + (bgm ? "BGM" : "SE") + " volume ramp");
    const uint32_t q = (g.now() - from) * span / time;
    percent = static_cast<int32_t>(up ? static_cast<uint32_t>(start) + q : static_cast<uint32_t>(start) - q);
    if (up ? percent >= target : percent <= target) {
        percent = target;
        mode = 0;
    }
}

void soundFrame(Game& g, Volume v) {
    // UpdateFrame's tail (Hiver 1000c881..1000c91b; Ete 1000c139..1000c1ca, Automne 1000c369..1000c3fa;
    // Printemps 1000be8f..1000beb5 has only the BGM object and the two SE slots). Every frame: each
    // UpdateFrame has a single RET after it (Hiver 1000c92e, Printemps 1000bec5, Ete 1000c1dd, Automne
    // 1000c40d), the quit dialog included. Hiver alone tests I != 0 before the ramps (1000c893, 1000c8eb).
    SoundState& s = g.sound;
    const bool ramps = v != Volume::Printemps;
    if (s.bgm().exists) fadeObject(g, s, s.bgm());  // 1000c881..1000c889
    if (ramps) {
        for (uint8_t mode : {uint8_t{1}, uint8_t{2}}) {  // 1000c897..1000c8a8, 1000c8b2..1000c8c3
            if (s.bgmRampMode != mode || !s.bgm().exists) continue;
            ramp(g, true, s.bgmPercent, s.bgmRampStart, s.bgmRampTarget, s.bgmRampTime, s.bgmFadeTime, s.bgmRampMode,
                 mode == 1);
            const int32_t volume = percentOf(s.bgmPercent, bgmConfig(g));
            s.bgm().volume = static_cast<uint32_t>(volume);
            setObjectVolume(s, s.bgm(), volume);
        }
    }
    for (int slot = 0; slot < 2; ++slot) {  // 1000c8c8..1000c8e4
        if (s.se(slot).exists) fadeObject(g, s, s.se(slot));
    }
    if (ramps) {
        for (uint8_t mode : {uint8_t{1}, uint8_t{2}}) {  // 1000c8ef..1000c900, 1000c90a..1000c91b
            if (s.seRampMode != mode || !s.se(1).exists) continue;
            ramp(g, false, s.sePercent, s.seRampStart, s.seRampTarget, s.seRampTime, s.seFadeTime, s.seRampMode,
                 mode == 1);
            const int32_t volume = percentOf(s.sePercent, seConfig(g));
            s.se(1).volume = static_cast<uint32_t>(volume);
            setObjectVolume(s, s.se(1), volume);
        }
    }
}

// State 0x11's object: the dword at 0x10b2b4d4 + 4 * k (Printemps 0x104a7190, Ete 0x10a42634, Automne
// 0x10a436d8), k = s8 I+0x25a4: 1 and 2 the SE slots, 4 the voice, 0 the system SE, -1 the BGM.
// nullptr outside those globals.
SoundObject* waitObject(SoundState& s) {
    const int index = static_cast<int8_t>(s.waitSlot) + 1;
    if (index < 0 || index >= static_cast<int>(s.objects.size())) return nullptr;
    return &s.objects[static_cast<size_t>(index)];
}

// B (memory the binaries do not settle): k outside -1..4 reads another of the DLL's globals (0x10b2b4d4 + 4 * k for
// a signed byte k: the header copies, the screen objects' pointers, the state block, the input) as an object
// pointer, then calls through or frees what it finds there: what that global holds is the run's own, so the PC may
// crash or run on. Nyanroid's error and state 6.
void waitFault(Game& g, const char* what) {
    g.diagnostics().errors.push_back(g.where() + ": op 84's wait " + what + " (the DLL may fault)");
    g.setState(states::Halt);
}

// Sub-state 1's read of the handle, [object + 0x18] (Hiver 0x10027044, Printemps 0x10022294, Ete 0x100225b4,
// Automne 0x10022d44), with no test of the object.
uint32_t waitReadSite(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x10022294;
    case Volume::Ete: return 0x100225b4;
    case Volume::Automne: return 0x10022d44;
    case Volume::Hiver: break;
    }
    return 0x10027044;
}

}  // namespace

std::shared_ptr<const void> inspectOgg(const Bytes& data) { return std::make_shared<const OggFacts>(oggFacts(data)); }

// --- SoundChannel ---

uint64_t SoundChannel::stopByte() const {
    // The thread counts the segments holding stream bytes (+0x64, 0x1000bcc9..0x1000bcdb) and stops the
    // buffer at the notification that brings the count to 0 with the stream done (0x1000ba89..0x1000bad3):
    // the end of the last such segment; with no bytes, at the first notification. Notification i sits at
    // (i + 1) * segment, the 16th at 16 * segment - 1 (0x1000ad39..0x1000ad84). Every buffer of a play
    // after its last stream byte is the fill's zeros (+0x68 = 0 for 16 bits, 0x1000bce9..0x1000bd07), so
    // what plays up to the stop is the stream, then silence.
    const uint64_t seg = segmentBytes ? segmentBytes : 1;
    uint64_t n = (uint64_t{dataBytes} + seg - 1) / seg;
    if (n == 0) n = 1;
    return n * seg - (n % 16 == 0 ? 1 : 0);
}

uint64_t SoundChannel::latencyFrames() const {
    if (!blockAlign) return 0;
    // D:0x10056d18..0x10056d35: (nSamplesPerSec * 30) / 1000 * nBlockAlign in 32 bits; D:0x10056d3b..0x10056d59:
    // more than half the buffer (dwBufferBytes = 16 segments, 0x1000ac35) becomes half less half % nBlockAlign.
    const uint32_t bytes = rate * 30u / 1000u * blockAlign;
    const uint32_t half = (segmentBytes << 4) >> 1;
    return (half < bytes ? half - half % blockAlign : bytes) / blockAlign;
}

bool SoundChannel::playingAt(uint32_t now) const {
    if (!playing) return false;
    if (loop) return true;
    if (bytesPerSecond == 0) return false;
    // The voice has read elapsed * bytesPerSecond / 1000 bytes; Stop comes once it has read stopFrames() frames.
    return uint64_t{now - playStart} * bytesPerSecond < stopFrames() * blockAlign * 1000;
}

int SoundChannel::state(uint32_t now) const {
    // 0x1000b570: no buffer -1; DSBSTATUS_BUFFERLOST 0; playing 2; else 1 (GetStatus, vtbl+0x24, 0x1000b5d7). dsound
    // loses a secondary buffer only on a system suspend or while another program holds the primary buffer with
    // DSSCL_WRITEPRIMARY (its log strings "Buffer at 0x%p is lost because ..."): events outside the game, not modelled.
    if (!created) return -1;
    return playingAt(now) ? 2 : 1;
}

uint64_t SoundChannel::passFrames() const { return blockAlign ? dataBytes / blockAlign : 0; }

uint64_t SoundChannel::stopFrames() const {
    // dsound.dll's notification check (D:0x10057970) signals a position P when it lies in [previous cursor, new
    // cursor) (D:0x10057a0c..0x10057a3e): the cursor, the voice position less the latency's whole frames, must
    // have moved past P, so the frame holding P is read, and latencyFrames() more: P / blockAlign + 1 +
    // latencyFrames() frames. A stop at a segment's end ((i + 1) * segment) thus reads one frame of the next,
    // zero-filled, segment before the latency; the 16th notification's 16 * segment - 1 ends exactly at the
    // segment's end. Every frame after passFrames() is the fill's zeros.
    if (!blockAlign) return 0;
    return stopByte() / blockAlign + 1 + latencyFrames();
}

int16_t SoundChannel::pcm16(float sample) {
    // x87: the product is exact in a double (a power of two; no float overflow), FISTP rounds to nearest even.
    const double v = std::nearbyint(static_cast<double>(sample) * 32768.0);
    if (!(v >= -2147483648.0 && v < 2147483648.0)) return -32768;  // the integer indefinite, then clamped
    return static_cast<int16_t>(std::clamp(v, -32768.0, 32767.0));
}

float SoundChannel::gainOf(int32_t attenuation) {
    uint32_t factor = 0xffff;  // D:0x10022ec4
    if (attenuation < 0) {
        const int32_t k = std::clamp((attenuation + 5) / 10, -964, -1);  // D:0x10022eca..0x10022ee5
        factor = static_cast<uint32_t>(std::floor(65536.0 * std::pow(10.0, k / 200.0)));  // D:0x10012aa0 + 4 * k
    }
    return static_cast<float>(factor) * (1.0f / 65535.0f);  // D:0x10057c3c..0x10057c54
}

uint64_t SoundChannel::playedBytes(uint32_t now) const {
    if (!playing || bytesPerSecond == 0) return 0;
    uint64_t at = uint64_t{now - playStart} * bytesPerSecond / 1000;
    if (loop) return dataBytes ? at % dataBytes : 0;  // the loop rewinds to 0 at dataBytes (0x1000bb80..0x1000bc10)
    return std::min<uint64_t>(at, dataBytes);
}

// --- SoundState ---

std::string SoundState::bgmName(Game& game) const { return nameAt(game, 0); }
std::string SoundState::voiceName(Game& game) const { return nameAt(game, nameLayout(game.volume()).voice); }
std::string SoundState::seName(Game& game, int slot) const {
    return nameAt(game, seNameOffset(game.volume(), slot));
}

bool SoundState::voiceObjectExists() const { return objects[kVoice].exists; }

bool SoundState::voiceFinished(const Game& game) const {
    // Hiver FUN_10015fb0: [voice+0x18] (no test of the object itself: its callers make it, 10026ecb,
    // 10029539, 10029eaa); finished when the handle exists and GetState (handle+0xc, 0x100015a0) is 1.
    const SoundObject& o = objects[kVoice];
    if (!o.exists || o.channel < 0) return false;
    return channels[static_cast<size_t>(o.channel)].state(game.now()) == 1;
}

bool SoundState::voicePlaying(const Game& game) const {
    return objects[kVoice].exists && !voiceFinished(game);
}

void SoundState::stopVoice(Game& game) {
    // Op 2a's stop (10021696..100216db; Printemps 1001ddbc..1001de0b, Ete 1001dbdc..1001dc2b, Automne
    // 1001e29c..1001e2eb): handle+8, FUN_10001000, DAT_10b2b4e4 = 0. The voice name stays.
    stopAndFree(game, *this, voice());
}

void SoundState::stopBgm(Game& game) {
    // The stop and free that op 23 starts with (1002265e..10022681) and the title's new game makes
    // (10034c25..10034c42: FUN_10015af0 = handle+8, FUN_10001000, DAT_10b2b4d0 = 0). Op 23's other
    // stores (the name, "BGM on", the percentage) are its own.
    stopAndFree(game, *this, bgm());
}

void SoundState::releaseBgm(Game& game) {
    // Hiver 0x1001f813..0x1001f83f: if DAT_10b2b4d0, handle+8 when the handle is set (0x1001f827), then
    // FUN_10001000 (0x1001f83a) and the global = 0 (0x1001f83f).
    stopAndFree(game, *this, bgm());
}

void SoundState::playBgm(Game& game, const std::string& name, bool loop) {
    // The BGM starts outside the scripts (credits 10016a1a..10016aab, title 10033f9c..10033fd6, music
    // room 1003b22a..1003b265): the config BGM volume as is.
    startBgm(game, *this, name, loop, bgmConfig(game));
}

void SoundState::playSe(Game& game, int slot, const std::string& name, bool loop) {
    // Op 28 without its catch-up test: the name (and Hiver's loop flag) recorded, then the start.
    if (badSlot(game, slot)) return;
    setName(game, *this, seNameOffset(game.volume(), slot), name);
    if (game.volume() == Volume::Hiver) names[0x200 + static_cast<size_t>(slot)] = loop ? 1 : 0;
    startSe(game, *this, slot, loop, seConfig(game));
}

void SoundState::replayVoice(Game& game) {
    // Hiver FUN_10025360 (Printemps FUN_10020db0, Ete FUN_10021090, Automne FUN_10021810): the prefix
    // slot of the recorded name (10025369..100253d0), stop and free the voice (100253d5..10025426), then
    // op 27's start (1002542c..100254a6). No catch-up or skip test.
    const std::string name = voiceName(game);
    const uint32_t slot = voiceSlot(game, *this, name);
    stopAndFree(game, *this, voice());
    startVoice(game, *this, slot, name);
}

void SoundState::playBacklogVoice(Game& game, const std::string& name) {
    // Hiver FUN_10002c10: the prefix slot of the entry's name (10002c1c..10002c80), stop and free the
    // voice (10002c85..10002cd6), config + 1 == 1 skips the rest (10002cdc), then the start with the
    // entry's name (10002ce9..10002d6a). Printemps, Ete and Automne FUN_10002b50 the same (config + 1
    // at 10002bfb, loaders 10002c38).
    const uint32_t slot = voiceSlot(game, *this, name);
    stopAndFree(game, *this, voice());
    if (game.configByte(1) == 1) return;
    startVoice(game, *this, slot, name);
}

void SoundState::clearVoiceName(Game& game) { clearName(game, *this, nameLayout(game.volume()).voice); }

std::string SoundState::voiceNameField(const Game& game) const {
    const NameLayout l = nameLayout(game.volume());
    std::string out;
    for (size_t i = l.voice; i < l.voice + l.buffer && names[i] != 0; ++i) out += static_cast<char>(names[i]);
    return out;
}

void SoundState::playSystemSe(Game& game, const std::string& name) {
    // Hiver 10001a5c..10001b0f (Printemps 10001a1c..10001aad, the same in Ete and Automne at
    // 10001a73/10001a78): stop and free the system object, a new one, se/<name>.ogg, Play once, the
    // config SE volume.
    SoundObject& o = objects[kSystemSe];
    stopAndFree(game, *this, o);
    newObject(o);
    loadObject(game, *this, o, pathStrings(game.volume()).se, name);
    playObject(game, *this, o, false);
    const int32_t volume = seConfig(game);
    o.volume = static_cast<uint32_t>(volume);
    setObjectVolume(*this, o, volume);
}

void SoundState::stopSe(Game& game, int slot) {
    // Hiver 100108dd..1001092f (and 10011760..1001178f): handle+8, FUN_10001000, the slot = 0.
    if (slot < 0 || slot > 1) return;
    stopAndFree(game, *this, se(slot));
}

void SoundState::stopSystemSe(Game& game) {
    // Hiver 0x10028620..0x1002863d (Printemps 0x104a7190, Ete 0x10a42634, Automne 0x10a436d8): if the object
    // exists, FUN_10015d50 (handle+8 when the handle is set), FUN_10001000, the global = 0.
    stopAndFree(game, *this, objects[kSystemSe]);
}

bool SoundState::systemSeExists() const { return objects[kSystemSe].exists; }

bool SoundState::systemSeFinished(const Game& game) const {
    // Hiver FUN_10015d90: [obj+0x18]; zero is false (10015d93); GetState (handle+0xc) == 1 (10015d97..10015da3).
    const SoundObject& o = objects[kSystemSe];
    if (!o.exists || o.channel < 0) return false;
    return channels[static_cast<size_t>(o.channel)].state(game.now()) == 1;
}

void SoundState::playVoice(Game& game, const std::string& name, int32_t volume) {
    SoundObject& o = voice();
    stopAndFree(game, *this, o);
    newObject(o);
    loadObject(game, *this, o, pathStrings(game.volume()).voice, name);
    playObject(game, *this, o, false);
    o.volume = static_cast<uint32_t>(volume);
    setObjectVolume(*this, o, volume);
}

void SoundState::setVoiceVolume(Game& game, int32_t volume) {
    (void)game;
    SoundObject& o = voice();
    if (!o.exists) return;
    o.volume = static_cast<uint32_t>(volume);
    setObjectVolume(*this, o, volume);
}

int32_t SoundState::characterVoiceVolume(const Game& game, uint32_t slot) const {
    return percentOf(game.configDword(0x18 + 4 * size_t{slot}), game.configDword(0x14));
}

uint32_t SoundState::voiceSlotOf(Game& game, const std::string& name) { return voiceSlot(game, *this, name); }

void SoundState::startCharacterVoice(Game& game, uint32_t slot, const std::string& name) {
    startVoice(game, *this, slot, name);
}

void SoundState::stopAndFreeObject(Game& game, SoundObject& object) { stopAndFree(game, *this, object); }

void SoundState::setHandleVolume(SoundObject& object, int32_t volume) {
    setObjectVolume(*this, object, volume);
}

int32_t volumePercent(int32_t a, int32_t b) { return percentOf(a, b); }

void SoundState::fadeOutBgm(Game& game, int32_t volume, uint32_t ms) {
    // Automne 10013990..100139b6 (the other callers' inline copies store the same fields). A: with no BGM object the
    // first store, [NULL + 0x10] (Automne 0x10013997), is an access violation: the game ends. Every caller tests
    // the object first, so only a Nyanroid caller that did not could get here.
    if (!bgm().exists)
        game.crash("a BGM fade-out with no BGM object: the store to [NULL + 0x10] (Automne 0x10013997) is an access "
                   "violation: the game ends");
    SoundObject& o = bgm();
    o.volume = o.fadeTarget = static_cast<uint32_t>(volume);
    o.fadeDuration = ms;
    o.fadeIn = false;
    o.fadeOut = true;
    o.fadeStart = game.now();
}

void SoundState::setBgmVolume(Game& game, int32_t volume) {
    // Hiver FUN_10015b10: [DAT_10b2b4d0]+0x10 = ECX and SetVolume when the handle is set. The DLL does
    // not test the object (its one caller, the music room at 1003a773, has just made one). A: without one the store
    // to [NULL + 0x10] (0x10015b15) is an access violation: the game ends.
    if (!bgm().exists)
        game.crash("the BGM volume is set with no BGM object: the store to [NULL + 0x10] (Hiver 0x10015b15) is an "
                   "access violation: the game ends");
    bgm().volume = static_cast<uint32_t>(volume);
    setObjectVolume(*this, bgm(), volume);
}

void SoundState::restore(Game& game) {
    const Volume v = game.volume();
    const bool sp = v == Volume::Printemps;
    // BGM (1002ddfb..1002dee1; Printemps 10028fbb..10029066, Ete 10029368..10029441, Automne
    // 10029afe..10029bd1): stop and free; if a name is recorded, start it again, looping by I+0x1e1
    // (Printemps always), at percent * config / 100 (Printemps the config volume); "BGM on" = 1.
    stopAndFree(game, *this, bgm());
    if (names[0] != 0) {
        const int32_t config = bgmConfig(game);
        startBgm(game, *this, bgmName(game), sp || bgmLoop == 1, sp ? config : percentOf(bgmPercent, config));
        bgmOn = 1;
    }
    if (v == Volume::Hiver) {
        // For each slot (1002dee8..1002e01b): stop and free; if its loop flag is 1 and a name is
        // recorded, start it looping, slot 1 at sePercent * config / 100, slot 0 at the config volume;
        // "SE on" = 1 for a slot started.
        for (int slot = 0; slot < 2; ++slot) {
            stopAndFree(game, *this, se(slot));
            if (seLoopFlag(slot) != 1 || names[seNameOffset(v, slot)] == 0) continue;
            const int32_t config = seConfig(game);
            SoundObject& o = se(slot);
            newObject(o);
            loadObject(game, *this, o, pathStrings(v).se, seName(game, slot));
            playObject(game, *this, o, true);
            const int32_t volume = slot == 1 ? percentOf(sePercent, config) : config;
            o.volume = static_cast<uint32_t>(volume);
            setObjectVolume(*this, o, volume);
            seOn = 1;
        }
    } else {
        // Printemps 1002906d..1002915e, Ete 10029448..10029539, Automne 10029bd8..10029cc9: stop and free
        // both slots; only slot 1 comes back, looping, at the config SE volume, if its name is set.
        stopAndFree(game, *this, se(0));
        stopAndFree(game, *this, se(1));
        if (names[seNameOffset(v, 1)] != 0) {
            startSe(game, *this, 1, true, seConfig(game));
            seOn = 1;
        }
    }
}

void SoundState::clearScene(Game& game) {
    // Hiver FUN_1001cf00: the voice freed (1001d0e0..1001d124) and its name cleared (1001d12a..1001d137); each
    // SE slot freed, its name cleared and its loop flag 0 (1001d192..1001d20a). Ete FUN_100198f0
    // 10019ad0..10019be2 and Automne FUN_10019cf0 10019ed0..10019fe2 the same without the loop flags;
    // Printemps FUN_10019db0 frees the voice and both slots and clears their 0x100-byte names
    // (1001a0b5..1001a1ca).
    const Volume v = game.volume();
    stopAndFree(game, *this, voice());
    clearVoiceName(game);
    for (int slot = 0; slot < 2; ++slot) {
        stopAndFree(game, *this, se(slot));
        clearName(game, *this, seNameOffset(v, slot));
        if (v == Volume::Hiver) names[0x200 + static_cast<size_t>(slot)] = 0;
    }
}

void SoundState::resetInterpreter(Game& game) {
    // clearScene(), then FUN_1001d470: both percentages 100 (1001d521, 1001d527), the BGM loop flag 1
    // (1001d5d7), ramp starts and targets 0 and both ramp modes off (1001d5dd..1001d5fb). The BGM, its name,
    // the ramp start times, the fade times, the "on" bytes and op 84's slot are not touched. Ete
    // FUN_10019d60 10019e5b..10019e8c (ECX = 100 at 10019d6e) and Automne FUN_1001a160 1001a25b..1001a28c,
    // the same; Printemps has none of the percentage, loop or ramp fields.
    clearScene(game);
    if (game.volume() == Volume::Printemps) return;
    bgmPercent = sePercent = 100;
    bgmLoop = 1;
    bgmRampStart = bgmRampTarget = seRampStart = seRampTarget = 0;
    bgmRampMode = seRampMode = 0;
}

void SoundState::dropObjects() {
    // The pointers only: the handles are not destroyed, so their streams keep their references and play
    // on (a looping one for ever). The voice pointer (0x10b2b4e4) is not touched.
    for (size_t i = kBgm; i < kVoice; ++i) objects[i] = SoundObject{};
}

// --- The opcodes ---

void registerSound(Registry& r, Volume v) {
    const bool sp = v == Volume::Printemps;
    const bool sh = v == Volume::Hiver;

    // 22 PlayBgm (Hiver FUN_100224d0, Printemps FUN_1001eb70, Ete FUN_1001e9f0, Automne FUN_1001f090):
    // the name recorded (byte 7 bytes at pc + byte 1) and, in Ete/Automne/Hiver, the loop flag byte 3;
    // under catch-up nothing more; else the BGM is replaced, plays looping when byte 3 is 1 (Printemps
    // always), at I+0x1bc * config / 100 (Printemps the config volume); "BGM on" = 1.
    // Done (EXE): every store and call above, read in the four handlers; the play, volume and end are Sound.dll's
    // (see the end of registerSound); the name, loop flag (I+0x1e1) and percentage (I+0x1bc) are saved (save_data.cpp)
    // and started again by SoundState::restore (H 1002ddc0, P 10028f80, E 10029320, A 10029ab0).
    r.op(0x22, [sp](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        // 100224db: the header's 8 bytes to 0x10b2afc4 (Printemps 0x104a6cc0: never read), Game::dispatch's copy.
        setName(g, s, 0, g.stringOf(ins));  // 100224ff..10022512
        if (!sp) s.bgmLoop = g.u8(ins, 3);  // 10022535
        g.setState(Run);
        if (g.interp().fastForward) return Game::next(ins);  // 1002252e..1002254f
        const bool loop = sp || g.u8(ins, 3) == 1;          // 100225b3 (Printemps 1001ec4b: 1)
        const int32_t config = bgmConfig(g);
        startBgm(g, s, s.bgmName(g), loop, sp ? config : percentOf(s.bgmPercent, config));  // 100225ea..1002261d
        s.bgmOn = 1;  // 1002262a
        return Game::next(ins);
    }, "Done (EXE)");

    // 23 StopBgm (Hiver FUN_10022640, Printemps FUN_1001eca0, Ete FUN_1001eb60, Automne FUN_1001f200):
    // the BGM stopped and freed, "BGM on" = 0, the percentage back to 100 (not Printemps), the name
    // cleared. No catch-up test.
    // Done (EXE): read in the four handlers; the stop and free is handle+8, DestroySound and the free (H, A 10001000,
    // P and E 100017f0); "BGM on" is only ever written (save state).
    r.op(0x23, [sp](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        stopAndFree(g, s, s.bgm());  // 1002265e..10022681
        s.bgmOn = 0;                 // 10022690
        if (!sp) s.bgmPercent = 100;  // 10022697
        clearName(g, s, 0);          // 100226aa
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // 24 FadeOutBgm (Hiver FUN_10022840, Printemps FUN_1001ee90, Ete FUN_1001ed60, Automne FUN_1001f400):
    // the duration always stored; with a BGM and a non-zero config volume, a fade-out from the config
    // volume (not the scaled one) and "BGM on" = 0; the name cleared in every case. The sound is not
    // stopped: it ends silent.
    // Done (EXE): read in the four handlers and the per-frame fade (H 10015b30, P 10013720, E 100137a0, A 100139c0);
    // a zero duration faults the fade's DIV (10015b88) at the end of the frame and ends the game (divideFault).
    r.op(0x24, [](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        s.bgmFadeTime = g.u32(ins, 4);  // 10022863
        const int32_t config = bgmConfig(g);
        SoundObject& o = s.bgm();
        if (o.exists && config != 0) {  // 10022869..10022875
            o.volume = o.fadeTarget = static_cast<uint32_t>(config);  // 10022880, 10022883
            o.fadeDuration = s.bgmFadeTime;                           // 10022886
            o.fadeIn = false;                                          // 10022889
            o.fadeOut = true;                                          // 1002288d
            o.fadeStart = g.now();                                     // 10022891..10022897
            s.bgmOn = 0;                                               // 1002289a
        }
        clearName(g, s, 0);  // 100228a2..100228b0
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // 25 FadeInBgm (Hiver FUN_100226d0, Printemps FUN_1001ed20, Ete FUN_1001ebf0, Automne FUN_1001f290):
    // the name recorded (byte 8 bytes); the loop flag is op 22's last byte 3 (Ete/Automne/Hiver read op
    // 22's global, 10022728/100227ad; Printemps always loops); under catch-up nothing more; else the
    // duration stored, the BGM replaced, played, set to 0, and faded in to the config volume.
    // Done (EXE): read in the four handlers; the loop flag comes from op 22's header global (H 10b2afc7, E
    // 10a4214f, A 10a431cf; P always loops), in the core's record of the copies (globals.hpp: 0 until an op 22
    // runs, as long as the game runs: loads and new games leave it); the fade-in runs in the per-frame fade
    // (10015b37..10015b6a). Reached once, in Automne.
    r.op(0x25, [sp](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        setName(g, s, 0, g.stringOf(ins));  // 1002270a..1002271c
        uint8_t loopFlag = 0;
        if (!sp) {
            const std::optional<uint8_t> b = g.globals.byte(g.globals.copyAddress(0x22) + 3);
            // Op 22 copied it from past the script's end: B (heap contents), the byte after the loader's block is
            // the run's own. Nyanroid's error and state 6 (the dispatcher's).
            if (!b) fail(g.where() + ": op 25 reads op 22's loop flag, copied from past the script's end");
            loopFlag = *b;
            s.bgmLoop = loopFlag;  // 10022728..10022732
        }
        g.setState(Run);
        if (g.interp().fastForward) return Game::next(ins);  // 10022738..1002273e
        s.bgmFadeTime = g.u32(ins, 4);                         // 1002274a..10022750
        startBgm(g, s, s.bgmName(g), sp || loopFlag == 1, 0);  // 10022756..100227ee: Play, +0x10 = 0, SetVolume(0)
        SoundObject& o = s.bgm();
        const int32_t config = bgmConfig(g);
        o.volume = o.fadeTarget = static_cast<uint32_t>(config);  // 100227fe..10022809
        o.fadeDuration = s.bgmFadeTime;                           // 1002280c
        o.fadeIn = true;                                           // 1002280f
        o.fadeOut = false;                                         // 10022813
        o.fadeStart = g.now();                                     // 10022816..1002281c
        s.bgmOn = 1;                                               // 1002281f
        return Game::next(ins);
    }, "Done (EXE)");

    // 27 Voice (Hiver FUN_10021ab0, Printemps FUN_1001e1e0, Ete FUN_1001e040, Automne FUN_1001e6d0): the
    // name recorded; under catch-up nothing more; else the character slot from the name's prefix, the
    // voice stopped and freed, and unless Ctrl is held or the skip test holds (an inline copy of
    // FUN_1001e4a0, 10021be0..10021c1b) a new voice played once at the character's volume.
    // Done (EXE): read in the four handlers; the prefix tables are read from the player's DLL (voicePrefixes); the
    // skip test is FUN_1001e4a0's inline copy (Game::skipping); the voice's end is GetState on the clock
    // (SoundChannel::state), which the text part's waits read (voiceFinished).
    r.op(0x27, [](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        // The buffer's only writer in the DLL; the text part reads and clears the same buffer
        // (SoundState::voiceName / clearVoiceName) for the backlog, window button 2 and the line ends.
        setName(g, s, nameLayout(g.volume()).voice, g.stringOf(ins));  // 10021aea..10021afd
        g.setState(Run);
        if (g.interp().fastForward) return Game::next(ins);  // 10021b14
        const uint32_t slot = voiceSlot(g, s, s.voiceName(g));  // 10021b23..10021b80
        stopAndFree(g, s, s.voice());                            // 10021b85..10021bda
        if (g.input().ctrl || g.skipping()) return Game::next(ins);  // 10021be0..10021c1b
        startVoice(g, s, slot, s.voiceName(g));  // 10021c1d..10021c92
        return Game::next(ins);
    }, "Done (EXE)");

    // 28 PlaySe (Hiver FUN_10021f60, Printemps FUN_1001e660, Ete FUN_1001e4c0, Automne FUN_1001eb50):
    // slot = s8 byte 2; the name recorded, Hiver also the loop flag byte 3; under catch-up nothing more;
    // else the slot replaced, playing looping when byte 3 is 1, at the config SE volume. No skip test.
    // Done (EXE): read in the four handlers; a slot other than 0 or 1 makes the DLL read and write the globals beside
    // its two SE pointers and names (10022019): B, diagnosed and halted (badSlot); the scripts use 0 and 1.
    r.op(0x28, [sh](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        const int slot = g.s8(ins, 2);  // MOVSX (10021f83)
        if (badSlot(g, slot)) return static_cast<uint32_t>(ins.offset);
        setName(g, s, seNameOffset(g.volume(), slot), g.stringOf(ins));     // 10021f87..10021fc6
        if (sh) s.names[0x200 + static_cast<size_t>(slot)] = g.u8(ins, 3);  // 10021fcb..10021fdb
        g.setState(Run);
        if (g.interp().fastForward) return Game::next(ins);  // 10021ff0
        startSe(g, s, slot, g.u8(ins, 3) == 1, seConfig(g));  // 10022016..100220ea
        return Game::next(ins);
    }, "Done (EXE)");

    // 29 StopSe (Hiver FUN_10022110, Printemps FUN_1001e7f0, Ete FUN_1001e650, Automne FUN_1001ece0):
    // slot = u8 byte 2; Hiver clears its loop flag; the slot stopped and freed; "SE on" = 0; for slot 1
    // the percentage back to 100 (not Printemps); the name cleared. No catch-up test.
    // Done (EXE): read in the four handlers; a slot other than 0 or 1 as op 28 (badSlot).
    r.op(0x29, [sp, sh](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        const int slot = g.u8(ins, 2);  // MOVZX (10022125)
        if (badSlot(g, slot)) return static_cast<uint32_t>(ins.offset);
        if (sh) s.names[0x200 + static_cast<size_t>(slot)] = 0;  // 1002212b
        stopAndFree(g, s, s.se(slot));                           // 10022141..1002217b
        s.seOn = 0;                                              // 10022187
        if (!sp && slot == 1) s.sePercent = 100;                 // 1002218e..10022197
        clearName(g, s, seNameOffset(g.volume(), slot));         // 100221a1..100221ba
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // 2a StopVoice (Hiver FUN_10021670, Printemps FUN_1001dda0, Ete FUN_1001dbc0, Automne FUN_1001e280):
    // byte 2 != 0 always stops and frees the voice; 0 only while auto mode (I+0x27ba) is on.
    // Done (EXE): read in the four handlers (byte 2, I+0x27ba).
    r.op(0x2a, [](Game& g, const Instruction& ins) -> uint32_t {
        // 10021688..100216db; the auto byte against 0 (sh 100216a9, sp 1001ddd9, se 1001dbf9, sa 1001e2b9).
        if (g.u8(ins, 2) != 0 || g.interp().autoMode != 0) g.sound.stopVoice(g);
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // 2c FadeOutSe (Hiver FUN_100221e0, Printemps FUN_1001e890, Ete FUN_1001e710, Automne FUN_1001eda0):
    // slot = u8 byte 2; the duration always stored; with an object and a non-zero config SE volume a
    // fade-out from that volume and "SE on" = 0; the name (and Hiver's loop flag) cleared. The sound is
    // not stopped.
    // Done (EXE): read in the four handlers and the per-frame SE fade (H 10015db0, P 10013980, E 10013a30, A
    // 10013c20); a zero duration faults at the end of the frame and ends the game (divideFault); a bad slot as op 28.
    r.op(0x2c, [sh](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        const int slot = g.u8(ins, 2);  // MOVZX (10022208)
        if (badSlot(g, slot)) return static_cast<uint32_t>(ins.offset);
        s.seFadeTime = g.u32(ins, 4);  // 100221f6
        const int32_t config = seConfig(g);
        SoundObject& o = s.se(slot);
        if (o.exists && config != 0) {  // 10022218..10022223
            o.volume = o.fadeTarget = static_cast<uint32_t>(config);  // 10022225..1002222e
            o.fadeDuration = s.seFadeTime;
            o.fadeIn = false;
            o.fadeOut = true;
            o.fadeStart = g.now();  // 1002223c
            s.seOn = 0;             // 10022245
        }
        clearName(g, s, seNameOffset(g.volume(), slot));           // 1002224c..10022265
        if (sh) s.names[0x200 + static_cast<size_t>(slot)] = 0;  // 10022279
        g.setState(Run);
        return Game::next(ins);
    }, "Done (EXE)");

    // 2d FadeInSe (Hiver FUN_10022290, Printemps FUN_1001e940, Ete FUN_1001e7c0, Automne FUN_1001ee60):
    // slot = u8 byte 2; the name recorded (byte 8 bytes), Hiver also the loop flag byte 3; under catch-up
    // nothing more; else the duration stored, the slot replaced, played (looping when byte 3 is 1), set
    // to 0 and faded in to the config SE volume; "SE on" = 1.
    // Done (EXE): read in the four handlers; the fade-in runs in the per-frame SE fade; a bad slot as op 28.
    r.op(0x2d, [sh](Game& g, const Instruction& ins) -> uint32_t {
        SoundState& s = g.sound;
        const int slot = g.u8(ins, 2);  // MOVZX (100222b0)
        if (badSlot(g, slot)) return static_cast<uint32_t>(ins.offset);
        setName(g, s, seNameOffset(g.volume(), slot), g.stringOf(ins));     // 100222c0..100222fc
        if (sh) s.names[0x200 + static_cast<size_t>(slot)] = g.u8(ins, 3);  // 10022301..10022311
        g.setState(Run);
        if (g.interp().fastForward) return Game::next(ins);  // 10022324
        s.seFadeTime = g.u32(ins, 4);                         // 10022342..10022348
        startSe(g, s, slot, g.u8(ins, 3) == 1, 0);            // 10022359..10022424: Play, +0x10 = 0, SetVolume(0)
        SoundObject& o = s.se(slot);
        const int32_t config = seConfig(g);
        o.volume = o.fadeTarget = static_cast<uint32_t>(config);  // 10022429..10022459
        o.fadeDuration = s.seFadeTime;
        o.fadeIn = true;
        o.fadeOut = false;
        o.fadeStart = g.now();  // 10022453
        s.seOn = 1;             // 10022461
        return Game::next(ins);
    }, "Done (EXE)");

    // 84 WaitSe (Hiver FUN_10022480, Printemps FUN_1001eb20, Ete FUN_1001e9a0, Automne FUN_1001f040): under
    // catch-up only the next pc; else I+0x25a4 = byte 2 + 1, the sub-state 0 and state 0x11.
    // Done (EXE): read in the four handlers and state 0x11 (below). No shipped script uses it (testPartialSound runs
    // it on made-up scripts). In state 0x11's sub-state 1, a NULL pointer among the six (byte 2 + 1 = 3, the pointer
    // at 0x10b2b4e0, is only ever cleared) faults on its handle's read and ends the game (Game::crash); byte 2 + 1
    // outside -1..4 reads another global as a sound object and calls through it or frees it: B, diagnosed and
    // halted (waitFault).
    r.op(0x84, [](Game& g, const Instruction& ins) -> uint32_t {
        Interpreter& in = g.interp();
        if (in.fastForward) {  // 10022493..100224a2
            g.setState(Run);
            return Game::next(ins);
        }
        g.sound.waitSlot = static_cast<uint8_t>(g.u8(ins, 2) + 1);  // 100224ab..100224b2
        in.waitSub = 0;                                            // 100224b8
        g.setState(states::SeWait);                                // 100224c5
        return Game::next(ins);
    }, "Done (EXE)");

    // State 0x11 (Hiver FUN_10026fd0, Printemps FUN_10022220, Ete FUN_10022540, Automne FUN_10022cd0; the
    // same code in all four). Sub-state 0: 1. Sub-state 1: 2 once the object's handle reports stopped
    // (GetState == 1); and, the same frame, a left click, Ctrl, the wheel down or the skip test clears the
    // input and makes it 2. Sub-state 2: the object freed and its pointer cleared, sub-state 0, state 2.
    r.state(states::SeWait, [](Game& g) {
        SoundState& s = g.sound;
        Interpreter& in = g.interp();
        switch (static_cast<int8_t>(in.waitSub)) {  // MOVSX (10026fd8)
        case 0:
            in.waitSub = 1;  // 100270b3
            return;
        case 1: {
            SoundObject* o = waitObject(s);  // 10027036..1002703d
            if (!o) return waitFault(g, "reads a global past the six sound pointers as its object");
            if (!o->exists) {
                // A: one of the six pointers (k -1..4) that is NULL (no object; k 3, the pointer at 0x10b2b4e0, is
                // only ever cleared): the read of [0 + 0x18] is an access violation for every such input.
                char a[16];
                std::snprintf(a, sizeof a, "0x%08x", waitReadSite(g.volume()));
                g.crash(std::string("op 84's wait reads a sound object that does not exist: the read of [NULL + "
                                    "0x18] at ") + a + " is an access violation: the game ends");
            }
            if (o->channel >= 0 && s.channels[static_cast<size_t>(o->channel)].state(g.now()) == 1)
                in.waitSub = 2;  // 10027047..10027059
            const Input& input = g.input();
            if (input.left || input.ctrl || input.wheel < 0 || g.skipping()) {  // 10027060..10027081
                g.clearInput();                                                // 10027083..100270a1
                in.waitSub = 2;                                                // 100270a7
            }
            return;
        }
        case 2: {
            SoundObject* o = waitObject(s);  // 10026ff7..10026fff
            // A NULL pointer among the six is skipped (10027006); k outside -1..4 frees what another global holds
            // (B, as in sub-state 1).
            if (!o) return waitFault(g, "frees a global past the six sound pointers");
            if (o->exists) freeObject(g, s, *o);  // 10027006..10027016
            in.waitSub = 0;                       // 10027023
            g.setState(Run);                      // 1002702b
            return;
        }
        default:
            return;  // 100270ba
        }
    });

    // The BGM and SE volume ramps: Ete, Automne and Hiver (Printemps' dispatcher stops at ba).
    if (!sp) {
        // bb BgmVolumeDown (Hiver FUN_10022960, Ete FUN_1001ee80, Automne FUN_1001f520): t0 and the shared
        // duration always; with a BGM and a non-zero config volume, a ramp from I+0x1bc down to byte 3.
        // Done (EXE): read in the three handlers and the ramp UpdateFrame runs (H 10033320, E 1002e0d0, A 1002e260);
        // a zero duration faults the ramp's DIV (10033345) at the end of the frame and ends the game (divideFault).
        r.op(0xbb, [](Game& g, const Instruction& ins) -> uint32_t {
            SoundState& s = g.sound;
            s.bgmRampTime.zero();             // 10022979
            s.bgmFadeTime = g.u32(ins, 4);  // 1002298a
            s.bgmRampTime = g.now();        // 10022990..1002299d
            g.setState(Run);
            if (!s.bgm().exists || bgmConfig(g) == 0) return Game::next(ins);  // 10022996..100229ac
            s.bgmRampStart = s.bgmPercent;   // 100229ae..100229b4
            s.bgmRampTarget = g.u8(ins, 3);  // 100229ba..100229cf
            s.bgmRampMode = 2;               // 100229c9
            return Game::next(ins);
        }, "Done (EXE)");
        // bc BgmVolumeUp (Hiver FUN_100228d0, Ete FUN_1001edf0, Automne FUN_1001f490): t0, the duration,
        // the start and the target (byte 2) always; the ramp on only with a BGM. No config test.
        // Done (EXE): read in the three handlers and the ramp (H 10033290, E 1002e040, A 1002e1d0); a zero duration as
        // op bb.
        r.op(0xbc, [](Game& g, const Instruction& ins) -> uint32_t {
            SoundState& s = g.sound;
            s.bgmRampTime.zero();              // 100228e9
            s.bgmFadeTime = g.u32(ins, 4);   // 100228fa
            s.bgmRampTime = g.now();         // 10022900..10022913
            s.bgmRampStart = s.bgmPercent;   // 1002290d..10022919
            s.bgmRampTarget = g.u8(ins, 2);  // 1002291f..10022926
            if (s.bgm().exists) s.bgmRampMode = 1;  // 10022906, 10022933
            g.setState(Run);
            return Game::next(ins);
        }, "Done (EXE)");
        // bd SeVolumeDown (Hiver FUN_10022a90, Ete FUN_1001efb0, Automne FUN_1001f650): the slot-1
        // percentage ramps down to byte 3; on only with a slot-1 object. No config test.
        // Done (EXE): read in the three handlers and the slot-1 ramp (H 10033440, E 1002e1f0, A 1002e380); a zero
        // duration as op bb.
        r.op(0xbd, [](Game& g, const Instruction& ins) -> uint32_t {
            SoundState& s = g.sound;
            s.seFadeTime = g.u32(ins, 4);   // 10022aa9 (again 10022ac1)
            s.seRampTime.zero();              // 10022aaf
            s.seRampTime = g.now();         // 10022ac7..10022ad3
            s.seRampStart = s.sePercent;    // 10022acd..10022ad9
            s.seRampTarget = g.u8(ins, 3);  // 10022adf..10022ae6
            if (s.se(1).exists) s.seRampMode = 2;  // 10022aec, 10022afd
            g.setState(Run);
            return Game::next(ins);
        }, "Done (EXE)");
        // be SeVolumeUp (Hiver FUN_10022a00, Ete FUN_1001ef20, Automne FUN_1001f5c0): the slot-1 percentage
        // ramps up to byte 3; on only with a slot-1 object.
        // Done (EXE): read in the three handlers and the slot-1 ramp (H 100333b0, E 1002e160, A 1002e2f0); a zero
        // duration as op bb.
        r.op(0xbe, [](Game& g, const Instruction& ins) -> uint32_t {
            SoundState& s = g.sound;
            s.seRampTime.zero();              // 10022a19
            s.seFadeTime = g.u32(ins, 4);   // 10022a2a
            s.seRampTime = g.now();         // 10022a30..10022a3c
            s.seRampStart = s.sePercent;    // 10022a36..10022a42
            s.seRampTarget = g.u8(ins, 3);  // 10022a48..10022a4f
            if (s.se(1).exists) s.seRampMode = 1;  // 10022a55, 10022a63
            g.setState(Run);
            return Game::next(ins);
        }, "Done (EXE)");
    }

    // UpdateFrame's sound work after the state machine.
    r.afterFrame([v](Game& g) { soundFrame(g, v); });
    // The sound part's share of the interpreter reset (Game::resetInterpreter).
    r.reset([](Game& g) { g.sound.resetInterpreter(g); });

    // The Sound.dll side the opcodes share (Sound.dll is one file in all four games), each part read there and
    // in the reference dsound.dll: the stream's set-up, segment fill, notification thread and stop
    // (SoundChannel::stopByte / stopFrames: 0x1000aae0, 0x1000bb10, 0x1000b9f0) with dsound's cursor latency
    // (SoundChannel::latencyFrames); SetVolume as the DLL's own 101 results (SoundChannel::attenuationOf,
    // 0x1000b6c0) and dsound's gain table (gainOf); ov_read's rounding to 16 bits (SoundChannel::pcm16). Left:
    // the Vorbis decoding itself, Data-level (stb_vorbis for the DLL's static libvorbis, sound_out.cpp), and LEAP's
    // processing-pass granularity (SoundChannel::playingAt), the audio device's.
}

}  // namespace nyan::ig

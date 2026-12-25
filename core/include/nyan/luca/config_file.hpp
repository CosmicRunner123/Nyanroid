#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// The player's settings and the two files they are kept in: config.dat, which goes where the saves go, and config2.dat
// with what belongs to the computer (window, sound output).

// All settings (classes cOptionsBase and cOptionsData: Kanon.exe 0x140514cc0, CARTAGRA.exe 0x140592950). The numbers
// behind the fields are their offsets there: Kanon.exe's, then CARTAGRA.exe's if it is another one. The values given
// here are those every game starts from (Kanon.exe 0x14008fb90, CARTAGRA.exe 0x1400e8260); OptionsRules adds each
// game's own. SummerPocketsRB.exe's code can't be read: what is said of it here comes from its config.dat.
struct Options {
    static constexpr int kFull = 0x8000;  // a volume

    // ---- Texts ----
    int language = 1;       // +0xa4 / +0xb4: 0 Japanese, 1 English, 2 Chinese
    int languageIndex = 1;  // +0xa8 / +0xb8: its place among those the game offers
    std::array<bool, 3> languageShown = {true, true, true};  // +0xb8.. / +0xc4..
    int font = 0;               // +0x38
    int secondFont = 0;         // +0x3c
    int textSpeed = 6;          // +0x18: 0 all at once .. 17 the slowest
    int characterWait = 3;      // +0x20: 0..15, how long automatic play waits for each character
    int baseWait = 4;           // +0x1c: 0..12, and for each message: quarters of a second
    int windowTransparency = 0x80;  // +0x80 / +0x90
    int readTexts = 0;          // +0x28: colour for texts read before: 0 off, 1 only choices, 2 on
    int readColour = 7;         // +0x2c: which one

    // ---- Playing ----
    int skipAll = 0;            // +0x24: 0 skips only what was read before, 1 everything
    int skipSpeed = 8;          // - / +0x5c: 0..8, 8 = the fastest. Kanon.exe has no such setting
    int choicePlace = 0;        // +0x44: 0 in the middle, 1 at the bottom
    int keepVoice = 0;          // +0x48: a voice goes on when the next message comes
    int firstCursor = 1;        // +0xcb64 / +0xcb74
    int shortcutMenu = 0;       // +0x174 / +0x180
    int rumble = 2;             // +0xc0 / +0xcc: 0..3
    int askToSaveOnExit = 0;    // +0xcb6c / +0xcb7c: CARTAGRA.exe's exit dialog offers the quick save; no page sets it

    // ---- Volumes ----
    int effectVolume = 0x3000;       // +0xe78 / +0xe84
    int musicVolume = 0x1400;        // +0xe80 / +0xe8c
    int systemVolume = 0x800;        // +0xe7c / +0xe88
    int voiceVolume = 0x7800;        // +0xca08 / +0xca18
    int systemVoiceVolume = 0x4000;  // +0x9c / +0xac: the menus' voices; 0 = off
    int masterVolume = 0x7800;       // +0xca0c / +0xca1c
    int videoVolume = 0;             // - / +0xca14
    std::vector<int> characterVolume;  // +0x178.. / +0x184..: one per character
    int systemVoice = 0;             // +0x98 / +0xa8: whose voice the menus have

    // ---- Keys, mouse, touch: what they do ----
    int skipKeyToggles = 0;    // +0x4c: C: 0 skips while it is pressed, 1 starts and stops
    int rewindKeyToggles = 0;  // +0x50: the same for Z
    int saveKey = 0;           // +0x74 / +0x84: S: 0 off, 1 quick save
    int loadKey = 2;           // +0x170 / +0x17c: L: 0 off, 1 quick load, 2 switches the language
    int upKey = 0;             // +0x64 / +0x74: 0 message log, 1 off
    int rightKey = 0;          // +0x5c / +0x6c: this one, leftKey and pageUpKey are on no page
    int leftKey = 0;           // +0x60 / +0x70
    int pageUpKey = 1;         // +0x6c / +0x7c
    int wheelUp = 1;           // +0x13c / +0x148: 0 off, 1 message log, 2 rewinds
    int wheelDown = 0;         // +0x140 / +0x14c: 0 off, 1 hides the window, 2 goes on
    int wheelTurnsPages = 1;   // +0x70 / +0x80: on no page either
    int wheelButton = 0;       // +0x160 / +0x16c: 0 off, 1 hides the window, 2 system menu
    int rightClick = 0;        // +0x15c / +0x168: 0 system menu, 1 hides the window
    int bothButtons = 0;       // +0x164 / +0x170: 0 off, 1 switches the language
    int sideButtons = 0;       // +0x168 / +0x174: 0 off, 1 jump and turn pages
    int gestures = 0;          // +0x150 / +0x15c: 1 = the mouse is a finger while its left button is down
    int snapPointer = 0;       // +0x158 / +0x164
    int unused = 1;            // +0x154 / +0x160: kept, nothing reads it
    // A finger drawn to the right skips in the message window and jumps forward outside of it, to the left it goes back.
    // If set, the other way round.
    bool swipeReversed = false;  // +0x30: outside the window
    bool dragReversed = false;   // +0x34: inside
    int twoFingers = -1;       // +0xbc / +0xc8: 0 hides the window, 1 switches the language

    // ---- The game's own ----
    int firstOwn = 0;          // +0xcb74 / +0xcb80: in the file, but not read back
    // Kanon.exe: [0] the date display (+0xcb70). CARTAGRA.exe: [0] which pictures the message window has (+0xcb84),
    // [1..13] what the shortcut menu shows (+0xcb88..). SummerPocketsRB.exe: one, its meaning is not known.
    std::vector<int> own;

    // ---- config2.dat ----
    int lowResolutionMovies = 0;   // +0x144 / +0x150
    int fullScreen = 0;            // +0x130 / +0x13c
    int fullScreenBefore = 1;      // +0x134 / +0x140: a second value, set together with it
    int windowSize = 0;            // +0x14c / +0x158: 0 = by the screen, up to 0x10
    int soundOutput = 1;           // +0xcb5c / +0xcb6c: always 1
};

// Where the games differ: which values are in the file, and what they are at first.
struct OptionsRules {
    Options defaults;
    bool videoVolume = false;        // there is a seventh volume
    bool skipSpeed = false;          // there is a speed for skipping
    bool ownMissingIsZero = false;   // Kanon.exe: its own value is 0 if the file ends before it, not the default
    // CARTAGRA.exe: the two languages the game offers. Another one in the file becomes the first of them.
    // Empty: 0, 1 and 2 are all there.
    std::vector<int> languages;

    // `characters`: how many have a volume of their own (readVoiceTable). `language`: the one the game starts with; the
    // exes take Steam's: "ja" 0, "en" 1, "schinese" 2, every other 1.
    static OptionsRules kanon(int characters, int language);          // Kanon.exe 0x140060a10
    static OptionsRules cartagra(int characters, int language);       // CARTAGRA.exe 0x1400b31c0
    // fitted: the values of one config.dat, whose player may have changed some.
    static OptionsRules summerPockets(int characters, int language);
};

// The bytes of the settings in config.dat: Kanon.exe 0x140090370, CARTAGRA.exe 0x1400e8a60.
Bytes writeOptions(const Options& options, const OptionsRules& rules);
// The other way round: Kanon.exe 0x140092b10, CARTAGRA.exe 0x1400eaec0. What the bytes don't have, as in a file of an
// older version, becomes the game's default. What config2.dat holds stays as it is.
void readOptions(ByteSpan bytes, const OptionsRules& rules, Options& options);

// Both files are lists of records: u32 size, name, 0, `size` bytes. A size of 0 ends the list.
struct ConfigRecord {
    std::string name;
    Bytes data;
};
Bytes writeConfigRecords(const std::vector<ConfigRecord>& records);
std::vector<ConfigRecord> readConfigRecords(ByteSpan file);

// config.dat: the record "config" with the check value of the settings and the settings, and one record for each
// task of the engine that keeps something there, under the task's name. In Kanon.exe and CARTAGRA.exe none does.
// Kanon.exe 0x1402cead0, CARTAGRA.exe 0x140331c50.
Bytes writeConfigFile(const Options& options, const OptionsRules& rules, const std::vector<ConfigRecord>& tasks = {});
// Kanon.exe 0x1402ceed0, CARTAGRA.exe 0x140331de0. False if there are no settings in it or the check value is wrong:
// `options` stays as it was. The other records go to `tasks`.
bool readConfigFile(ByteSpan file, const OptionsRules& rules, Options& options, std::vector<ConfigRecord>* tasks = nullptr);

// config2.dat: Kanon.exe 0x1400938b0 and 0x140093910, CARTAGRA.exe 0x1400ebc60 and 0x1400ebcc0.
Bytes writeConfig2File(const Options& options);
void readConfig2File(ByteSpan file, const OptionsRules& rules, Options& options);

}  // namespace nyan::luca

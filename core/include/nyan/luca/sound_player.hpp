#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "nyan/luca/ogg_tags.hpp"

namespace nyan::luca {

class GameFiles;
enum class LucaGame;  // exe_image.hpp

// The sounds of the Luca System: which file plays on which channel, how loud, and when it ends.
//
// SoundChannel is the engine's sound object, SoundPlayer the set of them that every game has, ScriptSounds the part
// that belongs to the scripts: a record per channel (it is saved with the game) and the sound commands. Decoding,
// mixing and the files are the program's business: see SoundFiles and SoundOutput.
//
// Numbers: options count to 0x8000 = full; a level (float) has 32768 = full; lengths given by scripts and the engine
// are frames of 1/60 s and become whole milliseconds, frames * 1000 / 60. All arithmetic is the exe's, in its number
// types.
// Everything here runs on one thread. The exe has a thread per file, which looks at the fades about once a millisecond;
// here tick() does what they do.
//
// All exes compute the same volumes; SoundRules holds where they differ. The code was read in Kanon.exe and
// CARTAGRA.exe and compared function by function in LUNARiA.exe and AIR.exe. The code of SummerPocketsRB.exe and
// LOOPERS.exe can't be read: nothing here is checked in them.

enum class SoundArchive : uint8_t { Music, Effect, Voice, System };

// What the archives and the tables of PARAM.PAK say about one file.
struct SoundFile {
    SoundArchive archive = SoundArchive::Effect;
    int number = 0;         // the adjustments go by it: the id - 100000 for music, - 200000 for effects
    uint16_t level = 0;     // 32767 = as recorded; 0 = not used
    int8_t quarterDb = 0;   // added to the level, in quarters of a dB
    OggRules ogg;           // how its file is read
    bool fadeTail = false;  // true for every voice, see SoundPlayer
    bool secondChannel = false;  // a system sound whose table 7 says 1 (CARTAGRA.exe 0x1401284f0 with 7), see playSystem()
    std::array<uint32_t, 8> speakers{};  // bit n: character n speaks
};

// The same from the game's files; none if there is no such sound.
std::optional<SoundFile> describeSound(const GameFiles& files, SoundArchive archive, int id);

// The program's side: the archives.
class SoundFiles {
public:
    virtual ~SoundFiles() = default;
    // The file with this id if one of these archives holds it; they are asked in this order.
    virtual std::optional<SoundFile> find(const std::vector<SoundArchive>& archives, int id) = 0;
    // True if the file is in memory; otherwise it is to be read, and the sound asks again next frame.
    virtual bool load(const SoundFile& file, int id) = 0;
};

// The program's side: decoding and output. A handle stands for one playing file.
class SoundOutput {
public:
    virtual ~SoundOutput() = default;
    // Starts a file from its beginning, silent until the first setLevel(). A looping one goes from OggTags::
    // loopEndSample() back to loopStart, without a gap and without end. 0: it can't be played.
    virtual int start(const SoundFile& file, int id, bool loop) = 0;
    // True as soon as it is heard; the sound's clock starts then.
    virtual bool running(int handle) = 0;
    // True when a sound that doesn't loop has been played to its end.
    virtual bool ended(int handle) = 0;
    // Its headers; asked for once, right after start().
    virtual OggTags tags(int handle) = 0;
    // gain: 0..1 as the exe hands it to DirectSound; see DirectSoundLevel for what that makes of it.
    virtual void setLevel(int handle, float gain, float pan) = 0;
    // Ends the sound at once; the handle is not used again.
    virtual void stop(int handle) = 0;
};

// What DirectSound plays for the gain and pan the exe gives it (Kanon.exe 0x140295800, CARTAGRA.exe 0x1402f9c20,
// LUNARiA.exe 0x140284e20, AIR.exe 0x140295a40): both become whole hundredths of a dB, and the pan only lowers the far
// side. The exe multiplies the pan by 10000, so only -1 (left), 0 and 1 (right) make sense; Windows refuses a value
// above, and the sound stays in the middle.
struct DirectSoundLevel {
    int volume = 0;  // 0 = full .. -10000 = silent
    int pan = 0;     // -10000 = left only .. 10000 = right only
    float left = 1;
    float right = 1;
};
DirectSoundLevel directSoundLevel(float gain, float pan);

// 10^(quarters * 0.25 / 20), how every adjustment in quarters of a dB is applied.
float quarterDbGain(int quarters);

// The options sounds depend on, and the adjustments of PARAM.PAK. The program fills them in from the options object
// (Kanon.exe 0x140514cc0, CARTAGRA.exe 0x140592950) and changes them when the player does.
struct SoundSettings {
    static constexpr int kFull = 0x8000;

    int effects = 0x3000;
    int system = 0x800;
    int music = 0x1400;
    int voices = 0x7800;  // applies to every sound with a character, and to the voice channels
    int master = 0x7800;

    int characters = 0;  // how many the game has; the arrays below may be shorter (missing = the default)
    std::vector<int> characterVolume;      // the player's volume per character; default full. [0] also counts for
                                           // everything on the voice channels that no character speaks
    std::vector<int> characterFactor;      // default full
    std::vector<int> characterQuarterDb;   // default 0
    std::vector<uint8_t> characterMuted;   // default 0
    std::vector<int> characterParent;      // the character whose volume counts as well; default -1 = none

    std::vector<int> musicQuarterDb;   // by SoundFile::number, from _music_adjust
    std::vector<int> effectQuarterDb;  // the same, from _se_adjust
    std::vector<int> movieQuarterDb;   // by GameFiles::findMovie(), from _movie_adjust: for task::cMovie
};

// Where the exes differ.
struct SoundRules {
    // false (Kanon.exe): a fade that is to start later is kept by the channel and starts when its time has come.
    // true (the others): the fade itself waits (slot 11 of the class cSoundCodec: CARTAGRA.exe 0x1401b58f0, LUNARiA.exe
    // 0x140153ec0, AIR.exe 0x1401596f0). A fade to a stop for good has no delay there, but SE has one when it stops
    // every channel.
    bool fadesWait = false;
    // CARTAGRA.exe: a fade to a stop that begins during another fade-out goes on sinking with that one (slots 12 and
    // 16: 0x1401b5ab0, 0x1401b5e90). The others go on from the volume there was at that moment (LUNARiA.exe 0x140154080
    // and 0x140154430, AIR.exe 0x1401598b0 and 0x140159c60).
    bool stopSinksWithFade = false;
    // CARTAGRA.exe: the command SE_WAIT also waits for an effect that was asked for and hasn't started yet, whichever
    // file it is and even if it loops.
    bool waitForStart = false;
    // All but Kanon.exe: the voice of a text that is only logged doesn't start during the fastest skip (LUNARiA.exe
    // 0x1401b82a0, AIR.exe 0x1401bff40). There the message window leaves out its voice then as well, so it has to ask
    // for this rule before startMessageVoice().
    bool hardSkipDropsLogVoice = false;
    // AIR.exe (the command SE, 0x140195ee0): an effect without a channel of its own first ends, at once, every effect
    // in 16..23 that isn't a loop, so only the last one of them is heard.
    bool oneAutomaticEffect = false;
    // AIR.exe (0x140195f6b, 0x14019663a): SE as a stop skips the fade by the stricter skip test in any case; elsewhere
    // the command's fourth operand decides between that one and the second test.
    bool stopsByStrictSkip = false;
    // AIR.exe (0x1401ff430 with 0x14003ddd0): when a state was put back and its music isn't the one that plays, the
    // script's fade of the music volume is over at once.
    bool newMusicEndsFade = false;
    // CARTAGRA.exe (0x1401b43c7): a sound with a gain above 0 makes the first pad at rest vibrate when it starts. For ten
    // frames always: the length it asks for (slot 6, 0x1402f4220) isn't known before the file has been opened.
    bool gainVibrates = false;
    // LITBUS_WIN32.exe, much older. Volumes are whole numbers at every step (0x46bf00, 0x46e010). A volume of the channel's own
    // goes before the one of a character, and without the factor of all voices. A fade that has begun stays as it is when
    // another one like it is asked for; one to a stop goes on multiplying with the other (slots 9, 10, 11: 0x46de40, 0x46df00,
    // 0x46dfc0). Asked for again, a loop goes on only if no part of it fades out (0x46b4a0, 0x46b790).
    bool early = false;
    // The numbers that the sounds of the menus have in this game's archive. The callers say Kanon.exe's: 1 none, 2 cancel, 3
    // cursor, 4 enter, 5 invalid, 6 toggle, 7 page, 8 keyword; every other number, and a 0 here, stands as it is.
    std::array<int, 9> systemNumbers{};
    // The sound with which a menu, the log, the manual or a question opens. HarmoniaFHD.exe takes the one of a decision everywhere
    // (0x14001ed30 in 0x1401cb150 and 0x14003e810, 0x1401acd80, 0x1401b50a0, 0x1401c0970, 0x1401c49b0, 0x1401d1a50, 0x1401d1c50,
    // 0x140206b30, 0x14020aff0, 0x1402fc380), the others the one of going back.
    int openSound = 2;
    // KOUSAI_TOSHI.exe 0x140192b68: a voice's gain makes the pad vibrate by the script variables 30026 (how long it waits) and 30027
    // (how long it runs, 0: as with any other sound), in ms. Every voice that starts leaves 0 in both.
    bool voiceVibratesByVariables = false;
    // planetarian_SnowGlobe.exe has every piece of music in a second form, under a number 1000 higher, and a channel for those
    // (0x140ff9580). It is started and ended together with the first one (0x1400a0f80, 0x1400a1370, 0x1400a1510, 0x1400a17f0), and the
    // setting says which of the two is heard (0x14031c9c4).
    bool secondMusic = false;

    static SoundRules kanon() { return {}; }
    // Otherwise as Kanon.exe: 0x140155020, 0x140155190, 0x1401b5f00.
    static SoundRules harmonia() {
        SoundRules rules;
        rules.openSound = 4;
        return rules;
    }
    // planetarian_SnowGlobe.exe 0x1401619b0, 0x140161b70, 0x140161f30, 0x1401c6230, 0x14015fb80.
    static SoundRules snowGlobe() {
        SoundRules rules{true, false, true, true, false, false, false};
        rules.secondMusic = true;
        return rules;
    }
    // KOUSAI_TOSHI.exe 0x140194130, 0x1401942f0, 0x1401946d0 as CARTAGRA.exe's, but for the pad and the numbers: each one is from the
    // same place as CARTAGRA.exe's (0x1400d2020 in 0x140050270, 0x1400695e0, 0x1401f7f20, 0x14024f1f0, 0x140271f50, 0x1402f2c40).
    // Data: a keyword's sound has its name.
    static SoundRules kousaiToshi() {
        SoundRules rules = cartagra();
        rules.systemNumbers = {0, 11, 1, 4, 2, 4, 2, 5, 10};
        rules.voiceVibratesByVariables = true;
        return rules;
    }
    static SoundRules cartagra() { return {true, true, true, true, false, false, false, true}; }
    static SoundRules lunaria() { return {true, false, false, true, false, false, false}; }
    static SoundRules air() { return {true, false, false, true, true, true, true}; }
    // Not checked in SummerPocketsRB.exe. fitted: by its table of functions, which is plain. 17 of the 27 functions of
    // a sound are as long as CARTAGRA.exe's (15 as LUNARiA.exe's, 8 as Kanon.exe's), among them the one that clears how
    // far the first fade was (slot 13: 195 bytes, 188 without that), and it has the test for the fastest skip that
    // Kanon.exe lacks. guess: SE_WAIT and AIR.exe's own rules, as the other three; the game's only SE_WAIT behaves the
    // same either way.
    // Data: its archive of system sounds is in the order of the alphabet, with the sounds of one of its games in front, so the
    // eight have other numbers there: they are found by their names, which are the same in every game.
    static SoundRules summerPockets() {
        SoundRules rules{true, true, false, true, false, false, false};
        rules.systemNumbers = {0, 31, 25, 26, 28, 29, 41, 32, 30};
        return rules;
    }
    // Not checked in LOOPERS.exe. fitted: Kanon.exe's, by the lengths of its functions: those for the volume and the
    // fades of a file have Kanon.exe's lengths, not the longer ones with a delay, and like Kanon.exe it lacks the test
    // for the fastest skip that the logged voices need. No stop in its scripts has a delay.
    // Data: its archive has no sound for a page, and the one for a keyword in its place. fitted: a page turns with the sound of
    // the toggle, which is the same recording as the page's in Kanon.exe's and SummerPocketsRB.exe's archives.
    static SoundRules loopers() {
        SoundRules rules;
        rules.systemNumbers = {0, 1, 2, 3, 4, 5, 6, 6, 7};
        return rules;
    }
    static SoundRules littleBusters() {
        SoundRules rules;
        rules.early = true;
        return rules;
    }
};
SoundRules soundRulesFor(LucaGame game);  // Kanon's for an unknown one

// What the rest of the engine tells the sounds: the time once per frame, the script's marks whenever they are asked for
// (SoundPlayer::scriptMarks).
struct SoundFrame {
    double now = 0;      // milliseconds of a clock that never goes back
    double frames = 0;   // 60ths of a second since the start, the count that script fades go by
    bool minimised = false;       // everything is silent while the window is minimised
    int fastRun = 0;              // the script runs without showing anything (1..5), e.g. to a saved place
    bool goingBack = false;       // the script's state is put back (class cScript, Kanon.exe +0xf07d)
    bool jumping = false;         // the script starts from a state that was put back (+0xa4f9)
    bool skipping = false;        // the second of the engine's skip tests (Kanon.exe 0x140095210)
    bool pictureOpening = false;  // a picture change waits for its files: no sound starts before they are there
    // Variable 30024 as it is: -1 unless a script sets it (it is put back to that with every message). Two things go by
    // it: how long a message waits after the voice of the one before (-1 = kGap), and what counts as passed since the
    // end when a sound is stopped (0 = kGap). There the exe reads it without its sign: -1 is 65535 ms, so nothing waits
    // after a voice that was cut off.
    int gap = -1;
    static constexpr int kGap = 600;  // ms (Kanon.exe 0x141642758, CARTAGRA.exe 0x1417c18b8)
};

// Milliseconds since a moment.
class SoundTimer {
public:
    void start(double now, double elapsed = 0) { base_ = now - elapsed; }
    double elapsed(double now) const { return now - base_; }

private:
    double base_ = 0;
};

// The volume a script gives a channel, which can move to another one (class cFadeCore<float>, used without its fades in
// and out). The members are what a save holds.
struct VolumeFade {
    float value = 1;
    float delay = 0;    // frames before it starts to move
    float elapsed = 0;  // frames
    float length = 0;   // frames; 0 = it doesn't move
    float from = 0;
    float to = 0;
    int ease = 0;       // 0 even, 1 slow start, 2 slow end, 3 both

    void set(float v) { *this = VolumeFade{v, 0, 0, 0, 0, 0, ease}; }
    // Kanon.exe 0x140025de0, CARTAGRA.exe 0x1400307b0, LUNARiA.exe 0x140027df0, AIR.exe 0x1400265d0. No frames: at
    // once.
    void fadeTo(float target, int frames, int easing = 0);
    // Moves it on by the frames that have passed. Kanon.exe 0x140025ef0, CARTAGRA.exe 0x1400308c0, LUNARiA.exe
    // 0x140027f00, AIR.exe 0x1400266e0.
    void update(float step);
};

class SoundPlayer;

// One channel (Kanon.exe: an object of 0x620 bytes, made by 0x140154c50; CARTAGRA.exe: 0x5f8, 0x1401b1940).
// A new sound takes the place of the old one, which may still be fading out; up to 16 files sound at a time.
class SoundChannel {
public:
    // Whose volume in the options the channel follows.
    enum class Volume : uint8_t { Effects, System, Music, Voices };

    struct Request {
        int id = 0;
        int mode = 0;       // 0 once; 1 once, and the script waits for the end; 2 as a loop; 4 like 0; below 0 = 0
        float volume = 1;   // the script's; levels are multiplied with it
        float pan = 0;      // -1, 0, 1
        float gain = 0;     // below 0: the levels in the archive's tables are not used
        int endMs = 0;      // stop there; 0 = the file's end
    };

    // Kanon.exe 0x140154f20, CARTAGRA.exe 0x1401b1c20, LUNARiA.exe 0x140150390, AIR.exe 0x140155a10. False: refused,
    // try again later. A loop that plays already goes on; if it is fading out, it starts again, or its fade is taken
    // back while the script goes back or jumps. An id no archive holds does nothing.
    bool play(const Request& request);
    // The same, but what sounds fades out over a second while the new one starts (Kanon.exe 0x1401554b0, CARTAGRA.exe
    // 0x1401b2170, LUNARiA.exe 0x140150910, AIR.exe 0x140155f90).
    bool crossFade(const Request& request);
    // For the next start; to be called before play() (fade in) or after it (delay). They stay until a sound starts.
    void setFadeIn(int ms) { next_.fadeInMs = ms; }
    void setDelay(int ms) { next_.delayMs = ms; }

    // Kanon.exe 0x1401558a0, CARTAGRA.exe 0x1401b2530, LUNARiA.exe 0x140150d00, AIR.exe 0x140156350: with frames a
    // fade-out, otherwise the end at once; then a sound that was asked for is forgotten, too.
    void stop(int frames = 0);
    // Kanon.exe 0x140155a30, CARTAGRA.exe 0x1401b2680, LUNARiA.exe 0x140150e90, AIR.exe 0x1401564a0: fades out and
    // stops. A later play() of the same loop can take the fade back. delay: frames before it starts.
    void fadeOut(int frames, int delay = 0);
    // Kanon.exe 0x140155db0, CARTAGRA.exe 0x1401b2a50, LUNARiA.exe 0x140151260, AIR.exe 0x140156870: fades out for
    // good.
    void fadeOutStop(int frames, int delay = 0);
    // Takes fade-outs back that are not for good (Kanon.exe 0x140155bd0, CARTAGRA.exe 0x1401b2870, LUNARiA.exe
    // 0x140151080, AIR.exe 0x140156690).
    void cancelFadeOut();
    // Turns those into ones for good (slot 13 of every file).
    void keepFadingOut();
    // A fade-out for good that has more than `ms` left ends now (Kanon.exe 0x140155ce0, CARTAGRA.exe 0x1401b2980,
    // LUNARiA.exe 0x140151190, AIR.exe 0x1401567a0); for one file it is slot 15 of the codec (Kanon.exe 0x140159170).
    void endFade(int ms);
    // While a cross fade runs: ends it, only the new sound stays (Kanon.exe 0x1401564a0, CARTAGRA.exe 0x1401b3100,
    // LUNARiA.exe 0x140151910, AIR.exe 0x140156f20).
    void endCrossFade();

    bool busy() const { return state_ != 0; }
    bool looping() const { return state_ != 0 && now_.loop; }   // Kanon.exe 0x1401ae350
    bool stopping() const { return state_ > 11 || state_ < 0; }  // Kanon.exe 0x140157fc0
    bool playing() const { return state_ == 11; }
    bool halted() const { return state_ == 12; }
    bool askedFor() const { return state_ == 1; }
    bool active() const { return 0 < state_; }
    // Asked for, but not started yet (Kanon.exe 0x140157f80, CARTAGRA.exe 0x1401b4be0).
    bool starting() const;
    bool requested() const { return next_.id != 0; }
    bool allFadingOut() const;   // Kanon.exe 0x140155f70: something sounds, and all of it fades out
    bool someFadingOut() const;  // Kanon.exe 0x140156210: some of it does and some doesn't
    int id() const { return now_.id; }
    int requestedId() const { return next_.id; }
    bool scriptWaits() const { return state_ != 0 && now_.once; }  // it was played with mode 1
    float gain() const { return now_.gain; }
    void setOnce(bool once) { now_.once = once; }
    // Milliseconds since it was heard first, -1 if it isn't sounding (Kanon.exe 0x140157e30, CARTAGRA.exe 0x1401b4ab0,
    // LUNARiA.exe 0x1401530a0, AIR.exe 0x140158800).
    double position() const;
    // Milliseconds since the last sound ended, 0 while something sounds. After a stop: see SoundFrame::gap. The message
    // log waits by it before it plays the next voice (Kanon.exe 0x140157f20, CARTAGRA.exe 0x1401b4b70, LUNARiA.exe
    // 0x140153160, AIR.exe 0x1401588c0; the log: Kanon.exe
    // 0x140033980).
    double sinceEnd() const;

    // While it is set, the script's volume comes from there (the object's +0x390).
    void follow(const VolumeFade* volume) { follow_ = volume; }
    const VolumeFade* followed() const { return follow_; }

    // The character who speaks in the sound that plays, -1 = none.
    int speaker() const { return speaker_; }
    // 0..32768: what the options, the character and the script's volume leave of the sound (Kanon.exe 0x140156670,
    // CARTAGRA.exe 0x1401b32a0, LUNARiA.exe 0x140151ab0, AIR.exe 0x1401570c0).
    float level() const { return level_; }
    // The same with the file's own levels and the fades, of what sounds (0 if nothing).
    int loudness() const;
    // How many files sound.
    int sounding() const;
    // True if the file is in memory, otherwise asks for it (Kanon.exe 0x1401ad800, 0x1401ad7d0). True for an id that no
    // archive holds, where the exe would wait for ever.
    bool load(int id);
    bool holds(int id) const;  // one of the channel's archives has a file with that number
    // Forgets fades that were to start later.
    void dropLaterFades() { laterFadeOut_ = laterFadeStop_ = -1; }

    // ---- wanted by others
    // Counts instead of the options' volume (0..32768) as long as it is set: the music page has one of its own (Kanon.exe
    // 0x1400822d0 sets +0xb8 to 0 and glides the fader at +0x20; the page has that fader and puts its value here in every
    // frame). The title takes it away again (0x14031fdc0, +0xb8 = the options' number).
    std::optional<int> ownVolume;
    // LITBUS_WIN32.exe +0x74 points to a character's volume: the one that a voice follows whose file names no character
    // (0x46bf00). Only the page of the options that lets them be heard sets another one than the first (0x512a4b).
    int voiceOf = 0;
    float share = 1.0f;  // one more factor: SoundRules::secondMusic, planetarian_SnowGlobe.exe +0x468

private:
    friend class SoundPlayer;

    // The engine keeps two of these: of the sound that plays and of the one that is to follow.
    struct Info {
        int id = 0;
        SoundFile file;
        bool once = false;
        bool loop = false;
        float volume = 1;
        float pan = 0;
        float gain = 0;
        int endMs = 0;
        int fadeInMs = 0;
        int delayMs = 0;
    };

    // One file that sounds (class cSoundCodec).
    struct Codec {
        int state = 0;  // 0 free, 1 asked for, 10 starting, 11 heard, -1 to be stopped
        int handle = 0;
        int id = 0;
        SoundFile file;
        bool loop = false;
        OggTags tags;
        int place = -1;       // in SoundPlayer::places_, below 0 = this codec isn't in use
        uint32_t serial = 0;  // counts up with every start
        SoundTimer play;
        float gain = -1;     // from the archive's tables; below 0: not used
        float heldOut = -1;  // the channel's level when the fade began, below 0 = none
        float heldStop = std::numeric_limits<float>::quiet_NaN();
        int volume = 0;      // computed last
        int sentVolume = -1;
        float sentPan = 0;

        // Fade A can be taken back, fade B ends in a stop. States: 1 in, 2 out, -1 over.
        int out = 0;
        SoundTimer outTimer;
        int outLength = 0;
        int outDelay = 0;
        int stop = 0;
        SoundTimer stopTimer;
        int stopLength = 0;
        int stopFrom = 0;      // the volume it starts from
        double outAtStop = 0;  // SoundRules::stopSinksWithFade: how far fade A was then
        bool fadesOut() const { return out < 0 || out == 2 || stop < 0 || stop == 2; }
    };

    // What the music's channel is told is told to the channel of the second form as well.
    SoundChannel* second() const;

    SoundChannel(SoundPlayer& player, std::vector<SoundArchive> archives, Volume volume, int atOnce)
        : player_(player), archives_(std::move(archives)), follows_(volume), atOnce_(atOnce) {}

    bool request(const Request& request, int fadeFrames);
    bool replayed(bool crossFade);
    bool replayedEarly(bool crossFade);
    void updateLevelEarly();
    int codecVolumeEarly(const Codec& codec) const;
    void step();
    void tick();
    void halt();
    void haltEarly();
    void forgetRequest() { next_.id = 0; }
    void setGap();
    void updateLevel();
    int pickSpeaker(const std::array<uint32_t, 8>& speakers) const;
    float scriptVolume() const { return follow_ ? follow_->value : now_.volume; }
    bool startCodec();

    void codecFadeOut(Codec& codec, int frames, int delay);
    void codecFadeStop(Codec& codec, int frames);
    void codecKeepFading(Codec& codec);
    void codecCancelFade(Codec& codec);
    void codecStop(Codec& codec);
    int codecVolume(const Codec& codec, bool perFile);

    SoundPlayer& player_;
    std::vector<SoundArchive> archives_;
    Volume follows_;
    int atOnce_;  // how many may sound at once; 0 = a new sound replaces the old one

    Info now_, next_;
    int state_ = 0;  // 0 idle, 1 asked for, 10 starting, 11 playing, 12 stopping, -1 to be stopped
    int step_ = 0;
    std::array<Codec, 16> codecs_;
    int current_ = 0;
    SoundTimer delay_;
    SoundTimer ended_;
    int gap_ = 0;
    const VolumeFade* follow_ = nullptr;
    int speaker_ = -1;
    float level_ = 0;
    float lastLevel_ = 0;

    // Kanon.exe: fades that start later.
    int laterFadeOut_ = -1;
    int laterFadeStop_ = -1;
    double laterFrame_ = 0;
};

// Every channel of a game (made in cMainThread's slot 1, Kanon.exe 0x1402b7310).
//
// The channels share 64 players for files, each with a memory of its own, and that is heard: a voice is faded out over
// its last samples (6144 before its end by a clock that is 125 ms ahead of the sound, over the time of 1536 samples, 3072
// if it is mono), but this fade doesn't set the volume it
// starts from. It uses the one that the last fade to a stop on the same player started from, whatever sounded then. A
// player that never had one makes the voice silent at that point. So the players are kept here as the exe picks them:
// the first one that is free.
class SoundPlayer {
public:
    static constexpr int kEffects = 24;
    static constexpr int kVoices = 4;

    SoundPlayer(SoundFiles& files, SoundOutput& output, const SoundRules& rules = {});
    ~SoundPlayer();
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;

    SoundSettings settings;
    // SoundRules::gainVibrates; called for every voice with voiceVibratesByVariables, with whether it has a gain.
    std::function<void(bool voice, bool gain)> vibrates;
    std::function<void(int id)> missing;  // a sound that no archive of its channel holds; the exe goes on without a word

    // Once per frame: every channel starts what is due and ends what is over (Kanon.exe 0x140157d20, CARTAGRA.exe
    // 0x1401b4990, LUNARiA.exe 0x140152f80, AIR.exe 0x1401586e0). The exe does it twice per frame, before and after the
    // tasks ran.
    void update(const SoundFrame& frame);
    // The part the exe's sound threads do: starts files, moves fades on, sets the levels. update() does it too; between
    // frames it may be called as often as the volumes are to follow the fades.
    void tick(double now);
    const SoundFrame& frame() {
        if (scriptMarks) scriptMarks(frame_);
        return frame_;
    }
    // Fills everything of the frame below `minimised`. The exe has no copy: each place that asks reads the script's own marks,
    // which change in the middle of a frame (Kanon.exe 0x1414e0010, 0x1414dffcd, 0x1414db449).
    std::function<void(SoundFrame&)> scriptMarks;
    const SoundRules& rules() const { return rules_; }

    SoundChannel& music() { return channels_[kEffects]; }
    SoundChannel& effect(int channel) { return channels_[static_cast<size_t>(channel)]; }
    SoundChannel& voice(int channel) { return channels_[static_cast<size_t>(kEffects + 1 + channel)]; }
    // For names and samples in menus.
    SoundChannel& systemVoice(int channel) { return channels_[static_cast<size_t>(kEffects + 1 + kVoices + channel)]; }
    // Clicks and the like: up to four at once.
    SoundChannel& system() { return channels_[kEffects + 1 + kVoices + 2]; }
    // ---- wanted by others (the menus of CARTAGRA.exe)
    // CARTAGRA.exe's second object for system sounds, 0x140fe32f0: as the first (0x140fe2cf0), but two at once (its +0xf4,
    // set beside the first one's 4). The other exes have none, and nothing plays on it there.
    SoundChannel& system2() { return channels_[kEffects + 1 + kVoices + 3]; }
    // A menu's sound as CARTAGRA.exe plays it, 0x1400f4ec0(id, volume): on the second channel if the system sounds' table 7
    // has 1 for it (0x1401284f0; no archive of the game sets it), else on the first; mode -1. With the other exes' files
    // table 7 is empty, and this is system().play().
    // SoundRules::secondMusic: the second form of the music is heard, not the first.
    void hearSecondMusic(bool second);
    bool playSystem(int id, float volume = 1.0f);
    int systemNumber(int id) const;  // SoundRules::systemNumbers

private:
    friend class SoundChannel;
    friend class ScriptSounds;
    static constexpr size_t kSecondMusic = kEffects + 1 + kVoices + 4;

    SoundFiles& files_;
    SoundOutput& output_;
    SoundRules rules_;
    SoundFrame frame_;
    std::vector<SoundChannel> channels_;

    struct Place {
        bool used = false;
        int stopFrom = 0;
    };
    std::array<Place, 64> places_;  // Kanon.exe 0x14150eb90
    uint32_t serial_ = 0;
};

// What a script keeps about one channel; part of its state, so it is saved and restored with it (Kanon.exe 0xb0 bytes,
// CARTAGRA.exe 0xa8).
struct SoundRecord {
    int id = 0;
    int mode = 0;  // as in SoundChannel::Request, but 4 = play once and keep: it sounds again after a load
    VolumeFade volume;
    int pan = 0;
    float gain = 0;
    int endMs = 0;         // nothing sets it to anything but 0; CARTAGRA.exe doesn't have it
    bool sounded = false;  // mode 4: it has played already
};

// All records of one script context (Kanon.exe +0xb60, +0xc10, +0x24e0; CARTAGRA.exe +0xb88, +0xc30, +0x2448).
struct SoundRecords {
    SoundRecord music;
    std::array<SoundRecord, SoundPlayer::kEffects> effects;
    uint32_t picked = 0;  // effect channels that SE commands in a row have picked; every other command clears it
};

// What the sound commands look at besides the sounds; the script fills it in before it runs commands.
struct SoundMoment {
    bool fast = false;     // the script runs without showing anything (Kanon.exe 0x140095c50)
    bool quiet = false;    // that, or the other way of running it silently (Kanon.exe 0x140095c60)
    // The three skip tests (Kanon.exe 0x140094f70, 0x140095210, 0x1400953d0). The first one also asks whether a sound
    // command waits (ScriptSounds::waiting); skipWait is its answer when one does.
    bool skipA = false, skipWait = false, skipB = false, skipC = false;
    bool hardSkip = false;  // the fastest one, Kanon.exe 0x140095b00
    bool confirm = false;   // the script has the input, and the player pressed the decide key or tapped
    bool swipe = false;     // the player swipes forward
    bool runMode = false;   // the text runs on by itself (Kanon.exe 0x140bf6818 isn't 0)
};

// How a script goes on after a sound command.
enum class SoundNext : uint8_t {
    GoOn,   // with the next command, in this frame
    Yield,  // with the next command, in the next frame
    Again,  // with the same command, in the next frame
};

// A command behind the one that runs, as the look-aheads of the sound commands need it.
struct SoundAhead {
    enum class Kind : uint8_t {
        Flow,        // it only steers the script (IF, GOTO, EQU, ...) and has been run on the copy
        Effect,      // SE: channel, id, mode
        EndOfSkip,   // FFSTOP
        StopEffect,  // SE_STOP
        Volume,      // VOLUME: kind, channel, volume, frames
        Shows,       // MESSAGE, WAIT, DRAW, WIPE: what sounds has to sound now
        Other,       // any other command with a number from 53 to 124
        End,         // everything else
        Stopped,     // the copy doesn't run any more
    };
    Kind kind = Kind::End;
    int channel = 0;
    int id = 0;
    int mode = 0;
    int target = 0;  // VOLUME: 0 music, 1 effect
    float volume = 0;
    int frames = 0;
};

// Walks over the commands that follow, on a copy of the script's state.
class SoundLookAhead {
public:
    virtual ~SoundLookAhead() = default;
    // Back to the command behind the one that runs.
    virtual void restart() = 0;
    virtual SoundAhead next() = 0;
};

// The sound commands (sound.md section 6). Operands that a script leaves out have the values the structs start with.
class ScriptSounds {
public:
    // With the main context's records (Context::sounds), which have to outlive it: the channels' volumes follow them.
    ScriptSounds(SoundPlayer& player, SoundRecords& records)
        : music(records.music), effects(records.effects), picked(records.picked), player_(player) {}
    // With records of its own.
    explicit ScriptSounds(SoundPlayer& player) : ScriptSounds(player, std::make_unique<SoundRecords>()) {}
    ~ScriptSounds();
    ScriptSounds(const ScriptSounds&) = delete;
    ScriptSounds& operator=(const ScriptSounds&) = delete;

    // The script's state.
    SoundRecord& music;
    std::array<SoundRecord, SoundPlayer::kEffects>& effects;
    uint32_t& picked;

    SoundMoment moment;
    // A command waits for a sound (Kanon.exe 0x1414dffe8 = 1): keys count as skipping then. The script clears it when
    // it clears its own mark for other waits.
    bool waiting = false;
    // Marks a piece of music as heard. May be empty.
    std::function<void(int id)> heard;

    // --- What the commands are made of -------------------------------------------------------------------------------
    // Kanon.exe 0x14009aad0, CARTAGRA.exe 0x1400f41c0, LUNARiA.exe 0x14009aac0, AIR.exe 0x14009ae40.
    void playMusic(int id, int mode, float volume, int delayMs = 0);
    // Kanon.exe 0x14009ac60, CARTAGRA.exe 0x1400f4370, LUNARiA.exe 0x14009ac50, AIR.exe 0x14009afd0.
    void crossFadeMusic(int id, float volume, int frames);
    // Kanon.exe 0x14009adf0, CARTAGRA.exe 0x1400f4520, LUNARiA.exe 0x14009ade0, AIR.exe 0x14009b160. No frames: 8, for
    // good.
    void stopMusic(int frames, bool forGood);

    struct Effect {
        int channel = -1;  // 0..15 belong to the script; below 0: one of 16..23 that is free
        int id = 0;
        int mode = 0;
        float volume = 1;
        int pan = 0;
        float gain = 0;
        int delayMs = 0;
        int endMs = 0;
    };
    // Kanon.exe 0x14009af20, CARTAGRA.exe 0x1400f4620, LUNARiA.exe 0x14009aee0, AIR.exe 0x14009b260. The channel, or -1
    // if it was refused.
    int playEffect(const Effect& effect);
    // Kanon.exe 0x14009b5c0, CARTAGRA.exe 0x1400f4df0, LUNARiA.exe 0x14009b580, AIR.exe 0x14009b910.
    void stopEffect(int channel, int frames, int delay);
    // Kanon.exe 0x14009b640, CARTAGRA.exe 0x1400f4e70, LUNARiA.exe 0x14009b600, AIR.exe 0x14009b990.
    void stopVoices(int frames = 8);
    // A free channel of 16..23, -1 if there is none (Kanon.exe 0x14018b660, CARTAGRA.exe 0x1401ebbb0, LUNARiA.exe
    // 0x140187670, AIR.exe 0x14018ccc0).
    int pickEffect(uint32_t taken) const;

    // --- The commands ------------------------------------------------------------------------------------------------
    struct Bgm {
        int id = 0;  // the script gives the value of variable -id for an id below 0
        int frames = 0;
        bool forGood = false;  // only with id 0
        int mode = 2;
        float volume = 1;
        bool cross = false;
        int delay = 0;          // frames
        bool unmarked = false;  // variable 26033: in a fast run the music isn't marked as heard
    };
    SoundNext bgm(Bgm command, SoundLookAhead& ahead);  // 107
    SoundNext bgmWaitStart() const;                     // 108
    SoundNext bgmWaitFade();                            // 109
    SoundNext bgmEndFade();                             // 112

    struct Se {
        int channel = -1;
        int id = 0;
        // id 0: stop
        int frames = 0;
        bool forGood = false;
        bool hard = false;     // skipping counts only by the stricter test
        // id not 0: play
        int mode = 0;
        float volume = -1;     // below 0 = 1
        int pan = 0;
        int fadeIn = 0;
        float gain = 0;
        int delay = 0;         // both forms, frames
        int end = 0;           // frames
    };
    SoundNext se(const Se& command, SoundLookAhead& ahead);  // 113
    // 114. which: below 0 the picked channels, up to 999 a channel, else an id.
    SoundNext seStop(int which, int frames, SoundLookAhead& ahead);
    SoundNext seWait(int channel, int id);                   // 115
    SoundNext seWaitFade(int channel);                       // 117
    // 118. target: 0 music, 1 effects (a channel below 0: 0..15).
    SoundNext volume(int target, int channel, float volume, int frames, int delay, SoundLookAhead& ahead);

    SoundNext voice(int id);      // 46 with an id; loading the voices that follow ahead of time is left to the script
    SoundNext voiceWait(int ms);  // 46 with id 0 and a time above 0
    // 46 with id 0 and no time: until the voice is over or the player goes on. cancel, advance: the player pressed that
    // key (or clicked) just now, and the message log isn't open. voiceGoesOn: the option that a voice isn't cut off.
    // `runMode` is given what the exe's 0x140bf6818 becomes: true (1, the text runs on) after a cancel.
    SoundNext voiceHold(bool cancel, bool advance, bool voiceGoesOn, bool& runMode);
    SoundNext voiceStop();        // 47

    // The voice of a message (36), step by step; the script and the message window decide when each one is asked for.
    // A text with a voice that goes on in the window of the one before it waits for that one's voice: while it plays,
    // and for a while after its end (SoundFrame::gap). True: wait.
    bool voiceBefore();
    // Loads the voice. voiceGoesOn (an option): a voice isn't cut off when the player goes on; the old one has to go
    // here, with the next message that has a voice.
    SoundNext messageVoice(int id, bool voiceGoesOn);
    // When the text opens, unless it is being skipped (part of slot 12 of the class cMessageWin: Kanon.exe 0x1401d0a80,
    // CARTAGRA.exe 0x140233fb0, LUNARiA.exe 0x1401ce000, AIR.exe 0x1401d5f40). False: the voice before still fades out,
    // try again next frame.
    bool startMessageVoice(int id);
    // The voice of a text that is only logged (43), Kanon.exe 0x1401bb300, CARTAGRA.exe 0x14021cb00, LUNARiA.exe
    // 0x1401b82a0, AIR.exe 0x1401bff40: on that voice channel, or on a free one if it is below 0 or the old voices have
    // to go. Returns the channel.
    int logVoice(int channel, int id, bool voiceGoesOn);
    // The first half of it, for a voice that has to wait (the save menu is open): ends the old ones, picks the channel.
    int logVoiceChannel(int channel, bool voiceGoesOn);

    // 129, and 127 without strength or while skipping (the second skip test): also ends the effects that belong to a
    // rumble, the ones with a gain below 0.
    void vibrationStop();

    // --- Every frame, before the script runs commands (Kanon.exe 0x1401f96a0 and 0x1401fb960) ------------------------
    // Moves the volumes on. `running`: the script isn't held (its effects follow the records' volumes only then).
    void updateVolumes(float step, bool running);
    // Keeps the looping effects sounding that the records name. True if the script has to wait for one. `restored`: the
    // screen and the sounds are being made again from a state that was put back (+0xa4fa).
    bool keepEffects(bool restored);
    // Once after a state was put back: the music the record names. True if this has to wait for the old one to fade.
    // `stepBack`: it went back by one text (+0xf07c). `idBefore`: the music's id before (+0x6508).
    bool keepMusic(bool restored, bool stepBack, int idBefore);
    // When a jump forward is over (+0xf0c0 is 7): the music the record names, while the old one still fades out.
    void musicAfterJump();
    // An effect with mode 1 holds the script until it ends. True while one does.
    bool waitForOnce();
    // When a state is put back, right after the records are the old ones again: ends what they don't name (Kanon.exe
    // 0x140204e60, CARTAGRA.exe 0x14026a720, LUNARiA.exe 0x1402021b0, AIR.exe 0x14020ac80). `before`: the effects'
    // records as they were. True if keepMusic() is needed.
    bool restore(const std::array<SoundRecord, SoundPlayer::kEffects>& before, bool stepBack);

private:
    ScriptSounds(SoundPlayer& player, std::unique_ptr<SoundRecords> own) : ScriptSounds(player, *own) { own_ = std::move(own); }
    bool play(SoundChannel& channel, const SoundRecord& record);
    bool fastRun() const;

    std::unique_ptr<SoundRecords> own_;
    SoundPlayer& player_;
    uint32_t frameTaken_ = 0;  // channels playEffect() has picked itself in this frame (Kanon.exe 0x140593b20)
};

// The level of a movie's sound (class task::cMovie, Kanon.exe 0x1402d3060, CARTAGRA.exe 0x1403357b0, slot 12 in
// LUNARiA.exe and AIR.exe 0x1402d1590), 0..1.
struct MovieLevel {
    int music = 0x1400;  // the option it follows: the music's (Kanon.exe, LUNARiA.exe, AIR.exe); CARTAGRA.exe: the
                         // videos', and the music's while the movie fades out. fitted: the music's for
                         // SummerPocketsRB.exe, whose options have no volume for videos. guess: for LOOPERS.exe, too
    // What that option is by default (OptionsRules::defaults); a movie is at full level from there on. 0x1400 in
    // Kanon.exe, 0x2800 in CARTAGRA.exe, 0x1c00 in LUNARiA.exe, 0x18e2 in AIR.exe.
    int musicDefault = 0x1400;
    int variable = 0;           // variable 30023: sixteenths to add
    std::optional<int> quarterDb;  // from _movie_adjust, if the movie has a number (GameFiles::findMovie())
    float operand = 1;          // the command's
    int fade = -1;              // the task's own fade, 0x8000 = full; below 0: none
    int fadeAlpha = -1;         // 0..255 while it fades out, else below 0
    int master = 0x7800;
};
float movieGain(const MovieLevel& level);

}  // namespace nyan::luca

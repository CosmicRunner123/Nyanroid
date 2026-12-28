// The settings of the engine's oldest version (class cConfig, LITBUS_WIN32.exe vtable 0x79aac4, object 0x88e510) and its
// config.dat: another order than the later exes', no blocks, no check value, a file of a fixed size. See config_file.hpp.

#include "config_early.hpp"

#include "nyan/luca/save_stream.hpp"

namespace nyan::luca {

namespace {

constexpr size_t kFileSize = 0x10000;  // LITBUS_WIN32.exe 0x50c660
constexpr size_t kFile2Size = 0x800;
constexpr int kCharacters = 15;        // 0xf5e8f8, set in 0x513c40

void put(SaveWriter& out, const Options& o, std::initializer_list<int Options::*> fields) {
    for (int Options::* field : fields) out.u8(static_cast<uint32_t>(o.*field));
}

void take(SaveReader& in, Options& o, std::initializer_list<int Options::*> fields) {
    for (int Options::* field : fields) o.*field = in.i8();
}

}  // namespace

// Defaults 0x5116b0 over 0x42c570. `language`: Japanese on a Japanese Windows, else English.
OptionsRules OptionsRules::littleBusters(int language) {
    OptionsRules rules;
    rules.earlyForm = true;
    rules.readTextsOffIsOne = true;  // and 2: only choices
    rules.languages = {0, 1};
    Options& o = rules.defaults;
    o.language = o.languageIndex = language == 0 ? 0 : 1;
    o.languageShown = {true, true, false};
    o.baseWait = 2;
    o.windowTransparency = 0x90;
    o.readTexts = 1;
    o.masterVolume = 0x8000;
    o.videoVolume = 0x7000;  // +0x138: in no file and on no page
    o.characterVolume.assign(kCharacters, Options::kFull);
    o.wheelUp = 2;
    o.gestures = 1;
    o.twoFingers = 0;
    o.pageUpKey = 0;
    o.wheelTurnsPages = 0;  // +0x78: written, but never read back, and no page sets it
    o.own = {1};  // +0x24c: the date display
    o.soundOutput = 0;  // +0x248
    return rules;
}

// 0x511740
Bytes writeEarlyOptions(const Options& o) {
    SaveWriter out;
    for (int Options::* field : {&Options::effectVolume, &Options::musicVolume, &Options::systemVolume}) out.u32(static_cast<uint32_t>(o.*field));
    out.u8(kCharacters);
    for (size_t i = 0; i < kCharacters; ++i) {
        out.u32(static_cast<uint32_t>(i < o.characterVolume.size() ? o.characterVolume[i] : Options::kFull));
    }
    out.u32(static_cast<uint32_t>(o.voiceVolume));
    out.u32(static_cast<uint32_t>(o.systemVoiceVolume));
    put(out, o, {&Options::skipAll, &Options::font, &Options::textSpeed, &Options::readTexts, &Options::readColour, &Options::choicePlace, &Options::early30});
    out.bit(o.swipeReversed != 0);
    out.bit(o.dragReversed != 0);
    out.bit(o.early24 != 0);
    put(out, o, {&Options::characterWait, &Options::baseWait, &Options::keepVoice, &Options::skipKeyToggles, &Options::rewindKeyToggles, &Options::saveKey});
    out.u16(static_cast<uint32_t>(o.windowTransparency));
    put(out, o, {&Options::rightKey, &Options::leftKey, &Options::readColourSet, &Options::early68, &Options::systemVoice, &Options::language,
                 &Options::twoFingers, &Options::fullScreen, &Options::fullScreenBefore, &Options::wheelTurnsPages, &Options::wheelUp, &Options::wheelDown,
                 &Options::lowResolutionMovies, &Options::pageUpKey});
    out.u16(static_cast<uint32_t>(o.windowSize));
    put(out, o, {&Options::gestures});
    out.u8(static_cast<uint32_t>(o.own.empty() ? 1 : o.own[0]));
    put(out, o, {&Options::keywordMarks, &Options::processPriority, &Options::snapPointer, &Options::upKey});
    out.u32(static_cast<uint32_t>(o.masterVolume));
    return out.take();
}

// 0x512010. What the bytes don't have is 0 but for a few; the window's values and the movies' are passed over.
void readEarlyOptions(ByteSpan bytes, const OptionsRules& rules, Options& o) {
    const Options& defaults = rules.defaults;
    SaveReader in(bytes);
    for (int Options::* field : {&Options::effectVolume, &Options::musicVolume, &Options::systemVolume}) o.*field = in.i32();
    o.characterVolume.resize(kCharacters);
    const int characters = in.i8();
    for (int i = 0; i < characters; ++i) {
        const int volume = in.i32();
        if (i < kCharacters) o.characterVolume[static_cast<size_t>(i)] = volume;
    }
    o.voiceVolume = in.i32();
    o.systemVoiceVolume = in.i32(defaults.systemVoiceVolume);
    take(in, o, {&Options::skipAll, &Options::font, &Options::textSpeed, &Options::readTexts, &Options::readColour, &Options::choicePlace, &Options::early30});
    o.swipeReversed = in.bit();
    o.dragReversed = in.bit();
    o.early24 = in.bit();
    take(in, o, {&Options::characterWait, &Options::baseWait, &Options::keepVoice, &Options::skipKeyToggles, &Options::rewindKeyToggles, &Options::saveKey});
    o.windowTransparency = in.i16(-1);
    if (o.windowTransparency == -1) o.windowTransparency = defaults.windowTransparency;
    take(in, o, {&Options::rightKey, &Options::leftKey, &Options::readColourSet, &Options::early68, &Options::systemVoice, &Options::language, &Options::twoFingers});
    if (o.language > 1) o.language = 0;
    o.languageIndex = o.language;
    for (int i = 0; i < 3; ++i) in.u8();  // +0x6c, +0x74, +0x78
    o.wheelUp = in.i8(2);
    o.wheelDown = in.i8();
    in.u8();  // +0x8c
    o.pageUpKey = in.i8();
    in.u16();  // +0x90
    o.gestures = in.i8(1);
    o.own.assign(1, in.i8(1));
    o.keywordMarks = in.i8(1);
    take(in, o, {&Options::processPriority, &Options::snapPointer, &Options::upKey});
    o.masterVolume = in.i32(defaults.masterVolume);
}

namespace {
// Both files begin with the size of the settings, counted from the start, and a name.
Bytes headed(const char* name, const Bytes& settings, const Bytes& behind, size_t fileSize) {
    SaveWriter out;
    out.u32(0);
    out.string(name);
    out.bytes(settings);
    out.patch32(0, static_cast<uint32_t>(out.size()));
    out.bytes(behind);
    Bytes file = out.take();
    file.resize(fileSize);
    return file;
}
}  // namespace

// The second part of 0x50c660.
Bytes writeEarlyConfig2File(const Options& o) {
    SaveWriter out;
    put(out, o, {&Options::lowResolutionMovies, &Options::fullScreen, &Options::fullScreenBefore});
    out.u16(static_cast<uint32_t>(o.windowSize));
    put(out, o, {&Options::processPriority, &Options::soundOutput});
    return headed("config2", out.take(), {}, kFile2Size);
}

// The second part of 0x50c9e0. (If the program has not come to its end the last time, or runs twice, the exe passes over the window's
// three values: a file "running" says so.)
void readEarlyConfig2File(ByteSpan file, Options& o) {
    Bytes whole(file.begin(), file.end());
    whole.resize(kFile2Size);
    SaveReader in(whole);
    if (in.u32() == 0 || in.string() != "config2") return;
    take(in, o, {&Options::lowResolutionMovies, &Options::fullScreen, &Options::fullScreenBefore});
    if (o.fullScreen > 1) o.fullScreen = o.fullScreenBefore = 0;
    o.windowSize = in.i16();
    take(in, o, {&Options::processPriority});
    o.soundOutput = in.i8() == 1 ? 1 : 0;
}

// 0x50c660: the size of the record counts from the start of the file.
Bytes writeEarlyConfigFile(const Options& options, const std::vector<ConfigRecord>& tasks) {
    return headed("config", writeEarlyOptions(options), writeConfigRecords(tasks), kFileSize);
}

// 0x50c9e0. Another name stands for a file without anything in it; a size that is too long ends with the file.
bool readEarlyConfigFile(ByteSpan file, const OptionsRules& rules, Options& options, std::vector<ConfigRecord>* tasks) {
    if (tasks) tasks->clear();
    Bytes whole(file.begin(), file.end());
    whole.resize(kFileSize);  // the exe reads into a buffer of this size that is empty at first
    SaveReader in(whole);
    const uint32_t size = in.u32();
    if (size == 0 || in.string() != "config") return false;
    const size_t end = size < whole.size() ? size : whole.size();
    readEarlyOptions(ByteSpan(whole).subspan(in.pos(), end > in.pos() ? end - in.pos() : 0), rules, options);
    if (tasks) *tasks = readConfigRecords(ByteSpan(whole).subspan(end));
    return true;
}

}  // namespace nyan::luca

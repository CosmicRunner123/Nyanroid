#include "nyan/luca/config_file.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

#include "nyan/luca/exe_image.hpp"
#include "config_early.hpp"
#include "nyan/luca/save_stream.hpp"

namespace nyan::luca {

namespace {

bool sameWithoutCase(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

// The settings are in blocks of {u16 length, bytes}.
template <class Fill>
void writeBlock(SaveWriter& out, Fill fill) {
    out.u16(0);
    const size_t start = out.size();
    fill();
    out.patch16(start - 2, static_cast<uint16_t>(out.size() - start));
}

SaveReader readBlock(SaveReader& in) {
    const int16_t length = in.i16();
    return in.sub(length > 0 ? static_cast<size_t>(length) : 0);
}

// Whether both are as long and have the same seven blocks.
bool sameBlocks(ByteSpan a, ByteSpan b) {
    if (a.size() != b.size()) return false;
    SaveReader x(a.subspan(std::min<size_t>(a.size(), 8))), y(b.subspan(std::min<size_t>(b.size(), 8)));
    for (int i = 0; i < 7; ++i) {
        const uint16_t length = x.u16();
        if (length != y.u16()) return false;
        x.skip(length);
        y.skip(length);
    }
    return true;
}

using Field = int Options::*;

constexpr Field kVolumes[] = {&Options::effectVolume, &Options::musicVolume,       &Options::systemVolume,
                              &Options::voiceVolume,  &Options::systemVoiceVolume, &Options::masterVolume};
// The settings that are single bytes, in the file's order. Two bits come after the first seven, a u16 after the next six.
constexpr Field kPlay1[] = {&Options::skipAll,   &Options::font,       &Options::secondFont, &Options::textSpeed,
                            &Options::readTexts, &Options::readColour, &Options::choicePlace};
constexpr Field kPlay2[] = {&Options::characterWait,  &Options::baseWait,         &Options::keepVoice,
                            &Options::skipKeyToggles, &Options::rewindKeyToggles, &Options::saveKey};
constexpr Field kPlay3[] = {&Options::rightKey, &Options::leftKey,       &Options::rumble, &Options::systemVoice,
                            &Options::language, &Options::languageIndex, &Options::unused, &Options::twoFingers};
constexpr Field kInput[] = {&Options::wheelUp,         &Options::wheelDown,   &Options::gestures,
                            &Options::snapPointer,     &Options::rightClick,  &Options::wheelButton,
                            &Options::bothButtons,     &Options::sideButtons, &Options::pageUpKey,
                            &Options::wheelTurnsPages, &Options::askToSaveOnExit, &Options::firstCursor,
                            &Options::loadKey,         &Options::upKey,       &Options::shortcutMenu};

template <size_t N>
void writeBytes(SaveWriter& out, const Options& o, const Field (&fields)[N]) {
    for (Field field : fields) out.u8(static_cast<uint32_t>(o.*field));
}

template <size_t N>
void readBytes(SaveReader& in, Options& o, const Options& defaults, const Field (&fields)[N]) {
    for (Field field : fields) o.*field = in.i8(static_cast<int8_t>(defaults.*field));
}

OptionsRules rulesOf(Options defaults, int characters, int language) {
    OptionsRules rules;
    defaults.characterVolume.assign(static_cast<size_t>(std::max(characters, 0)), 0x7800);
    defaults.language = language;
    defaults.languageIndex = language;
    rules.defaults = std::move(defaults);
    return rules;
}

}  // namespace

OptionsRules OptionsRules::kanon(int characters, int language) {
    Options o;
    o.windowTransparency = 0xa0;
    o.readColour = 0;
    o.masterVolume = 0x6800;
    o.musicVolume = 0x18e2;
    o.effectVolume = 0x3000;
    o.systemVolume = 0xc00;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x6804;
    o.own = {1};
    o.choicePlace = 1;
    o.shortcutMenu = 1;
    o.saveKey = 1;
    OptionsRules rules = rulesOf(std::move(o), characters, language);
    rules.ownMissingIsZero = true;
    return rules;
}

OptionsRules OptionsRules::cartagra(int characters, int language) {
    Options o;
    o.font = 3;
    o.secondFont = 2;
    o.windowTransparency = 0xa0;
    o.readColour = 10;
    o.masterVolume = 0x6800;
    o.musicVolume = 0x2800;
    o.videoVolume = 0x6000;
    o.effectVolume = 0x3800;
    o.systemVolume = 0xc00;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x6000;
    o.saveKey = 1;
    o.shortcutMenu = 2;
    o.own = {1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0};
    OptionsRules rules = rulesOf(std::move(o), characters, language == 2 ? 2 : 1);
    rules.defaults.languageIndex = rules.defaults.language == 2 ? 1 : 0;
    rules.videoVolume = true;
    rules.skipSpeed = true;
    rules.languages = {1, 2};
    rules.ownSwitches = 13;
    return rules;
}

OptionsRules OptionsRules::summerPockets(int characters, int language) {
    Options o;
    o.windowTransparency = 0xa0;
    o.readColour = 0;
    o.masterVolume = 0x5800;
    o.musicVolume = 0x1c00;
    o.effectVolume = 0x2000;
    o.systemVolume = 0xc00;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x6000;
    o.shortcutMenu = 1;
    o.saveKey = 1;
    o.own = {0};
    OptionsRules rules = rulesOf(std::move(o), characters, language);
    rules.skipSpeed = true;
    rules.ownMissingIsZero = true;
    return rules;
}

OptionsRules OptionsRules::lunaria(int characters, int language) {
    Options o;
    o.windowTransparency = 0xa0;
    o.readTexts = 1;  // off
    o.readColour = 8;
    o.masterVolume = 0x6800;
    o.musicVolume = 0x1c00;
    o.effectVolume = 0x2800;
    o.systemVolume = 0xc00;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x7000;
    o.saveKey = 1;
    OptionsRules rules = rulesOf(std::move(o), characters, language);
    rules.skipSpeed = true;
    rules.readTextsOffIsOne = true;
    return rules;
}

OptionsRules OptionsRules::air(int characters, int language) {
    Options o;
    o.windowTransparency = 0xa0;
    o.readColour = 8;
    o.masterVolume = 0x6800;
    o.musicVolume = 0x18e2;
    o.effectVolume = 0x3000;
    o.systemVolume = 0xc00;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x6804;
    o.shortcutMenu = 1;
    o.saveKey = 1;
    o.own = {1};
    OptionsRules rules = rulesOf(std::move(o), characters, language);
    rules.skipSpeed = true;
    rules.ownMissingIsZero = true;
    return rules;
}

// The base's 0x14008f2a0 is Kanon.exe's; what is written (0x14008fa70) as well, with an own part of one byte (0x14005bf40).
OptionsRules OptionsRules::harmonia(int characters, int language) {
    Options o;
    o.characterWait = 4;
    o.windowTransparency = 0xa0;
    o.readTexts = 1;  // off, as in LUNARiA.exe
    o.readColour = 8;
    o.masterVolume = 0x6800;
    o.musicVolume = 0x1c00;
    o.effectVolume = 0x2800;
    o.systemVolume = 0x1800;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x7000;
    o.saveKey = 1;
    OptionsRules rules = rulesOf(std::move(o), characters, language);
    // Nobody's own volume is lowered here: that stays as the base has it.
    rules.defaults.characterVolume.assign(rules.defaults.characterVolume.size(), 0x8000);
    rules.readTextsOffIsOne = true;
    rules.characterFactor = {0x7000, 0x8000, 0x7800, 0x8000, 0x7800};  // +0x57c
    return rules;
}

// Base 0x140095e50, written by 0x1400966c0 as in AIR.exe but for five languages. The own values: the volumes of effects, music and system
// sounds and the switch for the game's other set of music (0x140532558).
OptionsRules OptionsRules::snowGlobe(int characters, int language) {
    Options o;
    o.windowTransparency = 0x80;
    o.readTexts = 1;  // off
    o.readColour = 7;
    o.masterVolume = 0x6800;
    o.musicVolume = 0x1800;
    o.effectVolume = 0x3800;
    o.systemVolume = 0xc00;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x7000;
    o.saveKey = 1;
    o.own = {0x2800, 0x2000, 0x1400, 0};
    OptionsRules rules = rulesOf(std::move(o), characters, language);
    rules.skipSpeed = true;
    rules.readTextsOffIsOne = true;
    rules.languageCount = 5;
    rules.ownWords = 3;
    rules.ownMissing = {0x2000, 0x20c0, 0xc48, 0};
    return rules;
}

// Base 0x1400c67d0, written by 0x1400c6fe0 as in CARTAGRA.exe; all three languages are there.
OptionsRules OptionsRules::kousaiToshi(int characters, int language) {
    Options o;
    o.font = 1;
    o.windowTransparency = 0xa0;
    o.readTexts = 1;  // off
    o.readColour = 7;
    o.masterVolume = 0x6800;
    o.musicVolume = 0x1800;
    o.videoVolume = 0x6000;
    o.effectVolume = 0x5800;
    o.systemVolume = 0x1400;
    o.systemVoiceVolume = 0x4800;
    o.voiceVolume = 0x7000;
    o.saveKey = 1;
    OptionsRules rules = rulesOf(std::move(o), characters, language);
    rules.readTextsOffIsOne = true;
    rules.videoVolume = true;
    rules.skipSpeed = true;
    return rules;
}

OptionsRules OptionsRules::loopers(int characters, int language) {
    OptionsRules rules = lunaria(characters, language);
    rules.sameLayoutOnly = true;
    // Data: one more row on the options' screen, the colour of the window's frame. guess: kept as the other exes keep their own.
    rules.defaults.own = {0};
    rules.ownMissingIsZero = true;
    return rules;
}

OptionsRules optionsRulesFor(LucaGame game, int characters, int language) {
    switch (game) {
        case LucaGame::KousaiToshi: return OptionsRules::kousaiToshi(characters, language);
        case LucaGame::Cartagra: return OptionsRules::cartagra(characters, language);
        case LucaGame::Lunaria: return OptionsRules::lunaria(characters, language);
        case LucaGame::SnowGlobe: return OptionsRules::snowGlobe(characters, language);
        case LucaGame::Air: return OptionsRules::air(characters, language);
        case LucaGame::SummerPocketsRB: return OptionsRules::summerPockets(characters, language);
        case LucaGame::Loopers: return OptionsRules::loopers(characters, language);
        case LucaGame::LittleBusters: return OptionsRules::littleBusters(language);
        case LucaGame::Harmonia: return OptionsRules::harmonia(characters, language);
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return OptionsRules::kanon(characters, language);
}

bool coloursReadTexts(const Options& o, const OptionsRules& rules) {
    return o.readTexts == (rules.readTextsOffIsOne ? 0 : 2);
}

bool coloursReadChoices(const Options& o, const OptionsRules& rules) {
    return o.readTexts != (rules.readTextsOffIsOne ? 1 : 0);
}

Bytes writeOptions(const Options& o, const OptionsRules& rules) {
    if (rules.earlyForm) return writeEarlyOptions(o);
    SaveWriter out;
    out.u32(0);  // the length of all this, filled in at the end; nothing reads it
    out.u32(0);
    writeBlock(out, [&] {
        for (Field field : kVolumes) out.u32(static_cast<uint32_t>(o.*field));
        if (rules.videoVolume) out.u32(static_cast<uint32_t>(o.videoVolume));
    });
    writeBlock(out, [&] {
        const size_t characters = rules.defaults.characterVolume.size();
        out.u16(static_cast<uint32_t>(characters));
        for (size_t i = 0; i < characters; ++i) {
            out.u32(static_cast<uint32_t>(i < o.characterVolume.size() ? o.characterVolume[i]
                                                                      : rules.defaults.characterVolume[i]));
        }
    });
    writeBlock(out, [&] {
        writeBytes(out, o, kPlay1);
        out.bit(o.swipeReversed);
        out.bit(o.dragReversed);
        writeBytes(out, o, kPlay2);
        out.u16(static_cast<uint32_t>(o.windowTransparency));
        writeBytes(out, o, kPlay3);
        if (rules.skipSpeed) out.u8(static_cast<uint32_t>(o.skipSpeed));
    });
    writeBlock(out, [&] {
        for (size_t i = 0; i < rules.languageCount; ++i) out.u8(o.languageShown[i]);
    });
    writeBlock(out, [&] { writeBytes(out, o, kInput); });
    writeBlock(out, [] {});
    writeBlock(out, [] {});
    out.u8(static_cast<uint32_t>(o.firstOwn));
    for (size_t i = 0; i < rules.defaults.own.size(); ++i) {
        const uint32_t value = static_cast<uint32_t>(i < o.own.size() ? o.own[i] : rules.defaults.own[i]);
        if (i < static_cast<size_t>(rules.ownWords)) out.u16(value);
        else out.u8(value);
    }
    out.patch32(0, static_cast<uint32_t>(out.size()));
    return out.take();
}

void readOptions(ByteSpan bytes, const OptionsRules& rules, Options& o) {
    if (rules.earlyForm) return readEarlyOptions(bytes, rules, o);
    const Options& defaults = rules.defaults;
    SaveReader in(bytes);
    in.u32();
    in.u32();

    SaveReader block = readBlock(in);
    for (Field field : kVolumes) o.*field = block.i32(defaults.*field);
    if (rules.videoVolume) o.videoVolume = block.i32(defaults.videoVolume);

    // The characters' volumes only count if the game still has as many characters.
    block = readBlock(in);
    if (block.i16() == static_cast<int>(defaults.characterVolume.size())) {
        o.characterVolume.resize(defaults.characterVolume.size());
        for (size_t i = 0; i < o.characterVolume.size(); ++i) {
            o.characterVolume[i] = block.i32(defaults.characterVolume[i]);
        }
    }

    block = readBlock(in);
    readBytes(block, o, defaults, kPlay1);
    o.swipeReversed = block.bit(defaults.swipeReversed);
    o.dragReversed = block.bit(defaults.dragReversed);
    readBytes(block, o, defaults, kPlay2);
    // The exes take the default of the setting before it here.
    o.windowTransparency = block.i16(static_cast<int16_t>(defaults.saveKey));
    readBytes(block, o, defaults, kPlay3);
    if (rules.skipSpeed) o.skipSpeed = block.i8(static_cast<int8_t>(defaults.skipSpeed));
    if (rules.languages.empty()) {
        const int last = static_cast<int>(rules.languageCount) - 1;
        if (o.language > last) o.language = 0;
        if (o.languageIndex > last) o.languageIndex = 0;
    } else if (std::find(rules.languages.begin(), rules.languages.end(), o.language) == rules.languages.end() ||
               o.languageIndex < 0 || o.languageIndex >= static_cast<int>(rules.languages.size())) {
        o.languageIndex = 0;
        o.language = rules.languages.front();
    }

    block = readBlock(in);
    for (size_t i = 0; i < rules.languageCount; ++i) o.languageShown[i] = block.i8(defaults.languageShown[i]) != 0;
    block = readBlock(in);
    readBytes(block, o, defaults, kInput);
    readBlock(in);
    readBlock(in);

    in.u8();
    o.own.resize(defaults.own.size());
    for (size_t i = 0; i < o.own.size(); ++i) {
        const int missing = i < rules.ownMissing.size() ? rules.ownMissing[i] : rules.ownMissingIsZero ? 0 : defaults.own[i];
        o.own[i] = i < static_cast<size_t>(rules.ownWords) ? in.i16(static_cast<int16_t>(missing)) : in.i8(static_cast<int8_t>(missing));
        if (o.own.size() - i <= static_cast<size_t>(rules.ownSwitches)) o.own[i] = o.own[i] != 0;
    }
}

// ---- The files ----

Bytes writeConfigRecords(const std::vector<ConfigRecord>& records) {
    SaveWriter out;
    for (const ConfigRecord& record : records) {
        if (record.data.empty()) continue;  // a size of 0 would end the list
        out.u32(static_cast<uint32_t>(record.data.size()));
        out.string(record.name);
        out.bytes(record.data);
    }
    return out.take();
}

std::vector<ConfigRecord> readConfigRecords(ByteSpan file) {
    std::vector<ConfigRecord> records;
    SaveReader in(file);
    while (const uint32_t size = in.u32()) {
        ConfigRecord record;
        record.name = in.string();
        const ByteSpan data = in.bytes(size);
        if (data.empty()) break;
        record.data.assign(data.begin(), data.end());
        records.push_back(std::move(record));
    }
    return records;
}

Bytes writeConfigFile(const Options& options, const OptionsRules& rules, const std::vector<ConfigRecord>& tasks) {
    if (rules.earlyForm) return writeEarlyConfigFile(options, tasks);
    const Bytes settings = writeOptions(options, rules);
    SaveWriter config;
    config.u64(saveHash(settings));
    config.bytes(settings);
    std::vector<ConfigRecord> records = {{"config", config.take()}};  // Kanon.exe 0x140090230
    records.insert(records.end(), tasks.begin(), tasks.end());
    return writeConfigRecords(records);
}

bool readConfigFile(ByteSpan file, const OptionsRules& rules, Options& options, std::vector<ConfigRecord>* tasks) {
    if (rules.earlyForm) return readEarlyConfigFile(file, rules, options, tasks);
    std::vector<ConfigRecord> records = readConfigRecords(file);
    bool read = false;
    if (!records.empty() && sameWithoutCase(records.front().name, "config")) {
        SaveReader in(records.front().data);
        const uint64_t check = in.u64();
        const ByteSpan settings = in.bytes(in.remaining());
        const bool ours = !rules.sameLayoutOnly || sameBlocks(settings, writeOptions(rules.defaults, rules));
        if (check == saveHash(settings) && ours) {
            readOptions(settings, rules, options);
            read = true;
        }
        records.erase(records.begin());
    }
    if (tasks) *tasks = std::move(records);
    return read;
}

Bytes writeConfig2File(const Options& o, const OptionsRules& rules) {
    if (rules.earlyForm) return writeEarlyConfig2File(o);
    SaveWriter out;
    out.u8(static_cast<uint32_t>(o.lowResolutionMovies));
    out.u8(static_cast<uint32_t>(o.fullScreen));
    out.u8(static_cast<uint32_t>(o.fullScreenBefore));
    out.u16(static_cast<uint32_t>(o.windowSize));
    out.u8(static_cast<uint32_t>(o.soundOutput));
    return writeConfigRecords({{"config2", out.take()}});
}

void readConfig2File(ByteSpan file, const OptionsRules& rules, Options& o) {
    if (rules.earlyForm) return readEarlyConfig2File(file, o);
    const std::vector<ConfigRecord> records = readConfigRecords(file);
    if (records.empty() || !sameWithoutCase(records.front().name, "config2")) return;
    const Options& defaults = rules.defaults;
    if (rules.sameLayoutOnly && records.front().data.size() != 6) return;  // as many as writeConfig2File() writes
    SaveReader in(records.front().data);
    o.lowResolutionMovies = in.i8(static_cast<int8_t>(defaults.lowResolutionMovies));
    o.fullScreen = in.i8(static_cast<int8_t>(defaults.fullScreen));
    o.fullScreenBefore = in.i8(static_cast<int8_t>(defaults.fullScreenBefore));
    if (o.fullScreen > 1) o.fullScreen = o.fullScreenBefore = 0;
    o.windowSize = in.i16(static_cast<int16_t>(defaults.windowSize));
    o.soundOutput = 1;  // whatever the file says
}

}  // namespace nyan::luca

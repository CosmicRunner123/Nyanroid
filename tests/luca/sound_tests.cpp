// Loop comments, volumes, fades, channels and the sound commands, on data made up here. The expected numbers were
// worked out from the exe's arithmetic, not taken from this code.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "check.hpp"
#include "nyan/luca/ogg_tags.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/sound_player.hpp"

using namespace nyan;
using namespace nyan::luca;
using luca_tests::throws;

namespace {

bool close(double a, double b, double by = 1e-6) { return std::fabs(a - b) <= by; }

// ---------------------------------------------------------------------------------------------------------------- Ogg

void put32(Bytes& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

void append(Bytes& out, const Bytes& more) { out.insert(out.end(), more.begin(), more.end()); }

void appendText(Bytes& out, std::string_view text) { out.insert(out.end(), text.begin(), text.end()); }

// One page that holds these packets.
Bytes oggPage(const std::vector<Bytes>& packets, int64_t granule, bool open = false) {
    Bytes out;
    appendText(out, std::string_view("OggS\0\0", 6));
    put32(out, static_cast<uint32_t>(granule));
    put32(out, static_cast<uint32_t>(granule >> 32));
    for (int i = 0; i < 12; ++i) out.push_back(0);  // serial, number, checksum
    Bytes sizes, data;
    for (const Bytes& packet : packets) {
        size_t left = packet.size();
        for (; left >= 255; left -= 255) sizes.push_back(255);
        if (!open) sizes.push_back(static_cast<uint8_t>(left));
        append(data, packet);
    }
    out.push_back(static_cast<uint8_t>(sizes.size()));
    append(out, sizes);
    append(out, data);
    return out;
}

Bytes oggHead(int channels, int rate) {
    Bytes out;
    appendText(out, std::string_view("\x01vorbis\0\0\0\0", 11));
    out.push_back(static_cast<uint8_t>(channels));
    put32(out, static_cast<uint32_t>(rate));
    out.resize(30);
    return out;
}

Bytes oggComments(const std::vector<std::string>& comments) {
    Bytes out;
    appendText(out, std::string_view("\x03vorbis", 7));
    put32(out, 4);
    appendText(out, "none");
    put32(out, static_cast<uint32_t>(comments.size()));
    for (const std::string& c : comments) {
        put32(out, static_cast<uint32_t>(c.size()));
        appendText(out, c);
    }
    out.push_back(1);
    return out;
}

Bytes oggFile(int channels, int rate, const std::vector<std::string>& comments, int64_t samples) {
    Bytes out = oggPage({oggHead(channels, rate)}, 0);
    append(out, oggPage({oggComments(comments), Bytes(40, 5)}, 0));
    append(out, oggPage({Bytes(300, 7), Bytes(10, 7)}, samples / 2));
    append(out, oggPage({Bytes(20, 7)}, samples));
    return out;
}

void oggTests() {
    const OggTags t = readOggTags(oggFile(2, 44100, {"TITLE=x", "LoopStart=12000", "LOOPEND=900000"}, 1000000));
    CHECK_EQ(t.channels, 2);
    CHECK_EQ(t.sampleRate, 44100);
    CHECK_EQ(t.samples, 1000000);
    CHECK_EQ(t.loopStart, 12000);
    CHECK_EQ(t.loopEnd, 900000);
    CHECK_EQ(t.loopEndSample(), 900000);

    // Without an end, or with one below 1, a loop goes to the end of the file.
    CHECK_EQ(readOggTags(oggFile(1, 48000, {}, 1000)).loopEndSample(), 1000);
    const OggTags whole = readOggTags(oggFile(1, 48000, {"LOOPSTART=600", "LOOPEND=-1"}, 1000));
    CHECK_EQ(whole.loopStart, 600);
    CHECK_EQ(whole.loopEnd, -1);
    CHECK_EQ(whole.loopEndSample(), 1000);

    // Comments that go on over several pages, a page on which no packet ends, and letters like those of a page's start
    // in the data.
    Bytes comments = oggComments({std::string(400, 'a'), "LOOPEND=77"});
    Bytes file = oggPage({oggHead(2, 48000)}, 0);
    append(file, oggPage({Bytes(comments.begin(), comments.begin() + 255)}, -1, true));
    append(file, oggPage({Bytes(comments.begin() + 255, comments.end())}, 0));
    append(file, oggPage({Bytes(30, 1)}, 5000));
    Bytes trap = oggPage({Bytes(3, 9)}, 123456789);
    trap.resize(200);
    append(file, oggPage({trap}, 6000));
    append(file, oggPage({Bytes(255, 1)}, -1, true));
    const OggTags parts = readOggTags(file);
    CHECK_EQ(parts.loopEnd, 77);
    CHECK_EQ(parts.samples, 6000);

    CHECK(throws([] { readOggTags(Bytes(100, 0)); }));
    CHECK(throws([&] { readOggTags(ByteSpan(file).first(40)); }));
    CHECK(throws([&] { readOggTags(ByteSpan(file).first(120)); }));
    Bytes other = oggFile(1, 48000, {}, 10);
    other[29] = 'X';
    CHECK(throws([&] { readOggTags(other); }));

    int32_t start = 1, end = 2;
    readLoopComment("loopstart=12LOOPEND=34", start, end);  // one comment can hold both
    CHECK(start == 12 && end == 34);
    readLoopComment("loopstart=99", start, end, {true});
    CHECK_EQ(start, 12);
    readLoopComment("LOOPSTART=12LOOPEND=34", start, end, {true});
    CHECK_EQ(end, 34);
    readLoopComment("LOOPSTART=abc", start, end);
    CHECK(start == 0 && end == 34);
    readLoopComment("LOOPEND=5LOOPSTART=6", start, end);
    CHECK(start == 0 && end == 5);
    readLoopComment("LOOPLENGTH=9", start, end);
    CHECK(start == 0 && end == 5);
    std::string_view text = "-12x";
    CHECK_EQ(readDecimal(text, 7), -12);
    CHECK(text == "x");
    CHECK_EQ(readDecimal(text, 7), 7);
    text = "4294967297";
    CHECK_EQ(readDecimal(text, 7), 1);

    // A set of files for several sample rates.
    const auto pack = [](const std::vector<std::pair<int, std::string>>& files) {
        Bytes out;
        appendText(out, std::string_view("OGGPAK v1\0", 10));
        for (const auto& [rate, data] : files) {
            put32(out, static_cast<uint32_t>(rate));
            put32(out, static_cast<uint32_t>(data.size()));
            appendText(out, data);
        }
        put32(out, 0);
        return out;
    };
    const auto pick = [](const Bytes& set, int rate) {
        const ByteSpan s = pickOggFile(set, rate);
        return std::string(reinterpret_cast<const char*>(s.data()), s.size());
    };
    const Bytes set = pack({{44100, "a"}, {48000, "bb"}, {32000, "ccc"}});
    CHECK_EQ(pick(set, 44100), "a");
    CHECK_EQ(pick(set, 88200), "a");
    CHECK_EQ(pick(set, 48000), "bb");
    CHECK_EQ(pick(set, 96000), "bb");
    CHECK_EQ(pick(set, 22050), "ccc");
    CHECK_EQ(pickOggFile(set, 48000, {true}).size(), size_t{2});  // LITBUS_WIN32.exe: the very rate or the last
    CHECK_EQ(pickOggFile(set, 88200, {true}).size(), size_t{3});
    CHECK_EQ(pickOggFile(ByteSpan(set).subspan(1), 1).size(), set.size() - 1);
}

// -------------------------------------------------------------------------------------------------------------- Player

struct Fake final : SoundFiles, SoundOutput {
    struct Playing {
        int id = 0;
        bool loop = false;
        double start = 0;
        float gain = -1, pan = -9;
        int levels = 0;
    };
    std::map<int, SoundFile> files;
    std::map<int, OggTags> headers;
    std::set<int> missing;  // not in memory
    std::map<int, int> asked;
    std::map<int, Playing> playing;
    int next = 1;
    double now = 0;
    double latency = 0;
    SoundPlayer* player = nullptr;

    void add(int id, SoundArchive archive, double ms, int channels = 2) {
        SoundFile f;
        f.archive = archive;
        f.number = id % 100000;
        f.fadeTail = archive == SoundArchive::Voice;
        files[id] = f;
        headers[id] = {channels, 48000, static_cast<int64_t>(ms * 48), 0, 0};
    }
    std::optional<SoundFile> find(const std::vector<SoundArchive>& archives, int id) override {
        const auto it = files.find(id);
        if (it == files.end()) return std::nullopt;
        for (SoundArchive a : archives) {
            if (a == it->second.archive) return it->second;
        }
        return std::nullopt;
    }
    bool load(const SoundFile&, int id) override {
        ++asked[id];
        return !missing.count(id);
    }
    int start(const SoundFile&, int id, bool loop) override {
        playing[next] = {id, loop, now + latency, -1, -9, 0};
        return next++;
    }
    bool running(int handle) override { return playing.at(handle).start <= now; }
    bool ended(int handle) override {
        const Playing& p = playing.at(handle);
        return !p.loop && static_cast<double>(headers.at(p.id).samples) / 48.0 <= now - p.start;
    }
    OggTags tags(int handle) override { return headers.at(playing.at(handle).id); }
    void setLevel(int handle, float gain, float pan) override {
        Playing& p = playing.at(handle);
        p.gain = gain;
        p.pan = pan;
        ++p.levels;
    }
    void stop(int handle) override { CHECK_EQ(playing.erase(handle), 1u); }

    // What the exe calls the volume, 0..32768, of the sound with this id that was started last; -1 = none.
    int volume(int id) const {
        for (auto it = playing.rbegin(); it != playing.rend(); ++it) {
            if (it->second.id == id) return static_cast<int>(std::lround(it->second.gain * 32767.0f));
        }
        return -1;
    }
    int count(int id) const {
        int n = 0;
        for (const auto& [handle, p] : playing) n += p.id == id ? 1 : 0;
        return n;
    }
};

struct Table {
    Fake fake;
    SoundPlayer player;
    SoundFrame frame;

    explicit Table(const SoundRules& rules = {}) : player(fake, fake, rules) {
        for (int i = 1; i <= 40; ++i) fake.add(200000 + i, SoundArchive::Effect, 4000);
        for (int i = 1; i <= 5; ++i) fake.add(100000 + i, SoundArchive::Music, 60000);
        for (int i = 1; i <= 9; ++i) fake.add(i, SoundArchive::Voice, 1000, 1);
        frame.now = 1000;
        frame.frames = 600;
    }
    // One frame, `ms` after the last one.
    void go(double ms = 0) {
        frame.now += ms;
        frame.frames += ms * 60 / 1000;
        fake.now = frame.now;
        player.update(frame);
    }
    void run(SoundChannel& channel, int id, int mode = 0) {
        SoundChannel::Request r;
        r.id = id;
        r.mode = mode;
        CHECK(channel.play(r));
        go();
        go();
    }
};

void levelTests() {
    CHECK_EQ(quarterDbGain(0), 1.0f);
    CHECK(close(quarterDbGain(-8), 0.794328234));
    CHECK(close(quarterDbGain(24), 1.995262315));

    // DirectSound's units.
    CHECK_EQ(directSoundLevel(1.0f, 0).volume, 0);
    CHECK_EQ(directSoundLevel(2.0f, 0).volume, 0);
    CHECK_EQ(directSoundLevel(0.0f, 0).volume, -10000);
    CHECK_EQ(directSoundLevel(0.5f, 0).volume, -602);
    CHECK_EQ(directSoundLevel(0.0f, 0).left, 0.0f);
    CHECK(close(directSoundLevel(0.5f, 0).left, 0.500035, 1e-5));
    const DirectSoundLevel right = directSoundLevel(1.0f, 1.0f);
    CHECK(right.left == 0.0f && right.right == 1.0f && right.pan == 10000);
    const DirectSoundLevel left = directSoundLevel(1.0f, -1.0f);
    CHECK(left.left == 1.0f && left.right == 0.0f);
    const DirectSoundLevel refused = directSoundLevel(1.0f, 2.0f);
    CHECK(refused.left == 1.0f && refused.right == 1.0f);

    // A script's volume.
    VolumeFade v;
    v.fadeTo(0.0f, 60);
    for (int i = 0; i < 15; ++i) v.update(1.0f);
    CHECK_EQ(v.value, 0.75f);
    v.update(45.0f);
    CHECK(v.value == 0.0f && v.length == 0.0f);
    v.fadeTo(0.5f, 0);
    CHECK_EQ(v.value, 0.5f);
    v.fadeTo(1.0f, 10);
    v.delay = 3;
    v.update(2.0f);
    CHECK(v.value == 0.5f && v.delay == 1.0f);
    v.update(2.0f);  // the rest of the delay is taken off, but the whole step counts
    CHECK(v.delay == 0.0f && v.value == 0.6f);
    v.set(0.0f);
    v.fadeTo(1.0f, 10, 1);
    v.update(5.0f);
    CHECK_EQ(v.value, 0.25f);
    v.set(0.0f);
    v.fadeTo(1.0f, 10, 2);
    v.update(5.0f);
    CHECK_EQ(v.value, 0.75f);
    v.set(0.0f);
    v.fadeTo(1.0f, 20, 3);
    v.update(5.0f);
    CHECK_EQ(v.value, 0.125f);
    v.update(10.0f);
    CHECK_EQ(v.value, 0.875f);

    // The level of a channel and of a file.
    Table t;
    t.player.settings.effectQuarterDb = {0, 0, 4};
    t.fake.files[200002].level = 16384;
    t.fake.files[200002].quarterDb = -8;
    t.run(t.player.effect(3), 200001);
    CHECK(t.player.effect(3).playing());
    CHECK_EQ(t.player.effect(3).level(), 11520.0f);  // 0x3000 * 0x7800 / 0x8000
    CHECK_EQ(t.fake.volume(200001), 11520);
    // (int)(16384 * 10^(-8/80) + 0.5) = 13014; 11520 * (13014 / 32767) * 10^(4/80) = 5133.6
    t.run(t.player.effect(4), 200002);
    CHECK_EQ(t.fake.volume(200002), 5133);
    CHECK_EQ(t.player.effect(4).loudness(), 5133);
    // Below 0, the level in the archive isn't used; the adjustment is.
    SoundChannel::Request r;
    r.id = 200002;
    r.gain = -1;
    r.volume = 0.5f;
    t.player.effect(5).play(r);
    t.go();
    t.go();
    CHECK_EQ(t.fake.volume(200002), 6462);  // (int)(5760 * 1.1220185)

    // The other channels' options.
    t.run(t.player.music(), 100001, 2);
    CHECK_EQ(t.fake.volume(100001), 4800);
    t.run(t.player.effect(15), 200003);
    CHECK_EQ(t.fake.volume(200003), 30720);  // as loud as the voices
    t.player.settings.characters = 2;
    t.go(1);
    CHECK_EQ(t.fake.volume(200003), 28800);

    t.frame.minimised = true;
    t.go(1);
    CHECK_EQ(t.fake.volume(100001), 0);
    t.frame.minimised = false;
    t.frame.fastRun = 1;  // it keeps the last level that was worked out
    t.player.settings.music = 0;
    t.go(1);
    CHECK_EQ(t.fake.volume(100001), 4800);
    t.frame.fastRun = 0;
    t.go(1);
    CHECK_EQ(t.fake.volume(100001), 0);
}

std::array<SoundRules, 6> allRules() {
    return {SoundRules::kanon(), SoundRules::cartagra(),      SoundRules::lunaria(),
            SoundRules::air(),   SoundRules::summerPockets(), SoundRules::loopers()};
}

void speakerTests() {
    Table t;
    SoundSettings& s = t.player.settings;
    s.characters = 4;
    s.characterVolume = {0x8000, 0x4000, 0x6000, 0x6000};
    s.characterMuted = {0, 0, 0, 0};
    s.characterQuarterDb = {0, 0, 0, 8};
    SoundChannel& voice = t.player.voice(0);

    t.fake.files[1].speakers[0] = 1u << 1;
    t.run(voice, 1);
    CHECK_EQ(voice.speaker(), 1);
    CHECK_EQ(t.fake.volume(1), 14400);  // 0x4000 * 0x7800 / 0x8000 * 0x7800 / 0x8000

    t.fake.files[2].speakers[0] = 1u << 1 | 1u << 2 | 1u << 3;  // the loudest one, the first of two that are equal
    t.run(voice, 2);
    CHECK_EQ(voice.speaker(), 2);
    CHECK_EQ(t.fake.volume(2), 21600);
    s.characterMuted[2] = 1;
    t.go(1);
    CHECK_EQ(voice.speaker(), 3);
    CHECK_EQ(t.fake.volume(2), 27192);  // with 2 dB
    s.characterMuted[3] = 1;            // only one is left: the muted ones count again
    t.go(1);
    CHECK_EQ(voice.speaker(), 2);
    CHECK_EQ(t.fake.volume(2), 0);

    // Every bit is set for a voice that is everybody's; only the characters there are count.
    s.characterMuted = {};
    s.characterVolume = {0x1000, 0x2000, 0x3000, 0x2000, 0x8000};
    t.fake.files[3].speakers.fill(~0u);
    t.run(voice, 3);
    CHECK_EQ(voice.speaker(), 2);

    // A version of a character: both volumes and mute of the character it belongs to.
    s.characterVolume = {0x8000, 0x4000, 0x8000, 0x8000};
    s.characterQuarterDb = {};
    s.characterParent = {-1, -1, -1, 1};
    t.fake.files[4].speakers[0] = 1u << 3;
    t.run(voice, 4);
    CHECK_EQ(voice.speaker(), 3);
    CHECK_EQ(t.fake.volume(4), 14400);
}

void fadeTests() {
    {
        Table t;
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001, 2);
        effect.fadeOut(30);  // 500 ms
        CHECK(effect.allFadingOut());
        t.go(125);
        CHECK_EQ(t.fake.volume(200001), 8640);
        t.go(125);
        CHECK_EQ(t.fake.volume(200001), 5760);
        effect.fadeOut(60);  // longer: nothing changes
        t.go(0);
        CHECK_EQ(t.fake.volume(200001), 5760);
        effect.fadeOut(15);  // shorter: it is as far in as before, half
        t.go(0);
        CHECK_EQ(t.fake.volume(200001), 5760);
        t.go(63);  // 188 of 250 ms
        CHECK_EQ(t.fake.volume(200001), 2856);
        CHECK(effect.busy());
        t.go(62);
        CHECK_EQ(t.fake.count(200001), 0);
        t.go();
        CHECK(!effect.busy());
        CHECK_EQ(effect.position(), -1.0);
    }
    {
        // Taken back.
        Table t;
        SoundChannel& music = t.player.music();
        t.run(music, 100001, 2);
        music.fadeOut(60);
        t.go(500);
        CHECK_EQ(t.fake.volume(100001), 2400);
        music.cancelFadeOut();
        t.go(1);
        CHECK_EQ(t.fake.volume(100001), 4800);
        // Made one for good, it starts from the volume that is left and keeps the time that has passed.
        music.fadeOut(60);
        t.go(500);
        music.keepFadingOut();
        t.go(0);
        CHECK_EQ(t.fake.volume(100001), 1200);
        t.go(499);
        CHECK_EQ(t.fake.count(100001), 1);
        t.go(1);
        CHECK_EQ(t.fake.count(100001), 0);
    }
    {
        // While a sound fades out, the option's level counts as it was when the fade began.
        Table t;
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001, 2);
        effect.fadeOut(60);
        t.player.settings.effects = 0;
        t.go(500);
        CHECK_EQ(t.fake.volume(200001), 5760);
        effect.cancelFadeOut();
        t.go(1);
        CHECK_EQ(t.fake.volume(200001), 0);
    }
    {
        // Fades that start later. Kanon.exe keeps them in the channel, by the frame count.
        Table t;
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001, 2);
        effect.fadeOut(60, 30);
        CHECK(!effect.allFadingOut());
        t.go(499);
        CHECK(!effect.allFadingOut());
        CHECK_EQ(t.fake.volume(200001), 11520);
        t.go(1);
        CHECK(effect.allFadingOut());
        t.go(500);
        CHECK_EQ(t.fake.volume(200001), 5760);
    }
    {
        // CARTAGRA.exe: the fade has begun, and waits.
        Table t(SoundRules::cartagra());
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001, 2);
        effect.fadeOut(60, 30);
        CHECK(effect.allFadingOut());
        t.go(500);
        CHECK_EQ(t.fake.volume(200001), 11520);
        t.go(500);
        CHECK_EQ(t.fake.volume(200001), 5760);
        t.go(499);
        CHECK_EQ(t.fake.count(200001), 1);
        t.go(1);
        CHECK_EQ(t.fake.count(200001), 0);
    }
    for (const SoundRules& rules : allRules()) {
        // An end for good during a fade-out: in some exes the first one goes on.
        Table t(rules);
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001, 2);
        effect.fadeOut(60);
        t.go(500);
        effect.fadeOutStop(60);
        t.go(250);
        CHECK_EQ(t.fake.volume(200001), rules.stopSinksWithFade ? 2160 : 4320);
        CHECK(!effect.busy());  // free for the next sound
    }
    {
        // Skipping ends a fade of more than 200 ms.
        Table t;
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001, 2);
        t.run(t.player.effect(1), 200002, 2);
        effect.fadeOut(13);
        t.player.effect(1).fadeOut(12);
        t.frame.skipping = true;
        t.go(1);
        CHECK_EQ(t.fake.count(200001), 0);
        CHECK_EQ(t.fake.count(200002), 1);
    }
    {
        // A fade-out for good is cut when more than `ms` is left; either way it ends.
        Table t;
        SoundChannel& music = t.player.music();
        t.run(music, 100001, 2);
        music.fadeOutStop(60);
        t.go(100);
        music.endFade(0);
        t.go();
        CHECK_EQ(t.fake.count(100001), 0);
    }
}

void channelTests() {
    {
        // A new sound takes the place of the old one at once; the file is waited for.
        Table t;
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001);
        CHECK_EQ(effect.position(), 0.0);
        t.go(250);
        CHECK_EQ(effect.position(), 250.0);
        t.fake.missing.insert(200002);
        SoundChannel::Request r;
        r.id = 200002;
        CHECK(effect.play(r));
        CHECK_EQ(t.fake.count(200001), 0);
        t.go();
        // The channel's state is still the old sound's, so this doesn't count as starting.
        CHECK(effect.requested() && effect.busy() && !effect.starting());
        CHECK_EQ(t.fake.count(200002), 0);
        t.fake.missing.clear();
        t.go(16);
        CHECK_EQ(t.fake.count(200002), 1);
        CHECK(!effect.requested());
        t.go(16);
        CHECK(effect.playing() && effect.id() == 200002);
        // It ends by itself; the channel is free one frame after that.
        t.go(4000);
        CHECK_EQ(t.fake.count(200002), 0);
        t.go(16);
        CHECK(!effect.busy());
        CHECK_EQ(effect.sinceEnd(), 0.0);
        t.go(100);
        CHECK_EQ(effect.sinceEnd(), 100.0);
        // An id that no archive of the channel holds does nothing.
        r.id = 77777;
        CHECK(effect.play(r));
        t.go();
        CHECK(!effect.busy());
        CHECK(effect.load(77777));
        // Stopped, it counts as if it had ended some time ago.
        t.run(effect, 200003);
        effect.stop();
        t.go();
        CHECK(effect.busy() && effect.stopping());  // until its file has been let go
        t.go();
        CHECK(!effect.busy());
        CHECK_EQ(effect.sinceEnd(), 65535.0);  // variable 30024 is -1, read without its sign
        t.frame.gap = 0;
        t.run(effect, 200003);
        effect.stop();
        t.go();
        t.go();
        CHECK_EQ(effect.sinceEnd(), 600.0);
    }
    {
        // The script's marks are asked for where they are needed, not once a frame: a picture change that waits for its files
        // holds every start back, also one asked for after the frame began.
        Table t;
        bool waits = true;
        int gap = 0;
        t.player.scriptMarks = [&](SoundFrame& frame) {
            frame.pictureOpening = waits;
            frame.gap = gap;
        };
        SoundChannel& effect = t.player.effect(0);
        t.run(effect, 200001);
        t.go(500);
        CHECK(effect.busy());
        CHECK_EQ(t.fake.count(200001), 0);
        waits = false;
        t.go();
        t.go();
        CHECK_EQ(t.fake.count(200001), 1);
        waits = true;  // what sounds goes on
        t.go(100);
        CHECK_EQ(t.fake.count(200001), 1);
        gap = 250;
        effect.stop();
        t.go();
        t.go();
        CHECK_EQ(effect.sinceEnd(), 250.0);
    }
    {
        // Delay, fade in, end, position.
        Table t;
        SoundChannel& effect = t.player.effect(0);
        SoundChannel::Request r;
        r.id = 200001;
        r.endMs = 700;
        r.pan = -1;
        effect.setFadeIn(400);
        CHECK(effect.play(r));
        effect.setDelay(100);
        t.go();
        t.go(99);
        CHECK_EQ(t.fake.count(200001), 0);
        t.go(1);
        CHECK_EQ(t.fake.volume(200001), 0);
        CHECK_EQ(t.fake.playing.rbegin()->second.pan, -1.0f);
        t.go(100);
        CHECK_EQ(t.fake.volume(200001), 2880);
        t.go(300);
        CHECK_EQ(t.fake.volume(200001), 11520);
        t.go(299);
        CHECK_EQ(t.fake.count(200001), 1);
        t.go(1);
        CHECK_EQ(t.fake.count(200001), 0);
    }
    {
        // The loop that is wanted plays already.
        Table t;
        SoundChannel& music = t.player.music();
        t.run(music, 100001, 2);
        t.go(1000);
        t.run(music, 100001, 2);
        CHECK_EQ(music.position(), 1000.0);
        music.fadeOut(60);
        t.go(100);
        t.run(music, 100001, 2);  // it fades out: from the start
        CHECK_EQ(music.position(), 0.0);
        CHECK_EQ(t.fake.count(100001), 1);
        t.go(1000);
        music.fadeOut(60);
        t.frame.goingBack = true;
        t.go(100);
        t.run(music, 100001, 2);  // the script goes back: the fade is taken back
        CHECK_EQ(music.position(), 1100.0);
        CHECK_EQ(t.fake.volume(100001), 4800);
    }
    {
        // Cross fade: a second for the old one. The fade in belongs to the channel, and the old sound ends it.
        Table t;
        SoundChannel& music = t.player.music();
        t.run(music, 100001, 2);
        t.go(2000);
        SoundChannel::Request r;
        r.id = 100002;
        r.mode = 2;
        music.setFadeIn(1000);
        CHECK(music.crossFade(r));
        t.go();
        CHECK(music.someFadingOut());
        t.go(500);
        CHECK_EQ(t.fake.volume(100001), 2400);
        CHECK_EQ(t.fake.volume(100002), 4800);
        CHECK_EQ(music.sounding(), 2);
        t.go(500);
        CHECK_EQ(t.fake.count(100001), 0);
        CHECK_EQ(music.id(), 100002);
        // If the old one hasn't played for that long yet, the new one does fade in.
        r.id = 100003;
        t.run(music, 100001, 2);
        music.setFadeIn(1000);
        CHECK(music.crossFade(r));
        t.go();
        t.go(500);
        CHECK_EQ(t.fake.volume(100001), 2400);  // a fade to a stop has a volume of its own to start from
        CHECK_EQ(t.fake.volume(100003), 2400);
        music.endCrossFade();
        t.go();
        CHECK_EQ(t.fake.count(100001), 0);
        CHECK_EQ(t.fake.count(100003), 1);
    }
    {
        // System sounds: four at once; a fifth ends the oldest one early, because two places are kept free.
        Table t;
        for (int i = 1; i <= 5; ++i) t.fake.add(i, SoundArchive::System, 5000);
        SoundChannel& system = t.player.system();
        t.run(system, 1);
        CHECK_EQ(t.fake.volume(1), 1920);
        t.run(system, 2);
        t.run(system, 3);
        CHECK_EQ(system.sounding(), 3);
        t.run(system, 4);
        CHECK_EQ(system.sounding(), 3);
        CHECK_EQ(t.fake.count(1), 0);
        CHECK_EQ(t.fake.count(4), 1);
        t.go(5000);
        t.go();
        CHECK(!system.busy());
    }
    {
        // An archive with other numbers: the callers go on saying the usual ones. What isn't there is told.
        SoundRules rules;
        rules.systemNumbers = {0, 0, 25, 26};
        Fake fake;
        fake.add(25, SoundArchive::System, 500);
        fake.add(26, SoundArchive::System, 500);
        fake.add(40, SoundArchive::System, 500);
        fake.add(3, SoundArchive::Effect, 500);
        SoundPlayer player(fake, fake, rules);
        std::vector<int> missing;
        player.missing = [&](int id) { missing.push_back(id); };
        player.playSystem(3);
        player.system().play({.id = 2, .mode = -1});
        player.playSystem(40);
        player.playSystem(4);
        player.playSystem(0);
        for (int i = 0; i < 4; ++i) player.update({});
        CHECK_EQ(fake.count(25) + fake.count(26) * 10 + fake.count(40) * 100, 111);
        CHECK(missing == std::vector<int>{4});
        player.effect(0).play({.id = 3});  // only the system's sounds have them
        for (int i = 0; i < 4; ++i) player.update({});
        CHECK_EQ(fake.count(3), 1);
    }
    {
        // The end of a voice: at 6144 samples before the end it is over for the channel, and it fades out over the time
        // of 3072 samples, from the volume the same player's last fade to a stop had begun with. The clock it goes by is
        // 125 ms ahead of the sound.
        Table t;
        SoundChannel& voice = t.player.voice(0);
        t.run(voice, 1);
        t.go(747);
        CHECK_EQ(t.fake.volume(1), 28800 + 1920);
        CHECK(voice.busy());
        t.go(1);
        CHECK_EQ(t.fake.volume(1), 0);
        t.go();
        CHECK(!voice.busy());
        CHECK_EQ(t.fake.count(1), 1);
        t.go(63);
        CHECK_EQ(t.fake.count(1), 1);
        t.go(1);
        CHECK_EQ(t.fake.count(1), 0);
        t.go();

        t.run(voice, 2);
        voice.fadeOutStop(60);
        t.go(500);
        CHECK_EQ(t.fake.volume(2), 15360);
        t.go(500);
        t.go();
        t.player.settings.master = 0x4000;
        t.run(voice, 3);
        CHECK_EQ(t.fake.volume(3), 16384);
        t.go(748);
        CHECK_EQ(t.fake.volume(3), 30720);
        t.go(16);
        CHECK_EQ(t.fake.volume(3), 23040);
        t.go(32);
        CHECK_EQ(t.fake.volume(3), 7680);
        // An effect keeps its end.
        t.run(t.player.effect(0), 200001);
        t.go(3999);
        CHECK_EQ(t.fake.volume(200001), 6144);
    }
    for (const bool vibrates : {false, true}) {
        // A sound with a gain above 0 makes the pad vibrate as it starts, in CARTAGRA.exe only.
        Table t(vibrates ? SoundRules::cartagra() : SoundRules::air());
        int times = 0;
        t.player.vibrates = [&](bool, bool) { ++times; };
        t.run(t.player.effect(0), 200001);
        CHECK_EQ(times, 0);
        CHECK(t.player.effect(1).play({.id = 200002, .gain = 0.5f}));
        t.go();
        t.go();
        CHECK_EQ(times, vibrates ? 1 : 0);
        CHECK(t.player.effect(2).play({.id = 200003, .gain = -1.0f}));
        t.go();
        CHECK_EQ(times, vibrates ? 1 : 0);
    }
}

// ------------------------------------------------------------------------------------------------------------- Scripts

struct Ahead final : SoundLookAhead {
    std::vector<SoundAhead> list;
    size_t at = 0;
    void restart() override { at = 0; }
    SoundAhead next() override {
        if (at < list.size()) return list[at++];
        SoundAhead none;
        none.kind = SoundAhead::Kind::Stopped;
        return none;
    }
    void add(SoundAhead::Kind kind, int channel = 0, int id = 0, int mode = 0) {
        SoundAhead a;
        a.kind = kind;
        a.channel = channel;
        a.id = id;
        a.mode = mode;
        list.push_back(a);
    }
    void addVolume(int target, int channel, float volume, int frames = 0) {
        SoundAhead a;
        a.kind = SoundAhead::Kind::Volume;
        a.target = target;
        a.channel = channel;
        a.volume = volume;
        a.frames = frames;
        list.push_back(a);
    }
};

struct Stage : Table {
    ScriptSounds script{player};
    Ahead ahead;
    std::vector<int> heard;

    explicit Stage(const SoundRules& rules = {}) : Table(rules) {
        script.heard = [this](int id) { heard.push_back(id); };
    }
    void step(double ms = 0) {
        go(ms);
        script.updateVolumes(static_cast<float>(ms * 60 / 1000), true);
        go();
    }
    SoundNext play(int channel, int id, int mode = 0) {
        ScriptSounds::Se c;
        c.channel = channel;
        c.id = id;
        c.mode = mode;
        return script.se(c, ahead);
    }
    SoundNext stopEffect(int channel, int frames, int delay = 0) {
        ScriptSounds::Se c;
        c.channel = channel;
        c.frames = frames;
        c.delay = delay;
        return script.se(c, ahead);
    }
};

void musicCommandTests() {
    Stage t;
    ScriptSounds::Bgm c;
    c.id = 100001;
    t.ahead.addVolume(0, 0, 0.5f);
    t.ahead.addVolume(0, 0, 0.25f, 30);  // with frames it is a fade of its own
    CHECK(t.script.bgm(c, t.ahead) == SoundNext::GoOn);
    CHECK_EQ(t.script.music.volume.value, 0.5f);
    CHECK_EQ(t.heard, (std::vector<int>{100001}));
    t.step();
    t.step();
    CHECK_EQ(t.fake.volume(100001), 2400);
    CHECK(t.script.volume(0, 0, 0.25f, 30, 0, t.ahead) == SoundNext::GoOn);  // the look-ahead has two of them
    t.ahead.list.clear();
    t.step(250);
    t.step();
    CHECK_EQ(t.fake.volume(100001), 1800);

    // The same music goes on, with its old volume.
    CHECK(t.script.bgm(c, t.ahead) == SoundNext::Yield);
    CHECK_EQ(t.script.music.volume.value, 0.375f);
    t.step(250);
    t.step();
    CHECK_EQ(t.script.music.volume.value, 0.25f);

    // Fade out, and then with frames below 0: wait for it.
    ScriptSounds::Bgm stop;
    stop.frames = 60;
    CHECK(t.script.bgm(stop, t.ahead) == SoundNext::Yield);
    CHECK_EQ(t.script.music.id, 0);
    t.step(500);
    stop.frames = -1;
    CHECK(t.script.bgm(stop, t.ahead) == SoundNext::Again);
    CHECK(t.script.waiting);
    CHECK(t.script.bgmWaitFade() == SoundNext::Again);
    t.step(500);
    t.step();
    CHECK(t.script.bgmWaitFade() == SoundNext::GoOn);
    CHECK(!t.script.waiting);
    CHECK(!t.player.music().busy());

    // Another one with frames: it fades in by the record's volume.
    c.id = 100002;
    c.frames = 60;
    CHECK(t.script.bgm(c, t.ahead) == SoundNext::Yield);
    CHECK(t.script.bgmWaitStart() == SoundNext::GoOn);  // asked for, but nothing plays
    t.step();
    t.step();
    CHECK_EQ(t.fake.volume(100002), 0);
    t.step(500);
    t.step();
    CHECK_EQ(t.fake.volume(100002), 2400);

    // Cross fade to a third one.
    t.step(2000);
    c.id = 100003;
    c.cross = true;
    CHECK(t.script.bgm(c, t.ahead) == SoundNext::Yield);
    t.step();
    t.step(500);
    CHECK_EQ(t.fake.volume(100002), 2400);
    CHECK_EQ(t.fake.volume(100003), 4800);

    // Delay: the old music goes on until then.
    c.id = 100004;
    c.cross = false;
    c.frames = 0;
    c.delay = 30;
    t.step(1000);
    CHECK(t.script.bgm(c, t.ahead) == SoundNext::Yield);
    t.step();
    CHECK_EQ(t.fake.count(100003), 0);  // no fade: it stops at once
    t.step(499);
    CHECK_EQ(t.fake.count(100004), 0);
    t.step(1);
    CHECK_EQ(t.fake.count(100004), 1);

    // A fast run only writes the record down.
    Stage f;
    f.script.moment.fast = true;
    f.frame.fastRun = 1;
    f.go();
    c = {};
    c.id = 100001;
    c.unmarked = true;
    CHECK(f.script.bgm(c, f.ahead) == SoundNext::GoOn);
    CHECK(f.script.music.id == 100001 && f.script.music.mode == 2);
    CHECK(f.heard.empty());
    CHECK(!f.player.music().busy());
    f.frame.fastRun = 0;
    f.script.moment.fast = false;
    CHECK(!f.script.keepMusic(true, false, 0));  // and this makes it sound afterwards
    f.step();
    CHECK_EQ(f.fake.count(100001), 1);
}

void effectCommandTests() {
    {
        Stage t;
        // Two effects in a row start in the same frame: the first one waits until the second one is loaded, too.
        t.ahead.add(SoundAhead::Kind::Flow);
        t.ahead.add(SoundAhead::Kind::Effect, -1, 200002);
        t.ahead.add(SoundAhead::Kind::Shows);
        t.fake.missing.insert(200002);
        CHECK(t.play(-1, 200001) == SoundNext::Again);
        CHECK_EQ(t.script.picked, 0u);
        CHECK_EQ(t.fake.asked[200002], 1);
        t.fake.missing.clear();
        CHECK(t.play(-1, 200001) == SoundNext::GoOn);
        CHECK_EQ(t.script.picked, 1u << 16);
        t.ahead.list.erase(t.ahead.list.begin(), t.ahead.list.begin() + 2);
        CHECK(t.play(-1, 200002) == SoundNext::GoOn);
        CHECK_EQ(t.script.picked, 3u << 16);
        t.step();
        CHECK_EQ(t.fake.count(200001), 1);
        CHECK_EQ(t.fake.count(200002), 1);
        CHECK(t.player.effect(16).id() == 200001 && t.player.effect(17).id() == 200002);
        // Nothing of this kind follows: the script goes on in the next frame, and the picked channels are forgotten.
        t.ahead.list.clear();
        CHECK(t.play(-1, 200003) == SoundNext::Yield);
        CHECK_EQ(t.script.picked, 0u);
        t.step();
        CHECK_EQ(t.player.effect(18).id(), 200003);
        // A looping one keeps its channel from being picked even while it is silent.
        CHECK(t.play(19, 200004, 2) == SoundNext::Yield);
        CHECK_EQ(t.script.pickEffect(0), 20);
        CHECK_EQ(t.script.pickEffect(3u << 20), 22);
        CHECK_EQ(t.script.pickEffect(0xffffff), -1);
    }
    {
        Stage t;
        // A volume behind it counts from the start; other commands between them don't matter.
        t.ahead.add(SoundAhead::Kind::Other);
        t.ahead.addVolume(1, 2, 0.5f);
        t.ahead.addVolume(1, 3, 0.1f);
        t.ahead.addVolume(1, 2, 0.2f, 10);
        CHECK(t.play(2, 200001, 2) == SoundNext::GoOn);
        CHECK_EQ(t.script.effects[2].volume.value, 0.5f);
        t.step();
        t.step();
        CHECK_EQ(t.fake.volume(200001), 5760);
        // The same loop again: nothing.
        CHECK(t.play(2, 200001, 2) == SoundNext::GoOn);
        // Another one: the old one has to go first.
        t.ahead.list.clear();
        CHECK(t.play(2, 200002, 2) == SoundNext::Again);
        CHECK_EQ(t.fake.count(200001), 0);
        t.step();
        CHECK(t.play(2, 200002, 2) == SoundNext::Yield);
        t.step();
        CHECK_EQ(t.fake.count(200002), 1);
        // Stop with a fade; a second stop behind it runs in the same frame.
        t.ahead.add(SoundAhead::Kind::Effect, 3, 0);
        CHECK(t.stopEffect(2, 60) == SoundNext::GoOn);
        CHECK_EQ(t.script.effects[2].id, 0);
        CHECK(t.script.seWaitFade(2) == SoundNext::Again);
        CHECK(t.script.waiting);
        CHECK(t.script.seWaitFade(3) == SoundNext::GoOn);
        CHECK(t.script.seWaitFade(-1) == SoundNext::Again);
        t.script.moment.skipWait = true;
        CHECK(t.script.seWaitFade(-1) == SoundNext::GoOn);
        t.go();
        CHECK_EQ(t.fake.count(200002), 0);
    }
    {
        // An effect that was only asked for isn't stopped with a fade yet.
        Stage t;
        t.play(1, 200001);
        CHECK(t.stopEffect(1, 30) == SoundNext::Again);
        t.step();
        t.step();
        t.ahead.list.clear();
        CHECK(t.stopEffect(1, 30, 30) == SoundNext::Yield);
        t.step(500);
        CHECK_EQ(t.fake.volume(200001), 11520);
        t.step(250);
        CHECK_EQ(t.fake.volume(200001), 5760);
        // Every channel, for good.
        t.play(0, 200002, 2);
        t.step();
        t.step();
        ScriptSounds::Se all;
        all.forGood = true;
        all.frames = 60;
        CHECK(t.script.se(all, t.ahead) == SoundNext::Yield);
        t.step(500);
        CHECK(!t.player.effect(0).busy());
        CHECK_EQ(t.fake.volume(200002), 5760);
        CHECK_EQ(t.script.effects[0].id, 0);
        // Skipping: without the fade.
        t.play(0, 200003, 2);
        t.step();
        t.step();
        t.script.moment.skipB = true;
        t.stopEffect(0, 60);
        t.step();
        CHECK_EQ(t.fake.count(200003), 0);
    }
    {
        // Waiting for the end.
        for (const SoundRules& rules : allRules()) {
            Stage t(rules);
            t.play(1, 200001);
            t.play(2, 200002, 2);
            // Whether it is a loop is only known once it has started.
            CHECK(t.script.seWait(2, -1) == SoundNext::Again);
            CHECK_EQ(t.script.waiting, true);
            t.step();
            t.step();
            CHECK(t.script.seWait(2, -1) == SoundNext::GoOn);  // a loop has no end
            CHECK(t.script.seWait(1, -1) == SoundNext::Again);
            CHECK(t.script.seWait(-1, 200001) == SoundNext::Again);
            CHECK(t.script.seWait(-1, 200009) == SoundNext::GoOn);
            t.script.moment.confirm = true;
            CHECK(t.script.seWait(-1, -1) == SoundNext::Again);
            t.step();
            CHECK(t.script.seWait(-1, -1) == SoundNext::GoOn);

            // The next sound on a channel that had a loop: most exes take it for a loop until it has started.
            t.script.moment.confirm = false;
            t.stopEffect(2, 0);
            t.step();
            t.step();
            CHECK(!t.player.effect(2).busy());
            t.play(2, 200003);
            t.script.waiting = false;
            CHECK(t.script.seWait(2, -1) == (rules.waitForStart ? SoundNext::Again : SoundNext::GoOn));
            CHECK(!t.script.waiting);
            t.step();
            t.step();
            CHECK(t.script.seWait(2, -1) == SoundNext::Again);
        }
        // Mode 1 holds the script itself; skipping ends the sound.
        Stage t;
        t.play(16, 200001, 1);
        t.step();
        CHECK(t.script.waitForOnce());
        t.script.moment.skipA = true;
        CHECK(t.script.waitForOnce());
        t.step();
        CHECK(!t.script.waitForOnce());
        // It isn't even started while the player skips.
        t.script.moment.skipC = true;
        t.play(16, 200002, 1);
        t.play(17, 200002, 0);
        t.play(18, 200002, 2);
        t.step();
        CHECK(!t.player.effect(16).busy() && !t.player.effect(17).busy() && t.player.effect(18).busy());
        // By id.
        CHECK(t.script.seStop(200002, 0, t.ahead) == SoundNext::Yield);
        t.step();
        CHECK(!t.player.effect(18).busy());
    }
    {
        // Voices.
        Stage t;
        t.fake.missing.insert(1);
        CHECK(t.script.voice(1) == SoundNext::Again);
        t.fake.missing.clear();
        CHECK(t.script.voice(1) == SoundNext::GoOn);
        CHECK(t.script.voiceWait(500) == SoundNext::Again);
        t.step();
        t.step(400);
        CHECK(t.script.voiceWait(500) == SoundNext::Again);
        CHECK(t.script.voiceWait(400) == SoundNext::GoOn);
        bool runs = true;
        CHECK(t.script.voiceHold(false, false, false, runs) == SoundNext::Again);
        CHECK(!runs);
        CHECK(t.script.voiceHold(false, true, true, runs) == SoundNext::GoOn);
        CHECK(t.player.voice(0).busy() && !t.player.voice(0).stopping());
        CHECK(t.script.voice(2) == SoundNext::GoOn);  // the old one fades out over 133 ms
        t.step();
        t.step(50);
        CHECK_EQ(t.player.voice(0).sounding(), 2);
        t.script.voiceStop();
        t.step(200);
        CHECK_EQ(t.player.voice(0).sounding(), 0);
        CHECK(!t.player.voice(0).busy());
    }
    {
        // The voice of a message. The next one that goes on in the same window waits until 600 ms after its end.
        Stage t;
        t.go();
        CHECK(!t.script.voiceBefore());  // no voice so far: the time counts from the start of the program
        t.fake.missing.insert(1);
        CHECK(t.script.messageVoice(1, false) == SoundNext::Again);
        t.script.moment.hardSkip = true;
        CHECK(t.script.messageVoice(1, false) == SoundNext::GoOn);
        t.script.moment.hardSkip = false;
        t.fake.missing.clear();
        CHECK(t.script.messageVoice(1, false) == SoundNext::GoOn);
        CHECK(t.script.startMessageVoice(0));
        CHECK(!t.player.voice(0).busy());
        CHECK(t.script.startMessageVoice(1));
        CHECK(t.script.messageVoice(2, false) == SoundNext::Again);  // asked for, but not started
        t.step();
        t.step();
        CHECK_EQ(t.fake.volume(1), 28800 + 1920);
        CHECK(t.script.voiceBefore());
        t.step(1000);  // past its last samples: the channel is free
        t.step();
        CHECK(!t.player.voice(0).busy());
        t.step(598);
        CHECK(t.script.voiceBefore());
        t.step(2);
        CHECK(!t.script.voiceBefore());
        t.frame.gap = 700;
        t.step();
        CHECK(t.script.voiceBefore());

        // Without the option a new voice cuts the old one off, with it messageVoice() does.
        t.script.startMessageVoice(1);
        t.step();
        t.step();
        CHECK(t.script.messageVoice(2, false) == SoundNext::GoOn);
        CHECK(!t.player.voice(0).allFadingOut());
        CHECK(t.script.messageVoice(2, true) == SoundNext::GoOn);
        CHECK(t.player.voice(0).allFadingOut());
        CHECK(!t.script.startMessageVoice(2));  // it fades out over 133 ms first
        t.step(133);
        t.step();
        CHECK(t.script.startMessageVoice(2));

        // Nothing waits after a voice that was cut off.
        t.frame.gap = -1;
        t.step();
        t.step();
        CHECK(t.script.voiceBefore());
        t.script.voiceStop();
        t.step(134);
        t.step();
        CHECK(!t.player.voice(0).busy());
        CHECK(!t.script.voiceBefore());

        // Voices of logged texts.
        t.step();
        t.step();
        CHECK_EQ(t.script.logVoice(0, 3, false), 0);
        CHECK_EQ(t.script.logVoice(-1, 4, false), 1);
        t.step();
        t.step();
        CHECK(t.player.voice(0).id() == 3 && t.player.voice(1).id() == 4);
        CHECK_EQ(t.script.logVoice(0, 5, true), 2);
        CHECK(t.player.voice(0).allFadingOut() && t.player.voice(1).allFadingOut());
        CHECK_EQ(t.script.logVoice(-1, 6, false), 3);
        CHECK_EQ(t.script.logVoice(-1, 7, false), 4);
        t.step();
        t.step();
        CHECK_EQ(t.player.systemVoice(0).id(), 7);
    }
    for (const SoundRules& rules : allRules()) {
        // The fastest skip: one exe starts the voice of a logged text all the same.
        Stage t(rules);
        t.script.moment.hardSkip = true;
        CHECK_EQ(t.script.logVoice(2, 3, false), 2);
        t.step();
        t.step();
        CHECK_EQ(t.player.voice(2).busy(), !rules.hardSkipDropsLogVoice);
    }
    {
        // What the frame function does with the records.
        Stage t;
        t.play(0, 200001, 0);
        t.play(1, 200002, 2);
        t.step();
        t.step();
        CHECK(!t.script.keepEffects(false));
        CHECK_EQ(t.script.effects[0].id, 200001);
        t.step(4000);
        t.step();
        CHECK(!t.script.keepEffects(false));
        CHECK_EQ(t.script.effects[0].id, 0);  // played to its end

        // Put back to a state with another loop on channel 1, and one on channel 2.
        const auto before = t.script.effects;
        t.script.effects[1].id = 200003;
        t.script.effects[2].id = 200004;
        t.script.effects[2].mode = 2;
        t.script.music.id = 100001;
        t.script.music.mode = 2;
        t.frame.goingBack = true;
        CHECK(t.script.restore(before, false));
        t.step();
        CHECK_EQ(t.fake.count(200002), 0);
        t.fake.missing.insert(200004);
        CHECK(t.script.keepEffects(true));
        CHECK_EQ(t.fake.count(200003), 0);
        t.fake.missing.clear();
        CHECK(!t.script.keepEffects(true));
        CHECK(!t.script.keepMusic(true, false, 0));
        t.step();
        t.step(250);
        CHECK_EQ(t.fake.volume(200003), 5760);  // half a second of fade in
        CHECK_EQ(t.fake.volume(200004), 5760);
        CHECK_EQ(t.fake.volume(100001), 4800);
        // The same state once more: everything goes on.
        const auto same = t.script.effects;
        CHECK(!t.script.restore(same, false));
        CHECK(t.script.restore(same, true));
        t.step(250);
        CHECK_EQ(t.fake.volume(200003), 11520);
        t.script.music.id = 100002;
        CHECK(t.script.restore(same, false));
    }
}

// Where the exes differ; what is expected is worked out from their code.
// LITBUS_WIN32.exe: SoundRules::early.
void earlyTests() {
    Table t(SoundRules::littleBusters());
    CHECK(soundRulesFor(LucaGame::LittleBusters).early);
    SoundSettings& s = t.player.settings;
    s.effects = 0x3001;
    s.master = 0x7801;
    s.voices = 0x4000;
    s.characters = 3;
    s.characterVolume = {0x1000, 0x2003, 0x2001};
    // Whole numbers all along: 12289 * (128 * 32768 / 255) / 32768 = 6168; * 30721 / 32768 = 5782.
    SoundChannel::Request r;
    r.id = 200001;
    r.mode = 2;
    r.volume = 128 / 255.0f;
    CHECK(t.player.effect(3).play(r));
    t.go();
    t.go();
    CHECK_EQ(t.player.effect(3).level(), 5782.0f);
    // The loudest of an effect's characters goes before the effects' own volume, but not before the channel's.
    t.fake.files[200002].speakers[0] = 6;
    t.run(t.player.effect(4), 200002);
    CHECK_EQ(t.player.effect(4).speaker(), 1);
    CHECK_EQ(t.player.effect(4).level(), 3841.0f);  // 8195 / 2 = 4097; * 30721 / 32768
    t.player.effect(4).ownVolume = 0x8000;
    t.go(1);
    CHECK_EQ(t.player.effect(4).level(), 30721.0f);

    // Two fades multiply, each in whole numbers, and a second one of a kind changes nothing.
    t.go(100);
    t.player.effect(3).fadeOut(60);
    t.go(500);
    CHECK_EQ(t.fake.volume(200001), 2891);
    t.player.effect(3).fadeOut(6);
    t.go(0);
    CHECK_EQ(t.fake.volume(200001), 2891);
    t.player.effect(3).fadeOutStop(60);
    t.go(50);  // of 1000 ms, and of 8 frames
    CHECK_EQ(t.fake.volume(200001), 2891 * 2 * 450 / 1000 * 83 / 133);

    // A loop that fades out starts again; while the script goes back its fade is taken back.
    Table u(SoundRules::littleBusters());
    u.run(u.player.effect(1), 200001, 2);
    r.volume = 1;
    CHECK(u.player.effect(1).play(r));
    u.go(10);
    CHECK_EQ(u.fake.next, 2);
    u.player.effect(1).fadeOut(60);
    u.go(10);
    u.frame.goingBack = true;
    u.go(10);
    CHECK(u.player.effect(1).play(r));
    u.go(10);
    CHECK_EQ(u.fake.next, 2);
    CHECK(!u.player.effect(1).allFadingOut());
    u.frame.goingBack = false;
    u.player.effect(1).fadeOut(60);
    u.go(10);
    CHECK(u.player.effect(1).play(r));
    for (int i = 0; i < 4; ++i) u.go(10);
    CHECK_EQ(u.fake.next, 3);

    // Stopping: what was asked for in place of the sound that plays still comes, and until the file has ended the channel
    // counts as playing, so the same loop is not started again.
    Table v(SoundRules::littleBusters());
    SoundChannel& e = v.player.effect(2);
    v.run(e, 200001, 2);
    r.id = 200002;
    CHECK(e.play(r));
    e.stop(0);
    CHECK_EQ(e.requestedId(), 200002);
    for (int i = 0; i < 4; ++i) v.go(10);
    CHECK_EQ(e.id(), 200002);
    CHECK(e.playing());
    e.stop(0);
    CHECK(!e.halted());
    CHECK(e.play(r));
    for (int i = 0; i < 4; ++i) v.go(10);
    CHECK(!e.busy());

    // A fade for good lasts eight frames whatever the caller says, and no fade begins after it.
    v.run(e, 200001, 2);
    for (int i = 0; i < 4; ++i) v.go(10);
    e.fadeOutStop(60);
    e.fadeOut(60);
    v.go(100);
    CHECK_EQ(v.fake.volume(200001), 11520 * 33 / 133);
    for (int i = 0; i < 3; ++i) v.go(17);
    CHECK(v.fake.volume(200001) <= 0);

    // The script's music stops at once if no frames are given; an effect that is stopped is at full volume again.
    ScriptSounds sounds(v.player);
    sounds.playMusic(100001, 2, 1.0f);
    v.go();
    v.go();
    CHECK(v.player.music().playing());
    sounds.stopMusic(0, false);
    CHECK_EQ(sounds.music.id, 0);
    v.go();
    v.go();
    CHECK(!v.player.music().busy());
    sounds.playEffect({.channel = 5, .id = 200003, .mode = 2, .volume = 0.5f});
    CHECK_EQ(sounds.effects[5].volume.value, 0.5f);
    sounds.stopEffect(5, 10, 0);
    CHECK_EQ(sounds.effects[5].volume.value, 1.0f);

    // A voice that names no character is as loud as the one its channel stands for, and as all voices.
    v.player.settings.characters = 2;
    v.player.settings.characterVolume = {0x8000, 0x4000};
    v.player.settings.voices = 0x2000;
    SoundChannel& voice = v.player.systemVoice(0);
    voice.voiceOf = 1;
    v.run(voice, 1);
    CHECK_EQ(voice.level(), 3840.0f);  // 0x4000 * 240 / 256, a quarter of it
}

void ruleTests() {
    CHECK(soundRulesFor(LucaGame::Air).oneAutomaticEffect);
    CHECK(soundRulesFor(LucaGame::Cartagra).waitForStart);
    CHECK(soundRulesFor(LucaGame::Lunaria).fadesWait && !soundRulesFor(LucaGame::Lunaria).stopSinksWithFade);
    CHECK(soundRulesFor(LucaGame::SummerPocketsRB).stopSinksWithFade);
    CHECK(!soundRulesFor(LucaGame::Loopers).hardSkipDropsLogVoice);
    CHECK(!soundRulesFor(LucaGame::Kanon).fadesWait && !soundRulesFor(LucaGame::Unknown).fadesWait);

    // The archives of these two aren't in Kanon.exe's order; the others' are.
    CHECK_EQ(soundRulesFor(LucaGame::SummerPocketsRB).systemNumbers[3], 26);
    CHECK_EQ(soundRulesFor(LucaGame::Loopers).systemNumbers[8], 7);
    CHECK_EQ(soundRulesFor(LucaGame::Cartagra).systemNumbers[3], 0);

    for (const SoundRules& rules : allRules()) {
        {
            // Every channel has to stop, half a second later: only where the fade itself waits.
            Stage t(rules);
            t.play(0, 200001, 2);
            t.step();
            t.step();
            CHECK(t.stopEffect(-1, 60, 30) == SoundNext::Yield);
            t.step(750);
            CHECK_EQ(t.fake.volume(200001), rules.fadesWait ? 8640 : 2880);
        }
        {
            // Skipping takes the fade away, and with it the delay.
            Stage t(rules);
            t.play(0, 200001, 2);
            t.step();
            t.step();
            t.script.moment.skipA = t.script.moment.skipB = true;
            t.stopEffect(0, 60, 30);
            t.step(1);
            CHECK_EQ(t.fake.count(200001), 0);
        }
        for (const bool hard : {false, true}) {
            // Which of the two skip tests takes the fade away.
            for (const bool strict : {false, true}) {
                Stage t(rules);
                t.play(0, 200001, 2);
                t.step();
                t.step();
                t.script.moment.skipA = strict;
                t.script.moment.skipB = !strict;
                ScriptSounds::Se c;
                c.channel = 0;
                c.frames = 60;
                c.hard = hard;
                t.script.se(c, t.ahead);
                t.step(10);
                const bool asked = hard || rules.stopsByStrictSkip;
                CHECK_EQ(t.fake.count(200001), asked == strict ? 0 : 1);
            }
        }
        {
            // Effects without a channel of their own: one exe lets only the last one sound, but for loops.
            Stage t(rules);
            t.play(-1, 200001);
            t.step();
            t.play(-1, 200002, 2);
            t.step();
            t.step();
            const int others = rules.oneAutomaticEffect ? 0 : 1;
            CHECK_EQ(t.fake.count(200001), others);
            CHECK_EQ(t.fake.count(200002), 1);
            t.play(1, 200004);  // one with a channel doesn't count
            t.play(-1, 200003);
            t.step();
            t.play(-1, 200005);
            t.step();
            t.step();
            CHECK_EQ(t.fake.count(200003), others);
            CHECK_EQ(t.fake.count(200001), others);
            CHECK(t.fake.count(200002) == 1 && t.fake.count(200004) == 1 && t.fake.count(200005) == 1);
        }
        {
            // A state is put back while the script's volume of the music still moves.
            Stage t(rules);
            t.script.music.id = 100001;
            t.script.music.mode = 2;
            CHECK(!t.script.keepMusic(true, false, 0));
            t.step();
            t.step();
            t.script.music.volume.fadeTo(0.5f, 60);
            t.script.music.volume.delay = 5;
            t.script.keepMusic(true, false, 100001);  // it plays already: the fade goes on
            CHECK(t.script.music.volume.length == 60.0f && t.script.music.volume.delay == 5.0f);
            t.script.music.id = 100002;
            t.script.keepMusic(true, false, 100001);
            const VolumeFade& v = t.script.music.volume;
            if (rules.newMusicEndsFade) {
                CHECK(v.length == 0.0f && v.delay == 0.0f && v.value == 0.5f);
            } else {
                CHECK(v.length == 60.0f && v.delay == 5.0f && v.value == 1.0f);
            }
        }
        {
            // The end of a jump forward.
            Stage t(rules);
            t.run(t.player.music(), 100001, 2);
            t.script.music.id = 100002;
            t.script.music.mode = 2;
            t.script.musicAfterJump();
            t.step();
            t.step();
            CHECK_EQ(t.fake.count(100002), 1);
            CHECK_EQ(t.fake.count(100001), 1);  // 8 frames are 133 ms
            t.step(132);
            CHECK_EQ(t.fake.count(100001), 1);
            t.step(1);
            CHECK_EQ(t.fake.count(100001), 0);
            t.script.musicAfterJump();
            t.step();
            CHECK_EQ(t.fake.count(100002), 1);  // it goes on
            t.script.music.id = 0;
            t.script.musicAfterJump();
            t.step();
            CHECK_EQ(t.fake.count(100002), 0);
        }
    }
}

void movieTests() {
    MovieLevel m;
    CHECK(close(movieGain(m), 0.9375));  // the master volume alone
    m.music = 0xa00;
    CHECK(close(movieGain(m), 0.46876430555));  // 16384 / 32767 * 0.9375
    m.quarterDb = 8;                            // (int)(2560 * 10^(8/80)) = 3222; (3222 << 15) / 5120 = 20620
    CHECK(close(movieGain(m), 20620.0 / 32767 * 0.9375));
    m.operand = 0.5f;
    m.fade = 0x4000;
    CHECK(close(movieGain(m), 5155.0 / 32767 * 0.9375));
    m.fadeAlpha = 51;
    CHECK(close(movieGain(m), 4124.0 / 32767 * 0.9375));
    {   // The fade out comes first, then the task's own: each cuts off what is behind the point.
        MovieLevel small = m;
        small.operand = 5.0f / 32768.0f;
        small.quarterDb.reset();
        small.variable = 0;
        small.music = small.musicDefault;
        small.fade = 0x4000;
        small.fadeAlpha = 128;
        CHECK(close(movieGain(small), 1.0 / 32767 * 0.9375));
    }
    m.fadeAlpha = 255;
    CHECK_EQ(movieGain(m), 0.0f);
    m = {};
    m.variable = -8;
    CHECK(close(movieGain(m), 0.46876430555));
    // The option's default is another one in each exe; at it, a movie has its full level.
    for (const int byDefault : {0x1c00, 0x18e2}) {
        m = {};
        m.music = m.musicDefault = byDefault;
        CHECK(close(movieGain(m), 0.9375));
        m.music = byDefault / 2;
        CHECK(close(movieGain(m), 0.46876430555));
    }
}

// SoundRules::secondMusic: both forms start and end together, and one of them is heard.
void secondMusicTests() {
    Table t(SoundRules::snowGlobe());
    t.fake.add(101001, SoundArchive::Music, 60000);
    SoundChannel& music = t.player.music();
    t.player.hearSecondMusic(false);
    t.run(music, 100001);
    CHECK_EQ(t.fake.count(100001) + 10 * t.fake.count(101001), 11);
    CHECK(0 < t.fake.volume(100001));
    CHECK_EQ(t.fake.volume(101001), 0);
    t.player.hearSecondMusic(true);
    t.go(20);
    CHECK_EQ(t.fake.volume(100001), 0);
    CHECK(0 < t.fake.volume(101001));
    music.stop(0);
    t.go(20);
    t.go(20);
    CHECK_EQ(t.fake.count(100001) + 10 * t.fake.count(101001), 0);
}

}  // namespace

namespace luca_tests {

void soundTests() {
    oggTests();
    levelTests();
    speakerTests();
    fadeTests();
    channelTests();
    musicCommandTests();
    effectCommandTests();
    ruleTests();
    earlyTests();
    movieTests();
    secondMusicTests();
}

}  // namespace luca_tests

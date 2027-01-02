#include "nyan/luca/sound_player.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/game_files.hpp"

namespace nyan::luca {

namespace {

constexpr float kPerFull = 1.0f / 32768.0f;
constexpr int64_t kTail = 0x1800;  // samples; see SoundPlayer
// The clock of the exe's sound device is this far ahead of the sound (ms): Kanon.exe 0x140298f97 and 0x1402991a3,
// CARTAGRA.exe 0x1402fd3df, LUNARiA.exe 0x1402884ec, AIR.exe 0x14029930f.
constexpr double kDeviceAhead = 125.0;

// Frames of 1/60 s in milliseconds, as the exe computes them everywhere.
int frameMs(int frames) { return frames * 1000 / 60; }

int at(const std::vector<int>& values, int index, int otherwise) {
    return index >= 0 && static_cast<size_t>(index) < values.size() ? values[static_cast<size_t>(index)] : otherwise;
}

// The easing the engine installs for its fades (Kanon.exe 0x1402f5020): how far time `t` of `d` counts.
float eased(int ease, float t, float d) {
    if (ease == 1) return (((t * t) / d) / d + 0.0f) * d;
    if (ease == 2) return (1.0f - (((t - d) * (t - d)) / d) / d) * d;
    if (ease == 3) {
        const float half = d * 0.5f;
        if (t < half) return (((t * t) / half) / half + 0.0f) * half;
        const float u = (t - half) - half;
        return (1.0f - ((u * u) / half) / half) * half + half;
    }
    return t;
}

FileKind kindOf(SoundArchive archive) {
    switch (archive) {
        case SoundArchive::Music: return FileKind::Music;
        case SoundArchive::Effect: return FileKind::Effects;
        case SoundArchive::Voice: return FileKind::Voices;
        case SoundArchive::System: break;
    }
    return FileKind::SystemSounds;
}

}  // namespace

std::optional<SoundFile> describeSound(const GameFiles& files, SoundArchive archive, int id) {
    const FileKind kind = kindOf(archive);
    if (!files.has(kind, id)) return std::nullopt;
    SoundFile out;
    out.archive = archive;
    // Every kind counts from the first id its range has, not from the first one there is a file for.
    out.number = archive == SoundArchive::Music ? id - 100000 : archive == SoundArchive::Effect ? id - 200000 : id;
    out.level = static_cast<uint16_t>(files.value(kind, sound_value::kLevel, id));
    out.quarterDb = static_cast<int8_t>(files.value(kind, sound_value::kQuarterDb, id));
    out.ogg.early = files.rules().earlySounds;
    out.fadeTail = files.value(kind, sound_value::kFadeTail, id) != 0;
    out.secondChannel = archive == SoundArchive::System && files.value(kind, sound_value::kChannel, id) == 1;
    const Bytes speakers = files.valueBytes(kind, sound_value::kCharacters, id);
    for (size_t i = 0; i < speakers.size() && i < 32; ++i) {
        out.speakers[i / 4] |= static_cast<uint32_t>(speakers[i]) << (i % 4 * 8);
    }
    return out;
}

SoundRules soundRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi: return SoundRules::kousaiToshi();
        case LucaGame::Cartagra: return SoundRules::cartagra();
        case LucaGame::Lunaria: return SoundRules::lunaria();
        case LucaGame::SnowGlobe: return SoundRules::snowGlobe();
        case LucaGame::Air: return SoundRules::air();
        case LucaGame::SummerPocketsRB: return SoundRules::summerPockets();
        case LucaGame::Loopers: return SoundRules::loopers();
        case LucaGame::LittleBusters: return SoundRules::littleBusters();
        case LucaGame::Harmonia: return SoundRules::harmonia();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return SoundRules::kanon();
}

float quarterDbGain(int quarters) {
    return std::pow(10.0f, (static_cast<float>(quarters) * 0.25f) / 20.0f);
}

DirectSoundLevel directSoundLevel(float gain, float pan) {
    DirectSoundLevel out;
    if (gain > 1.0f) gain = 1.0f;
    out.volume = gain == 0.0f ? -10000 : static_cast<int>(std::log10(gain) * 20.0f * 100.0f);
    out.volume = std::clamp(out.volume, -10000, 0);
    out.pan = static_cast<int>(pan * 10000.0f);
    if (out.pan < -10000 || 10000 < out.pan) out.pan = 0;
    // Windows' rules: hundredths of a dB; -10000 is silence; a pan lowers one side only.
    const auto linear = [](int hundredths) {
        return hundredths <= -10000 ? 0.0f : static_cast<float>(std::pow(10.0, hundredths / 2000.0));
    };
    out.left = linear(out.volume) * linear(-std::max(out.pan, 0));
    out.right = linear(out.volume) * linear(std::min(out.pan, 0));
    return out;
}

void VolumeFade::fadeTo(float target, int frames, int easing) {
    if (frames == 0) {
        value = target;
        length = 0;
        return;
    }
    from = value;
    to = target;
    elapsed = 0;
    length = static_cast<float>(frames);
    ease = easing;
}

void VolumeFade::update(float step) {
    if (length == 0.0f) return;
    if (delay != 0.0f) {
        delay -= step;
        if (0.0f < delay) return;
        delay = 0;
    }
    elapsed += step;
    if (length <= elapsed) {
        value = to;
        length = 0;
    } else {
        value = ((to - from) * eased(ease, elapsed, length)) / length + from;
    }
}

// ------------------------------------------------------------------------------------------------------ SoundChannel

SoundChannel* SoundChannel::second() const {
    return player_.rules_.secondMusic && this == &player_.music() ? &player_.channels_[SoundPlayer::kSecondMusic] : nullptr;
}

bool SoundChannel::play(const Request& asked) {
    Request request = asked;
    if (SoundChannel* other = second(); other && other->holds(asked.id + 1000)) {
        request.id += 1000;
        other->play(request);
        request.id = asked.id;
    }
    if (follows_ == Volume::System) request.id = player_.systemNumber(asked.id);
    if (!player_.files_.find(archives_, request.id)) {
        if (request.id != 0 && player_.missing) player_.missing(request.id);
        return true;
    }
    step();
    return this->request(request, 0);
}

bool SoundChannel::crossFade(const Request& request) {
    if (SoundChannel* other = second(); other && other->holds(request.id + 1000)) {
        Request same = request;
        same.id += 1000;
        other->request(same, 60);
    }
    return this->request(request, 60);
}

// LITBUS_WIN32.exe 0x46b4a0 and, with a cross fade, 0x46b790.
bool SoundChannel::replayedEarly(bool crossFade) {
    bool over = false, fading = false;
    for (const Codec& c : codecs_) {
        if (c.state == 0) continue;
        if (c.out < 0 || c.stop < 0) over = true;
        if (c.fadesOut()) fading = true;
    }
    if (over && !crossFade) return false;
    if (!fading) return true;
    const SoundFrame& f = player_.frame();
    if (!f.goingBack && !f.jumping) return false;
    cancelFadeOut();
    return true;
}

// The loop that is wanted plays already. True: it stays as it is. False: it is started again.
bool SoundChannel::replayed(bool crossFade) {
    if (player_.rules_.early) return replayedEarly(crossFade);
    if (someFadingOut()) return true;
    bool over = false, active = false;
    for (const Codec& c : codecs_) {
        if (c.state == 0) continue;
        if (c.out == 1 || c.stop == 1) return true;
        if (c.out < 0 || c.stop < 0) over = true;
        if (0 < c.state) active = true;
    }
    if (over && !crossFade) return false;
    if (!allFadingOut()) return true;
    // It is fading out. When the script goes back or jumps, the fade is taken back.
    const SoundFrame& f = player_.frame();
    if ((f.goingBack || f.jumping) && (active || crossFade)) {
        cancelFadeOut();
        return true;
    }
    return false;
}

bool SoundChannel::request(const Request& request, int fadeFrames) {
    const std::optional<SoundFile> file = player_.files_.find(archives_, request.id);
    if (!file) return true;
    const bool crossFade = fadeFrames != 0;
    int mode = request.mode;
    if (state_ == 11 && now_.id == request.id && mode == 2) {
        if (now_.loop && replayed(crossFade)) return true;
    } else if (mode < 0) {
        mode = 0;
    }
    if (!crossFade && next_.id != 0 && state_ < 0 && !player_.rules_.early) {
        state_ = 0;
        step_ = 0;
    }
    // What a caller has set for the next start (fade in, delay) stays.
    next_.id = request.id;
    next_.file = *file;
    next_.once = mode == 1;
    next_.loop = mode == 2;
    next_.volume = request.volume;
    next_.pan = request.pan;
    next_.gain = request.gain;
    next_.endMs = request.endMs;

    if (atOnce_ == 0) {
        const SoundFrame& f = player_.frame();
        for (Codec& c : codecs_) {
            if (c.state == 0) continue;
            const bool going = c.stop < 0 || c.stop == 2;
            if (!going) {
                codecFadeStop(c, fadeFrames);
            } else if (!player_.rules_.early && !crossFade && mode == 2 && (f.goingBack || f.jumping)) {
                codecFadeStop(c, 8);
            }
        }
        if (state_ == 10) {
            state_ = -1;
            step_ = 3;
        } else if (state_ == 11) {
            step_ = 0;
        } else if (state_ == 0) {
            state_ = 1;
        }
    } else {
        step_ = 0;
        state_ = 1;
    }
    if (!crossFade) gap_ = 0;
    return true;
}

// Kanon.exe 0x140155990, 0x140155f3e (0x1401055e0 reads the variable), CARTAGRA.exe 0x1401b2561, 0x1401b2b9c.
void SoundChannel::setGap() {
    const uint16_t gap = static_cast<uint16_t>(player_.frame().gap);
    gap_ = gap != 0 ? gap : SoundFrame::kGap;
}

void SoundChannel::stop(int frames) {
    if (SoundChannel* other = second()) other->stop(frames);
    if (player_.rules_.early) {
        // LITBUS_WIN32.exe 0x46ba90. A sound that was asked for in place of the one that plays still comes.
        0 < frames && state_ == 11 ? fadeOut(frames, 0) : haltEarly();
        return;
    }
    if (0 < frames && state_ == 11) {
        fadeOut(frames, 0);
        setGap();
        return;
    }
    if (0 < state_) {
        halt();
        setGap();
    }
    if (next_.id != 0) forgetRequest();
}

void SoundChannel::fadeOut(int frames, int delay) {
    if (SoundChannel* other = second()) other->fadeOut(frames, delay);
    if (player_.rules_.early && delay <= 0) {  // LITBUS_WIN32.exe 0x46bb60, which knows no delay
        if (frames < 1 || state_ != 11) {
            haltEarly();
            return;
        }
        for (Codec& c : codecs_) {
            if (c.state != 0 && !c.fadesOut()) codecFadeOut(c, frames, 0);
        }
        return;
    }
    const bool wait = player_.rules_.fadesWait;
    if (!wait && 0 < delay) {
        laterFadeOut_ = frames;
        laterFadeStop_ = -1;
        laterFrame_ = player_.frame_.frames + static_cast<double>(delay);
        return;
    }
    if (frames < 1 || state_ != 11) {
        for (Codec& c : codecs_) {
            if (c.state != 0) codecFadeStop(c, frames);
        }
        halt();
        if (next_.id != 0) forgetRequest();
    } else {
        for (Codec& c : codecs_) {
            if (c.state != 0) codecFadeOut(c, frames, wait ? delay : 0);
        }
    }
}

void SoundChannel::fadeOutStop(int frames, int delay) {
    if (SoundChannel* other = second()) other->fadeOutStop(frames, delay);
    if (player_.rules_.early && delay == 0) {  // LITBUS_WIN32.exe 0x46bc70: 8 frames, whatever the caller says
        if (state_ != 0 && state_ <= 10) {
            haltEarly();
            return;
        }
        for (Codec& c : codecs_) {
            if (c.state != 0 && 0 <= c.stop && c.stop != 2) codecFadeStop(c, 8);
        }
        return;
    }
    if (1 <= state_ && state_ <= 10) {
        halt();
    } else {
        if (!player_.rules_.fadesWait && delay != 0) {
            laterFadeStop_ = frames;
            laterFadeOut_ = -1;
            laterFrame_ = player_.frame_.frames + static_cast<double>(delay);
            return;
        }
        for (Codec& c : codecs_) {
            if (c.state != 0) codecFadeStop(c, frames);
        }
    }
    setGap();
}

// Kanon.exe 0x1401565b0, CARTAGRA.exe 0x1401b3210, LUNARiA.exe 0x140151a20, AIR.exe 0x140157030: ends what isn't fading
// out for good.
void SoundChannel::halt() {
    if (0 < state_) {
        if (state_ == 11) {
            for (Codec& c : codecs_) {
                if (c.state != 0 && c.stop >= 0 && c.stop != 2) codecStop(c);
            }
            state_ = 12;
        } else {
            state_ = -1;
        }
    }
    laterFadeOut_ = -1;
    laterFadeStop_ = -1;
}

// LITBUS_WIN32.exe 0x46bea0. A channel that plays goes on counting as one until its files have ended: there is no state 12.
void SoundChannel::haltEarly() {
    if (state_ == 11) {
        for (Codec& c : codecs_) {
            if (c.state != 0 && 0 <= c.stop && c.stop != 2) codecStop(c);
        }
    } else if (0 < state_) {
        state_ = -1;
    }
}

void SoundChannel::cancelFadeOut() {
    if (SoundChannel* other = second()) other->cancelFadeOut();
    for (Codec& c : codecs_) {
        if (c.state != 0) codecCancelFade(c);
    }
}

void SoundChannel::keepFadingOut() {
    if (SoundChannel* other = second()) other->keepFadingOut();
    for (Codec& c : codecs_) {
        if (c.state != 0) codecKeepFading(c);
    }
}

void SoundChannel::endFade(int ms) {
    if (SoundChannel* other = second()) other->endFade(ms);
    for (Codec& c : codecs_) {
        if (c.state == 0 || c.stop != 2) continue;
        if (static_cast<double>(ms) < static_cast<double>(c.stopLength) - c.stopTimer.elapsed(player_.frame_.now)) {
            codecFadeStop(c, ms);
        }
        codecStop(c);
    }
}

void SoundChannel::endCrossFade() {
    if (SoundChannel* other = second()) other->endCrossFade();
    if (!someFadingOut()) return;
    for (Codec& c : codecs_) {
        if (c.state == 0) continue;
        if (c.fadesOut()) codecStop(c);
        codecCancelFade(c);
    }
}

bool SoundChannel::starting() const {
    if (state_ == 0) return false;
    if (follows_ == Volume::Music) return state_ != 10 && state_ != 11;
    return state_ != 11 && !(state_ == 10 && now_.delayMs != 0);
}

bool SoundChannel::allFadingOut() const {
    if (state_ == 0) return false;
    bool some = false;
    for (const Codec& c : codecs_) {
        if (c.state == 0) continue;
        if (!c.fadesOut()) return false;
        some = true;
    }
    return some;
}

bool SoundChannel::someFadingOut() const {
    if (state_ == 0) return false;
    bool out = false, stays = false;
    for (const Codec& c : codecs_) {
        if (c.state != 0) (c.fadesOut() ? out : stays) = true;
    }
    return out && stays;
}

double SoundChannel::position() const {
    if (state_ != 11) return -1.0;
    const Codec& c = codecs_[static_cast<size_t>(current_)];
    if (c.state == 0 || c.state == 10) return 0.0;
    if (c.state != 11) return -1.0;
    return static_cast<double>(static_cast<float>(c.play.elapsed(player_.frame_.now)));
}

double SoundChannel::sinceEnd() const {
    if (state_ != 0) return 0;
    return static_cast<double>(static_cast<float>(ended_.elapsed(player_.frame_.now)));
}

int SoundChannel::loudness() const {
    const Codec& c = codecs_[static_cast<size_t>(current_)];
    return c.state != 0 ? c.volume : 0;
}

int SoundChannel::sounding() const {
    return static_cast<int>(std::count_if(codecs_.begin(), codecs_.end(), [](const Codec& c) { return c.state != 0; }));
}

bool SoundChannel::holds(int id) const { return player_.files_.find(archives_, id).has_value(); }

bool SoundChannel::load(int id) {
    const std::optional<SoundFile> file = player_.files_.find(archives_, id);
    return !file || player_.files_.load(*file, id);
}

// The character whose volume counts for a file with several: of those that aren't muted the loudest one, the first of
// them if some are equally loud. Kanon.exe 0x14009a490, CARTAGRA.exe 0x1400f3c70, LUNARiA.exe 0x14009a470, AIR.exe
// 0x14009a8f0.
int SoundChannel::pickSpeaker(const std::array<uint32_t, 8>& speakers) const {
    const SoundSettings& s = player_.settings;
    const int characters = std::min(s.characters, 256);
    const auto speaks = [&](int i) { return ((speakers[static_cast<size_t>(i >> 5)] >> (i & 31)) & 1) != 0; };
    const auto muted = [&](int i) {
        const int parent = at(s.characterParent, i, -1);
        const size_t who = static_cast<size_t>(parent >= 0 ? parent : i);
        return who < s.characterMuted.size() && s.characterMuted[who] != 0;
    };
    int heard = 0;
    for (int i = 0; i < characters; ++i) {
        if (speaks(i) && !muted(i)) ++heard;
    }
    int best = -1, loudest = -1;
    for (int i = 0; i < characters; ++i) {
        if (!speaks(i) || (heard >= 2 && muted(i))) continue;
        const int parent = at(s.characterParent, i, -1);
        const int volume = at(s.characterVolume, parent >= 0 ? parent : i, SoundSettings::kFull);
        if (loudest < volume) {
            loudest = volume;
            best = i;
        }
    }
    return best;
}

// How loud the options and the script let the channel be, 32768 = full. Kanon.exe 0x140156670, CARTAGRA.exe
// 0x1401b32a0, LUNARiA.exe 0x140151ab0, AIR.exe 0x1401570c0.
void SoundChannel::updateLevel() {
    const SoundFrame& f = player_.frame();
    const SoundSettings& s = player_.settings;
    if (f.minimised) {
        level_ = 0;
        return;
    }
    if (player_.rules_.early) {
        updateLevelEarly();
        return;
    }
    const float script = scriptVolume();
    if (1 <= f.fastRun && f.fastRun <= 5) {
        level_ = lastLevel_;
        return;
    }
    int all = SoundSettings::kFull;
    int volume = 0;
    switch (follows_) {
        case Volume::Effects: volume = s.effects; break;
        case Volume::System: volume = s.system; break;
        case Volume::Music: volume = s.music; break;
        case Volume::Voices: volume = at(s.characterVolume, 0, SoundSettings::kFull); break;
    }
    if (ownVolume) volume = *ownVolume;
    speaker_ = now_.id != 0 ? pickSpeaker(now_.file.speakers) : -1;
    int parent = -1;
    if (speaker_ >= 0) {
        const int own = at(s.characterVolume, speaker_, SoundSettings::kFull);
        const int factor = at(s.characterFactor, speaker_, SoundSettings::kFull);
        volume = own * factor / 32768;
        parent = at(s.characterParent, speaker_, -1);
        if (parent >= 0) volume = volume * at(s.characterVolume, parent, SoundSettings::kFull) / 32768 * factor / 32768;
        const size_t who = static_cast<size_t>(speaker_);
        if (who < s.characterMuted.size() && s.characterMuted[who]) volume = 0;
        all = s.voices;
    } else if (follows_ == Volume::Voices && 0 < s.characters) {
        all = s.voices;
    }
    float level = static_cast<float>(volume) * script;
    if (speaker_ >= 0) {
        if (const int q = at(s.characterQuarterDb, speaker_, 0)) level *= quarterDbGain(q);
        if (const int q = parent >= 0 ? at(s.characterQuarterDb, parent, 0) : 0) level *= quarterDbGain(q);
    }
    if (!(0.0f <= level)) level = 0;
    if (all != SoundSettings::kFull) level = level * static_cast<float>(all) * kPerFull;
    level = level * static_cast<float>(s.master) * kPerFull;
    level_ = lastLevel_ = level * share;
}

// LITBUS_WIN32.exe 0x46bf00. The script's volume is a whole number up to 255 there; whoever divided it by 255 gets it back.
void SoundChannel::updateLevelEarly() {
    const SoundFrame& f = player_.frame();
    const SoundSettings& s = player_.settings;
    const int script = static_cast<int>(scriptVolume() * 255.0f + 0.001f);
    if (0 < f.fastRun) {
        level_ = lastLevel_;
        return;
    }
    int volume = 0, all = SoundSettings::kFull;
    speaker_ = now_.id != 0 ? pickSpeaker(now_.file.speakers) : -1;
    if (ownVolume) {
        volume = *ownVolume;
    } else if (speaker_ >= 0) {
        volume = at(s.characterVolume, speaker_, SoundSettings::kFull);
        all = s.voices;
    } else {
        switch (follows_) {
            case Volume::Effects: volume = s.effects; break;
            case Volume::System: volume = s.system; break;
            case Volume::Music: volume = s.music; break;
            case Volume::Voices: volume = at(s.characterVolume, voiceOf, SoundSettings::kFull); break;
        }
        if (follows_ == Volume::Voices && 0 <= voiceOf && voiceOf < s.characters) all = s.voices;
    }
    int64_t v = std::max<int64_t>(0, int64_t{volume} * (script * 32768 / 255) / 32768);
    v = v * all / 32768 * s.master / 32768;
    level_ = lastLevel_ = static_cast<float>(std::min<int64_t>(v, 32768));
}

// Takes one of the exe's players for the file that is to start. False: there is none, try again next frame. Part of
// Kanon.exe 0x140156d20, CARTAGRA.exe 0x1401b3920, LUNARiA.exe 0x140152110, AIR.exe 0x140157720; the player takes the
// file in its slot 1 (Kanon.exe 0x14028d750), which also makes all others one older: here `serial`.
bool SoundChannel::startCodec() {
    float gain = -1.0f;
    if (0.0f <= now_.gain) {
        const float loud = static_cast<float>(now_.file.level) * quarterDbGain(now_.file.quarterDb) + 0.5f;
        gain = static_cast<float>(static_cast<int>(loud)) / 32767.0f;
    }
    // Two places are to be free; if they aren't, the oldest sound has to go.
    const size_t most = atOnce_ != 0 ? static_cast<size_t>(atOnce_) : codecs_.size();
    size_t free = 0;
    Codec* oldest = nullptr;
    for (size_t i = 0; i < most; ++i) {
        if (codecs_[i].place < 0) {
            ++free;
        } else if (!oldest || codecs_[i].serial < oldest->serial) {
            oldest = &codecs_[i];
        }
    }
    if (free < 2 && oldest) codecStop(*oldest);

    size_t slot = 0, place = 0;
    while (place < player_.places_.size() && player_.places_[place].used) ++place;
    while (slot < codecs_.size() && 0 <= codecs_[slot].place) ++slot;
    if (place == player_.places_.size() || slot == codecs_.size()) return false;

    Codec& c = codecs_[slot];
    c = Codec{};
    c.place = static_cast<int>(place);
    c.stopFrom = player_.places_[place].stopFrom;
    c.state = 1;
    c.id = now_.id;
    c.file = now_.file;
    c.loop = now_.loop;
    c.gain = gain;
    c.serial = ++player_.serial_;
    player_.places_[place].used = true;
    current_ = static_cast<int>(slot);
    updateLevel();
    return true;
}

// Kanon.exe 0x140156d20, CARTAGRA.exe 0x1401b3920, LUNARiA.exe 0x140152110, AIR.exe 0x140157720.
void SoundChannel::step() {
    const SoundFrame& f = player_.frame_;
    if (0 <= laterFadeOut_ && (0.0 <= f.frames - laterFrame_ || f.skipping)) {
        fadeOut(laterFadeOut_, 0);
        laterFadeOut_ = -1;
    }
    if (0 <= laterFadeStop_ && 0.0 <= f.frames - laterFrame_) {
        fadeOutStop(laterFadeStop_, 0);
        laterFadeStop_ = -1;
    }
    const bool idle = std::all_of(codecs_.begin(), codecs_.end(), [](const Codec& c) { return c.place < 0; });
    if (state_ == 0 && idle) return;
    if (atOnce_ != 0 && 9 < state_ && sounding() == 0) state_ = 0;
    for (Codec& c : codecs_) {
        if (c.place < 0 || c.state != 0) continue;
        player_.places_[static_cast<size_t>(c.place)].used = false;
        c.place = -1;
    }

    if (step_ == 0) {
        if (state_ == 0) return;
        step_ = 1;
    }
    if (step_ == 1) {
        if (!player_.rules_.early && player_.frame().pictureOpening) return;  // LITBUS_WIN32.exe 0x46c130 doesn't ask for it
        delay_.start(f.now, -static_cast<double>(next_.delayMs));  // counts from the frame in which the file is there
        if (next_.id != 0 && !player_.files_.load(next_.file, next_.id)) return;
        now_ = next_;
        next_ = Info{};
        if (now_.id == 0) {
            state_ = 0;
            step_ = 0;
            return;
        }
        if (0 < state_) state_ = 10;
        step_ = 2;
    }
    if (step_ == 2) {
        if (state_ < 0) {
            step_ = 3;
        } else {
            if (now_.delayMs != 0) {
                if (delay_.elapsed(f.now) < 0.0 && state_ != 0) return;
                now_.delayMs = 0;
            }
            if (!startCodec()) return;
            if (player_.rules_.gainVibrates && player_.vibrates) {
                const bool voice = follows_ == Volume::Voices, gain = 0.0f < now_.gain;
                if (gain || (voice && player_.rules_.voiceVibratesByVariables)) player_.vibrates(voice, gain);
            }
            step_ = 3;
        }
    }
    const Codec& current = codecs_[static_cast<size_t>(current_)];
    if (step_ == 3 && atOnce_ == 0) {
        if (state_ == 11 && now_.endMs != 0 && static_cast<double>(now_.endMs) <= position()) stop(0);
        updateLevel();
        if (current.state != 0) {
            if (state_ == 10 && current.state >= 10) state_ = 11;
            for (Codec& c : codecs_) {
                if (c.state == 0 || c.stop < 0 || c.stop == 2) continue;
                if (state_ < 0 || state_ == 12) codecStop(c);
                return;
            }
        }
        // Nothing is left but what fades out for good: the channel is free for the next sound.
        now_.id = 0;
        state_ = next_.id != 0 ? 1 : 0;
        step_ = 0;
        ended_.start(f.now, static_cast<double>(gap_));
        gap_ = 0;
        return;
    }
    if (step_ == 3) {
        if (current.state == 0) {
            state_ = 0;
        } else if (state_ == 10 && current.state >= 10) {
            step_ = 4;
            state_ = 11;
        }
        gap_ = 0;
    }
    if (state_ == 0) step_ = 0;
}

// Slot 11 of the class cSoundCodec: Kanon.exe 0x140158d10, CARTAGRA.exe 0x1401b58f0, LUNARiA.exe 0x140153ec0, AIR.exe
// 0x1401596f0.
void SoundChannel::codecFadeOut(Codec& c, int frames, int delay) {
    if (c.state <= 0) return;
    const double now = player_.frame_.now;
    if (player_.rules_.early) {
        if (c.out == 2) return;
        c.heldOut = level_;
        if (frames == 0 || scriptVolume() == 0.0f) {
            codecStop(c);
            return;
        }
        c.out = 2;
        c.outTimer.start(now);
        c.outLength = frameMs(frames);
        return;
    }
    if (c.out == 0) c.heldOut = static_cast<float>(static_cast<int>(level_));
    if ((frames == 0 && delay == 0) || (scriptVolume() == 0.0f && now_.gain == 0.0f)) {
        codecStop(c);
        return;
    }
    const int ms = frameMs(frames);
    if (c.out == 2) {
        if (c.outLength <= ms) return;
        c.outTimer.start(now, c.outTimer.elapsed(now) * static_cast<double>(ms) / static_cast<double>(c.outLength));
        c.outLength = ms;
        return;
    }
    c.out = 2;
    c.outTimer.start(now);
    c.outLength = ms == 0 && delay != 0 ? 1 : ms;
    c.outDelay = frameMs(delay);
}

// Slot 12: Kanon.exe 0x140158e80, CARTAGRA.exe 0x1401b5ab0, LUNARiA.exe 0x140154080, AIR.exe 0x1401598b0.
void SoundChannel::codecFadeStop(Codec& c, int frames) {
    if (c.state <= 0) return;
    const double now = player_.frame_.now;
    if (player_.rules_.early && c.stop == 2) return;
    c.heldOut = static_cast<float>(static_cast<int>(level_));
    if (player_.rules_.early && frames != 0 && scriptVolume() != 0.0f) {
        c.stop = 2;
        c.stopTimer.start(now);
        c.stopLength = frameMs(frames);
        return;
    }
    if (frames == 0 || scriptVolume() == 0.0f || c.state < 11) {
        codecStop(c);
        return;
    }
    const int ms = frameMs(frames);
    if (c.stopLength == 0 || c.stop != 2) {
        c.stopFrom = codecVolume(c, false);
        c.outAtStop = player_.rules_.stopSinksWithFade && c.outLength != 0 ? c.outTimer.elapsed(now) : 0.0;
        c.stop = 2;
        c.stopTimer.start(now);
        c.stopLength = ms;
    } else if (ms < c.stopLength) {
        c.stopTimer.start(now, c.stopTimer.elapsed(now) * static_cast<double>(ms) / static_cast<double>(c.stopLength));
        c.stopLength = ms;
    } else {
        return;
    }
    c.heldStop = level_;
}

// Slot 13: Kanon.exe 0x140159050, CARTAGRA.exe 0x1401b5cc0, LUNARiA.exe 0x140154280, AIR.exe 0x140159aa0. The new fade
// starts from what the old one has left, and counts the time that has passed once more; that jump is the exe's.
void SoundChannel::codecKeepFading(Codec& c) {
    if (c.state <= 0 || c.out != 2) return;
    c.stopFrom = codecVolume(c, false);
    c.stop = 2;
    c.stopTimer = c.outTimer;
    c.stopLength = c.outLength;
    c.outAtStop = 0;
    c.out = 0;
    c.outTimer.start(player_.frame_.now);
    c.outLength = 0;
    c.outDelay = 0;
}

// Slot 14: Kanon.exe 0x140159110, CARTAGRA.exe 0x1401b5d90, LUNARiA.exe 0x140154340, AIR.exe 0x140159b60.
void SoundChannel::codecCancelFade(Codec& c) {
    c.out = 0;
    c.outTimer.start(player_.frame_.now);
    c.outLength = 0;
    c.outDelay = 0;
    c.heldOut = -1;
    c.heldStop = std::numeric_limits<float>::quiet_NaN();
}

// Slot 17: Kanon.exe 0x14028db10, CARTAGRA.exe 0x1402f1ee0, LUNARiA.exe 0x14027d1d0, AIR.exe 0x14028dce0.
void SoundChannel::codecStop(Codec& c) {
    if (c.state <= 0) return;
    if (c.fadesOut()) {
        const double now = player_.frame_.now;
        c.out = c.stop = 0;
        c.outTimer.start(now);
        c.stopTimer.start(now);
        c.outLength = c.outDelay = c.stopLength = 0;
        c.heldOut = -1;
    }
    c.state = -1;
    if (c.handle != 0) player_.output_.stop(c.handle);
    c.handle = 0;
}

// Slot 16: Kanon.exe 0x140159200, CARTAGRA.exe 0x1401b5e90, LUNARiA.exe 0x140154430, AIR.exe 0x140159c60. 0..32768,
// with the file's own level, the fades and, if perFile, the adjustment that PARAM.PAK has for this piece of music or
// effect.
int SoundChannel::codecVolume(const Codec& c, bool perFile) {
    if (c.state < 0) return 0;
    if (player_.rules_.early) return codecVolumeEarly(c);
    const double now = player_.frame_.now;
    float v = level_;
    if (0.0f <= c.gain) {
        // During a fade the options' level counts as it was when the fade began.
        if (!std::isnan(c.heldStop)) {
            v = c.heldStop;
        } else if (0.0f <= c.heldOut) {
            v = c.heldOut;
        }
        if (0.0f < c.gain) v *= c.gain;
    }
    const auto passed = [&](const SoundTimer& timer, int delay, int length) {
        return std::min(std::max(0, static_cast<int>(timer.elapsed(now) - static_cast<double>(delay))), length);
    };
    const int out = passed(c.outTimer, c.outDelay, c.outLength);

    // The fade in belongs to the channel, not to the file: a sound that has been playing for longer, and is fading out
    // now, ends the fade in of the one that follows. So the new music of a cross fade starts at full volume.
    if (now_.fadeInMs != 0) {
        const double played = c.state == 11 ? c.play.elapsed(now) : -1.0;
        if (played < 0.0) {
            v = 0;
        } else if (static_cast<double>(now_.fadeInMs) <= played) {
            now_.fadeInMs = 0;
        } else {
            v *= static_cast<float>(played) / static_cast<float>(now_.fadeInMs);
        }
    }
    if (c.outLength != 0) {
        if (c.out == 1) {
            v *= static_cast<float>(out) / static_cast<float>(c.outLength);
        } else if (c.out == 2) {
            v = c.state == 11 && out < c.outLength
                    ? v * (static_cast<float>(c.outLength - out) / static_cast<float>(c.outLength))
                    : 0.0f;
        }
    }
    if (c.stopLength != 0) {
        const int stop = passed(c.stopTimer, 0, c.stopLength);
        const float left = static_cast<float>(c.stopLength - stop) / static_cast<float>(c.stopLength);
        if (c.stop == 1) {
            v *= static_cast<float>(stop) / static_cast<float>(c.stopLength);
        } else if (c.stop == 2) {
            int from = c.stopFrom;
            if (c.outLength != 0 && c.outAtStop != 0.0) {
                const double rest = static_cast<double>(c.outLength) - c.outAtStop;
                const double since = static_cast<double>(out) - c.outAtStop;
                from = static_cast<int>((rest - since) * static_cast<double>(from) / rest);
            }
            v = c.state == 11 && stop < c.stopLength ? left * static_cast<float>(from) : 0.0f;
        }
    }
    if (perFile) {
        const SoundSettings& s = player_.settings;
        if (c.file.archive == SoundArchive::Music) v *= quarterDbGain(at(s.musicQuarterDb, c.file.number, 0));
        if (c.file.archive == SoundArchive::Effect) v *= quarterDbGain(at(s.effectQuarterDb, c.file.number, 0));
    }
    if (!(v <= 32768.0f)) v = 32768.0f;
    return static_cast<int>(v);
}

// LITBUS_WIN32.exe, slot 12: 0x46e010.
int SoundChannel::codecVolumeEarly(const Codec& c) const {
    const double now = player_.frame_.now;
    int v = static_cast<int>(0.0f <= c.heldOut ? c.heldOut : level_);
    if (0.0f < c.gain) v = static_cast<int>(static_cast<float>(v) * c.gain);
    const double played = c.state == 11 ? c.play.elapsed(now) : -1.0;
    if (now_.fadeInMs != 0 && 0.0 <= played && played < static_cast<double>(now_.fadeInMs)) {
        v = static_cast<int>(played * static_cast<double>(v) / static_cast<double>(now_.fadeInMs));
    }
    const auto fade = [&](int kind, const SoundTimer& timer, int length) {
        if (length == 0 || (kind != 1 && kind != 2)) return;
        const int passed = std::min(static_cast<int>(timer.elapsed(now)), length);
        v = static_cast<int>(int64_t{kind == 1 ? passed : length - passed} * v / length);
    };
    fade(c.out, c.outTimer, c.outLength);
    fade(c.stop, c.stopTimer, c.stopLength);
    return v;
}

// What the thread of a file does in each round: Kanon.exe 0x14028dbe0, CARTAGRA.exe 0x1402f1fb0, LUNARiA.exe
// 0x14027d2a0, AIR.exe 0x14028ddb0.
void SoundChannel::tick() {
    const SoundFrame& f = player_.frame_;
    SoundOutput& output = player_.output_;
    for (Codec& c : codecs_) {
        if (c.state == 0) continue;
        if (c.state == 1) {
            c.handle = output.start(c.file, c.id, c.loop);
            c.state = c.handle != 0 ? 10 : -1;
            if (c.handle != 0) c.tags = output.tags(c.handle);
        }
        bool over = c.state < 0;
        if (c.state == 11 && c.file.fadeTail && !c.loop && c.stop != 2 && kTail <= c.tags.samples) {
            const double ms = std::max(0.0, c.play.elapsed(f.now) + kDeviceAhead);
            const int64_t played = static_cast<int64_t>(static_cast<double>(c.tags.sampleRate) * ms / 1000.0);
            if (c.tags.samples - kTail < played && 0 < c.tags.channels && 0 < c.tags.sampleRate) {
                c.stop = 2;  // stopFrom stays what it was
                c.stopTimer.start(f.now);
                c.stopLength = static_cast<int>(kTail) / (c.tags.channels * 2) * 1000 / c.tags.sampleRate;
            }
        }
        if (!over && 0 < c.out) {
            const bool cut = f.skipping && 200 < c.outLength;
            const double passed = c.outTimer.elapsed(f.now) - static_cast<double>(c.outDelay);
            if (cut || static_cast<double>(c.outLength) <= passed) {
                over = c.out == 2;
                if (c.out == 1) {
                    c.out = 0;
                    c.outLength = 0;
                    c.outTimer.start(f.now);
                }
            }
        }
        if (!over && c.stop == 2) over = static_cast<double>(c.stopLength) <= c.stopTimer.elapsed(f.now);
        if (!over && c.state == 11) over = output.ended(c.handle);
        if (over) {
            if (c.handle != 0) output.stop(c.handle);
            const int place = c.place;
            player_.places_[static_cast<size_t>(place)].stopFrom = c.stopFrom;
            c = Codec{};
            c.place = place;  // until the next step()
            continue;
        }
        c.volume = codecVolume(c, true);
        if (c.volume != c.sentVolume || now_.pan != c.sentPan) {
            output.setLevel(c.handle, static_cast<float>(c.volume) / 32767.0f, now_.pan);
            c.sentVolume = c.volume;
            c.sentPan = now_.pan;
        }
        if (c.state == 10 && output.running(c.handle)) {
            c.state = 11;
            c.play.start(f.now);
        }
    }
}

// ------------------------------------------------------------------------------------------------------- SoundPlayer

SoundPlayer::SoundPlayer(SoundFiles& files, SoundOutput& output, const SoundRules& rules)
    : files_(files), output_(output), rules_(rules) {
    using Archive = SoundArchive;
    using Volume = SoundChannel::Volume;
    const auto add = [&](std::vector<Archive> archives, Volume volume, int atOnce) {
        channels_.push_back(SoundChannel(*this, std::move(archives), volume, atOnce));
    };
    // An effect channel can also play music and voices; channel 15 is as loud as the voices.
    for (int i = 0; i < kEffects; ++i) {
        add({Archive::Effect, Archive::Music, Archive::Voice}, i == 15 ? Volume::Voices : Volume::Effects, 0);
    }
    add({Archive::Music}, Volume::Music, 0);
    for (int i = 0; i < kVoices + 2; ++i) add({Archive::Voice}, Volume::Voices, 0);
    add({Archive::System}, Volume::System, 4);
    add({Archive::System}, Volume::System, 2);  // CARTAGRA.exe 0x140fe32f0, see system2()
    if (rules.secondMusic) {
        add({Archive::Music}, Volume::Music, 0);
        channels_[kSecondMusic].share = 0.0f;  // until the first frame says which one is heard
    }
}

int SoundPlayer::systemNumber(int id) const {
    const auto& numbers = rules_.systemNumbers;
    const int own = 0 < id && id < static_cast<int>(numbers.size()) ? numbers[static_cast<size_t>(id)] : 0;
    return own != 0 ? own : id;
}

// planetarian_SnowGlobe.exe 0x14031ca2d: the second form is a little louder than its files, 10 to the power of 0.0325.
void SoundPlayer::hearSecondMusic(bool second) {
    if (!rules_.secondMusic) return;
    music().share = second ? 0.0f : 1.0f;
    channels_[kSecondMusic].share = second ? std::pow(10.0f, 0.0325f) : 0.0f;
    // Both go by the same record of the script (0x140ff8fa8, 0x140ff9628) and the same volume of the music page.
    channels_[kSecondMusic].follow(music().followed());
    channels_[kSecondMusic].ownVolume = music().ownVolume;
}

// CARTAGRA.exe 0x1400f4ec0.
bool SoundPlayer::playSystem(int id, float volume) {
    const std::optional<SoundFile> file = files_.find({SoundArchive::System}, systemNumber(id));
    SoundChannel& channel = file && file->secondChannel ? system2() : system();
    return channel.play({.id = id, .mode = -1, .volume = volume});
}

SoundPlayer::~SoundPlayer() {
    for (SoundChannel& channel : channels_) {
        for (SoundChannel::Codec& c : channel.codecs_) {
            if (c.handle != 0) output_.stop(c.handle);
        }
    }
}

void SoundPlayer::update(const SoundFrame& frame) {
    frame_ = frame;
    for (SoundChannel& channel : channels_) channel.step();
    tick(frame.now);
}

void SoundPlayer::tick(double now) {
    frame_.now = now;
    for (SoundChannel& channel : channels_) channel.tick();
}

// ------------------------------------------------------------------------------------------------------ ScriptSounds

namespace {

// Modes that keep sounding with the record: a loop, or once per place in the script.
bool keeps(const SoundRecord& record) { return record.mode == 2 || record.mode == 4; }

// Kanon.exe 0x1400a7980, CARTAGRA.exe 0x140101730, LUNARiA.exe 0x1400a68f0, AIR.exe 0x1400a6c80.
void clear(SoundRecord& record) {
    const int endMs = record.endMs;
    record = SoundRecord{};
    record.endMs = endMs;
}

// LITBUS_WIN32.exe 0x4339f0: full volume again, too.
void clearWhole(SoundRecord& record) {
    record = SoundRecord{};
    record.volume.set(1.0f);
}

}  // namespace

ScriptSounds::~ScriptSounds() {
    const auto let = [](SoundChannel& channel, const SoundRecord& record) {
        if (channel.followed() == &record.volume) channel.follow(nullptr);
    };
    let(player_.music(), music);
    for (int i = 0; i < SoundPlayer::kEffects; ++i) let(player_.effect(i), effects[static_cast<size_t>(i)]);
}

bool ScriptSounds::fastRun() const { return 1 <= player_.frame().fastRun && player_.frame().fastRun <= 5; }

bool ScriptSounds::play(SoundChannel& channel, const SoundRecord& record) {
    // Kanon.exe 0x1400a79b0, CARTAGRA.exe 0x140101770, LUNARiA.exe 0x1400a6920, AIR.exe 0x1400a6cb0.
    SoundChannel::Request request;
    request.id = record.id;
    request.mode = record.mode;
    request.volume = record.volume.value;
    request.pan = static_cast<float>(record.pan);
    request.gain = record.gain;
    request.endMs = record.endMs;
    return channel.play(request);
}

void ScriptSounds::playMusic(int id, int mode, float volume, int delayMs) {
    music.id = id;
    music.mode = mode;
    music.volume.set(volume);
    music.endMs = 0;
    if (heard) heard(id);
    if (player_.frame().fastRun == 1) return;
    SoundChannel& channel = player_.music();
    if (delayMs != 0) {
        if (channel.allFadingOut()) channel.keepFadingOut();
        channel.setDelay(delayMs);
    }
    play(channel, music);
}

void ScriptSounds::crossFadeMusic(int id, float volume, int frames) {
    music.id = id;
    music.mode = 2;
    music.volume.set(volume);
    music.endMs = 0;
    if (heard) heard(id);
    SoundChannel& channel = player_.music();
    if (frames != 0) channel.setFadeIn(frameMs(frames));
    SoundChannel::Request request;
    request.id = id;
    request.mode = 2;
    request.volume = volume;
    channel.crossFade(request);
}

void ScriptSounds::stopMusic(int frames, bool forGood) {
    SoundChannel& channel = player_.music();
    if (player_.rules().early) {  // LITBUS_WIN32.exe 0x432940
        if (channel.busy() && (music.id == 0 || !fastRun())) {
            channel.stop(music.id != 0 && player_.frame().skipping ? 0 : frames);
        }
        music.id = 0;
        return;
    }
    if (frames == 0) {
        frames = 8;
        forGood = true;
    }
    if (music.id == 0) {
        if (channel.busy()) forGood ? channel.fadeOutStop(frames) : channel.stop(frames);
        return;
    }
    if (!fastRun() && channel.busy()) {
        if (forGood) {
            channel.fadeOutStop(frames);
        } else if (player_.frame().skipping) {
            channel.stop(0);
        } else {
            channel.fadeOut(frames, 0);
        }
    }
    music.id = 0;
}

int ScriptSounds::pickEffect(uint32_t taken) const {
    for (int i = 16; i < SoundPlayer::kEffects; ++i) {
        const SoundRecord& record = effects[static_cast<size_t>(i)];
        const bool looping = record.id != 0 && keeps(record);
        if (!looping && !player_.effect(i).busy() && ((taken >> i) & 1) == 0) return i;
    }
    return -1;
}

int ScriptSounds::playEffect(const Effect& e) {
    int number = e.channel;
    if (number < 0) {
        number = pickEffect(frameTaken_);
        frameTaken_ |= 1u << (number & 31);
    }
    if (number < 0 || number >= SoundPlayer::kEffects) return number;
    SoundChannel& channel = player_.effect(number);
    SoundRecord& record = effects[static_cast<size_t>(number)];
    const bool stays = e.mode == 2 || e.mode == 4;
    if (!stays && e.mode != 0 && e.mode != 1) return number;

    const bool early = player_.rules().early;
    const auto note = [&] {
        early ? clearWhole(record) : clear(record);
        record.id = e.id;
        record.mode = e.mode;
        if (0.0f <= e.volume) record.volume.set(e.volume);
        record.pan = e.pan;
        record.gain = e.gain;
    };
    if (stays) {
        if (e.id < 1) {
            channel.stop(0);
            if (record.mode == 4) record.sounded = false;
            return number;
        }
        if (fastRun()) {
            note();
            return number;
        }
        if (channel.busy() && channel.id() == e.id) return number;
    } else {
        if (e.id == 0) {
            if (e.mode == 1) early ? clearWhole(record) : clear(record);
            record.id = 0;
            channel.stop(0);
            return number;
        }
        if (fastRun()) return number;
        if (e.id < 0) {  // only changes how the sound that plays counts
            record.mode = e.mode;
            channel.setOnce(e.mode == 1);
            return number;
        }
    }
    SoundChannel::Request request;
    request.id = e.id;
    request.mode = e.mode;
    request.volume = e.volume;
    request.pan = static_cast<float>(e.pan);
    request.gain = e.gain;
    request.endMs = stays ? 0 : e.endMs;
    if (!channel.play(request)) return -1;
    if (e.delayMs != 0) channel.setDelay(e.delayMs);
    note();
    record.sounded = e.mode == 4;
    return number;
}

void ScriptSounds::stopEffect(int number, int frames, int delay) {
    if (number < 0 || number >= SoundPlayer::kEffects) return;
    SoundChannel& channel = player_.effect(number);
    if (fastRun() || frames == 0) {
        channel.stop(0);
    } else {
        channel.fadeOut(frames, delay);
    }
    SoundRecord& record = effects[static_cast<size_t>(number)];
    if (player_.rules().early) {  // LITBUS_WIN32.exe 0x432d30
        clearWhole(record);
        return;
    }
    record.id = 0;
    record.mode = 0;
    record.pan = 0;
    record.gain = 0;
    record.sounded = false;
}

void ScriptSounds::stopVoices(int frames) {
    for (int i = 0; i < SoundPlayer::kVoices; ++i) player_.voice(i).fadeOutStop(frames);
}

namespace {

SoundNext goOnIf(bool goOn) { return goOn ? SoundNext::GoOn : SoundNext::Yield; }

// Does another stop follow? Then it is to happen in the same frame.
bool stopFollows(SoundLookAhead& ahead) {
    ahead.restart();
    const SoundAhead next = ahead.next();
    if (next.kind == SoundAhead::Kind::Effect) return next.id == 0;
    return next.kind == SoundAhead::Kind::StopEffect;
}

}  // namespace

// Kanon.exe 0x14018de40, CARTAGRA.exe 0x1401ee3f0, LUNARiA.exe 0x140189c80, AIR.exe 0x14018f3b0 with opcode 107.
SoundNext ScriptSounds::bgm(Bgm c, SoundLookAhead& ahead) {
    SoundChannel& channel = player_.music();
    const int delay = moment.skipA ? 0 : c.delay;
    ahead.restart();
    for (SoundAhead next = ahead.next(); next.kind == SoundAhead::Kind::Volume; next = ahead.next()) {
        if (next.target == 0 && next.channel == 0 && next.frames == 0) c.volume = next.volume;
    }
    if (moment.fast) {
        music.id = c.id;
        music.mode = c.id == 0 ? 0 : c.mode;
        music.volume.set(1.0f);
        if (!c.unmarked && heard) heard(c.id);
        return SoundNext::GoOn;
    }
    if (c.id == 0) {
        if (c.frames < 0) {
            if (!moment.confirm && !moment.skipA && channel.allFadingOut()) {
                waiting = true;
                return SoundNext::Again;
            }
            stopMusic(0, false);
        } else if (!c.forGood) {
            channel.fadeOut(moment.skipA ? 0 : c.frames, 0);
            music.id = 0;
        } else {
            channel.fadeOutStop(c.frames);
            music.id = 0;
        }
    } else if (c.mode == 0 || c.mode == 4) {
        playMusic(c.id, c.mode, c.volume, frameMs(delay));
    } else if (!c.cross && c.id == channel.id() && channel.allFadingOut()) {
        channel.cancelFadeOut();
        music.id = c.id;
        music.mode = 2;
        music.volume.set(c.volume);
        music.endMs = 0;
    } else if (c.id != channel.id() || channel.halted()) {
        if (c.cross) {
            crossFadeMusic(c.id, c.volume, c.frames);
        } else {
            playMusic(c.id, 2, c.volume, frameMs(delay));
            if (c.frames != 0) {
                music.volume.set(0.0f);
                music.volume.fadeTo(c.volume, c.frames);
            }
        }
    }
    ahead.restart();
    SoundAhead next = ahead.next();
    while (next.kind == SoundAhead::Kind::Flow) next = ahead.next();
    return goOnIf(next.kind == SoundAhead::Kind::Volume);
}

SoundNext ScriptSounds::bgmWaitStart() const {
    SoundChannel& channel = player_.music();
    const bool waits = !moment.fast && channel.busy() && channel.position() < 0.0 && !channel.requested();
    return waits ? SoundNext::Again : SoundNext::GoOn;
}

SoundNext ScriptSounds::bgmWaitFade() {
    if (moment.fast) return SoundNext::GoOn;
    SoundChannel& channel = player_.music();
    waiting = true;
    if (moment.skipWait) {
        if (channel.busy()) channel.stop(0);
    } else if (channel.busy() && channel.allFadingOut()) {
        return SoundNext::Again;
    }
    waiting = false;
    return SoundNext::GoOn;
}

SoundNext ScriptSounds::bgmEndFade() {
    if (!moment.fast) player_.music().endFade(0);
    return SoundNext::GoOn;
}

// Opcode 113.
SoundNext ScriptSounds::se(const Se& c, SoundLookAhead& ahead) {
    const SoundRules& rules = player_.rules();
    const bool cut = c.hard || rules.stopsByStrictSkip ? moment.skipA : moment.skipB;  // a stop without its fade
    const auto done = [&](SoundNext next) {
        if (next != SoundNext::GoOn) picked = 0;
        return next;
    };
    int number = c.channel;
    if (number < 0 && 0 < c.id) {
        for (int i = 16; rules.oneAutomaticEffect && i < SoundPlayer::kEffects; ++i) {
            if (player_.effect(i).busy() && !player_.effect(i).looping()) stopEffect(i, 0, 0);
        }
        number = pickEffect(picked);
        picked |= 1u << (number & 31);
        if (number < 0) return done(SoundNext::GoOn);
    }
    const bool one = 0 <= number && number < SoundPlayer::kEffects;
    if (!one) {
        // Every channel.
        if (c.id != 0) return done(SoundNext::GoOn);
        const int frames = cut ? 0 : c.frames;
        for (int i = 0; i < SoundPlayer::kEffects; ++i) {
            if (!c.forGood) {
                stopEffect(i, frames, rules.fadesWait ? c.delay : 0);
            } else {
                player_.effect(i).fadeOutStop(frames);
                clear(effects[static_cast<size_t>(i)]);
            }
        }
        picked = 0;
        return goOnIf(moment.fast);
    }
    SoundChannel& channel = player_.effect(number);
    SoundRecord& record = effects[static_cast<size_t>(number)];
    if (c.id == 0) {
        int frames = c.frames, delay = c.delay;
        if (cut) {
            frames = 0;
            if (!rules.fadesWait) delay = 0;
        }
        if (!c.forGood) {
            if (frames != 0 && channel.askedFor()) return SoundNext::Again;
            stopEffect(number, frames, delay);
        } else {
            channel.fadeOutStop(frames, rules.fadesWait ? 0 : delay);
            clear(record);
        }
        return done(goOnIf(moment.fast || stopFollows(ahead)));
    }

    float volume = c.volume < 0.0f ? 1.0f : c.volume;
    if (c.id == channel.id() && channel.busy() && !channel.stopping() && !channel.allFadingOut() && c.mode == 2) {
        return SoundNext::GoOn;
    }
    bool goOn = moment.fast;
    if (!moment.fast || c.mode == 2 || c.mode == 4) {
        bool wait = false;
        if (channel.busy()) {
            stopEffect(number, 0, 0);
            wait = true;
        }
        if (!moment.fast) {
            if (!channel.load(c.id)) wait = true;
            // The sounds of the commands that follow are to start in the same frame, so all of them must be loaded and
            // their channels free before the first one starts.
            bool once = c.mode == 1;
            uint32_t taken = picked;
            goOn = false;
            ahead.restart();
            for (bool more = true; more;) {
                const SoundAhead next = ahead.next();
                if (next.kind == SoundAhead::Kind::Flow) continue;
                if (next.kind == SoundAhead::Kind::Effect) {
                    int other = next.channel;
                    if (other < 0 && 0 < c.id) {
                        other = pickEffect(taken);
                        taken |= 1u << (other & 31);
                    }
                    if (next.id == 0 || next.mode != c.mode) break;
                    if (0 <= other && other < SoundPlayer::kEffects && player_.effect(other).busy()) {
                        stopEffect(other, 0, 0);
                        wait = true;
                    }
                    if (!channel.load(next.id)) wait = true;
                    goOn = true;
                    if (once) {
                        if (next.mode == 1) break;
                        goOn = false;
                    }
                    once = next.mode == 1;
                    continue;
                }
                if (next.kind == SoundAhead::Kind::Stopped) break;
                if (once) {
                    goOn = false;
                    break;
                }
                switch (next.kind) {
                    case SoundAhead::Kind::EndOfSkip: break;
                    case SoundAhead::Kind::StopEffect: goOn = true; break;
                    case SoundAhead::Kind::Volume:
                        if (next.target == 1 && next.channel == number && next.frames == 0) volume = next.volume;
                        goOn = true;
                        break;
                    case SoundAhead::Kind::Shows:
                        goOn = true;
                        more = false;
                        break;
                    case SoundAhead::Kind::Other: break;
                    default: more = false; break;
                }
            }
        }
        if (wait) return done(SoundNext::Again);
    } else if (keeps(record)) {
        stopEffect(number, 0, 0);
    }

    const bool dropped = (c.mode == 1 && moment.runMode) ||
                         ((c.mode == 0 || c.mode == 1) && (moment.skipC || moment.swipe));
    if (dropped) {
        clear(record);
    } else {
        if (c.fadeIn != 0 && !moment.skipA && !moment.fast) channel.setFadeIn(frameMs(c.fadeIn));
        Effect effect;
        effect.channel = number;
        effect.id = c.id;
        effect.mode = c.mode;
        effect.volume = volume;
        effect.pan = c.pan;
        effect.gain = c.gain;
        effect.delayMs = frameMs(c.delay);
        effect.endMs = frameMs(c.end);
        playEffect(effect);
    }
    return done(goOnIf(goOn));
}

// Opcode 114.
SoundNext ScriptSounds::seStop(int which, int frames, SoundLookAhead& ahead) {
    if (moment.skipA) frames = 0;
    if (which < 0) {
        for (int i = 16; i < SoundPlayer::kEffects; ++i) stopEffect(i, frames, 0);
    } else if (which < 1000) {
        stopEffect(which, frames, 0);
    } else {
        for (int i = 0; i < SoundPlayer::kEffects; ++i) {
            if ((i < 16 && effects[static_cast<size_t>(i)].id == which) || player_.effect(i).id() == which) {
                stopEffect(i, frames, 0);
            }
        }
    }
    return goOnIf(stopFollows(ahead));
}

// Opcode 115.
SoundNext ScriptSounds::seWait(int channel, int id) {
    if (channel >= SoundPlayer::kEffects) return SoundNext::GoOn;
    SoundNext next = SoundNext::GoOn;
    const int first = channel < 0 ? 0 : channel;
    const int last = channel < 0 ? SoundPlayer::kEffects - 1 : channel;
    for (int i = first; i <= last; ++i) {
        SoundChannel& effect = player_.effect(i);
        if (player_.rules().waitForStart && effect.starting()) next = SoundNext::Again;
        if (!effect.busy() || effect.looping() || (id != -1 && effect.id() != id)) continue;
        if (moment.skipA || moment.confirm) effect.stop(0);
        waiting = true;
        next = SoundNext::Again;
    }
    return next;
}

// Opcode 117.
SoundNext ScriptSounds::seWaitFade(int channel) {
    if (moment.fast) return SoundNext::GoOn;
    waiting = true;
    const int first = channel < 0 ? 0 : channel;
    const int last = channel < 0 ? 15 : channel;
    for (int i = first; i <= last && i < 16; ++i) {
        SoundChannel& effect = player_.effect(i);
        if (moment.skipWait) {
            if (effect.busy()) effect.stop(0);
        } else if (effect.busy() && effect.allFadingOut()) {
            return SoundNext::Again;
        }
    }
    waiting = false;
    return SoundNext::GoOn;
}

// Opcode 118.
SoundNext ScriptSounds::volume(int target, int channel, float volume, int frames, int delay, SoundLookAhead& ahead) {
    if (target == 0) {
        if (!moment.skipA && !moment.fast && player_.music().starting()) return SoundNext::Again;
        music.volume.fadeTo(volume, frames);
        if (delay != 0) music.volume.delay = static_cast<float>(delay);
    } else if (target == 1) {
        const int first = channel < 0 ? 0 : channel;
        const int last = channel < 0 ? 15 : channel;
        for (int i = first; i <= last && i < SoundPlayer::kEffects; ++i) {
            effects[static_cast<size_t>(i)].volume.fadeTo(volume, frames);
        }
    }
    if (moment.fast) return SoundNext::GoOn;
    ahead.restart();
    return goOnIf(ahead.next().kind == SoundAhead::Kind::Volume);
}

// Opcode 46 with an id.
SoundNext ScriptSounds::voice(int id) {
    if (moment.quiet || moment.hardSkip) return SoundNext::GoOn;
    SoundChannel& channel = player_.voice(0);
    if (!channel.load(id)) return SoundNext::Again;
    if (channel.busy()) channel.fadeOutStop(8);
    SoundChannel::Request request;
    request.id = id;
    request.mode = -1;
    channel.play(request);
    return SoundNext::GoOn;
}

SoundNext ScriptSounds::voiceWait(int ms) {
    for (int i = 0; i < SoundPlayer::kVoices; ++i) {
        SoundChannel& channel = player_.voice(i);
        if (channel.busy() && channel.position() < static_cast<double>(ms)) {
            waiting = true;
            return SoundNext::Again;
        }
    }
    return SoundNext::GoOn;
}

SoundNext ScriptSounds::voiceHold(bool cancel, bool advance, bool voiceGoesOn, bool& runMode) {
    for (int i = 0; i < SoundPlayer::kVoices; ++i) {
        SoundChannel& channel = player_.voice(i);
        if (!channel.busy() || moment.skipB) continue;
        if (cancel && !voiceGoesOn) channel.stop(0);
        runMode = cancel;
        if (!advance && !moment.skipA) {
            waiting = true;
            return SoundNext::Again;
        }
        if (!voiceGoesOn) channel.stop(0);
        break;
    }
    return SoundNext::GoOn;
}

bool ScriptSounds::voiceBefore() {
    const int gap = static_cast<int16_t>(player_.frame().gap);
    SoundChannel& channel = player_.voice(0);
    return channel.busy() ||
           static_cast<float>(channel.sinceEnd()) < static_cast<float>(gap == -1 ? SoundFrame::kGap : gap);
}

// Part of opcode 36.
SoundNext ScriptSounds::messageVoice(int id, bool voiceGoesOn) {
    if (id == 0) return SoundNext::GoOn;
    SoundChannel& channel = player_.voice(0);
    if (channel.holds(id)) {
        if (!moment.hardSkip && !channel.load(id)) return SoundNext::Again;
        bool sounds = false;
        for (int i = 0; i < SoundPlayer::kVoices; ++i) sounds = sounds || player_.voice(i).busy();
        if (voiceGoesOn && sounds) stopVoices();
    }
    return channel.askedFor() ? SoundNext::Again : SoundNext::GoOn;
}

bool ScriptSounds::startMessageVoice(int id) {
    if (id < 1) return true;
    SoundChannel& channel = player_.voice(0);
    if (channel.allFadingOut()) return false;
    if (channel.busy()) channel.fadeOutStop(8);
    SoundChannel::Request request;
    request.id = id;
    request.mode = -1;
    channel.play(request);
    return true;
}

int ScriptSounds::logVoiceChannel(int channel, bool voiceGoesOn) {
    const bool cut = moment.skipA || voiceGoesOn;
    if (cut || channel < 0 || SoundPlayer::kVoices <= channel) {
        for (int i = 0; cut && i < SoundPlayer::kVoices; ++i) {
            if (player_.voice(i).busy()) player_.voice(i).fadeOutStop(8);
        }
        // The first free one but for channel 0. If there is none, the exe wants to choose one of them by a comparison
        // that starts from the greatest value there is, so none is ever chosen, and it ends up behind the voices: with
        // the first of systemVoice().
        channel = 1;
        while (channel < SoundPlayer::kVoices && player_.voice(channel).busy()) ++channel;
    }
    return channel;
}

int ScriptSounds::logVoice(int channel, int id, bool voiceGoesOn) {
    channel = logVoiceChannel(channel, voiceGoesOn);
    if (moment.hardSkip && player_.rules().hardSkipDropsLogVoice) return channel;
    SoundChannel::Request request;
    request.id = id;
    request.mode = -1;
    player_.voice(channel).play(request);
    return channel;
}

// Opcode 47.
SoundNext ScriptSounds::voiceStop() {
    if (!moment.fast) stopVoices();
    return SoundNext::GoOn;
}

// Opcode 129, but for the controller itself.
void ScriptSounds::vibrationStop() {
    for (int i = 16; i < SoundPlayer::kEffects; ++i) {
        SoundChannel& effect = player_.effect(i);
        if (effect.busy() && effect.gain() < 0.0f) effect.stop(0);
    }
}

// Kanon.exe 0x1401fb960, CARTAGRA.exe 0x140260830, LUNARiA.exe 0x1401f8ac0, AIR.exe 0x140201700 (slot 24 of the class
// cScript).
void ScriptSounds::updateVolumes(float step, bool running) {
    frameTaken_ = 0;
    if (fastRun()) return;
    for (int i = 0; i < 16; ++i) {
        SoundChannel& effect = player_.effect(i);
        SoundRecord& record = effects[static_cast<size_t>(i)];
        if (!running) {
            effect.follow(nullptr);
        } else if (effect.active()) {
            record.volume.update(step);
            effect.follow(&record.volume);
        }
    }
    if (player_.music().busy()) {
        music.volume.update(step);
        player_.music().follow(&music.volume);
    }
}

// Part of Kanon.exe 0x1401f96a0, CARTAGRA.exe 0x14025e6d0, LUNARiA.exe 0x1401f68a0, AIR.exe 0x1401ff430.
bool ScriptSounds::keepEffects(bool restored) {
    const bool goingBack = player_.frame().goingBack || player_.frame().jumping;
    bool waits = false;
    for (int i = 0; i < 16; ++i) {
        const SoundRecord& record = effects[static_cast<size_t>(i)];
        if (record.id != 0 && keeps(record) && !player_.effect(i).load(record.id)) waits = true;
    }
    if (waits) return true;
    for (int i = 0; i < 16; ++i) {
        SoundChannel& effect = player_.effect(i);
        SoundRecord& record = effects[static_cast<size_t>(i)];
        if (!goingBack && record.id == 0 && keeps(record)) {
            if (effect.busy() && !effect.allFadingOut()) effect.stop(0);
            if (!effect.busy()) record.mode = 0;
        } else if (record.id == 0 || !keeps(record)) {
            if (!goingBack && record.id != 0 && !effect.busy()) clear(record);  // it has been played
        } else if (!fastRun() && (!effect.busy() || (0 < effect.id() && effect.id() != record.id))) {
            if (restored) effect.setFadeIn(500);
            if ((record.mode != 4 || !record.sounded) && !play(effect, record)) waits = true;
            if (record.mode == 4) record.sounded = true;
        }
    }
    return waits;
}

bool ScriptSounds::keepMusic(bool restored, bool stepBack, int idBefore) {
    SoundChannel& channel = player_.music();
    if (restored && channel.allFadingOut()) return true;
    if (player_.rules().newMusicEndsFade && music.id != (channel.busy() ? channel.id() : 0)) {
        if (music.volume.length != 0.0f) music.volume.value = music.volume.to;
        music.volume.length = 0;
        music.volume.delay = 0;
    }
    if (music.id == 0) {
        channel.stop(0);
    } else if (music.mode != 4 || music.id != idBefore || restored || stepBack) {
        play(channel, music);
    }
    return false;
}

void ScriptSounds::musicAfterJump() {
    SoundChannel& channel = player_.music();
    if (music.id == 0) {
        channel.stop(0);
        return;
    }
    if (channel.busy() && channel.id() != music.id) channel.fadeOutStop(8);
    play(channel, music);
}

bool ScriptSounds::waitForOnce() {
    bool waits = false;
    for (int i = 0; i < SoundPlayer::kEffects; ++i) {
        SoundChannel& effect = player_.effect(i);
        if (!effect.scriptWaits()) continue;
        waits = true;
        if (!moment.skipA) continue;
        effect.stop(0);
        if (i < 16) clear(effects[static_cast<size_t>(i)]);
    }
    return waits;
}

bool ScriptSounds::restore(const std::array<SoundRecord, SoundPlayer::kEffects>& before, bool stepBack) {
    for (SoundChannel& channel : player_.channels_) channel.dropLaterFades();
    for (int i = 0; i < 16; ++i) {
        SoundChannel& effect = player_.effect(i);
        SoundRecord& record = effects[static_cast<size_t>(i)];
        const SoundRecord& old = before[static_cast<size_t>(i)];
        if (record.id == 0 || !keeps(record)) {
            if (effect.busy() && (record.id == 0 || record.id != effect.id())) effect.stop(0);
        } else if (record.id == old.id && effect.busy() && effect.id() == record.id && effect.gain() == record.gain &&
                   !effect.allFadingOut()) {
            if (record.volume.value != old.volume.value) effect.follow(&record.volume);
        } else {
            effect.stop(0);  // keepEffects() starts it again
        }
    }
    for (int i = 16; i < SoundPlayer::kEffects; ++i) player_.effect(i).stop(0);
    stopVoices();
    SoundChannel& channel = player_.music();
    if (stepBack) return true;
    if (music.id == 0) return channel.busy();
    return !channel.busy() || channel.allFadingOut() || channel.id() != music.id;
}

// ------------------------------------------------------------------------------------------------------------ Movies

float movieGain(const MovieLevel& m) {
    int v = static_cast<int>((static_cast<float>(static_cast<int16_t>(m.variable)) + 16.0f) * 0.0625f *
                             static_cast<float>(m.music));
    if (m.quarterDb) v = static_cast<int>(quarterDbGain(*m.quarterDb) * static_cast<float>(v));
    const int32_t shifted = static_cast<int32_t>(static_cast<uint32_t>(v) << 15);
    v = static_cast<int>(static_cast<float>(shifted / m.musicDefault) * m.operand);
    if (0 <= m.fadeAlpha) {
        v = static_cast<int>((static_cast<float>(255 - m.fadeAlpha) / 255.0f) * static_cast<float>(v));
    }
    if (0 <= m.fade) v = v * m.fade / 32768;
    v = std::min(v, 0x7fff);
    return (static_cast<float>(v) / 32767.0f) * static_cast<float>(m.master) * kPerFull;
}

}  // namespace nyan::luca

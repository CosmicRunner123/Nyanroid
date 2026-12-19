#include "ig/sound_out.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace nyan::render::igr {

namespace {

// One sample as the decoder hands it to DirectSound (ig::SoundChannel::pcm16: libvorbisfile's ov_read with
// word 2 and sgned 1, 0x10009e70 -> 0x10015e50), which the mixer takes back as a float, sample / 32768.
// The decoder is Data-level: Sound.dll (PE time 2013-08-04) links libvorbis and libvorbisfile statically, the
// float decoder (ov_read's FMUL 32768.0f / FISTP, not Tremor's integer one), compiled to x87 code; no version
// string is linked, so the release is not known. Nyanroid decodes with stb_vorbis. Compared with libvorbisfile
// (the system's 1.3.7, whose x86-64 ov_read rounds with CVTSD2SI, to nearest even as FISTP does) on every BGM
// and SE of the four games and every 25th voice (1607 files, 3.3e9 samples, both rounded as pcm16 does): the
// same length in every file (and ov_pcm_total equals stb_vorbis's length in all 25530 sound files), the same
// samples but for 0.018% that are one unit apart (0.004 to 0.008% in the SEs, 0.014 to 0.020% in the BGM and
// voices), none further apart. Those units come from the two decoders' float arithmetic; the DLL's own x87
// build cannot be run here to say which side of each it falls on.
float sample16(float f) { return static_cast<float>(ig::SoundChannel::pcm16(f)) / 32768.0f; }

}  // namespace

// The audio thread's side of one play: the decoder on the stream's bytes, and where the play is.
struct SoundOut::Stream {
    std::shared_ptr<const Bytes> data;  // must outlive `vorbis`
    stb_vorbis* vorbis = nullptr;
    bool loop = false;
    uint64_t pass = 0;   // SoundChannel::passFrames: the decoded frames a pass sends to the buffer
    uint64_t stop = 0;   // SoundChannel::stopFrames: a one-shot's frames until the buffer stops
    uint64_t at = 0;     // frames of the current pass given
    uint64_t given = 0;  // frames given since the play started (a one-shot's count towards `stop`)
    bool dry = false;    // the decoder ran out before the pass's end
    float tmp[1024 * 2];

    ~Stream() {
        if (vorbis) stb_vorbis_close(vorbis);
    }

    // Up to n stereo frames as DirectSound plays the buffer; fewer (0 at last) once a one-shot has stopped.
    int pull(float* out, int n) {
        int done = 0;
        while (done < n) {
            uint64_t want = static_cast<uint64_t>(n - done);
            if (!loop) {
                if (given >= stop) break;
                want = std::min(want, stop - given);
            }
            if (at >= pass) {
                if (loop && pass > 0) {
                    // The fill at +0x58 with +0x60 = -1: the decoder seeks to 0 (+0x54) and the pass starts
                    // again within the same segment (0x1000bb8a..0x1000bbf8): no gap.
                    stb_vorbis_seek_start(vorbis);
                    at = 0;
                    dry = false;
                    continue;
                }
                // A one-shot after its last decoded frame: the segment's rest and the segments after it hold
                // zeros (0x1000bce9..0x1000bd07) until the thread stops the buffer. A loop with no frames
                // breaks out of every fill (0x1000bba6..0x1000bbc9) and never stops: silence for ever.
                std::fill(out + done * 2, out + (done + static_cast<int>(want)) * 2, 0.0f);
                done += static_cast<int>(want);
                given += want;
                continue;
            }
            want = std::min({want, pass - at, uint64_t{1024}});
            int got = 0;
            if (!dry) {
                // Two channels asked of the decoder: a stereo file as is; a mono one's single channel on the
                // left with 0 on the right. (3 or more channels never get a buffer: ops_sound.cpp playSound.)
                // The buffer's format is a WAVEFORMATEXTENSIBLE with dwChannelMask 3 (front left | front right,
                // 0x1000abb8) whatever the channel count. Guess: one channel. The buffer is made; at its first
                // Play dsound.dll connects it to the renderer (D:0x100586d0 -> D:0x10055b5f -> D:0x10057d90),
                // and when the audio device reports a channel mask its speaker map (D:0x10067b0e) refuses a mask
                // with more bits than channels (E_INVALIDARG, D:0x10067c88): Play fails, which Sound.dll lets
                // pass (it tests only DSERR_BUFFERLOST, 0x1000b443), so the sound is silent and stopped at once.
                // A device without a mask gets a fixed matrix instead (D:0x10057e53..0x10057e94; what the engine
                // makes of it for one channel was not followed) and plays. Which happens depends on the player's
                // device; Nyanroid plays the channel on the left (and SoundChannel keeps it playing). Every sound
                // file of the four games is stereo at 44100 Hz (all 25530 checked): only other data reaches it.
                got = stb_vorbis_get_samples_float_interleaved(vorbis, 2, tmp, static_cast<int>(want) * 2);
                if (got <= 0) dry = true;
            }
            if (got <= 0) {
                // Guess: the decoder ending before dataBytes, the rest of the pass silent. Only a damaged file
                // does that (dataBytes comes from the stream's length, and every file of the four games
                // decodes to exactly that length under both decoders); the DLL's fill would spin for ever
                // there (ov_read returning 0 adds nothing and the loop at 0x1000bc8b..0x1000bcc4 goes round
                // again, holding the player's mutex), a hang of the sound thread that is not worth copying.
                got = static_cast<int>(want);
                std::fill(out + done * 2, out + (done + got) * 2, 0.0f);
            } else {
                for (int k = 0; k < got * 2; ++k) out[done * 2 + k] = sample16(tmp[k]);
            }
            done += got;
            at += static_cast<uint64_t>(got);
            given += static_cast<uint64_t>(got);
        }
        return done;
    }
};

SoundOut::SoundOut(audio::Mixer* mixer) : mixer_(mixer) {
    for (auto& bus : owner_) bus.fill(-1);
}

SoundOut::~SoundOut() { stopAll(); }

audio::Mixer::Bus SoundOut::busOf(const std::string& path) {
    std::string folder = path.substr(0, path.find('/'));
    for (auto& ch : folder) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (folder == "bgm") return audio::Mixer::Bus::Bgm;
    if (folder == "voice") return audio::Mixer::Bus::Voice;
    return audio::Mixer::Bus::Se;
}

void SoundOut::update(const ig::SoundState& sound, uint32_t now) {
    if (!mixer_) return;
    if (voices_.size() < sound.channels.size()) voices_.resize(sound.channels.size());
    for (size_t i = 0; i < voices_.size(); ++i) {
        Voice& v = voices_[i];
        const ig::SoundChannel* c = i < sound.channels.size() ? &sound.channels[i] : nullptr;
        // Sounding: an open entry whose buffer Play started and nothing stopped since. A one-shot that
        // reached its end on the clock still counts (SoundChannel::playing stays set): its mixer stream
        // ends by itself at the same frame.
        if (!c || !c->open || !c->created || !c->playing || !c->data) {
            release(i, v, now);
            continue;
        }
        // A play started since the last frame: Play (0x1000b300) stops the buffer, rewinds it and the
        // decoder to 0 and plays again, so the sound starts over. A reused index holds another file.
        if (!v.active || v.play.path != c->path || v.play.playStart != c->playStart) {
            start(i, v, *c, now);
            continue;
        }
        // The buffer's volume (IDirectSoundBuffer::SetVolume, player 0x1000b6c0): at once, as each fade
        // or ramp step sets it.
        if (v.play.attenuation != c->attenuation) {
            v.play.attenuation = c->attenuation;
            if (v.channel >= 0) mixer_->setVolume(v.bus, v.channel, ig::SoundChannel::gainOf(v.play.attenuation));
        }
    }
}

void SoundOut::start(size_t index, Voice& v, const ig::SoundChannel& c, uint32_t now) {
    const audio::Mixer::Bus bus = busOf(c.path);
    if (v.active && v.bus != bus) release(index, v, now);
    auto stream = std::make_shared<Stream>();
    stream->data = c.data;
    int err = 0;
    stream->vorbis = stb_vorbis_open_memory(c.data->data(), static_cast<int>(c.data->size()), &err, nullptr);
    v.active = true;
    v.play = c;
    v.bus = bus;
    if (!stream->vorbis || c.rate == 0) {
        // The core opened this file with the same decoder, so this does not happen: nothing to hear.
        if (v.channel >= 0) mixer_->stop(bus, v.channel);
        return;
    }
    stream->loop = c.loop;
    stream->pass = c.passFrames();
    stream->stop = c.stopFrames();
    if (v.channel < 0) v.channel = claim(bus, index);
    // No pan: the buffer has no DSBCAPS_CTRLPAN (its flags are 0x8088 | 0x100, 0x1000ab48 and 0x1000ac44)
    // and the handle's functions (0x100013e0) have no pan call. The mixer resamples the stream's rate to
    // its own. A play on the channel replaces what was there.
    mixer_->playStream(bus, v.channel, static_cast<int>(c.rate),
                       [stream](float* out, int n) { return stream->pull(out, n); }, ig::SoundChannel::gainOf(c.attenuation));
}

void SoundOut::release(size_t index, Voice& v, uint32_t now) {
    if (!v.active) return;
    if (v.channel >= 0) {
        // A stop while the buffer still plays on the clock silences it now (handle+8, Stop). A one-shot that
        // reached its end already is left to the mixer, which plays the frames it still holds of it.
        if (v.play.playingAt(now)) mixer_->stop(v.bus, v.channel);
        auto& owner = owner_[static_cast<size_t>(v.bus)][static_cast<size_t>(v.channel)];
        if (owner == static_cast<int>(index)) owner = -1;
    }
    v.active = false;
    v.channel = -1;
    v.play.data.reset();  // the file's bytes stay only with a mixer stream still playing them (and the core's entry)
}

int SoundOut::claim(audio::Mixer::Bus bus, size_t index) {
    // The manager index's own channel when it is free (an index below kChannelsPerBus, the usual case: the
    // ids are the lowest free, 0x1000215d..0x100021ac, and the manager keeps at most 0x20 released entries
    // and the few the objects hold), else the highest free one, else (every channel sounding) the index's
    // own taken over.
    auto& owners = owner_[static_cast<size_t>(bus)];
    const int self = static_cast<int>(index);
    auto free = [&](int ch) {
        const int o = owners[static_cast<size_t>(ch)];
        return o < 0 || o == self || !mixer_->isPlaying(bus, ch);
    };
    constexpr int n = audio::Mixer::kChannelsPerBus;
    int ch = -1;
    if (self < n && free(self)) ch = self;
    for (int k = n - 1; ch < 0 && k >= 0; --k) {
        if (free(k)) ch = k;
    }
    if (ch < 0) ch = self % n;
    int& owner = owners[static_cast<size_t>(ch)];
    if (owner >= 0 && owner != self) voices_[static_cast<size_t>(owner)].channel = -1;
    owner = self;
    return ch;
}

void SoundOut::stopAll() {
    if (!mixer_) return;
    for (size_t i = 0; i < voices_.size(); ++i) {
        Voice& v = voices_[i];
        if (v.channel >= 0) mixer_->stop(v.bus, v.channel);
        v.active = false;
        v.channel = -1;
        v.play.data.reset();
    }
    for (auto& bus : owner_) bus.fill(-1);
}

}  // namespace nyan::render::igr

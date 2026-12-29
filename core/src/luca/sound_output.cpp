#include "nyan/luca/sound_output.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <numeric>

#include "nyan/audio/mixer.hpp"

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace nyan::luca {

namespace {

// ----------------------------------------------------------------------------------------------------------------- Ogg

class OggSource final : public SampleSource {
public:
    OggSource(std::shared_ptr<const Bytes> data, ByteSpan ogg, const OggTags& tags, bool loop)
        : data_(std::move(data)), tags_(tags), loop_(loop) {
        int error = 0;
        vorbis_ = stb_vorbis_open_memory(ogg.data(), static_cast<int>(ogg.size()), &error, nullptr);
        if (!vorbis_) return;
        channels_ = std::min(stb_vorbis_get_info(vorbis_).channels, 2);
        end_ = loop ? tags.loopEndSample() : tags.samples;
    }
    ~OggSource() override {
        if (vorbis_) stb_vorbis_close(vorbis_);
    }
    OggSource(const OggSource&) = delete;
    OggSource& operator=(const OggSource&) = delete;

    bool good() const { return vorbis_ != nullptr && end_ > 0; }
    int rate() const override { return tags_.sampleRate; }
    int channels() const override { return channels_; }

    int read(float* out, int frames) override {
        int done = 0;
        while (done < frames && !over_) {
            if (at_ >= end_) {
                if (!goBack()) break;
                continue;
            }
            // Only up to the loop's end, so that the next sample is the one it goes back to.
            const int64_t wanted = std::min<int64_t>(frames - done, end_ - at_);
            const int got = stb_vorbis_get_samples_float_interleaved(vorbis_, channels_, out + done * channels_,
                                                                     static_cast<int>(wanted) * channels_);
            if (got <= 0) {
                // The file has fewer samples than it says.
                if (at_ == from_ || !goBack()) over_ = true;
                continue;
            }
            at_ += got;
            done += got;
        }
        return done > 0 ? done : over_ || !loop_ ? -1 : 0;
    }

private:
    bool goBack() {
        const int64_t start = std::max(0, tags_.loopStart);
        if (!loop_ || start >= end_) {  // the exe would ask its library for nothing for ever
            over_ = true;
            return false;
        }
        const int moved = start == 0 ? (stb_vorbis_seek_start(vorbis_), 1) : stb_vorbis_seek(vorbis_, static_cast<unsigned>(start));
        if (!moved) {
            over_ = true;
            return false;
        }
        at_ = from_ = start;
        return true;
    }

    std::shared_ptr<const Bytes> data_;
    OggTags tags_;
    bool loop_;
    stb_vorbis* vorbis_ = nullptr;
    int channels_ = 2;
    int64_t at_ = 0;    // the next sample
    int64_t from_ = 0;  // where this round began
    int64_t end_ = 0;
    bool over_ = false;
};

// The zeroth modified Bessel function of the first kind, for the window.
double bessel(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 40; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

}  // namespace

std::unique_ptr<SampleSource> openOgg(std::shared_ptr<const Bytes> data, bool loop, int outputRate, OggRules rules) {
    if (!data) return nullptr;
    const ByteSpan ogg = pickOggFile(ByteSpan(*data), outputRate, rules);
    OggTags tags;
    try {
        tags = readOggTags(ogg, rules);
    } catch (const Error&) {
        return nullptr;
    }
    auto source = std::make_unique<OggSource>(std::move(data), ogg, tags, loop);
    if (!source->good()) return nullptr;
    return source;
}

// ----------------------------------------------------------------------------------------------------------- Resampler

namespace {

std::vector<float> filterTable(int up, int down, int phases) {
    constexpr int kTaps = Resampler::kTaps;
    // A sinc that lets through what both rates can hold, under a Kaiser window: 48 input samples long, -90 dB beside it.
    constexpr double kBeta = 9.0;
    constexpr double kPi = 3.14159265358979323846;
    const double pass = std::min(1.0, static_cast<double>(up) / down) * 0.97;
    const double half = kTaps / 2;
    std::vector<float> table(static_cast<size_t>(phases + 1) * kTaps);
    for (int p = 0; p <= phases; ++p) {
        float* row = &table[static_cast<size_t>(p) * kTaps];
        double sum = 0;
        double value[kTaps];
        for (int i = 0; i < kTaps; ++i) {
            const double x = (i - (half - 1)) - static_cast<double>(p) / phases;  // from the output frame, in input frames
            const double sinc = x == 0 ? 1.0 : std::sin(kPi * pass * x) / (kPi * pass * x);
            const double inside = 1.0 - (x / half) * (x / half);
            value[i] = inside <= 0 ? 0.0 : sinc * bessel(kBeta * std::sqrt(inside)) / bessel(kBeta);
            sum += value[i];
        }
        // Every row adds up to one, or a constant sound would tremble.
        for (int i = 0; i < kTaps; ++i) row[i] = static_cast<float>(value[i] / sum);
    }
    return table;
}

// One table for all sounds of the same two rates: it takes milliseconds on a tablet, in the frame that starts a sound.
std::shared_ptr<const std::vector<float>> sharedTable(int up, int down, int phases) {
    static std::mutex lock;
    static std::map<std::pair<int, int>, std::shared_ptr<const std::vector<float>>> tables;
    std::lock_guard hold(lock);
    auto& table = tables[{up, down}];
    if (!table) table = std::make_shared<const std::vector<float>>(filterTable(up, down, phases));
    return table;
}

}  // namespace

Resampler::Resampler(int fromRate, int toRate, int channels) : channels_(channels), through_(fromRate == toRate) {
    if (fromRate <= 0 || toRate <= 0) fail("A sound without a sample rate");
    if (through_) return;
    const int common = std::gcd(fromRate, toRate);
    up_ = toRate / common;
    down_ = fromRate / common;
    phases_ = std::min(up_, kMostPhases);
    // The first output frame is the first input frame: silence for the left half of the filter.
    first_ = -(kTaps / 2 - 1);
    buffer_.assign(static_cast<size_t>(-first_) * static_cast<size_t>(channels_), 0.0f);

    table_ = sharedTable(up_, down_, phases_);
}

void Resampler::push(const float* in, int frames) {
    buffer_.insert(buffer_.end(), in, in + static_cast<ptrdiff_t>(frames) * channels_);
    pushed_ += frames;
}

int Resampler::pull(float* out, int frames) {
    const auto channels = static_cast<size_t>(channels_);
    if (through_) {
        const auto have = static_cast<int64_t>(buffer_.size() / channels);
        const auto n = static_cast<int>(std::min<int64_t>(have, frames));
        std::copy_n(buffer_.begin(), static_cast<size_t>(n) * channels, out);
        buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(n) * channels));
        return n;
    }
    if (finished_) {
        // Silence behind the last frame, so that the filter can go over it.
        const int64_t end = pushed_ + kTaps / 2;
        const int64_t have = first_ + static_cast<int64_t>(buffer_.size() / channels);
        if (have < end) buffer_.resize(buffer_.size() + static_cast<size_t>(end - have) * channels, 0.0f);
    }
    int done = 0;
    const int64_t have = first_ + static_cast<int64_t>(buffer_.size() / channels);
    while (done < frames) {
        const int64_t left = frame_ - (kTaps / 2 - 1);
        if (left + kTaps > have || (finished_ && frame_ >= pushed_)) break;
        const float* in = &buffer_[static_cast<size_t>(left - first_) * channels];
        const double place = static_cast<double>(phase_) * phases_ / up_;
        const int row = static_cast<int>(place);
        const auto between = static_cast<float>(place - row);  // 0 whenever the table has a row for every phase
        const float* a = &(*table_)[static_cast<size_t>(row) * kTaps];
        const float* b = a + kTaps;
        for (size_t c = 0; c < channels; ++c) {
            float sum = 0;
            if (between == 0.0f) {
                for (int i = 0; i < kTaps; ++i) sum += a[i] * in[static_cast<size_t>(i) * channels + c];
            } else {
                for (int i = 0; i < kTaps; ++i) sum += (a[i] + (b[i] - a[i]) * between) * in[static_cast<size_t>(i) * channels + c];
            }
            *out++ = sum;
        }
        ++done;
        phase_ += down_;
        frame_ += phase_ / up_;
        phase_ %= up_;
    }
    const int64_t unused = std::min(frame_ - (kTaps / 2 - 1), have) - first_;
    if (unused > 1024) {
        buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<ptrdiff_t>(static_cast<size_t>(unused) * channels));
        first_ += unused;
    }
    return done;
}

// ---------------------------------------------------------------------------------------------------------- SoundMixer

namespace {

constexpr int kBlock = 1024;         // frames read from a source at once
constexpr double kAheadSeconds = 0.25;  // decoded ahead of the device
constexpr double kFirstSeconds = 0.03;  // decoded by start() itself, so a sound begins in the frame that starts it
constexpr double kGlideSeconds = 0.005;

}  // namespace

struct SoundMixer::Voice {
    Voice(std::unique_ptr<SampleSource> from, int outputRate)
        : source(std::move(from)), resampler(source->rate(), outputRate, source->channels()),
          sourceRate(source->rate()), channels(source->channels()) {}

    // ---- whoever holds `decoding`
    std::mutex decoding;
    std::unique_ptr<SampleSource> source;
    Resampler resampler;
    std::vector<float> in, out;

    // ---- under `lock`: what is ready for the device, in stereo
    std::mutex lock;
    std::vector<float> ready;
    size_t readyAt = 0;     // floats already taken
    bool sourceEnded = false;
    bool levelSet = false;  // nothing is taken before
    bool noPan = false;     // OggRules::early
    bool leaving = false;   // stopped: glides to silence
    float left = 0, right = 0;          // now
    float toLeft = 0, toRight = 0;      // where the level goes
    float stepLeft = 0, stepRight = 0;  // per frame
    int glide = 0;                      // frames left of it

    std::atomic<bool> begun{false};
    std::atomic<bool> over{false};
    std::atomic<int64_t> taken{0};  // frames for the device

    // The engine's thread.
    const int sourceRate;
    const int channels;
    OggTags tags;

    size_t waiting() const { return (ready.size() - readyAt) / 2; }
    void aim(float l, float r, int frames) {
        toLeft = l;
        toRight = r;
        glide = frames;
        if (frames <= 0) {
            left = l;
            right = r;
            return;
        }
        stepLeft = (l - left) / static_cast<float>(frames);
        stepRight = (r - right) / static_cast<float>(frames);
    }
    // Adds this voice to the mix. False when nothing more comes of it.
    bool mix(float* to, size_t frames);
};

bool SoundMixer::Voice::mix(float* to, size_t frames) {
    std::lock_guard guard(lock);
    if (!levelSet) return !leaving;
    const size_t n = std::min(frames, waiting());
    const float* from = ready.data() + readyAt;
    for (size_t i = 0; i < n; ++i) {
        if (glide > 0) {
            left += stepLeft;
            right += stepRight;
            if (--glide == 0) {
                left = toLeft;
                right = toRight;
                if (leaving) return false;
            }
        }
        to[i * 2] += from[i * 2] * left;
        to[i * 2 + 1] += from[i * 2 + 1] * right;
    }
    if (leaving && n == 0) return false;
    readyAt += n * 2;
    if (n > 0) {
        taken += static_cast<int64_t>(n);
        begun = true;
    }
    if (n < frames && sourceEnded) {
        over = true;
        return false;
    }
    return true;
}

void SoundMixer::Shared::mix(float* out, size_t frames) {
    std::fill_n(out, frames * 2, 0.0f);
    ++mixes;
    {
        std::lock_guard guard(lock);
        std::erase_if(voices, [&](const std::shared_ptr<Voice>& v) { return !v->mix(out, frames); });
    }
    wake.notify_one();
}

// Decodes until `frames` frames wait for the device. False if there was nothing to do or the source has nothing yet.
bool SoundMixer::fill(Voice& v, int frames) {
    std::lock_guard decoding(v.decoding);
    bool did = false;
    while (true) {
        {
            std::lock_guard guard(v.lock);
            if (v.sourceEnded || v.leaving || v.waiting() >= static_cast<size_t>(frames)) return did;
        }
        const auto channels = static_cast<size_t>(v.channels);
        v.in.resize(kBlock * channels);
        const int got = v.source->read(v.in.data(), kBlock);
        if (got == 0) return did;
        if (got > 0) v.resampler.push(v.in.data(), got);
        else v.resampler.finish();
        // In stereo: one channel goes to both sides.
        v.out.resize(kBlock * channels);
        std::vector<float> stereo;
        for (int n; (n = v.resampler.pull(v.out.data(), kBlock)) > 0;) {
            const size_t at = stereo.size();
            stereo.resize(at + static_cast<size_t>(n) * 2);
            for (size_t i = 0; i < static_cast<size_t>(n); ++i) {
                stereo[at + i * 2] = v.out[i * channels];
                stereo[at + i * 2 + 1] = v.out[i * channels + channels - 1];
            }
        }
        std::lock_guard guard(v.lock);
        if (v.readyAt > 0) {
            v.ready.erase(v.ready.begin(), v.ready.begin() + static_cast<ptrdiff_t>(v.readyAt));
            v.readyAt = 0;
        }
        v.ready.insert(v.ready.end(), stereo.begin(), stereo.end());
        if (got < 0) v.sourceEnded = true;
        did = true;
    }
}

void SoundMixer::decodeAhead(const std::shared_ptr<Shared>& shared) {
    const int ahead = static_cast<int>(shared->rate * kAheadSeconds);
    std::vector<std::shared_ptr<Voice>> voices;
    while (true) {
        {
            std::unique_lock guard(shared->lock);
            if (shared->quit) return;
            // Woken by every block the device takes and every new sound. The time limit is for sources that had nothing.
            shared->wake.wait_for(guard, std::chrono::milliseconds(shared->voices.empty() ? 1000 : 20));
            if (shared->quit) return;
            voices = shared->voices;
        }
        for (const auto& v : voices) fill(*v, ahead);
        voices.clear();
    }
}

SoundMixer::SoundMixer(int outputRate, Data data) : data_(std::move(data)), shared_(std::make_shared<Shared>(outputRate)) {
    thread_ = std::thread([shared = shared_] { decodeAhead(shared); });
}

SoundMixer::~SoundMixer() {
    detach();
    {
        std::lock_guard guard(shared_->lock);
        shared_->quit = true;
        shared_->voices.clear();
    }
    shared_->wake.notify_one();
    thread_.join();
}

SoundMixer::Voice* SoundMixer::voice(int handle) const {
    const auto it = handles_.find(handle);
    return it == handles_.end() ? nullptr : it->second.get();
}

int SoundMixer::add(std::shared_ptr<Voice> v) {
    fill(*v, static_cast<int>(shared_->rate * kFirstSeconds));
    const int handle = nextHandle_++;
    {
        std::lock_guard guard(shared_->lock);
        shared_->voices.push_back(v);
    }
    shared_->wake.notify_one();
    handles_.emplace(handle, std::move(v));
    return handle;
}

int SoundMixer::start(const SoundFile& file, int id, bool loop) {
    std::shared_ptr<const Bytes> data = data_ ? data_(file, id) : nullptr;
    if (onSound) {
        static constexpr const char* kArchives[] = {"music", "effect", "voice", "system"};
        onSound(std::string(kArchives[static_cast<int>(file.archive)]) + " " + std::to_string(id) + (loop ? " loops" : "") + (data ? "" : ": can't be read"));
    }
    if (!data) return 0;
    OggTags tags;
    try {
        tags = readOggTags(pickOggFile(ByteSpan(*data), shared_->rate, file.ogg), file.ogg);
    } catch (const Error&) {
        return 0;
    }
    auto source = openOgg(std::move(data), loop, shared_->rate, file.ogg);
    if (!source) return 0;
    auto v = std::make_shared<Voice>(std::move(source), shared_->rate);
    v->tags = tags;
    v->noPan = file.ogg.early;
    const int handle = add(std::move(v));
    if (onSound) told_[handle] = {id, 0.0f};
    return handle;
}

int SoundMixer::start(std::unique_ptr<SampleSource> source) {
    if (!source || source->rate() <= 0 || source->channels() < 1 || source->channels() > 2) return 0;
    return add(std::make_shared<Voice>(std::move(source), shared_->rate));
}

bool SoundMixer::running(int handle) {
    const Voice* v = voice(handle);
    return v && v->begun;
}

bool SoundMixer::ended(int handle) {
    const Voice* v = voice(handle);
    return !v || v->over;
}

OggTags SoundMixer::tags(int handle) {
    const Voice* v = voice(handle);
    return v ? v->tags : OggTags{};
}

void SoundMixer::setLevel(int handle, float gain, float pan) {
    Voice* v = voice(handle);
    if (!v) return;
    if (onSound) told_[handle].second = std::max(told_[handle].second, gain);
    DirectSoundLevel level = directSoundLevel(gain, pan);
    if (v->noPan) level.left = level.right = std::clamp(gain, 0.0f, 1.0f);
    std::lock_guard guard(v->lock);
    v->aim(level.left, level.right, v->begun ? static_cast<int>(shared_->rate * kGlideSeconds) : 0);
    v->levelSet = true;
}

void SoundMixer::setPlainLevel(int handle, float gain) {
    Voice* v = voice(handle);
    if (!v) return;
    gain = std::clamp(gain, 0.0f, 1.0f);
    std::lock_guard guard(v->lock);
    v->aim(gain, gain, v->begun ? static_cast<int>(shared_->rate * kGlideSeconds) : 0);
    v->levelSet = true;
}

double SoundMixer::playedMilliseconds(int handle) {
    const Voice* v = voice(handle);
    return v ? static_cast<double>(v->taken) * 1000.0 / shared_->rate : 0.0;
}

void SoundMixer::stop(int handle) {
    const auto it = handles_.find(handle);
    if (it == handles_.end()) return;
    if (onSound) onSound("  end of " + std::to_string(told_[handle].first) + ", at most " + std::to_string(told_[handle].second));
    {
        std::lock_guard guard(it->second->lock);
        it->second->leaving = true;
        it->second->aim(0, 0, static_cast<int>(shared_->rate * kGlideSeconds));
    }
    // Without a device it would stay for ever.
    if (!it->second->begun) {
        std::lock_guard guard(shared_->lock);
        std::erase(shared_->voices, it->second);
    }
    handles_.erase(it);
}

void SoundMixer::mix(float* out, size_t frames) { shared_->mix(out, frames); }

void SoundMixer::prepare(size_t frames) {
    std::vector<std::shared_ptr<Voice>> voices;
    {
        std::lock_guard guard(shared_->lock);
        voices = shared_->voices;
    }
    for (const auto& v : voices) fill(*v, static_cast<int>(frames));
}

void SoundMixer::attach(audio::Mixer& mixer) {
    detach();
    if (mixer.outputRate() != shared_->rate) fail("The sound's rate is not the device's");
    attached_ = &mixer;
    // Small blocks: a new sound and a new level are heard within 5 ms of the device's own delay.
    const int block = std::max(1, shared_->rate / 200);
    mixer.playStream(audio::Mixer::Bus::Bgm, 0, shared_->rate, [shared = shared_, block](float* out, int frames) {
        const int n = std::min(frames, block);
        shared->mix(out, static_cast<size_t>(n));
        return n;
    });
}

void SoundMixer::detach() {
    if (attached_) attached_->stop(audio::Mixer::Bus::Bgm, 0);
    attached_ = nullptr;
}

void SoundMixer::passSilently(double milliseconds) {
    const uint64_t mixes = shared_->mixes;
    const bool alone = mixes == seenMixes_;
    silentFrames_ += milliseconds * shared_->rate / 1000.0;
    const auto frames = static_cast<size_t>(silentFrames_);
    silentFrames_ -= static_cast<double>(frames);
    if (alone) {
        prepare(frames);
        silent_.resize(frames * 2);
        shared_->mix(silent_.data(), frames);
    }
    seenMixes_ = shared_->mixes;
}

}  // namespace nyan::luca

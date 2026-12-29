#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::audio {
class Mixer;
}

namespace nyan::luca {

// Something that sounds: samples in order, at a rate of its own. Read by the decoding thread, never by two at once.
class SampleSource {
public:
    virtual ~SampleSource() = default;
    virtual int rate() const = 0;
    virtual int channels() const = 0;  // 1 or 2
    // Up to `frames` frames, interleaved. 0 = there are none yet, below 0 = the end.
    virtual int read(float* out, int frames) = 0;
};

// An Ogg Vorbis file. A looping one plays to OggTags::loopEndSample(), goes on at loopStart and never ends; the seam is
// exact to the sample (Kanon.exe 0x14028dbe0, CARTAGRA.exe 0x1402f1fb0). nullptr if the data is no such file. Of a set of
// files with several rates (pickOggFile) it is the one the exe would take with a device of `outputRate`.
std::unique_ptr<SampleSource> openOgg(std::shared_ptr<const Bytes> data, bool loop, int outputRate, OggRules rules = {});

// From one rate to another: a windowed sinc, so nothing is heard of it (Windows does it for the exe with a resampler of its
// own). With equal rates the samples pass through unchanged. The first sample comes out at once: no delay.
class Resampler {
public:
    static constexpr int kTaps = 48;

    Resampler(int fromRate, int toRate, int channels);
    // Interleaved input, as much as it likes.
    void push(const float* in, int frames);
    // Makes up to `frames` output frames of what there is; fewer mean that it wants more input.
    int pull(float* out, int frames);
    // After the last input: what is left comes out, then nothing.
    void finish() { finished_ = true; }

private:
    static constexpr int kMostPhases = 512;

    int channels_;
    int up_ = 1, down_ = 1;  // toRate / fromRate, reduced
    int phases_ = 1;         // rows of the table between two input frames
    bool through_;
    std::shared_ptr<const std::vector<float>> table_;  // phases_ + 1 rows of kTaps
    std::vector<float> buffer_;  // the input still needed, interleaved, from frame first_ on
    int64_t first_ = 0;          // below 0 at the start: the silence before the sound
    int64_t pushed_ = 0;         // frames of input so far
    int64_t frame_ = 0;          // the next output frame lies at input frame frame_ + phase_ / up_
    int phase_ = 0;
    bool finished_ = false;
};

// The program's sound: every sound that plays, mixed at one rate in stereo, each with a level of its own. The engine
// starts and stops sounds and sets levels from its thread; the audio device's thread takes the result with mix(); a thread
// in between decodes ahead.
//
// What the exe leaves to Windows is done here as far as it can be heard: the mix, the change of rates, and that a level
// that changes doesn't click (it glides over 5 ms).
class SoundMixer final : public SoundOutput {
public:
    // A file's data; nullptr = it can't be had. Called by start(), on the engine's thread.
    using Data = std::function<std::shared_ptr<const Bytes>(const SoundFile& file, int id)>;

    explicit SoundMixer(int outputRate, Data data = {});
    ~SoundMixer() override;
    SoundMixer(const SoundMixer&) = delete;
    SoundMixer& operator=(const SoundMixer&) = delete;

    void setData(Data data) { data_ = std::move(data); }
    int outputRate() const { return shared_->rate; }
    // For development: told of every sound that starts (archive, id) and stops (with the loudest level it had).
    std::function<void(const std::string&)> onSound;

    // ---- SoundOutput. A sound begins with its first setLevel(): nothing of it is lost before.
    int start(const SoundFile& file, int id, bool loop) override;
    bool running(int handle) override;
    bool ended(int handle) override;
    OggTags tags(int handle) override;
    void setLevel(int handle, float gain, float pan) override;
    void stop(int handle) override;

    // ---- a movie's sound
    // Plays what the source gives. While the source has nothing yet, time stands still for it.
    int start(std::unique_ptr<SampleSource> source);
    // The level as it is, for both sides, not in the steps of DirectSoundLevel: the exe plays movies through WASAPI
    // (Kanon.exe 0x140295800).
    void setPlainLevel(int handle, float gain);
    // Milliseconds of the sound that have been handed to the device.
    double playedMilliseconds(int handle);

    // ---- the device's side, on any thread
    // Interleaved stereo floats, overwritten.
    void mix(float* out, size_t frames);
    // Plays through the project's mixer, on the first channel of its music bus, for as long as both live. The mixer's rate
    // must be this one's.
    void attach(audio::Mixer& mixer);
    void detach();
    // Decodes until the next mix() of this many frames has everything it can have. For callers that are faster than the
    // decoding thread, on the engine's thread.
    void prepare(size_t frames);
    // For runs without a device: lets the time pass that a frame takes, if nobody has called mix() since the last call.
    void passSilently(double milliseconds);

private:
    struct Voice;
    // What the device's callback and the decoding thread use; it outlives the SoundMixer if the callback is late.
    struct Shared {
        const int rate;
        std::mutex lock;
        std::vector<std::shared_ptr<Voice>> voices;
        std::condition_variable wake;
        bool quit = false;
        std::atomic<uint64_t> mixes{0};
        explicit Shared(int outputRate) : rate(outputRate) {}
        void mix(float* out, size_t frames);
    };

    Voice* voice(int handle) const;
    int add(std::shared_ptr<Voice> voice);
    static void decodeAhead(const std::shared_ptr<Shared>& shared);
    static bool fill(Voice& voice, int frames);

    Data data_;
    std::unordered_map<int, std::pair<int, float>> told_;  // for onSound: id and loudest level by handle
    std::shared_ptr<Shared> shared_;
    std::unordered_map<int, std::shared_ptr<Voice>> handles_;  // the engine's thread only
    int nextHandle_ = 1;
    std::thread thread_;
    audio::Mixer* attached_ = nullptr;
    uint64_t seenMixes_ = 0;
    double silentFrames_ = 0;
    std::vector<float> silent_;
};

}  // namespace nyan::luca

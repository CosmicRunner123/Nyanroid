#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/audio/mixer.hpp"
#include "nyan/ig/state_sound.hpp"

namespace nyan::render::igr {

// Sound.dll's streams (ig::SoundState::channels) heard through the shared mixer, as its DirectSound buffers
// sound (plugin/Sound.dll, the same file in all four games; private notes innocentgrey-trace/op_22.md and the
// comments in core/src/ig/ops_sound.cpp): each play from the start of the stream, looping or once, a one-shot
// ending where the notification thread stops the buffer, at the buffer's volume. The session calls update()
// after each UpdateFrame; every change Script.dll makes to a stream happens inside UpdateFrame (the exports
// only latch input), so the mixer follows the state frame by frame. The user's bus volumes stay the mixer's.
class SoundOut {
public:
    // `mixer` may be null (no sound): then nothing is done.
    explicit SoundOut(audio::Mixer* mixer);
    ~SoundOut();  // stops what it started
    SoundOut(const SoundOut&) = delete;
    SoundOut& operator=(const SoundOut&) = delete;

    // Brings the mixer into line with `sound` as UpdateFrame left it at `now` (timeGetTime, before the
    // pacer's wait): a stream that started plays from its beginning, one stopped stops, a new volume is set.
    void update(const ig::SoundState& sound, uint32_t now);
    // Stops every stream this started (the session ends).
    void stopAll();

    // The mixer bus of a Sound.dll path, by its folder: "bgm/", "se/", "voice/" (the path builders' strings,
    // compared without case); anything else goes on the SE bus.
    static audio::Mixer::Bus busOf(const std::string& path);
    // A buffer's gain for SetVolume's attenuation: ig::SoundChannel::gainOf (dsound.dll's 0.1 dB table).

private:
    struct Stream;
    // What the mixer plays for one manager index.
    struct Voice {
        bool active = false;           // a play of this index went to the mixer and has not been let go
        ig::SoundChannel play;         // the stream as it was when the play started (and its volume since)
        audio::Mixer::Bus bus = audio::Mixer::Bus::Se;
        int channel = -1;              // the mixer channel it holds; -1: none (taken over or never had one)
    };

    void start(size_t index, Voice& v, const ig::SoundChannel& c, uint32_t now);
    void release(size_t index, Voice& v, uint32_t now);
    int claim(audio::Mixer::Bus bus, size_t index);

    audio::Mixer* mixer_;
    std::vector<Voice> voices_;  // by manager index
    // Which index holds each mixer channel of the BGM, SE and voice buses (-1: none).
    std::array<std::array<int, audio::Mixer::kChannelsPerBus>, 3> owner_;
};

}  // namespace nyan::render::igr

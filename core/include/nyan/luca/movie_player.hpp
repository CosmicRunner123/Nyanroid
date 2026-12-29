#pragma once

#include <cstdint>
#include <memory>
#include <set>
#include <string_view>

#include "nyan/common/file_source.hpp"
#include "nyan/luca/bgmovie.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/moving_pictures.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca {

class SampleSource;
class SoundMixer;

// Decodes the packets of the pictures that move (BGMOVIE.PAK), for MovingPictures. nullptr if the program was built without
// FFmpeg or it can't be done. `threads`: 0 = as many as the machine has, up to four.
std::unique_ptr<VideoDecoder> makeVideoDecoder(VideoCodec codec, int width, int height, int threads = 0);

// How the exes differ in playing movies.
struct MovieRules {
    // What a movie without a frame rate plays at.
    MovieRateRule rate = MovieRateRule::Thirty;
    // LITBUS_WIN32.exe 0x503d20, 0x50e660: pictures go by the time since the sound began alone, none is left out, and the movie ends with
    // its sound.
    bool early = false;
};
MovieRules movieRulesFor(LucaGame game);

// What a WebM file says about itself.
struct MovieInfo {
    int width = 0, height = 0;
    double statedRate = 0;       // the track's FrameRate, 0 = none
    uint64_t frameDuration = 0;  // its DefaultDuration in nanoseconds, 0 = none
    bool vp9 = false;
    int soundRate = 0, soundChannels = 0;  // 0 = no Vorbis track
    double seconds = 0;                    // as the file says
    // Pictures that begin a scene: numbers, the first picture is 1.
    std::set<int> keyFrames;
};

// Adds the numbers of a tag SCENE, KEY, KEYFRAME or KEYFRAMES: digits and commas, everything else is passed over; a 0 at
// the end doesn't count. Kanon.exe 0x1402aafe0, which looks at the first such tag only.
void readKeyFrames(std::string_view text, std::set<int>& numbers);

// A decoded picture. The planes are valid until the next one is taken.
using MoviePlanes = EngineHost::MoviePlanes;

// A WebM file being decoded: pictures (VP8, VP9) by a thread of its own, ahead of their time, and the sound (Vorbis) by
// whoever plays it. Everything else a file holds is skipped, as the exe skips it.
//
// The exe keeps 30 pictures ahead; here it is fewer (kAhead), because a picture of 1920x1080 takes 3 MB and a tablet has
// less to give. It only matters for how long a disk or a decoder may be late.
class WebmStream {
public:
    // nullptr if it is no WebM file with a VP8 or VP9 track, or the program was built without FFmpeg.
    static std::unique_ptr<WebmStream> open(std::shared_ptr<const RandomAccessFile> file);
    ~WebmStream();
    WebmStream(const WebmStream&) = delete;
    WebmStream& operator=(const WebmStream&) = delete;

    const MovieInfo& info() const { return info_; }

    // Kanon.exe's ring for a film has 60 (0x1402d1eb1, made in 0x1402a79c0): 59 ahead. Fewer here, for the memory.
    static constexpr int kAhead = 10;

    enum class Next { Picture, NotYet, End };
    // The next picture in the order they are shown. A picture that could not be decoded has no planes, but it counts.
    // `wait`: blocks until there is one or the end has come.
    Next takePicture(MoviePlanes& planes, bool wait = false);
    // Drops the next picture (the exe does that when the sound is ahead).
    Next dropPicture(bool wait = false);
    // True once enough pictures wait that the movie can start: as many as are decoded ahead, or all there are.
    bool ready() const;
    // The sound, for SoundMixer::start(): once. nullptr = there is none. It may outlive the stream; then it has ended.
    std::unique_ptr<SampleSource> sound();

private:
    struct Decoder;
    explicit WebmStream(std::shared_ptr<Decoder> decoder);
    std::shared_ptr<Decoder> decoder_;
    MovieInfo info_;
};

// The player of the task that shows a movie (Kanon.exe: the object at cMovie +0xdf8; opening 0x1402a8400, CARTAGRA.exe
// 0x14030ce60): when the next picture is taken, when it is due and when the movie is over.
//
// There are two pictures in turn: while one is shown the next one goes into the other. The task calls advance() once per
// frame; if it took a picture, its planes go into picture number newest() (EngineHost::updateMoviePicture). It draws
// picture number shown(), once started() is true, and calls waitUntilDue() right before the frame goes to the display
// (Task::beforePresent). So a picture is seen one round after it was due, and the last picture of a file never is: that
// is how the exe does it.
//
// The sound isn't the clock. It starts first, and the pictures' clock with the first picture; only when they are more than
// 200 ms late the pictures up to the sound's place are left out and the clock is set to it.
class MoviePlayer {
public:
    // `sound` may be nullptr: then the movie is silent, and its pictures don't wait for a sound to start.
    MoviePlayer(FrameClock& clock, SoundMixer* sound, const MovieRules& rules);
    ~MoviePlayer();
    MoviePlayer(const MoviePlayer&) = delete;
    MoviePlayer& operator=(const MoviePlayer&) = delete;

    // False if it can't be played. Kanon.exe 0x1402a8400, CARTAGRA.exe 0x14030ce60 (from the opened file on).
    bool open(std::shared_ptr<const RandomAccessFile> file);
    bool isOpen() const { return stream_ != nullptr; }
    void close();  // Kanon.exe 0x1402abfe0

    int width() const { return info_.width; }
    int height() const { return info_.height; }
    double rate() const { return rate_; }  // pictures per second, a whole number
    bool hasSound() const { return hasSound_; }

    // Of the sound, 0..1 (movieGain() in sound_player.hpp). Kanon.exe 0x1402abf80.
    void setGain(float gain);

    // One step: takes the next picture if the last one has been shown. False: the movie is over. Until the first picture
    // has been taken (taken() < 1) the exe's task doesn't give the frame away: it waits a millisecond and comes again.
    // Kanon.exe 0x1402a9cd0, CARTAGRA.exe 0x14030e7b0.
    bool advance(bool minimised = false);
    // The planes of the picture the last advance() has taken; nullptr if it took none. Once.
    const MoviePlanes* takeNew();
    // Those of the last picture that was taken, as long as the stream keeps them; nullptr without one.
    const MoviePlanes* planes() const { return planes_.y ? &planes_ : nullptr; }
    int newest() const { return newest_; }  // 0 or 1 (+0x980)
    int shown() const { return shown_; }    // 0 or 1 (+0x984)
    bool started() const { return started_; }  // a picture has been shown (+0x409)
    int taken() const { return taken_; }       // pictures so far (+0x3c8)

    // Whether the newest picture may be shown now. When it says yes the picture is the shown one from then on.
    // Kanon.exe 0x1402aa7b0, CARTAGRA.exe 0x14030f2b0.
    bool due();
    // Asks until it is, a millisecond at a time (the task's slot 28, Kanon.exe 0x1402d4310). The movie has a picture by
    // then; with none it comes back at once, where the exe would wait for ever.
    void waitUntilDue();

    // The movie is over with the next advance() that would take a picture: the player has skipped it (Kanon.exe +0x70 = -1).
    void stop() { stopped_ = true; }

private:
    double catchUp(double due);

    FrameClock& clock_;
    SoundMixer* sound_;
    MovieRules rules_;
    std::unique_ptr<WebmStream> stream_;
    MovieInfo info_;
    double rate_ = 30.0;
    bool hasSound_ = false;
    bool stopped_ = false;
    int voice_ = 0;
    bool voiceStarted_ = false;  // +0x930
    float gain_ = 1.0f;
    float sentGain_ = -1.0f;
    Timer play_;                 // +0x3d0
    double frameStart_ = 0.0;    // +0x3f8: the clock at the start of the display frame in which the picture was taken
    bool noteFrameStart_ = false;  // +0xa18 = 1
    int taken_ = 0;
    int newest_ = 0;
    int shown_ = 0;
    bool started_ = false;
    MoviePlanes planes_;
    bool isNew_ = false;
};

}  // namespace nyan::luca

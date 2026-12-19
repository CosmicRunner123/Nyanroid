#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "ig/renderer.hpp"
#include "nyan/audio/mixer.hpp"
#include "nyan/ig/game_files.hpp"

namespace nyan::ig {
class Game;
}

namespace nyan::render::igr {

// Movie.dll's layer (plugin/Movie.dll, the same file in all four games; private notes innocentgrey-trace/movie.md)
// for the movie the game plays (op b2's state 0x1a, or Hiver's movie view: ig::MiscState::liveMovie): the .mpg read
// from the archive as OpenStream(path, 1) gives it, decoded as its DirectShow graph decodes it: each picture into the
// layer's texture at its time on the graph's schedule and in quartz's MPEG Video Decoder's colours, the sound on the
// mixer's Movie bus at 0 dB, the end told to the game when IsComplete would first return 1, everything cut by Stop.
//
// The graph's clock is the game's (ig::FrameClock): every run shows the same picture at the same frame, and the
// sound, started with Play, keeps step with it while the game keeps real time. The session calls beforeFrame()
// before each UpdateFrame (the draw at its start shows the texture as it is then; IsComplete is read in its logic)
// and afterFrame() after it (SetImage, Play and Stop are called in its logic).
class MovieOut {
public:
    // `files`: where the movie is read (OpenStream mode 1); `mixer` may be null (no sound).
    MovieOut(const ig::GameFiles& files, audio::Mixer* mixer);
    ~MovieOut();  // stops the sound and the decoder
    MovieOut(const MovieOut&) = delete;
    MovieOut& operator=(const MovieOut&) = delete;

    void setLog(std::function<void(const std::string&)> log) { log_ = std::move(log); }

    // At the frame's time (game.now()), before UpdateFrame: the picture the frame's draw shows, GetPosition, and
    // IsComplete for its logic (MiscState::movieFinished).
    void beforeFrame(ig::Game& game);
    // After UpdateFrame: what its logic did to the movie layer (CreateLayer and LoadImageLayer: SetImage; Play;
    // Stop; DestroyLayer).
    void afterFrame(ig::Game& game);
    // The front end fell `ms` behind real time and the game's clock skipped it (the session's pacer starts its
    // schedule again): a playing movie's graph clock, which is real time on the PC, moves on by that much so that
    // the pictures stay with the sound.
    void skip(double ms);
    // Stops the sound and lets the movie go (the session ends).
    void stop();

    // The movie layer's texture as the last frame's draw found it (Renderer::setMovie): a frame is rendered after its
    // logic, so what its logic does to the layer shows from the next frame on.
    const MovieTexture& texture() const { return texture_; }
    // Whether a movie's graph is running (Play, no Stop yet).
    bool running() const { return running_; }

private:
    struct Video;
    struct Audio;

    void open(const std::string& path);  // SetImage
    void close();                        // DestroyLayer: Stop, the graph torn down
    void play(ig::Game& game);           // Play (and the SetPosition(0) after it)
    void halt();                         // Stop
    void dropTexture();                  // the layer's texture freed (no graph)
    // Due time (seconds of stream time) of picture k on the renderer's schedule.
    double due(int64_t k) const;
    void say(const std::string& m);

    const ig::GameFiles& files_;
    audio::Mixer* mixer_;
    std::function<void(const std::string&)> log_;
    MovieTexture texture_;
    std::unique_ptr<Video> video_;  // the picture decoder (null: no graph)
    std::string path_;
    bool loaded_ = false;    // the core's movie layer exists and its SetImage was handled
    bool running_ = false;   // Play, no Stop yet
    bool stopped_ = false;   // Stop was called on this graph
    bool finished_ = false;  // IsComplete has turned 1 (movieFinished sent)
    double start_ = 0;       // the game time (ms) of stream time 0, Play's frame (moved back by skip())
    int64_t shown_ = -1;     // the picture in the texture (-1: none since the FillRect)
    double origin_ = 0;      // stream time 0 as a time stamp of the file (seconds)
    double videoStart_ = 0;  // the first picture's time stamp - origin_ (seconds)
    double soundStart_ = -1; // the sound's first time stamp - origin_ (seconds); -1: the file has no sound
    uint32_t duration_ = 0;  // the graph's duration in whole seconds, what "GetDuration" returns (0: no graph)
    std::shared_ptr<Audio> audio_;  // the sound's decoder, decoding ahead from SetImage (null: none)
    bool sound_ = false;     // the movie's sound is on the mixer
    bool texturePending_ = false;  // the layer was destroyed: its texture goes at the next frame (close())
};

}  // namespace nyan::render::igr

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "nyan/luca/bgmovie.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/webm_packets.hpp"

namespace nyan::luca {

// Turns the packets of one movie into pictures. The program around the engine has one (FFmpeg).
class VideoDecoder {
public:
    virtual ~VideoDecoder() = default;
    // One packet in, its picture out; nullptr if the packet shows none. The planes stay valid until the next call. Throws
    // nyan::Error for a packet it can't read. Never called from two threads at once, but not always from the same one.
    virtual const EngineHost::MoviePlanes* decode(ByteSpan packet) = 0;
    // The next packet is the movie's first one again.
    virtual void restart() = 0;
};
// Makes one for a movie of this size; it may be called from any thread.
using VideoDecoderMaker = std::function<std::unique_ptr<VideoDecoder>(VideoCodec codec, int width, int height)>;

// The K-exe's rule or the others' for a movie without a FrameRate: LUNARiA.exe 0x1402984f0, CARTAGRA.exe 0x14030de70 and
// AIR.exe 0x1402a9670 go by the DefaultDuration, Kanon.exe 0x1402a93d0 does not.
MovieRateRule movieRateRuleFor(LucaGame game);

// What a texture keeps of the movie it shows (cTexture +0xf4, +0x110). Its address is how a slot knows it.
struct MovieUser {
    int slot = -1;
    uint32_t target = 0;  // the render's number: a slot may get another movie while an ended one is still shown
    bool inUse = true;    // something shows it; else the movie stands still
};

// The pictures that move: BGMOVIE.PAK (images.md chapter 4). The exes play at most two at a time, each into a render of
// its own that images then show like any other picture (Kanon.exe 0x14005c6c0 to 0x14005e790, slots at 0x140ef1a20;
// LUNARiA.exe 0x14005a940.., CARTAGRA.exe 0x1400acfa0.., AIR.exe 0x14005cef0..: the same).
//
// A file may hold a smaller movie as well (all those of LOOPERS do), which plays with Options::lowResolutionMovies.
class MovingPictures {
public:
    static constexpr int kSlots = 2;

    struct Movie {
        int picture = 0;  // its id
        BgMovie header;
        std::shared_ptr<const RandomAccessFile> file;
    };

    // `newNumber` gives the numbers for pictures and targets. threads: decode ahead on a thread per movie; without it the
    // pictures are decoded when they are due, with the same result.
    MovingPictures(Services& services, std::function<uint32_t()> newNumber, VideoDecoderMaker decoders, bool threads = true);
    ~MovingPictures();
    MovingPictures(const MovingPictures&) = delete;
    MovingPictures& operator=(const MovingPictures&) = delete;

    // Shows a movie: joins one that plays already (looping ones, or `copy`), or starts it, which waits for the first
    // picture. False if both slots are taken: try again in the next frame. Kanon.exe 0x14005c6c0, 0x14005cfc0.
    bool open(MovieUser& user, const Movie& movie, bool copy = false);
    // The render the movie is drawn into. It stays where it is as long as the user has a slot.
    const RenderTarget* target(const MovieUser& user) const;
    // How much of the render the movie fills, less than all with a small one: Texture::scaleX, scaleY of whoever shows it.
    // May change with a step().
    std::array<float, 2> scale(const MovieUser& user) const;
    // Goes on to the next picture if that is due. False: the movie has ended and does not keep its last picture; the user
    // has no slot any more. That comes once the slot is given up (endFrame), so an ended movie still shows its last
    // picture for two frames, or for as long as a looping one plays in the other slot. Not while a pass is open.
    // Kanon.exe 0x1402a0100, 0x14005d530. (A slot that has got another movie meanwhile ends for its old user here; the exe
    // would show the new movie in its place.)
    bool step(MovieUser& user);
    // It does not go round, and has not ended yet. In Kanon.exe 0x1402a0220.
    bool playsOnce(const MovieUser& user) const;
    // The user no longer shows it. Kanon.exe 0x14005e450.
    void close(MovieUser& user);

    // Once a frame, after everything has been drawn (Kanon.exe 0x14005e790): movies nobody looks at stand still, slots
    // nobody uses are given up. The latter waits while a looping movie plays, while a saved state is being put back
    // (MotionFrame::restoring, unless ::rushing) and while one of these holds:
    struct Upkeep {
        // A started task that is ready to run has the flag u8 +0xdc6 (CARTAGRA.exe +0xd36). Kanon.exe asks for it, but no
        // code that sets it was found.
        bool taskHolds = false;
        // cScreen is started and ready, and its slot 41 (onOpen) is wanted and running, at step 2 or later (Kanon.exe
        // +0xd34 == 2, +0xd98, +0xd9c == 1, +0xdd8 >= 2).
        bool screenOpening = false;
    };
    void endFrame(const Upkeep& upkeep);

    // The app goes to the background: the movies stand still, and go on where they were with their next step.
    void pause();
    // The user's movie stands still until its next step. Kanon.exe 0x1402aa740.
    void pause(const MovieUser& user);
    // The device's pictures are lost: makes the movies' again and draws what each showed last.
    void restore();

    // For tests and logs.
    int state(int slot) const;  // Kanon.exe's numbers: 0 free, 1 started, 2 plays, -1 ended, -2 unused, -3, -4 being given up
    int64_t shownPictures(int slot) const;
    void waitForPictures() const;  // until the threads have decoded the next one of every movie

private:
    class Reader;
    struct Slot;

    bool start(Slot& slot, MovieUser& user, const Movie& movie);
    bool stepSlot(Slot& slot, MovieUser& user);
    bool advance(Slot& slot);
    bool due(Slot& slot) const;
    void draw(Slot& slot);
    void detach(Slot& slot, MovieUser* user);
    void stop(Slot& slot);
    void free(Slot& slot);
    int wantedSize() const;
    static std::array<int, 2> smallSize(const BgMovie& header);
    static bool playsSmall(const Slot& slot);
    void beginMovie(Slot& slot);
    void newFrames(Slot& slot);
    void otherSize(Slot& slot);
    void createPictures(Slot& slot);
    void destroyPictures(Slot& slot);
    void clearTarget(Slot& slot);
    void upload(Slot& slot, int which);
    void drawShown(Slot& slot);
    double now() const;

    Services& services_;
    std::function<uint32_t()> newNumber_;
    VideoDecoderMaker decoders_;
    bool threads_;
    std::array<std::unique_ptr<Slot>, kSlots> slots_;
};

}  // namespace nyan::luca

#include "nyan/luca/moving_pictures.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <list>
#include <mutex>
#include <optional>
#include <thread>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/frame_clock.hpp"

namespace nyan::luca {

namespace {

// A decoded picture of our own: the planes one after another, without padding.
struct Planes {
    int width = 0, height = 0;
    Bytes data;

    int chromaWidth() const { return (width + 1) / 2; }
    int chromaHeight() const { return (height + 1) / 2; }

    void copy(const EngineHost::MoviePlanes& from) {
        width = from.width;
        height = from.height;
        const size_t cw = size_t(chromaWidth()), ch = size_t(chromaHeight());
        data.resize(size_t(width) * size_t(height) + 2 * cw * ch);
        uint8_t* out = data.data();
        const auto plane = [&out](const uint8_t* src, int pitch, size_t w, size_t h) {
            for (size_t y = 0; y < h; ++y, out += w) std::memcpy(out, src + ptrdiff_t(y) * pitch, w);
        };
        plane(from.y, from.yPitch, size_t(width), size_t(height));
        plane(from.u, from.uPitch, cw, ch);
        plane(from.v, from.vPitch, cw, ch);
    }
    EngineHost::MoviePlanes view() const {
        const size_t cw = size_t(chromaWidth()), ch = size_t(chromaHeight());
        const uint8_t* y = data.data();
        const uint8_t* u = y + size_t(width) * size_t(height);
        return {width, height, y, u, u + cw * ch, width, int(cw), int(cw)};
    }
};

constexpr double kWhole = 1000.0;
constexpr uint32_t kWhite = 0xffffffff;

}  // namespace

MovieRateRule movieRateRuleFor(LucaGame game) {
    // Kanon.exe and HarmoniaFHD.exe (0x1402984bb) take 30, the others that can be read don't (planetarian_SnowGlobe.exe 0x1402b273d,
    // KOUSAI_TOSHI.exe 0x1402e60fd as LUNARiA.exe). SummerPocketsRB.exe holds the constant the
    // others need for their rule and Kanon.exe does not have (not checked in SummerPocketsRB.exe); LOOPERS.exe is taken to
    // be as LUNARiA.exe, its nearest neighbour (not checked in LOOPERS.exe; its movies play at 30 by either rule).
    return game == LucaGame::Kanon || game == LucaGame::Harmonia ? MovieRateRule::Thirty : MovieRateRule::FrameDuration;
}

// ---- Reader: packets to pictures ------------------------------------------------------------------------------------

// The part of the exe's player that comes before the clock: demultiplexer, decoder and a short queue of pictures. A
// looping movie begins again without a gap.
class MovingPictures::Reader {
public:
    enum class Result { Picture, NotYet, End };

    Reader(const Movie& movie, bool small, const VideoDecoderMaker& maker, bool threaded, MovieRateRule rule, EngineHost* host)
        : packets_(movie.file, small ? movie.header.smallOffset : movie.header.movieOffset,
                   small ? movie.header.smallSize : movie.header.movieSize),
          maker_(maker), loop_(movie.header.loop), threaded_(threaded), host_(host),
          rate_(bgMovieFrameRate(packets_.frameRate(), packets_.defaultDuration(), rule)) {
        if (threaded_) thread_ = std::thread([this] { work(); });
    }
    ~Reader() {
        {
            std::lock_guard hold(lock_);
            stop_ = true;
        }
        wake_.notify_all();
        if (thread_.joinable()) thread_.join();
    }
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;

    int width() const { return packets_.width(); }
    int height() const { return packets_.height(); }
    double rate() const { return rate_; }

    // True if another picture is ready: the exe looks at its queue (Kanon.exe +0x560, +0x568).
    bool waiting() {
        if (!threaded_) return false;
        std::lock_guard hold(lock_);
        return !queue_.empty();
    }
    void wait() {
        if (!threaded_) return;
        std::unique_lock hold(lock_);
        ready_.wait(hold, [this] { return !queue_.empty() || ended_; });
    }

    // The next picture. `wait`: stands still until there is one.
    Result take(std::shared_ptr<const Planes>& into, bool wait) {
        if (!threaded_) {
            into = make();
            return into ? Result::Picture : Result::End;
        }
        Result result = Result::Picture;
        std::string error;
        {
            std::unique_lock hold(lock_);
            if (wait) ready_.wait(hold, [this] { return !queue_.empty() || ended_; });
            error.swap(error_);
            if (!queue_.empty()) {
                into = std::move(queue_.front());
                queue_.pop_front();
            } else {
                result = ended_ ? Result::End : Result::NotYet;
            }
        }
        wake_.notify_all();
        if (!error.empty() && host_) host_->log(error);
        return result;
    }

private:
    // Kanon.exe has a ring of 10 in each of its two players (0x140015984 and 0x140015996, made in 0x1402a79c0), so that 9 are
    // decoded ahead (0x1402aca50 waits with the 10th). Fewer here: 3 MB each at 1920 x 1080.
    static constexpr size_t kAhead = 3;

    // Decodes up to the next picture; nullptr at the end. A packet that can't be decoded is passed over, as the exe does.
    std::shared_ptr<const Planes> make() {
        if (!decoder_) {
            if (!maker_) return nullptr;
            decoder_ = maker_(packets_.codec(), packets_.width(), packets_.height());
            if (!decoder_) return nullptr;
        }
        for (;;) {
            if (!packets_.next(packet_)) {
                if (!loop_ || rewound_) return nullptr;  // one without pictures does not go round for ever
                packets_.rewind();
                decoder_->restart();
                rewound_ = true;
                continue;
            }
            try {
                if (const EngineHost::MoviePlanes* p = decoder_->decode(packet_)) {
                    auto out = std::make_shared<Planes>();
                    out->copy(*p);
                    rewound_ = false;
                    return out;
                }
            } catch (const std::exception& e) {
                note(std::string("BGMOVIE: ") + e.what());
            }
        }
    }

    void note(std::string line) {
        if (!threaded_) {
            if (host_) host_->log(line);
            return;
        }
        std::lock_guard hold(lock_);
        error_ = std::move(line);
    }

    void work() {
        for (;;) {
            {
                std::unique_lock hold(lock_);
                wake_.wait(hold, [this] { return stop_ || queue_.size() < kAhead; });
                if (stop_) return;
            }
            std::shared_ptr<const Planes> picture;
            try {
                picture = make();
            } catch (const std::exception& e) {
                note(std::string("BGMOVIE: ") + e.what());
            }
            {
                std::lock_guard hold(lock_);
                if (picture) queue_.push_back(std::move(picture));
                else ended_ = true;
            }
            ready_.notify_all();
            if (ended_) return;
        }
    }

    WebmPackets packets_;
    VideoDecoderMaker maker_;
    std::unique_ptr<VideoDecoder> decoder_;
    Bytes packet_;
    bool loop_, threaded_;
    bool rewound_ = false;  // since the last picture
    EngineHost* host_;
    double rate_;

    std::mutex lock_;
    std::condition_variable wake_, ready_;
    std::deque<std::shared_ptr<const Planes>> queue_;
    std::string error_;
    bool stop_ = false, ended_ = false;
    std::thread thread_;
};

// ---- a slot ---------------------------------------------------------------------------------------------------------

struct MovingPictures::Slot {
    int number = 0;
    std::list<MovieUser*> users;  // +0
    Movie movie;                  // +0x90 and on; picture 0 = free
    int size = 0;                 // +0xa0: Options::lowResolutionMovies as it was when the movie began
    int state = 0;                // +0xf0
    double startedAt = 0;         // +0x108: the clock's counter

    RenderTarget target;  // +0x110: the render the movie is drawn into
    bool made = false;
    // The player's two textures (+0xb0, +0x1c8): Y, U, V, one row higher than the movie; that row stays empty. The linear
    // filter reaches it when the colours lie in the lower half.
    std::array<Texture, 2> frames;
    std::array<std::shared_ptr<const Planes>, 2> planes;

    std::unique_ptr<Reader> reader;  // +0x128
    int newest = 0, shown = 0;       // +0x980, +0x984
    int64_t count = 0;               // +0x3c8
    bool any = false;                // +0x409: a picture has been shown
    double start = 0;                // +0x3d0
    std::optional<double> paused;    // +0x400: how far it had come
};

MovingPictures::MovingPictures(Services& services, std::function<uint32_t()> newNumber, VideoDecoderMaker decoders, bool threads)
    : services_(services), newNumber_(std::move(newNumber)), decoders_(std::move(decoders)), threads_(threads) {
    for (int i = 0; i < kSlots; ++i) {
        slots_[size_t(i)] = std::make_unique<Slot>();
        slots_[size_t(i)]->number = i;
    }
}

MovingPictures::~MovingPictures() {
    for (auto& slot : slots_) destroyPictures(*slot);
}

double MovingPictures::now() const { return services_.clock->time().milliseconds(); }

void MovingPictures::waitForPictures() const {
    for (const auto& slot : slots_) {
        if (slot->reader) slot->reader->wait();
    }
}

int MovingPictures::state(int slot) const { return slots_[size_t(slot)]->state; }
int64_t MovingPictures::shownPictures(int slot) const {
    const Slot& s = *slots_[size_t(slot)];
    return s.any ? s.count - (s.newest != s.shown ? 1 : 0) : 0;
}

bool MovingPictures::playsOnce(const MovieUser& user) const {
    if (user.slot < 0) return false;
    const Slot& slot = *slots_[size_t(user.slot)];
    return !slot.movie.header.loop && slot.state > 0;
}

const RenderTarget* MovingPictures::target(const MovieUser& user) const {
    if (user.slot < 0) return nullptr;
    const Slot& slot = *slots_[size_t(user.slot)];
    return slot.made && slot.target.id == user.target ? &slot.target : nullptr;
}

// The size of the small movie's picture in the render (+0xfe, +0x100).
std::array<int, 2> MovingPictures::smallSize(const BgMovie& h) {
    int w = h.smallWidth, height = h.smallHeight;
    // Where the alpha has a half of its own, LOOPERS' files give the picture's size for the movie and the size with the
    // alpha for the small one. Kanon.exe's way would then draw the small one twice too wide or high and lose half of it.
    // fitted: half of it is meant (not checked in LOOPERS.exe; no other game has small movies).
    if (h.layout == BgMovieLayout::AlphaLeft && w * h.height == 2 * h.width * height) w /= 2;
    if (h.layout == BgMovieLayout::AlphaTop && height * h.width == 2 * h.height * w) height /= 2;
    return {w, height};
}

int MovingPictures::wantedSize() const { return services_.options ? services_.options->lowResolutionMovies : 0; }

bool MovingPictures::playsSmall(const Slot& slot) { return slot.size == 1 && slot.movie.header.smallSize != 0; }

// Kanon.exe 0x14005cfc0, 0x14029d050. (Without a small movie the exe divides its size, 0, by the big one's and shows
// nothing but one corner; no file of the game that has the option lacks one.)
std::array<float, 2> MovingPictures::scale(const MovieUser& user) const {
    if (!target(user)) return {1.0f, 1.0f};
    const Slot& slot = *slots_[size_t(user.slot)];
    const BgMovie& h = slot.movie.header;
    if (!playsSmall(slot) || h.width == 0 || h.height == 0) return {1.0f, 1.0f};
    const auto [w, height] = smallSize(h);
    return {float(w) / float(h.width), float(height) / float(h.height)};
}

void MovingPictures::createPictures(Slot& slot) {
    EngineHost& host = *services_.host;
    host.createTarget(slot.target);
    for (const Texture& t : slot.frames) host.createPicture(t.id, t.width, t.height, t.format, nullptr);
    slot.made = true;
}

void MovingPictures::destroyPictures(Slot& slot) {
    slot.reader.reset();
    if (!slot.made) return;
    // What has been drawn with them is still to be run.
    if (services_.canvas) services_.host->run(services_.canvas->takePasses());
    for (const Texture& t : slot.frames) services_.host->destroyPicture(t.id);
    services_.host->destroyTarget(slot.target);
    slot.planes = {};
    slot.made = false;
}

// An empty pass: the render is transparent until the first picture.
void MovingPictures::clearTarget(Slot& slot) {
    services_.canvas->beginPass(&slot.target);
    services_.canvas->endPass();
}

// The movie from its beginning: what the exe's player object does when it opens a file (Kanon.exe 0x1402a93d0).
void MovingPictures::beginMovie(Slot& slot) {
    slot.reader.reset();
    slot.reader = std::make_unique<Reader>(slot.movie, playsSmall(slot), decoders_, threads_, movieRateRuleFor(services_.game), services_.host);
    slot.newest = slot.shown = 0;
    slot.count = 0;
    slot.any = false;
    slot.paused.reset();
    slot.start = now();
}

void MovingPictures::newFrames(Slot& slot) {
    for (Texture& f : slot.frames) {
        f = {};
        f.id = newNumber_();
        f.width = int16_t(slot.reader->width());
        f.height = int16_t(slot.reader->height() + 1);
    }
}

// The player has chosen the other size: the movie begins again (Kanon.exe 0x14005dcc0, and in 0x14005d530).
void MovingPictures::otherSize(Slot& slot) {
    slot.size = wantedSize();
    try {
        beginMovie(slot);
    } catch (const std::exception& e) {
        services_.host->log(std::string("Luca System: ") + e.what());
        slot.state = -1;  // what it showed last stays
        return;
    }
    services_.host->run(services_.canvas->takePasses());
    for (const Texture& t : slot.frames) services_.host->destroyPicture(t.id);
    slot.planes = {};
    newFrames(slot);
    for (const Texture& t : slot.frames) services_.host->createPicture(t.id, t.width, t.height, t.format, nullptr);
    clearTarget(slot);
}

bool MovingPictures::start(Slot& slot, MovieUser& user, const Movie& movie) {
    if (slot.state == -3) return false;
    if (std::find(slot.users.begin(), slot.users.end(), &user) != slot.users.end()) return false;
    if (slot.movie.picture != 0 && slot.movie.picture == movie.picture) {
        slot.users.push_back(&user);
        user.slot = slot.number;
        user.target = slot.target.id;
        if (slot.state != -1) slot.state = 1;
        return true;
    }
    slot.movie = movie;
    slot.size = wantedSize();
    const BgMovie& h = movie.header;
    slot.target = {};
    slot.target.id = newNumber_();
    slot.target.width = h.width;
    slot.target.height = h.height;
    Texture& t = slot.target.texture;
    t.id = newNumber_();
    t.width = int16_t(h.width);
    t.height = int16_t(h.height);
    try {
        beginMovie(slot);
        newFrames(slot);
    } catch (...) {
        slot.reader.reset();
        slot.movie = {};
        throw;
    }
    createPictures(slot);
    clearTarget(slot);
    slot.users.push_back(&user);
    user.slot = slot.number;
    user.target = slot.target.id;
    while (!stepSlot(slot, user)) {}
    slot.startedAt = services_.clock->counter();
    slot.state = 1;
    return true;
}

bool MovingPictures::open(MovieUser& user, const Movie& movie, bool copy) {
    close(user);
    for (;;) {
        for (const auto& slot : slots_) {
            if (slot->state == -3) return false;
        }
        for (const auto& slot : slots_) {
            if (slot->movie.picture != movie.picture || slot->size != wantedSize()) continue;
            if (slot->state == -4) {
                free(*slot);
                return start(*slot, user, movie);
            }
            const bool still = slot->state == 2 || slot->state == -1 || slot->state == -2;
            if (slot->state == 1 || (still && (movie.header.loop || copy))) return start(*slot, user, movie);
        }
        for (const auto& slot : slots_) {
            if (slot->movie.picture == 0) return start(*slot, user, movie);
        }
        // One that nobody shows any more makes room, else all is taken.
        const auto unused = std::find_if(slots_.begin(), slots_.end(), [](const auto& s) { return s->state == -2; });
        if (unused == slots_.end()) return false;
        free(**unused);
    }
}

// Kanon.exe 0x1402a9cd0: the next picture into the texture that is not shown. False at the end of the movie.
bool MovingPictures::advance(Slot& slot) {
    if (slot.newest != slot.shown) return true;
    if (!slot.any) slot.start = now();
    if (slot.paused) {
        slot.start = now() - *slot.paused;
        slot.paused.reset();
    }
    std::shared_ptr<const Planes> next;
    // Before the first picture the exe asks again and again without letting a frame pass; so waiting is the same.
    switch (slot.reader->take(next, !slot.any)) {
        case Reader::Result::NotYet: return true;
        case Reader::Result::End: return false;
        case Reader::Result::Picture: break;
    }
    slot.newest ^= 1;
    ++slot.count;
    slot.planes[size_t(slot.newest)] = std::move(next);
    upload(slot, slot.newest);
    return true;
}

void MovingPictures::upload(Slot& slot, int which) {
    const Planes& p = *slot.planes[size_t(which)];
    const Texture& t = slot.frames[size_t(which)];
    if (p.width > t.width || p.height >= t.height) return;  // a decoder that changes the size half way: no movie does
    services_.host->run(services_.canvas->takePasses());
    services_.host->updateMoviePicture(t.id, p.view());
}

// Kanon.exe 0x1402aa7b0 with +0x408 = 1, CARTAGRA.exe 0x14030f2b0.
bool MovingPictures::due(Slot& slot) const {
    if (slot.count == 0) return false;
    // The first one shows at once. (The exe goes round until a second one is ready if the frame has already taken as long as
    // the display's; with a movie of one picture that would never end.)
    if (!slot.any) return true;
    const double due = bgMovieDueTime(slot.count, slot.reader->rate());
    if (due != 0.0 || !slot.reader->waiting()) {
        const FrameClock& clock = *services_.clock;
        const double elapsed = (now() - slot.start) - clock.sinceStep();
        if (elapsed < due && clock.millisecondsPerFrame() * 0.99 < due - elapsed) return false;
    }
    return true;
}

// Kanon.exe 0x14005e100, 0x1402ac470.
void MovingPictures::draw(Slot& slot) {
    if (!due(slot)) return;
    slot.shown = slot.newest;
    if (!slot.any) slot.start = now();
    slot.any = true;
    slot.planes[size_t(slot.shown ^ 1)].reset();  // only what is shown is drawn again after a loss
    drawShown(slot);
}

void MovingPictures::drawShown(Slot& slot) {
    Canvas& canvas = *services_.canvas;
    const Texture& frame = slot.frames[size_t(slot.shown)];
    const int movieWidth = frame.width, movieHeight = frame.height - 1;
    const BgMovieLayout layout = slot.movie.header.layout;
    canvas.beginPass(&slot.target);
    float w = float(movieWidth), h = float(movieHeight), sw = w, sh = h;
    if (layout != BgMovieLayout::Plain) {
        canvas.clear();  // of the back buffer: it does nothing here
        const std::array<int, 2> size = playsSmall(slot) ? smallSize(slot.movie.header) : std::array{slot.target.width, slot.target.height};
        if (size[0] != 0) w = float(size[0]);
        if (size[1] != 0) h = float(size[1]);
    }
    if (canvas.select(&frame, true, kModeYuv, false)) {
        if (layout == BgMovieLayout::AlphaLeft) {
            canvas.overridePair(kPairYuvToAlpha, Blend::Copy);
            sw *= 0.5f;
        } else if (layout != BgMovieLayout::Plain) {
            canvas.overridePair(kPairYuvToAlphaV, Blend::Copy);
            if (layout == BgMovieLayout::AlphaTop) sh *= 0.5f;
        }
        const float u = sw * canvas.uScale(), v = sh * canvas.vScale(), z = canvas.baseZ();
        const uint32_t at = canvas.allocate(4 * sizeof(TextureVertex));
        const std::array<TextureVertex, 4> corners{{{0, 0, kWhite, 0, 0, z}, {u, 0, kWhite, w, 0, z}, {0, v, kWhite, 0, h, z}, {u, v, kWhite, w, h, z}}};
        for (size_t i = 0; i < corners.size(); ++i) canvas.put(at + uint32_t(i * sizeof(TextureVertex)), corners[i]);
        canvas.drawQuads(at);
    }
    canvas.endPass();
}

// Kanon.exe 0x14005d530, LUNARiA.exe 0x14005b780, AIR.exe 0x14005dd50, CARTAGRA.exe 0x1400ade00. False only while there
// is no first picture.
bool MovingPictures::stepSlot(Slot& slot, MovieUser& user) {
    if (std::find(slot.users.begin(), slot.users.end(), &user) == slot.users.end()) return false;
    if (!slot.reader) return true;
    if (slot.state > 0 && slot.size != wantedSize()) otherSize(slot);
    if (!slot.reader) return true;
    if (advance(slot)) {
        draw(slot);
        if (!slot.any) return false;
        if (slot.state == 1) slot.state = 2;
        return true;
    }
    if (slot.movie.header.loop) {
        // Never with a movie that has pictures: it begins again by itself.
        beginMovie(slot);
    } else if (slot.movie.header.keepLast) {
        slot.reader.reset();
        slot.state = -1;
    } else {
        detach(slot, nullptr);
    }
    return true;
}

bool MovingPictures::step(MovieUser& user) {
    if (user.slot < 0) return true;
    Slot& slot = *slots_[size_t(user.slot)];
    if (slot.target.id == user.target) {
        stepSlot(slot, user);
        if (slot.state != 0) return true;
    }
    user.slot = -1;
    return false;
}

void MovingPictures::close(MovieUser& user) {
    if (user.slot < 0) return;
    Slot& slot = *slots_[size_t(user.slot)];
    if (slot.target.id == user.target) detach(slot, &user);
    user.slot = -1;
}

void MovingPictures::detach(Slot& slot, MovieUser* user) {
    if (slot.state == 0 || slot.state == -3 || slot.state == -2) {
        // The exe leaves its list alone here; an address that is no longer valid must not stay in ours.
        if (user) slot.users.remove(user);
        return;
    }
    if (user) slot.users.remove(user);
    else slot.users.clear();
    if (!slot.users.empty()) return;
    if (slot.startedAt == services_.clock->counter()) free(slot);
    else slot.state = -2;
}

void MovingPictures::free(Slot& slot) {
    destroyPictures(slot);
    slot.movie = {};
    slot.state = 0;
}

void MovingPictures::endFrame(const Upkeep& upkeep) {
    const bool restoring = services_.motion.restoring, rushing = services_.motion.rushing;
    if (rushing) {
        for (const auto& slot : slots_) {
            if (slot->users.empty() && slot->state == -4) free(*slot);
        }
    }
    for (const auto& slot : slots_) {
        if (slot->state <= 0 || !slot->reader || slot->paused) continue;
        if (std::any_of(slot->users.begin(), slot->users.end(), [](const MovieUser* u) { return u->inUse; })) continue;
        slot->paused = now() - slot->start;
    }
    for (const auto& slot : slots_) {
        if (slot->state > 0 && slot->movie.header.loop) return;
    }
    const bool held = upkeep.taskHolds || upkeep.screenOpening || (restoring && !rushing);
    for (const auto& slot : slots_) {
        if (!slot->users.empty()) continue;
        if (slot->state == -2 && !held) slot->state = -3;
        else if (slot->state == -4) free(*slot);
    }
    for (const auto& slot : slots_) {
        if (slot->state != -3) continue;
        slot->reader.reset();
        slot->state = -4;
    }
}

void MovingPictures::pause() {
    for (const auto& slot : slots_) {
        if (slot->state > 0 && slot->reader && slot->any && !slot->paused) slot->paused = now() - slot->start;
    }
}

void MovingPictures::pause(const MovieUser& user) {
    if (user.slot < 0) return;
    Slot& slot = *slots_[static_cast<size_t>(user.slot)];
    if (slot.reader && slot.any && !slot.paused) slot.paused = now() - slot.start;
}

void MovingPictures::restore() {
    for (const auto& slot : slots_) {
        if (!slot->made) continue;
        createPictures(*slot);
        for (int i = 0; i < 2; ++i) {
            if (slot->planes[size_t(i)]) upload(*slot, i);
        }
        clearTarget(*slot);
        if (slot->any) drawShown(*slot);
    }
}

}  // namespace nyan::luca

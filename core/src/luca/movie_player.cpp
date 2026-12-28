#include "nyan/luca/movie_player.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "nyan/luca/sound_output.hpp"
#include "nyan/luca/webm_packets.hpp"

#ifdef NYAN_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}
#endif

namespace nyan::luca {

MovieRules movieRulesFor(LucaGame game) {
    // Kanon.exe 0x1402a8400 takes 30; LUNARiA.exe, AIR.exe and CARTAGRA.exe (0x14030ce60) go by the frame duration, as with
    // the movies of BGMOVIE.PAK.
    return MovieRules{movieRateRuleFor(game), game == LucaGame::LittleBusters};
}

void readKeyFrames(std::string_view text, std::set<int>& numbers) {
    int number = 0;
    for (const char c : text) {
        if (c == '\0') break;
        if ('0' <= c && c <= '9') {
            number = static_cast<int>(static_cast<unsigned>(number) * 10u + static_cast<unsigned>(c - '0'));
        } else if (c == ',') {
            numbers.insert(number);
            number = 0;
        }
    }
    if (number != 0) numbers.insert(number);
}

#ifndef NYAN_HAVE_FFMPEG

std::unique_ptr<VideoDecoder> makeVideoDecoder(VideoCodec, int, int, int) { return nullptr; }

struct WebmStream::Decoder {};
WebmStream::WebmStream(std::shared_ptr<Decoder> decoder) : decoder_(std::move(decoder)) {}
WebmStream::~WebmStream() = default;
std::unique_ptr<WebmStream> WebmStream::open(std::shared_ptr<const RandomAccessFile>) { return nullptr; }
WebmStream::Next WebmStream::takePicture(MoviePlanes&, bool) { return Next::End; }
WebmStream::Next WebmStream::dropPicture(bool) { return Next::End; }
bool WebmStream::ready() const { return true; }
std::unique_ptr<SampleSource> WebmStream::sound() { return nullptr; }

#else

namespace {

struct ContextDeleter {
    void operator()(AVCodecContext* c) const { avcodec_free_context(&c); }
};
struct FrameDeleter {
    void operator()(AVFrame* f) const { av_frame_free(&f); }
};
struct PacketDeleter {
    void operator()(AVPacket* p) const { av_packet_free(&p); }
};
using Context = std::unique_ptr<AVCodecContext, ContextDeleter>;
using Frame = std::unique_ptr<AVFrame, FrameDeleter>;
using Packet = std::unique_ptr<AVPacket, PacketDeleter>;

int decodingThreads(int wanted) {
    if (wanted > 0) return wanted;
    return static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
}

// False if the picture is not one the exe shows (it takes 4:2:0 with 8 bits only).
bool planesOf(const AVFrame& f, MoviePlanes& out) {
    out = {};
    if (f.format != AV_PIX_FMT_YUV420P && f.format != AV_PIX_FMT_YUVJ420P) return false;
    out.width = f.width;
    out.height = f.height;
    out.y = f.data[0], out.u = f.data[1], out.v = f.data[2];
    out.yPitch = f.linesize[0], out.uPitch = f.linesize[1], out.vPitch = f.linesize[2];
    return true;
}

// ---- one packet at a time -------------------------------------------------------------------------------------------

class PacketDecoder final : public VideoDecoder {
public:
    static std::unique_ptr<VideoDecoder> make(VideoCodec which, int width, int height, int threads) {
        const AVCodec* codec = avcodec_find_decoder(which == VideoCodec::Vp8 ? AV_CODEC_ID_VP8 : AV_CODEC_ID_VP9);
        if (!codec) return nullptr;
        std::unique_ptr<PacketDecoder> d(new PacketDecoder);
        d->context_.reset(avcodec_alloc_context3(codec));
        d->frame_.reset(av_frame_alloc());
        d->next_.reset(av_frame_alloc());
        d->packet_.reset(av_packet_alloc());
        if (!d->context_ || !d->frame_ || !d->next_ || !d->packet_) return nullptr;
        d->context_->width = width;
        d->context_->height = height;
        // Threads within a picture only: with several pictures at once each would come some packets late.
        d->context_->thread_count = decodingThreads(threads);
        d->context_->thread_type = FF_THREAD_SLICE;
        if (avcodec_open2(d->context_.get(), codec, nullptr) < 0) return nullptr;
        return d;
    }

    const MoviePlanes* decode(ByteSpan data) override {
        // Never by reference: the decoder may read some bytes past a packet's end.
        av_packet_unref(packet_.get());
        if (av_new_packet(packet_.get(), static_cast<int>(data.size())) < 0) fail("No memory for a movie's packet");
        std::memcpy(packet_->data, data.data(), data.size());
        if (avcodec_send_packet(context_.get(), packet_.get()) < 0) fail("A movie's packet can't be decoded");
        bool any = false;
        while (true) {
            const int r = avcodec_receive_frame(context_.get(), next_.get());
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) break;
            if (r < 0) fail("A movie's packet can't be decoded");
            std::swap(frame_, next_);
            any = true;
        }
        return any && planesOf(*frame_, planes_) ? &planes_ : nullptr;
    }

    void restart() override { avcodec_flush_buffers(context_.get()); }

private:
    PacketDecoder() = default;
    Context context_;
    Frame frame_, next_;
    Packet packet_;
    MoviePlanes planes_;
};

// ---- a file ---------------------------------------------------------------------------------------------------------

constexpr int kIoBuffer = 256 * 1024;

struct MovieFile {
    std::shared_ptr<const RandomAccessFile> file;
    uint64_t at = 0;
    AVFormatContext* format = nullptr;
    AVIOContext* io = nullptr;

    ~MovieFile() {
        if (format) avformat_close_input(&format);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }

    static int read(void* self, uint8_t* to, int size) {
        auto& in = *static_cast<MovieFile*>(self);
        const uint64_t total = in.file->size();
        if (in.at >= total) return AVERROR_EOF;
        const auto n = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(size), total - in.at));
        try {
            in.file->readAt(in.at, to, n);
        } catch (...) {
            return AVERROR(EIO);
        }
        in.at += n;
        return static_cast<int>(n);
    }

    static int64_t seek(void* self, int64_t offset, int whence) {
        auto& in = *static_cast<MovieFile*>(self);
        const auto total = static_cast<int64_t>(in.file->size());
        if (whence & AVSEEK_SIZE) return total;
        whence &= ~AVSEEK_FORCE;
        const int64_t to = whence == SEEK_SET ? offset : whence == SEEK_CUR ? static_cast<int64_t>(in.at) + offset : total + offset;
        if (to < 0 || to > total) return -1;
        in.at = static_cast<uint64_t>(to);
        return to;
    }

    bool open(std::shared_ptr<const RandomAccessFile> from) {
        av_log_set_level(AV_LOG_ERROR);
        file = std::move(from);
        auto* buffer = static_cast<uint8_t*>(av_malloc(kIoBuffer));
        if (!buffer) return false;
        io = avio_alloc_context(buffer, kIoBuffer, 0, this, &MovieFile::read, nullptr, &MovieFile::seek);
        if (!io) {
            av_free(buffer);
            return false;
        }
        format = avformat_alloc_context();
        if (!format) return false;
        format->pb = io;
        format->flags |= AVFMT_FLAG_CUSTOM_IO;
        if (avformat_open_input(&format, nullptr, av_find_input_format("matroska"), nullptr) < 0) {
            format = nullptr;  // freed by avformat_open_input
            return false;
        }
        return avformat_find_stream_info(format, nullptr) >= 0;
    }
};

Context openCodec(const AVStream& stream, int threads) {
    const AVCodec* codec = avcodec_find_decoder(stream.codecpar->codec_id);
    if (!codec) return nullptr;
    Context context(avcodec_alloc_context3(codec));
    if (!context || avcodec_parameters_to_context(context.get(), stream.codecpar) < 0) return nullptr;
    context->thread_count = threads;
    if (avcodec_open2(context.get(), codec, nullptr) < 0) return nullptr;
    return context;
}

}  // namespace

std::unique_ptr<VideoDecoder> makeVideoDecoder(VideoCodec codec, int width, int height, int threads) {
    return PacketDecoder::make(codec, width, height, threads);
}

struct WebmStream::Decoder {
    // ---- under `reading`: the file. Whoever needs a packet reads until there is one of its kind and puts the others by.
    std::mutex reading;
    MovieFile input;
    int videoStream = -1, soundStream = -1;
    std::deque<Packet> videoPackets, soundPackets;
    bool fileEnded = false;
    bool soundWanted = false;

    // ---- the decoding thread's
    Context video;

    // ---- under `lock`
    std::mutex lock;
    std::condition_variable room, news;
    std::deque<Frame> pictures;
    bool videoEnded = false;
    bool quit = false;
    std::thread thread;

    Frame current;  // the taken picture; the engine's thread

    // ---- the sound's reader
    Context sound;

    // The next packet of one kind; nullptr at the end of the file.
    Packet next(std::deque<Packet>& queue) {
        std::lock_guard guard(reading);
        while (queue.empty() && !fileEnded) {
            Packet packet(av_packet_alloc());
            if (!packet || av_read_frame(input.format, packet.get()) < 0) {
                fileEnded = true;
                break;
            }
            if (packet->stream_index == videoStream) videoPackets.push_back(std::move(packet));
            else if (packet->stream_index == soundStream && soundWanted) soundPackets.push_back(std::move(packet));
        }
        if (queue.empty()) return nullptr;
        Packet packet = std::move(queue.front());
        queue.pop_front();
        return packet;
    }

    void decodePictures() {
        bool drained = false;
        while (true) {
            Frame frame(av_frame_alloc());
            if (!frame) break;
            const int r = avcodec_receive_frame(video.get(), frame.get());
            if (r == 0) {
                std::unique_lock guard(lock);
                room.wait(guard, [&] { return quit || pictures.size() < static_cast<size_t>(kAhead); });
                if (quit) return;
                pictures.push_back(std::move(frame));
                news.notify_all();
                continue;
            }
            if (r == AVERROR_EOF || drained) break;
            {
                std::lock_guard guard(lock);
                if (quit) return;
            }
            // Also after a damaged picture: the exe goes on with the next packet, too.
            if (Packet packet = next(videoPackets)) {
                avcodec_send_packet(video.get(), packet.get());
            } else {
                avcodec_send_packet(video.get(), nullptr);
                drained = true;
            }
        }
        std::lock_guard guard(lock);
        videoEnded = true;
        news.notify_all();
    }

    void stop() {
        {
            std::lock_guard guard(lock);
            quit = true;
        }
        room.notify_all();
        news.notify_all();
        if (thread.joinable()) thread.join();
        std::lock_guard guard(reading);
        fileEnded = true;
        soundPackets.clear();
        videoPackets.clear();
    }
};

namespace {

// The numbers of a Vorbis frame as floats, whatever way the decoder keeps them.
float sampleOf(const AVFrame& f, int channel, int i) {
    const auto format = static_cast<AVSampleFormat>(f.format);
    const bool planar = av_sample_fmt_is_planar(format);
    const uint8_t* data = f.extended_data[planar ? channel : 0];
    const auto at = static_cast<size_t>(planar ? i : i * f.ch_layout.nb_channels + channel);
    switch (av_get_packed_sample_fmt(format)) {
    case AV_SAMPLE_FMT_FLT: return reinterpret_cast<const float*>(data)[at];
    case AV_SAMPLE_FMT_S16: return static_cast<float>(reinterpret_cast<const int16_t*>(data)[at]) / 32768.0f;
    default: return 0.0f;
    }
}

template <class Decoder>
class MovieSound final : public SampleSource {
public:
    MovieSound(std::shared_ptr<Decoder> decoder, int rate, int channels)
        : decoder_(std::move(decoder)), rate_(rate), channels_(channels), frame_(av_frame_alloc()) {}

    int rate() const override { return rate_; }
    int channels() const override { return channels_; }

    int read(float* out, int frames) override {
        int done = 0;
        while (done < frames) {
            if (at_ == count_ && !more()) return done > 0 ? done : -1;
            const int n = std::min(frames - done, count_ - at_);
            for (int i = 0; i < n; ++i) {
                for (int c = 0; c < channels_; ++c) *out++ = sampleOf(*frame_, c, at_ + i);
            }
            at_ += n;
            done += n;
        }
        return done;
    }

private:
    bool more() {
        at_ = count_ = 0;
        if (!frame_ || over_) return false;
        while (true) {
            const int r = avcodec_receive_frame(decoder_->sound.get(), frame_.get());
            if (r == 0) {
                if (frame_->ch_layout.nb_channels < channels_) continue;
                count_ = frame_->nb_samples;
                if (count_ > 0) return true;
                continue;
            }
            if (r == AVERROR_EOF || drained_) break;
            if (auto packet = decoder_->next(decoder_->soundPackets)) {
                avcodec_send_packet(decoder_->sound.get(), packet.get());
            } else {
                avcodec_send_packet(decoder_->sound.get(), nullptr);
                drained_ = true;
            }
        }
        over_ = true;
        return false;
    }

    std::shared_ptr<Decoder> decoder_;
    int rate_, channels_;
    Frame frame_;
    int at_ = 0, count_ = 0;
    bool drained_ = false, over_ = false;
};

}  // namespace

WebmStream::WebmStream(std::shared_ptr<Decoder> decoder) : decoder_(std::move(decoder)) {}

WebmStream::~WebmStream() { decoder_->stop(); }

std::unique_ptr<WebmStream> WebmStream::open(std::shared_ptr<const RandomAccessFile> file) {
    if (!file) return nullptr;
    MovieInfo info;
    try {
        // The track's own numbers: FFmpeg only hands on what it makes of them.
        const WebmPackets header(file, 0, file->size());
        info.width = header.width();
        info.height = header.height();
        info.statedRate = header.frameRate();
        info.frameDuration = header.defaultDuration();
        info.vp9 = header.codec() == VideoCodec::Vp9;
    } catch (const Error&) {
        return nullptr;
    }
    auto d = std::make_shared<Decoder>();
    if (!d->input.open(std::move(file))) return nullptr;
    AVFormatContext* format = d->input.format;
    for (unsigned i = 0; i < format->nb_streams; ++i) {
        const AVCodecParameters& p = *format->streams[i]->codecpar;
        if (p.codec_type == AVMEDIA_TYPE_VIDEO && d->videoStream < 0 &&
            (p.codec_id == AV_CODEC_ID_VP8 || p.codec_id == AV_CODEC_ID_VP9)) {
            d->videoStream = static_cast<int>(i);
        } else if (p.codec_id == AV_CODEC_ID_VORBIS && d->soundStream < 0 && p.sample_rate > 0 && p.ch_layout.nb_channels > 0) {
            d->soundStream = static_cast<int>(i);
        } else {
            format->streams[i]->discard = AVDISCARD_ALL;
        }
    }
    if (d->videoStream < 0) return nullptr;
    d->video = openCodec(*format->streams[d->videoStream], decodingThreads(0));
    if (!d->video) return nullptr;
    if (d->soundStream >= 0) {
        const AVStream& s = *format->streams[d->soundStream];
        d->sound = openCodec(s, 1);
        if (d->sound) {
            info.soundRate = s.codecpar->sample_rate;
            info.soundChannels = s.codecpar->ch_layout.nb_channels;
            d->soundWanted = true;
        }
    }
    if (format->duration > 0) info.seconds = static_cast<double>(format->duration) / AV_TIME_BASE;
    const AVDictionaryEntry* tag = nullptr;
    while ((tag = av_dict_iterate(format->metadata, tag))) {
        std::string name = tag->key;
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (name == "SCENE" || name == "KEY" || name == "KEYFRAME" || name == "KEYFRAMES") {
            readKeyFrames(tag->value, info.keyFrames);
            break;
        }
    }
    std::unique_ptr<WebmStream> stream(new WebmStream(d));
    stream->info_ = std::move(info);
    d->thread = std::thread([p = d.get()] { p->decodePictures(); });
    return stream;
}

WebmStream::Next WebmStream::takePicture(MoviePlanes& planes, bool wait) {
    planes = {};
    Decoder& d = *decoder_;
    {
        std::unique_lock guard(d.lock);
        if (wait) d.news.wait(guard, [&] { return !d.pictures.empty() || d.videoEnded; });
        if (d.pictures.empty()) return d.videoEnded ? Next::End : Next::NotYet;
        d.current = std::move(d.pictures.front());
        d.pictures.pop_front();
    }
    d.room.notify_one();
    planesOf(*d.current, planes);
    return Next::Picture;
}

WebmStream::Next WebmStream::dropPicture(bool wait) {
    Decoder& d = *decoder_;
    {
        std::unique_lock guard(d.lock);
        if (wait) d.news.wait(guard, [&] { return !d.pictures.empty() || d.videoEnded; });
        if (d.pictures.empty()) return d.videoEnded ? Next::End : Next::NotYet;
        d.pictures.pop_front();
    }
    d.room.notify_one();
    return Next::Picture;
}

bool WebmStream::ready() const {
    std::lock_guard guard(decoder_->lock);
    return decoder_->videoEnded || decoder_->pictures.size() >= static_cast<size_t>(kAhead);
}

std::unique_ptr<SampleSource> WebmStream::sound() {
    if (!decoder_->sound || info_.soundRate <= 0) return nullptr;
    // The exe hands the first two channels to its device.
    return std::make_unique<MovieSound<Decoder>>(decoder_, info_.soundRate, std::min(info_.soundChannels, 2));
}

#endif

// --------------------------------------------------------------------------------------------------------- MoviePlayer

namespace {
constexpr double kNearlyAFrame = 0.99;     // Kanon.exe 0x1404a5448
constexpr double kTooLateForSound = 200.0;  // ms, 0x1404a5608
}  // namespace

MoviePlayer::MoviePlayer(FrameClock& clock, SoundMixer* sound, const MovieRules& rules) : clock_(clock), sound_(sound), rules_(rules) {}

MoviePlayer::~MoviePlayer() { close(); }

bool MoviePlayer::open(std::shared_ptr<const RandomAccessFile> file) {
    close();
    stream_ = WebmStream::open(std::move(file));
    if (!stream_) return false;
    info_ = stream_->info();
    rate_ = bgMovieFrameRate(info_.statedRate, info_.frameDuration, rules_.rate);
    hasSound_ = sound_ != nullptr && info_.soundRate > 0;
    return true;
}

void MoviePlayer::close() {
    if (voice_ != 0) sound_->stop(voice_);
    stream_.reset();
    info_ = {};
    rate_ = 30.0;
    hasSound_ = stopped_ = voiceStarted_ = started_ = isNew_ = noteFrameStart_ = false;
    voice_ = 0;
    sentGain_ = -1.0f;
    play_.stop();
    frameStart_ = 0.0;
    taken_ = newest_ = shown_ = 0;
    planes_ = {};
}

void MoviePlayer::setGain(float gain) { gain_ = gain; }

bool MoviePlayer::advance(bool minimised) {
    if (!stream_) return false;
    if (newest_ != shown_) return true;
    if (!started_ && !(rules_.early && voiceStarted_)) play_.restart(clock_.time().milliseconds());
    if (voice_ != 0) {
        const float gain = minimised ? 0.0f : gain_;
        if (gain != sentGain_) sound_->setPlainLevel(voice_, gain);
        sentGain_ = gain;
    }
    if (stopped_) return false;
    if (hasSound_ && !voiceStarted_) {
        // No picture before the sound: it starts when enough pictures wait, and they follow with the next frame.
        if (voice_ == 0 && stream_->ready()) {
            voice_ = sound_->start(stream_->sound());
            if (voice_ == 0) {
                hasSound_ = false;  // as in the exe when the device can't be opened: the movie plays without it
            } else {
                sentGain_ = minimised ? 0.0f : gain_;
                sound_->setPlainLevel(voice_, sentGain_);
            }
        }
        voiceStarted_ = voice_ != 0 && (sound_->running(voice_) || sound_->ended(voice_));
        if (hasSound_ && !voiceStarted_) return true;
        // 0x505bf3. (There the time also waits for half of what the sound device keeps back beyond 100 ms; a voice here runs when it
        // is heard.)
        if (rules_.early) play_.restart(clock_.time().milliseconds());
    }
    // 0x503da2: the movie is over with its sound, even if there are pictures left.
    if (rules_.early && voiceStarted_ && sound_->ended(voice_)) return false;
    switch (stream_->takePicture(planes_)) {
    case WebmStream::Next::Picture: break;
    case WebmStream::Next::NotYet: return true;
    // Over with the last picture, even if the sound goes on. LUNARiA.exe, CARTAGRA.exe and AIR.exe look whether packets
    // still wait to be decoded, Kanon.exe doesn't, so there a slow decoder could lose the last pictures. Not here.
    case WebmStream::Next::End: return false;
    }
    newest_ ^= 1;
    ++taken_;
    noteFrameStart_ = true;
    isNew_ = planes_.y != nullptr;
    return true;
}

const MoviePlanes* MoviePlayer::takeNew() { return std::exchange(isNew_, false) ? &planes_ : nullptr; }

bool MoviePlayer::due() {
    TimeSource& time = clock_.time();
    if (noteFrameStart_) {
        frameStart_ = play_.elapsed(time.milliseconds()) - clock_.sinceStep();
        noteFrameStart_ = false;
    }
    if (taken_ == 0) return false;
    if (rules_.early) {
        // LITBUS_WIN32.exe 0x50e660: 16 ms before its time, however late it is by then, and every picture is shown. The first one's time
        // is a picture's length after the start. Without a sound nothing waits there: a picture for every frame of the display, which is
        // taken for one of 60 Hz here, so that a faster one doesn't hurry the movie.
        const double waits = hasSound_ ? static_cast<double>(taken_) * 1000.0 / rate_ - 16.0 : static_cast<double>(taken_ - 1) * 1000.0 / 60.0 - 8.0;
        if (play_.elapsed(time.milliseconds()) < waits) return false;
        shown_ = newest_;
        if (!started_ && !hasSound_) play_.restart(time.milliseconds());
        started_ = true;
        return true;
    }
    const double tolerance = clock_.millisecondsPerFrame() * kNearlyAFrame;
    const double due = bgMovieDueTime(taken_, rate_);
    const double length = 1000.0 / rate_;
    const double late = frameStart_ - due;
    double whole = 0;
    const bool fits = std::modf(static_cast<double>(clock_.refreshRate()) / rate_, &whole) == 0.0;
    // A scene's first picture is held to its time more closely.
    const double within = info_.keyFrames.contains(taken_ + 1) ? 1.0 : 2.0;
    if (std::fabs(late) < length * within && fits) {
        // A whole number of display frames per picture, and not far off: by the display alone, so every picture stays for
        // the same number of frames.
        if (tolerance < length - clock_.sinceStep()) return false;
    } else {
        const double now = play_.elapsed(time.milliseconds());
        if (now < due) {
            if (tolerance < due - now) return false;
        } else if (hasSound_ && kTooLateForSound < late) {
            play_.restart(time.milliseconds(), catchUp(due));
        }
    }
    shown_ = newest_;
    if (!started_) play_.restart(time.milliseconds());
    started_ = true;
    return true;
}

// Leaves out the pictures the sound has passed, and gives the sound's place in milliseconds.
//
// The exe lets what it has handed to the device run out first, up to a second of sound, holds it while it drops pictures,
// and takes half a second less than what it has handed over as the place (Kanon.exe 0x1402aa7b0: +0x698 - +0x610 / 2, the
// samples written and the rate). That is right for a device that keeps a second; the one it opens for movies keeps some
// 10 ms, so there the pictures are half a second behind the sound from then on. Here the place is the sound's own.
double MoviePlayer::catchUp(double due) {
    const double place = sound_->playedMilliseconds(voice_);
    while (due < place) {
        if (stream_->dropPicture(true) == WebmStream::Next::End) break;
        ++taken_;
        due = bgMovieDueTime(taken_, rate_);
    }
    return sound_->playedMilliseconds(voice_);
}

void MoviePlayer::waitUntilDue() {
    while (isOpen() && taken_ != 0 && !due()) clock_.time().sleep(1);
}

}  // namespace nyan::luca

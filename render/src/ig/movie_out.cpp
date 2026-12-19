#include "ig/movie_out.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

#include "nyan/common/file_source.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/media/audio_decoder.hpp"
#include "pl_mpeg.h"

// Addresses: M: Movie.dll, Q: quartz.dll (the reference SysWOW64 copy), L: D3D9Layer.dll (movie.md's prefixes).
//
// What the PC puts between the file and the screen (movie.md 3..8): Movie.dll's async reader over OpenStream, quartz's
// MPEG-1 Stream Splitter, its MPEG Video Decoder (RGB32 out) into Movie.dll's TextureRenderer (a strmbase
// CBaseVideoRenderer), its MPEG Audio Decoder into the DirectSound Renderer, the graph clocked by the audio renderer.
// Here pl_mpeg demuxes and decodes the pictures in their place, FFmpeg the sound (MovieOut::Audio).
// partial: pl_mpeg's MPEG-1 decoding (IDCT, motion compensation) and FFmpeg's MP2 synthesis stand for quartz's, which
// were not read (movie.md 11.6, open question 2); the conversion of the decoded planes to RGB is quartz's own.

namespace nyan::render::igr {

namespace {

// --- Colours: quartz's MPEG Video Decoder to RGB32 (movie.md 11) -------------------------------------------------------

// The tables Q:0x1004ef00 builds at each streaming start (one loop, Q:0x1004ef30..0x1004efbb; accumulators from
// Q:0x1004ef0a): the luma term and the two chroma terms each floored on its own (an arithmetic >> 8), BT.601 for
// limited-range input with 8-bit fractions (298, 409, 100, 209, 516 / 256), packed in 10-bit fields of one dword
// (R bits 0..9, G 10..19, B 20..29); and the 10-bit clip table (Q:0x1004efc1..0x1004eff6): a field below 512 is
// itself up to 255, from 512 on it counts as negative, 0.
struct QuartzTables {
    std::array<uint32_t, 256> y{}, u{}, v{};  // Q:0x10184840 (Y), Q:0x10185040 (Cb), Q:0x10184c40 (Cr)
    std::array<uint8_t, 1024> clip{};         // Q:0x1015f020
};

const QuartzTables& quartzTables() {
    static const QuartzTables tables = [] {
        QuartzTables t;
        for (int i = 0; i < 256; ++i) {
            const int yt = ((i - 16) * 298) >> 8;
            const int bu = ((i - 128) * 516) >> 8;
            const int gu = ((128 - i) * 100) >> 8;
            const int rv = ((i - 128) * 409) >> 8;
            const int gv = ((128 - i) * 209) >> 8;
            const auto field = [](int x) { return static_cast<uint32_t>(x) & 0x3ffu; };
            t.y[static_cast<size_t>(i)] = field(yt) * 0x100401u;  // the same term in all three fields
            t.u[static_cast<size_t>(i)] = field(bu) << 20 | field(gu) << 10;
            t.v[static_cast<size_t>(i)] = field(gv) << 10 | field(rv);
        }
        for (int x = -512; x < 512; ++x) t.clip[static_cast<size_t>(x & 0x3ff)] = static_cast<uint8_t>(x < 0 ? 0 : std::min(x, 255));
        return t;
    }();
    return tables;
}

// The whole-frame converter quartz runs for every picture of these movies (Q:0x1004e660 → Q:0x1004c6d0 with 1, the
// RGB32 bottom-up form, movie.md 11.1, 11.3): one Cb and one Cr sample for each 2 x 2 block of luma (nearest, no
// filtering, no dithering); for each pixel s = Y[y] + (U[cb] + V[cr]) as one 32-bit sum, so a field's carry runs into
// the field above (R into G, G into B); R, G and B through the clip table; the dword R << 16 | G << 8 | B, bytes
// B, G, R, 0. Written here top row first, as DoRenderSample's flipped copy leaves it in the texture, and RGBA with
// alpha 255, as the X8R8G8B8 texture samples. pl_mpeg's plm_frame_to_rgba differs: 16-bit fractions, G's two terms
// rounded as one, no carries, a 0..255 clamp in place of the wrap (R -2..+1, G -4..+1 and B -1..+2 apart, movie.md
// 11.5); it is not used.
void toRgba(const plm_frame_t& f, int width, int height, uint8_t* out) {
    const QuartzTables& t = quartzTables();
    for (int row = 0; row < height; ++row) {
        const uint8_t* yp = f.y.data + static_cast<size_t>(row) * f.y.width;
        const uint8_t* cb = f.cb.data + static_cast<size_t>(row >> 1) * f.cb.width;
        const uint8_t* cr = f.cr.data + static_cast<size_t>(row >> 1) * f.cr.width;
        uint8_t* o = out + static_cast<size_t>(row) * static_cast<size_t>(width) * 4;
        for (int x = 0; x < width; x += 2) {
            const uint32_t uv = t.u[cb[x >> 1]] + t.v[cr[x >> 1]];  // Q:0x1004c84b..0x1004c852
            for (int k = 0; k < 2 && x + k < width; ++k) {
                const uint32_t s = t.y[yp[x + k]] + uv;              // Q:0x1004c860..0x1004c867
                o[0] = t.clip[s & 0x3ff];                            // Q:0x1004c86b..0x1004c8a5
                o[1] = t.clip[(s >> 10) & 0x3ff];
                o[2] = t.clip[(s >> 20) & 0x3ff];
                o[3] = 0xff;
                o += 4;
            }
        }
    }
}

// --- Reading the file ------------------------------------------------------------------------------------------------

// The file as a pl_mpeg ring buffer reads it: in order, a chunk at a time. (OpenStream mode 1 reads an archive
// entry whole into memory, unscrambled, Himorogi streams.md 4; the bytes are the same.)
struct Source {
    std::shared_ptr<RandomAccessFile> file;
    uint64_t pos = 0, size = 0;
    std::vector<uint8_t> chunk = std::vector<uint8_t>(128 * 1024);

    explicit Source(std::shared_ptr<RandomAccessFile> f) : file(std::move(f)), size(file->size()) {}

    static void load(plm_buffer_t* buffer, void* user) {
        Source& s = *static_cast<Source*>(user);
        const uint64_t left = s.pos < s.size ? s.size - s.pos : 0;
        const size_t n = static_cast<size_t>(std::min<uint64_t>(left, s.chunk.size()));
        if (n > 0) {
            try {
                s.file->readAt(s.pos, s.chunk.data(), n);
                s.pos += n;
                plm_buffer_write(buffer, s.chunk.data(), n);
                return;
            } catch (const std::exception&) {
                s.pos = s.size;  // a read error ends the stream (AsyncStream's Read returns S_OK whatever, M:0x10001180)
            }
        }
        plm_buffer_signal_end(buffer);
    }
};

// A demuxer over a file: its own reader, so each decoder (the pictures, the sound) reads on its own thread.
struct Demux {
    Source source;
    plm_demux_t* demux = nullptr;

    explicit Demux(std::shared_ptr<RandomAccessFile> file) : source(std::move(file)) {
        plm_buffer_t* buffer = plm_buffer_create_with_capacity(PLM_BUFFER_DEFAULT_SIZE);
        plm_buffer_set_load_callback(buffer, &Source::load, &source);
        demux = plm_demux_create(buffer, 1);
    }
    ~Demux() { plm_demux_destroy(demux); }
    Demux(const Demux&) = delete;
    Demux& operator=(const Demux&) = delete;

    // The next packet; null at the end.
    plm_packet_t* next() {
        // A null with the file not done is a packet header pl_mpeg could not read (it has moved past it) or one
        // waiting for more bytes (the next call reads them).
        for (int tries = 0; tries < 4096; ++tries) {
            if (plm_packet_t* p = plm_demux_decode(demux)) return p;
            if (plm_demux_has_ended(demux)) return nullptr;
        }
        return nullptr;
    }
};

// MPEG-1 audio frames as the packets carry them (ISO/IEC 11172-3 2.4.1.3): each header's layer, bit rate, sampling
// frequency and padding give the frame's length, so the frames are counted without decoding them.
struct AudioFrames {
    uint64_t frames = 0;
    int rate = 0;      // the first frame's sampling frequency
    int samples = 0;   // per frame: Layer I 384, Layers II and III 1152
    uint32_t skip = 0, header = 0;
    int have = 0;

    void feed(const uint8_t* p, size_t n) {
        static const int kBitrate[3][16] = {
            {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448, 0},
            {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 0},
            {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0},
        };
        static const int kRate[3] = {44100, 48000, 32000};
        while (n > 0) {
            if (skip > 0) {
                const size_t t = std::min<size_t>(skip, n);
                skip -= static_cast<uint32_t>(t);
                p += t;
                n -= t;
                continue;
            }
            header = header << 8 | *p++;
            --n;
            if (++have < 4) continue;
            const uint32_t h = header;
            const int layer = 4 - static_cast<int>((h >> 17) & 3);  // 1..3, 4 = reserved
            const int bi = static_cast<int>((h >> 12) & 0xf), si = static_cast<int>((h >> 10) & 3);
            if ((h >> 20) != 0xfff || !((h >> 19) & 1) || layer > 3 || bi == 0 || bi == 15 || si == 3) {
                have = 3;  // no frame header here: one byte on
                continue;
            }
            const uint32_t br = static_cast<uint32_t>(kBitrate[layer - 1][bi]) * 1000, sr = static_cast<uint32_t>(kRate[si]);
            const uint32_t pad = (h >> 9) & 1;
            const uint32_t length = layer == 1 ? (12 * br / sr + pad) * 4 : 144 * br / sr + pad;
            if (rate == 0) {
                rate = static_cast<int>(sr);
                samples = layer == 1 ? 384 : 1152;
            }
            ++frames;
            skip = length - 4;
            have = 0;
            header = 0;
        }
    }
    double seconds() const { return rate > 0 ? static_cast<double>(frames) * samples / rate : 0; }
};

// One elementary stream fed from a demuxer into a pl_mpeg ring buffer, as plm_read_packets does for plm_t: on each
// load, packets until one of `type`. The picture side also counts the pictures (their start codes) and the sound's
// frames it passes over.
struct Feed {
    Demux* demux = nullptr;
    int type = 0;
    AudioFrames* audio = nullptr;  // the picture side: the sound's frames counted here
    bool video = false;            // the picture side: pictures counted, and the end flushed (below)
    int64_t pictures = 0;          // picture start codes (00 00 01 00) seen
    uint32_t scan = 0xffffffff;
    bool ended = false;

    static void load(plm_buffer_t* buffer, void* user) {
        Feed& f = *static_cast<Feed*>(user);
        while (!f.ended) {
            plm_packet_t* p = f.demux->next();
            if (!p) {
                f.ended = true;
                if (f.video) {
                    // pl_mpeg leaves out the last picture of a stream whose last picture in decoding order is a B
                    // picture: it gives its held reference picture out at the end only after an I or P (quartz's
                    // decoder, like any, gives it out at the end of the stream; the files' picture counts, movie.md
                    // 12). An I picture header with no slices after the last one makes pl_mpeg give that reference
                    // out (the rotation in plm_video_decode_picture); whatever it gives out after the counted
                    // pictures is dropped (Video::run).
                    static uint8_t tail[] = {0x00, 0x00, 0x01, 0x00, 0x00, 0x0f, 0xff, 0xf8, 0x00, 0x00, 0x01, 0xb7};
                    plm_buffer_write(buffer, tail, sizeof tail);
                    return;
                }
                break;
            }
            if (f.audio && p->type == PLM_DEMUX_PACKET_AUDIO_1) f.audio->feed(p->data, p->length);
            if (p->type == f.type) {
                if (f.video) {
                    for (size_t i = 0; i < p->length; ++i) {
                        f.scan = f.scan << 8 | p->data[i];
                        if (f.scan == 0x00000100) ++f.pictures;
                    }
                }
                plm_buffer_write(buffer, p->data, p->length);
                return;
            }
        }
        plm_buffer_signal_end(buffer);
    }
};

// The first time stamps of the picture and the sound (-1: none), from the packets at the start of the file.
struct Stamps {
    double video = -1, audio = -1;
};

Stamps firstStamps(const std::shared_ptr<RandomAccessFile>& file) {
    Stamps st;
    Demux d(file);
    for (int n = 0; n < 4096 && (st.video < 0 || st.audio < 0); ++n) {
        plm_packet_t* p = d.next();
        if (!p) break;
        if (p->pts == PLM_PACKET_INVALID_TS) continue;
        if (p->type == PLM_DEMUX_PACKET_VIDEO_1 && st.video < 0) st.video = p->pts;
        if (p->type == PLM_DEMUX_PACKET_AUDIO_1 && st.audio < 0) st.audio = p->pts;
    }
    return st;
}

// The highest presentation time stamp of the picture and sound packets in the file's last MiB (seconds; -1: none).
// An MPEG-1 system stream (ISO/IEC 11172-1 2.4.3): from the first pack header (00 00 01 BA, 12 bytes) on, packets
// 00 00 01 BB..FF each with a 16-bit length; an audio (C0..DF) or video (E0..EF) packet's header holds, after its
// stuffing bytes and STD buffer field, a PTS ('0010') or a PTS and DTS ('0011'), 33 bits at 90 kHz.
double lastStamp(const RandomAccessFile& file) {
    const uint64_t size = file.size();
    const uint64_t from = size > (uint64_t(1) << 20) ? size - (uint64_t(1) << 20) : 0;
    std::vector<uint8_t> b(static_cast<size_t>(size - from));
    try {
        file.readAt(from, b.data(), b.size());
    } catch (const std::exception&) {
        return -1;
    }
    double last = -1;
    bool synced = false;
    for (size_t i = 0; i + 6 <= b.size();) {
        if (b[i] != 0 || b[i + 1] != 0 || b[i + 2] != 1) {
            ++i;
            synced = false;
            continue;
        }
        const uint8_t code = b[i + 3];
        if (code == 0xba) {
            synced = true;
            i += 12;
            continue;
        }
        if (!synced || code < 0xbb) {
            ++i;
            continue;
        }
        const size_t end = i + 6 + (static_cast<size_t>(b[i + 4]) << 8 | b[i + 5]);
        if ((code >= 0xc0 && code <= 0xdf) || (code >= 0xe0 && code <= 0xef)) {
            size_t p = i + 6;
            while (p < end && p < b.size() && b[p] == 0xff) ++p;
            if (p < b.size() && (b[p] & 0xc0) == 0x40) p += 2;
            if (p + 5 <= b.size() && ((b[p] & 0xf0) == 0x20 || (b[p] & 0xf0) == 0x30)) {
                const uint64_t pts = (uint64_t(b[p] >> 1) & 7) << 30 | uint64_t(b[p + 1]) << 22 | uint64_t(b[p + 2] >> 1) << 15 |
                                     uint64_t(b[p + 3]) << 7 | uint64_t(b[p + 4] >> 1);
                last = std::max(last, static_cast<double>(pts) / 90000.0);
            }
        }
        i = end;
    }
    return last;
}

// How many pictures the decoder keeps converted ahead of the one shown (each 3.7 MB at 1280 x 720).
constexpr size_t kAhead = 4;

}  // namespace

// --- The pictures ----------------------------------------------------------------------------------------------------

// quartz's splitter and video decoder in one: a worker decodes the pictures in display order and converts each as
// quartz does, a few ahead; the game's thread takes them by time.
struct MovieOut::Video {
    struct Picture {
        int64_t index;
        std::vector<uint8_t> rgba;
    };

    std::shared_ptr<RandomAccessFile> file;
    Demux demux;
    Feed feed;
    AudioFrames sound;            // the worker's until `end`
    plm_video_t* video = nullptr;
    int width = 0, height = 0;    // the RGB32 output: (w + 15) & ~15 x (h + 3) & ~3 (Q:0x101063c1)
    double fps = 0;

    std::mutex m;
    std::condition_variable cv;
    std::deque<Picture> ready;
    std::vector<std::vector<uint8_t>> spare;
    bool stop = false;
    bool end = false;             // the worker found no picture after the last in `ready`
    int64_t total = 0;            // with `end`: the pictures in the stream
    double soundSeconds = 0;      // with `end`: the sound's length by its frames
    bool hasSound = false;        // with `end`: the stream has MPEG-1 audio frames
    std::thread thread;

    explicit Video(std::shared_ptr<RandomAccessFile> f) : file(f), demux(f) {
        feed.demux = &demux;
        feed.type = PLM_DEMUX_PACKET_VIDEO_1;
        feed.audio = &sound;
        feed.video = true;
        plm_buffer_t* buffer = plm_buffer_create_with_capacity(PLM_BUFFER_DEFAULT_SIZE);
        plm_buffer_set_load_callback(buffer, &Feed::load, &feed);
        video = plm_video_create_with_buffer(buffer, 1);  // reads up to the sequence header
    }
    ~Video() {
        if (thread.joinable()) {
            {
                std::lock_guard lock(m);
                stop = true;
            }
            cv.notify_all();
            thread.join();
        }
        plm_video_destroy(video);
    }
    Video(const Video&) = delete;
    Video& operator=(const Video&) = delete;

    bool start() {
        if (!plm_video_has_header(video)) return false;
        const int w = plm_video_get_width(video), h = plm_video_get_height(video);
        fps = plm_video_get_framerate(video);
        if (w <= 0 || h <= 0 || !(fps > 0)) return false;
        // The decoder's output type (Q:0x101063c1, from the sizes CheckInputType parses, Q:0x10104d8b..0x10104dae):
        // biWidth (w + 15) & ~15, biHeight +((h + 3) & ~3), bottom-up; the renderer's SetMediaType gives the layer
        // that size (M:0x100035f9..0x10003626). partial: past (w + 1) & ~1 x (h + 1) & ~1 quartz converts nothing
        // (Q:0x1004396e..0x10043985) and what the sample holds there was not read; here the decoded macroblock
        // padding. Every Flowers movie is 1280 x 720, where the sizes agree (movie.md 12).
        width = (w + 15) & ~15;
        height = (h + 3) & ~3;
        thread = std::thread([this] { run(); });
        return true;
    }

    void run() {
        int64_t next = 0;
        const size_t bytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
        for (;;) {
            std::vector<uint8_t> buffer;
            {
                std::unique_lock lock(m);
                cv.wait(lock, [&] { return stop || ready.size() < kAhead; });
                if (stop) return;
                if (!spare.empty()) {
                    buffer = std::move(spare.back());
                    spare.pop_back();
                }
            }
            plm_frame_t* frame = plm_video_decode(video);
            if (frame && feed.ended && next >= feed.pictures) frame = nullptr;  // past the stream's pictures (Feed)
            if (frame) {
                buffer.resize(bytes);
                toRgba(*frame, width, height, buffer.data());
            }
            std::lock_guard lock(m);
            if (frame) {
                ready.push_back({next++, std::move(buffer)});
            } else {
                // The last picture is out: the demuxer has read the whole file, every audio frame counted.
                end = true;
                total = next;
                soundSeconds = sound.seconds();
                hasSound = sound.rate > 0;
            }
            cv.notify_all();
            if (!frame) return;
        }
    }
};

// --- The sound -------------------------------------------------------------------------------------------------------

// quartz's MPEG Audio Decoder into the DirectSound Renderer: the first audio stream, decoded ahead by a worker from its
// own reader into a queue that the mixer's thread only copies from (no file reads or decoding on the audio thread).
// The worker starts with the graph (SetImage), so the queue is full by Play.
struct MovieOut::Audio {
    static constexpr int kChunk = 4096;  // frames a decode step adds

    // FFmpeg's fixed-point MP2 decoder (cmake/ffmpeg.cmake: MPEG program stream demuxer, MPEG audio parser): 16-bit
    // samples, as quartz's decoder hands the DirectSound Renderer 16-bit PCM (AudioBits 16, movie.md 8).
    // partial: FFmpeg's Layer II synthesis stands for quartz's, which was not read (movie.md 11.6). Without FFmpeg in
    // the build: pl_mpeg's decoder, whose Layer II dequantisation divides by levels + 1 where ISO 11172-3 divides by
    // levels (read_samples' 65536 / (adj + 1)) and whose output divisor is 65/64 of 2^30: against FFmpeg's decoder
    // Printemps' sound comes out 0.73 dB low with an error 20 dB under the signal.
    std::unique_ptr<media::AudioDecoder> ffmpeg;
    std::unique_ptr<Demux> demux;  // pl_mpeg's side
    Feed feed;
    plm_audio_t* plm = nullptr;
    std::vector<float> pending;    // pl_mpeg's last frame not yet queued
    size_t pendingAt = 0;
    std::vector<float> mono;

    int rate = 0;
    int64_t silence = 0;  // frames before the first sample: the sound's first time stamp after stream time 0

    std::mutex m;
    std::condition_variable cv;
    std::vector<float> ring;      // two seconds of stereo frames
    size_t head = 0, count = 0;   // in floats
    bool ended = false, stop = false;
    std::atomic<int64_t> underrun{0};  // frames the mixer asked for before the worker had them (played as silence)
    std::thread thread;

    explicit Audio(const std::shared_ptr<RandomAccessFile>& file) {
        ffmpeg = media::AudioDecoder::open(std::shared_ptr<const RandomAccessFile>(file));
        if (ffmpeg && ffmpeg->channels() >= 1 && ffmpeg->channels() <= 2 && ffmpeg->sampleRate() > 0) {
            rate = ffmpeg->sampleRate();
        } else {
            ffmpeg.reset();
            demux = std::make_unique<Demux>(file);
            feed.demux = demux.get();
            feed.type = PLM_DEMUX_PACKET_AUDIO_1;
            plm_buffer_t* buffer = plm_buffer_create_with_capacity(PLM_BUFFER_DEFAULT_SIZE);
            plm_buffer_set_load_callback(buffer, &Feed::load, &feed);
            plm = plm_audio_create_with_buffer(buffer, 1);  // reads the first frame header
            rate = plm_audio_has_header(plm) ? plm_audio_get_samplerate(plm) : 0;
        }
        if (rate <= 0) return;
        ring.resize(static_cast<size_t>(rate) * 2 * 2);
        // The first second decoded here, as the graph is built (SetImage), so that the queue holds the start of the
        // sound at Play however late the worker first runs (about a millisecond of decoding on a desktop).
        std::vector<float> tmp(static_cast<size_t>(kChunk) * 2);
        while (count < static_cast<size_t>(rate) * 2 && step(tmp)) {
        }
        if (!ended) thread = std::thread([this] { run(); });
    }
    ~Audio() {
        shutdown();
        if (plm) plm_audio_destroy(plm);
    }
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    // The worker stopped and joined (the game's thread, before the mixer lets go of the stream).
    void shutdown() {
        {
            std::lock_guard lock(m);
            stop = true;
        }
        cv.notify_all();
        if (thread.joinable()) thread.join();
    }

    // Up to n decoded stereo frames into out; 0 at the end.
    int decode(float* out, int n) {
        if (ffmpeg) {
            if (ffmpeg->channels() == 2) return ffmpeg->read(out, n);
            // guess: a mono stream on both sides (quartz's decoder outputs stereo by default, movie.md 8; every
            // Flowers movie is stereo, movie.md 12).
            mono.resize(static_cast<size_t>(n));
            const int got = ffmpeg->read(mono.data(), n);
            for (int k = 0; k < got; ++k) out[2 * k] = out[2 * k + 1] = mono[static_cast<size_t>(k)];
            return got;
        }
        int done = 0;
        while (done < n) {
            if (pendingAt >= pending.size()) {
                plm_samples_t* s = plm_audio_decode(plm);
                if (!s) break;
                pending.assign(s->interleaved, s->interleaved + s->count * 2);
                pendingAt = 0;
            }
            const size_t take = std::min((pending.size() - pendingAt) / 2, static_cast<size_t>(n - done));
            // No sample passes the 16-bit range quartz's decoder outputs, which these streams' own peaks do (up to
            // +2 dB in Printemps'). inferred: it saturates there (its output stage was not read).
            for (size_t k = 0; k < take * 2; ++k)
                out[static_cast<size_t>(done) * 2 + k] = std::clamp(pending[pendingAt + k], -1.0f, 32767.0f / 32768.0f);
            pendingAt += take * 2;
            done += static_cast<int>(take);
        }
        return done;
    }

    // One decode step into the queue; false at the end of the sound.
    bool step(std::vector<float>& tmp) {
        int got = 0;
        try {
            got = decode(tmp.data(), kChunk);
        } catch (const std::exception&) {
            got = 0;  // a read error ends the sound (AsyncStream's Read, M:0x10001180)
        }
        std::lock_guard lock(m);
        if (got <= 0) {
            ended = true;
            return false;
        }
        size_t at = (head + count) % ring.size();
        for (size_t k = 0; k < static_cast<size_t>(got) * 2; ++k) {
            ring[at] = tmp[k];
            if (++at == ring.size()) at = 0;
        }
        count += static_cast<size_t>(got) * 2;
        return true;
    }

    void run() {
        std::vector<float> tmp(static_cast<size_t>(kChunk) * 2);
        for (;;) {
            {
                std::unique_lock lock(m);
                cv.wait(lock, [&] { return stop || ring.size() - count >= tmp.size(); });
                if (stop) return;
            }
            if (!step(tmp)) return;
        }
    }

    // The mixer's thread: what the worker has queued. Short of it before the end, silence (counted in `underrun`)
    // so that the sound keeps its place on the clock.
    int pull(float* out, int frames) {
        int done = 0;
        if (silence > 0) {
            const int n = static_cast<int>(std::min<int64_t>(silence, frames));
            std::fill(out, out + n * 2, 0.0f);
            silence -= n;
            done = n;
        }
        bool last = false;
        {
            std::lock_guard lock(m);
            const size_t take = std::min(count / 2, static_cast<size_t>(frames - done)) * 2;
            for (size_t k = 0; k < take; ++k) {
                out[static_cast<size_t>(done) * 2 + k] = ring[head];
                if (++head == ring.size()) head = 0;
            }
            count -= take;
            done += static_cast<int>(take / 2);
            last = ended && count == 0;
        }
        cv.notify_one();
        if (done < frames && !last) {
            std::fill(out + done * 2, out + frames * 2, 0.0f);
            underrun += frames - done;
            done = frames;
        }
        return done;
    }
};

// --- MovieOut --------------------------------------------------------------------------------------------------------

MovieOut::MovieOut(const ig::GameFiles& files, audio::Mixer* mixer) : files_(files), mixer_(mixer) {}

MovieOut::~MovieOut() { stop(); }

void MovieOut::stop() {
    close();
    dropTexture();
}

void MovieOut::dropTexture() {
    const uint64_t version = texture_.version + 1;
    texture_ = MovieTexture();
    texture_.version = version;
    texturePending_ = false;
}

void MovieOut::say(const std::string& m) {
    if (log_) log_(m);
}

void MovieOut::skip(double ms) {
    if (running_ && ms > 0) start_ -= ms;
}

double MovieOut::due(int64_t k) const {
    // Picture k's time stamp: the first one's, then 1 / fps each (every GOP's temporal references run 0..k-1, the
    // first GOP is closed and starts with its I picture: the pictures are contiguous from the first time stamp, and
    // those without one fall on the same grid, movie.md 12). fitted (strmbase's CBaseVideoRenderer::
    // ShouldDrawSampleNow, M:0x10009700, matched by its constants): a start time of 8 ms or more is moved 8 ms
    // earlier (CMP / SUB ECX,0x13880 at M:0x1000971c..0x10009724), and with DoRenderSample this cheap
    // (3 * render time <= frame time, M:0x100098e1..0x100098f0) no picture is dropped; Receive waits for that time.
    // partial: the earlier start of the pictures after a discontinuity (the decoder handling quality,
    // M:0x1000981b..0x10009838, ASAP at M:0x10009994, decaying by 1/8 a picture, M:0x1000985f..0x1000986c) is not
    // modelled: whether quartz flags its first picture after Run or a seek was not read (movie.md open question 9),
    // and with stream time 0 at the first picture's time stamp that picture is due at once anyway.
    const double t = videoStart_ + static_cast<double>(k) / video_->fps;
    return t >= 0.008 ? t - 0.008 : t;
}

void MovieOut::open(const std::string& path) {
    // Movie.dll's SetImage (M:FUN_10002aa0), sent by Himorogi's LoadImageLayer as SetImage(path, 1) for a .mpg
    // (H:0x10005e99..0x10005ea5). The graph: OpenStream(path, 1) (M:0x10002bf1..0x10002bfe) under an async reader with
    // MEDIATYPE_Stream / MPEG1System, then IGraphBuilder::Render of its pin (M:0x10003016..0x10003024), which builds
    // the picture path into the TextureRenderer and the sound path into the default audio renderer. The renderer's
    // SetMediaType runs inside it and makes the layer a texture of the picture's size (M:0x1000362c..0x1000364b).
    // Sub-state 0 then fills it with 0 (FillRectLayer): black until the first picture.
    dropTexture();
    shown_ = -1;
    path_ = path;
    duration_ = 0;  // no graph: GetDuration's 0.0 (M:0x10003b0c)
    if (path.empty()) {
        // A movie number other than 1 and 2: Script.dll sends no LoadImageLayer (movie.md 10.2).
        say("movie: no file for this movie number (no graph)");
        return;
    }
    const size_t dot = path.rfind('.');
    std::string ext = dot == std::string::npos ? std::string() : path.substr(dot);
    for (char& c : ext) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (ext != ".mpg") {
        // partial: SetImage's other subtypes (.mpa .mpv .dat .avi .mov .wav, M:0x10002c3d..0x10002dd5) render what
        // the system has filters for; no Flowers script names one. Here: no graph.
        say("movie " + path + ": only MPEG-1 system streams (.mpg) are played");
        return;
    }
    std::shared_ptr<RandomAccessFile> file = files_.open(path);
    if (!file) {
        // OpenStream failed: "file open failed", no graph (M:0x10002c33).
        say("movie " + path + " not found");
        return;
    }
    try {
        auto video = std::make_unique<Video>(file);
        if (!video->start()) {
            say("movie " + path + ": no MPEG-1 video stream could be read");
            return;
        }
        // guess: stream time 0 is the earliest first time stamp of the two streams (in these files the picture's and
        // the sound's, 0.87..1.16 s after the first pack's SCR, movie.md 7.3): quartz's splitter's time origin was
        // not read (open question 1); if it were the SCR, the PC would show that long of black before the picture.
        const Stamps st = firstStamps(file);
        origin_ = st.video >= 0 && st.audio >= 0 ? std::min(st.video, st.audio) : st.video >= 0 ? st.video : std::max(st.audio, 0.0);
        videoStart_ = st.video >= 0 ? st.video - origin_ : 0;
        soundStart_ = st.audio >= 0 ? st.audio - origin_ : -1;
        // What "GetDuration" returns (M:0x10003b09): the graph's IMediaPosition::get_Duration chopped to whole
        // seconds (FISTP with RC 0xc00, M:0x10003b2a..0x10003b40). inferred: the duration quartz's MPEG-1 splitter
        // gives (its code was not read) is the stream's time from stream time 0 to its last time stamp. Script.dll
        // stores the number and never reads it (movie.md 7.5).
        const double last = lastStamp(*file);
        duration_ = last > origin_ ? static_cast<uint32_t>(last - origin_) : 0;
        texture_.graph = true;
        texture_.width = video->width;
        texture_.height = video->height;
        video_ = std::move(video);
    } catch (const std::exception& e) {
        say("movie " + path + ": " + e.what());
        video_.reset();
        duration_ = 0;
        return;
    }
    // Render also builds the sound's path (the MPEG Audio Decoder into the DirectSound Renderer, M:0x10003016): its
    // decoder starts here, so that the sound is ready at Play.
    if (!mixer_ || soundStart_ < 0) return;
    try {
        auto sound = std::make_shared<Audio>(file);
        if (sound->rate > 0) audio_ = std::move(sound);
        else say("movie " + path + ": its sound cannot be decoded");
    } catch (const std::exception& e) {
        say("movie " + path + ": the sound does not play: " + e.what());
    }
}

void MovieOut::play(ig::Game& game) {
    // Play: IMediaControl::Run (M:0x10003955), and in the same frame SetPosition(0), a seek to 0 on the running graph
    // (M:0x10003bcb; inferred: a flush and a restart at 0). Stream time 0 is taken as this frame's time.
    // partial: the graph manager's start delay on Run and the seek's flush (movie.md open question 6) are not
    // modelled.
    running_ = true;
    start_ = static_cast<double>(game.now());
    if (video_) {
        char line[200];
        std::snprintf(line, sizeof line, "movie %s: playing from game time %u ms, %dx%d at %.3f fps, GetDuration %u s", path_.c_str(),
                      game.now(), video_->width, video_->height, video_->fps, duration_);
        say(line);
    }
    if (!video_ || !mixer_ || !audio_) return;
    // The sound: quartz's MPEG Audio Decoder (merit 0x03680001, Q:0x10003260; 16-bit stereo at the stream's rate,
    // its registry defaults Q:0x10070d1a..0x10070e55) into the DirectSound Renderer at volume 0, no attenuation: on
    // the Render path nothing calls IBasicAudio (put_Volume only in the RenderFile fallback, M:0x10003034..0x10003057)
    // and no module calls a volume API, so the game's volume settings do not reach it (movie.md 8). On the Movie bus
    // at 1, the user's own level for the bus aside.
    std::shared_ptr<Audio> sound = audio_;
    sound->silence = static_cast<int64_t>(std::llround(soundStart_ * sound->rate));
    mixer_->playStream(audio::Mixer::Bus::Movie, 0, sound->rate, [sound](float* out, int n) { return sound->pull(out, n); }, 1.0f);
    sound_ = true;
}

void MovieOut::halt() {
    // Stop: IMediaControl::Stop (M:0x1000398a). The graph stops, the DirectSound Renderer stops its buffer (inferred:
    // at once, no fade) and the texture keeps the last picture copied, which the next frame draws once more and the
    // transition's snapshot takes (movie.md 7.6, 10.1).
    running_ = false;
    stopped_ = true;
    if (sound_ && mixer_) mixer_->stop(audio::Mixer::Bus::Movie, 0);
    sound_ = false;
    if (audio_) {
        audio_->shutdown();
        if (const int64_t n = audio_->underrun.load(); n > 0)
            say("movie " + path_ + ": the sound's decoder fell behind the mixer by " + std::to_string(n) + " frames");
    }
}

void MovieOut::close() {
    // DestroyLayer: the layer's Release (M:0x100037a0): Stop again, then the graph torn down (M:FUN_100029e0) and the
    // texture freed. The frame whose logic destroyed it drew it first (sub-state 3 draws the last picture once more and
    // the transition's snapshot takes it, movie.md 10.1), and that frame is rendered after its logic: the texture goes
    // when the next frame starts.
    if (running_ || sound_) halt();
    if (audio_) audio_->shutdown();
    audio_.reset();
    video_.reset();
    texturePending_ = true;
    loaded_ = running_ = stopped_ = finished_ = false;
    shown_ = -1;
    duration_ = 0;
    path_.clear();
}

void MovieOut::afterFrame(ig::Game& game) {
    ig::MovieState& mv = game.misc.liveMovie();  // op b2's, or Hiver's movie view's
    const bool layer = mv.exists && mv.layer.exists;
    // DestroyLayer (sub-state 3, sh FUN_10011c30; the movie view's sub-state 0xc, sh FUN_1003a5c0), or the state left
    // another way (the exit pass, sh 1000bb0b..1000bb23; the movie view's dtor FUN_10039760).
    if (loaded_ && !layer) close();
    // Sub-state 0 ran (sh FUN_100119e0; the movie view's sub-state 10, sh FUN_1003a3e0): CreateLayer(L"Movie", 0, 0,
    // 32, 32), LoadImageLayer (SetImage), FillRectLayer 0, hidden; no Play yet.
    if (!loaded_ && layer && !mv.playing) {
        loaded_ = true;
        open(mv.layer.image);
        mv.graphDuration = duration_;  // what the layer's GetDuration returns from now on (sub-state 1 stores it)
    }
    // Sub-state 1 (sh FUN_10011a90; the movie view's 0xb, FUN_1003a540): Play, SetPosition(0), GetDuration, shown.
    if (loaded_ && mv.playing && !running_ && !stopped_) play(game);
    // Sub-state 2's Stop (the seen-flag skip or IsComplete, sh FUN_10011b00), or the exit pass's.
    if (running_ && !mv.playing) halt();
}

void MovieOut::beforeFrame(ig::Game& game) {
    if (texturePending_) dropTexture();
    if (!running_) return;
    ig::MovieState& mv = game.misc.liveMovie();
    const double s = (static_cast<double>(game.now()) - start_) / 1000.0;  // stream time
    // GetPosition (IMediaPosition::get_CurrentPosition, whole seconds truncated, M:0x10003b8b..0x10003ba1) into the
    // object's +8 each frame of sub-state 2; nothing reads it (movie.md 7.5). inferred: the graph's current position
    // is its stream time (the seek of SetPosition(0) made Play's frame time 0); 0.0 without a graph (M:0x10003b6d).
    mv.position = video_ && s > 0 ? static_cast<uint32_t>(s) : 0;
    if (!video_) {
        // No graph: on the PC IsComplete stays 0 (its latch was never set) and the state waits for the seen-flag skip,
        // for ever for a movie not yet seen (movie.md 7.4, 10.2). Nyanroid's choice: the movie ends at once (the
        // reason is in the log), as other engines' sessions end a movie they cannot play.
        if (!finished_) {
            finished_ = true;
            game.misc.movieFinished(game);
        }
        return;
    }
    Video& v = *video_;
    // The picture in the texture when this frame's draw runs: the last one due by now (the draw comes first in
    // UpdateFrame, vm.md 2.1). Each is copied to the texture when due (DoRenderSample under the movie lock,
    // M:0x10003470), nothing happens between pictures (6.4). The worker is waited for: every run the same.
    int64_t want = shown_;
    while (due(want + 1) <= s) ++want;
    std::vector<uint8_t> got;
    int64_t at = shown_;
    bool ended = false;
    int64_t total = 0;
    double soundSeconds = 0;
    bool hasSound = false;
    {
        std::unique_lock lock(v.m);
        for (;;) {
            while (!v.ready.empty() && v.ready.front().index <= want) {
                if (!got.empty()) v.spare.push_back(std::move(got));
                got = std::move(v.ready.front().rgba);
                at = v.ready.front().index;
                v.ready.pop_front();
                v.cv.notify_all();
            }
            // Done when the picture wanted is in hand and the worker is past it (so that whether it was the last is
            // known, below), or the stream has ended.
            if (at >= want && !v.ready.empty()) break;
            if (v.end && v.ready.empty()) break;
            v.cv.wait(lock);
        }
        if (!got.empty()) {
            texture_.rgba.swap(got);
            if (!got.empty()) v.spare.push_back(std::move(got));
        }
        ended = v.end && v.ready.empty();
        total = v.total;
        soundSeconds = v.soundSeconds;
        hasSound = v.hasSound;
    }
    if (at != shown_) {
        shown_ = at;
        ++texture_.version;
    }
    if (finished_ || !ended) return;
    // IsComplete (M:FUN_10003260): one graph event a call, EC_COMPLETE latches 1 (M:0x10003290..0x10003298). The graph
    // passes EC_COMPLETE on once both renderers have sent theirs (inferred: DirectShow's documented rule):
    // - the TextureRenderer's when its last picture has been drawn: SendEndOfStream (M:0x1000a840) notifies at once
    //   when the last picture's end is under 50 ms away (CMP EAX,0x32, M:0x1000a899), and drawn 8 ms early it is
    //   1 / fps + 8 ms away (fitted: strmbase's Receive sends it after rendering);
    // - the DirectSound Renderer's when the sound has played out (inferred, not read in quartz): the sound's first
    //   time stamp plus its frames' length; in these files 0..17 ms after the last picture's end (movie.md 12).
    // Nothing else is in the queue (inferred), so IsComplete turns 1 at the first poll after that.
    double end = total > 0 ? due(total - 1) : 0;
    if (hasSound) end = std::max(end, std::max(soundStart_, 0.0) + soundSeconds);
    if (s >= end) {
        finished_ = true;
        game.misc.movieFinished(game);
        char line[200];
        std::snprintf(line, sizeof line, "movie %s: complete at %.3f s, game time %u ms (%lld pictures, the last due at %.3f s; sound %.3f s)",
                      path_.c_str(), s, game.now(), static_cast<long long>(total), total > 0 ? due(total - 1) : 0.0,
                      hasSound ? std::max(soundStart_, 0.0) + soundSeconds : 0.0);
        say(line);
    }
}

}  // namespace nyan::render::igr

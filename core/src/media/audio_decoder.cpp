#include "nyan/media/audio_decoder.hpp"

#include <algorithm>
#include <cstring>
#include <exception>
#include <vector>

#ifdef NYAN_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}
#endif

namespace nyan::media {

#ifndef NYAN_HAVE_FFMPEG

struct AudioDecoder::Impl {};

std::unique_ptr<AudioDecoder> AudioDecoder::open(std::shared_ptr<const Bytes>) {
    return nullptr;
}
std::unique_ptr<AudioDecoder> AudioDecoder::open(std::shared_ptr<const RandomAccessFile>) {
    return nullptr;
}
AudioDecoder::~AudioDecoder() = default;
int AudioDecoder::read(float*, int) {
    return 0;
}
bool AudioDecoder::seek(int64_t) {
    return false;
}

#else

namespace {
constexpr int kIoBuffer = 32 * 1024;
}

struct AudioDecoder::Impl {
    std::shared_ptr<const Bytes> data;            // the file in memory,
    std::shared_ptr<const RandomAccessFile> file;  // or read as the decoder goes
    uint64_t size = 0, pos = 0;
    AVIOContext* io = nullptr;
    AVFormatContext* fmt = nullptr;
    AVCodecContext* ctx = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* pkt = nullptr;
    int stream = -1, channels = 0;
    bool drained = false, ended = false;
    std::vector<float> buf;  // the decoded frames not yet read (interleaved)
    size_t at = 0;           // frames of buf already read
    int64_t bufStart = 0;    // the frame buf starts at
    int64_t next = 0;        // where the next decoded frame starts (when it has no time)
    int64_t skipTo = -1;     // after a seek: the frames before this are dropped

    ~Impl() {
        av_packet_free(&pkt);
        av_frame_free(&frame);
        avcodec_free_context(&ctx);
        if (fmt) avformat_close_input(&fmt);
        if (io) {
            av_freep(&io->buffer);
            avio_context_free(&io);
        }
    }

    static int readIo(void* opaque, uint8_t* out, int size) {
        auto* d = static_cast<Impl*>(opaque);
        if (d->pos >= d->size) return AVERROR_EOF;
        size_t n = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(size), d->size - d->pos));
        if (d->file) {
            try {
                d->file->readAt(d->pos, out, n);
            } catch (const std::exception&) {
                return AVERROR(EIO);
            }
        } else {
            std::memcpy(out, d->data->data() + d->pos, n);
        }
        d->pos += n;
        return static_cast<int>(n);
    }

    static int64_t seekIo(void* opaque, int64_t offset, int whence) {
        auto* d = static_cast<Impl*>(opaque);
        auto total = static_cast<int64_t>(d->size);
        if (whence & AVSEEK_SIZE) return total;
        int64_t to;
        switch (whence & ~AVSEEK_FORCE) {
        case SEEK_SET: to = offset; break;
        case SEEK_CUR: to = static_cast<int64_t>(d->pos) + offset; break;
        case SEEK_END: to = total + offset; break;
        default: return -1;
        }
        if (to < 0 || to > total) return -1;
        d->pos = static_cast<uint64_t>(to);
        return to;
    }

    // The next decoded frame of sound into buf; false at the end.
    bool more() {
        while (true) {
            int r = avcodec_receive_frame(ctx, frame);
            if (r == 0) {
                int n = frame->nb_samples, ch = frame->ch_layout.nb_channels;
                int64_t start = next;
                if (frame->pts != AV_NOPTS_VALUE) {
                    AVRational tb = fmt->streams[stream]->time_base;
                    start = av_rescale_q(frame->pts, tb, AVRational{1, ctx->sample_rate});
                }
                next = start + n;
                auto sfmt = static_cast<AVSampleFormat>(frame->format);
                bool planar = av_sample_fmt_is_planar(sfmt);
                auto packed = av_get_packed_sample_fmt(sfmt);
                buf.assign(static_cast<size_t>(n) * static_cast<size_t>(channels), 0.0f);
                for (int c = 0; c < channels; ++c) {
                    int sc = std::min(c, ch - 1);
                    const uint8_t* p = planar ? frame->extended_data[sc] : frame->extended_data[0];
                    for (int i = 0; i < n; ++i) {
                        size_t idx = planar ? static_cast<size_t>(i) : static_cast<size_t>(i) * static_cast<size_t>(ch) + static_cast<size_t>(sc);
                        float v = 0.0f;
                        switch (packed) {
                        case AV_SAMPLE_FMT_FLT: v = reinterpret_cast<const float*>(p)[idx]; break;
                        case AV_SAMPLE_FMT_DBL: v = static_cast<float>(reinterpret_cast<const double*>(p)[idx]); break;
                        case AV_SAMPLE_FMT_S16: v = reinterpret_cast<const int16_t*>(p)[idx] / 32768.0f; break;
                        case AV_SAMPLE_FMT_S32: v = static_cast<float>(reinterpret_cast<const int32_t*>(p)[idx]) / 2147483648.0f; break;
                        case AV_SAMPLE_FMT_U8: v = (p[idx] - 128) / 128.0f; break;
                        default: break;
                        }
                        buf[static_cast<size_t>(i) * static_cast<size_t>(channels) + static_cast<size_t>(c)] = v;
                    }
                }
                bufStart = start;
                at = 0;
                if (skipTo >= 0) {
                    if (start + n <= skipTo) continue;  // wholly before the seek's frame
                    if (skipTo > start) at = static_cast<size_t>(skipTo - start);
                    skipTo = -1;
                }
                return true;
            }
            if (r != AVERROR(EAGAIN) || drained) return false;
            r = av_read_frame(fmt, pkt);
            if (r < 0) {
                avcodec_send_packet(ctx, nullptr);
                drained = true;
                continue;
            }
            if (pkt->stream_index == stream) avcodec_send_packet(ctx, pkt);
            av_packet_unref(pkt);
        }
    }
};

std::unique_ptr<AudioDecoder> AudioDecoder::open(std::shared_ptr<const Bytes> data) {
    if (!data || data->empty()) return nullptr;
    auto m = std::make_unique<Impl>();
    m->size = data->size();
    m->data = std::move(data);
    return start(std::move(m));
}

std::unique_ptr<AudioDecoder> AudioDecoder::open(std::shared_ptr<const RandomAccessFile> file) {
    if (!file || file->size() == 0) return nullptr;
    auto m = std::make_unique<Impl>();
    m->size = file->size();
    m->file = std::move(file);
    return start(std::move(m));
}

std::unique_ptr<AudioDecoder> AudioDecoder::start(std::unique_ptr<Impl> impl) {
    av_log_set_level(AV_LOG_ERROR);
    std::unique_ptr<AudioDecoder> d(new AudioDecoder());
    d->impl_ = std::move(impl);
    Impl& m = *d->impl_;
    auto* buffer = static_cast<uint8_t*>(av_malloc(kIoBuffer));
    if (!buffer) return nullptr;
    m.io = avio_alloc_context(buffer, kIoBuffer, 0, &m, &Impl::readIo, nullptr, &Impl::seekIo);
    if (!m.io) {
        av_free(buffer);
        return nullptr;
    }
    m.fmt = avformat_alloc_context();
    if (!m.fmt) return nullptr;
    m.fmt->pb = m.io;
    m.fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
    // A stream whose codec the demuxer cannot tell (an MPEG program stream's video: request_probe) is probed from
    // its packets; this build has none of the demuxers that probing can name a codec with, so it always ends
    // without one. FFmpeg's default keeps up to 2500 packets in a buffer grown one packet at a time, which costs
    // seconds on Android's allocator (Flowers' movies: about 4 s per open on a tablet); one packet ends it the same.
    m.fmt->max_probe_packets = 1;
    if (avformat_open_input(&m.fmt, nullptr, nullptr, nullptr) < 0) {
        m.fmt = nullptr;  // freed by avformat_open_input on failure
        return nullptr;
    }
    if (avformat_find_stream_info(m.fmt, nullptr) < 0) return nullptr;
    m.stream = av_find_best_stream(m.fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (m.stream < 0) return nullptr;
    for (unsigned i = 0; i < m.fmt->nb_streams; ++i) {
        if (static_cast<int>(i) != m.stream) m.fmt->streams[i]->discard = AVDISCARD_ALL;
    }
    AVStream* s = m.fmt->streams[m.stream];
    const AVCodec* codec = avcodec_find_decoder(s->codecpar->codec_id);
    if (!codec) return nullptr;
    m.ctx = avcodec_alloc_context3(codec);
    if (!m.ctx || avcodec_parameters_to_context(m.ctx, s->codecpar) < 0 || avcodec_open2(m.ctx, codec, nullptr) < 0) return nullptr;
    m.frame = av_frame_alloc();
    m.pkt = av_packet_alloc();
    if (!m.frame || !m.pkt) return nullptr;
    d->sampleRate_ = m.ctx->sample_rate;
    d->channels_ = m.channels = std::clamp(m.ctx->ch_layout.nb_channels, 1, 8);
    if (d->sampleRate_ <= 0) return nullptr;
    if (s->duration > 0 && s->duration != AV_NOPTS_VALUE)
        d->frames_ = av_rescale_q(s->duration, s->time_base, AVRational{1, d->sampleRate_});
    else if (m.fmt->duration > 0)
        d->frames_ = av_rescale(m.fmt->duration, d->sampleRate_, AV_TIME_BASE);
    return d;
}

AudioDecoder::~AudioDecoder() = default;

int AudioDecoder::read(float* out, int frames) {
    Impl& m = *impl_;
    int written = 0;
    size_t ch = static_cast<size_t>(m.channels);
    while (written < frames && !m.ended) {
        size_t have = m.buf.size() / ch;
        if (m.at >= have) {
            if (!m.more()) {
                m.ended = true;
                break;
            }
            continue;
        }
        size_t n = std::min(have - m.at, static_cast<size_t>(frames - written));
        std::memcpy(out + static_cast<size_t>(written) * ch, &m.buf[m.at * ch], n * ch * sizeof(float));
        m.at += n;
        written += static_cast<int>(n);
    }
    return written;
}

bool AudioDecoder::seek(int64_t at) {
    Impl& m = *impl_;
    if (at < 0) return false;
    // Within the frame already decoded: no demuxer seek.
    size_t have = m.buf.size() / static_cast<size_t>(m.channels);
    if (!m.ended && at >= m.bufStart && at < m.bufStart + static_cast<int64_t>(have)) {
        m.at = static_cast<size_t>(at - m.bufStart);
        return true;
    }
    AVRational tb = m.fmt->streams[m.stream]->time_base;
    int64_t ts = av_rescale_q(at, AVRational{1, sampleRate_}, tb);
    if (av_seek_frame(m.fmt, m.stream, ts, AVSEEK_FLAG_BACKWARD) < 0) {
        // From the start, decoding forward.
        if (av_seek_frame(m.fmt, m.stream, 0, AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_BYTE) < 0) return false;
        m.next = 0;
    }
    avcodec_flush_buffers(m.ctx);
    m.buf.clear();
    m.at = 0;
    m.drained = m.ended = false;
    m.skipTo = at;
    return true;
}

#endif

}  // namespace nyan::media

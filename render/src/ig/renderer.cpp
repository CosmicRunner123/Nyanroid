#include "ig/renderer.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <deque>
#include <list>
#include <mutex>
#include <thread>
#include <unordered_set>

#include "nyan/common/error.hpp"
#include "nyan/ig/image.hpp"

namespace nyan::render::igr {

namespace {

using ig::DrawOp;
using ig::LayerSource;

// Positions are back-buffer pixels, y down; the back buffer keeps the frame's top row at texture row 0, as every
// texture here does (pictures, text, the snapshot and captures are all uploaded or copied top row first).
const char* kVs = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
uniform vec2 uSize;
out vec2 vUv;
void main() {
    gl_Position = vec4(aPos.x / uSize.x * 2.0 - 1.0, aPos.y / uSize.y * 2.0 - 1.0, 0.0, 1.0);
    vUv = aUv;
}
)";

// Texture stage 0 as D3D9Layer sets it (L:0x10001d34..0x10001d9e): colour and alpha both TEXTURE MODULATE
// DIFFUSE, the diffuse being (alpha byte, 255, 255, 255) since nothing changes a layer's colour +0x94
// (draw-layer.md 3). uMode 0: an RGBA texture; 1: a text layer's texels, A8R8G8B8 dwords uploaded as bytes
// (B, G, R, A); 2: no texture, `uSolid` in its place (a FillRectLayer texture, which is one colour everywhere).
const char* kFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
uniform int uMode;
uniform vec4 uSolid;
uniform float uAlpha;
out vec4 oColor;
void main() {
    vec4 c = uMode == 2 ? uSolid : texture(uTex, vUv);
    if (uMode == 1) c = c.bgra;
    oColor = c * vec4(1.0, 1.0, 1.0, uAlpha);
}
)";

const char* kPresentVs = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
out vec2 vUv;
void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    vUv = aUv;
}
)";

const char* kPresentFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
uniform sampler2D uTex;
out vec4 oColor;
void main() {
    oColor = vec4(texture(uTex, vUv).rgb, 1.0);
}
)";

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetShaderInfoLog(s, sizeof buf, nullptr, buf);
        glDeleteShader(s);
        fail(std::string("Innocent Grey shader compile failed: ") + buf);
    }
    return s;
}

GLuint link(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[1024];
        glGetProgramInfoLog(p, sizeof buf, nullptr, buf);
        glDeleteProgram(p);
        fail(std::string("Innocent Grey shader link failed: ") + buf);
    }
    return p;
}

// The texture size D3D9Layer gives an image (Texture::Create L:0x100027b0, CreateTextureFromImageInfo
// L:0x10003991..0x100039bc): per axis the smallest power of two at or above it, from 1.
int powerOfTwo(int n) {
    int p = 1;
    while (p < n && p < (1 << 30)) p <<= 1;
    return p;
}

// Whether decodeImage's picture becomes a texture without an alpha channel (X8R8G8B8, or L8), whose texels,
// the never-written padding included, sample alpha 1.0 (draw-layer.md 6.5, 6.6, 6.9). The format names are
// core/src/ig/image.cpp's.
bool opaqueFormat(const std::string& format) {
    return format == "BMP 32" || format == "PNG RGB" || format == "PNG grey";
}

struct Vertex {
    float x, y, u, v;
};

// A picture read and decoded as its first draw would (Texture::CreateFromFile, below): the image, or what went wrong.
struct Decoded {
    bool missing = false;    // the file did not open
    std::string error;       // non-empty: it does not decode
    ig::Image img;
    size_t bytes() const { return img.rgba.size(); }
};

Decoded decodePicture(const ig::GameFiles& files, const std::string& path) {
    Decoded d;
    auto file = files.open(path);
    if (!file) {
        d.missing = true;
        return d;
    }
    try {
        d.img = ig::decodeImage(file->readAll());
    } catch (const std::exception& e) {
        d.error = e.what();
        if (d.error.empty()) d.error = "?";
    }
    return d;
}

}  // namespace

// Worker threads reading and decoding pictures ahead of their first draw: for a frame's new pictures all at once
// (a scene change brings several), and for those the session expects soon (Renderer::prefetch). Only pictures the
// archives hold (GameFiles::open is safe on any thread for them). Decoded pictures not yet drawn are kept up to a
// budget, the oldest let go first.
struct Renderer::Loader {
    enum class State { Queued, Decoding, Ready };
    struct Item {
        State state = State::Queued;
        std::shared_ptr<Decoded> result;
        std::list<std::string>::iterator lru;  // with Ready
    };
    const ig::GameFiles& files;
    std::mutex m;
    std::condition_variable cv;
    std::unordered_map<std::string, Item> items;
    std::deque<std::string> urgent, ahead;  // a frame's pictures first, then the read-ahead's
    std::list<std::string> order;           // Ready, oldest first
    size_t held = 0;
    static constexpr size_t kBudget = size_t{64} << 20;
    static constexpr size_t kAheadMax = 32;
    bool stop = false;
    std::vector<std::thread> threads;

    explicit Loader(const ig::GameFiles& f) : files(f) {
        const unsigned n = std::clamp(std::thread::hardware_concurrency() / 2, 1u, 3u);
        for (unsigned i = 0; i < n; ++i) threads.emplace_back([this] { run(); });
    }
    ~Loader() {
        {
            std::lock_guard lock(m);
            stop = true;
        }
        cv.notify_all();
        for (auto& t : threads) t.join();
    }

    // Queues `path` (urgent: ahead of the read-ahead's). Already queued as read-ahead and now urgent: moved up.
    void request(const std::string& path, bool now) {
        std::lock_guard lock(m);
        auto it = items.find(path);
        if (it != items.end()) {
            if (now && it->second.state == State::Queued) {
                auto a = std::find(ahead.begin(), ahead.end(), path);
                if (a != ahead.end()) {
                    ahead.erase(a);
                    urgent.push_back(path);
                }
            }
            return;
        }
        if (!now && ahead.size() >= kAheadMax) return;
        items[path];
        (now ? urgent : ahead).push_back(path);
        cv.notify_all();
    }

    // Whether it is read and decoded; the picture decoded longest ago that nothing has taken.
    bool ready(const std::string& path) {
        std::lock_guard lock(m);
        const auto it = items.find(path);
        return it != items.end() && it->second.state == State::Ready;
    }
    std::optional<std::string> firstReady() {
        std::lock_guard lock(m);
        return order.empty() ? std::nullopt : std::optional(order.front());
    }

    // The decoded picture, waited for if a worker has it; null if it was never asked for or not yet begun (then
    // taken off the queue: the caller decodes it).
    std::shared_ptr<Decoded> take(const std::string& path) {
        std::unique_lock lock(m);
        auto it = items.find(path);
        if (it == items.end()) return nullptr;
        if (it->second.state == State::Queued) {
            for (auto* q : {&urgent, &ahead}) {
                auto a = std::find(q->begin(), q->end(), path);
                if (a != q->end()) q->erase(a);
            }
            items.erase(it);
            return nullptr;
        }
        // Looked up again after the wait: another worker over the budget may have dropped it meanwhile (then the
        // caller decodes it).
        cv.wait(lock, [&] {
            it = items.find(path);
            return it == items.end() || it->second.state == State::Ready;
        });
        if (it == items.end()) return nullptr;
        std::shared_ptr<Decoded> d = std::move(it->second.result);
        held -= d->bytes();
        order.erase(it->second.lru);
        items.erase(it);
        return d;
    }

    void run() {
        std::unique_lock lock(m);
        for (;;) {
            cv.wait(lock, [&] { return stop || !urgent.empty() || (!ahead.empty() && held < kBudget); });
            if (stop) return;
            std::deque<std::string>& q = urgent.empty() ? ahead : urgent;
            const std::string path = q.front();
            q.pop_front();
            items[path].state = State::Decoding;
            lock.unlock();
            auto d = std::make_shared<Decoded>(decodePicture(files, path));
            lock.lock();
            Item& item = items[path];
            item.state = State::Ready;
            item.result = d;
            held += d->bytes();
            item.lru = order.insert(order.end(), path);
            // Over the budget: the oldest read-ahead goes (a later draw decodes it again).
            while (held > kBudget && order.front() != path) {
                auto old = items.find(order.front());
                held -= old->second.result->bytes();
                order.pop_front();
                items.erase(old);
            }
            cv.notify_all();
        }
    }
};

Renderer::Loader& Renderer::loader() {
    if (!loader_) loader_ = std::make_unique<Loader>(files_);
    return *loader_;
}

void Renderer::prefetch(const std::string& path) {
    if (pictures_.count(path) || !files_.locate(path)) return;
    loader().request(path, false);
}

std::pair<double, int> Renderer::takeLoadTime() {
    const std::pair<double, int> r{loadMs_, loads_};
    loadMs_ = 0;
    loads_ = 0;
    return r;
}

MappedRect mappedRect(int width, int height, int enlargeMode) {
    // H:FUN_100041d0's full-screen branch: the jump table H:0x100044a0 on enlarge mode + 1 (0x100042d2..0x100042df),
    // in unsigned 32-bit arithmetic with the client size the window was made with (cw x ch = 1280 x 720) and the
    // display's W x H:
    // - 1 (the exes' SetEnlargeMode(1); H:0x10004344..0x10004390): if H*cw <= W*ch, left = (W - H*cw/ch) >> 1 and
    //   the rect (left, 0, W - left, H) (pillarbox); else top = (H - W*ch/cw) >> 1 and (0, top, W, H - top)
    //   (letterbox). Its size is W - 2*left (or H - 2*top).
    // - 3 (the config's stretch, Script.dll Hiver 0x100068c2..0x100068d6) and -1 (H:0x100042e6..0x1000430a):
    //   (0, 0, W, H).
    // - 0 (H:0x1000430f..0x1000433f): 1:1 in the middle, left = (W - cw) >> 1, top = (H - ch) >> 1 (logical shifts:
    //   a display smaller than the frame puts it far off), (left, top, left + cw, top + ch).
    // - 2 (H:0x10004392..): the frame covers the display: if H*cw <= W*ch, d = (W*ch/cw - H) >> 1 and
    //   (0, -d, W, H + d); else d = (H*cw/ch - W) >> 1 and (-d, 0, W + d, H).
    // Another value leaves the rect as it was (0x100042d9; SetEnlargeMode takes only 0..3, so none reaches it); here:
    // fitted. Windowed (H:FUN_100041d0's first branch) the window's client is cw x ch and the rect (0, 0, cw, ch)
    // whatever the mode: a host showing that window in a view of another size picks its own fit (IgSession: mode 1).
    MappedRect r;
    if (width <= 0 || height <= 0) return r;
    const uint32_t W = static_cast<uint32_t>(width), H = static_cast<uint32_t>(height);
    const uint32_t cw = kFrameW, ch = kFrameH;
    // Left, top, right, bottom as the DLL's SetRect gets them (two's complement for the negative ones).
    uint32_t l = 0, t = 0, rr = W, b = H;
    switch (enlargeMode) {
    case -1:
    case 3: break;
    case 0:
        l = (W - cw) >> 1;
        t = (H - ch) >> 1;
        rr = l + cw;
        b = t + ch;
        break;
    case 2:
        if (H * cw <= W * ch) {
            const uint32_t d = (W * ch / cw - H) >> 1;
            t = 0u - d;
            b = H + d;
        } else {
            const uint32_t d = (H * cw / ch - W) >> 1;
            l = 0u - d;
            rr = W + d;
        }
        break;
    default:
        if (H * cw <= W * ch) {
            l = (W - H * cw / ch) >> 1;
            rr = W - l;
        } else {
            t = (H - W * ch / cw) >> 1;
            b = H - t;
        }
        break;
    }
    r.left = static_cast<int>(l);
    r.top = static_cast<int>(t);
    r.width = static_cast<int>(rr - l);
    r.height = static_cast<int>(b - t);
    return r;
}

Renderer::Renderer(const ig::GameFiles& files, size_t budgetBytes) : files_(files), budget_(budgetBytes) {
    prog_ = link(kVs, kFs);
    progPresent_ = link(kPresentVs, kPresentFs);
    uSize_ = glGetUniformLocation(prog_, "uSize");
    uMode_ = glGetUniformLocation(prog_, "uMode");
    uSolid_ = glGetUniformLocation(prog_, "uSolid");
    uAlpha_ = glGetUniformLocation(prog_, "uAlpha");
    glUseProgram(prog_);
    glUniform1i(glGetUniformLocation(prog_, "uTex"), 0);
    glUseProgram(progPresent_);
    glUniform1i(glGetUniformLocation(progPresent_, "uTex"), 0);
    glUseProgram(0);

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
    glBindVertexArray(0);

    // BeginDraw's sampler states (H:0x10004c6e..0x10004cdf): MIN and MAG LINEAR, no mipmaps, CLAMP both ways.
    glGenSamplers(1, &sampler_);
    glSamplerParameteri(sampler_, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler_, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(sampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    GLint prev = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev);
    glGenTextures(1, &backTex_);
    glBindTexture(GL_TEXTURE_2D, backTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kFrameW, kFrameH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &backFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, backFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, backTex_, 0);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glGenFramebuffers(1, &scratchFbo_);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prev));
}

Renderer::~Renderer() {
    loader_.reset();
    for (auto& [path, p] : pictures_) release(p.t);
    for (auto& [key, t] : texts_) release(t.t);
    for (auto& t : textPool_) release(t.t);
    for (auto& [id, t] : captures_) release(t);
    release(movieTex_);
    release(snapshot_);
    glDeleteFramebuffers(1, &scratchFbo_);
    glDeleteFramebuffers(1, &backFbo_);
    glDeleteFramebuffers(1, &betweenFbo_);
    glDeleteTextures(1, &betweenTex_);
    glDeleteTextures(1, &backTex_);
    glDeleteSamplers(1, &sampler_);
    glDeleteBuffers(1, &vbo_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(prog_);
    glDeleteProgram(progPresent_);
}

void Renderer::release(Texture& t) {
    if (t.tex) glDeleteTextures(1, &t.tex);
    t = Texture{};
}

void Renderer::warnOnce(const std::string& key, const std::string& message) {
    if (warned_.emplace(key, true).second && log_) log_(message);
}

Renderer::Picture* Renderer::picture(const std::string& path) {
    auto it = pictures_.find(path);
    if (it != pictures_.end()) {
        it->second.used = serial_;
        return &it->second;
    }
    const auto started = std::chrono::steady_clock::now();
    Picture& p = pictures_[path];
    p.used = serial_;
    // Texture::CreateFromFile (L:0x10002d40): OpenStream(path, 1) (the archives, then the game folder), D3DX's
    // decoder (decodeImage follows it), a texture of the power-of-two size with the picture 1:1 at its top left
    // (L:0x10003a9d..0x10003ae2). The padding is never written: taken as zero (draw-layer.md open question 1),
    // which a format without alpha samples as opaque black. Read and decoded by a worker when one has it
    // (Loader); the same bytes either way.
    std::shared_ptr<Decoded> d = loader_ ? loader_->take(path) : nullptr;
    if (!d) d = std::make_shared<Decoded>(decodePicture(files_, path));
    struct Count {
        Renderer& r;
        std::chrono::steady_clock::time_point t;
        ~Count() {
            r.loadMs_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
            ++r.loads_;
        }
    } count{*this, started};
    if (d->missing) {
        warnOnce("missing " + path, "missing picture " + path);
        return &p;
    }
    if (!d->error.empty()) {
        warnOnce("bad " + path, "picture " + path + " does not decode: " + d->error);
        return &p;
    }
    const ig::Image& img = d->img;
    if (!maxTextureSize_) glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize_);
    const int tw = powerOfTwo(img.width), th = powerOfTwo(img.height);
    if (tw > maxTextureSize_ || th > maxTextureSize_) {
        // partial: D3D9Layer halves the size while it is above the device's limit and D3DX's load of the whole
        // picture then fails (draw-layer.md 6.2); here nothing is drawn.
        warnOnce("big " + path, "picture " + path + " needs a " + std::to_string(tw) + "x" + std::to_string(th) +
                                    " texture, above this GPU's " + std::to_string(maxTextureSize_));
        return &p;
    }
    glGenTextures(1, &p.t.tex);
    glBindTexture(GL_TEXTURE_2D, p.t.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    if (tw != img.width || th != img.height) {
        // The padding: texels (0, 0, 0, 1) for a format without alpha, else 0 (cleared whole, the picture over it).
        GLint prev = 0;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev);
        glBindFramebuffer(GL_FRAMEBUFFER, scratchFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p.t.tex, 0);
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0, 0, 0, opaqueFormat(img.format) ? 1.0f : 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prev));
    }
    if (img.width > 0 && img.height > 0) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, img.width, img.height, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    }
    p.t.w = tw;
    p.t.h = th;
    p.ok = true;
    pictureBytes_ += p.t.bytes();
    return &p;
}

bool Renderer::ready(const std::vector<DrawOp>& ops) {
    bool all = true;
    for (const DrawOp& op : ops) {
        if (op.source.kind != LayerSource::Kind::Image || pictures_.count(op.source.path)) continue;
        if (!files_.locate(op.source.path)) return false;  // (the frame that draws it reads it, or finds it missing)
        if (loader().ready(op.source.path)) picture(op.source.path);
        else loader().request(op.source.path, true), all = false;
    }
    return all;
}

void Renderer::uploadAhead() {
    // (Past the budget, the next frame lets the pictures drawn longest ago go: evictPictures.)
    if (!loader_) return;
    if (const std::optional<std::string> path = loader_->firstReady()) picture(*path);
}

void Renderer::preparePictures(const ig::Frame& frame) {
    // Every new picture of the frame handed to the workers at once; then each taken in draw order and uploaded here,
    // before the back buffer is bound, so that no draw waits on a read and the GPU never leaves the frame midway.
    std::vector<const std::string*> fresh;
    for (const DrawOp& op : frame.ops) {
        if (op.source.kind != LayerSource::Kind::Image || pictures_.count(op.source.path)) continue;
        if (std::find_if(fresh.begin(), fresh.end(), [&](const std::string* s) { return *s == op.source.path; }) != fresh.end())
            continue;
        fresh.push_back(&op.source.path);
    }
    if (fresh.size() > 1) {
        for (const std::string* path : fresh) {
            if (files_.locate(*path)) loader().request(*path, true);
        }
    }
    for (const std::string* path : fresh) picture(*path);
}

void Renderer::evictPictures() {
    // Pictures stay as textures until the budget is passed; then the ones drawn longest ago go (not those of
    // this frame). A picture let go is read and decoded again when it is next drawn.
    if (pictureBytes_ <= budget_) return;
    std::vector<std::pair<uint64_t, std::string>> order;
    for (const auto& [path, p] : pictures_) {
        if (p.used < serial_) order.emplace_back(p.used, path);
    }
    std::sort(order.begin(), order.end());
    for (const auto& [used, path] : order) {
        if (pictureBytes_ <= budget_) break;
        auto it = pictures_.find(path);
        pictureBytes_ -= it->second.t.bytes();
        release(it->second.t);
        pictures_.erase(it);
    }
}

Renderer::TextTexture* Renderer::textTexture(const std::shared_ptr<const ig::TextBitmap>& bitmap) {
    const ig::TextBitmap& bm = *bitmap;
    if (bm.textureWidth <= 0 || bm.textureHeight <= 0 ||
        bm.argb.size() != static_cast<size_t>(bm.textureWidth) * static_cast<size_t>(bm.textureHeight) ||
        bm.rows.size() != static_cast<size_t>(bm.textureHeight)) {
        return nullptr;
    }
    auto it = texts_.find(bitmap.get());
    if (it != texts_.end()) {
        // The entry keeps the bitmap it uploaded, so the core copies it before any change (TextLayer's
        // copy-on-write): a bitmap seen before still holds the texels uploaded.
        it->second.used = serial_;
        return &it->second;
    }
    // A new bitmap (a layer's next version, or a new layer): the texture a bitmap of the same size left most
    // recently, uploading only the rows that differ from what it holds; else a new texture.
    TextTexture entry;
    auto best = textPool_.end();
    for (auto p = textPool_.begin(); p != textPool_.end(); ++p) {
        if (p->t.w == bm.textureWidth && p->t.h == bm.textureHeight && (best == textPool_.end() || p->used > best->used)) best = p;
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (best != textPool_.end()) {
        entry = std::move(*best);
        textPool_.erase(best);
        glBindTexture(GL_TEXTURE_2D, entry.t.tex);
        const size_t w = static_cast<size_t>(bm.textureWidth);
        int first = -1, last = -1;
        for (int y = 0; y < bm.textureHeight; ++y) {
            const size_t at = static_cast<size_t>(y) * w;
            if (bm.rows[static_cast<size_t>(y)] == entry.shown->rows[static_cast<size_t>(y)]) continue;
            if (std::memcmp(&bm.argb[at], &entry.shown->argb[at], w * 4) != 0) {
                if (first < 0) first = y;
                last = y;
            }
        }
        if (first >= 0) {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, first, bm.textureWidth, last - first + 1, GL_RGBA, GL_UNSIGNED_BYTE,
                            &bm.argb[static_cast<size_t>(first) * w]);
        }
    } else {
        glGenTextures(1, &entry.t.tex);
        glBindTexture(GL_TEXTURE_2D, entry.t.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bm.textureWidth, bm.textureHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     bm.argb.data());
        entry.t.w = bm.textureWidth;
        entry.t.h = bm.textureHeight;
    }
    entry.shown = bitmap;
    entry.used = serial_;
    return &(texts_[bitmap.get()] = std::move(entry));
}

Renderer::Texture* Renderer::movieTexture() {
    if (!movie_ || !movie_->graph || movie_->width <= 0 || movie_->height <= 0) return nullptr;
    const MovieTexture& m = *movie_;
    // The renderer's SetMediaType (M:0x100035e0): the layer's SetSize(w, |h|), then SetSurfaceType 5, Create(w, h,
    // 7): a MANAGED texture of the desktop format (X8R8G8B8) and the next powers of two (draw-layer.md 7.3),
    // 2048 x 1024 for the 1280 x 720 movies. Here RGBA with alpha 1 everywhere, as X8 samples.
    const int tw = powerOfTwo(m.width), th = powerOfTwo(m.height);
    if (!movieTex_.tex || movieTex_.w != tw || movieTex_.h != th) {
        release(movieTex_);
        glGenTextures(1, &movieTex_.tex);
        glBindTexture(GL_TEXTURE_2D, movieTex_.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        movieTex_.w = tw;
        movieTex_.h = th;
        movieFresh_ = true;
    }
    if (movieFresh_ || movieVersion_ != m.version) {
        if (m.rgba.empty() || movieFresh_) {
            // Sub-state 0's FillRectLayer(layer, 0, 0) (H:0x10006340, L:0x10002f20): every texel of the texture 0,
            // which an X8R8G8B8 texture samples as opaque black. The pictures later cover only the top left.
            GLint prev = 0;
            glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev);
            glBindFramebuffer(GL_FRAMEBUFFER, scratchFbo_);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, movieTex_.tex, 0);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prev));
            movieFresh_ = false;
        }
        if (!m.rgba.empty() && m.rgba.size() >= static_cast<size_t>(m.width) * static_cast<size_t>(m.height) * 4) {
            // DoRenderSample (M:0x10003470): the bottom-up RGB32 sample copied row by row into the locked texture,
            // flipped (M:0x10003565..0x10003592), so the picture stands upright at the top left. MovieTexture's
            // rows are already top first.
            glBindTexture(GL_TEXTURE_2D, movieTex_.tex);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m.width, m.height, GL_RGBA, GL_UNSIGNED_BYTE, m.rgba.data());
        }
        movieVersion_ = m.version;
    }
    return &movieTex_;
}

void Renderer::quad(GLuint tex, int texW, int texH, bool bgra, const float solid[4], int32_t dx, int32_t dy, int32_t dw,
                    int32_t dh, int32_t sx, int32_t sy, int32_t sw, int32_t sh, uint8_t alpha) {
    // L:FUN_100017d0. Corners (L:0x10001842..0x100018db): x0, y0 signed; x1 = dx + dw and y1 = dy + dh in 32 bits,
    // converted as unsigned (FILD, + 2^32 when negative). Vertex order (x0,y0), (x1,y0), (x0,y1), (x1,y1) as a
    // strip: clockwise on screen when x1 > x0 and y1 > y0. D3D9's default CULLMODE CCW drops the mirrored quads
    // (exactly one span negative); a zero span draws nothing (draw-himorogi.md 5.2).
    const auto wrap = [](int32_t a, int32_t b) {
        return static_cast<double>(static_cast<uint32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)));
    };
    double x0 = dx, y0 = dy, x1 = wrap(dx, dw), y1 = wrap(dy, dh);
    if (pose_) x0 = pose_->dx, y0 = pose_->dy, x1 = x0 + pose_->dw, y1 = y0 + pose_->dh;
    if ((x1 - x0) * (y1 - y0) <= 0) return;
    // guess: a corner past 2^31 (dx + dw < 0 with the quad otherwise on screen) is far beyond any guard band and
    // what the PC's driver does with it is not known (draw-himorogi.md open question 10); GL clips it, which
    // stretches the quad to the frame's edge. No Flowers draw is known to reach it.
    // UVs (L:0x10001b51..0x10001d28): source pixels over the texture's size, the sums unsigned like the corners.
    double u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    if (tex) {
        u0 = sx / static_cast<double>(texW);
        v0 = sy / static_cast<double>(texH);
        u1 = wrap(sx, sw) / static_cast<double>(texW);
        v1 = wrap(sy, sh) / static_cast<double>(texH);
        if (pose_) {
            u0 = pose_->sx / static_cast<double>(texW);
            v0 = pose_->sy / static_cast<double>(texH);
            u1 = (static_cast<double>(pose_->sx) + pose_->sw) / static_cast<double>(texW);
            v1 = (static_cast<double>(pose_->sy) + pose_->sh) / static_cast<double>(texH);
        }
    }
    // At 1:1 D3D9's -0.5 frame offset (BeginDraw 0x10004baf) and GL's pixel centres at +0.5 cancel: the quad sits
    // at the integer corners and every texel lands on one pixel (draw-himorogi.md 5.4).
    const Vertex v[4] = {
        {static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(u0), static_cast<float>(v0)},
        {static_cast<float>(x1), static_cast<float>(y0), static_cast<float>(u1), static_cast<float>(v0)},
        {static_cast<float>(x0), static_cast<float>(y1), static_cast<float>(u0), static_cast<float>(v1)},
        {static_cast<float>(x1), static_cast<float>(y1), static_cast<float>(u1), static_cast<float>(v1)},
    };
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW);
    glUniform1i(uMode_, tex ? (bgra ? 1 : 0) : 2);
    if (!tex) glUniform4f(uSolid_, solid[0], solid[1], solid[2], solid[3]);
    glUniform1f(uAlpha_, pose_ ? pose_->alpha / 255.0f : alpha / 255.0f);
    if (tex) glBindTexture(GL_TEXTURE_2D, tex);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void Renderer::draw(const DrawOp& op) {
    const LayerSource& src = op.source;
    const float none[4] = {0, 0, 0, 0};
    switch (src.kind) {
    case LayerSource::Kind::None:
        // A layer with nothing loaded draws its untouched texture, taken as zero (draw-layer.md 7.1): with
        // SRCALPHA blending that changes nothing.
        return;
    case LayerSource::Kind::Image: {
        Picture* p = picture(src.path);
        if (!p || !p->ok) return;  // partial: the PC draws a NULL texture here (draw-layer.md open question 4)
        quad(p->t.tex, p->t.w, p->t.h, false, none, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw, op.sh, op.alpha);
        return;
    }
    case LayerSource::Kind::Fill: {
        // FillRect fills every texel of the texture, the padding included (L:0x10002f20), so any texel sampled is
        // the colour: drawn as that colour without a texture.
        const uint32_t c = src.fill;
        const float solid[4] = {((c >> 16) & 0xff) / 255.0f, ((c >> 8) & 0xff) / 255.0f, (c & 0xff) / 255.0f,
                                (c >> 24) / 255.0f};
        quad(0, 0, 0, false, solid, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw, op.sh, op.alpha);
        return;
    }
    case LayerSource::Kind::Text: {
        if (!src.text) return;
        TextTexture* t = textTexture(src.text);
        if (!t) return;
        quad(t->t.tex, t->t.w, t->t.h, true, none, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw, op.sh, op.alpha);
        return;
    }
    case LayerSource::Kind::Movie: {
        // Movie.dll's layer, drawn as any D3D9Layer layer (its Draw M:0x10003810 takes the movie lock around the
        // base quad, so a draw sees one whole picture). Without a graph its texture is transparent: nothing.
        Texture* t = movieTexture();
        if (!t) return;
        quad(t->tex, t->w, t->h, false, none, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw, op.sh, op.alpha);
        return;
    }
    case LayerSource::Kind::Snapshot:
        if (!snapshot_.tex) return;
        quad(snapshot_.tex, snapshot_.w, snapshot_.h, false, none, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw,
             op.sh, op.alpha);
        return;
    case LayerSource::Kind::Capture: {
        auto it = captures_.find(src.capture);
        if (it == captures_.end()) return;
        quad(it->second.tex, it->second.w, it->second.h, false, none, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw,
             op.sh, op.alpha);
        return;
    }
    case LayerSource::Kind::Pixels:
        drawPixels(op);
        return;
    }
}

void Renderer::copyBackBuffer(Texture& t, int w, int h) {
    // The back buffer is bound for reading (backFbo_). The copy keeps the frame's alpha, which is 1 everywhere.
    if (!t.tex) {
        glGenTextures(1, &t.tex);
        glBindTexture(GL_TEXTURE_2D, t.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        t.w = w;
        t.h = h;
        if (w != kFrameW || h != kFrameH) {
            // The padding of a new texture, taken as zero (draw-layer.md open question 1).
            glBindFramebuffer(GL_FRAMEBUFFER, scratchFbo_);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, backFbo_);
        }
    }
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, kFrameW, kFrameH);
}

void Renderer::beginDraws(GLuint fbo) {
    // BeginDraw (H:0x10004b40): the whole frame cleared to 0xff000000; Z, lighting and culling are left to the
    // quad test above; sampler LINEAR / CLAMP.
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, kFrameW, kFrameH);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST);
    // D3D9's DITHERENABLE is never set and defaults to FALSE (draw-layer.md 8.3); GL's GL_DITHER defaults to on.
    glDisable(GL_DITHER);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // Every quad: ALPHABLENDENABLE, SRCALPHA / INVSRCALPHA, BLENDOP ADD (L:0x1000181d..0x10001840). The PC's back
    // buffer has no alpha (the desktop format); this one keeps its alpha at 1.
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glUseProgram(prog_);
    glUniform2f(uSize_, static_cast<float>(kFrameW), static_cast<float>(kFrameH));
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glActiveTexture(GL_TEXTURE0);
    glBindSampler(0, sampler_);
}

void Renderer::endDraws() {
    glBindSampler(0, 0);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
}

void Renderer::prepare(const ig::Frame& frame, uint64_t serial) {
    if (serial == prepared_) return;
    prepared_ = serial_ = serial;
    // A transition done in the frame before let its snapshot go after drawing it (H:0x1000974c..0x1000975f).
    if (dropPending_) {
        release(snapshot_);
        dropPending_ = false;
    }
    if (frame.dropSnapshot) dropPending_ = true;
    // Text textures no draw of this frame shows go to the pool (most are a layer's previous version, whose
    // texture the next version reuses); those unused for a while are let go.
    {
        std::unordered_set<const ig::TextBitmap*> drawn;
        for (const DrawOp& op : frame.ops) {
            if (op.source.kind == LayerSource::Kind::Text && op.source.text) drawn.insert(op.source.text.get());
        }
        for (auto it = texts_.begin(); it != texts_.end();) {
            if (drawn.count(it->first)) {
                ++it;
                continue;
            }
            textPool_.push_back(std::move(it->second));
            it = texts_.erase(it);
        }
        constexpr uint64_t kKeep = 120;  // frames
        constexpr size_t kPoolMax = 16;
        std::sort(textPool_.begin(), textPool_.end(), [](const TextTexture& a, const TextTexture& b) { return a.used > b.used; });
        while (!textPool_.empty() && (textPool_.size() > kPoolMax || textPool_.back().used + kKeep < serial_)) {
            release(textPool_.back().t);
            textPool_.pop_back();
        }
    }

    preparePictures(frame);
    // The movie layer's texture goes with its layer (DestroyLayer: the movie's teardown, movie.md 7.6).
    if (movieTex_.tex && (!movie_ || !movie_->graph)) release(movieTex_);
}

void Renderer::execute(const ig::Frame& frame, uint64_t serial) {
    if (serial == executed_) return;  // the back buffer already holds it
    prepare(frame, serial);
    executed_ = serial;
    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);

    beginDraws(backFbo_);
    for (const DrawOp& op : frame.ops) draw(op);

    // The transition overlay after UpdateFrame (H:FUN_10009570 1000969c..10009730; type 0, H:FUN_1000eae0): the
    // snapshot, an exact copy of the back buffer (its own size, not a power of two), drawn over the whole frame
    // from its mapped rect at the game's alpha, also at alpha 0.
    if (frame.transition && snapshot_.tex) {
        const float none[4] = {0, 0, 0, 0};
        quad(snapshot_.tex, snapshot_.w, snapshot_.h, false, none, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH,
             frame.transitionAlpha);
    }
    // EndDrawFrameBuffer's black bars (H:0x10003770) lie outside the back buffer in a window; here nothing is
    // drawn outside the frame, which is what they are for.

    endDraws();
    // The finished frame's captures (H:FUN_10009570 after EndScene): GetFrameImage's (100097d8..100098f9: the
    // frame layer reloaded with the back buffer, an A8R8G8B8 texture of the next powers of two, 2048 x 1024, the
    // frame at its top left; alpha 0xff, inferred in draw-himorogi.md open question 1), then a transition begun
    // this frame takes its snapshot (10009900..1000994f: the back buffer's own size, opaque).
    glBindFramebuffer(GL_FRAMEBUFFER, backFbo_);
    if (frame.captureFrame) {
        Texture& t = captures_[frame.captureId];
        copyBackBuffer(t, powerOfTwo(kFrameW), powerOfTwo(kFrameH));
        // Only the newest are kept. The newest is the frame layer's (Game::frameLayerCapture, which every thumbnail
        // draws: the frame layer holds it until a newer capture replaces it), so it is never the one evicted.
        while (captures_.size() > 4) {
            release(captures_.begin()->second);
            captures_.erase(captures_.begin());
        }
    }
    if (frame.captureSnapshot) {
        dropPending_ = false;
        copyBackBuffer(snapshot_, kFrameW, kFrameH);
    }
    evictPictures();
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
}

void Renderer::drawBetween(const ig::Frame& frame, const ig::BetweenPlan& plan, float f) {
    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    if (!betweenFbo_) {
        glGenTextures(1, &betweenTex_);
        glBindTexture(GL_TEXTURE_2D, betweenTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kFrameW, kFrameH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &betweenFbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, betweenFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, betweenTex_, 0);
    }
    beginDraws(betweenFbo_);
    auto item = plan.items.begin();
    auto entering = plan.entering.begin();
    const auto enter = [&](size_t before) {
        for (; entering != plan.entering.end() && entering->before <= before; ++entering) {
            ig::Pose at = ig::poseOf(entering->op);
            at.alpha *= f;
            pose_ = &at;
            draw(entering->op);
            pose_ = nullptr;
        }
    };
    for (const DrawOp& op : plan.nextOps) draw(op);
    for (size_t i = 0; !plan.begins && i < frame.ops.size(); ++i) {
        enter(i);
        ig::Pose at;
        if (item != plan.items.end() && item->op == i) {
            at = ig::mix(item->from, item->to, f);
            pose_ = &at;
            ++item;
        }
        draw(frame.ops[i]);
        pose_ = nullptr;
    }
    enter(SIZE_MAX);
    if ((frame.transition || plan.begins) && snapshot_.tex) {
        const float none[4] = {0, 0, 0, 0};
        ig::Pose at{0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, 0};
        if (plan.transition) {
            at.alpha = std::clamp(plan.transitionFrom + (plan.transitionTo - plan.transitionFrom) * f, 0.0f, 255.0f);
            pose_ = &at;
        }
        quad(snapshot_.tex, snapshot_.w, snapshot_.h, false, none, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH,
             frame.transitionAlpha);
        pose_ = nullptr;
    }
    endDraws();
    evictPictures();
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
}

void Renderer::present(int width, int height, GLuint target, int enlargeMode) {
    presentTexture(backTex_, width, height, target, enlargeMode);
}

void Renderer::presentBetween(int width, int height, GLuint target, int enlargeMode) {
    presentTexture(betweenTex_, width, height, target, enlargeMode);
}

void Renderer::presentTexture(GLuint tex, int width, int height, GLuint target, int enlargeMode) {
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);
    glViewport(0, 0, width, height);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (width <= 0 || height <= 0) return;
    // Himorogi in a window shows the back buffer 1:1; scaled (fullscreen) it draws every layer through the scale
    // matrix (draw-himorogi.md 6.6). Nyanroid scales the finished 1280 x 720 frame once, LINEAR, into the mapped
    // rect of the enlarge mode the host shows (IgSession: 1 in a window): the same at 1:1, close to the PC's
    // per-layer scaling otherwise.
    const MappedRect r = mappedRect(width, height, enlargeMode);
    glViewport(r.left, height - r.top - r.height, r.width, r.height);
    // The back buffer's row 0 is the frame's top: the top of the viewport.
    const Vertex v[4] = {{-1, 1, 0, 0}, {1, 1, 1, 0}, {-1, -1, 0, 1}, {1, -1, 1, 1}};
    glUseProgram(progPresent_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STREAM_DRAW);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glBindSampler(0, sampler_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindSampler(0, 0);
    glBindVertexArray(0);
}

}  // namespace nyan::render::igr

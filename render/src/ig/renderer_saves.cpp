// The renderer's side of the save files (step 6; the savedata agent's file): LayerSource::Kind::Pixels draws (save
// file thumbnails) and the thumbnail read-back (ig::Game::thumbnail). Private notes innocentgrey-trace/save-format.md
// 3.4..3.6; the shared interfaces in step6-interfaces.md.

#include <cstring>
#include <unordered_map>
#include <vector>

#include "ig/renderer.hpp"

namespace nyan::render::igr {

namespace {

int nextPowerOfTwo(int n) {
    int p = 1;
    while (p < n && p < (1 << 30)) p <<= 1;
    return p;
}

}  // namespace

// The Pixels textures, one per picture the core holds, kept while that picture lives.
struct Renderer::SavesState {
    struct Entry {
        std::weak_ptr<const ig::PixelImage> image;
        Texture t;
    };
    std::unordered_map<const ig::PixelImage*, Entry> textures;

    ~SavesState() {
        for (auto& [key, e] : textures) {
            if (e.t.tex) glDeleteTextures(1, &e.t.tex);
        }
    }
};

std::shared_ptr<const ig::PixelImage> Renderer::thumbnail(int capture, int width, int height) {
    // The quick save's DrawLayerXYWHAlpha(thumbnail layer, frame layer, 0, 0, 0x8e, 0x50, the mapped rect, 0xff) (sh
    // 10030c2b..10030c4f) and the save screen's DrawLayerXYWH (sh 1001890d): between two D3D9Layer layers under
    // buffering mode 3 that is the GDI path (draw-himorogi.md 5.3): D3D9Layer L:FUN_10001540 sees the destination
    // is not the frame layer (L:0x10001557..0x1000155e), takes both layers' DCs (+0x60 "GetDC") and, for the
    // source's blend kind +0x84 = 2 (the layer template's value; nothing changes it for these layers), calls
    // AlphaBlend(dst DC, x, y, w, h, src DC, sx, sy, sw, sh, {AC_SRC_OVER, 0, source +0x90, AC_SRC_ALPHA})
    // (L:0x10001690..0x100016c9), and the draw counts as done. The rects are passed as given: the clipped rect it
    // computes (L:0x1000161d..0x1000167c) is never read (the fallback for a failed kind-0 StretchBlt rebuilds its
    // rects from the arguments, L:0x10001753..0x10001799). The source alpha +0x90 is 0xff in both callers: the
    // quick save passes 0xff, and the frame layer is the source of no other draw in any of the four DLLs (only sh
    // 10018916 / 10030c4f, sp 10015eef / 1002b67f, se 10015556 / 1002ba5f, sa 10015946 / 1002bbef), so the save
    // screen's DrawLayerXYWH, which keeps the sticky alpha, draws at the template's 0xff. The source is
    // GetFrameImage's capture (alpha 0xff, inferred in draw-himorogi.md open question 1), so the blend leaves the
    // source's colour and an alpha of 0xff over the whole layer. The mapped rect is the frame's place in the back
    // buffer: (0, 0, 1280, 720) here, as in a 1280 x 720 window (draw-himorogi.md 6.2; in fullscreen the PC
    // captures at the desktop's size and shrinks that, so its thumbnails can differ in which pixels they take).
    // The shrink: AlphaBlend ignores the DC's stretch mode and always deletes (COLORONCOLOR: each destination pixel
    // a copy of one source pixel, no averaging; the AlphaBlend documentation's remarks). D3D9Layer never calls
    // SetStretchBltMode (Himorogi's one call, H:FUN_10004580, is on the window's paint DC). 1280 -> 142 keeps one
    // pixel of each run of 9 or 10, 720 -> 80 one of each 9.
    // Guess: which pixel of each run: source (x * 1280 / w, y * 720 / h), rounded down (the run's first pixel).
    // The choice is made by win32k's stretch code, which is not among the Reference DLLs (draw-himorogi.md open
    // question 2); a PC thumbnail would settle it.
    auto it = captures_.find(capture);
    if (it == captures_.end() || !it->second.tex || width <= 0 || height <= 0) return nullptr;
    std::vector<uint8_t> rgba(static_cast<size_t>(kFrameW) * kFrameH * 4);
    GLint prev = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev);
    glBindFramebuffer(GL_FRAMEBUFFER, scratchFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, it->second.tex, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    // The capture holds the frame's top row at texture row 0 (as the back buffer), so read row 0 is the top.
    glReadPixels(0, 0, kFrameW, kFrameH, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prev));

    auto img = std::make_shared<ig::PixelImage>();
    img->width = width;
    img->height = height;
    img->argb.resize(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        const size_t sy = static_cast<size_t>(static_cast<int64_t>(y) * kFrameH / height);
        for (int x = 0; x < width; ++x) {
            const size_t sx = static_cast<size_t>(static_cast<int64_t>(x) * kFrameW / width);
            const uint8_t* p = &rgba[(sy * kFrameW + sx) * 4];
            img->argb[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)] =
                0xff000000u | uint32_t{p[0]} << 16 | uint32_t{p[1]} << 8 | p[2];
        }
    }
    return img;
}

void Renderer::drawPixels(const ig::DrawOp& op) {
    // A picture the core holds (a save file's thumbnail as LoadImageLayerFromStream's GDI+ decode gave it): a
    // texture of the next powers of two with the picture at its top left, as a picture file's (Texture::CreateFromFile;
    // the padding taken as zero, draw-layer.md open question 1), then the same quad as an Image draw.
    const std::shared_ptr<const ig::PixelImage>& img = op.source.pixels;
    if (!img || img->width <= 0 || img->height <= 0 ||
        img->argb.size() < static_cast<size_t>(img->width) * static_cast<size_t>(img->height)) {
        return;
    }
    if (!saves_) saves_ = std::make_shared<SavesState>();
    auto& textures = saves_->textures;
    // Textures of pictures the core has let go are deleted (their address can be a new picture's).
    for (auto it = textures.begin(); it != textures.end();) {
        if (it->second.image.expired()) {
            release(it->second.t);
            it = textures.erase(it);
        } else {
            ++it;
        }
    }
    auto it = textures.find(img.get());
    if (it == textures.end()) {
        const int tw = nextPowerOfTwo(img->width), th = nextPowerOfTwo(img->height);
        GLint maxSize = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
        if (tw > maxSize || th > maxSize) {
            warnOnce("big pixels", "a " + std::to_string(img->width) + "x" + std::to_string(img->height) +
                                       " picture is above this GPU's texture size");
            return;
        }
        // ARGB words to the bytes R, G, B, A.
        std::vector<uint32_t> texels(static_cast<size_t>(tw) * static_cast<size_t>(th), 0);
        for (int y = 0; y < img->height; ++y) {
            for (int x = 0; x < img->width; ++x) {
                const uint32_t v = img->argb[static_cast<size_t>(y) * static_cast<size_t>(img->width) + static_cast<size_t>(x)];
                texels[static_cast<size_t>(y) * static_cast<size_t>(tw) + static_cast<size_t>(x)] =
                    (v & 0xff00ff00u) | (v >> 16 & 0xff) | (v & 0xff) << 16;
            }
        }
        SavesState::Entry e;
        e.image = img;
        glGenTextures(1, &e.t.tex);
        glBindTexture(GL_TEXTURE_2D, e.t.tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tw, th, 0, GL_RGBA, GL_UNSIGNED_BYTE, texels.data());
        e.t.w = tw;
        e.t.h = th;
        it = textures.emplace(img.get(), e).first;
    }
    const float none[4] = {0, 0, 0, 0};
    quad(it->second.t.tex, it->second.t.w, it->second.t.h, false, none, op.dx, op.dy, op.dw, op.dh, op.sx, op.sy, op.sw,
         op.sh, op.alpha);
}

}  // namespace nyan::render::igr

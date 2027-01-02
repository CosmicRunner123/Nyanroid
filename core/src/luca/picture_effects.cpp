#include "nyan/luca/picture_effects.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "nyan/luca/random.hpp"

// Built with -ffp-contract=off: what decides here is which float is truncated to which whole number, and the exes have
// single multiplications and additions.

namespace nyan::luca {

namespace {

// The exe's sinf and cosf (Kanon.exe 0x140445c70, 0x140441900) work in f64 and round once.
float exeSin(float radians) { return static_cast<float>(std::sin(static_cast<double>(radians))); }
float exeCos(float radians) { return static_cast<float>(std::cos(static_cast<double>(radians))); }

constexpr float kPi = 3.1415927410125732f;
constexpr uint32_t kBlack = 0xff000000;

// As the processor does it: what does not fit (and 0 / 0) becomes the smallest number.
int truncated(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : INT32_MIN; }
float whole(int v) { return static_cast<float>(v); }

uint32_t withAlpha(uint32_t color, uint8_t alpha) { return (color & 0xffffff) | static_cast<uint32_t>(alpha) << 24; }

// Kanon.exe 0x140113c30.
void fade(DrawParams& p, int alpha) {
    if (alpha >= 0xff) return;
    for (uint32_t& c : p.color) c = withAlpha(c, static_cast<uint8_t>((c >> 24) * static_cast<uint32_t>(alpha) / 0xff));
}

}  // namespace

// CARTAGRA.exe, LUNARiA.exe and AIR.exe were compared with Kanon.exe function by function.
// LOOPERS.exe: as LUNARiA.exe, the older of the two that were read (guess: not checked in LOOPERS.exe).
// SummerPocketsRB.exe: as CARTAGRA.exe, because its WIPE has the operand for the edge's width and its scripts give the
// faces a mask of their own as CARTAGRA.exe's window knows it (guess: not checked in SummerPocketsRB.exe).
EffectRules effectRulesFor(LucaGame game) {
    EffectRules r;
    switch (game) {
    case LucaGame::LittleBusters: r.early = r.framesAreSine = true; break;
    case LucaGame::Unknown:
    case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x14011cf40, 0x140111be0, 0x1401e4cd0
    case LucaGame::Kanon: r.wavesWithoutLengthTurnPage = true; break;
    case LucaGame::Lunaria:
    case LucaGame::Loopers:  // not checked in LOOPERS.exe
        r.wavesWithoutLengthTurnPage = true;
        r.maskPlaces = EffectRules::MaskPlaces::Air;
        r.mergedShakes = EffectRules::MergedShakes::Off;
        r.maskTaskKind = 8;
        r.faceMaskOpen = 300;
        r.setsMaskWidth = true;
        break;
    case LucaGame::SnowGlobe:
        // planetarian_SnowGlobe.exe: the masks (0x140126020, 0x140127070) and the transition (0x1401f7c60) are CARTAGRA.exe's, and the
        // soft edges start at the source corner (0x14011a020, 0x14011a2d0); but extra parts may lie outside the screen (0x140127b60), and
        // the frames fade by a parabola (0x14011c2f0). The window has no mask for its faces.
        r.maskPlaces = EffectRules::MaskPlaces::Cartagra;
        r.mergedShakes = EffectRules::MergedShakes::OffWhenBig;
        r.bigMasks = true;
        r.maskTaskKind = 7;
        r.softEdgesFromSource = true;
        r.setsMaskWidth = true;
        break;
    case LucaGame::Air:
        r.maskPlaces = EffectRules::MaskPlaces::Air;
        r.mergedShakes = EffectRules::MergedShakes::Off;
        r.maskTaskKind = 8;
        r.narrowRightStrips = true;
        r.setsMaskWidth = true;
        r.slats = true;
        r.wavesWithoutLengthTurnPage = true;
        break;
    // KOUSAI_TOSHI.exe: masks 0x140159520, 0x14015a880, parts 0x14015b3a0, wipes 0x14014cf90 to 0x140150780, transition 0x140225ac0, the
    // faces' mask 0x1403a7df0. Its kinds 44 and 45 (0x140222a60) have no code here; no script of the game uses them.
    case LucaGame::KousaiToshi:
    case LucaGame::Cartagra:
    case LucaGame::SummerPocketsRB:
        r.maskPlaces = EffectRules::MaskPlaces::Cartagra;
        r.mergedShakes = EffectRules::MergedShakes::OffWhenBig;
        r.bigMasks = true;
        r.maskTaskKind = 7;
        r.partsMustFit = true;
        r.faceMaskIsSine = game != LucaGame::KousaiToshi;
        if (game == LucaGame::KousaiToshi) r.faceMaskShare = 4, r.faceMaskOpen = 300, r.faceMaskIsLong = true;
        r.softEdgesFromSource = true;
        // Data: 0x140155f70 and 0x140156770 are as long as Kanon.exe's (2041, 2091 bytes; CARTAGRA.exe's 2108, 2102); the three soft edges
        // (0x140153910, 0x140153bc0, 0x140153eb0) are longer than Kanon.exe's by what CARTAGRA.exe's start needs.
        r.framesAreSine = game == LucaGame::Cartagra;  // KOUSAI_TOSHI.exe 0x14014f2a0, 0x14014fa90: a parabola
        r.mergedIsPlain = r.mosaicFadesApart = game == LucaGame::KousaiToshi;
        r.setsMaskWidth = true;
        break;
    }
    return r;
}

// ---- The renders pictures are merged into

struct PictureEffects::Pool {
    static constexpr int kCount = 10;
    static constexpr int kKeptFrames = 600;
    struct Entry {
        std::unique_ptr<RenderPicture> render;
        int idle = 0;
        bool used = false;
    };
    std::array<Entry, kCount> entries;
    int next = 0;  // Kanon.exe 0x140ba286c

    bool taken(int i) const { return entries[static_cast<size_t>(i)].render && entries[static_cast<size_t>(i)].render->merge.again; }
    void passTaken() {
        while (next < kCount && taken(next)) ++next;
    }
};

PictureEffects::PictureEffects(Services& services, EffectRules rules) : services_(services), rules_(rules), pool_(std::make_unique<Pool>()) {}
PictureEffects::~PictureEffects() = default;

RenderPicture* PictureEffects::nextRender(bool passTaken) {
    if (passTaken) pool_->passTaken();
    if (pool_->next >= Pool::kCount) return nullptr;
    Pool::Entry& e = pool_->entries[static_cast<size_t>(pool_->next++)];
    if (!e.render) e.render = std::make_unique<RenderPicture>(services_);
    e.used = true;
    return e.render.get();
}

void PictureEffects::forgetNextRender() {
    if (pool_->next >= Pool::kCount) return;
    if (Pool::Entry& e = pool_->entries[static_cast<size_t>(pool_->next)]; e.render) e.render->merge = {};
}

void PictureEffects::endFrame() {
    pool_->next = 0;  // Kanon.exe 0x140ba2868, which nobody changes
    for (Pool::Entry& e : pool_->entries) {
        e.idle = e.used ? 0 : std::min(e.idle + 1, Pool::kKeptFrames);
        e.used = false;
        if (!e.render) continue;
        e.render->merge.again = false;
        // One that was merged for a mask may be taken again however late.
        if (e.idle == Pool::kKeptFrames && (e.render->merge.picture == 0 || e.render->merge.mask == 0)) e.render->release();
    }
}

// ---- What every effect needs

bool onScreen(const Canvas& canvas, const EffectPicture& p) {
    if (p.width == 0.0f || p.height == 0.0f) return false;
    const auto& clip = p.params.clip;
    if (clip[2] != 0 && clip[3] != 0) {
        int left = clip[0], top = clip[1];
        if (canvas.origin().task) {
            left = truncated(canvas.origin().x + whole(left));
            top = truncated(canvas.origin().y + whole(top));
        }
        if (!(p.x < whole(clip[2] + left)) || !(p.y < whole(clip[3] + top))) return false;
        if (!(whole(left) <= p.x + p.width) || !(whole(top) <= p.y + p.height)) return false;
    } else {
        if (!(p.x < whole(canvas.width())) || !(p.y < whole(canvas.height()))) return false;
        if (!(0.0f <= p.x + p.width) || !(0.0f <= p.y + p.height)) return false;
    }
    return p.sourceY < whole(p.canvasHeight);
}

bool PictureEffects::shown(const EffectPicture& p, int length) const {
    return p.params.texture && length != 0 && onScreen(*services_.canvas, p);
}
bool PictureEffects::ready(const EffectPicture& p, int length) const { return p.loaded && shown(p, length); }

void PictureEffects::strip(const EffectPicture& picture, int alpha, float x, float y, float u, float v, int width, int height) {
    if (!picture.params.texture) return;
    // Kanon.exe 0x1401072d0: the same question for a strip of this size, but asked at the place of the four movements alone.
    EffectPicture at = picture;
    at.x = picture.movesX, at.y = picture.movesY;
    at.width = whole(width), at.height = whole(height);
    if (rules_.early) {
        // LITBUS_WIN32.exe 0x44da70: of the first movement alone. Without a clip its y is held against the screen's width, with one
        // the right edge is the picture's (exe).
        at.x = picture.firstX, at.y = picture.firstY;
        const auto& clip = picture.params.clip;
        if (clip[2] != 0 && clip[3] != 0) {
            const Canvas::Origin& origin = services_.canvas->origin();
            const int left = origin.task ? truncated(origin.x + whole(clip[0])) : clip[0];
            if (!(at.x < whole(clip[2] + left))) return;
            at.x = picture.x;
            if (!(whole(left) <= at.x + at.width)) return;
            at.x = whole(left), at.width = std::max(at.width, 1.0f);
        } else if (at.y >= whole(services_.canvas->width()) || !(0.0f <= at.x + at.width)) {
            return;
        } else {
            at.x = 0.0f;
        }
        const bool out = at.width == 0.0f || width == 0 || !onScreen(*services_.canvas, at);
        if (out) return;
        at.width = whole(width);
    } else if (!onScreen(*services_.canvas, at)) {
        return;
    }
    fade(at.params, alpha);
    services_.canvas->drawRect(at.params, x, y, whole(width), whole(height), u, v, whole(width), whole(height));
}

void PictureEffects::drawWhole(const EffectPicture& picture, int alpha) {
    if (!ready(picture, 1)) return;
    DrawParams p = picture.params;
    fade(p, alpha);
    services_.canvas->drawRect(p, picture.x, picture.y, picture.width, picture.height, picture.sourceX, picture.sourceY, picture.sourceWidth,
                               picture.sourceHeight);
}

// ---- Mask pictures

bool PictureEffects::mergeForMask(MergedPicture& out, const EffectPicture& picture, const EffectPicture& mask, MaskKind kind,
                                  const std::function<std::array<float, 2>(const MergeDraw&)>& draw, const MergeOf& of) {
    const bool cartagra = rules_.maskPlaces == EffectRules::MaskPlaces::Cartagra;
    out = {};
    if (kind == MaskKind::None || kind == MaskKind::Fixed) return false;  // Fixed: the picture is drawn unmerged
    const bool big = rules_.bigMasks && (whole(services_.width) < mask.width || whole(services_.height) < mask.height);
    if (pool_->next >= Pool::kCount) return false;
    const auto taken = [&out](RenderPicture& r) {
        out.render = &r;
        out.x = r.merge.x, out.y = r.merge.y, out.sourceX = r.merge.sourceX, out.sourceY = r.merge.sourceY;
        return true;
    };
    if (of.steady && !picture.scaling) {
        const float left = picture.x - mask.x, top = picture.y - mask.y;
        for (Pool::Entry& e : pool_->entries) {
            if (!e.render || !e.render->filled()) continue;
            RenderPicture::Merged& m = e.render->merge;
            if (m.picture == 0 || m.picture != of.picture || m.mask != of.mask) continue;
            // Kanon.exe, LUNARiA.exe and AIR.exe keep the place on the screen, so this holds only for a mask at 0, 0 (exe).
            if (whole(m.x) != left || whole(m.y) != top) continue;
            if (cartagra && (whole(m.sourceX) != picture.sourceX || whole(m.sourceY) != picture.sourceY)) continue;
            if (m.width != truncated(mask.width) || m.height != truncated(mask.height)) continue;
            if (m.scaleX != picture.scaleX || m.scaleY != picture.scaleY) continue;
            if (m.tone != of.tone || m.language != of.language || m.color2 != picture.params.color2) continue;
            if (of.maskIsTask && m.stamp != of.maskStamp) continue;
            m.again = true;
            e.used = true;
            return taken(*e.render);
        }
    }
    RenderPicture* render = nextRender();
    if (!render) return false;

    MergeDraw how;
    how.moved = !big;
    how.left = mask.x, how.top = mask.y;
    how.shakesOff = rules_.mergedShakes == EffectRules::MergedShakes::Off || (rules_.mergedShakes == EffectRules::MergedShakes::OffWhenBig && big);
    render->begin();
    const std::array<float, 2> place = draw(how);
    render->end();
    render->params.mode = picture.params.mode;
    RenderPicture::Merged& m = render->merge;
    m.picture = of.picture, m.mask = of.mask;
    if (cartagra) {
        // CARTAGRA.exe 0x14017ace0 keeps the place the picture was drawn at, beside the mask's; the others write the one on
        // the screen over it.
        m.x = truncated(place[0]), m.y = truncated(place[1]);
        m.sourceX = truncated(picture.sourceX), m.sourceY = truncated(picture.sourceY);
    } else {
        m.x = truncated(picture.x), m.y = truncated(picture.y);
    }
    m.width = truncated(mask.width), m.height = truncated(mask.height);
    m.scaleX = picture.scaleX, m.scaleY = picture.scaleY;
    m.tone = of.tone, m.color2 = picture.params.color2, m.language = of.versions ? of.language : 0;
    m.stamp = of.maskStamp;
    pool_->passTaken();
    return taken(*render);
}

// One quad: at x, y; the picture's part from u, v and the mask's from maskU, maskV, each with a size of its own.
struct PictureEffects::MaskPlace {
    float x = 0, y = 0, width = 0, height = 0;
    float u = 0, v = 0, sourceWidth = 0, sourceHeight = 0;
    float maskU = 0, maskV = 0, maskWidth = 0, maskHeight = 0;
};

PictureEffects::MaskPlace PictureEffects::placeUnderMask(const EffectPicture& p, const EffectPicture& m, MaskKind kind,
                                                         const MergedPicture& merged) const {
    using Places = EffectRules::MaskPlaces;
    const Places places = rules_.maskPlaces;
    const float screenW = whole(services_.width), screenH = whole(services_.height);
    const bool isMerged = merged.render != nullptr;
    const float ix = p.x, iy = p.y;

    MaskPlace q;
    q.x = m.x, q.y = m.y;
    q.u = p.sourceX, q.v = p.sourceY;
    q.maskU = m.sourceX, q.maskV = m.sourceY;
    float ox = 0.0f, oy = 0.0f;
    if (isMerged) {
        // (What the render says now: another user may have drawn into it since. Exe.)
        const RenderPicture::Merged& at = merged.render->merge;
        ox = whole(at.x), oy = whole(at.y);
        if (places == Places::Cartagra) q.u -= whole(at.sourceX), q.v -= whole(at.sourceY);
    } else if (kind == MaskKind::Below) {
        q.maskU += ix, q.maskV += iy;
        q.x = ix, q.y = iy;
    } else if (kind == MaskKind::Fixed && places == Places::Cartagra) {
        q.x = ix, q.y = iy;
    }

    const auto shaken = [&](float& at, const std::array<float, 2>& shakes, float& layer) {
        if (p.shakesOff) return;
        for (const float s : shakes) at = at + 0.0f + s;
        if (p.inLayer) layer += p.layerShakeX;
    };
    const bool stillX = !p.scaling && p.scaleX == 1.0f, stillY = !p.scaling && p.scaleY == 1.0f;

    if (places == Places::Kanon) {  // Kanon.exe 0x140120d90
        const auto axis = [&](bool still, float screen, float offset, float own, float size, float sourceSize, float maskSize, float maskSource,
                              float& at, float& source, float& width, float& sourceWidth, float& maskWidth) {
            if (still || at != 0.0f || maskSize != screen) {
                float d = offset;
                if (offset == 0.0f && own + source < 0.0f) d = own + source + offset;
                sourceWidth = maskWidth = sourceSize + d;
                width = size + d;
                if (source != 0.0f && 0.0f < own && kind != MaskKind::Fixed) {
                    source += offset;
                    at = own;
                }
                if (maskSource < sourceWidth) sourceWidth = maskWidth = width = maskSource;
            } else {
                // A picture that is scaled lies under a mask as large as the screen: the whole mask.
                width = sourceWidth = maskSize;
                maskWidth = maskSource;
            }
        };
        axis(stillX, screenW, ox, ix, p.width, p.sourceWidth, m.width, m.sourceWidth, q.x, q.u, q.width, q.sourceWidth, q.maskWidth);
        axis(stillY, screenH, oy, iy, p.height, p.sourceHeight, m.height, m.sourceHeight, q.y, q.v, q.height, q.sourceHeight, q.maskHeight);
        return q;
    }

    // AIR.exe 0x1401202c0, LUNARiA.exe 0x14011c2f0; CARTAGRA.exe 0x14017bfc0 has the lines marked with it as well.
    const bool cartagra = places == Places::Cartagra;
    const bool big = cartagra && (screenW < m.width || screenH < m.height);
    float maskW = m.width, maskH = m.height, maskSourceH = m.sourceHeight;
    if (big) {  // CARTAGRA.exe
        const Texture& t = isMerged ? *merged.render->texture() : *p.params.texture;
        maskW = whole(t.width);
        maskH = maskSourceH = whole(t.height);
        if (q.x < 0.0f) {
            q.u = 0.0f;
            q.maskU = -q.x;
            q.x = 0.0f;
        }
        if (q.y < 0.0f) {
            q.v = 0.0f;
            q.maskV = -q.y;
            q.y = 0.0f;
        }
        q.width = q.sourceWidth = q.maskWidth = maskW;
        shaken(q.x, p.shakeX, q.x);
    } else if (stillX || q.x < 0.0f || screenW < maskW + q.x) {
        float d = ox;
        if (ox == 0.0f && ix + q.u < 0.0f && p.scaleX * p.width + q.x <= screenW) d = ix + q.u + ox;
        q.sourceWidth = q.maskWidth = d + p.sourceWidth;
        if (q.u != 0.0f && 0.0f < ix && kind != MaskKind::Fixed) {
            q.u += ox;
            q.x = ix;
        }
        q.width = p.width + d;
        if (m.sourceWidth < q.sourceWidth) q.sourceWidth = q.maskWidth = q.width = m.sourceWidth;
    } else {
        q.width = q.sourceWidth = maskW;
        q.maskWidth = m.sourceWidth;
        shaken(q.x, p.shakeX, q.x);
    }

    if (stillY || q.y < 0.0f || screenH < maskH + q.y) {
        float d = oy;
        if (oy == 0.0f && iy + q.v < 0.0f && p.scaleY * p.height + q.y <= screenH) d = iy + q.v + oy;
        q.height = p.height + d;
        q.sourceHeight = d + p.sourceHeight;
        if (cartagra && isMerged && kind != MaskKind::Fixed) {  // CARTAGRA.exe
            if (q.x < 0.0f) {
                q.width -= q.x;
                q.maskWidth -= q.x;
                q.sourceWidth -= q.x;
            }
            if (q.y < 0.0f) {
                q.height -= q.y;
                q.sourceHeight -= q.y;
            }
        }
        if (q.v != 0.0f && 0.0f < iy && kind != MaskKind::Fixed) {
            q.y = iy;
            q.v = cartagra && isMerged ? oy : q.v + oy;
        }
        q.maskHeight = q.sourceHeight;
        if (m.sourceHeight < q.sourceHeight) q.sourceHeight = q.maskHeight = q.height = m.sourceHeight;
    } else {
        q.height = q.sourceHeight = maskH;
        q.maskHeight = maskSourceH;
        shaken(q.y, p.shakeY, q.x);  // the layer's shake goes to x: a slip of all three
    }
    return q;
}

void PictureEffects::drawMasked(const EffectPicture& picture, const std::array<uint32_t, 4>& colors, const EffectPicture& mask, MaskKind kind,
                                const MergedPicture& merged) {
    const Texture* maskTexture = mask.params.texture;
    const Texture* source = merged.render ? merged.render->texture() : picture.params.texture;
    if (!maskTexture || !source || source->id == 0) return;
    Canvas& canvas = *services_.canvas;
    const int mode = maskTexture->format != kFormatIndexed && kind != MaskKind::None ? kModeAlphaMask2 : kModeAlphaMask;
    if (!canvas.select(source, picture.params.linear, mode, false, maskTexture)) return;
    const MaskPlace q = placeUnderMask(picture, mask, kind, merged);

    const float tw = whole(source->width), th = whole(source->height), mw = whole(maskTexture->width), mh = whole(maskTexture->height);
    const float left = q.u / tw, right = (q.sourceWidth + q.u) / tw, top = q.v / th, bottom = (q.sourceHeight + q.v) / th;
    const float maskLeft = q.maskU / mw, maskRight = (q.maskWidth + q.maskU) / mw;
    const float maskTop = q.maskV / mh, maskBottom = (q.maskHeight + q.maskV) / mh;
    const uint32_t amounts = rules_.mergedIsPlain && merged.render ? DrawParams{}.amounts() : picture.params.amounts();
    const uint32_t color2 = picture.params.color2;
    const float z = canvas.baseZ();
    const uint32_t at = canvas.allocate(4 * sizeof(AlphaMaskVertex));
    canvas.put(at, AlphaMaskVertex{q.x, q.y, z, left, top, maskLeft, maskTop, colors[0], amounts, color2});
    canvas.put(at + 40, AlphaMaskVertex{q.width + q.x, q.y, z, right, top, maskRight, maskTop, colors[1], amounts, color2});
    canvas.put(at + 80, AlphaMaskVertex{q.x, q.height + q.y, z, left, bottom, maskLeft, maskBottom, colors[2], amounts, color2});
    canvas.put(at + 120, AlphaMaskVertex{q.width + q.x, q.height + q.y, z, right, bottom, maskRight, maskBottom, colors[3], amounts, color2});
    canvas.applyDepth(picture.params);
    canvas.drawQuads(at);
    canvas.forgetTexture();
}

PictureEffects::PartsPlace PictureEffects::partsPlace(const EffectPicture& p, float shownScaleX, float shownScaleY) const {
    PartsPlace r;
    const int left = truncated(p.x), top = truncated(p.y);
    r.x = std::max(left, 0), r.y = std::max(top, 0);
    r.width = left < 0 ? left + truncated(p.width) : truncated(p.width);
    r.height = top < 0 ? top + truncated(p.height) : truncated(p.height);
    if (services_.width < r.width + r.x) r.width = services_.width - r.x;
    if (services_.height < r.height + r.y) r.height = services_.height - r.y;
    r.mode = p.params.mode;
    const float w = whole(services_.width), h = whole(services_.height);
    r.scaleLater = p.width <= w && p.height <= h && shownScaleX < 1.0f && shownScaleY < 1.0f;
    if (rules_.early) r.scaleLater = false;  // LITBUS_WIN32.exe 0x45cbc0
    // The height is tested with x: a slip of the exe.
    if (rules_.partsMustFit && r.scaleLater) r.scaleLater = 0.0f <= p.x && 0.0f <= p.y && p.x + p.width < w && p.x + p.height < h;
    return r;
}

RenderPicture* PictureEffects::mergeParts(const PartsPlace& place, const std::function<void(const PartsPlace&)>& draw,
                                          const std::function<bool()>& cornersMoved) {
    RenderPicture* render = nextRender();
    if (!render) return nullptr;
    render->begin();
    draw(place);
    render->end();
    if (!cornersMoved || !cornersMoved())
        render->setPart(whole(place.x), whole(place.y), whole(place.x), whole(place.y), whole(place.width), whole(place.height));
    render->params.mode = place.mode;
    pool_->passTaken();
    return render;
}

void PictureEffects::drawFaceMask(RenderPicture& into, int windowWidth, int windowHeight) {
    Canvas& canvas = *services_.canvas;
    into.resize(windowWidth / rules_.faceMaskShare, windowHeight);
    into.begin();
    const float h = whole(windowHeight);
    canvas.fillRectAtTask(0.0f, 0.0f, whole(windowWidth / rules_.faceMaskShare), h, kBlack, kModeNormal);
    canvas.fillRectAtTask(0.0f, 0.0f, whole(rules_.faceMaskOpen), h, 0xffffffff, kModeNormal);
    for (int i = 0; i < (rules_.faceMaskIsLong ? 120 : 60); ++i) {
        int v;
        if (rules_.faceMaskIsLong) {  // KOUSAI_TOSHI.exe 0x1403a88a0
            if (i <= 48) {
                v = truncated(255.0f - (whole(i) * whole(i) / 48.0f / 48.0f + 0.0f) * 128.0f);
            } else {
                const float d = whole(i - 48) - 64.0f;
                v = truncated(127.0f - (1.0f - d * d * 0.015625f * 0.015625f) * 127.0f);
            }
            v = std::min(v, 255);
        } else if (rules_.faceMaskIsSine) {
            if (i <= 24)
                v = std::min(255, truncated(255.0f - (1.0f - std::fabs(exeSin(whole(24 - i) * kPi / 48.0f))) * 128.0f));
            else
                v = truncated(127.0f - std::fabs(exeSin(whole(i - 24) * kPi * 0.015625f)) * 127.0f);
        } else if (i <= 24) {
            v = truncated(255.0f - (whole(i) * whole(i) / 24.0f / 24.0f + 0.0f) * 128.0f);
        } else {
            const float d = whole(i - 24) - 32.0f;
            v = truncated(127.0f - (1.0f - d * d * 0.03125f * 0.03125f) * 127.0f);
        }
        const uint32_t grey = static_cast<uint32_t>(v);
        canvas.fillRectAtTask(whole(rules_.faceMaskOpen + i), 0.0f, 1.0f, h, ((grey << 8 | grey) << 8 | grey) | kBlack, kModeNormal);
    }
    into.end();
}

// ---- Rule pictures

void PictureEffects::ruleWipe(const EffectPicture& p, const EffectPicture& rule, float amount, int mode, const RenderPicture* merged) {
    const Texture* mask = rule.params.texture;
    if (!mask || !p.params.texture) return;
    Canvas& canvas = *services_.canvas;
    const int columns = truncated(whole(rule.canvasWidth) / p.width), rowCount = truncated(whole(rule.canvasHeight) / p.height);
    const float mw = whole(mask->width), mh = whole(mask->height), z = canvas.baseZ();
    if (rules_.early || (columns < 2 && rowCount < 2)) {  // LITBUS_WIN32.exe 0x457e50
        DrawParams params = p.params;
        fade(params, 0xff - truncated(amount));
        if (canvas.select(params.texture, params.linear, mode, false, mask)) {
            const float tw = whole(params.texture->width), th = whole(params.texture->height);
            const float left = p.sourceX / tw, right = (p.sourceWidth + p.sourceX) / tw;
            const float top = p.sourceY / th, bottom = (p.sourceY + p.sourceHeight) / th;
            const float maskLeft = rule.sourceX / mw, maskRight = (rule.sourceWidth + rule.sourceX) / mw;
            const float maskTop = rule.sourceY / mh, maskBottom = (rule.sourceHeight + rule.sourceY) / mh;
            const uint32_t at = canvas.allocate(4 * sizeof(MaskVertex));
            canvas.put(at, MaskVertex{left, top, maskLeft, maskTop, params.color[0], p.firstX, p.firstY, z});
            canvas.put(at + 32, MaskVertex{right, top, maskRight, maskTop, params.color[1], p.firstX + p.width, p.firstY, z});
            canvas.put(at + 64, MaskVertex{left, bottom, maskLeft, maskBottom, params.color[2], p.firstX, p.firstY + p.height, z});
            canvas.put(at + 96, MaskVertex{right, bottom, maskRight, maskBottom, params.color[3], p.firstX + p.width, p.firstY + p.height, z});
            canvas.applyDepth(params);
            canvas.drawQuads(at);
        }
    } else if (amount == 255.0f) {
        drawWhole(p);
    } else {
        const int cells = rowCount * columns;
        const float exact = (255.0f - amount) * whole(cells) / 255.0f;
        const int first = truncated(exact);
        float dropped;
        const float fraction = std::modf(exact, &dropped);
        const Texture* source = merged ? merged->texture() : p.params.texture;
        for (int i = cells - 1; first <= i; --i) {
            if (!canvas.select(source, p.params.linear, kModeAlphaMask0, false, mask)) break;
            const float tw = whole(source->width), th = whole(source->height);
            const float cellX = whole(i % columns) * p.width, cellY = whole(i / columns) * p.height;
            uint32_t color = 0xffffffff;
            if (i == first) color = ~(static_cast<uint32_t>(truncated(fraction * 255.0f)) << 24);
            const float left = p.sourceX / tw, right = (p.width + p.sourceX) / tw, top = p.sourceY / th, bottom = (p.height + p.sourceY) / th;
            const float maskLeft = cellX / mw, maskRight = (p.width + cellX) / mw, maskTop = cellY / mh, maskBottom = (p.height + cellY) / mh;
            const uint32_t amounts = p.params.amounts(), color2 = p.params.color2;
            const uint32_t at = canvas.allocate(4 * sizeof(AlphaMaskVertex));
            canvas.put(at, AlphaMaskVertex{p.x, p.y, z, left, top, maskLeft, maskTop, color, amounts, color2});
            canvas.put(at + 40, AlphaMaskVertex{p.x + p.width, p.y, z, right, top, maskRight, maskTop, color, amounts, color2});
            canvas.put(at + 80, AlphaMaskVertex{p.x, p.y + p.height, z, left, bottom, maskLeft, maskBottom, color, amounts, color2});
            canvas.put(at + 120, AlphaMaskVertex{p.x + p.width, p.y + p.height, z, right, bottom, maskRight, maskBottom, color, amounts, color2});
            canvas.applyDepth(p.params);
            canvas.drawQuads(at);
        }
    }
    canvas.forgetTexture();
}

RenderPicture* PictureEffects::sheetMask(const EffectPicture& p, const EffectPicture& rule, float amount) {
    const Texture* mask = rule.params.texture;
    if (!mask || p.width == 0.0f || p.height == 0.0f) return nullptr;
    Canvas& canvas = *services_.canvas;
    const int columns = truncated(whole(rule.canvasWidth) / p.width), rowCount = truncated(whole(rule.canvasHeight) / p.height);
    if ((columns < 2 && rowCount < 2) || amount == 255.0f || sheetOverlap < 1) return nullptr;
    // (A sheet of one row that is lower than the picture has no cells: its mask stays black, and nothing of the picture shows. Exe.)
    const int cells = rowCount * columns, overlap = sheetOverlap;
    RenderPicture* render = nextRender(false);
    if (!render) return nullptr;
    render->begin();
    canvas.fillRectAtTask(0.0f, 0.0f, whole(services_.width), whole(services_.height), kBlack, kModeNormal);
    const float mw = whole(mask->width), mh = whole(mask->height);
    const float quotient = whole(overlap * cells) / 255.0f;
    for (int i = 0; i < cells; ++i) {
        int v = truncated((whole(i) * 255.0f / quotient -
                           whole(overlap + 0xff + cells * 0xff / overlap / 2) * (whole(cells - 1) / quotient) / 255.0f * (255.0f - amount)) +
                          whole(cells) / quotient * whole(overlap));
        if (v <= 0) continue;
        v = std::min(v, 0xff);
        const uint32_t grey = static_cast<uint32_t>(v), color = ((grey << 8 | grey) << 8 | grey) | kBlack;
        if (!canvas.selectFill(kModeKeepAlpha, mask)) break;
        const float z = canvas.baseZ();
        const float cellX = whole(i % columns) * p.width, cellY = whole(i / columns) * p.height;
        const float left = cellX / mw, right = (p.width + cellX) / mw, top = cellY / mh, bottom = (p.height + cellY) / mh;
        const uint32_t at = canvas.allocate(4 * sizeof(TextureVertex));
        canvas.put(at, TextureVertex{left, top, color, p.x, p.y, z});
        canvas.put(at + 24, TextureVertex{right, top, color, p.x + p.width, p.y, z});
        canvas.put(at + 48, TextureVertex{left, bottom, color, p.x, p.y + p.height, z});
        canvas.put(at + 72, TextureVertex{right, bottom, color, p.x + p.width, p.y + p.height, z});
        canvas.applyDepth(p.params);
        canvas.drawQuads(at);
    }
    render->end();
    return render;
}

void PictureEffects::drawThrough(const EffectPicture& p, const EffectPicture& mask) {
    const Texture* m = mask.params.texture;
    Canvas& canvas = *services_.canvas;
    if (!m || !p.params.texture || !canvas.select(p.params.texture, p.params.linear, kModeAlphaMask0, false, m)) return;
    const float tw = whole(p.params.texture->width), th = whole(p.params.texture->height), mw = whole(m->width), mh = whole(m->height);
    const float left = p.sourceX / tw, right = (p.sourceWidth + p.sourceX) / tw, top = p.sourceY / th, bottom = (p.sourceHeight + p.sourceY) / th;
    const float maskLeft = mask.sourceX / mw, maskRight = (mask.sourceX + mask.sourceWidth) / mw;
    const float maskTop = mask.sourceY / mh, maskBottom = (mask.sourceY + mask.sourceHeight) / mh;
    const uint32_t amounts = p.params.amounts(), color2 = p.params.color2;
    const float z = canvas.baseZ();
    const uint32_t at = canvas.allocate(4 * sizeof(AlphaMaskVertex));
    canvas.put(at, AlphaMaskVertex{p.firstX, p.firstY, z, left, top, maskLeft, maskTop, p.params.color[0], amounts, color2});
    canvas.put(at + 40, AlphaMaskVertex{p.firstX + p.width, p.firstY, z, right, top, maskRight, maskTop, p.params.color[1], amounts, color2});
    canvas.put(at + 80, AlphaMaskVertex{p.firstX, p.firstY + p.height, z, left, bottom, maskLeft, maskBottom, p.params.color[2], amounts, color2});
    canvas.put(at + 120,
               AlphaMaskVertex{p.firstX + p.width, p.firstY + p.height, z, right, bottom, maskRight, maskBottom, p.params.color[3], amounts, color2});
    canvas.applyDepth(p.params);
    canvas.drawQuads(at);
    canvas.forgetTexture();
}

// ---- Strips

void PictureEffects::columnsFromLeft(const EffectPicture& p, float time, int length, bool otherSide) {
    if (!ready(p, length)) return;
    const int s = p.steps > 0 ? p.steps : rules_.early ? 30 : services_.width / 32;
    if (s <= 0) return;
    const int n = truncated(p.width / whole(s));
    float v = (whole(n + s) * time / whole(length) + 2.0f) * 10.0f;
    if (rules_.early) v = whole(((n + s) * truncated(time) / length + 2) * 10);  // LITBUS_WIN32.exe 0x455510
    for (int i = 0; i <= n; ++i) {
        const int cw = std::min(truncated(v / 10.0f), s);
        v += -8.0f;
        if (cw <= 0) continue;
        const float at = whole(i * s);
        if (!otherSide)
            strip(p, 0xff, p.x + at, p.y, at + p.sourceX, p.sourceY, cw, truncated(p.height));
        else
            strip(p, 0xff, p.x + at + whole(s) - whole(cw), p.y, at + p.sourceX + whole(s) - whole(cw), p.sourceY, cw, truncated(p.height));
    }
}

void PictureEffects::columnsFromRight(const EffectPicture& p, float time, int length, bool otherSide) {
    if (!ready(p, length)) return;
    // AIR.exe 0x140114c00 has narrower strips, each starts 1.6 instead of 0.8 after its neighbour, and the time counts for 1.8 times
    // as many of them.
    const int s = p.steps > 0 ? p.steps : rules_.early ? 30 : services_.width / (rules_.narrowRightStrips ? 40 : 32);
    if (s <= 0) return;
    const int n = truncated(p.width / whole(s));
    const int running = rules_.narrowRightStrips ? n * 18 / 10 : n;
    float v = (whole(running + s) * time / whole(length) + 2.0f) * 10.0f;
    if (rules_.early) v = whole(((n + s) * truncated(time) / length + 2) * 10);  // LITBUS_WIN32.exe 0x4556a0
    for (int i = n; i >= 0; --i) {
        const int cw = std::min(truncated(v / 10.0f), s);
        v += rules_.narrowRightStrips ? -16.0f : -8.0f;
        if (cw <= 0) continue;
        const float at = whole(i * s);
        if (otherSide)
            strip(p, 0xff, p.x + at, p.y, at + p.sourceX, p.sourceY, cw, truncated(p.height));
        else
            strip(p, 0xff, p.x + at + whole(s) - whole(cw), p.y, at + p.sourceX + whole(s) - whole(cw), p.sourceY, cw, truncated(p.height));
    }
}

void PictureEffects::columnsFromMiddle(const EffectPicture& p, float time, int length) {
    if (!ready(p, length)) return;
    const int s = p.steps > 0 ? p.steps : services_.width / 32;
    if (s <= 0) return;
    const int left = truncated((p.width * 0.5f + whole(s) - 1.0f) / whole(s));
    float v = (whole(left + s) * time / whole(length) + 2.0f) * 10.0f;
    for (int i = 0; i < left; ++i) {
        const int cw = std::min(truncated(v / 10.0f), s);
        v += -8.0f;
        if (cw <= 0) continue;
        const float at = p.width * 0.5f + whole(i * s) - whole(left * s);
        strip(p, 0xff, p.x + at, p.y, at + p.sourceX, p.sourceY, cw, truncated(p.height));
    }
    const int right = truncated(p.width * 0.5f / whole(s));
    int rest = truncated((whole(right + s) * time / whole(length) + 2.0f) * 10.0f);
    for (int i = right; i >= 0; --i) {
        const float c = whole(rest) / 10.0f;
        rest -= 8;
        const float cw = c <= whole(s) ? c : whole(s);
        if (!(0.0f < cw)) continue;
        const float at = whole((i + 1) * s) - cw + p.width * 0.5f;
        strip(p, 0xff, p.x + at, p.y, at + p.sourceX, p.sourceY, truncated(cw), truncated(p.height));
    }
}

void PictureEffects::rowsFromTop(const EffectPicture& p, float time, int length, bool otherSide) {
    if (!ready(p, length)) return;
    const int s = p.steps > 0 ? p.steps : rules_.early ? 34 : services_.height / 24;
    if (s <= 0) return;
    // LITBUS_WIN32.exe 0x455830, 0x4559c0: only the rows that fit in whole.
    const int n = rules_.early ? truncated(p.height / whole(s)) : truncated((whole(s) + p.height - 1.0f) / whole(s));
    int rest = truncated((whole(n + s) * time / whole(length) + 2.0f) * 10.0f);
    if (rules_.early) rest = ((n + s) * truncated(time) / length + 2) * 10;
    for (int i = 0; i < n; ++i) {
        int ch = std::min(rest / 10, s);
        rest -= 8;
        if (ch <= 0) continue;
        const float at = whole(i * s);
        const int v = otherSide ? truncated(at + p.sourceY + whole(s) - whole(ch)) : truncated(at + p.sourceY);
        const float y = otherSide ? p.y + at + whole(s) - whole(ch) : p.y + at;
        if (!rules_.early && p.height < whole(v + ch)) ch = truncated(p.height - whole(v));
        strip(p, 0xff, p.x, y, p.sourceX, whole(v), truncated(p.width), ch);
    }
}

void PictureEffects::rowsFromBottom(const EffectPicture& p, float time, int length, bool otherSide) {
    if (!ready(p, length)) return;
    const int s = p.steps > 0 ? p.steps : rules_.early ? 34 : services_.height / 24;
    if (s <= 0) return;
    // LITBUS_WIN32.exe 0x455830, 0x4559c0: only the rows that fit in whole.
    const int n = rules_.early ? truncated(p.height / whole(s)) : truncated((whole(s) + p.height - 1.0f) / whole(s));
    int rest = truncated((whole(n + s) * time / whole(length) + 2.0f) * 10.0f);
    if (rules_.early) rest = ((n + s) * truncated(time) / length + 2) * 10;
    for (int i = rules_.early ? n - 1 : n; i >= 0; --i) {
        int ch = std::min(rest / 10, s);
        rest -= 8;
        if (ch <= 0) continue;
        const float at = whole(i * s);
        const int v = otherSide ? truncated(at + p.sourceY) : truncated(at + p.sourceY + whole(s) - whole(ch));
        const float y = otherSide ? p.y + at : p.y + at + whole(s) - whole(ch);
        if (!rules_.early && p.height < whole(v + ch)) ch = truncated(p.height - whole(v));
        strip(p, 0xff, p.x, y, p.sourceX, whole(v), truncated(p.width), ch);
    }
}

// ---- Soft edges

// The four are one function with two switches. `size` is how far the edge goes: the picture's width or height, or half of it
// (`half`, 0x140114f90). What the exe counts from the far end it draws in the same way from there.
void PictureEffects::softEdge(const EffectPicture& p, float time, int length, bool rows, bool fromEnd, float size, bool half) {
    int s = p.steps > 0 ? p.steps : services_.height * 200 / 720;
    if (rules_.early) s = p.steps == 0 ? 128 : p.steps;
    if (!(whole(s) <= size)) s = truncated(size);
    if (s == 0) return;  // the exe would divide by it
    int end = truncated(whole(truncated(size) + s) * time / whole(length) - whole(s));
    if (rules_.early) end = (truncated(size) + s) * truncated(time) / length - s;
    const int solid = std::max(end, 0);
    end += s;
    const int across = truncated(rows ? p.sourceWidth : p.sourceHeight);
    // The two that start at the left or the top, and the one from the right, begin at the picture's source in CARTAGRA.exe
    // (0x14016ee10, 0x14016f3d0, 0x14016f0c0); the one from the bottom and the double one never do.
    const bool shifted = rules_.softEdgesFromSource && !half && !(rows && fromEnd);
    const float source = shifted ? (rows ? p.sourceY : p.sourceX) : 0.0f;
    const float place = rows ? p.y : p.x;
    const float far = half ? size + size : size;

    const auto line = [&](int alpha, float at, float from, int thickness) {
        if (rows)
            strip(p, alpha, p.x, at, p.sourceX, from, across, thickness);
        else
            strip(p, alpha, at, p.y, from, p.sourceY, thickness, across);
    };
    if (solid != 0) {
        if (!fromEnd)
            line(0xff, place, source, solid);
        else if (half)
            line(0xff, place + far - whole(solid), far - whole(solid), truncated(whole(solid) + size));  // too long: exe slip
        else
            line(0xff, place + size - whole(solid), (shifted ? source + size : size) - whole(solid), solid);
    }
    const int count = end - solid;
    const float limit = fromEnd ? size - whole(solid) : size;
    const bool cut = limit < whole(count);
    // The two from the start subtract the solid part twice when they cut; the others once.
    if (cut) end = fromEnd ? truncated(size) : truncated(size) - solid;
    const int lines = end - solid;
    const int top = lines * 0xff / s;
    const int base = cut ? 0xff - top : 0;
    for (int i = 0; i < lines; ++i) {
        int alpha = base - i * 0xff / s + top;
        if (rules_.early) alpha = (rows ? top : 0xff) - i * 0xff / s;  // LITBUS_WIN32.exe 0x454c70, 0x454e00 | 0x454fe0, 0x455180
        if (!fromEnd)
            line(alpha, place + whole(solid) + whole(i), shifted ? whole(solid) + source + whole(i) : whole(solid + i), 1);
        else
            line(alpha, place + far - whole(solid) - whole(i), (shifted ? source + size : far) - whole(solid) - whole(i), 1);
    }
}

void PictureEffects::softFromLeft(const EffectPicture& p, float time, int length) {
    if (ready(p, length)) softEdge(p, time, length, false, false, p.width, false);
}
void PictureEffects::softFromRight(const EffectPicture& p, float time, int length) {
    if (ready(p, length)) softEdge(p, time, length, false, true, p.width, false);
}
void PictureEffects::softFromTop(const EffectPicture& p, float time, int length) {
    if (ready(p, length)) softEdge(p, time, length, true, false, p.height, false);
}
void PictureEffects::softFromBottom(const EffectPicture& p, float time, int length) {
    if (ready(p, length)) softEdge(p, time, length, true, true, p.height, false);
}
void PictureEffects::softFromBothEnds(const EffectPicture& p, float time, int length) {
    if (!ready(p, length)) return;
    const float half = p.height * 0.5f;
    softEdge(p, time, length, true, false, half, true);
    softEdge(p, time, length, true, true, half, true);
}

void PictureEffects::softAppear(const EffectPicture& p, float time, int length) {
    if (!ready(p, length)) return;
    int s = p.steps > 0 ? p.steps : services_.height * 200 / 720;
    if (rules_.early) s = p.steps == 0 ? 128 : p.steps;  // LITBUS_WIN32.exe 0x455370
    if (!(whole(s) <= p.height)) s = truncated(p.height);
    if (s == 0) return;
    int end = truncated(whole(truncated(p.height) + s) * time / whole(length) - whole(s));
    if (rules_.early) end = (truncated(p.height) + s) * truncated(time) / length - s;
    const int solid = std::max(end, 0);
    end += s;
    if (p.sourceHeight < whole(end)) end = truncated(p.sourceHeight);
    if (solid != 0) strip(p, 0xff, p.x, p.y, p.sourceX, p.sourceY, truncated(p.sourceWidth), solid);
    for (int i = 0; i < end - solid; ++i)
        strip(p, 0xff - i * 0xff / s, p.x, p.y + whole(solid) + whole(i), p.sourceX, whole(solid) + p.sourceY + whole(i), truncated(p.sourceWidth), 1);
}

// ---- All strips at once: kinds 14 to 17 of the transition, Kanon.exe 0x1401eb260

void PictureEffects::allColumns(const EffectPicture& p, float time, int length, bool fromRight) {
    if (!ready(p, length)) return;
    const int s = p.steps > 0 ? p.steps : 30;
    const int n = truncated(p.width / whole(s));
    const float cw = rules_.early ? whole(s * truncated(time) / length) : whole(s) * time / whole(length);
    if (!(0.0f < cw)) return;
    for (int i = 0; i <= n; ++i) {
        const float at = whole(i * s);
        if (fromRight)
            strip(p, 0xff, p.x + at + whole(s) - cw, p.y, at + p.sourceX + whole(s) - cw, p.sourceY, truncated(cw), truncated(p.height));
        else
            strip(p, 0xff, p.x + at, p.y, at + p.sourceX, p.sourceY, truncated(cw), truncated(p.height));
    }
}

void PictureEffects::allRows(const EffectPicture& p, float time, int length, bool fromBottom) {
    if (!ready(p, length)) return;
    const int s = p.steps > 0 ? p.steps : 34;
    const int n = truncated(p.height / whole(s));
    const float ch = rules_.early ? whole(std::min(s * truncated(time) / length, s)) : std::min(time * whole(s) / whole(length), whole(s));
    if (!(0.0f < ch)) return;
    for (int i = 0; i < n; ++i) {
        const float at = whole((fromBottom ? n - 1 - i : i) * s);
        if (fromBottom)
            strip(p, 0xff, p.x, p.y + at + whole(s) - ch, p.sourceX, at + p.sourceY + whole(s) - ch, truncated(p.width), truncated(ch));
        else
            strip(p, 0xff, p.x, p.y + at, p.sourceX, at + p.sourceY, truncated(p.width), truncated(ch));
    }
}

// ---- Single lines

// Kanon.exe 0x1400789a0.
void PictureEffects::line(DrawParams& p, const EffectPicture& picture, uint32_t color, float x, float y, float w, float h, float u, float v, float sw,
                          float sh) {
    services_.canvas->batchRect(p, color, color, color, color, picture.x + x, picture.y + y, w, h, u, v, sw, sh);
}

void PictureEffects::randomRows(const EffectPicture& p, float time, int length) {
    if (!shown(p, length)) return;
    RandomGenerator random(1);  // made anew every time: the same order in every frame
    const int count = truncated(p.height);
    // (Not more than there are: the exe would look for a free one for ever. It happens when more time is left than the
    // length in whole frames, which a length with a fraction gives in the first frame.)
    const int lines = std::min(rules_.early ? count * truncated(time) / length : truncated(whole(count) * time / whole(length)), count);
    std::vector<bool> done(static_cast<size_t>(std::max(count, 0)));
    if (rules_.early) {  // LITBUS_WIN32.exe 0x4574b0: every row by itself
        for (int i = 0; i < lines; ++i) {
            int k;
            do k = random.next() % count;
            while (done[static_cast<size_t>(k)]);
            done[static_cast<size_t>(k)] = true;
            strip(p, 0xff, p.x, p.y + whole(k), p.sourceX, p.sourceY + whole(k), truncated(p.sourceWidth), 1);
        }
        return;
    }
    DrawParams params = p.params;
    services_.canvas->beginBatch(params, params.texture, count);
    for (int i = 0; i < lines; ++i) {
        int k;
        do k = random.next() % count;
        while (done[static_cast<size_t>(k)]);
        done[static_cast<size_t>(k)] = true;
        line(params, p, p.params.color[0], 0.0f, whole(k), p.width, 1.0f, p.sourceX, whole(k) + p.sourceY, whole(truncated(p.sourceWidth)), 1.0f);
    }
    services_.canvas->endBatch(params);
}

void PictureEffects::randomColumns(const EffectPicture& p, float time, int length) {
    if (!shown(p, length)) return;
    RandomGenerator random(1);
    const int count = truncated(p.width);
    const int lines = std::min(truncated(whole(count) * time / whole(length)), count);
    std::vector<bool> done(static_cast<size_t>(std::max(count, 0)));
    DrawParams params = p.params;
    services_.canvas->beginBatch(params, params.texture, count * 2);
    for (int i = 0; i < lines; ++i) {
        int k;
        do k = random.next() % count;
        while (done[static_cast<size_t>(k)]);
        done[static_cast<size_t>(k)] = true;
        line(params, p, p.params.color[0], whole(k), 0.0f, 1.0f, p.height, whole(k) + p.sourceX, p.sourceY, 1.0f, whole(truncated(p.sourceHeight)));
    }
    services_.canvas->endBatch(params);
}

uint32_t PictureEffects::frameColor(uint32_t color, int amount) const {
    const float c = whole(amount);
    const float eased = rules_.framesAreSine ? std::fabs(exeSin(c * kPi / 510.0f)) : 1.0f - (c - 255.0f) * (c - 255.0f) / 255.0f / 255.0f;
    return withAlpha(color, static_cast<uint8_t>(truncated(eased * 255.0f)));
}

// Kanon.exe 0x140116730 and 0x140116f30, LITBUS_WIN32.exe 0x456210 and 0x456b60: rows from the top and the bottom and columns from both sides make nested frames, each
// as strong as its distance from the edge (or the middle) says.
void PictureEffects::frames(const EffectPicture& p, float time, int length, bool fromMiddle) {
    if (fromMiddle ? !shown(p, length) : !ready(p, length)) return;
    Canvas& canvas = *services_.canvas;
    const int half = truncated(p.height) / 2;
    int s = p.steps != 0 ? p.steps : 80;
    if (!(whole(s) <= p.height)) s = half;  // (0 for a picture of one row: then `reach` is 0, too)
    const int reach = rules_.early ? (half + s) * truncated(time) / length : truncated(whole(half + s) * time / whole(length));
    // The place without shakes, to which the lines add the whole place once more: a slip that shows nothing for a picture at
    // 0, 0.
    const float bx = p.stillX, by = p.stillY, w = p.width, h = p.height;
    if (reach == 0) {
        strip(p, 0xff, bx, by, p.sourceX, p.sourceY, truncated(p.sourceWidth), truncated(p.sourceHeight));
        return;
    }
    DrawParams params = p.params;
    canvas.applyClip(params);
    canvas.beginBatch(params, params.texture, truncated(h + w) * 2 + (fromMiddle ? 1 : 0));
    const uint32_t color = params.color[0];
    const auto rowAmount = [&](int i) { return std::clamp((reach * 0xff - i * 0xff) / s, 0, 0xff); };
    const auto columnAmount = [&](int i) { return std::clamp(truncated((whole(reach) - whole(i) * h / w) * 255.0f / whole(s)), 0, 0xff); };
    const auto goesOn = [&](int i, float size) { return fromMiddle ? whole(i) <= size * 0.5f : whole(i) < size * 0.5f; };

    for (int i = 0; goesOn(i, h); ++i) {  // from the top
        const int c = rowAmount(i);
        if (c == 0) continue;
        const float y = fromMiddle ? h * 0.5f - whole(i) : whole(i);
        const float inset = w * y / h, wide = w - (inset + inset);
        const float u = fromMiddle ? inset + 0.5f : static_cast<float>(static_cast<double>(inset) + 0.5);
        line(params, p, frameColor(color, c), inset + bx + 0.5f, y + by, wide, 1.0f, u, y, wide, 1.0f);
    }
    for (int i = 0; whole(i) < h * 0.5f; ++i) {  // from the bottom
        const int c = rowAmount(i);
        if (c == 0) continue;
        const float y = fromMiddle ? h * 0.5f - whole(i) : whole(i);
        const float inset = w * y / h, wide = w - (inset + inset);
        line(params, p, frameColor(color, c), inset + bx + 0.5f, h + by - y, wide, 1.0f, inset + 0.5f, h - y, wide, 1.0f);
    }
    for (int i = 0; goesOn(i, w); ++i) {  // from the left
        const int c = columnAmount(i);
        if (c == 0) continue;
        const float x = fromMiddle ? w * 0.5f - whole(i) : whole(i);
        const float inset = h * x / w, high = h - (inset + inset);
        if (fromMiddle && high == 0.0f) continue;
        const uint32_t shade = frameColor(color, c);
        canvas.batchRect(params, shade, shade, shade, shade, p.x + (x + bx), p.y + (inset + by + 1.0f), 1.0f, high, x, inset + 1.0f, 1.0f, high);
    }
    for (int i = 0; whole(i) < w * 0.5f; ++i) {  // from the right
        const int c = columnAmount(i);
        if (c == 0) continue;
        const float x = fromMiddle ? w * 0.5f - whole(i) - 1.0f : whole(i);
        const float inset = h * x / w, high = h - (inset + inset) + 1.0f;
        const uint32_t shade = frameColor(color, c);
        canvas.batchRect(params, shade, shade, shade, shade, p.x + (w + bx - x), p.y + (inset + by + 0.5f), 1.0f, high, w - x, inset + 0.5f, 1.0f, high);
    }
    canvas.endBatch(params);
}

void PictureEffects::framesFromEdge(const EffectPicture& p, float time, int length) { frames(p, time, length, false); }
void PictureEffects::framesFromMiddle(const EffectPicture& p, float time, int length) { frames(p, time, length, true); }

void PictureEffects::diagonal(const EffectPicture& p, float passed, int length) {
    // Whether it is on the screen, or shown at all, is not asked here (exe).
    if (passed == 0.0f)
        drawWhole(p);  // and goes on
    else if (passed == whole(length))
        return;
    Canvas& canvas = *services_.canvas;
    const Texture* t = p.params.texture;
    if (!t) return;
    canvas.select(t, p.params.linear, p.params.mode, false);
    const float w = p.width, h = p.height, sw = p.sourceWidth, sh = p.sourceHeight;
    float way = whole(truncated(w + h)) * passed / whole(length);
    float sourceWay = whole(truncated(sw + sh)) * passed / whole(length);
    if (rules_.early && length != 0) {  // LITBUS_WIN32.exe 0x4576c0
        way = whole(truncated(w + h) * truncated(passed) / length);
        sourceWay = whole(truncated(sw + sh) * truncated(passed) / length);
    }
    struct Point {
        float x, y, u, v;
    };
    float ay = 0.0f, av = 0.0f, bx = 0.0f, bu = 0.0f;
    // Asked as the exe asks (comiss, jbe): with a length of 0 the way is no number, and that counts as "the way is longer".
    const bool pastWidth = !(w > way), pastHeight = !(h > way);
    if (pastWidth)
        ay = way - w, av = sourceWay - sw;
    else
        bx = w - way, bu = sw - sourceWay;
    float cx, cu, cy, cv;
    if (pastHeight)
        cx = w - (way - h), cu = sw - (sourceWay - sh), cy = h, cv = sh;
    else
        cx = w, cu = sw, cy = way, cv = sourceWay;
    const Point a{0.0f, h, 0.0f, sh}, b{cx, h, cu, sh}, c{0.0f, ay, 0.0f, av}, e{bx, ay, bu, av}, f{cx, cy, cu, cv};
    const Point g{bx, cy, cu, av};  // the source is wrong here: exe slip
    std::vector<std::array<Point, 3>> triangles{{a, b, c}};
    if (!pastWidth) {
        if (pastHeight)
            triangles.push_back({b, e, c});
        else
            triangles.push_back({b, f, c}), triangles.push_back({f, e, c});
    }
    triangles.push_back({g, f, e});
    const float uScale = canvas.uScale(), vScale = canvas.vScale(), z = canvas.baseZ();
    const uint32_t at = canvas.allocate(triangles.size() * 3 * sizeof(TextureVertex));
    uint32_t to = at;
    for (const auto& triangle : triangles) {
        for (const Point& q : triangle) {
            canvas.put(to, TextureVertex{uScale * (q.u + p.sourceX), vScale * (q.v + p.sourceY), p.params.color[0], p.firstX + q.x, p.firstY + q.y, z});
            to += static_cast<uint32_t>(sizeof(TextureVertex));
        }
    }
    canvas.applyDepth(p.params);
    canvas.drawTriangles(at, static_cast<int>(triangles.size()));
}

// ---- The transition

namespace {

void call(const std::function<void()>& f) {
    if (f) f();
}

float sine(float v) { return std::fabs(exeSin(v)); }

}  // namespace

Transition::Transition(Services& services, PictureEffects& effects)
    : services_(services), effects_(effects), capture_(services), first_(services), second_(services) {}
Transition::~Transition() = default;

void Transition::rest() {
    capture_.release();
    first_.release();
    second_.release();
    near_ = far_ = sheet_ = nullptr;
}

void Transition::captureScreen(const TransitionScene& scene) {
    capture_.begin();
    services_.canvas->fillRectAtTask(0.0f, 0.0f, whole(width()), whole(height()), kBlack, kModeNormal);
    call(scene.everything);
    capture_.end();
    capture_.setPosition(0.0f, 0.0f);
}

void Transition::captureNew(const TransitionScene& scene) {
    capture_.begin();
    call(scene.newList);
    call(scene.tasks);
    capture_.end();
}

void Transition::begin(const TransitionState& state) {
    ruleSet_ = false;
    if (effects_.rules().early || (state.kind != 27 && state.kind != 42 && state.kind != 43)) return;
    first_.begin();
    capture_.drawPlain();
    first_.end();
}

// Kanon.exe 0x1401e8410, CARTAGRA.exe 0x14024d440.
void Transition::update(TransitionState& state, const TransitionScene& scene, double step) {
    if (state.kind == 19 || state.kind == 20) {
        const int speed = state.param1 >= 0 && !effects_.rules().early ? state.param1 : 100;
        state.wavePhase = static_cast<int>(std::fmod(static_cast<double>(state.wavePhase) + static_cast<double>(speed) * step / 10.0, 360.0));
        const float middle = effects_.rules().early ? whole(truncated(state.length) / 2) : state.length * 0.5f;
        if (state.waveState == 0 && middle <= state.passed) {
            captureNew(scene);
            state.waveState = 1;
            state.oldSide = -1;
        }
    }
    if (state.kind == 29) {
        first_.sepia() = capture_.sepia();
        first_.begin();
        services_.canvas->fillRectAtTask(0.0f, 0.0f, whole(width()), whole(height()), kBlack, kModeNormal);
        call(scene.everything);
        first_.end();
    }
}

// A mosaic: the picture is drawn small into a render, and that part is stretched over the screen again. How small follows
// from the time: `passed` of `length`.
struct Transition::Mosaic {
    float passed = 0.0f, length = 0.0f;
    int power = 3;          // of what is left of the time
    int start = 0, step = 1;  // the widths it steps through, from `start` down, when the second parameter is not above 0
    bool always = false;    // it steps whatever the parameter says
    int largest = 0;        // 0 = none
    int smallest = 0;       // without a first parameter: 0 = an 80th of the screen
    bool exact = false;     // kinds 38 to 41 keep the fraction of the width
};

float Transition::mosaicWidth(const TransitionState& state, const Mosaic& m) const {
    const int divisor = state.param1 >= 1000 ? state.param1 - 1000 : state.param1;
    int smallest = m.smallest ? m.smallest : width() / 80;
    if (divisor > 0) smallest = width() / divisor;  // (the exe divides by zero for a parameter of 1000)
    // A transition shorter than two frames divides by zero in the exe; here it is over then.
    const float left = m.length > 0.0f ? (m.length - m.passed) / m.length : 0.0f;
    float power = left * left * left;
    if (m.power == 4) power = power * left;
    float w = whole(width()) - (1.0f - power) * whole(width() - smallest);
    if (!m.exact) w = whole(truncated(w));
    if (state.param2 < 1 || m.always) {
        for (int v = m.start; v >= m.step; v -= m.step) {
            if (w <= whole(v)) continue;
            w = whole(v);
            break;
        }
    }
    return m.largest != 0 && whole(m.largest) < w ? whole(m.largest) : w;
}

void Transition::shrink(RenderPicture& from, RenderPicture* into, float w, float h, bool smooth) {
    if (!into) return;
    from.shownWidth = w, from.shownHeight = h;
    into->begin();
    from.drawPlain();
    into->end();
    into->sourceWidth = w, into->sourceHeight = h;
    into->smooth = smooth, into->params.linear = smooth;  // +0xf63 and +0xee5
}

// Kinds 31, 32 and 35 to 41 of slot 16.
void Transition::mosaics(const TransitionState& state, const TransitionScene& scene) {
    const float passed = state.passed, length = state.length;
    const int w = width(), h = height(), end = truncated(length);
    const bool smooth = state.param2 > 0;
    const auto rowsFor = [&](float columns) { return whole(truncated(columns) * h / w); };
    const auto into = [&](RenderPicture& render, const std::function<void()>& first, const std::function<void()>& second = {}) {
        render.begin();
        call(first);
        call(second);
        render.end();
    };
    const auto stretched = [&] {
        if (near_) near_->drawPlain();
    };

    switch (state.kind) {
    case 31: {
        const int half = truncated(length * 0.5f);
        int e = truncated(passed);
        if (half < e) {
            e = truncated(length - passed);
            into(capture_, scene.newList, scene.tasks);
        } else {
            into(capture_, scene.oldList, scene.tasks);
        }
        e = std::min(truncated(whole(e) * 0.5f + whole(e) * 0.4f), half);
        const bool early = effects_.rules().early;  // LITBUS_WIN32.exe in 0x4b34d0
        if (early) {
            e = truncated(passed);
            if (half < e) e = truncated(length - passed);
            e = std::min(truncated(whole(e) * 0.6f + whole(e) * 0.2f), half);
        }
        const float small = early ? mosaicWidth(state, {.passed = whole(e), .length = whole(half), .power = 3, .start = w, .step = 5, .smallest = 92})
                                  : mosaicWidth(state, {.passed = whole(e), .length = whole(half), .power = 3, .start = w / 2, .step = 5, .largest = w / 2});
        near_ = effects_.nextRender();
        shrink(capture_, near_, small, rowsFor(small), smooth);
        into(capture_, stretched);
        break;
    }
    case 32: {
        const float e0 = whole(truncated(passed));
        into(capture_, scene.oldList, scene.tasks);
        const int e = std::min(truncated(e0 * 0.6f + e0 * 0.2f), end);
        const float small = mosaicWidth(state, {.passed = whole(e), .length = whole(end), .power = 4, .start = w, .step = 5, .smallest = 16});
        near_ = effects_.nextRender();
        shrink(capture_, near_, small, rowsFor(small), smooth);
        into(capture_, scene.newList, [&] {
            if (near_) near_->drawPlain(0xff - truncated(state.value * 255.0f));
        });
        break;
    }
    case 35: {
        const float from = whole(truncated(length * 0.3f)), to = whole(truncated(length * 0.7f));
        const int half = truncated(length * 0.5f);
        int e = truncated(passed);
        RenderPicture* other = effects_.nextRender();
        const bool second = half < e;
        const int alpha = truncated(second ? (to - passed) / (length * 0.4f) * 255.0f : (passed - from) / (length * 0.4f) * 255.0f);
        const bool mixed = second ? passed <= to : from <= passed;
        if (other) into(*other, second ? scene.oldList : scene.newList, scene.tasks);
        into(capture_, second ? scene.newList : scene.oldList, [&] {
            if (other && mixed) other->drawPlain(alpha);
        });
        if (second) e = truncated(length - passed);
        e = std::min(truncated(whole(e) * 0.5f + whole(half) * 0.4f), half);
        // (No largest width here: with a second parameter the first frames keep the whole width. Kanon.exe 0x1401e8930.)
        const float small = mosaicWidth(state, {.passed = whole(e), .length = whole(half), .power = 3, .start = w / 2, .step = 1});
        near_ = effects_.nextRender();
        shrink(capture_, near_, small, rowsFor(small), false);
        into(capture_, stretched);
        break;
    }
    case 36:
    case 37: {
        const bool is37 = state.kind == 37;
        const int e0 = state.mosaicMode != 0 ? truncated(passed) : end - truncated(passed);
        const int e = std::min(truncated(whole(e0) * 0.6f + whole(end) * (is37 ? 0.3f : 0.37f)), end);
        const float small = mosaicWidth(state, {.passed = whole(e), .length = whole(end), .power = 3, .start = is37 ? w / 2 : w / 4, .step = 1,
                                                .always = is37, .largest = w / 2});
        near_ = effects_.nextRender();
        if (is37 || state.mosaicMode == 0) {
            far_ = effects_.nextRender(false);
            if (!far_) break;
            into(*far_, scene.newList);
            shrink(*far_, near_, small, rowsFor(small), false);
            break;
        }
        shrink(capture_, near_, small, rowsFor(small), false);
        capture_.shownWidth = capture_.sourceWidth, capture_.shownHeight = capture_.sourceHeight;
        if (state.mosaicMode != 2) break;
        const int e2 = std::min(truncated(whole(end - truncated(passed)) * 0.5f + whole(end) * 0.4f), end);
        const float small2 = mosaicWidth(state, {.passed = whole(e2), .length = whole(end), .power = 3, .start = w / 2, .step = 1});
        far_ = effects_.nextRender();
        RenderPicture* next = effects_.nextRender(false);
        if (!far_ || !next) break;
        into(*next, scene.newList);
        shrink(*next, far_, small2, rowsFor(small2), false);
        break;
    }
    default: {  // 38 to 41
        const bool old = state.kind == 38 || state.kind == 40;
        into(capture_, old ? scene.oldList : scene.newList, scene.tasks);
        const float limit = whole(end);
        const float e = std::min(old ? length * 0.15f + passed * 0.8f : length - passed, limit);
        const float small = mosaicWidth(state, {.passed = e, .length = limit, .power = 4, .start = w / 2, .step = 1, .largest = w / 2, .exact = true});
        near_ = effects_.nextRender();
        shrink(capture_, near_, small, whole(h) * small / whole(w), smooth);
        into(capture_, stretched);
        break;
    }
    }
}

// The rule picture's part that is shown. Kanon.exe asks whether the picture is larger than the screen, but its size is the
// part's from the first call on: a sideways scroll is lost at once, one up or down is kept only while the first parameter
// is below 0 (0x1401e8930, 0x1401eb260, 0x140113640; a slip of all four).
EffectPicture Transition::placedRule(const TransitionState& state) {
    EffectPicture r = state.rule;
    const float w = whole(width()), h = whole(height());
    int x = 0, y = 0;
    if (!ruleSet_) {
        ruleX_ = r.sourceX, ruleY_ = r.sourceY;
        if (w < r.width) x = truncated(state.scrollX + 0.0f);
        if (h < r.height) y = truncated(state.scrollY + 0.0f);
        ruleSet_ = true;
    }
    y += state.param1;
    ruleX_ = whole(x < 0 ? truncated(ruleX_) : x);
    ruleY_ = whole(y < 0 ? truncated(ruleY_) : y);
    r.sourceX = ruleX_, r.sourceY = ruleY_;
    r.width = r.sourceWidth = w, r.height = r.sourceHeight = h;
    return r;
}

// One of the pictures that grow out of the old one and fade (kinds 27 and 28).
void Transition::echo(RenderPicture& picture, int step, int half) {
    if (half <= 0) return;
    picture.setScale(whole(step) * 0.35f / whole(half) + 1.0f, whole(width() / 2), whole(height() / 2));
    const float swing = sine(whole(step) * kPi / whole(half * 2));
    picture.draw(truncated(sine(swing * kPi * 0.5f) * 120.0f));
    picture.setScale(1.0f, 0.0f, 0.0f);
}

void Transition::zoomBlur(RenderPicture& picture, float amount) {
    const float scales[7] = {amount * 6.0f + 1.0f, amount * 5.0f + 1.0f, amount * 4.0f + 1.0f, amount * 3.0f + 1.0f, amount + amount + 1.0f,
                             amount + 1.0f, 1.0f};
    for (int i = 0; i < 7; ++i) {
        picture.setScale(scales[i], whole(width() / 2), whole(height() / 2));
        picture.draw(i == 0 ? 0xff : 0x50);
    }
    picture.setScale(1.0f, 0.0f, 0.0f);
}

// Kanon.exe 0x1401e8930, CARTAGRA.exe 0x14024d900, LUNARiA.exe 0x1401e5ef0, AIR.exe 0x1401ee420.
void Transition::prepare(TransitionState& state, const TransitionScene& scene, bool oldSideMoves, bool mayCapture) {
    near_ = far_ = sheet_ = nullptr;
    if (!state.running) return;
    const int kind = state.kind;
    const bool mosaic = kind == 31 || kind == 32 || (kind >= 35 && kind <= 41);
    if ((!mosaic || kind == 37) && (state.oldSide == -2 || state.oldSide == 2) && (state.oldMoves || oldSideMoves) && mayCapture) {
        state.oldSide = -2;
        state.oldMoves = true;
        capture_.begin();
        services_.canvas->clipShape(0, 0, 0, 0, 0);
        call(scene.oldList);
        call(scene.tasks);
        call(scene.windowFaces);
        capture_.end();
    }
    if (mosaic) mosaics(state, scene);

    const float passed = state.passed, length = state.length;
    if (kind == 27 && effects_.rules().early) {
        // Nothing: the echoes are drawn of the old picture itself.
    } else if (kind == 27) {
        first_.begin();
        call(scene.newList);
        call(scene.tasks);
        const int alpha = truncated(state.value * -255.0f) * 2 + 0xff;
        if (alpha > 0) capture_.drawPlain(alpha);
        first_.end();
    } else if (kind == 28) {
        first_.begin();
        capture_.setPosition(0.0f, 0.0f);
        const float half = length * 0.5f;
        if (passed < half) capture_.draw(0xff);
        const int count = half < 12.0f ? truncated(half) : 12;
        const int end = truncated(length);
        for (int i = 0; i < count; ++i) {
            int t = truncated(passed - whole(i) * length / whole(count));
            if (t < 0) continue;
            t = std::min(t, end);
            echo(capture_, t <= end / 2 ? t : end - t, end / 2);
        }
        first_.end();
    } else if (kind == 42 || kind == 43) {
        second_.begin();
        call(scene.newList);
        call(scene.tasks);
        second_.end();
        first_.begin();
        float e = passed;
        if (state.param1 == 1) {
            e = e + e;
            if (length <= e) e = length + length - e;
        }
        zoomBlur(capture_, e * 0.04f / length);  // (a length of 0 is not asked for: the exe draws its seven pictures of no size too)
        first_.end();
    } else if (kind == 18 && state.hasRule) {
        capture_.setPosition(0.0f, 0.0f);
        const EffectPicture rule = placedRule(state);
        if (!effects_.rules().early) sheet_ = effects_.sheetMask(capture_.view(), rule, 255.0f - state.value * 255.0f);
    }
}

Transition::Under Transition::under(const TransitionState& state) const {
    Under u;
    if (!state.running) return u;
    const float w = whole(width()), h = whole(height());
    const bool lasts = state.length != 0.0f;
    switch (state.kind) {
    case 19:
    case 20:
        u.black = !services_.canvas->drawingRender();
        u.newList = !u.black;
        break;
    case 21:
        if (lasts) u.shiftX = -(w - state.value * w);
        u.clear = true;
        break;
    case 22:
        if (lasts) u.shiftX = w - state.value * w;
        u.clear = true;
        break;
    case 23:
        if (lasts) u.shiftY = -(h - state.value * h);
        u.clear = true;
        break;
    case 24:
        if (lasts) u.shiftY = h - state.value * h;
        u.clear = true;
        break;
    case 31:
    case 32:
    case 35:
    case 36:
    case 37: u.newList = false; break;
    default: break;
    }
    return u;
}

// Kinds 19 and 20: every row or column is moved by a cosine that runs, more and more until the middle, where the screen is black.
void Transition::waves(const TransitionState& state) {
    if (!capture_.filled()) return;
    Canvas& canvas = *services_.canvas;
    const bool early = effects_.rules().early;
    const float e = state.passed, length = state.length, half = early ? whole(truncated(length) / 2) : length * 0.5f;
    const float m = std::fmod(early ? whole(truncated(e)) : e, half);
    const bool isNew = state.waveState == 1 || state.waveState == 3;
    const bool onlyHalf = state.waveState >= 2;  // one of the two sides is black anyway: it takes the whole time
    const int dark = truncated(onlyHalf ? e * 255.0f / length : m * 255.0f / half);
    const EffectPicture picture = capture_.view();
    DrawParams params = picture.params;
    if (early) params.linear = false;  // LITBUS_WIN32.exe: the capture as 0x4f1a40 left it, nothing readied it for drawing
    canvas.beginBatch(params, params.texture, height() * 2);
    if (state.kind == 19) {
        const float reach = state.param2 > 0 && !early ? whole(state.param2) : 120.0f;
        float a;
        if (!isNew) {
            a = (1.0f - sine((1.0f - m / half) * kPi * 0.5f)) * reach;
            if (early) a = a * whole(height()) / 544.0f;  // LITBUS_WIN32.exe 0x4b4e53: for the old picture alone
            if (onlyHalf) a = (1.0f - sine((length - e) * kPi / (length + length))) * reach;
        } else {
            a = reach - sine(m / half * kPi * 0.5f) * reach;
            if (onlyHalf) a = reach - sine(e * kPi / (length + length)) * reach;
        }
        for (int y = 0; y < height(); ++y) {
            const float x = exeCos((whole(y) * 1.5f + whole(state.wavePhase)) * kPi / 180.0f) * a;
            canvas.batchRect(params, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, picture.x + x, picture.y + whole(y), whole(width()), 1.0f, 0.0f,
                             whole(y), whole(width()), 1.0f);
        }
    } else {
        float way = m;
        // LITBUS_WIN32.exe takes the time off 120 for the second half, before it looks how far that is in its half (slip).
        if (early && isNew && !onlyHalf && half != 0.0f) way = whole(truncated(120.0f - e) % truncated(half));
        float a = (1.0f - sine((1.0f - way / half) * kPi * 0.5f)) * 60.0f * whole(height()) / 544.0f;
        if (onlyHalf && !isNew) a = (1.0f - sine((length - e) * kPi / (length + length))) * 60.0f;
        if (onlyHalf && isNew) a = sine((120.0f - e) * kPi / (length + length)) * 60.0f;  // 120 for the length: a slip of the exes
        for (int x = 0; x < width(); ++x) {
            const float y = exeCos((whole(x) * 1.5f + whole(state.wavePhase)) * kPi / 180.0f) * a;
            canvas.batchColumn(params, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, whole(x), y, 1.0f, whole(height()), whole(x), 0.0f, height());
        }
    }
    canvas.endBatch(params);
    const uint32_t alpha = static_cast<uint32_t>(std::min(isNew ? 0xff - dark : dark, 0xff));
    canvas.fillRectAtTask(0.0f, 0.0f, whole(width()), whole(height()), alpha << 24, kModeNormal);
}

// Kind 29: the page turns over the middle column; the other side of it is the new screen.
void Transition::pageTurn(const TransitionState& state) {
    const float half = whole(width() / 2), h = whole(height());
    if (state.length * 0.5f > state.passed) {
        capture_.setPart(0.0f, 0.0f, 0.0f, 0.0f, half, h);
        capture_.setTurn(state.passed * 180.0f / state.length, half);
        capture_.draw(0xff);
        capture_.setTurn(0.0f, 0.0f);
        capture_.setPart(half, 0.0f, half, 0.0f, half, h);
        capture_.draw(0xff);
    } else {
        capture_.setPart(half, 0.0f, half, 0.0f, half, h);
        capture_.draw(0xff);
        first_.setPart(half, 0.0f, half, 0.0f, half, h);
        first_.setTurn(state.passed * 180.0f / state.length - 180.0f, 0.0f);
        first_.draw(0xff);
        first_.setTurn(0.0f, 0.0f);
    }
}

// Kind 44, AIR.exe 0x1401f0eb0: nine slats of uneven height that shrink towards their lower edges at once; the first parameter
// moves the borders by a few pixels. The numbers are for a screen 720 high, whatever the screen's height.
void Transition::slats(const TransitionState& state) {
    std::array<int, 10> edge{0, 76, 149, 238, 330, 420, 502, 580, 649, 720};
    switch (state.param1) {
    case 1: edge[1] -= 5, edge[2] += 15; break;
    case 2: edge[2] += 5, edge[3] += 15; break;
    case 3: edge[3] += 10; break;
    case 5: edge[5] -= 10, edge[6] += 10; break;
    case 6:
    case 7: edge[static_cast<size_t>(state.param1)] -= 10; break;
    default: break;
    }
    const int end = truncated(state.length), left = truncated(state.length - state.passed);
    if (end == 0) return;
    const EffectPicture p = capture_.view();
    for (size_t j = 9; j-- > 0;) {
        const int high = edge[j + 1] - edge[j];
        const int n = high * left / end;
        if (n <= 0) continue;
        effects_.strip(p, 0xff, p.x, p.y + whole(edge[j]) + whole(high) - whole(n), p.sourceX, whole(edge[j]) + p.sourceY + whole(high) - whole(n),
                       truncated(p.width), n);
    }
}

// Kind 27 of LITBUS_WIN32.exe, 0x4b3a70 case 0x274b: the picture that is kept, then three echoes of it that start a sixth of the
// length after each other and last two thirds of it, in the second half the last one first. The screen captures the new picture
// in the place of the old one at the middle (Screen::prepareDraw).
void Transition::earlyEchoes(const TransitionState& state, float left) {
    capture_.draw(truncated(sine(left * kPi / 510.0f) * 255.0f));
    const int length = truncated(state.length), lasts = length * 4 / 6;
    const bool lastFirst = whole(length / 2) <= state.passed;
    for (int n = 0; n < 3; ++n) {
        const int i = lastFirst ? 2 - n : n;
        int t = truncated(state.passed - whole(length * i / 6));
        if (t < 0) continue;
        t = std::min(t, lasts);
        if (lasts / 2 < t) t = lasts - t;
        const int half = lasts / 2;
        if (lasts == 0 || half == 0) continue;  // the exe would divide by it
        // It gives the echo a scale here, 1 + 0.75 t / lasts about the middle, and takes it back behind the loop: into the picture's
        // movement (+0x1404), which only a picture's update carries over to what is drawn. So no echo is ever scaled (exe slip).
        capture_.draw(truncated(sine(whole(t) * kPi / whole(half * 2)) * 180.0f));
    }
}

// Kanon.exe 0x1401eb260, CARTAGRA.exe 0x14024ff80, LUNARiA.exe 0x1401e8770, AIR.exe 0x1401f0eb0.
void Transition::drawOver(const TransitionState& state, const TransitionScene& scene) {
    const int kind = state.kind;
    if (!state.running || (state.oldSide >= 0 && kind != 31 && kind != 35 && kind != 36 && kind != 37)) return;
    Canvas& canvas = *services_.canvas;
    canvas.clipShape(0, 0, 0, 0, 0);

    const float w = whole(width()), h = whole(height());
    const bool early = effects_.rules().early;
    float left = 255.0f - state.value * 255.0f;       // how much of the old screen is there
    if (early) left = whole(0xff - truncated(state.value * 255.0f));
    if (early && state.oldSide >= 0) return;  // LITBUS_WIN32.exe 0x4b3a70: also the mosaic, while the old pictures move (exe)
    const float time = state.length - state.passed;
    const int length = truncated(state.length);
    const bool lasts = state.length != 0.0f, otherSide = state.param2 == 1;
    const int faded = truncated(left);
    // How the old screen fades over what a kind has made of the new one.
    const auto late = [&] { return truncated((1.0f - sine((255.0f - left) * kPi / 510.0f)) * 255.0f); };

    capture_.setPosition(0.0f, 0.0f);
    capture_.steps = kind >= 1 && kind <= 17 && kind != 12 && kind != 13 && kind != 6 ? static_cast<int16_t>(state.param1) : int16_t{0};
    // Kinds 12 and 13. The rows are cut at the picture's height, which is now half the screen, but counted from the source's
    // corner, half a screen down. So those of the lower half come out with a height below 0 and reach back up to the middle:
    // the lower half of 12 shrinks upwards, that of 13 stays until the last (a slip of all four; no script has either).
    const auto halves = [&](bool bottomFirst) {
        const float half = whole(height() / 2);
        capture_.setSource(0.0f, 0.0f, w, half);
        if (bottomFirst)
            effects_.rowsFromBottom(capture_.view(), time, length, false);
        else
            effects_.rowsFromTop(capture_.view(), time, length, false);
        capture_.setPosition(0.0f, half);
        capture_.setSource(0.0f, half, w, half);
        if (bottomFirst)
            effects_.rowsFromTop(capture_.view(), time, length, false);
        else
            effects_.rowsFromBottom(capture_.view(), time, length, false);
    };

    switch (kind) {
    case 1: effects_.columnsFromLeft(capture_.view(), time, length, otherSide); break;
    case 2: effects_.softFromLeft(capture_.view(), time, length); break;
    case 3: effects_.columnsFromRight(capture_.view(), time, length, otherSide); break;
    case 4: effects_.softFromRight(capture_.view(), time, length); break;
    case 5: effects_.columnsFromMiddle(capture_.view(), time, length); break;
    case 7: effects_.rowsFromTop(capture_.view(), time, length, otherSide); break;
    case 8: effects_.softFromTop(capture_.view(), time, length); break;
    case 9: effects_.rowsFromBottom(capture_.view(), time, length, otherSide); break;
    case 10: effects_.softFromBottom(capture_.view(), time, length); break;
    case 11: effects_.softFromBothEnds(capture_.view(), time, length); break;
    case 12: halves(true); break;
    case 13: halves(false); break;
    case 14: effects_.allColumns(capture_.view(), time, length, false); break;
    case 15: effects_.allColumns(capture_.view(), time, length, true); break;
    case 16: effects_.allRows(capture_.view(), time, length, false); break;
    case 17: effects_.allRows(capture_.view(), time, length, true); break;
    case 18: {
        if (!lasts) break;
        if (effects_.rules().setsMaskWidth) {  // taken over when the next pass begins
            float edge = state.param2 < 1 ? 0.5f : std::min(whole(state.param2) / 255.0f, 1.0f);
            if (edge == 0.0f) edge = 0.5f;
            canvas.rules().maskWidth = 1.0f / edge;
        }
        if (sheet_)
            effects_.drawThrough(capture_.view(), sheet_->view());
        else if (state.hasRule)
            effects_.ruleWipe(capture_.view(), placedRule(state), left, state.ruleMode);
        break;
    }
    case 19:
        if (lasts) waves(state);
        break;
    case 20:
        if (lasts)
            waves(state);
        else if (effects_.rules().wavesWithoutLengthTurnPage)
            pageTurn(state);  // behind its question for the length: the turn is no number
        break;
    case 21:
    case 22:
    case 23:
    case 24: {
        const bool across = kind <= 22;
        const float way = lasts ? (across ? w : h) * state.value : 0.0f, shift = kind == 21 || kind == 23 ? 0.0f + way : 0.0f - way;  // (0 - 0 is 0, not -0)
        capture_.setPosition(across ? shift : 0.0f, across ? 0.0f : shift);
        capture_.draw(0xff);
        break;
    }
    case 25: effects_.framesFromEdge(capture_.view(), time, length); break;
    case 26: effects_.framesFromMiddle(capture_.view(), time, length); break;
    case 27: {
        if (!lasts) break;
        if (early) {
            earlyEchoes(state, left);
            break;
        }
        first_.setPosition(0.0f, 0.0f);
        first_.draw(truncated(sine(left * kPi / 510.0f) * 255.0f));
        const float middle = state.length * 0.5f;
        const int count = middle < 12.0f ? truncated(middle) : 12, half = length / 2;
        for (int i = 0; i < count; ++i) {
            if (middle <= state.passed) {
                const int t = truncated(time - whole(i) * state.length / whole(count));
                if (t > 0) echo(first_, std::min(t, half), half);
            } else {
                int t = truncated(state.passed - whole(i) * state.length / whole(count));
                if (t < 0) continue;
                t = std::min(t, length);
                echo(first_, t <= half ? t : length - t, half);
            }
        }
        break;
    }
    case 28: first_.drawPlain(faded); break;
    case 29:
        if (lasts) pageTurn(state);
        break;
    case 30: effects_.diagonal(capture_.view(), state.passed, length); break;
    case 31:
    case 32:
    case 35:
        if (lasts) capture_.draw(0xff);
        break;
    case 33: effects_.randomRows(capture_.view(), time, length); break;
    case 34: effects_.randomColumns(capture_.view(), time, length); break;
    case 36:
        if (!lasts) break;
        if (state.mosaicMode == 0) {
            if (near_) near_->drawPlain();
            capture_.draw(late());
        } else {
            if (state.mosaicMode == 1)
                call(scene.newList);
            else if (far_)
                far_->drawPlain();
            if (near_) near_->drawPlain(late());
        }
        break;
    case 37:
        if (!lasts) break;
        if (near_) near_->drawPlain();
        capture_.draw(truncated(std::max(0.0f, (left - 128.0f) + (left - 128.0f))));
        break;
    case 42:
    case 43:
        if (!lasts) break;
        if (kind == 43) {
            second_.setPosition(0.0f, 0.0f);
            second_.draw(0xff);
            const float middle = state.length * 0.5f;
            zoomBlur(second_, state.passed < middle ? 0.04f : (middle - (state.passed - middle)) * 0.04f / middle);
        }
        first_.setPosition(0.0f, 0.0f);
        // Kind 43 jumps past the first sine of kind 42 (Kanon.exe 0x1401edae2 to 0x1401ed871): its copy fades by one sine alone.
        if (kind == 43)
            first_.draw(truncated(std::fabs(sine(left * kPi / 510.0f)) * 255.0f));
        else
            first_.draw(truncated(std::fabs(sine(std::fabs(sine(left * kPi / 510.0f)) * kPi * 0.5f)) * 255.0f));
        break;
    case 40:
    case 41:
        if (lasts || !effects_.rules().mosaicFadesApart) capture_.draw(faded);
        break;
    case 44:
        if (effects_.rules().slats) {
            slats(state);
            break;
        }
        [[fallthrough]];
    default: capture_.draw(faded); break;  // a plain fade: also 0, 6, 38, 39 and every unknown number
    }
}

}  // namespace nyan::luca

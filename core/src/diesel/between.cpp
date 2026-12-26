#include "nyan/diesel/between.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>

namespace nyan::diesel {

namespace {

float mixf(float a, float b, float f) { return a + (b - a) * f; }
template <size_t N>
void mixArray(std::array<float, N>& m, const std::array<float, N>& a, const std::array<float, N>& b, float f) {
    for (size_t i = 0; i < N; ++i) m[i] = mixf(a[i], b[i], f);
}

// What a mix cannot change: the same picture, part and way of drawing on both sides. (Not
// takeLastFrame: the frame's own draw took that picture, the next frame shows the same one.)
bool sameLook(const DrawItem& a, const DrawItem& b) {
    const auto &fa = a.filter, &fb = b.filter;
    return a.kind == b.kind && a.texture == b.texture && a.picture == b.picture && a.subresource == b.subresource &&
           a.subRect == b.subRect && a.glyph == b.glyph && a.textureWidth == b.textureWidth &&
           a.textureHeight == b.textureHeight && a.srcX == b.srcX && a.srcY == b.srcY && a.srcW == b.srcW &&
           a.srcH == b.srcH && a.partUv == b.partUv && a.uv == b.uv && a.blendMode == b.blendMode &&
           a.filtering == b.filtering && a.transitionRule == b.transitionRule && a.dither == b.dither &&
           a.ditherTexture == b.ditherTexture && a.displacementMap == b.displacementMap && a.target == b.target &&
           a.mask == b.mask && a.maskInverse == b.maskInverse && a.renderTarget == b.renderTarget && a.screen == b.screen &&
           a.capture == b.capture && a.screenPicture == b.screenPicture && a.movie == b.movie &&
           a.movieAlpha == b.movieAlpha && !a.shadow == !b.shadow && !a.particles == !b.particles && !a.model == !b.model &&
           !a.mesh == !b.mesh && fa.wrap == fb.wrap && fa.shadingLevel == fb.shadingLevel && fa.ripple() == fb.ripple() &&
           fa.raster() == fb.raster() && fa.radial() == fb.radial() && fa.directionalBlur() == fb.directionalBlur() &&
           fa.lens() == fb.lens() && fa.shading() == fb.shading() && fa.negaposiOn() == fb.negaposiOn() &&
           fa.monochromeOn() == fb.monochromeOn() && fa.sepiaOn() == fb.sepiaOn() &&
           fa.colorLevelOn() == fb.colorLevelOn() && fa.hsvOn() == fb.hsvOn();
}

bool sameFilter(const TextureFilter& a, const TextureFilter& b) {
    return a.radialCenter == b.radialCenter && a.radialPower == b.radialPower && a.directional == b.directional &&
           a.directionalPower == b.directionalPower && a.rippleCenter == b.rippleCenter && a.ripplePhase == b.ripplePhase &&
           a.rippleFrequency == b.rippleFrequency && a.ripplePower == b.ripplePower && a.rasterRotate == b.rasterRotate &&
           a.rasterPhase == b.rasterPhase && a.rasterFrequency == b.rasterFrequency && a.rasterPower == b.rasterPower &&
           a.lensCenter == b.lensCenter && a.lensRadius == b.lensRadius && a.lensDistance == b.lensDistance &&
           a.shadingPower == b.shadingPower && a.shadingDensity == b.shadingDensity && a.negaposi == b.negaposi &&
           a.monochrome == b.monochrome && a.sepia == b.sepia && a.colorLevel == b.colorLevel && a.hsv == b.hsv;
}

// Whether the values mixPlain mixes are the same on both sides.
bool samePlain(const DrawItem& a, const DrawItem& b) {
    return a.quad.corner == b.quad.corner && a.color == b.color && a.uvOffsetX == b.uvOffsetX && a.uvOffsetY == b.uvOffsetY &&
           a.transitionNow == b.transitionNow && a.transitionRate == b.transitionRate && a.ditherX == b.ditherX &&
           a.ditherY == b.ditherY && a.displacementScaleX == b.displacementScaleX &&
           a.displacementScaleY == b.displacementScaleY && sameFilter(a.filter, b.filter);
}

// A quad's signed area on the screen (corners: top left, top right, bottom left, bottom right).
float quadArea(const SpriteQuad& q) {
    const auto& c = q.corner;
    const int order[4] = {0, 1, 3, 2};
    float sum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const auto& p = c[static_cast<size_t>(order[i])];
        const auto& n = c[static_cast<size_t>(order[(i + 1) % 4])];
        sum += p[0] * n[1] - n[0] * p[1];
    }
    return sum * 0.5f;
}

// Motion a straight line would draw badly between the two frames: a turn of more than 30 degrees,
// a flip, or corners whose midway quad shrinks below three quarters of both ends (a fast spin or
// zoom burst): the exe shows those stepping, so they stay as the frame drew them.
bool bendsTooMuch(const SpriteQuad& a, const SpriteQuad& b) {
    auto edge = [](const SpriteQuad& q) {
        return std::array<float, 2>{q.corner[1][0] - q.corner[0][0], q.corner[1][1] - q.corner[0][1]};
    };
    auto ea = edge(a), eb = edge(b);
    float cross = ea[0] * eb[1] - ea[1] * eb[0], dot = ea[0] * eb[0] + ea[1] * eb[1];
    if ((ea[0] != 0.0f || ea[1] != 0.0f) && (eb[0] != 0.0f || eb[1] != 0.0f) &&
        std::fabs(std::atan2(cross, dot)) > 0.5235988f)
        return true;
    float aa = quadArea(a), ab = quadArea(b);
    if ((aa > 0.0f && ab < 0.0f) || (aa < 0.0f && ab > 0.0f)) return true;
    SpriteQuad m;
    for (size_t i = 0; i < 4; ++i) mixArray(m.corner[i], a.corner[i], b.corner[i], 0.5f);
    float small = std::min(std::fabs(aa), std::fabs(ab));
    return small > 1.0f && std::fabs(quadArea(m)) < 0.75f * small;
}

// A phase that wraps at 1, the shortest way round (none: too near half a turn to tell).
std::optional<float> mixPhase(float a, float b, float f) {
    float d = b - a;
    d -= std::round(d);
    if (std::fabs(d) > 0.45f) return std::nullopt;
    return a + d * f;
}

// Every plain value of an item that changes smoothly; false where a phase cannot.
bool mixPlain(DrawItem& m, const DrawItem& a, const DrawItem& b, float f) {
    for (size_t i = 0; i < 4; ++i) {
        mixArray(m.quad.corner[i], a.quad.corner[i], b.quad.corner[i], f);
        mixArray(m.color[i], a.color[i], b.color[i], f);
    }
    m.uvOffsetX = mixf(a.uvOffsetX, b.uvOffsetX, f);
    m.uvOffsetY = mixf(a.uvOffsetY, b.uvOffsetY, f);
    m.transitionNow = mixf(a.transitionNow, b.transitionNow, f);
    m.transitionRate = mixf(a.transitionRate, b.transitionRate, f);
    m.ditherX = mixf(a.ditherX, b.ditherX, f);
    m.ditherY = mixf(a.ditherY, b.ditherY, f);
    m.displacementScaleX = mixf(a.displacementScaleX, b.displacementScaleX, f);
    m.displacementScaleY = mixf(a.displacementScaleY, b.displacementScaleY, f);
    auto& o = m.filter;
    const auto &x = a.filter, &y = b.filter;
    mixArray(o.radialCenter, x.radialCenter, y.radialCenter, f);
    mixArray(o.directional, x.directional, y.directional, f);
    mixArray(o.rippleCenter, x.rippleCenter, y.rippleCenter, f);
    mixArray(o.lensCenter, x.lensCenter, y.lensCenter, f);
    o.radialPower = mixf(x.radialPower, y.radialPower, f);
    o.directionalPower = mixf(x.directionalPower, y.directionalPower, f);
    o.rippleFrequency = mixf(x.rippleFrequency, y.rippleFrequency, f);
    o.ripplePower = mixf(x.ripplePower, y.ripplePower, f);
    o.rasterRotate = mixf(x.rasterRotate, y.rasterRotate, f);
    o.rasterFrequency = mixf(x.rasterFrequency, y.rasterFrequency, f);
    o.rasterPower = mixf(x.rasterPower, y.rasterPower, f);
    o.lensRadius = mixf(x.lensRadius, y.lensRadius, f);
    o.lensDistance = mixf(x.lensDistance, y.lensDistance, f);
    o.shadingPower = mixf(x.shadingPower, y.shadingPower, f);
    o.shadingDensity = mixf(x.shadingDensity, y.shadingDensity, f);
    o.negaposi = mixf(x.negaposi, y.negaposi, f);
    o.sepia = mixf(x.sepia, y.sepia, f);
    mixArray(o.monochrome, x.monochrome, y.monochrome, f);
    mixArray(o.colorLevel, x.colorLevel, y.colorLevel, f);
    mixArray(o.hsv, x.hsv, y.hsv, f);
    auto ripple = mixPhase(x.ripplePhase, y.ripplePhase, f), raster = mixPhase(x.rasterPhase, y.rasterPhase, f);
    if (!ripple || !raster) return false;
    o.ripplePhase = *ripple;
    o.rasterPhase = *raster;
    return true;
}

void mixVertex(ParticleVertex& m, const ParticleVertex& a, const ParticleVertex& b, float f) {
    m.x = mixf(a.x, b.x, f), m.y = mixf(a.y, b.y, f), m.z = mixf(a.z, b.z, f), m.w = mixf(a.w, b.w, f);
    mixArray(m.color, a.color, b.color, f);
}

bool sameVertex(const ParticleVertex& a, const ParticleVertex& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w && a.u == b.u && a.v == b.v && a.color == b.color;
}

// A particle's quad where it is on its target, to judge its turn by (any scale does).
std::optional<SpriteQuad> particleQuad(const ParticleVertex* v) {
    SpriteQuad q;
    for (size_t k = 0; k < 4; ++k) {
        if (!(v[k].w > 0.0f)) return std::nullopt;
        q.corner[k] = {v[k].x / v[k].w * 1000.0f, v[k].y / v[k].w * 1000.0f, 1.0f};
    }
    return q;
}

// The particles, each paired with itself in the same life. One that turns too far for a straight
// line keeps its frame's shape and only its place moves.
std::shared_ptr<const ParticleBatch> mixParticles(const std::shared_ptr<const ParticleBatch>& a, const ParticleBatch& b, float f) {
    if (a->ids.size() * 4 != a->vertices.size() || b.ids.size() * 4 != b.vertices.size()) return nullptr;
    std::unordered_map<uint64_t, size_t> next;
    next.reserve(b.ids.size());
    for (size_t i = 0; i < b.ids.size(); ++i) next.emplace(b.ids[i], i);
    std::shared_ptr<ParticleBatch> m;
    for (size_t i = 0; i < a->ids.size(); ++i) {
        auto it = next.find(a->ids[i]);
        if (it == next.end()) continue;
        const ParticleVertex *va = &a->vertices[i * 4], *vb = &b.vertices[it->second * 4];
        const auto qa = particleQuad(va), qb = particleQuad(vb);
        if (!qa || !qb) continue;  // behind the eye
        if (std::equal(va, va + 4, vb, sameVertex)) continue;  // at rest
        if (!m) m = std::make_shared<ParticleBatch>(*a);
        ParticleVertex* vm = &m->vertices[i * 4];
        if (!bendsTooMuch(*qa, *qb)) {
            for (size_t k = 0; k < 4; ++k) mixVertex(vm[k], va[k], vb[k], f);
            continue;
        }
        float d[4] = {};
        for (size_t k = 0; k < 4; ++k) {
            d[0] += vb[k].x - va[k].x, d[1] += vb[k].y - va[k].y, d[2] += vb[k].z - va[k].z, d[3] += vb[k].w - va[k].w;
        }
        for (size_t k = 0; k < 4; ++k) {
            vm[k].x += d[0] * 0.25f * f, vm[k].y += d[1] * 0.25f * f, vm[k].z += d[2] * 0.25f * f, vm[k].w += d[3] * 0.25f * f;
            mixArray(vm[k].color, va[k].color, vb[k].color, f);
        }
    }
    return m;
}

// The angle between two directions is over 30 degrees (or one has no length).
bool turnsTooFar(const float* a, const float* b, size_t stride) {
    float aa = 0.0f, bb = 0.0f, ab = 0.0f;
    for (size_t k = 0; k < 3; ++k) {
        const float x = a[k * stride], y = b[k * stride];
        aa += x * x, bb += y * y, ab += x * y;
    }
    if (aa == 0.0f && bb == 0.0f) return false;
    return !(ab > 0.8660254f * std::sqrt(aa * bb));
}

void mixScroll(std::array<float, 2>& m, const std::array<float, 2>& a, const std::array<float, 2>& b, float f) {
    for (size_t k = 0; k < 2; ++k) m[k] = mixPhase(a[k], b[k], f).value_or(a[k]);
}

// A model's meshes with their matrices and materials, and the scene they are drawn in. A camera that
// turns over 30 degrees in a frame, or a mesh that does, is as good as cut and stays the frame's. The
// morphed vertices (a face's) are the frame's.
std::shared_ptr<const ModelBatch> mixModel(const ModelBatch& a, const ModelBatch& b, float f) {
    auto m = std::make_shared<ModelBatch>(a);
    // The view's axes are the columns of view x projection (its depth: w for a perspective).
    bool cameraCut = false;
    for (size_t c : {size_t{0}, size_t{1}, size_t{2}}) {
        cameraCut |= turnsTooFar(&a.viewProjection[c], &b.viewProjection[c], 4);
    }
    if (cameraCut) return nullptr;
    mixArray(m->viewProjection, a.viewProjection, b.viewProjection, f);
    mixArray(m->eye, a.eye, b.eye, f);
    mixArray(m->lightColor, a.lightColor, b.lightColor, f);
    if (!turnsTooFar(a.lightDirection.data(), b.lightDirection.data(), 1)) {
        mixArray(m->lightDirection, a.lightDirection, b.lightDirection, f);
        float len = 0.0f;
        for (float x : m->lightDirection) len += x * x;
        if (len > 0.0f) {
            for (float& x : m->lightDirection) x /= std::sqrt(len);
        }
    }
    if (a.lights.size() == b.lights.size()) {
        for (size_t i = 0; i < a.lights.size(); ++i) {
            const auto &x = a.lights[i], &y = b.lights[i];
            auto& o = m->lights[i];
            mixArray(o.position, x.position, y.position, f);
            mixArray(o.color, x.color, y.color, f);
            mixArray(o.lookAt, x.lookAt, y.lookAt, f);
            o.power = mixf(x.power, y.power, f);
            o.size = mixf(x.size, y.size, f);
        }
    }
    if (a.fog == b.fog) {
        m->fogNear = mixf(a.fogNear, b.fogNear, f);
        m->fogFar = mixf(a.fogFar, b.fogFar, f);
        mixArray(m->fogColor, a.fogColor, b.fogColor, f);
    }
    mixArray(m->color, a.color, b.color, f);
    if (a.meshes.size() != b.meshes.size()) return m;
    for (size_t i = 0; i < a.meshes.size(); ++i) {
        const auto &x = a.meshes[i], &y = b.meshes[i];
        auto& o = m->meshes[i];
        // (SQSprite3D makes its quad's file anew each time: the same picture and shape by its subsets.)
        if (x.mesh != y.mesh || x.subsets.size() != y.subsets.size() || !x.file || !y.file) continue;
        if (x.file != y.file && x.file->meshes[x.mesh].positions != y.file->meshes[y.mesh].positions) continue;
        bool turned = false;
        for (size_t r = 0; r < 3; ++r) turned |= turnsTooFar(&x.world[r * 4], &y.world[r * 4], 1);
        if (!turned) mixArray(o.world, x.world, y.world, f);
        for (size_t k = 0; k < x.subsets.size(); ++k) {
            const auto &s = x.subsets[k], &t = y.subsets[k];
            if (s.texture != t.texture || s.firstIndex != t.firstIndex) continue;
            auto& u = o.subsets[k];
            mixArray(u.diffuse, s.diffuse, t.diffuse, f);
            mixArray(u.ambient, s.ambient, t.ambient, f);
            mixArray(u.emissive, s.emissive, t.emissive, f);
            mixArray(u.specular, s.specular, t.specular, f);
            mixScroll(u.uvOffset, s.uvOffset, t.uvOffset, f);
            mixScroll(u.normalUvOffset, s.normalUvOffset, t.normalUvOffset, f);
            mixScroll(u.specularUvOffset, s.specularUvOffset, t.specularUvOffset, f);
        }
    }
    return m;
}

// Whether two states of a model show the same (its morphs aside: those stay the frame's).
bool sameModel(const ModelBatch& a, const ModelBatch& b) {
    if (a.viewProjection != b.viewProjection || a.lightColor != b.lightColor || a.lightDirection != b.lightDirection ||
        a.fogNear != b.fogNear || a.fogFar != b.fogFar || a.fogColor != b.fogColor || a.color != b.color ||
        a.meshes.size() != b.meshes.size() || a.lights.size() != b.lights.size())
        return false;
    for (size_t i = 0; i < a.lights.size(); ++i) {
        const auto &x = a.lights[i], &y = b.lights[i];
        if (x.position != y.position || x.color != y.color || x.lookAt != y.lookAt || x.power != y.power || x.size != y.size) return false;
    }
    for (size_t i = 0; i < a.meshes.size(); ++i) {
        const auto &x = a.meshes[i], &y = b.meshes[i];
        if (x.world != y.world || x.subsets.size() != y.subsets.size()) return false;
        for (size_t k = 0; k < x.subsets.size(); ++k) {
            const auto &s = x.subsets[k], &t = y.subsets[k];
            if (s.diffuse != t.diffuse || s.ambient != t.ambient || s.emissive != t.emissive || s.specular != t.specular ||
                s.uvOffset != t.uvOffset || s.normalUvOffset != t.normalUvOffset || s.specularUvOffset != t.specularUvOffset)
                return false;
        }
    }
    return true;
}

// A mesh in place of the quad (SQSmoke's ribbons: node by node, its texture's scroll the short way
// round). Null: its nodes are not the same ones.
std::shared_ptr<const std::vector<ParticleVertex>> mixMesh(const std::vector<ParticleVertex>& a,
                                                           const std::vector<ParticleVertex>& b, float f) {
    if (a.size() != b.size() || a.empty()) return nullptr;
    // The scroll runs over the whole mesh: one wrap for all of it.
    const float wrap = std::round(b[0].v - a[0].v);
    auto m = std::make_shared<std::vector<ParticleVertex>>(a);
    for (size_t i = 0; i < a.size(); ++i) {
        mixVertex((*m)[i], a[i], b[i], f);
        (*m)[i].u = mixf(a[i].u, b[i].u, f);
        (*m)[i].v = mixf(a[i].v, b[i].v - wrap, f);
    }
    return m;
}

using ItemLists = std::map<uint32_t, std::vector<size_t>>;
ItemLists itemsByTarget(const std::vector<DrawItem>& items) {
    ItemLists lists;
    for (size_t i = 0; i < items.size(); ++i) lists[items[i].target].push_back(i);
    return lists;
}
template <typename F>
void eachTargetRead(const DrawItem& d, F f) {
    if (d.kind == DrawItem::Kind::Target && d.renderTarget) f(d.renderTarget);
    if (d.mask) f(d.mask);
    if (d.displacementMap) f(d.displacementMap);
}

std::set<uint32_t> redraws(const std::vector<DrawItem>& items, const std::vector<RenderTarget>& targets,
                           const std::vector<bool>* moved) {
    std::map<uint32_t, const RenderTarget*> byId;
    for (const auto& t : targets) {
        if (t.width > 0 && t.height > 0) byId[t.id] = &t;
    }
    std::set<uint32_t> again;
    if (byId.empty()) return again;
    const ItemLists lists = itemsByTarget(items);
    // The order the frame drew them in: a delayed one when the screen's pass reached an item showing it.
    std::vector<uint32_t> order;
    for (uint32_t id : targetOrder(items, targets)) {
        if (!byId[id]->delayed) order.push_back(id);
    }
    if (auto screen = lists.find(0); screen != lists.end()) {
        for (size_t i : screen->second) {
            const DrawItem& d = items[i];
            if (d.kind != DrawItem::Kind::Target) continue;
            auto t = byId.find(d.renderTarget);
            if (t == byId.end() || !t->second->delayed) continue;
            if (std::find(order.begin(), order.end(), d.renderTarget) == order.end()) order.push_back(d.renderTarget);
        }
    }
    // Where in the screen's pass each capture is last taken, and each delayed target drawn (a target that
    // is not delayed is drawn before the pass: 0).
    std::map<uint32_t, size_t> captured, reached;
    if (auto screen = lists.find(0); screen != lists.end()) {
        for (size_t k = 0; k < screen->second.size(); ++k) {
            const DrawItem& d = items[screen->second[k]];
            if (d.kind == DrawItem::Kind::Screen && d.capture && d.screen) captured[d.screen] = k + 1;
            if (d.kind == DrawItem::Kind::Target && byId.count(d.renderTarget) && byId[d.renderTarget]->delayed)
                reached.emplace(d.renderTarget, k + 1);
        }
    }
    std::set<uint32_t> later;  // drawn or cleared by the frame, and not yet where the walk has come to
    for (uint32_t id : order) {
        if (byId[id]->draw || byId[id]->clear) later.insert(id);
    }
    for (uint32_t id : order) {
        const RenderTarget& t = *byId[id];
        const bool copies = t.copyFrom && byId.count(t.copyFrom);
        bool can = t.draw && (t.reset || t.clear || copies);
        bool changed = !moved;
        auto reads = [&](uint32_t dep) {
            if (later.count(dep)) can = false;  // (itself too) read as an earlier frame left it
            changed = changed || again.count(dep);
        };
        if (t.copyFrom) reads(t.copyFrom);
        if (auto it = lists.find(id); it != lists.end()) {
            for (size_t i : it->second) {
                eachTargetRead(items[i], reads);
                // (A capture under a shared name, taken after this target showed the one before it.)
                if (items[i].kind == DrawItem::Kind::Screen) {
                    auto c = captured.find(items[i].screen);
                    if (c != captured.end() && c->second > (reached.count(id) ? reached[id] : 0)) can = false;
                }
                changed = changed || (moved && (*moved)[i]);
            }
        }
        later.erase(id);
        if (can && changed) again.insert(id);
    }
    return again;
}

}  // namespace

void ScriptMotion::correct(const std::vector<DrawItem>& drawn, std::vector<DrawItem>& next) {
    // (A text's glyphs too, or a text would step in a window that glides; the kinds without a quad of
    // their own have nothing to correct.)
    auto plain = [](const DrawItem& d) { return d.smoothId && !d.shadow && !d.particles && !d.model && !d.mesh; };
    const BetweenIndex now(drawn);
    std::map<std::pair<uint64_t, uint32_t>, Seen> seen;
    for (auto& q : next) {
        if (!plain(q)) continue;
        auto [it, fresh] = seen.try_emplace({q.smoothId, q.smoothPart});
        Seen& s = it->second;
        if (!fresh) {
            s.once = false;
            continue;
        }
        s.foreseen = q.quad.corner;
        const DrawItem* d = now.find(q);
        auto before = last_.find(it->first);
        if (!d || before == last_.end() || !before->second.once) continue;
        float most = 0.0f, mostBefore = 0.0f, change = 0.0f;
        for (size_t i = 0; i < 4; ++i) {
            for (size_t k = 0; k < 2; ++k) {
                s.added[i][k] = d->quad.corner[i][k] - before->second.foreseen[i][k];
                most = std::max(most, std::fabs(s.added[i][k]));
                mostBefore = std::max(mostBefore, std::fabs(before->second.added[i][k]));
                change = std::max(change, std::fabs(s.added[i][k] - before->second.added[i][k]));
            }
        }
        // Fitted: a quarter of a pixel is not seen; a change of a quarter is an easing's, more a jerk's.
        // (Once is a new place, from which the engine goes on as the preview says.)
        if (most < 0.25f || mostBefore < 0.25f) continue;
        if (change > 0.25f * most) {
            q.smoothHold |= DrawItem::kHoldScript;
            s.unsteady = true;
            continue;
        }
        s.expected = true;
        for (size_t i = 0; i < 4; ++i) {
            for (size_t k = 0; k < 2; ++k) q.quad.corner[i][k] += s.added[i][k];
        }
    }
    // A text's shadow is made of its glyphs, by the same names: each goes where its glyph does.
    for (auto& q : next) {
        if (!q.shadow) continue;
        std::shared_ptr<ShadowBatch> batch;
        for (size_t g = 0; g < q.shadow->glyphs.size(); ++g) {
            const DrawItem& glyph = q.shadow->glyphs[g];
            auto it = seen.find({glyph.smoothId, glyph.smoothPart});
            if (it == seen.end() || !(it->second.expected || it->second.unsteady)) continue;
            if (!batch) batch = std::make_shared<ShadowBatch>(*q.shadow);
            DrawItem& moved = batch->glyphs[g];
            if (it->second.unsteady) moved.smoothHold |= DrawItem::kHoldScript;
            for (size_t i = 0; it->second.expected && i < 4; ++i) {
                for (size_t k = 0; k < 2; ++k) moved.quad.corner[i][k] += it->second.added[i][k];
            }
        }
        if (batch) q.shadow = std::move(batch);
    }
    last_ = std::move(seen);
    correctCameras(drawn, next);
}

void ScriptMotion::correctCameras(const std::vector<DrawItem>& drawn, std::vector<DrawItem>& next) {
    // Each target's scene has one camera; its models' places are what its steps are measured by.
    std::map<uint32_t, std::vector<const ModelBatch*>> scenes;
    for (const auto& d : drawn) {
        if (d.model) scenes[d.target].push_back(d.model.get());
    }
    std::map<uint32_t, Camera> seen;
    std::map<uint32_t, bool> hold;  // the scenes to correct: held, or `added` once more
    for (const auto& q : next) {
        if (!q.model || seen.count(q.target)) continue;
        Camera& c = seen[q.target];
        c.foreseen = q.model->viewProjection, c.foreseenEye = q.model->eye;
        auto scene = scenes.find(q.target);
        auto before = cameras_.find(q.target);
        if (scene == scenes.end() || before == cameras_.end()) continue;
        const Camera& b = before->second;
        const ModelBatch& now = *scene->second.front();
        std::array<float, 16> asBefore = now.viewProjection;  // the frame's, had the script added the same
        for (size_t i = 0; i < 16; ++i) {
            c.added[i] = now.viewProjection[i] - b.foreseen[i];
            asBefore[i] = b.foreseen[i] + b.added[i];
        }
        for (size_t i = 0; i < 3; ++i) c.addedEye[i] = now.eye[i] - b.foreseenEye[i];
        // How far apart two cameras show the scene's meshes, in halves of the target.
        auto apart = [&](const std::array<float, 16>& x, const std::array<float, 16>& y) {
            float most = 0.0f;
            for (const ModelBatch* m : scene->second) {
                for (const auto& mesh : m->meshes) {
                    float p[4] = {}, r[4] = {};
                    for (size_t k = 0; k < 4; ++k) {
                        for (size_t j = 0; j < 4; ++j) p[k] += mesh.world[12 + j] * x[j * 4 + k], r[k] += mesh.world[12 + j] * y[j * 4 + k];
                    }
                    if (!(p[3] > 0.0f) || !(r[3] > 0.0f)) continue;
                    most = std::max({most, std::fabs(p[0] / p[3] - r[0] / r[3]), std::fabs(p[1] / p[3] - r[1] / r[3])});
                }
            }
            return most;
        };
        // Fitted, as for the items: a quarter of a pixel of 1280 across, and a quarter's change.
        const float step = apart(now.viewProjection, b.foreseen);
        c.moved = step >= 0.0004f;
        if (c.moved && b.moved) hold[q.target] = apart(now.viewProjection, asBefore) > 0.25f * step;
    }
    for (auto& q : next) {
        if (!q.model || !hold.count(q.target)) continue;
        if (hold[q.target]) {
            q.smoothHold |= DrawItem::kHoldScript;
            continue;
        }
        const Camera& c = seen[q.target];
        auto m = std::make_shared<ModelBatch>(*q.model);
        for (size_t i = 0; i < 16; ++i) m->viewProjection[i] += c.added[i];
        for (size_t i = 0; i < 3; ++i) m->eye[i] += c.addedEye[i];
        q.model = std::move(m);
    }
    cameras_ = std::move(seen);
}

BetweenIndex::BetweenIndex(const std::vector<DrawItem>& list) {
    items_.reserve(list.size());
    for (const auto& d : list) {
        if (!d.smoothId) continue;
        auto [it, fresh] = items_.emplace(Key{d.smoothId, d.smoothPart}, &d);
        if (!fresh) it->second = nullptr;
    }
}

const DrawItem* BetweenIndex::find(const DrawItem& d) const {
    if (!d.smoothId) return nullptr;
    auto it = items_.find(Key{d.smoothId, d.smoothPart});
    return it == items_.end() ? nullptr : it->second;
}

Between mixItem(const DrawItem& a, const DrawItem* b, float f, DrawItem& out) {
    if (!b) return Between::Unpaired;
    if (!sameLook(a, *b)) return Between::Look;
    if ((a.smoothHold | b->smoothHold) & DrawItem::kHoldCut) return Between::Cut;
    if (b->smoothHold & DrawItem::kHoldScript) return Between::Script;
    if (a.shadow) {
        // A text's shadow: its glyphs pair by their own names, as the text's glyphs do.
        const BetweenIndex glyphs(b->shadow->glyphs);
        std::shared_ptr<ShadowBatch> batch;
        auto edit = [&]() {
            if (!batch) batch = std::make_shared<ShadowBatch>(*a.shadow);
            return batch.get();
        };
        for (size_t i = 0; i < a.shadow->glyphs.size(); ++i) {
            const DrawItem& g = a.shadow->glyphs[i];
            DrawItem mixed;
            if (mixItem(g, glyphs.find(g), f, mixed) == Between::Moved) edit()->glyphs[i] = std::move(mixed);
        }
        if (a.shadow->color != b->shadow->color) mixArray(edit()->color, a.shadow->color, b->shadow->color, f);
        if (!batch) return Between::Still;
        out = a;
        out.shadow = std::move(batch);
        return Between::Moved;
    }
    if (a.particles) {
        auto m = mixParticles(a.particles, *b->particles, f);
        if (!m) return Between::Still;
        out = a;
        out.particles = std::move(m);
        return Between::Moved;
    }
    if (a.model) {
        if (sameModel(*a.model, *b->model)) return Between::Still;
        auto m = mixModel(*a.model, *b->model, f);
        if (!m) return Between::Bends;
        out = a;
        out.model = std::move(m);
        return Between::Moved;
    }
    if (a.mesh) {
        if (samePlain(a, *b) && std::equal(a.mesh->begin(), a.mesh->end(), b->mesh->begin(), b->mesh->end(), sameVertex))
            return Between::Still;
        auto m = mixMesh(*a.mesh, *b->mesh, f);
        if (!m) return Between::Look;
        out = a;
        if (!mixPlain(out, a, *b, f)) return Between::Bends;
        // The quad is the mesh's bounds, for the blends that read what is under it: both frames'.
        for (size_t i = 0; i < 4; ++i) {
            for (size_t k = 0; k < 2; ++k) {
                const bool far = k == 0 ? (i & 1) != 0 : i >= 2;
                const float x = a.quad.corner[i][k], y = b->quad.corner[i][k];
                out.quad.corner[i][k] = far ? std::max(x, y) : std::min(x, y);
            }
        }
        out.mesh = std::move(m);
        return Between::Moved;
    }
    if (samePlain(a, *b)) return Between::Still;
    // Nothing is drawn at alpha 0: a hidden thing on the move is no reason to draw the picture again.
    auto hidden = [](const DrawItem& d) {
        return std::all_of(d.color.begin(), d.color.end(), [](const auto& c) { return !(c[3] > 0.0f); });
    };
    if (hidden(a) && hidden(*b)) return Between::Still;
    if (bendsTooMuch(a.quad, b->quad)) return Between::Bends;
    out = a;
    return mixPlain(out, a, *b, f) ? Between::Moved : Between::Bends;
}

std::vector<DrawItem> mixItems(const std::vector<DrawItem>& from, const std::vector<DrawItem>& to, float f,
                               std::vector<bool>& moved) {
    const BetweenIndex next(to);
    std::vector<DrawItem> out;
    out.reserve(from.size());
    moved.assign(from.size(), false);
    for (size_t i = 0; i < from.size(); ++i) {
        DrawItem m;
        moved[i] = mixItem(from[i], next.find(from[i]), f, m) == Between::Moved;
        out.push_back(moved[i] ? std::move(m) : from[i]);
    }
    return out;
}

std::vector<uint32_t> targetOrder(const std::vector<DrawItem>& items, const std::vector<RenderTarget>& targets) {
    std::map<uint32_t, const RenderTarget*> byId;
    for (const auto& t : targets) {
        if (t.width > 0 && t.height > 0) byId[t.id] = &t;
    }
    std::vector<uint32_t> order;
    if (byId.empty()) return order;
    const ItemLists lists = itemsByTarget(items);
    std::map<uint32_t, int> state;  // 1 visiting (a loop is cut there), 2 done
    std::function<void(uint32_t)> visit = [&](uint32_t id) {
        if (state[id]) return;
        state[id] = 1;
        auto need = [&](uint32_t dep) {
            if (dep != id && byId.count(dep)) visit(dep);
        };
        if (auto it = byId.find(id); it != byId.end() && it->second->copyFrom) need(it->second->copyFrom);
        if (auto it = lists.find(id); it != lists.end()) {
            for (size_t i : it->second) eachTargetRead(items[i], need);
        }
        state[id] = 2;
        if (id) order.push_back(id);
    };
    visit(0);
    for (const auto& [id, t] : byId) visit(id);
    return order;
}

std::set<uint32_t> targetsToRedraw(const std::vector<DrawItem>& items, const std::vector<RenderTarget>& targets,
                                   const std::vector<bool>& moved) {
    return redraws(items, targets, &moved);
}

std::set<uint32_t> capturesToRetake(const std::vector<DrawItem>& items) {
    std::set<uint32_t> taken, shown, kept;
    for (const auto& d : items) {
        if (d.kind != DrawItem::Kind::Screen || !d.screen) continue;
        const bool visible = std::any_of(d.color.begin(), d.color.end(), [](const auto& c) { return c[3] > 0.0f; });
        if (d.target != 0) {
            kept.insert(d.screen);
            continue;
        }
        if (d.capture) taken.insert(d.screen);
        if (!visible) continue;
        shown.insert(d.screen);
        if (!taken.count(d.screen)) kept.insert(d.screen);
    }
    std::set<uint32_t> again;
    for (uint32_t id : taken) {
        if (shown.count(id) && !kept.count(id)) again.insert(id);
    }
    return again;
}

std::set<uint32_t> redrawableTargets(const std::vector<DrawItem>& items, const std::vector<RenderTarget>& targets) {
    return redraws(items, targets, nullptr);
}

}  // namespace nyan::diesel

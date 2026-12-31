#include "nyan/cs2/fes_ahead.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <unordered_map>

namespace nyan::cs2 {

std::unique_ptr<FesInstance> FesInstance::lookAhead(Host& host) const {
    std::unique_ptr<FesInstance> c(new FesInstance(*this));
    c->ahead_ = true;
    c->aheadSeq_ = lowButtonSeq_;
    for (const Object& o : objects_) c->aheadSeq_ = std::max(c->aheadSeq_, o.entrySeq);
    c->log = nullptr;
    c->host_ = &host;
    c->parent_ = nullptr;
    c->expr_.setLocals(&c->locals_, '\\');
    c->expr_.setIdentResolver([p = c.get()](std::string_view id) { return p->ident(id); });
    const auto same = [&](const Object* o) { return o ? &c->objects_[static_cast<size_t>(o - objects_.data())] : nullptr; };
    c->current_ = same(current_), c->hovered_ = same(hovered_), c->pressed_ = same(pressed_), c->keyPressed_ = same(keyPressed_);
    c->dragging_ = same(dragging_), c->barPressed_ = same(barPressed_);
    for (Object& o : c->objects_) {
        if (o.anmPlayer) o.anmPlayer = std::make_shared<AnmPlayer>(*o.anmPlayer);
        o.particle.effect.reset();
    }
    if (child_) c->child_ = child_->lookAhead(host), c->child_->parent_ = c.get();
    return c;
}

bool FesInstance::goesOn(uint64_t frame) const {
    if (exited_) return false;
    if (wiping(frame) || (child_ && child_->goesOn(frame))) return true;
    return std::any_of(objects_.begin(), objects_.end(), [&](const Object& o) {
        if (o.type == "PARTICLE") return o.particle.running && o.particle.effect && o.particle.layerAlpha > 0;
        for (const Tween* t : {&o.x, &o.y, &o.alpha, &o.scaleX, &o.scaleY})
            if (t->moves(frame)) return true;
        if (std::any_of(o.motions.begin(), o.motions.end(), [&](const Motion& m) { return motionMoves(m, frame, true); })) return true;
        return o.revealStart >= 0 && o.scrollType == 1 && o.wipeWidth > 0 && o.type == "STRING" && !hostStrings_.count(o.name) &&
               static_cast<int64_t>(frame) - o.revealStart < revealFrames(o, true);
    });
}

bool FesInstance::wipeStarts(uint64_t frame) const {
    return (wipe_.frames > 0 && wipe_.start == frame) || (child_ && child_->wipeStarts(frame));
}

// Whether the object is somewhere else or as strong as something else at once in the frame after this one, by what
// already runs: a change without a motion, a motion of one frame, a loop back at its start, a turn too fast to follow
// (Moment holds all of these).
uint8_t FesInstance::cuts(const Object& o, uint64_t frame) const {
    using Piece = FesQuad::Piece;
    const auto jumps = [&](const Tween& t) { return !t.moves(frame) && t.value(frame) != t.value(frame + 1); };
    uint8_t cut = jumps(o.alpha) ? Piece::kOpacity : 0;
    if (jumps(o.x) || jumps(o.y) || jumps(o.scaleX) || jumps(o.scaleY)) cut |= Piece::kPlace;
    if (o.motions.empty()) return cut;
    // Where the way from this frame ends, against where the next one is. (The margins are for the sums' rounding.)
    const MotionState now = evaluate(o.motions, frame), end = evaluate(o.motions, {frame, 1}), next = evaluate(o.motions, frame + 1);
    const auto apart = [](float a, float b, float by) { return std::fabs(a - b) > by; };
    const auto turned = [&](float a, float b) { return apart(std::remainder(a - b, 360.0f), 0, 0.05f); };
    if (end.hasPos != next.hasPos) {
        const float x = now.hasPos ? now.x : o.x.at({frame}), y = now.hasPos ? now.y : o.y.at({frame});
        if (apart(x, next.hasPos ? next.x : o.x.at({frame + 1}), 0.05f) || apart(y, next.hasPos ? next.y : o.y.at({frame + 1}), 0.05f)) cut |= Piece::kPlace;
    } else if (next.hasPos && (apart(end.x, next.x, 0.05f) || apart(end.y, next.y, 0.05f))) {
        cut |= Piece::kPlace;
    }
    if (apart(end.dx, next.dx, 0.05f) || apart(end.dy, next.dy, 0.05f) || apart(end.scaleX, next.scaleX, 0.001f) ||
        apart(end.scaleY, next.scaleY, 0.001f) || turned(end.rotation, next.rotation) || turned(end.rotX, next.rotX) || turned(end.rotY, next.rotY))
        cut |= Piece::kPlace;
    if (apart(end.alpha(o.alpha, {frame, 1}), next.alpha(o.alpha, {frame + 1}), 1.01f)) cut |= Piece::kOpacity;
    return cut;
}

uint8_t FesInstance::cutsAnywhere(const Object& o, uint64_t frame) const {
    const FesInstance* owner = nullptr;
    if (const Object* p = shownThrough(o, owner)) return owner->cutsAnywhere(*p, frame);
    const Object* at = &o;
    uint8_t cut = 0;
    for (int depth = 0; depth < 17; ++depth) {
        cut |= cuts(*at, frame);
        const auto up = at->parent.empty() ? byName_.end() : byName_.find(at->parent);
        if (up == byName_.end() || &objects_[up->second] == at) break;
        at = &objects_[up->second];
    }
    return cut;
}

namespace {

bool same(const FesQuad::Piece& a, const FesQuad::Piece& b) {
    return a.script == b.script && a.container == b.container && a.object == b.object && a.n == b.n;
}

bool sameMessage(const std::shared_ptr<const FesMessage>& a, const std::shared_ptr<const FesMessage>& b) {
    return a == b || (a && b && a->text == b->text);
}

// The same picture, text or colour, drawn the same way.
bool looksSame(const FesQuad& a, const FesQuad& b) {
    return a.texture == b.texture && a.text == b.text && a.color == b.color && a.layer == b.layer && a.tone == b.tone &&
           a.u0 == b.u0 && a.v0 == b.v0 && a.u1 == b.u1 && a.v1 == b.v1 && a.clip == b.clip && a.mask == b.mask &&
           a.corners == b.corners && a.textSize == b.textSize && a.font == b.font && a.outlineColor == b.outlineColor &&
           a.align == b.align && a.subText == b.subText && sameMessage(a.message, b.message) && sameMessage(a.subMessage, b.subMessage);
}

// Where and how strong a quad is, for one list against another.
std::array<float, 17> places(const FesQuad& q) {
    std::array<float, 17> v{};
    for (int k = 0; k < 4; ++k) v[k] = q.x[k], v[4 + k] = q.y[k];
    if (q.clip) v[8] = q.clipX, v[9] = q.clipY, v[10] = q.clipW, v[11] = q.clipH;
    if (!q.mask.empty()) v[12] = q.maskX, v[13] = q.maskY, v[14] = q.maskW, v[15] = q.maskH;
    v[16] = q.alpha;
    return v;
}

// (Its opacity apart.)
bool samePlace(const FesQuad& a, const FesQuad& b) {
    const auto p = places(a), q = places(b);
    for (size_t k = 0; k < 16; ++k) {
        if (!(std::fabs(p[k] - q[k]) <= 0.01f)) return false;
    }
    return true;
}

// Nothing done to it.
bool untouched(const FesQuad& a, const FesQuad& b) {
    return looksSame(a, b) && places(a) == places(b) && a.revealElapsed == b.revealElapsed && a.revealSpeed == b.revealSpeed &&
           a.scrollType == b.scrollType && a.wipeWidth == b.wipeWidth && a.piece.cut == b.piece.cut;
}

bool isWipe(const FesQuad& q) { return q.texture.starts_with("@wipe:"); }

// The last frame of a wipe's way, "@wipe:<start>:<frames>:...".
uint64_t wipeEnd(const FesQuad& q) {
    unsigned long long start = 0, frames = 0;
    return std::sscanf(q.texture.c_str() + 6, "%llu:%llu", &start, &frames) == 2 ? start + frames : 0;
}

// The pieces of a list by what they are; most are in the same place in the other one.
class Pieces {
public:
    explicit Pieces(const std::vector<FesQuad>& list) : list_(list) {}
    const FesQuad* find(const FesQuad::Piece& p, size_t hint) {
        if (hint < list_.size() && same(list_[hint].piece, p)) return &list_[hint];
        if (!made_) {
            made_ = true;
            for (size_t i = 0; i < list_.size(); ++i) by_.emplace(key(list_[i].piece), i);
        }
        for (auto [it, end] = by_.equal_range(key(p)); it != end; ++it) {
            if (same(list_[it->second].piece, p)) return &list_[it->second];
        }
        return nullptr;
    }

private:
    static uint64_t key(const FesQuad::Piece& p) {
        uint64_t h = p.script;
        for (int32_t v : {p.container, p.object, p.n}) h = (h ^ static_cast<uint32_t>(v)) * 0x9E3779B97F4A7C15ull, h ^= h >> 29;
        return h;
    }
    const std::vector<FesQuad>& list_;
    std::unordered_multimap<uint64_t, size_t> by_;
    bool made_ = false;
};

}  // namespace

FesWay::FesWay(const FesInstance& script, uint64_t frame)
    : frame_(frame), now_(script.look(frame, FesInstance::Look::Now)), own_(script.look(frame + 1, FesInstance::Look::Next)),
      ends_(now_.size()) {
    for (size_t i = 0; i < now_.size(); ++i) {
        if (!now_[i].corners) continue;
        const FesInstance* owner = &script;
        while (owner && owner->serial_ != now_[i].piece.script) owner = owner->child_.get();
        if (owner) layers_.push_back({i, owner, &owner->objects_[static_cast<size_t>(now_[i].piece.container)], nullptr});
    }
}

void FesWay::meet(const FesInstance& next, ParticleEffect::GlobalsAhead& particles) {
    const std::vector<FesQuad> theirs = next.look(frame_ + 1, FesInstance::Look::Now);
    met_ = true;
    Pieces own(own_), then(theirs);
    for (size_t i = 0; i < now_.size(); ++i) {
        const FesQuad& a = now_[i];
        End& e = ends_[i];
        if (a.corners) continue;
        const FesQuad *b = own.find(a.piece, i), *c = then.find(a.piece, i);
        if (isWipe(a)) {
            // To its next step, or its end if that comes then.
            e.runs = c ? c->texture == a.texture : wipeEnd(a) == frame_ + 1;
            moves_ = moves_ || e.runs;
            continue;
        }
        if (!b || !c || (b->piece.cut & FesQuad::Piece::kPlace) || !samePlace(*b, *c)) continue;
        e.there = true;
        if (!looksSame(a, *c)) continue;
        const bool text = !a.text.empty();
        // (A text whose box changes its size may break its lines elsewhere.)
        if (text && (std::fabs((c->x[1] - c->x[0]) - (a.x[1] - a.x[0])) > 0.01f || std::fabs((c->y[2] - c->y[1]) - (a.y[2] - a.y[1])) > 0.01f)) continue;
        e.goes = true;
        for (int k = 0; k < 4; ++k) e.x[k] = c->x[k], e.y[k] = c->y[k];
        // (An opacity that jumps, or that a statement set, waits.)
        const bool fades = !(b->piece.cut & FesQuad::Piece::kOpacity) && std::fabs(b->alpha - c->alpha) <= 0.002f;
        e.alpha = fades ? c->alpha : a.alpha;
        e.clipX = c->clipX, e.clipY = c->clipY, e.clipW = c->clipW, e.clipH = c->clipH;
        e.maskX = c->maskX, e.maskY = c->maskY, e.maskW = c->maskW, e.maskH = c->maskH;
        // A text coming in behind a wipe: the wipe goes on, unless the script has begun or ended it.
        e.runs = text && a.revealElapsed >= 0 && a.scrollType == 1 && a.wipeWidth > 0 && c->scrollType == 1 && c->wipeWidth == a.wipeWidth &&
                 c->revealSpeed == a.revealSpeed && c->revealElapsed == a.revealElapsed + 1;
        if (moves_ || (a.alpha <= 0 && e.alpha <= 0)) continue;
        const auto p = places(a), q = places(*c);
        moves_ = e.runs;
        for (size_t k = 0; k < p.size() && !moves_; ++k) moves_ = std::fabs(p[k] - q[k]) > (k == 16 ? 0.0005f : 0.001f);
    }
    for (Layer& l : layers_) {
        const FesInstance* n = &next;
        while (n && n->serial_ != l.script->serial_) n = n->child_.get();
        if (!n) continue;
        // The layer goes on as it is: nothing asked of it (a new start stops the copy), at the same depth.
        const auto &p = l.object->particle, &q = n->objects_[static_cast<size_t>(l.object - l.script->objects_.data())].particle;
        if (!q.running || q.layerAlpha != p.layerAlpha || q.layerF != p.layerF || q.layerDepth != p.layerDepth || q.layerTexture != p.layerTexture) continue;
        // (Of a plugin whose globals another layer uses too, the story's say, the order they are stepped in counts.)
        if (p.effect->globals() && p.effect->globals().use_count() > 1) continue;
        l.way = &p.effect->foresee(frame_, p.effect->lastPlane(), false, particles);
        moves_ = moves_ || (l.way->moves && p.layerAlpha > 0);
    }
}

void FesWay::fade(float now, float next) {
    fade_ = now, fadeNext_ = next;
    moves_ = moves_ || (!layers_.empty() && now != next);
    for (size_t i = 0; i < now_.size(); ++i) {
        const float own = ends_[i].alpha;
        ends_[i].alpha *= next;
        moves_ = moves_ || (ends_[i].goes && std::fabs(now_[i].alpha * now - own * next) > 0.0005f);
    }
}

void FesWay::keep(const FesWay& before) {
    if (before.frame_ != frame_ || before.fade_ != fade_ || before.fadeNext_ != fadeNext_) return;
    bool kept = false;
    Pieces was(before.now_), own(own_), ownWas(before.own_);
    for (size_t i = 0; i < now_.size(); ++i) {
        const FesQuad& a = now_[i];
        End& e = ends_[i];
        if (a.corners || e.goes || e.runs || (met_ && !e.there)) continue;
        const FesQuad* o = was.find(a.piece, i);
        if (!o || !untouched(a, *o)) continue;
        const End& from = before.ends_[static_cast<size_t>(o - before.now_.data())];
        const FesQuad *b = own.find(a.piece, i), *c = ownWas.find(a.piece, i);
        if ((!from.goes && !from.runs) || !b != !c || (b && !untouched(*b, *c))) continue;
        e = from;
        kept = true;
    }
    for (Layer& l : layers_) {
        if (met_ || l.way) continue;
        for (const Layer& o : before.layers_) {
            if (o.way && o.object == l.object && same(before.now_[o.at].piece, now_[l.at].piece)) l.way = o.way, kept = true;
        }
    }
    moves_ = moves_ || (kept && before.moves_);
}

std::vector<FesQuad> FesWay::at(float part) const {
    std::vector<FesQuad> out;
    out.reserve(now_.size());
    const auto mix = [part](float a, float b) { return a + (b - a) * part; };
    auto layer = layers_.begin();
    for (size_t i = 0; i < now_.size(); ++i) {
        const FesQuad& a = now_[i];
        const End& e = ends_[i];
        if (a.corners) {
            if (layer == layers_.end() || layer->at != i) continue;
            const size_t from = out.size();
            layer->script->particleQuads(*layer->object, out, layer->way, layer->way ? part : 0);
            ++layer;
            for (size_t k = from; k < out.size(); ++k) {
                FesQuad& q = out[k];
                q.layer = a.layer, q.piece = a.piece;
                q.alpha *= mix(fade_, fadeNext_);
                q.clip = a.clip, q.clipX = a.clipX, q.clipY = a.clipY, q.clipW = a.clipW, q.clipH = a.clipH;
                q.mask = a.mask, q.maskX = a.maskX, q.maskY = a.maskY, q.maskW = a.maskW, q.maskH = a.maskH;
            }
            continue;
        }
        const float alpha = e.goes ? mix(a.alpha * fade_, e.alpha) : a.alpha * fade_;
        if (alpha <= 0 && !isWipe(a)) continue;
        FesQuad& q = out.emplace_back(a);
        if (e.runs) q.part = part;
        if (!isWipe(a)) q.alpha = alpha;
        if (!e.goes) continue;
        if (!a.text.empty()) {
            // Moved whole, by 64ths of a pixel, so that its box keeps its size and its lines their breaks.
            const float dx = std::round((e.x[0] - a.x[0]) * part * 64) / 64, dy = std::round((e.y[0] - a.y[0]) * part * 64) / 64;
            for (int k = 0; k < 4; ++k) q.x[k] = a.x[k] + dx, q.y[k] = a.y[k] + dy;
            for (int k : {1, 2})
                while (q.x[k] - q.x[0] < a.x[k] - a.x[0]) q.x[k] = std::nextafter(q.x[k], 1e9f);
        } else {
            for (int k = 0; k < 4; ++k) q.x[k] = mix(a.x[k], e.x[k]), q.y[k] = mix(a.y[k], e.y[k]);
        }
        if (a.clip) q.clipX = mix(a.clipX, e.clipX), q.clipY = mix(a.clipY, e.clipY), q.clipW = mix(a.clipW, e.clipW), q.clipH = mix(a.clipH, e.clipH);
        if (!a.mask.empty()) q.maskX = mix(a.maskX, e.maskX), q.maskY = mix(a.maskY, e.maskY), q.maskW = mix(a.maskW, e.maskW), q.maskH = mix(a.maskH, e.maskH);
    }
    return out;
}

}  // namespace nyan::cs2

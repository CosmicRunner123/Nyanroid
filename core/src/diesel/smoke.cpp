#include "nyan/diesel/smoke.hpp"

#include <algorithm>
#include <cmath>

namespace nyan::diesel {

namespace {

// x^p as the curves' lambdas compute it (floats; 4 and 8 by squaring, the others multiplied out).
float power(float x, int p) {
    if (p == 4) {
        float s = x * x;
        return s * s;
    }
    if (p == 8) {
        float s = x * x;
        s = s * s;
        return s * s;
    }
    float r = x;
    for (int k = 1; k < p; ++k) r *= x;
    return r;
}

using V3 = std::array<float, 3>;
V3 transform3(const V3& v, const Mat4& m) {
    auto r = m.apply(v[0], v[1], v[2]);
    return {r[0], r[1], r[2]};
}
V3 cross(const V3& a, const V3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float length(const V3& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
V3 normalize(const V3& a) {
    float l = length(a);
    if (!(l > 0.0f)) return a;
    return {a[0] / l, a[1] / l, a[2] / l};
}
Mat4 transposed(const Mat4& a) {
    Mat4 r;
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) r.at(i, j) = a.at(j, i);
    }
    return r;
}

}  // namespace

SmokeLayer::SmokeLayer() {
    // addLayer's ranges (0x4100f0): the widths, breaks, amplitudes and winds 0.9 .. 1.1 around 1,
    // the phases 0 .. 0.3 around 0; all 3 .. 5 s along curve 0x11.
    for (int k = 0; k < kNoises; ++k) {
        bool phaseLike = k == WidthPhaseNoise || k == PhaseNoise;
        noise[static_cast<size_t>(k)].min = phaseLike ? 0.0f : 0.9f;
        noise[static_cast<size_t>(k)].max = phaseLike ? 0.3f : 1.1f;
        noise[static_cast<size_t>(k)].value = Tween(1, phaseLike ? 0.0f : 1.0f);
    }
}

std::vector<Tween*> SmokeLayer::tweens() {
    std::vector<Tween*> t;
    for (auto& n : noise) t.push_back(&n.value);
    for (Tween* x : {&swing, &width, &waveX, &waveY, &breakY, &spreadX, &ampY, &speedY, &tickness, &color, &length,
                     &phaseShift, &fade, &tailLength, &wind})
        t.push_back(x);
    return t;
}

// 0x40fcb0: tempo 1 .. 16 a power falling from 1 (odd: 1 - x^p; even: (1 - x)^p), 17 .. 32 the same
// mirrored about the middle (half each side), any other 1 - x (lambdas 0x430210 .. 0x42ef40; the
// first and the default in x87 precision).
float smokeAlphaCurve(int32_t tempo, float len, float i) {
    if (tempo >= 1 && tempo <= 16) {
        int p = (tempo + 1) / 2 + 1;
        if (tempo == 1) {
            double x = static_cast<double>(i) / static_cast<double>(len);
            return static_cast<float>(1.0 - x * x);
        }
        if (tempo & 1) return 1.0f - power(i / len, p);
        return power((len - i) / len, p);
    }
    if (tempo >= 17 && tempo <= 32) {
        int p = (tempo - 17) / 2 + 2;
        float h = len * 0.5f;
        if (tempo & 1) {
            if (i < h) return 1.0f - power(i / h, p) * 0.5f;
            float r = len - h;
            return power((r - (i - h)) / r, p) * 0.5f;
        }
        if (i < h) return power((h - i) / h, p) * 0.5f + 0.5f;
        return 0.5f - power((i - h) / (len - h), p) * 0.5f;
    }
    return static_cast<float>(1.0 - static_cast<double>(i) / static_cast<double>(len));
}

// 0x40fed0: the tail's, of min(i, len): tempo 1 .. 16 a power rising from 0 (odd: x^p; even:
// 1 - (1 - x)^p), 17 .. 32 mirrored about the middle, any other x (lambdas 0x42eed0 .. 0x42d910).
float smokeTailCurve(int32_t tempo, float len, float i) {
    float m = std::min(i, len);
    if (tempo >= 1 && tempo <= 16) {
        int p = (tempo + 1) / 2 + 1;
        if (tempo == 1) {
            double x = static_cast<double>(m) / static_cast<double>(len);
            return static_cast<float>(x * x);
        }
        if (tempo & 1) return power(m / len, p);
        return 1.0f - power((len - m) / len, p);
    }
    if (tempo >= 17 && tempo <= 32) {
        int p = (tempo - 17) / 2 + 2;
        float h = len * 0.5f;
        if (tempo & 1) {
            if (m < h) return power(m / h, p) * 0.5f;
            return 1.0f - power((len - m) / (len - h), p) * 0.5f;
        }
        if (m < h) return 0.5f - power((h - m) / h, p) * 0.5f;
        return power((m - h) / (len - h), p) * 0.5f + 0.5f;
    }
    return static_cast<float>(static_cast<double>(m) / static_cast<double>(len));
}

void SmokeSystem::reset() {
    nodes.assign(kNodes, SmokeNode{});
    used = 0;
}

void SmokeSystem::update(const FrameClock& clock, float dt, const std::array<float, 3>& tint, uint32_t& windCounter) {
    for (SmokeLayer& l : layers) {
        // The noises in the exe's order; one at rest with room to move is sent to a new value (the
        // time drawn first, then the value; the wind's value by the round robin: drawn, the value it
        // has (a hair above), 1, the value it has).
        for (int k : {SmokeLayer::WidthNoise, SmokeLayer::WidthPhaseNoise, SmokeLayer::BreakYNoise, SmokeLayer::AmpYNoise,
                      SmokeLayer::PhaseNoise, SmokeLayer::WindNoise}) {
            SmokeNoise& n = l.noise[static_cast<size_t>(k)];
            if (n.value.step(clock)) continue;
            if (!(n.max - n.min > 1e-6f) || n.maxTime - n.minTime <= 16u) continue;
            int32_t t = random.nextInt(static_cast<int32_t>(n.minTime), static_cast<int32_t>(n.maxTime));
            float to = 0.0f;
            if (k == SmokeLayer::WindNoise) {
                uint32_t c = windCounter;
                if (c == 1 || c == 3) to = n.value.now[0] + 1e-6f;
                else if (c == 2) to = 1.0f;
                else to = random.nextFloat(n.min, n.max);
                windCounter = (c + 1) & 3u;
            } else {
                to = random.nextFloat(n.min, n.max);
            }
            n.value.set(n.value.now, {to, 0.0f, 0.0f}, t, n.tempo);
        }
        if (!l.swing.step(clock)) {
            int32_t t = random.nextInt(3000, 5000);
            float to = random.nextFloat(0.0f, 0.5f);
            l.swing.set(l.swing.now, {to, 0.0f, 0.0f}, t, 0x11);
        }
        for (Tween* t : {&l.width, &l.waveX, &l.waveY, &l.breakY, &l.spreadX, &l.ampY, &l.speedY, &l.tickness, &l.color,
                         &l.length, &l.phaseShift, &l.fade, &l.tailLength, &l.wind})
            t->step(clock);
        simulate(l, dt, tint);
    }
}

void SmokeSystem::simulate(SmokeLayer& l, float dt, const std::array<float, 3>& tint) {
    l.count = 0;
    if (!(l.fade.now[0] > 0.0f) || nodes.empty()) return;
    const uint32_t size = static_cast<uint32_t>(nodes.size());
    if (used >= size) return;
    // A node between layers.
    {
        SmokeNode& s = nodes[used];
        s.pos = {0.0f, 0.0f, 0.0f};
        s.side = {1.0f, 0.0f, 0.0f};
        s.width = {5.0f, 5.0f};
        s.uv = {0.0f, 0.0f};
        s.alpha = 1.0f;
        s.color = {0xff, 0xff, 0xff, 0xff};
        ++used;
    }
    const float widthNoise = l.noise[SmokeLayer::WidthNoise].value.now[0];
    const float w0 = l.width.now[0] * widthNoise;
    const float waveX = l.waveX.now[0], waveY = l.waveY.now[0];
    const float sb = std::sqrt(l.breakY.now[0] * l.noise[SmokeLayer::BreakYNoise].value.now[0] * 0.000256f);
    const float spread = l.spreadX.now[0] * widthNoise;
    const float ampY = l.ampY.now[0] * l.noise[SmokeLayer::AmpYNoise].value.now[0];
    const float speedY = l.speedY.now[0], len = l.length.now[0], tail = l.tailLength.now[0];
    const float windW = l.wind.now[0] * l.noise[SmokeLayer::WindNoise].value.now[0];
    constexpr float kTwoPi = 6.2831855f;
    l.phase = std::fmod(l.phase - (std::fabs(windW) * 0.0015f + 0.002f) * dt, kTwoPi);
    l.scroll += dt * 2.5e-5f * windW;
    if (l.scroll > 1.0f) l.scroll -= 1.0f;
    if (l.scroll < -1.0f) l.scroll += 1.0f;
    const float p = l.noise[SmokeLayer::PhaseNoise].value.now[0] + l.phase + l.phaseShift.now[0];
    // The layer's first node is passed over (it keeps what it had: zeros from create).
    l.first = used++;
    l.count = 1;
    if (used > size) {
        used = size;
        return;
    }
    const float widthPhase = l.noise[SmokeLayer::WidthPhaseNoise].value.now[0];
    const float swing = l.swing.now[0];
    const float fade = l.fade.now[0];
    std::array<float, 3> c{};
    for (size_t k = 0; k < 3; ++k) c[k] = l.color.now[k] * tint[k];
    std::array<uint8_t, 4> bytes{};
    for (size_t k = 0; k < 3; ++k) bytes[k] = static_cast<uint8_t>(static_cast<int32_t>(c[k] * 255.0f));
    bytes[3] = 0xff;
    constexpr float kSqrtPi = 1.7724539f;
    float acc = 0.0f;
    for (uint32_t i = 0; used < size; ++i) {
        SmokeNode& n = nodes[used];
        const float fi = static_cast<float>(i);
        const float t = fi * 0.016f;
        float y = (1.0f - std::cos(t * waveY + p)) * (ampY / waveY) * (1.0f - std::exp(-0.01f * fi));
        y -= (kSqrtPi * 0.9f * (1.0f / sb) * 0.5f * std::erf(sb * fi) + fi * 0.1f) * speedY;
        const float s = std::sin(t + p + widthPhase);
        const float sw = s * swing;
        const float w = (1.0f - sw * sw) * w0;
        const float g = 1.0f - std::exp(-t * spread);
        const float ang = t * waveX + p;
        const float sn = std::sin(ang);
        n.pos = {sn * g * w, y, std::cos(ang) * g * w};
        n.off = {0.5f * windW * t * t + g * w * windW, 0.0f, 0.0f};
        n.spread = power(1.0f - g, 8);
        float a = smokeAlphaCurve(l.alphaTempo, len, fi) * smokeTailCurve(l.tailAlphaTempo, tail, fi);
        n.alpha = std::clamp(a, 0.0f, 1.0f) * fade;
        acc += 1.0f;
        const float vv = acc / pictureHeight - sn;
        n.uv[0] = vv * 0.1f;
        n.uv[1] = vv * 0.1f + l.scroll + l.baseUv;
        n.color = bytes;
        ++used;
        ++l.count;
        if (fi >= len) break;
    }
}

void SmokeSystem::build(const SmokeView& view, std::vector<ParticleVertex>& out) {
    const Mat4& r = view.rotation;
    const Mat4 rinv = transposed(r);  // a rotation's inverse
    const V3 vd = view.viewDir;
    for (SmokeLayer& l : layers) {
        if (l.count < 2 || static_cast<size_t>(l.first) + l.count > nodes.size()) continue;
        const float spreadW = l.spreadX.now[0] * l.noise[SmokeLayer::WidthNoise].value.now[0];
        const float p = l.phase + l.noise[SmokeLayer::PhaseNoise].value.now[0] + l.phaseShift.now[0];
        const float halfTick = l.tickness.now[0] * 0.5f;
        float acc = 0.0f;
        for (uint32_t k = 1; k < l.count; ++k) {
            SmokeNode& a = nodes[l.first + k];
            const SmokeNode& prev = nodes[l.first + k - 1];
            const float t = static_cast<float>(k) * 0.016f;
            V3 d = transform3({a.pos[0] - prev.pos[0], a.pos[1] - prev.pos[1], a.pos[2] - prev.pos[2]}, r);
            a.side = transform3(cross(d, vd), rinv);
            V3 flat = normalize(transform3({a.pos[0], 0.0f, a.pos[2]}, r));
            V3 eye = normalize({vd[0], 0.0f, vd[2]});
            const float dot = flat[0] * eye[0] + flat[1] * eye[1] + flat[2] * eye[2];
            const float s = std::sqrt(1.0f - dot * dot);
            const float e = 1.0f - std::exp(t * spreadW * -2.0f);
            const float ad = std::fabs(dot);
            const float h = (ad + 1.0f) * 0.5f;
            float wx = (std::sin(t * 0.5f + p) * 1.5f + 10.0f) * h * e;
            float wy = (std::sin(t * 1.5f + p) * 1.5f + 10.0f) * h * e;
            if (1.0f > wx) wx = 1.0f;
            if (1.0f > wy) wy = 1.0f;
            a.width = {wx * halfTick, wy * halfTick};
            float lit = a.spread + ad;
            lit = 0.0f > lit ? 0.0f : std::min(lit, 1.0f);
            const float m = a.alpha * lit;
            const float mm = std::min(m, 1.0f);
            const float edge = length(a.side) * 0.3f;
            const float q = 0.0f > edge ? 0.0f : std::min(edge, mm);
            a.color[3] = static_cast<uint8_t>(static_cast<int32_t>(q * m * view.fade * 255.0f));
            acc += 1.0f;
            const float vv = acc / pictureHeight - s;
            a.uv[0] = vv * 0.1f;
            a.uv[1] = vv * 0.1f + l.scroll + l.baseUv;
        }
        for (uint32_t k = 0; k + 1 < l.count; ++k) {
            const SmokeNode& a = nodes[l.first + k];
            const SmokeNode& b = nodes[l.first + k + 1];
            const V3 pa{a.pos[0] + a.off[0], a.pos[1] + a.off[1], a.pos[2] + a.off[2]};
            const V3 pb{b.pos[0] + b.off[0], b.pos[1] + b.off[1], b.pos[2] + b.off[2]};
            ParticleVertex v[4];
            auto corner = [&](ParticleVertex& out, const V3& at, const SmokeNode& n, float sign, float wdt, float u) {
                const V3 q{at[0] + sign * n.side[0] * wdt, at[1] + sign * n.side[1] * wdt, at[2] + sign * n.side[2] * wdt};
                auto c = view.toClip.apply(q[0], q[1], q[2], 1.0f);
                out.x = c[0], out.y = c[1], out.z = c[2], out.w = c[3];
                out.u = u, out.v = n.uv[1];
                for (size_t i = 0; i < 4; ++i) out.color[i] = static_cast<float>(n.color[i]) / 255.0f;
            };
            corner(v[0], pb, b, -1.0f, b.width[0], 0.0f);
            corner(v[1], pb, b, 1.0f, b.width[1], 1.0f);
            corner(v[2], pa, a, -1.0f, a.width[0], 0.0f);
            corner(v[3], pa, a, 1.0f, a.width[1], 1.0f);
            for (int i : {0, 1, 2, 2, 1, 3}) out.push_back(v[i]);
        }
    }
}

}  // namespace nyan::diesel

#pragma once

#include <array>
#include <cstddef>
#include <cstring>

#include "nyan/cs2/emote.hpp"

// The point arithmetic of E-mote poses (see emote.cpp), written once for one point (T = float) and for
// four at a time (T = F4: SSE or NEON). Both do the same operations in the same order, so they give
// the same bits.
namespace nyan::cs2::emote {

// GCC / Clang vector extensions, as in hg_image.cpp.
typedef float F4 __attribute__((vector_size(16)));

template <class T>
inline void bernstein(T t, T b[4]) {
    const T s = 1.0f - t;
    b[0] = s * s * s, b[1] = 3.0f * s * s * t, b[2] = 3.0f * s * t * t, b[3] = t * t * t;
}

// Points of the unit square through a 4x4 Bezier patch.
template <class T>
inline void patch(const float* P, T u, T v, T& outX, T& outY) {
    T bu[4], bv[4];
    bernstein(u, bu);
    bernstein(v, bv);
    T x = u - u, y = x;  // 0
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 4; ++i) {
            const T w = bu[i] * bv[j];
            x += w * P[(j * 4 + i) * 2];
            y += w * P[(j * 4 + i) * 2 + 1];
        }
    }
    outX = x, outY = y;
}

template <class T, class Step>
inline void bend(const Step& s, T& x, T& y) {
    const T u = (x + s.ox) / s.w, v = (y + s.oy) / s.h;
    T px, py;
    patch(s.mesh, u, v, px, py);
    x = px * s.w - s.ox;
    y = py * s.h - s.oy;
}

// n points (or fours of points) through the steps from `s` up. `held`: there is a Rigid step among
// them. From it on the meshes move the points by the displacement of the layer's origin ((0, 0) in
// its own space), which therefore goes along.
template <class T, class Step>
void applySteps(const Step* s, bool held, T* x, T* y, size_t n) {
    float qx = 0, qy = 0;
    bool rigid = false;
    for (; s; s = s->up) {
        if (s->kind == Step::Kind::Rigid) {
            rigid = true;
        } else if (s->kind == Step::Kind::Mesh) {
            float nqx = qx, nqy = qy;
            if (held) bend(*s, nqx, nqy);
            if (rigid) {
                const float dx = nqx - qx, dy = nqy - qy;
                for (size_t k = 0; k < n; ++k) x[k] += dx, y[k] += dy;
            } else {
                for (size_t k = 0; k < n; ++k) bend(*s, x[k], y[k]);
            }
            qx = nqx, qy = nqy;
        } else {
            const float a = s->a, b = s->b, c = s->c, d = s->d, tx = s->tx, ty = s->ty;
            for (size_t k = 0; k < n; ++k) {
                const T nx = a * x[k] + b * y[k] + tx;
                const T ny = c * x[k] + d * y[k] + ty;
                x[k] = nx, y[k] = ny;
            }
            if (held) {
                const float nx = a * qx + b * qy + tx;
                const float ny = c * qx + d * qy + ty;
                qx = nx, qy = ny;
            }
        }
    }
}

// The grid's points in the unit square and, for a layer's own mesh, each control point's weight there.
struct UnitGrid {
    static constexpr int kPoints = EmoteModel::kPoints, kStride = EmoteModel::kStride;
    alignas(16) float u[kStride], v[kStride];
    alignas(16) float weight[kStride / 4][16][4];

    UnitGrid() {
        constexpr int g = EmoteModel::kGrid;
        for (int k = 0; k < kStride; ++k) {
            const int p = k < kPoints ? k : kPoints - 1;  // the padding repeats the last point
            u[k] = static_cast<float>(p % (g + 1)) / g, v[k] = static_cast<float>(p / (g + 1)) / g;
            float bu[4], bv[4];
            bernstein(u[k], bu);
            bernstein(v[k], bv);
            for (int c = 0; c < 16; ++c) weight[k / 4][c][k % 4] = bu[c % 4] * bv[c / 4];
        }
    }
    static const UnitGrid& get() {
        static const UnitGrid grid;
        return grid;
    }
};

// An image's grid: its rectangle (w x h, the origin at ox, oy), bent by the layer's own mesh (none: null),
// then through its steps. x and y take kStride floats.
template <class T = F4, class Step>
void gridPoints(const float* mesh, float w, float h, float ox, float oy, const Step* steps, bool held, float* x, float* y) {
    constexpr size_t kLanes = sizeof(T) / sizeof(float), n = static_cast<size_t>(EmoteModel::kStride) / kLanes;
    const UnitGrid& grid = UnitGrid::get();
    T xs[n], ys[n];
    for (size_t k = 0; k < n; ++k) {
        T px, py;
        if (mesh) {
            px = T{}, py = T{};
            for (int c = 0; c < 16; ++c) {
                T weight;
                std::memcpy(&weight, &grid.weight[k * kLanes / 4][c][k * kLanes % 4], sizeof(T));
                px += weight * mesh[c * 2];
                py += weight * mesh[c * 2 + 1];
            }
        } else {
            std::memcpy(&px, &grid.u[k * kLanes], sizeof(T));
            std::memcpy(&py, &grid.v[k * kLanes], sizeof(T));
        }
        xs[k] = px * w - ox;
        ys[k] = py * h - oy;
    }
    applySteps<T>(steps, held, xs, ys, n);
    std::memcpy(x, xs, sizeof xs);
    std::memcpy(y, ys, sizeof ys);
}

}  // namespace nyan::cs2::emote

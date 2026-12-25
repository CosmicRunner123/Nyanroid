#include "nyan/luca/spline.hpp"

#include "nyan/common/error.hpp"

// Compile with -ffp-contract=off, as image_motion.cpp.

namespace nyan::luca {

// Kanon.exe 0x140159570, CARTAGRA.exe 0x1401b62c0. The end, the times and the segment stay as they were.
void SplinePath::reset(float atX, float atY) {
    keys_.clear();
    state = Off;
    x = atX, y = atY;
    sameX_ = sameY_ = true;
}

void SplinePath::add(int time, float px, float py) {
    Key key;
    key.time = time, key.x = px, key.y = py;
    keys_.push_back(key);
}

// Kanon.exe 0x140123a20, CARTAGRA.exe 0x14017f600.
void SplinePath::set(const std::vector<SplineEntry>& list, int loop, float startX, float startY, const Scale& scale) {
    float x0 = 0.0f, y0 = 0.0f;
    if (loop == 0) {
        x0 = startX, y0 = startY;
    } else if (loop < 0) {
        for (const SplineEntry& e : list) {
            if (e.frames == 0) break;
            x0 = static_cast<float>(e.x), y0 = static_cast<float>(e.y);
        }
    }
    reset(x0, y0);
    for (const SplineEntry& e : list) {
        if (e.frames == 0) break;
        const float px = (static_cast<float>(scale.width) * static_cast<float>(e.x)) / static_cast<float>(scale.scriptWidth) + x0;
        const float py = (static_cast<float>(scale.height) * static_cast<float>(e.y)) / static_cast<float>(scale.scriptHeight) + y0;
        if (px != x) sameX_ = false;
        if (py != y) sameY_ = false;
        if (keys_.empty()) add(0, x, y);
        add(e.frames, px, py);
    }
    if (loop == 0) startOnce();
    else startAgain();
}

// The curve from key `from` to key `to`; it stands in `to`.
void SplinePath::curve(size_t before, size_t from, size_t to, size_t after) {
    const Key &p = keys_[before], &k = keys_[from], &m = keys_[after];
    Key& n = keys_[to];
    const float whole = static_cast<float>(n.time - p.time);
    const float t1 = static_cast<float>(n.time - k.time), t2 = static_cast<float>(m.time - k.time);
    auto one = [&](float vp, float vk, float vn, float vm, float& a, float& b, float& c, float& d) {
        const float slope = (vn - vp) / whole;
        const float q = (vn - vk) / t1 - slope, r = (vm - vk) / t2 - slope;
        d = vk;
        c = slope;
        b = (q * 3.0f - r) / t1;
        a = (r - (q + q)) / (t1 * t1);
    };
    one(p.x, k.x, n.x, m.x, n.ax, n.bx, n.cx, n.dx);
    one(p.y, k.y, n.y, m.y, n.ay, n.by, n.cy, n.dy);
}

void SplinePath::begin() {
    x = keys_[0].x, y = keys_[0].y;
    elapsed_ = 0.0f;
    start_ = 0.0f;
    segment_ = 1;
    next_ = static_cast<float>(keys_[1].time);
}

// Kanon.exe 0x140159700, CARTAGRA.exe 0x1401b6410. The last real segment looks ahead to a key that is all 0 (exe).
void SplinePath::startOnce() {
    if (keys_.empty()) return;
    const size_t n = keys_.size();
    total_ = 0.0f;
    for (size_t k = 1; k < n; ++k) {
        total_ = static_cast<float>(keys_[k].time) + total_;
        keys_[k].time = static_cast<int32_t>(total_);
        endX_ = keys_[k].x, endY_ = keys_[k].y;
    }
    add(0, 0.0f, 0.0f);
    for (size_t k = 0; k < n; ++k) curve(k ? k - 1 : 0, k, k + 1, k + 1 + (k != n - 1 ? 1 : 0));
    begin();
    state = Once;
}

// Kanon.exe 0x140159ad0, CARTAGRA.exe 0x1401b67a0. A list of fewer than three places does nothing.
void SplinePath::startAgain() {
    if (keys_.size() <= 3) return;
    const size_t n = keys_.size();
    total_ = 0.0f;
    for (size_t k = 1; k <= 3; ++k) keys_.push_back(Key(keys_[k]));
    for (size_t k = 0; k < n; ++k) {
        total_ = static_cast<float>(keys_[k].time) + total_;
        keys_[k].time = static_cast<int32_t>(total_);
    }
    int32_t t = static_cast<int32_t>(total_);
    for (size_t k = n; k < keys_.size(); ++k) t = keys_[k].time += t;
    total_ = static_cast<float>(keys_[n].time);
    for (size_t k = 0; k < n; ++k) curve(k ? k - 1 : n - 1, k, k + 1, k + 2);
    begin();
    state = Again;
}

// Kanon.exe 0x140159fa0, CARTAGRA.exe 0x1401b6bd0.
bool SplinePath::step(const MotionFrame& frame) {
    if (state <= Off) return state != Off;
    elapsed_ = static_cast<float>(static_cast<double>(elapsed_) + frame.step);
    if (state == Once && (frame.skipping || total_ <= elapsed_)) {
        reset(0.0f, 0.0f);
        x = endX_, y = endY_;
        state = Ended;
        return true;
    }
    if (state == Again && total_ <= elapsed_) {
        segment_ = 1;
        elapsed_ = next_ = static_cast<float>(keys_[1].time);
    }
    if (next_ <= elapsed_) {
        start_ = next_;
        ++segment_;
        // The exe reads on behind its keys; only a list with a time below 0 gets there.
        if (static_cast<size_t>(segment_) >= keys_.size()) fail("SPLINE: a list runs backwards");
        next_ = static_cast<float>(keys_[static_cast<size_t>(segment_)].time);
    }
    const Key& key = keys_[static_cast<size_t>(segment_)];
    const float u = elapsed_ - start_;
    if (!sameX_) x = ((u * key.ax + key.bx) * u + key.cx) * u + key.dx;
    if (!sameY_) y = ((u * key.ay + key.by) * u + key.cy) * u + key.dy;
    return true;
}

}  // namespace nyan::luca

// Where a target's 3D scene draws among its 2D items, and the quad of a 3D sprite.
//
// The scene (TokyoNecro_en.exe, CTaskMain's render pass 0x43a8c0): a target's draw list is walked
// in order (priority, then creation time). An entry of priority below 0 draws itself (vtable +0x3c);
// the first entry of priority 0 or more whose scene object is valid (CSceneObject +0x18: the Mware
// scene object made) and visible (+0x1c: not erased) makes 0x43ad90 hand every valid, visible scene
// object of that list to the scene manager, and the target renders the scene once (vtable +0x2bc,
// 0x46c070: Mware's BeginScene / Render / EndScene over the target's picture so far; the target's
// +0x534 holds it to once a frame). So a target's scene objects draw together at that entry's place,
// sharing one depth buffer, and not at all when no such entry is listed.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

namespace nyan::diesel {

// One target's scene as the layout gathers it: where it goes (the index in the frame's items its
// first starting entry came to) and the items its scene objects drew, in list order.
template <typename Item>
struct SceneBatch {
    bool placed = false;
    size_t at = 0;
    std::vector<Item> items;
};

// Whether a listed scene object starts its target's scene render (0x43a8c0).
inline bool startsScene(int32_t priority, bool valid, bool erased) { return priority >= 0 && valid && !erased; }

// The scenes into the frame's items at their places (later places first, so earlier ones hold);
// a scene that no entry started is dropped.
template <typename Item>
void spliceScenes(std::vector<Item>& items, std::map<uint32_t, SceneBatch<Item>>& scenes) {
    std::vector<std::pair<size_t, uint32_t>> places;
    for (const auto& [target, s] : scenes) {
        if (s.placed) places.emplace_back(s.at, target);
    }
    std::sort(places.begin(), places.end());
    for (auto it = places.rbegin(); it != places.rend(); ++it) {
        auto& s = scenes[it->second];
        const size_t at = std::min(it->first, items.size());
        items.insert(items.begin() + static_cast<std::ptrdiff_t>(at), std::make_move_iterator(s.items.begin()),
                     std::make_move_iterator(s.items.end()));
    }
}

// A 3D sprite's quad (Mware::CSprite3D +0x18, 0x10028f90): the corners (-w/2, h/2), (w/2, h/2),
// (-w/2, -h/2), (w/2, -h/2) of the picture's size; the UVs of the source rectangle (0, 0, w, h) inset
// half a texel ((x + 0.5) / W .. (x + w - 0.5) / W, the texture's +0x14 read as 1 / its size).
struct Sprite3DQuad {
    std::array<std::array<float, 3>, 4> position{};
    std::array<std::array<float, 2>, 4> uv{};
};

inline Sprite3DQuad sprite3DQuad(float w, float h) {
    Sprite3DQuad q;
    q.position = {{{-w * 0.5f, h * 0.5f, 0.0f}, {w * 0.5f, h * 0.5f, 0.0f}, {-w * 0.5f, -h * 0.5f, 0.0f}, {w * 0.5f, -h * 0.5f, 0.0f}}};
    const float u0 = 0.5f / w, u1 = (w - 0.5f) / w, v0 = 0.5f / h, v1 = (h - 0.5f) / h;
    q.uv = {{{u0, v0}, {u1, v0}, {u0, v1}, {u1, v1}}};
    return q;
}

// The point SQSprite3D's matrix (0x49cf40) moves to the origin before its scale and rotation:
// (centre - 0.5) x size + pivot (the exe's Translation is by its negation).
inline std::array<float, 3> sprite3DAnchor(const std::array<float, 3>& centre, const std::array<float, 3>& pivot, float w, float h) {
    return {(centre[0] - 0.5f) * w + pivot[0], (centre[1] - 0.5f) * h + pivot[1], pivot[2]};
}

// SQSprite3D's colour byte (0x49d180): a colour or fade of 0..1 times 255, cut to a byte.
inline float sprite3DByte(float x) { return static_cast<float>(static_cast<uint8_t>(static_cast<int>(x * 255.0f))) / 255.0f; }

}  // namespace nyan::diesel

// Unit tests for the Diesel renderer, on made-up frames: quads drawn together, filters' kept results,
// and smooth motion's frames that are drawn only when something needs them. All compare pixels with
// the same frames drawn the plain way. The OpenGL ES 3 context is SDL's offscreen driver's (ctest sets
// it); without one the tests are skipped.

#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

#include <SDL3/SDL.h>

#include "diesel/renderer.hpp"

namespace {

using nyan::diesel::DrawItem;
using nyan::diesel::RenderTarget;
using nyan::render::dieselr::Renderer;
using Items = std::vector<DrawItem>;
using Targets = std::vector<RenderTarget>;
using Pixels = std::vector<uint8_t>;

int failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

constexpr int kW = 96, kH = 64;

std::unique_ptr<Renderer> makeRenderer() {
    return std::make_unique<Renderer>(
        kW, kH, [](const std::string&) { return std::optional<nyan::Bytes>(); }, nullptr);
}

std::shared_ptr<const nyan::diesel::Image> noise(int w, int h, uint32_t seed) {
    auto img = std::make_shared<nyan::diesel::Image>();
    std::mt19937 r(seed);
    img->width = w, img->height = h;
    img->rgba.resize(static_cast<size_t>(w * h * 4));
    for (auto& b : img->rgba) b = static_cast<uint8_t>(r());
    return img;
}

std::shared_ptr<const nyan::diesel::GlyphImage> glyph(int pitch, int rows, uint32_t seed) {
    auto g = std::make_shared<nyan::diesel::GlyphImage>();
    std::mt19937 r(seed);
    g->pitch = pitch, g->rows = rows;
    g->alpha.resize(static_cast<size_t>(pitch * rows));
    for (auto& b : g->alpha) b = static_cast<uint8_t>(r());
    return g;
}

void place(DrawItem& d, float x, float y, float w, float h, float shear = 0) {
    d.quad.corner = {{{x, y, 1}, {x + w, y + shear, 1}, {x - shear, y + h, 1}, {x + w - shear, y + h + shear, 1}}};
}

void colour(DrawItem& d, float r, float g, float b, float a) {
    for (auto& c : d.color) c = {r, g, b, a};
}

// The frame as present() shows it, at the game's size.
Pixels shown(Renderer& r) {
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    r.present(kW, kH, fbo);
    Pixels px(static_cast<size_t>(kW * kH * 4));
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    return px;
}

// Made-up frames that go on from each other: the same pictures and ids, moved, with targets that are
// drawn afresh, kept, added to or copied, and captures taken, frozen or taken of the last frame.
struct Script {
    std::mt19937 rng{7};
    std::vector<std::shared_ptr<const nyan::diesel::Image>> pictures{noise(40, 30, 1), noise(64, 64, 2), noise(20, 50, 3)};
    std::vector<std::shared_ptr<const nyan::diesel::GlyphImage>> glyphs{glyph(8, 9, 4), glyph(12, 7, 5), glyph(4, 4, 6)};
    Targets targets;
    Items items;

    int pick(int n) { return static_cast<int>(rng() % static_cast<uint32_t>(n)); }
    float real(float a, float b) { return a + (b - a) * static_cast<float>(rng() % 10000) / 10000.0f; }

    DrawItem item(uint32_t target) {
        DrawItem d;
        d.target = target;
        place(d, real(-30, kW), real(-30, kH), real(5, 60), real(5, 60), real(-6, 6));
        colour(d, real(0, 1), real(0, 1), real(0, 1), real(0, 1));
        d.blendMode = pick(4) ? 1 : pick(21);
        d.filtering = pick(2) != 0;
        if (pick(3) == 0) {
            d.kind = DrawItem::Kind::Color;
        } else {
            d.picture = pictures[static_cast<size_t>(pick(3))];
            d.srcW = d.picture->width, d.srcH = d.picture->height;
            if (pick(5) == 0) d.uvOffsetX = real(0, 1);
            if (pick(5) == 0) d.filter.shadingPower = 1.0f, d.filter.shadingDensity = 40.0f;
            if (pick(5) == 0) d.filter.rasterPower = 0.1f, d.filter.rasterFrequency = 1.0f, d.filter.rasterPhase = real(0, 1);
            if (pick(6) == 0) d.filter.sepia = 0.5f;
        }
        if (pick(8) == 0) d.dither = true;
        return d;
    }
    void text(uint32_t target) {
        Items line;
        auto batch = std::make_shared<nyan::diesel::ShadowBatch>();
        const float x = real(0, 40), y = real(0, 50);
        for (int i = 0; i < 6; ++i) {
            DrawItem d;
            d.kind = DrawItem::Kind::Glyph;
            d.target = target;
            d.glyph = glyphs[static_cast<size_t>(pick(3))];
            place(d, x + static_cast<float>(i) * 7, y, static_cast<float>(d.glyph->pitch), static_cast<float>(d.glyph->rows));
            colour(d, 1, 1, 0.5f, 1);
            line.push_back(d);
            batch->glyphs.push_back(d);
            batch->offsets.push_back({{1, 1}, {2, 1}});
        }
        batch->color = {0.1f, 0, 0.2f, 0.7f};
        DrawItem s;
        s.kind = DrawItem::Kind::Shadow;
        s.target = target;
        s.shadow = batch;
        items.push_back(s);
        items.insert(items.end(), line.begin(), line.end());
    }
    void next() {
        items.clear();
        targets.clear();
        // Targets 1 .. 3 and mask 4, each there most of the time and made in one of the ways.
        for (uint32_t id = 1; id <= 4; ++id) {
            if (pick(12) == 0) continue;
            RenderTarget t;
            t.id = id;
            t.mask = id == 4;
            t.width = id == 4 ? kW : 50, t.height = id == 4 ? kH : 40;
            switch (pick(60)) {
            case 0: t.draw = false; t.reset = false; break;
            case 1: t.draw = false; break;
            case 2: t.reset = false; break;
            case 3: t.clear = true; break;
            case 4: t.copyFrom = id == 1 ? 2 : 1; break;
            case 5: t.delayed = true; break;
            default: break;
            }
            targets.push_back(t);
            for (int i = pick(3); i >= 0; --i) items.push_back(item(id));
            if (pick(3) == 0) items.push_back(shows(id == 1 ? 2 : 1, id));
        }
        for (int i = 2 + pick(5); i > 0; --i) items.push_back(item(0));
        for (int i = pick(4); i >= 0; --i) text(pick(5) ? 0 : 1);
        for (uint32_t id = 1; id <= 3; ++id) {
            if (pick(3)) items.push_back(shows(id, 0));
        }
        if (pick(3) == 0) items.back().mask = 4;
        if (pick(3) == 0) {
            DrawItem d = item(0);
            d.kind = DrawItem::Kind::Screen;
            d.picture = nullptr;
            d.screen = 9;
            d.srcW = kW, d.srcH = kH;
            d.capture = pick(5) == 0;
            d.takeLastFrame = !d.capture && pick(4) == 0;
            items.push_back(d);
        }
        for (size_t i = 0; i < items.size(); ++i) items[i].smoothId = i + 1;
    }
    DrawItem shows(uint32_t id, uint32_t target) {
        DrawItem d = item(target);
        d.kind = DrawItem::Kind::Target;
        d.picture = nullptr;
        d.renderTarget = id;
        d.srcW = 50, d.srcH = 40;
        return d;
    }
    // The next state as the host foresees it: everything a little further.
    Items ahead() {
        Items to = items;
        for (auto& d : to) {
            for (auto& c : d.quad.corner) c[0] += 3.0f;
        }
        return to;
    }
};

// Items drawn together come out as items drawn one by one (a Shadow item with nothing in it draws
// nothing, but what waits is drawn before it).
void testBatches() {
    auto together = makeRenderer(), single = makeRenderer();
    Script s;
    for (int f = 0; f < 80; ++f) {
        s.next();
        // (Runs of the same state are what the games' text is: some here too.)
        for (int i = 0; i < 40; ++i) {
            DrawItem d;
            d.kind = DrawItem::Kind::Glyph;
            d.glyph = s.glyphs[static_cast<size_t>(i % 3)];
            place(d, s.real(-5, kW), s.real(-5, kH), 12.5f, 9.25f, s.real(-3, 3));
            colour(d, s.real(0, 1), 1, 0, 0.6f);
            s.items.push_back(d);
        }
        Items apart;
        for (const auto& d : s.items) {
            apart.push_back(d);
            // (A shadow's own copy with a dither whose pattern is never 0 is laid over everything, so it
            // is not drawn ahead, nor are those after it.)
            if (d.kind == DrawItem::Kind::Shadow && f % 2) {
                DrawItem all = d;
                all.shadow = std::make_shared<nyan::diesel::ShadowBatch>();
                all.dither = true;
                apart.insert(apart.end() - 1, all);
            }
            DrawItem stop;
            stop.kind = DrawItem::Kind::Shadow;
            stop.target = d.target;
            apart.push_back(stop);
        }
        together->draw(s.items, s.targets);
        single->draw(apart, s.targets);
        CHECK(shown(*together) == shown(*single));
    }
    CHECK(together->counts().batches * 2 < single->counts().batches);

    // Shadows drawn before the target's pass leave the glyphs their places in the atlas: from another
    // place, a glyph drawn between pixels can come out a level off.
    auto ahead = makeRenderer(), inTurn = makeRenderer();
    for (uint32_t f = 0; f < 40; ++f) {
        Items items;
        for (uint32_t i = 0; i < 30; ++i) {
            DrawItem d;
            d.kind = DrawItem::Kind::Glyph;
            d.glyph = glyph(5 + s.pick(90), 5 + s.pick(60), f * 30 + i);
            place(d, s.real(0, 60), s.real(0, 40), s.real(5, 40), s.real(5, 40));
            for (auto& c : d.color) c = {s.real(0, 1), s.real(0, 1), s.real(0, 1), s.real(0, 1)};
            d.blendMode = 1;
            items.push_back(d);
        }
        DrawItem shadow;
        shadow.kind = DrawItem::Kind::Shadow;
        auto batch = std::make_shared<nyan::diesel::ShadowBatch>();
        batch->glyphs = {items.back()};
        batch->offsets = {{{1, 1}}};
        shadow.shadow = batch;
        items.back() = shadow;
        // (An empty one with a dither first: none is drawn ahead.)
        Items turn = items;
        shadow.shadow = std::make_shared<nyan::diesel::ShadowBatch>();
        shadow.dither = true;
        turn.insert(turn.begin(), shadow);
        ahead->draw(items, {});
        inTurn->draw(turn, {});
        CHECK(shown(*ahead) == shown(*inTurn));
    }

    // One line of text is one call, whatever its length; a mode that reads the picture is never joined.
    auto r = makeRenderer();
    Items line(20000);
    for (size_t i = 0; i < line.size(); ++i) {
        line[i].kind = DrawItem::Kind::Glyph;
        line[i].glyph = s.glyphs[i % 3];
        place(line[i], static_cast<float>(i % 90), static_cast<float>(i / 90 % 60), 5, 5);
        colour(line[i], 1, 1, 1, 0.5f);
    }
    r->draw(line, {});
    CHECK(r->counts().quads == 20000 && r->counts().batches == 3);  // (8192 quads at most)
    for (auto& d : line) d.blendMode = 6;
    line.resize(5);
    r->draw(line, {});
    CHECK(r->counts().batches == 8);
    CHECK(glGetError() == GL_NO_ERROR);
}

// A filter chain on a picture that does not change runs once while its values stay, and its kept
// result is what running it again gives; on a target it runs every time.
void testKeptFilters() {
    Script s;
    auto r = makeRenderer();
    Items items(3);
    for (size_t i = 0; i < 3; ++i) {
        items[i].picture = s.pictures[i];
        items[i].srcW = s.pictures[i]->width, items[i].srcH = s.pictures[i]->height;
        place(items[i], static_cast<float>(i) * 20, 5, 40, 40);
        colour(items[i], 1, 1, 1, 0.8f);
    }
    items[0].filter.shadingPower = 1.0f, items[0].filter.shadingDensity = 60.0f;
    items[1].filter.rasterPower = 0.2f, items[1].filter.rasterFrequency = 2.0f, items[1].filter.sepia = 1.0f;
    items[2].filter.monochrome[0] = 1.0f;
    for (int f = 0; f < 200; ++f) {
        items[0].filter.ripplePhase = static_cast<float>(f) * 0.01f;  // the ripple is off: no change
        items[1].filter.rasterPhase = static_cast<float>(f) * 0.01f;
        const uint64_t before = r->counts().filtered;
        r->draw(items, {});
        CHECK(r->counts().filtered - before == (f == 0 ? 3u : 1u));
        if (f % 20 == 0) {
            auto fresh = makeRenderer();
            fresh->draw(items, {});
            CHECK(shown(*r) == shown(*fresh));
        }
    }
    // What is not seen is not filtered.
    uint64_t before = r->counts().filtered;
    place(items[1], -50, 5, 40, 40);
    items[1].filter.rasterPhase = 0.5f;
    colour(items[2], 1, 1, 1, 0);
    items[2].filter.monochrome[0] = 0.5f;
    r->draw(items, {});
    CHECK(r->counts().filtered == before);
    // A result unused for a while is let go, and made again.
    for (int f = 0; f < 200; ++f) r->draw({}, {});
    colour(items[2], 1, 1, 1, 0);
    r->draw(items, {});
    CHECK(r->counts().filtered == before + 1);

    // Only what the target shows of a picture is filtered: nothing changes in it. (An item that names its
    // corners' places in the picture, here the ones it has anyway, is filtered whole.)
    for (int f = 0; f < 300; ++f) {
        Items one(1);
        DrawItem& d = one[0];
        d.picture = s.pictures[static_cast<size_t>(s.pick(3))];
        d.srcX = s.pick(8), d.srcY = s.pick(8);
        d.srcW = d.picture->width - d.srcX - s.pick(8), d.srcH = d.picture->height - d.srcY - s.pick(8);
        const float w = s.real(5, 900), h = s.real(5, 900);
        place(d, s.real(-w, kW), s.real(-h, kH), s.pick(4) ? w : -w, h, s.pick(2) ? s.real(-80, 80) : 0);
        colour(d, 1, 1, 1, 1);
        d.filtering = s.pick(3) != 0;
        d.filter.rasterPower = 0.3f, d.filter.rasterFrequency = 3.0f, d.filter.rasterPhase = s.real(0, 1);
        if (s.pick(3) == 0) d.filter.hsv[0] = 0.3f;
        Items whole = one;
        whole[0].partUv = true;
        whole[0].uv = {{{0, 0}, {1, 0}, {0, 1}, {1, 1}}};
        auto part = makeRenderer(), full = makeRenderer();
        // (Used before, so that what is left out holds something else.)
        Items other = one;
        other[0].filter.negaposi = 1.0f;
        for (int i = 0; i < 3; ++i) part->draw(other, {}), other[0].filter.rasterPhase += 0.1f;
        part->draw(one, {});
        full->draw(whole, {});
        CHECK(shown(*part) == shown(*full));
        for (auto& c : one[0].quad.corner) c[0] += 20.0f, c[1] -= 10.0f;
        whole[0].quad = one[0].quad;
        part->draw(one, {});
        full->draw(whole, {});
        CHECK(shown(*part) == shown(*full));
        if (failures > 5) break;
    }

    RenderTarget t;
    t.id = 1, t.width = 50, t.height = 40;
    Items target{s.item(1), s.shows(1, 0)};
    target[1].filter.sepia = 1.0f;
    place(target[1], 0, 0, 50, 40);
    colour(target[1], 1, 1, 1, 1);
    r->draw(target, {t});
    before = r->counts().filtered;
    for (int f = 0; f < 5; ++f) r->draw(target, {t});
    CHECK(r->counts().filtered >= before + 5);
    CHECK(glGetError() == GL_NO_ERROR);
}

// Smooth motion's refreshes, one renderer drawing each frame as well (as with smooth motion off), the
// other only when it has to: every picture shown, every readback and every kept picture the same.
void testWaitingFrames() {
    auto plain = makeRenderer(), lazy = makeRenderer();
    Script s;
    int reads = 0;
    for (int f = 0; f < 600; ++f) {
        s.next();
        plain->draw(s.items, s.targets);
        lazy->take(s.items, s.targets);
        const Items to = s.ahead();
        plain->drawBetween(s.items, s.targets, to, 0.5f);
        lazy->drawBetween(s.items, s.targets, to, 0.5f);
        CHECK(shown(*plain) == shown(*lazy));
        // (What reads back does so while the next frame's script runs.)
        if (s.pick(8) == 0) {
            Pixels a, b;
            const uint32_t id = static_cast<uint32_t>(s.pick(5));
            const bool target = id && s.pick(2);
            const bool okA = target ? plain->readTarget(id, 30, 20, a) : plain->readScreen(id ? 9 : 0, 30, 20, a);
            const bool okB = target ? lazy->readTarget(id, 30, 20, b) : lazy->readScreen(id ? 9 : 0, 30, 20, b);
            CHECK(okA == okB && a == b);
            ++reads;
        }
        if (s.pick(8) == 0) {
            plain->showDrawn();
            lazy->showDrawn();
            CHECK(shown(*plain) == shown(*lazy));
        }
    }
    CHECK(reads > 40);
    CHECK(plain->counts().frames == 600);
    std::printf("of 600 made-up frames %d drawn\n", static_cast<int>(lazy->counts().frames));
    CHECK(lazy->counts().frames < 500);

    // Frames of a story that only moves: none is drawn, and one read back late is the last one.
    auto quiet = makeRenderer(), check = makeRenderer();
    Items line(1);
    line[0].kind = DrawItem::Kind::Color;
    colour(line[0], 1, 0.5f, 0, 1);
    for (int f = 0; f < 50; ++f) {
        place(line[0], static_cast<float>(f), 3, 20, 20);
        quiet->take(line, {});
        quiet->drawBetween(line, {}, line, 0.5f);
    }
    CHECK(quiet->counts().frames == 0);
    check->draw(line, {});
    Pixels a, b;
    CHECK(quiet->readScreen(0, kW, kH, a) && check->readScreen(0, kW, kH, b) && a == b);
    CHECK(quiet->counts().frames == 1);
    // The next frame's fade copies the last one, which was not drawn until then.
    Items fade(1);
    fade[0].kind = DrawItem::Kind::Screen;
    fade[0].screen = 5, fade[0].capture = false, fade[0].takeLastFrame = true;
    fade[0].srcW = kW, fade[0].srcH = kH;
    place(fade[0], 0, 0, kW, kH);
    colour(fade[0], 1, 1, 1, 1);
    place(line[0], 60, 30, 20, 20);
    quiet->take(line, {});
    quiet->drawBetween(line, {}, line, 0.5f);
    check->draw(line, {});
    quiet->take(fade, {});
    check->draw(fade, {});
    CHECK(shown(*quiet) == shown(*check));

    // Two targets that read each other, one by copying: the copy comes first and takes the last frame's
    // picture of the other, which was not drawn until then.
    RenderTarget source, copy;
    source.id = 1, source.width = 50, source.height = 40;
    copy = source;
    copy.id = 2, copy.copyFrom = 1;
    line[0].target = 1;
    Items after(2);
    after[0] = line[0];
    after[0].kind = DrawItem::Kind::Target, after[0].renderTarget = 2;
    after[0].srcW = 50, after[0].srcH = 40;
    after[1] = after[0];
    after[1].target = 0, after[1].renderTarget = 1;
    for (auto& d : after) place(d, 0, 0, 50, 40), colour(d, 1, 1, 1, 1);
    place(line[0], 5, 5, 20, 20);
    quiet->take(line, {source});
    quiet->drawBetween(line, {source}, line, 0.5f);
    check->draw(line, {source});
    quiet->take(after, {source, copy});
    check->draw(after, {source, copy});
    CHECK(shown(*quiet) == shown(*check));

    // Something moves on the screen beside a target in which nothing does: the frame itself is not drawn, so
    // the target is drawn for the picture between, whatever the frame before had in it.
    for (int f = 0; f < 4; ++f) {
        Items still(3), next;
        still[0] = line[0];  // in the target, another colour each frame
        colour(still[0], 0.2f * static_cast<float>(f + 1), 1, 0, 1);
        still[1] = after[1];
        still[2] = line[0];
        still[2].target = 0, still[2].smoothId = 7;
        place(still[2], static_cast<float>(10 * f), 40, 9, 9);
        next = still;
        place(next[2], static_cast<float>(10 * f + 10), 40, 9, 9);
        const auto drawn = quiet->counts().frames;
        quiet->take(still, {source});
        quiet->drawBetween(still, {source}, next, 0.5f);
        check->draw(still, {source});
        check->drawBetween(still, {source}, next, 0.5f);
        CHECK(shown(*quiet) == shown(*check));
        CHECK(quiet->counts().frames == drawn);
    }

    // What a waiting frame held is let go once frames are drawn as they come (smooth motion turned off).
    auto held = noise(8, 8, 9);
    Items one(1);
    one[0].picture = held;
    one[0].srcW = one[0].srcH = 8;
    colour(one[0], 1, 1, 1, 0);  // (at alpha 0, but its texture is made all the same and kept for a while)
    auto off = makeRenderer();
    off->take(one, {});
    CHECK(held.use_count() == 3);  // here twice, and in the waiting frame
    off->draw({}, {});
    CHECK(held.use_count() == 2);
    CHECK(glGetError() == GL_NO_ERROR);
}

// Frames that take the screen into a capture wait as well: the picture between takes it for itself, and
// the frame is drawn only for a capture that something shows or reads as the frame took it.
void testWaitingCaptures() {
    auto screenItem = [](uint32_t id, bool capture, float x, float alpha) {
        DrawItem d;
        d.kind = DrawItem::Kind::Screen;
        d.screen = id, d.capture = capture;
        d.srcW = kW, d.srcH = kH;
        place(d, x, 4, 70, 40);
        colour(d, 1, 0.9f, 0.8f, alpha);
        d.filtering = true;
        return d;
    };
    auto plain = makeRenderer(), lazy = makeRenderer();
    Script s;
    int captures = 0, reads = 0;
    // Three captures, each taken for a run of frames, then kept for some, hidden or gone; some shown
    // before they are taken, twice, through a filter, or in a target.
    int mode[4] = {};
    for (int f = 0; f < 900; ++f) {
        s.items.clear(), s.targets.clear();
        RenderTarget t;
        t.id = 1, t.width = 50, t.height = 40;
        t.delayed = s.pick(40) == 0;
        s.targets.push_back(t);
        s.items.push_back(s.item(1));
        if (s.pick(12) == 0) {
            DrawItem in = screenItem(static_cast<uint32_t>(1 + s.pick(3)), s.pick(2) == 0, 0, 1);
            in.target = 1;
            s.items.push_back(in);
        }
        for (int i = 1 + s.pick(3); i > 0; --i) s.items.push_back(s.item(0));
        for (uint32_t id = 1; id <= 3; ++id) {
            if (s.pick(15) == 0) mode[id] = s.pick(6);
            const float x = s.real(-20, 40);
            const float alpha = s.pick(12) ? 0.7f : 0.0f;
            const int m = mode[id];
            if (m == 1 && s.pick(4) == 0) s.items.push_back(screenItem(id, false, x + 9, alpha));  // the one before
            if (m == 1 || m == 2 || m == 5) s.items.push_back(screenItem(id, true, x, alpha)), ++captures;
            if (m == 2) s.items.push_back(screenItem(id, false, x - 9, 0.5f));
            if (m == 3) s.items.push_back(screenItem(id, false, x, alpha));
            if (m == 5) s.items.back().filter.sepia = 0.7f;
            if (s.pick(2)) s.items.push_back(s.item(0));
        }
        s.items.push_back(s.shows(1, 0));
        if (s.pick(40) == 0) {
            s.items.push_back(screenItem(2, false, 0, 1));
            s.items.back().takeLastFrame = true;
        }
        for (size_t i = 0; i < s.items.size(); ++i) s.items[i].smoothId = i + 1;
        plain->draw(s.items, s.targets);
        lazy->take(s.items, s.targets);
        Items to = s.ahead();
        if (s.pick(10) == 0) to = s.items;  // (nothing moves: the frame itself is shown)
        for (float between : {0.3f, 0.7f}) {
            plain->drawBetween(s.items, s.targets, to, between);
            lazy->drawBetween(s.items, s.targets, to, between);
            CHECK(shown(*plain) == shown(*lazy));
        }
        if (s.pick(12) == 0) {
            const uint32_t id = static_cast<uint32_t>(s.pick(4));
            Pixels a, b;
            CHECK(plain->readScreen(id, kW, kH, a) == lazy->readScreen(id, kW, kH, b) && a == b);
            ++reads;
        }
        if (failures > 5) return;
    }
    CHECK(captures > 500 && reads > 40);
    std::printf("of 900 made-up frames with captures %d drawn\n", static_cast<int>(lazy->counts().frames));
    CHECK(lazy->counts().frames < 700);

    // One capture taken frame after frame: none is drawn. The frame that keeps it needs the one before,
    // however the game comes to it: shown at once, after frames without it, or read for a save.
    for (int way = 0; way < 4; ++way) {
        auto quiet = makeRenderer(), check = makeRenderer();
        Items live(2);
        live[0].kind = DrawItem::Kind::Color, live[0].smoothId = 1;
        colour(live[0], 0.2f, 0.9f, 0.4f, 1);
        live[1] = screenItem(9, true, 0, way == 3 ? 0.0f : 0.6f);
        live[1].smoothId = 2;
        auto both = [&](const Items& now, float ahead) {
            Items to = now;
            for (auto& c : to[0].quad.corner) c[0] += ahead;
            check->draw(now, {});
            check->drawBetween(now, {}, to, 0.5f);
            quiet->take(now, {});
            quiet->drawBetween(now, {}, to, 0.5f);
            CHECK(shown(*check) == shown(*quiet));
        };
        for (int f = 0; f < 30; ++f) {
            place(live[0], static_cast<float>(f * 2), 6, 25, 25);
            both(live, 2);
        }
        CHECK(quiet->counts().frames == 0);
        if (way == 2) {
            Pixels a, b;
            CHECK(quiet->readScreen(9, kW, kH, a) && check->readScreen(9, kW, kH, b) && a == b);
            CHECK(quiet->counts().frames == 1);
        }
        if (way == 1) {
            const Items without(1, live[0]);
            for (int f = 0; f < 3; ++f) both(without, 2);
        }
        Items kept = live;
        kept[1] = screenItem(9, false, 10, 1);
        kept[1].smoothId = 2;
        for (int f = 0; f < 5; ++f) both(kept, 3);
        CHECK(quiet->counts().frames == 1);
    }

    // A capture with a picture from a save, taken for two frames and then kept: the save's picture is
    // back at once, on the screen and for the next save.
    {
        auto quiet = makeRenderer(), check = makeRenderer();
        auto saved = std::make_shared<nyan::diesel::ScreenPicture>();
        saved->width = kW, saved->height = kH;
        saved->rgba.assign(static_cast<size_t>(kW * kH * 4), 200);
        for (int f = 0; f < 8; ++f) {
            Items now(2);
            now[0].kind = DrawItem::Kind::Color, now[0].smoothId = 1;
            place(now[0], static_cast<float>(f * 3), 6, 25, 25);
            colour(now[0], 1, 0.2f, 0.1f, 1);
            now[1] = screenItem(9, f == 3 || f == 4, 10, 1);
            now[1].smoothId = 2;
            now[1].screenPicture = saved;
            Items to = now;
            for (auto& c : to[0].quad.corner) c[0] += 3;
            check->draw(now, {});
            check->drawBetween(now, {}, to, 0.5f);
            quiet->take(now, {});
            quiet->drawBetween(now, {}, to, 0.5f);
            CHECK(shown(*check) == shown(*quiet));
            if (f == 5) {
                Pixels a, b;
                CHECK(check->readScreen(9, kW, kH, a) && quiet->readScreen(9, kW, kH, b) && a == b);
                CHECK(!b.empty() && b[0] == 200);
            }
        }
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

// The frame with something in each target, and first on the screen, that draws nothing but keeps the
// renderer from leaving anything out: every target and every item drawn, every filter run whole.
Items allDrawn(const Items& items, const Targets& targets) {
    Items out(1);
    out[0].kind = DrawItem::Kind::Shadow;
    for (const auto& t : targets) {
        DrawItem d;
        d.kind = DrawItem::Kind::Shadow;
        d.target = t.id;
        out.push_back(d);
    }
    out.insert(out.end(), items.begin(), items.end());
    return out;
}

// What nothing shows is not drawn, and no picture changes for it: targets put off until something wants
// them, filters and captures only where a mask lets them through.
void testUnseen() {
    auto all = makeRenderer(), some = makeRenderer(), smooth = makeRenderer();
    Script s;
    int hidden[5] = {};
    Items lasting[5];
    // (Not always wholly: a corner short of it, an alpha or a mode that lets something through.)
    auto cover = [&](DrawItem& d, int w, int h) {
        const float over = s.pick(3) ? 0.0f : 4.0f, by = s.pick(6) ? 0.0f : 1.0f;
        place(d, by - over, -over, static_cast<float>(w) + 2 * over - by, static_cast<float>(h) + 2 * over);
        colour(d, s.real(0, 1), 0.7f, 0.3f, s.pick(6) ? 1.0f : 0.99f);
        d.blendMode = s.pick(6) ? s.pick(2) : 2;
        if (s.pick(5)) d.filter = {}, d.dither = false;
    };
    for (int f = 0; f < 1200; ++f) {
        s.items.clear(), s.targets.clear();
        for (uint32_t id = 1; id <= 4; ++id) {
            if (s.pick(25) == 0) hidden[id] = s.pick(2);
            if (s.pick(30) == 0) continue;
            RenderTarget t;
            t.id = id, t.mask = id == 4;
            t.width = id == 4 ? (f / 300 % 2 ? 130 : kW) : 50, t.height = id == 4 ? (f / 300 % 2 ? 50 : kH) : 40;
            const int way = s.pick(90);
            t.draw = way != 0 && way != 1, t.reset = way != 0 && way != 2;
            t.clear = way == 3;
            if (way == 4) t.copyFrom = id == 1 ? 2 : 1;
            t.delayed = way == 5;
            if (way == 6) t.clearColor = {0.2f, 0.4f, 0.1f, 0.5f};
            s.targets.push_back(t);
            // (Many a target holds the same for many frames, here in one that may be shown or not, or cut off.)
            if (f % 20 == 0) {
                lasting[id].clear();
                for (int i = s.pick(4); i > 0; --i) {
                    lasting[id].push_back(s.item(id));
                    if (s.pick(3) == 0) colour(lasting[id].back(), 1, 1, 1, 0);
                    if (s.pick(5) == 0) cover(lasting[id].back(), t.width, t.height);
                }
            }
            if (!lasting[id].empty() && s.pick(10) == 0) {
                place(lasting[id].back(), s.real(-9, 30), s.real(-9, 30), 20, 20);
            }
            s.items.insert(s.items.end(), lasting[id].begin(), lasting[id].end());
            if (s.pick(20) == 0) s.text(id);
            if (s.pick(5) == 0) {
                s.items.push_back(s.shows(id == 1 ? 2 : 1, id));
                if (id != 4 && s.pick(2)) s.items.back().mask = 4;  // (one that reads itself is undefined)
            }
        }
        for (int i = 1 + s.pick(3); i > 0; --i) s.items.push_back(s.item(0));
        if (s.pick(2)) cover(s.items.back(), kW, kH);
        for (uint32_t id = 1; id <= 3; ++id) {
            s.items.push_back(s.shows(id, 0));
            DrawItem& d = s.items.back();
            if (hidden[id]) colour(d, 1, 1, 1, 0);
            if (hidden[4] == 0 && s.pick(2)) d.mask = 4, d.maskInverse = s.pick(6) == 0;
        }
        for (uint32_t id = 8; id <= 9; ++id) {
            DrawItem d = s.item(0);
            d.kind = DrawItem::Kind::Screen;
            d.picture = nullptr;
            d.screen = id;
            d.srcW = kW, d.srcH = kH;
            d.capture = s.pick(8) != 0;
            if (s.pick(2)) place(d, 0, 0, kW, kH);
            if (s.pick(3)) {
                d.filter.shadingPower = s.real(0.1f, 1), d.filter.shadingDensity = s.real(1, 200);
                d.filter.shadingLevel = 2 * s.pick(3);
            }
            if (s.pick(4) == 0) d.filter.monochrome[0] = 0.5f;
            if (s.pick(8) == 0) d.filter.lensRadius = 20, d.filter.lensDistance = 1;
            if (hidden[4] == 0 && s.pick(6)) d.mask = 4;
            if (s.pick(8) == 0) d.displacementMap = 3, d.displacementScaleX = 0.1f;
            s.items.push_back(d);
        }
        for (size_t i = 0; i < s.items.size(); ++i) s.items[i].smoothId = i + 1;
        Items to = s.ahead();
        for (auto& d : to) {
            if (d.target == 0 && s.pick(20) == 0) colour(d, 1, 1, 1, 0.5f);  // (a hidden one begins to show)
        }
        const Items whole = allDrawn(s.items, s.targets), wholeTo = allDrawn(to, s.targets);
        all->draw(whole, s.targets);
        some->draw(s.items, s.targets);
        CHECK(shown(*all) == shown(*some));
        smooth->take(s.items, s.targets);
        all->drawBetween(whole, s.targets, wholeTo, 0.5f);
        some->drawBetween(s.items, s.targets, to, 0.5f);
        smooth->drawBetween(s.items, s.targets, to, 0.5f);
        const Pixels between = shown(*all);
        CHECK(between == shown(*some));
        CHECK(between == shown(*smooth));
        if (s.pick(6) == 0) {
            const uint32_t id = static_cast<uint32_t>(1 + s.pick(4));
            Pixels a, b, c;
            const bool ok = all->readTarget(id, 50, 40, a);
            CHECK(some->readTarget(id, 50, 40, b) == ok && smooth->readTarget(id, 50, 40, c) == ok && a == b && a == c);
        }
        if (s.pick(6) == 0) {
            const uint32_t id = static_cast<uint32_t>(8 + s.pick(2));
            Pixels a, b, c;
            CHECK(all->readScreen(id, kW, kH, a) && some->readScreen(id, kW, kH, b) && smooth->readScreen(id, kW, kH, c));
            CHECK(a == b && a == c);
        }
        if (failures > 5) return;
    }
    std::printf("of %d made-up targets %d drawn\n", static_cast<int>(all->counts().targets), static_cast<int>(some->counts().targets));
    CHECK(some->counts().targets * 10 < all->counts().targets * 9);

    // The same again is not drawn again; whatever is changed about it is seen.
    {
        auto keep = makeRenderer();
        Targets two(2);
        two[0].id = 1, two[1].id = 2;
        for (auto& t : two) t.width = 50, t.height = 40;
        DrawItem d = s.item(1), under = s.item(2);
        d.blendMode = 1, d.kind = DrawItem::Kind::Texture, d.picture = s.pictures[1];
        d.filter = {}, d.dither = false, d.uvOffsetX = 0, d.filtering = true;
        d.srcW = 40, d.srcH = 40;
        place(d, 2, 3, 41, 33);
        colour(d, 1, 0.9f, 0.8f, 0.7f);
        under.filter = {};
        place(under, 0, 0, 50, 40);
        colour(under, 0.9f, 0.6f, 0.8f, 0.6f);
        DrawItem below = under;
        below.target = 1;
        DrawItem show = s.shows(1, 0);
        show.filter = {}, show.blendMode = 1, show.dither = false;
        place(show, 0, 0, 50, 40);
        colour(show, 1, 1, 1, 1);
        using Change = void (*)(DrawItem&, Script&);
        const Change changes[] = {
            [](DrawItem& i, Script&) { i.srcX = 9; },
            [](DrawItem& i, Script&) { i.srcY = 9; },
            [](DrawItem& i, Script&) { i.srcW = 20; },
            [](DrawItem& i, Script&) { i.srcH = 20; },
            [](DrawItem& i, Script&) { i.quad.corner[3][0] += 5; },
            [](DrawItem& i, Script&) { i.partUv = true, i.uv = {{{0, 0}, {0.5f, 0}, {0, 0.5f}, {1, 1}}}; },
            [](DrawItem& i, Script&) { i.uv[1] = {1, 0}; },
            [](DrawItem& i, Script&) { i.color[2] = {0, 1, 0, 1}; },
            [](DrawItem& i, Script&) { i.blendMode = 2; },
            [](DrawItem& i, Script&) { i.filtering = false; },
            [](DrawItem& i, Script&) { i.uvOffsetX = 0.3f; },
            [](DrawItem& i, Script&) { i.uvOffsetY = 0.3f; },
            [](DrawItem& i, Script&) { i.filter.negaposi = 1; },
            [](DrawItem& i, Script&) { i.dither = true; },
            [](DrawItem& i, Script&) { i.ditherX = 1; },
            [](DrawItem& i, Script&) { i.ditherY = 2; },
            [](DrawItem& i, Script&) { i.dither = false, i.mask = 2; },
            [](DrawItem& i, Script&) { i.maskInverse = true; },
            [](DrawItem& i, Script&) { i.mask = 0, i.displacementMap = 2, i.displacementScaleX = 0.2f; },
            [](DrawItem& i, Script&) { i.displacementScaleY = 0.2f; },
            [](DrawItem& i, Script&) { i.displacementScaleX = 0.4f; },
            [](DrawItem& i, Script& x) { i.picture = x.pictures[0]; },
            [](DrawItem& i, Script&) { i.kind = DrawItem::Kind::Color; },
            [](DrawItem& i, Script&) { i.kind = DrawItem::Kind::Target, i.renderTarget = 2, i.displacementMap = 0; },
        };
        Pixels last;
        for (const Change change : changes) {
            change(d, s);
            const Items now{under, below, d, show};
            keep->draw(now, two);
            auto fresh = makeRenderer();
            fresh->draw(now, two);
            const Pixels px = shown(*keep);
            CHECK(px == shown(*fresh));
            CHECK(px != last);
            last = px;
            const auto drawn = keep->counts().targets;
            for (int i = 0; i < 3; ++i) keep->draw(now, two);
            CHECK(keep->counts().targets == drawn);
            CHECK(shown(*keep) == px);
        }
        // What it reads, and the colour it is cleared to.
        Items now{under, below, d, show};
        colour(now[0], 0.1f, 0.3f, 1, 1);
        keep->draw(now, two);
        CHECK(shown(*keep) != last);
        last = shown(*keep);
        two[0].clearColor = {0, 1, 0, 0.5f};
        place(now[1], 0, 0, 20, 20), place(now[2], 0, 0, 20, 20);
        keep->draw(now, two);
        two[0].clearColor = {1, 0, 0, 0.5f};
        const Pixels green = shown(*keep);
        keep->draw(now, two);
        CHECK(shown(*keep) != green);
    }

    // A target that nothing shows is never drawn, one it masks neither; shown by a frame that does not
    // draw it again, it is what the last frame that drew it would have made.
    auto r = makeRenderer(), full = makeRenderer();
    Targets targets(2);
    targets[0].id = 1, targets[1].id = 2;
    for (auto& t : targets) t.width = 50, t.height = 40;
    Items items{s.item(1), s.item(2), s.shows(1, 0)};
    items[0].filter = {}, items[1].filter = {}, items[2].filter = {};
    items[1].mask = 1;
    place(items[2], 0, 0, 50, 40);
    items[2].renderTarget = 2;
    colour(items[2], 1, 1, 1, 0);
    for (int f = 0; f < 30; ++f) {
        place(items[0], static_cast<float>(f), 0, 30, 30);
        r->draw(items, targets);
        full->draw(allDrawn(items, targets), targets);
    }
    CHECK(r->counts().targets == 0);
    colour(items[2], 1, 1, 1, 1);
    for (auto& t : targets) t.draw = false;
    r->draw(items, targets);
    full->draw(items, targets);
    CHECK(shown(*r) == shown(*full));
    CHECK(r->counts().targets >= 2);

    // One that is not shown but read by another that is drawn (it has text in it) is drawn before that one.
    {
        auto lazy = makeRenderer(), whole = makeRenderer();
        for (auto& t : targets) t.draw = true;
        DrawItem letter;
        letter.kind = DrawItem::Kind::Glyph, letter.target = 2, letter.glyph = s.glyphs[0];
        place(letter, 1, 1, 8, 9);
        colour(letter, 1, 1, 1, 1);
        Items chain{items[0], s.shows(1, 2), letter, items[2]};
        chain[1].filter = {}, chain[1].blendMode = 1, chain[1].dither = false;
        place(chain[1], 0, 0, 50, 40);
        colour(chain[1], 1, 1, 1, 1);
        colour(chain[0], 1, 1, 1, 1);
        place(chain[0], 3, 3, 40, 30);
        colour(chain[3], 1, 1, 1, 0);
        lazy->draw(chain, targets);
        whole->draw(allDrawn(chain, targets), targets);
        for (auto& t : targets) t.draw = false;
        colour(chain[3], 1, 1, 1, 1);
        lazy->draw(chain, targets);
        whole->draw(chain, targets);
        CHECK(shown(*lazy) == shown(*whole));
    }

    // A filtered capture that its mask hides runs no filter.
    Items masked(2);
    masked[0].kind = DrawItem::Kind::Color, masked[0].target = 1;
    colour(masked[0], 1, 1, 1, 0);
    masked[1].kind = DrawItem::Kind::Screen, masked[1].screen = 9, masked[1].mask = 1, masked[1].blendMode = 1;
    masked[1].srcW = kW, masked[1].srcH = kH;
    masked[1].filter.shadingPower = 1, masked[1].filter.shadingDensity = 50;
    place(masked[1], 0, 0, kW, kH);
    colour(masked[1], 1, 1, 1, 1);
    targets.resize(1);
    targets[0].draw = true;
    const auto before = r->counts().filtered;
    r->draw(masked, targets);
    CHECK(r->counts().filtered == before);
    colour(masked[0], 1, 1, 1, 0.5f);
    place(masked[0], 5, 5, 9, 9);
    r->draw(masked, targets);
    CHECK(r->counts().filtered == before + 1);
    CHECK(glGetError() == GL_NO_ERROR);
}

}  // namespace

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("diesel render tests skipped: SDL_Init: %s\n", SDL_GetError());
        return 0;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* window = SDL_CreateWindow("nyan_diesel_render_tests", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext ctx = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!ctx) {
        std::printf("diesel render tests skipped: no OpenGL ES 3 context: %s\n", SDL_GetError());
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    }
    std::printf("on %s\n", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    testBatches();
    testKeptFilters();
    testWaitingFrames();
    testWaitingCaptures();
    testUnseen();
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("diesel render tests passed");
    return 0;
}

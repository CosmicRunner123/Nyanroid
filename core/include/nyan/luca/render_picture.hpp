#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca {

struct EffectPicture;  // picture_effects.hpp
class Layer;           // image_layer.hpp

// A picture that is drawn into (class cRender: Kanon.exe 0x140287c10, CARTAGRA.exe 0x1402eaca0, LUNARiA.exe 0x140277780,
// AIR.exe 0x1402883f0). It has a colour texture and a depth buffer of its own, and is drawn like any picture afterwards.
//
//     render.begin();
//     ... draw through services.canvas ...
//     render.end();
//     render.draw(alpha);
//
// Passes do not nest: one that is open is ended by begin(), as in the exes. An Image shows a render through texture().
//
// The renderer's target is made at the first begin(). (The exes make all of theirs when they start; a phone should not hold
// a dozen pictures as large as the screen for wipes that never come.) It needs Services::host, ::canvas and ::textures.
class RenderPicture {
public:
    // 0 = the design size.
    explicit RenderPicture(Services& services, int width = 0, int height = 0);
    ~RenderPicture();
    RenderPicture(const RenderPicture&) = delete;
    RenderPicture& operator=(const RenderPicture&) = delete;

    // Another size: what was drawn is gone.
    void resize(int width, int height);
    int width() const { return target_.width; }
    int height() const { return target_.height; }
    // The depth state a pass into it starts with (RenderTarget::depth).
    void setDepth(int state) { target_.depth = state; }

    // Drawing goes into it from here on; it starts transparent black. `reset`: its picture side goes back to what it was made
    // with: at 0, 0, whole, white, opaque, not scaled or turned. Kanon.exe 0x140287f10, CARTAGRA.exe 0x1402eafb0.
    void begin(bool reset = true);
    // Kanon.exe 0x140288070, CARTAGRA.exe 0x1402eb130.
    void end(bool reset = true);
    // Something was drawn into it and is still there: false before the first end(), after resize() and after the device's
    // pictures were lost (TextureStore::restore) unless they had been kept. Renders that are made only once ask this and draw again.
    bool filled() const;
    // What was merged into it for a mask (+0x1f50 to +0x1f80; CARTAGRA.exe +0x2270 to +0x22b8, LUNARiA.exe +0x21b0 to +0x21f0,
    // AIR.exe +0x2198 to +0x21d8), for PictureEffects::mergeForMask(), which takes it again while all of it is as it was.
    // begin() clears it.
    struct Merged {
        int picture = 0, mask = 0;        // +0x1f50, +0x1f54: their numbers
        int x = 0, y = 0;                 // +0x1f58: where the picture was
        int sourceX = 0, sourceY = 0;     // CARTAGRA.exe +0x2280
        int width = 0, height = 0;        // +0x1f60: the mask's size
        float scaleX = 0.0f, scaleY = 0.0f;  // +0x1f68: the picture's
        uint32_t color2 = 0;              // +0x1f70
        bool again = false;               // +0x1f74: it was taken again in this frame, nobody else may have it
        uint64_t tone = 0;                // +0x1f78: which tone table (the exe: its address)
        int language = 0;                 // +0x1f80: 0 for a picture without versions
        uint64_t stamp = 0;               // CARTAGRA.exe +0x22b8, LUNARiA.exe +0x21f0, AIR.exe +0x21d8: of the task's render that is the mask
    };
    Merged merge;
    // Lets go of the renderer's target; begin() makes it anew.
    void release();
    // The number of its last begin among those of all renders (CARTAGRA.exe +0x2268, counted in 0x140585a28): another number, another content.
    uint64_t stamp() const { return stamp_; }

    // What drawing takes of it.
    const Texture* texture() const { return &target_.texture; }
    const RenderTarget& target() const { return target_; }
    // With a colour the pass uses this instead of the canvas' own (+0x1f84).
    SepiaTone& sepia() { return target_.sepia; }

    // ---- as a picture

    // Colours white, mode kModeOpaque (the alpha that was drawn into it is not looked at). A caller may change what it likes
    // between end() and draw(); the texture is set by draw(). `params.linear` is the exe's +0xee5: begin() leaves it off, and
    // every drawing that prepares the picture first (draw, drawPlain, prepare) sets it from `smooth`. It stays until the
    // next begin(), so what does not prepare samples as the last drawing did. Mutable for that.
    mutable DrawParams params;
    int8_t smooth = 1;                           // +0xf63: 1 = linear, 0 = points, below 0 = linear only when scaled
    float x = 0.0f, y = 0.0f;                    // where it is drawn
    float shownWidth = 0.0f, shownHeight = 0.0f; // +0xe78, +0xe84
    float sourceX = 0.0f, sourceY = 0.0f, sourceWidth = 0.0f, sourceHeight = 0.0f;  // +0xe88
    bool visible = true;                         // +0x118c
    const Layer* layer = nullptr;                // CARTAGRA.exe +0xf18, +0x1062: the scenario's layer it lies in
    int16_t steps = 0;                           // +0x1188: how wide a wipe's strips are, 0 = the wipe's own

    void setPosition(float left, float top) { x = left, y = top; }        // 0x140113150
    void setSource(float u, float v, float w, float h);                   // 0x140113640: source and size
    void setPart(float left, float top, float u, float v, float w, float h);  // 0x140113790: all three
    // Drawn larger about a point of the picture. 1 = as it is. Kanon.exe 0x1401234d0, 0x140123550.
    void setScale(float scale, float centreX, float centreY);
    // Turned about the vertical line `centreX` of the picture, in degrees, with perspective (+0x678). 0 = not.
    void setTurn(float degrees, float centreX);

    // Kanon.exe 0x140119f30, with scale and turn.
    void draw(int alpha = 255) const;
    // Without them. Kanon.exe 0x140114220, 0x140113cd0.
    void drawPlain(int alpha = 255) const;
    // What of Kanon.exe 0x1401138d0 a render has: how it samples.
    void prepare() const;
    // For the wipes, prepared (every wipe does it, most of them in their strips: 0x140119780).
    EffectPicture view() const;
    // The same as it was prepared last, for what reads +0xec8 as it is.
    EffectPicture viewAsIs() const;
    // ---- when the device may lose its pictures (TextureStore::keepRenders())
    void keepPixels();   // reads them back, if there are any
    void dropPixels() { Bytes().swap(kept_); }
    void bringBack();    // makes the lost target again with them

private:
    void rest();
    bool there() const;
    DrawParams prepared(int alpha) const;
    float drawnAt(bool across) const;

    Services& services_;
    RenderTarget target_;
    bool made_ = false, filled_ = false;
    uint64_t losses_ = 0;  // TextureStore::losses() when the target was made
    std::weak_ptr<const bool> store_;
    uint64_t stamp_ = 0;
    Bytes kept_;
    float scale_ = 1.0f, scaleX_ = 0.0f, scaleY_ = 0.0f;
    float turn_ = 0.0f, turnX_ = 0.0f;
};

}  // namespace nyan::luca

#pragma once

// The draw list: Himorogi's draw calls of one frame, in the order the game made them, for a renderer
// to replay (private notes innocentgrey-trace/draw-himorogi.md, draw-layer.md, draw-scene.md).
//
// Every draw in Flowers goes through D3D9Layer's quad (D3D9Layer.dll FUN_100017d0, the same file in all
// four games): a textured quad straight into the back buffer, the layer's texture times
// ARGB(alpha, 255, 255, 255), blended SRCALPHA / INVSRCALPHA, sampled LINEAR with CLAMP (Himorogi
// BeginDraw 0x10004b40), with no clipping. At the window's own size (1280 x 720) the frame matrix moves
// every vertex by -0.5, so a quad of the source's size is an exact copy. A layer's texture is the
// smallest power of two at or above its size on each axis; texture coordinates are source pixels divided
// by that size, so the padding (zero) is sampled past a picture's right and bottom edges. Each frame
// starts cleared to opaque black (0x10004c19).

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace nyan::ig {

// A text layer's pixels (D3D9Font's A8R8G8B8 texture, straight alpha, rows top-down): the core
// rasterises it (font.hpp); `version` changes whenever the pixels do, so a renderer re-uploads only then.
struct TextBitmap {
    int textureWidth = 0, textureHeight = 0;  // powers of two
    std::vector<uint32_t> argb;                // textureWidth * textureHeight, 0xAARRGGBB
    uint64_t version = 0;
    // One number per row, for whoever keeps an earlier bitmap: where the same row of two bitmaps this wide has one
    // number, it holds the same texels, so only the others need be copied or uploaded. (Different numbers tell nothing,
    // nor does one number at two different rows.)
    std::vector<uint64_t> rows;
};

// Pixels the core holds rather than a file: a save file's thumbnail as GDI+ decodes it (LoadImageLayerFromStream,
// Himorogi 0x10005f30), a thumbnail drawn from a capture (Game::thumbnail). Straight-alpha 0xAARRGGBB, rows
// top-down, width * height of them (no padding: the renderer pads to its powers of two with zero, as for a picture).
struct PixelImage {
    int width = 0, height = 0;
    std::vector<uint32_t> argb;
};

// What a layer shows, as a renderer needs it to make (and keep) its texture.
struct LayerSource {
    enum class Kind : uint8_t {
        None,      // a layer with nothing loaded: the DLL draws an untouched texture (taken as transparent)
        Image,     // a picture file (LoadImageLayer): decoded as D3DX does (image.hpp), at the top-left
        Fill,      // FillRectLayer: the whole power-of-two texture one ARGB colour
        Text,      // a D3D9Font layer: `text`
        Movie,     // a Movie.dll layer: the current picture of movie `movie` (X8R8G8B8: opaque)
        Snapshot,  // Himorogi's transition snapshot (the back buffer captured after a frame)
        Capture,   // GetFrameImage's copy of a finished frame (save thumbnails), by id `capture`
        Pixels,    // a picture the core holds in memory (`pixels`), at the top-left like Image
    };
    Kind kind = Kind::None;
    std::string path;      // Image: the path as Script.dll opens it ("bgimage/<name>")
    uint32_t fill = 0;     // Fill: 0xAARRGGBB
    std::shared_ptr<const TextBitmap> text;  // Text
    int movie = 0;         // Movie
    int capture = 0;       // Capture
    std::shared_ptr<const PixelImage> pixels;  // Pixels (a renderer may keep its texture while this pointer lives)
    int width = 0, height = 0;  // the layer's size (CreateLayer's, or the picture's): sets the texture size
};

// The place and alpha of a draw as numbers with fractions, for smooth motion's pictures between two frames.
struct Pose {
    float dx = 0, dy = 0, dw = 0, dh = 0, sx = 0, sy = 0, sw = 0, sh = 0, alpha = 0;
    bool operator==(const Pose&) const = default;
};

// What smooth motion (smooth.hpp) needs to know of a draw that moves: Nyanroid's own note beside the call, which the
// frame itself never reads. A draw without one can only have its alpha mixed, with a draw of the same picture at the
// same place.
struct Track {
    uint64_t key = 0;      // the thing that moves, and the run of its motion: two frames' draws with one key are one
                           // motion at two times (0: no note)
    uint64_t from = 0;     // a motion's first frame: the key the thing had while it stood where the motion starts
    uint64_t onto = 0;     // a motion's last frame, when it goes round again from where it ends: the next run's key
    bool guarded = false;  // the key names the thing only: a step too large for motion (smooth.cpp) is a jump
    std::optional<Pose> pose;  // where the motion is before the game rounds it to whole pixels
};

// One DrawLayer* call (Himorogi DrawLayer 0x10005b00, DrawLayerXY, DrawLayerXYWH, DrawLayerXYWHAlpha):
// destination and source rectangles in frame pixels and texture pixels, and the alpha the layer draws
// with (its stored byte: the *Alpha exports set it, the others reuse it).
struct DrawOp {
    LayerSource source;
    int32_t dx = 0, dy = 0, dw = 0, dh = 0;
    int32_t sx = 0, sy = 0, sw = 0, sh = 0;
    uint8_t alpha = 0xff;
    Track track;  // smooth motion's note; nothing the frame shows
};

// One frame as the PC builds it in the back buffer.
struct Frame {
    std::vector<DrawOp> ops;  // UpdateFrame's draws, in order
    // Himorogi's transition after UpdateFrame (FUN_10009570 1000969c..10009730; type 0, the only one any
    // Script.dll selects, Himorogi 0x1000eae0): the snapshot drawn over the whole frame at this alpha,
    // clamp(256 - progress, 0, 255) with progress = ((now - start) << 8) / duration.
    bool transition = false;
    uint8_t transitionAlpha = 0;
    float transitionFine = 0;  // smooth motion's note, as Track is: 256 - progress before its rounding and clamp
    // The frame end captures the finished back buffer as the next snapshot (a transition begun this
    // frame: 10009900..1000994f), and drops the old one when a transition is done (1000974c..).
    bool captureSnapshot = false;
    bool dropSnapshot = false;
    // GetFrameImage (Himorogi 0x1000a040): this finished frame is kept as capture `captureId`.
    bool captureFrame = false;
    int captureId = 0;
};

}  // namespace nyan::ig

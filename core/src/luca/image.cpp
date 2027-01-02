#include "nyan/luca/image.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstddef>
#include <string>
#include <utility>

#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/task.hpp"

// Compile with -ffp-contract=off, as image_motion.cpp.

namespace nyan::luca {
namespace {

// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int, on every processor.
int cut(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
float whole(float v) { return static_cast<float>(cut(v)); }

// 16-bit floats (Kanon.exe in 0x140124bd0, 0x1401394a0), as in the saves.
uint16_t toHalf(float value) { return SaveWriter::toHalf(value); }
float fromHalf(uint16_t half) { return SaveReader::fromHalf(half); }

// Sines as in image_motion.cpp.
float sine(float x) { return static_cast<float>(std::sin(static_cast<double>(x))); }
float cosine(float x) { return static_cast<float>(std::cos(static_cast<double>(x))); }

}  // namespace

// ---- making and clearing --------------------------------------------------------------------------------------------

namespace {

// The pause before each new start stays (exe).
void clearMoves(std::array<Move, 4>& moves) {
    for (Move& m : moves) {
        const int8_t againDelay = m.againDelay;
        m = {};
        m.againDelay = againDelay;
    }
}

}  // namespace

// Kanon.exe 0x1401075c0 on 0x14010f020, CARTAGRA.exe 0x140160aa0, LUNARiA.exe 0x140101e90, AIR.exe 0x1401061b0.
Image::Image(Services& services) : ImageLayer(services) {
    reset();
    clearAsked();
    putAlphaOf(alpha, 255);
    putAlphaOf(alpha2, 255);
    alpha.stepsWhenRead = false;  // only its frame steps it, from the start
    nudge.put(0.0f, 0.0f);
    raster.start = spinStart = services.motion.time;
    list.until = services.motion.now;
}

// Kanon.exe 0x140107690.
Image::~Image() {
    addColor.fill(0);  // else letGo() would make a table for the picture without its curve; the store may be gone by now
    letGo(false);
}

// A value at once; CARTAGRA.exe also forgets a fall that waits.
void Image::putAlphaOf(Fader<int>& fader, int value) const {
    fader.put(value);
    if (services().motionRules.newFadesDropKeep) fader.forgetFall();
}

// Kanon.exe 0x1400244c0, CARTAGRA.exe 0x14002ef30, LUNARiA.exe 0x1400264f0, AIR.exe 0x140024cb0.
bool Image::gliding() const {
    if (stateNow() == -1 || !visible) return false;
    const bool bits = services().motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    for (const Move& m : move) {
        if ((bits ? (m.kind & 0x80) == 0 : m.kind < 20) && m.running()) return true;
    }
    return false;
}

// Kanon.exe 0x14010fac0, CARTAGRA.exe 0x140169bc0, LUNARiA.exe 0x14010a9e0, AIR.exe 0x14010e800.
void Image::reset() {
    updatedAt = -1.0;
    picture = 0;
    layerIndex = homeLayer;
    extra = extra2 = 0;
    for (Place& p : place) p.put(0.0f, 0.0f);
    depthStep = 0;
    width = height = 0.0f;
    order = 0;
    flip = 0;
    color.fill(0xffffffff);
    hide();
    cameraX = cameraY = 0.0f;
    leadsQuake = false;
    centreX.fill(0.0f);
    centreY.fill(0.0f);
    loadedNow = false;
    paused = true;
    scaleOff = shakesOff = noLayerClip = 0;
    parent = linked = quakeOwner = nullptr;
    resetScale(scale);
    resetScale(scale2);
    shakeList.stop();
    for (Turn& t : turn) resetTurn(t);
    for (Shake& s : shake) s.reset();
    speed = 0;
    flag1288 = 1;
    clearMoves(move);
    spinFrames = 0;
    raster.on = false;
    raster.period = raster.waveLength = 0;
    raster.amplitude.put(0.0f);
    languages = 0;
    onlyLanguage = -1;
    shown = true;
    sepia = 0;
    saturation = saturation2 = contrast = 0x80;
    negative = layerNegative = false;
    toneLevel.fill(0x3c00);
    dropToneTable();
    maskIndex = -1;
    maskKind = 0;
    clipFromLayer = false;
    for (auto& p : languagePlace) p.fill(0.0f);
    curve = 0;
    params = DrawParams{};
    params.depthMode = -1;
    params.texture = texture ? texture->texture() : nullptr;
    params.linear = smooth != 0;
    wave.state = 0;
    flag88 = 0;
    asked.updating = false;
    if (pages.count != 0 && std::bit_cast<uint32_t>(asked.pageFrames) == 0) pages.second.close();
    pages.count = 0;
    pages.frames = 0.0f;
    cornersMoved = false;
    merged = nullptr;
    maskMerge = MergedPicture{};
    updated = false;
}

// Kanon.exe 0x14010fa60, CARTAGRA.exe 0x140169b60, LUNARiA.exe 0x14010a980, AIR.exe 0x14010e7a0.
void Image::clear() {
    if (stateNow() != -1 && inScene.kind == 1 && inScene.layer >= 0 && inScene.number >= 0 && services().tasks) {
        services().tasks->layersSwapped(inScene.layer, inScene.number, services().motion.replaying());
    }
    drop();
    reset();
    endCustom();
}

// Kanon.exe 0x140110610, CARTAGRA.exe 0x14016a820, LUNARiA.exe 0x14010b520, AIR.exe 0x14010f330.
void Image::init() {
    clear();
    if (asked.picture != 0) return;
    clearAsked();
    resetScale(scale);
    resetScale(scale2);
    shakeList.stop();
    alpha.reset();
    putAlphaOf(alpha, 255);
}

// What only counts together with something else that is asked for stays (exe): the size of a shake, the ways of an arc and so on.
// Kanon.exe 0x1401102d0, CARTAGRA.exe 0x14016a480, LUNARiA.exe 0x14010b1d0, AIR.exe 0x14010eff0.
void Image::clearAsked() {
    Asked& a = asked;
    const Asked none;
    a.picture = none.picture;
    a.init = none.init;
    a.layer = none.layer;
    a.flip = noFlip();
    a.x = none.x;
    a.y = none.y;
    a.order = none.order;
    a.nudgeX = none.nudgeX;
    a.nudgeY = none.nudgeY;
    a.alphaNow = none.alphaNow;
    a.alpha = none.alpha;
    a.alphaWaiting = none.alphaWaiting;
    a.alphaFrames = none.alphaFrames;
    a.alphaWays = none.alphaWays;
    a.alphaKeep = none.alphaKeep;
    a.dropAfterFade = none.dropAfterFade;
    a.update = none.update;
    a.zoom = none.zoom;
    a.turn = none.turn;
    a.turnFrames = none.turnFrames;
    a.toneAsked = none.toneAsked;
    a.mode = none.mode;
    a.delay = none.delay;
    a.stop = none.stop;
    for (ShakeRequest& s : a.shake) s.frames = -1;
    for (EndlessRequest& e : a.endless) e.kind = -1;
    for (Arc& arcAsked : a.arc) arcAsked.frames = -1;
    a.wave.on = none.wave.on;
    a.raster = none.raster;
    a.path = none.path;
    a.shakeList = none.shakeList;
    a.shakeListAgain = none.shakeListAgain;
    a.shakeListMotor = none.shakeListMotor;
    a.quake.type = none.quake.type;
    a.spinFrames = none.spinFrames;
    a.maskIndex = none.maskIndex;
    a.shown = none.shown;
    a.sepia = none.sepia;
    a.linked = none.linked;
    a.addKind = none.addKind;
    a.addColor = none.addColor;
    a.source = none.source;
    a.saturation = none.saturation;
    a.contrast = none.contrast;
    a.flag1288 = none.flag1288;
    a.level = none.level;
    a.negative = none.negative;
    a.curve = none.curve;
    a.clip = none.clip;
    a.pageFrames = none.pageFrames;
    for (MoveRequest& m : askedMove) {
        m.kind = noMove();
        m.frames = -1.0f;
    }
    askedLoop.kind = noMove();
    askedLoop.frames = -1;
    forgetAskedCustom();
    // The exe lets go of the second page here even when both are shown.
    pages.second.close();
}

// Kanon.exe 0x140119870, CARTAGRA.exe 0x140174340, LUNARiA.exe 0x140114b30, AIR.exe 0x140118a80.
void Image::hide() {
    putAlphaOf(alpha, 255);
    steps = 0;
    appearing = 0;
    wait = delay = 0.0f;
    visible = leaving = false;
    drawnAt = 0.0;
    layerAlpha = 0;
    arc.fill(Arc{});
    cells.x = cells.y = 0.0f;
    cells.ms = cells.first = cells.last = cells.width = cells.height = 0;
    cells.changed = 0.0;
    cells.atEnd = 0;
    leavesAtEnd = false;
    scaleX = scaleY = 1.0f;
    scaleMode = 0;
    scaleCentreX = scaleCentreY = 0.0f;
    offsetX = offsetY = 0;
    list.parts = nullptr;
    list.sized = false;
    list.next = list.again = nullptr;
    list.firstPart = list.hideAtEnd = 0;
    list.alpha = 255;
    params.mode = kModeNormal;
    smooth = 1;
    params.linear = true;
    shakeList.stop();
    path.reset();
    wave.alpha = 0;
    wave.runsWhileHeld = false;
}

// Kanon.exe 0x140119a30, CARTAGRA.exe 0x140174520, LUNARiA.exe 0x140114cf0, AIR.exe 0x140118c40.
void Image::show(int inFrames, int kind) {
    drawnAt = 0.0;
    if (inFrames == 0) alpha.look(services().motion, services().motionRules);
    if (inFrames != 0 || !alpha.busy()) alpha.rise(inFrames, services().motionRules);
    appearing = static_cast<uint16_t>(kind);
    steps = 0;
    visible = true;
    leaving = false;
    if (inFrames == 0) layerAlpha = -1;
}

void Image::showEarly(int inFrames, int kind, int strips) {
    drawnAt = 0.0;
    alpha.glide(255, 0, 0);
    alpha.rise(inFrames);
    appearing = static_cast<uint16_t>(kind);
    steps = static_cast<int16_t>(strips);
    visible = true;
    leaving = false;
    if (inFrames == 0) layerAlpha = -1;
}

// Kanon.exe 0x140119af0, CARTAGRA.exe 0x1401745e0, LUNARiA.exe 0x140114da0, AIR.exe 0x140118cf0.
void Image::fadeOut(int inFrames, int kind) {
    if (!visible) return;
    if (inFrames == 0) {
        if (leavesAtEnd) {
            drop();
        } else {
            hide();
        }
        return;
    }
    if (stateNow() != -1) alpha.look(services().motion, services().motionRules);
    if (stateNow() != -1 && alpha.keep == 0 && alpha.state == Fader<int>::Falling) return;  // it does already
    alpha.fall(inFrames, services().motionRules);
    leaving = true;
    alpha.keep = 0;
    appearing = static_cast<uint16_t>(kind);
}

// ---- its picture ----------------------------------------------------------------------------------------------------

void Image::unlink() { drop(); }

// Kanon.exe 0x140109410, CARTAGRA.exe 0x140162c50, LUNARiA.exe 0x140103ca0, AIR.exe 0x140107fe0.
void Image::drop() {
    asked.update = false;
    letGo(false);
    width = height = 0.0f;
    order = 0;
    depthStep = 0;
    hide();
    layerIndex = -1;
    params.clipKind = 0;
    params.clip.fill(0);
    params.clipTriangles.clear();
    alpha.reset();
    putAlphaOf(alpha, 255);
    alpha2.reset();
    putAlphaOf(alpha2, 255);
}

// The exes also have a table of drawers of their own for single picture ids (Kanon.exe 0x1405b3c30), which nothing fills.
// Kanon.exe 0x140109500, CARTAGRA.exe 0x140162d70, LUNARiA.exe 0x140103d90, AIR.exe 0x1401080d0.
void Image::letGo(bool keepLook) {
    // LITBUS_WIN32.exe 0x44ec10 leaves the raster, the mask, the list that moves it and the turns to the next picture, and of its places
    // only the first goes back to 0 (it means all of them, but writes the first again and again); the path ends.
    const bool early = world_.rules.early;
    if (state >= 0) {
        for (TextureRef& t : textures) t.close();
        if (own) ofRender_ = nullptr, own.reset();
        cells.x = cells.y = 0.0f;
        cells.ms = cells.first = cells.last = cells.width = cells.height = 0;
        cells.changed = 0.0;
        languages = 0;
        onlyLanguage = -1;
        shown = true;
        frames.count = 0;
        extra = extra2 = 0;
        if (!keepLook) {
            // Five switches of the exe ([0x141642768] and on) say what of this a new picture keeps; all are on in every exe.
            if (!early) flip = 0;
            sepia = 0;
            saturation = saturation2 = contrast = 0x80;
            negative = layerNegative = false;
            toneLevel.fill(0x3c00);
            for (Shake& s : shake) s.reset();
            for (Arc& a : arc) {
                a.frames = 0;
                a.forEver = false;
            }
            endCustom();
            clearMoves(move);
            if (wave.state != 0) {
                wave.state = 0;
                putAlphaOf(alpha, 0);  // where the wave's fader was going to, which is always 0 (exe)
            }
            params.color2 = 0;
            if (!early) {
                maskIndex = -1;
                maskKind = 0;
                maskIsTask = false;
                smooth = 1;
                list.parts = nullptr;
                list.sized = false;
                list.next = list.again = nullptr;
                raster.on = false;
                raster.amplitude.put(0.0f);
                raster.period = raster.waveLength = 0;
            }
        }
        cameraX = cameraY = 0.0f;
        leadsQuake = false;
        if (early) path.reset();
        if (early || !asked.update) resetScale(scale2);
        pages.count = 0;
        pages.frames = 0.0f;
        parked_.fill({});
        if (!early || !asked.update) wave = PictureWave{.time = wave.time};
        parent = linked = quakeOwner = nullptr;
        setCurve(0);
        merged = nullptr;
        maskMerge = MergedPicture{};
    }
    if (!asked.update) {
        for (Place& p : place) {
            p.put(0.0f, 0.0f);
            if (early) break;
        }
        if (!early)
            for (Turn& t : turn) resetTurn(t);
    }
    updatedAt = -1.0;
    texture = nullptr;
    extras = nullptr;
    state = -1;
    if (!fromList) removeFromList();
    if (!keepLook) dropToneTable();
    addColor.fill(0);
    picture = 0;
    dropAfterFade = false;
    distance = 0.0f;
}

// ---- taking a picture -----------------------------------------------------------------------------------------------

bool Image::isOwn(int id) const { return world_.ownPictures && world_.ownPictures->has(id); }

bool Image::isSolid(int id) const { return services().canvas && services().canvas->solid(id); }

// A file that is not there is never ready (exe).
// Kanon.exe 0x14010c8b0, CARTAGRA.exe 0x140166630, LUNARiA.exe 0x140107560, AIR.exe 0x14010b5a0.
bool Image::filesReady(Services& services, int id) {
    if (const OwnPictures* made = services.images ? services.images->ownPictures : nullptr; made && made->has(id)) {  // LITBUS_WIN32.exe 0x44fc70
        return std::ranges::all_of(made->files(id), [&services](int file) { return !services.loader || services.loader->loaded(FileKind::Images, file); });
    }
    if (!services.files || !services.files->has(FileKind::Images, id)) return false;
    for (const int file : services.files->pictureFiles(id)) {
        if (!services.files->has(FileKind::Images, file)) return false;
        if (services.loader && !services.loader->loaded(FileKind::Images, file)) return false;
    }
    return true;
}

// Kanon.exe 0x14010ca30, CARTAGRA.exe 0x1401667b0, LUNARiA.exe 0x1401076e0, AIR.exe 0x14010b720.
void Image::askForFiles(Services& services, int id) {
    if (!services.files || !services.loader) return;
    if (const OwnPictures* made = services.images ? services.images->ownPictures : nullptr; made && made->has(id)) {
        for (const int file : made->files(id)) services.loader->request(FileKind::Images, file);
        return;
    }
    for (const int file : services.files->pictureFiles(id)) services.loader->request(FileKind::Images, file);
}

void Image::takeLayer() {
    if (asked.layer >= 0 && layers && asked.layer < layerCount) layerIndex = asked.layer;
}

void Image::takeAnchor(const PicturePlace& at) {
    centreX.fill(static_cast<float>(at.anchorX));
    centreY.fill(static_cast<float>(at.anchorY));
}

void Image::takeWholeSource() {
    width = static_cast<float>(ownWidth);
    height = static_cast<float>(ownHeight);
    setSourceOnScreen(0.0f, 0.0f, width, height);
}

// The same picture again: its files are only counted as used, or opened after pause().
void Image::reopen() {
    TextureStore* store = services().textures;
    if (!store || own) return;
    if (extra == 0) {
        store->open(textures[0], picture);
    } else if (extra2 == 0) {
        store->open(textures[0], extra);
        store->open(textures[1], picture);
        for (int i = 1; i < languages; ++i) {
            if (i + 1 < static_cast<int>(textures.size())) store->open(textures[i + 1], picture + i);
        }
    } else {
        store->open(textures[0], extra2);
        store->open(textures[1], extra);
        store->open(textures[2], picture);
    }
}

// The exes could also draw a picture by a function of its own (0x1405b3c30, LUNARiA.exe 0x1405b9270): only LITBUS_WIN32.exe ever
// fills the table (own_pictures.hpp).
// Kanon.exe 0x140107b40, CARTAGRA.exe 0x140161060, LUNARiA.exe 0x140102420, AIR.exe 0x140106740.
bool Image::load(bool now) {
    if (asked.picture == 0) return takePicture(now);
    const int id = asked.picture;
    if (services().files) {
        if (const PictureRow row = services().files->pictureRow(id); row.count != 0) {
            return openFrames(id, row.count, row.framesEach, row.loop);
        }
    }
    if (picture == id && stateNow() != -1) {
        reopen();
        flip = static_cast<uint8_t>(std::max<int>(asked.flip, 0));
        if (asked.update) {
            asked.updating = true;
            asked.update = false;
        }
    } else {
        letGo(asked.update);
        if (!isSolid(id)) {
            if (!isOwn(id) && (!services().files || !services().files->has(FileKind::Images, id))) return false;
            flip = static_cast<uint8_t>(std::max<int>(asked.flip, 0));
        }
        picture = id;
    }
    asked.picture = 0;
    asked.flip = noFlip();
    takeLayer();
    return takePicture(now);
}

// Kanon.exe 0x140107800, CARTAGRA.exe 0x140160d10, LUNARiA.exe 0x1401020e0, AIR.exe 0x140106400.
bool Image::open(int id, bool now) {
    if (locked) return true;
    if (isSolid(id)) {
        letGo(false);
        picture = id;
        return load(now);
    }
    if (picture == id && stateNow() != -1) {
        reopen();
        return true;
    }
    letGo(false);
    asked.picture = id;
    if (load(now)) return true;
    if (picture != 0) askForFiles(services(), picture);
    return false;
}

// Kanon.exe 0x140107fa0, CARTAGRA.exe 0x1401614e0, LUNARiA.exe 0x140102880, AIR.exe 0x140106ba0.
bool Image::openFrames(int id, int count, float framesEach, bool loop) {
    TextureStore* store = services().textures;
    if (picture == id && stateNow() != -1 && frames.count != 0 && frames.loop != 0) {
        if (!store || !store->open(textures[0], picture, frames.count)) return false;
        const int versions = static_cast<int>(services().files->value(FileKind::Images, image_value::kLanguages, picture));
        languages = static_cast<int8_t>(std::max(versions, 0));
        if (versions < 0) onlyLanguage = static_cast<int8_t>(~versions);
        for (int i = 1; i < languages; ++i) {
            if (i < static_cast<int>(textures.size()) && !store->open(textures[i], picture + frames.count * i, frames.count)) return false;
        }
        apply();
        return true;
    }
    if (id != 0) {
        letGo(asked.update);
        if (!isSolid(id)) {
            if (!services().files || !services().files->has(FileKind::Images, id)) return false;
            flip = static_cast<uint8_t>(std::max<int>(asked.flip, 0));
        }
        picture = id;
        asked.picture = 0;
        asked.flip = noFlip();
        takeLayer();
    }
    if (frames.loop == 0 || static_cast<uint16_t>(frames.count) != count) {
        frames.count = static_cast<int16_t>(count);
        frames.now = 0;
        // One that runs once is at its end when a state is being put back.
        if ((services().motion.restoring || services().motion.rushing) && frames.loop == 0) frames.now = static_cast<int16_t>(count - 1);
    }
    frames.elapsed = 0.0f;
    frames.stopped = false;
    frames.frames = static_cast<int16_t>(static_cast<int>(framesEach));
    frames.loop = loop;
    return takePicture(false);
}

// False: files are missing (or, with `now`, there is no such file).
bool Image::openTextures(bool now) {
    TextureStore* store = services().textures;
    const GameFiles* files = services().files;
    if (!store || !files) return false;
    const auto take = [&](TextureRef& ref, int id, int count = 1) { return now ? store->openNow(ref, id, count) : store->open(ref, id, count); };
    if (extra == 0) {
        // With `now` a missing file is no reason to stop here (exe); there is nothing to draw then.
        if (!take(textures[0], picture, frames.count) && !now) return false;
    } else if (!take(textures[mainTexture()], picture)) {
        return false;
    } else if (!take(textures[0], extra2 != 0 ? extra2 : extra)) {
        textures[mainTexture()].close();
        return false;
    } else if (extra2 != 0) {
        if (take(textures[1], extra)) return true;
        textures[0].close();
        textures[2].close();
        return false;
    }
    if (now) return true;
    const int versions = static_cast<int>(files->value(FileKind::Images, image_value::kLanguages, picture));
    languages = 0;
    if (versions < 0) onlyLanguage = static_cast<int8_t>(~versions);
    else languages = static_cast<int8_t>(versions);
    const int first = extra == 0 ? 0 : 1, most = static_cast<int>(textures.size());
    if (languages > most) languages = static_cast<int8_t>(most);
    for (int i = 1; i < languages && first + i < most; ++i) store->open(textures[first + i], picture + i);
    return true;
}

void Image::openMade(int madeWidth, int madeHeight, const uint8_t* pixels, const uint8_t* palette) {
    TextureStore* store = services().textures;
    if (!store) return;
    store->create(textures[0], madeWidth, madeHeight, kFormatIndexed, pixels, palette);
    texture = extras = textures.data();
    picture = -1;
    extra = extra2 = 0;
    state = 5;
    ownWidth = static_cast<int16_t>(madeWidth);
    ownHeight = static_cast<int16_t>(madeHeight);
    takeWholeSource();
    color.fill(0xffffffff);
    params.color2 = 0;
    resetScale(scale);
    resetScale(scale2);
    loadedNow = false;
    apply();
}

// Number frames.now of a row of pictures, and the size and the anchor of it.
void Image::showFrame() {
    TextureStore* store = services().textures;
    for (int i = 1; i < languages && i < static_cast<int>(textures.size()); ++i) store->show(textures[i], frames.now);
    const PicturePlace& at = texture->place();
    ownWidth = at.shownWidth;
    ownHeight = at.shownHeight;
    sourceWidth = width = static_cast<float>(ownWidth);
    sourceHeight = height = static_cast<float>(ownHeight);
    // The exe has given a part that lies in front the anchor of the picture itself.
    const bool isPart = extra != 0 && texture == textures.data() && texture->picture() == (extra2 != 0 ? extra2 : extra);
    takeAnchor((isPart ? textures[mainTexture()] : *texture).place());
}

// Kanon.exe 0x140108240, CARTAGRA.exe 0x140161780, LUNARiA.exe 0x140102af0, AIR.exe 0x140106e40.
bool Image::takePicture(bool now) {
    if (stateNow() != -1) {
        apply();
        return true;
    }
    centreX.fill(0.0f);
    centreY.fill(0.0f);
    const auto link = [this] {
        asked.init = false;
        if (!fromList && services().tasks) services().tasks->link(*this);
        return true;
    };
    if (isSolid(picture)) {
        const Canvas::Solid& solid = *services().canvas->solid(picture);  // its size: 0x1400c4290, 0x1400c42e0
        state = 5;
        ownWidth = static_cast<int16_t>(solid.width);
        ownHeight = static_cast<int16_t>(solid.height);
        takeWholeSource();
        color.fill(0xffffffff);
        params.color2 = 0;
        resetScale(scale);
        resetScale(scale2);
        loadedNow = false;
        if (drawWaits()) show();
        apply();
        return link();
    }

    if (isOwn(picture)) {  // LITBUS_WIN32.exe 0x44e600: as large as the screen
        own = world_.ownPictures->make(picture);
        if (!own) return false;
        ofRender_ = &own->render;
        state = 5;
        ownWidth = static_cast<int16_t>(services().width);
        ownHeight = static_cast<int16_t>(services().height);
        takeWholeSource();
        color.fill(0xffffffff);
        params.color2 = 0;
        if (!asked.update) resetScale(scale);
        loadedNow = false;
        if (drawWaits() && !asked.update) show();
        asked.updating = asked.update;
        apply();
        return link();
    }

    const GameFiles* files = services().files;
    extra = files ? static_cast<uint16_t>(files->value(FileKind::Images, image_value::kBase, picture)) : uint16_t{0};
    extra2 = extra != 0 ? static_cast<uint16_t>(files->value(FileKind::Images, image_value::kBase, extra)) : uint16_t{0};
    if (!openTextures(now)) return false;
    ownWidth = textures[0].place().shownWidth;
    ownHeight = textures[0].place().shownHeight;
    texture = extras = textures.data();
    if ((services().motion.restoring || services().motion.rushing) && frames.count != 0 && frames.now != 0 && frames.loop == 0) {
        services().textures->show(textures[0], frames.now);
        showFrame();
    }
    state = 5;
    takeWholeSource();
    asked.layer = -1;
    color.fill(0xffffffff);
    params.color2 = 0;
    if (negative) setNegative(true);
    if (!asked.update) resetScale(scale);
    loadedNow = false;
    const PicturePlace& main = textures[mainTexture()].place();
    if (main.hasAnchor) takeAnchor(main);
    if (drawWaits() && !asked.update) show();
    asked.updating = asked.update;
    if (textures[0].moving() || textures[1].moving()) {
        if (extra == 0) {
            sourceWidth = static_cast<float>(textures[0].place().canvasWidth);
            sourceHeight = static_cast<float>(textures[0].place().canvasHeight);
        }
        const int blend = textures[extra == 0 ? 0 : 1].movieBlend();
        if (blend != 0) asked.mode = static_cast<int8_t>(blend);
        takeAnchor(main);
    }
    apply();
    asked.update = false;
    return link();
}

// Kanon.exe 0x14010cbe0, CARTAGRA.exe 0x140166960, LUNARiA.exe 0x140107890, AIR.exe 0x14010b8d0.
void Image::pause() {
    if (locked || stateNow() == -1) return;
    for (size_t i = 0; i < textures.size(); ++i) {
        TextureRef& t = textures[i];
        parked_[i] = t ? Parked{t.picture(), t.count(), t.shown() - t.picture()} : Parked{};
        t.close();
    }
}

// Kanon.exe 0x14010ce20, CARTAGRA.exe 0x140166b90, LUNARiA.exe 0x140107ac0, AIR.exe 0x14010bb00.
void Image::resume() {
    if (locked || stateNow() == -1) return;
    bool any = false;
    for (size_t i = 0; i < textures.size(); ++i) {
        const Parked was = std::exchange(parked_[i], {});
        if (was.picture == 0 || !services().textures) continue;
        services().textures->open(textures[i], was.picture, was.count);
        if (was.count != 0) services().textures->show(textures[i], was.shown);
        any = true;
    }
    if (any && extra != 0) frames.elapsed = 0.0f;
}

// ---- copies ---------------------------------------------------------------------------------------------------------

// The exe leaves some of what can be asked for behind: what it takes along is named here.
void Image::copyAsked(const Image& other) {
    const Asked& from = other.asked;
    asked.picture = from.picture;
    asked.init = from.init;
    asked.layer = from.layer;
    asked.flip = from.flip;
    asked.x = from.x;
    asked.y = from.y;
    asked.alphaNow = from.alphaNow;
    asked.alpha = from.alpha;
    asked.alphaFrames = from.alphaFrames;
    asked.alphaKeep = from.alphaKeep;
    asked.dropAfterFade = from.dropAfterFade;
    asked.alphaEasing = from.alphaEasing;
    asked.update = from.update;
    const ZoomRequest zoom = asked.zoom;
    asked.zoom = from.zoom;
    asked.zoom.easing = zoom.easing;
    asked.zoom.centreMode = zoom.centreMode;
    askedMove = other.askedMove;
    asked.turn = from.turn;
    asked.turnFrames = from.turnFrames;
    asked.tone = from.tone;
    asked.shake = from.shake;
    asked.loopPause = from.loopPause;
    asked.delay = from.delay;
    asked.toneAsked = from.toneAsked;
    asked.mode = from.mode;
    asked.stop = from.stop;
    asked.pageFrames = from.pageFrames;
    copyAskedMoves(other);
}

// Path, arcs, quake, shake list, raster and wave.
void Image::copyAskedMoves(const Image& other) {
    const Asked& from = other.asked;
    asked.pathLoop = from.pathLoop;
    asked.path = from.path;
    asked.arc = from.arc;
    asked.quake.type = from.quake.type;
    asked.shakeListAgain = from.shakeListAgain;
    asked.raster = from.raster;
    const bool runsWhileHeld = asked.wave.runsWhileHeld;
    asked.wave = from.wave;
    asked.wave.runsWhileHeld = runsWhileHeld;
}

// Kanon.exe 0x140109ea0, CARTAGRA.exe 0x140163740, LUNARiA.exe 0x1401047e0, AIR.exe 0x140108950.
void Image::copyFrom(const Image& other, bool movesOnly) {
    const Asked& from = other.asked;
    const auto takeScaleDrawn = [&] {
        scaleX = other.scaleX;
        scaleY = other.scaleY;
        scaleMode = other.scaleMode;
        scaleCentreX = other.scaleCentreX;
        scaleCentreY = other.scaleCentreY;
    };
    if (!movesOnly) {
        copyAsked(other);
        takeScaleDrawn();
    } else {
        drop();
        clearAsked();
        asked.stop = from.stop;
        if (!from.init && (from.update || from.picture == 0)) {
            askedMove = other.askedMove;
            askedLoop = other.askedLoop;
            asked.alpha = from.alpha;
            asked.alphaFrames = from.alphaFrames;
            asked.alphaKeep = from.alphaKeep;
            asked.dropAfterFade = from.dropAfterFade;
            asked.alphaEasing = from.alphaEasing;
            asked.shake = from.shake;
            for (size_t i = 0; i < 2; ++i) {
                const int16_t wave = asked.endless[i].wave;
                asked.endless[i] = from.endless[i];
                asked.endless[i].wave = wave;
            }
            asked.loopPause = from.loopPause;
            asked.delay = from.delay;
            asked.turn = from.turn;
            asked.turnFrames = from.turnFrames;
            if (from.zoom.frames != 0) {
                const int16_t mode = asked.zoom.centreMode;
                asked.zoom = from.zoom;
                asked.zoom.centreMode = mode;
            }
            takeScaleDrawn();
            if (from.update) copyAskedMoves(other);
            endCustom();
            copyAskedCustom(other);
            askedCustom.flag6 = other.askedCustom.flag6;
            askedCustom2.flag6 = other.askedCustom2.flag6;
            custom.ended = other.custom.ended;
            custom.flag6 = other.custom.flag6;
            custom.flag7 = other.custom.flag7;
        }
    }
    if (other.stateNow() == -1) {
        clear();
        asked.init = false;
        return;
    }
    if (!fromList && services().tasks) services().tasks->link(*this);
    state = 5;
    texture = extras = textures.data();
    if (other.texture && other.extras) {
        const ptrdiff_t at = other.texture - other.textures.data();
        if (other.extras == other.textures.data() && at >= 1 && at < static_cast<ptrdiff_t>(textures.size())) texture += at;
    }
    picture = other.picture;
    own = other.own;
    ofRender_ = own ? &own->render : nullptr;
    extra = other.extra;
    extra2 = other.extra2;
    alpha = other.alpha;
    for (size_t i = 0; i < textures.size(); ++i) {
        if (services().textures) services().textures->copy(textures[i], other.textures[i]);
    }
    group = other.group;
    above = other.above;
    order = other.order;
    sourceX = other.sourceX;
    sourceY = other.sourceY;
    sourceWidth = other.sourceWidth;
    sourceHeight = other.sourceHeight;
    flip = other.flip;
    cameraX = other.cameraX;
    cameraY = other.cameraY;
    leadsQuake = other.leadsQuake;
    offsetX = other.offsetX;
    offsetY = other.offsetY;
    list.alpha = other.list.alpha;
    list.parts = other.list.parts;
    list.sized = other.list.sized;
    list.next = other.list.next;
    list.again = other.list.again;
    list.until = other.list.until;
    loadedNow = other.loadedNow;
    visible = other.visible;
    ownWidth = other.ownWidth;
    ownHeight = other.ownHeight;
    languages = other.languages;
    onlyLanguage = other.onlyLanguage;
    shown = other.shown;
    sepia = other.sepia;
    saturation = other.saturation;
    saturation2 = other.saturation2;
    contrast = other.contrast;
    smooth = other.smooth;
    params.linear = other.params.linear;
    params.mode = other.params.mode;
    params.tone = other.params.tone;
    curve = other.curve;
    params.saturation = other.params.saturation;
    params.contrast = other.params.contrast;
    scaleOff = other.scaleOff;
    shakesOff = other.shakesOff;
    noLayerClip = other.noLayerClip;
    copyMotion(other);
    asked.updating = from.update;
    const bool runsWhileHeld = asked.wave.runsWhileHeld;
    asked.wave = from.wave;
    asked.wave.runsWhileHeld = runsWhileHeld;
    frames = other.frames;
    if (frames.count != 0 && services().textures && services().textures->show(textures[0], frames.now)) showFrame();
    flag88 = other.flag88;
    maskIndex = other.maskIndex;
    maskKind = other.maskKind;
    maskIsTask = other.maskIsTask;
    endCustom();
    custom = other.custom;

    // The table of its own is made anew.
    addColors(0, 0, 0);
    if (other.addKind == 1) addColors(other.addColor[0], other.addColor[1], other.addColor[2]);
    if (other.addKind == 2) subtractColors(other.addColor[0], other.addColor[1], other.addColor[2]);
    if (other.negative) setNegative(true);
    if (!other.toneIsPlain()) setTone(other.toneLevelOf(0), other.toneLevelOf(1), other.toneLevelOf(2));
    distance = other.distance;
    params.color2 = other.params.color2;
}

// Kanon.exe 0x14010b5e0, CARTAGRA.exe 0x1401650c0, LUNARiA.exe 0x140105f10, AIR.exe 0x14010a080.
void Image::copyMotion(const Image& other) {
    layerIndex = layers && other.layers && layerCount == other.layerCount ? other.layerIndex : int16_t{-1};
    place = other.place;
    nudge = other.nudge;
    width = other.width;
    height = other.height;
    centreX = other.centreX;
    centreY = other.centreY;
    color = other.color;
    drawnAt = other.drawnAt;
    move = other.move;
    alpha = other.alpha;
    alpha2 = other.alpha2;
    params.clip = other.params.clip;
    for (size_t i = 0; i < arc.size(); ++i) {
        const int8_t stopAtStart = arc[i].stopAtStart;
        arc[i] = other.arc[i];
        arc[i].stopAtStart = stopAtStart;
    }
    wave = other.wave;
    pages.frames = other.pages.frames;
    pages.elapsed = other.pages.elapsed;
    pages.now = other.pages.now;
    pages.count = other.pages.count;
    raster = other.raster;
    shake = other.shake;
    turn = other.turn;
    scale = other.scale;
    shakeList = other.shakeList;
    spinFrames = other.spinFrames;
    spinStart = other.spinStart;
    path.reset();
    if (other.path.state != SplinePath::Off) path = other.path;
}

// Kanon.exe 0x14010c750, CARTAGRA.exe 0x1401664d0, LUNARiA.exe 0x140107400, AIR.exe 0x14010b440.
void Image::swapWith(Image& other) {
    if (locked) return;
    struct Stays {
        int16_t layerIndex, order;
        uint8_t group, above;
    };
    const auto keep = [](const Image& i) { return Stays{i.layerIndex, i.order, i.group, i.above}; };
    const auto put = [](Image& i, const Stays& s) { i.layerIndex = s.layerIndex, i.order = s.order, i.group = s.group, i.above = s.above; };
    const Stays mine = keep(*this), its = keep(other);
    if (!world_.swapping) world_.swapping = std::make_shared<Image>(services());
    Image& between = static_cast<Image&>(*world_.swapping);
    between.copyFrom(*this);
    copyFrom(other);
    other.copyFrom(between);
    put(*this, mine);
    put(other, its);
}

// ---- what is asked for ----------------------------------------------------------------------------------------------

// Kanon.exe 0x14010d0e0, CARTAGRA.exe 0x140166e70, LUNARiA.exe 0x140107d80, AIR.exe 0x14010bdc0.
bool Image::anythingAsked() const {
    const Asked& a = asked;
    for (size_t i = 0; i < 2; ++i) {
        if (a.endless[i].kind >= 0 || a.shake[i].frames >= 0 || a.arc[i].frames >= 0) return true;
    }
    for (size_t i = 0; i < askedMove.size(); ++i) {
        if (moveAsked(askedMove[i].kind) || a.x[i] != kUnset || a.y[i] != kUnset) return true;
    }
    for (const int angle : a.turn) {
        if (angle != kUnset) return true;
    }
    return moveAsked(askedLoop.kind) || a.nudgeX != kUnset || a.nudgeY != kUnset || (world_.rules.flipsAtOnce && a.flip >= 0) ||
           a.alphaNow >= 0 || a.alpha >= 0 || !(a.zoom.x < 0.0f && a.zoom.y < 0.0f) || a.toneAsked || a.mode >= 0 || a.delay > 0 ||
           a.wave.on >= 0 || a.path >= 0 || a.raster.on >= 0 || a.stop != 0 || a.pageFrames > 0.0f || a.shakeList != kUnset ||
           a.shakeListAgain != kUnset || a.maskIndex != kUnset || a.shown != 0xff || a.sepia != -1 || a.quake.type >= 0 ||
           a.linked != nullptr || a.spinFrames != 0x7fff || askedCustom.id >= 0 || askedCustom2.id >= 0 || a.addKind != 0 || a.source[2] >= 0.0f ||
           a.saturation != kUnset || a.contrast != kUnset || a.flag1288 >= 0 || a.level || a.negative >= 0 ||
           (a.clip[2] >= 0 && a.clip[3] >= 0) || a.curve != 0xff ||
           (a.layer >= 0 && !world_.rules.early);  // LITBUS_WIN32.exe 0x44fe70 doesn't look at it
}

void Image::takePlaces() {
    const MotionFrame& now = services().motion;
    const auto put = [](int& from, Fader<float>& to) {
        if (from != kUnset) to.put(static_cast<float>(std::exchange(from, kUnset)));
    };
    for (int i = 0; i < 4; ++i) {
        // While a state is being put back a move that runs is over first, at its start.
        if ((now.restoring || now.rushing) && (asked.x[i] != kUnset || asked.y[i] != kUnset)) undoMove(i);
        put(asked.x[i], place[i].x);
        put(asked.y[i], place[i].y);
    }
    if (asked.order != kUnset) order = static_cast<int16_t>(std::exchange(asked.order, kUnset));
    put(asked.nudgeX, nudge.x);
    put(asked.nudgeY, nudge.y);
}

void Image::takeAlpha() {
    Asked& a = asked;
    if (a.alphaNow >= 0) alpha.putAlpha(std::exchange(a.alphaNow, int16_t{-1}), services().motionRules);
    if (a.alpha < 0) return;
    alpha.look(services().motion, services().motionRules);
    if (alpha.busy() && a.alphaDelay != 0.0f) {
        a.alphaWaiting = a.alpha;  // update() asks again when it is time
    } else {
        if (a.alphaWays == 0) alpha.glide(a.alpha, a.alphaFrames, a.alphaEasing);
        else alpha.swing(a.alpha, a.alphaFrames, a.alphaWays);
        if (a.alphaDelay != 0.0f) (a.alphaKeep ? alpha.secondDelay : alpha.delay) = whole(a.alphaDelay);
        if (!a.alphaKeep && services().motion.skipping) alpha.finish();
        alpha.keep = a.alphaKeep;
        dropAfterFade = a.dropAfterFade;
        a.alphaFrames = 0;
        a.alphaWays = 0;
        a.alphaKeep = false;
        a.alphaDelay = 0.0f;
        a.alphaEasing = 0;
    }
    a.alpha = -1;
}

void Image::takeTurns() {
    for (size_t i = 0; i < turn.size(); ++i) {
        if (asked.turn[i] == kUnset) continue;
        turn[i].set(static_cast<float>(asked.turn[i]), 0.0f, 0.0f, services().motion.skipping ? 0 : asked.turnFrames[i]);
        asked.turn[i] = kUnset;
        asked.turnFrames[i] = 0;
    }
}

void Image::takeMoves() {
    const bool bits = services().motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    const auto again = [bits](int kind) { return bits ? (kind & 0x80) != 0 : kind == 20; };
    const auto cuttable = [bits](int kind) { return bits ? (kind & 0xe0) == 0 : kind / 10 == 0; };
    for (int i = 0; i < 4; ++i) {
        MoveRequest& m = askedMove[i];
        if (!moveAsked(m.kind)) continue;
        // Of every slot these two act on the first one's move (exe slips).
        if (again(m.kind)) {
            moveAgain(static_cast<int>(m.frames), m.x, m.y, asked.loopPause);
        } else {
            move[i].kind = m.kind;
            moveSlotTo(i, m.x, m.y, static_cast<int>(m.frames), static_cast<int>(m.delay));
            if (cuttable(m.kind) && services().motion.skipping) finishMove();
        }
        m.kind = noMove();
        m.frames = m.delay = -1.0f;
    }
    if (!moveAsked(askedLoop.kind)) return;
    if (again(askedLoop.kind)) {
        moveAgain(askedLoop.frames, askedLoop.x, askedLoop.y, askedLoop.pause);
    } else {
        move[0].kind = askedLoop.kind;
        moveSlotTo(0, askedLoop.x, askedLoop.y, askedLoop.frames, kUnset);
    }
    askedLoop.kind = noMove();
    askedLoop.frames = -1;
}

// What goes on for ever: shakes, moves, the wave, arcs, the second page, the path, the raster, the shake list.
void Image::takeEndless() {
    Asked& a = asked;
    const double time = services().motion.time;
    for (size_t i = 0; i < 2; ++i) {
        EndlessRequest& e = a.endless[i];
        if (e.kind == 7) shake[i].setEndless(e.frames, e.count, e.x, e.y, e.pause, e.motor, e.wave);
        if (e.kind == 1) moveAgain(e.frames, e.x, e.y, 0);
        e.kind = -1;
    }
    if (a.delay > 0) delay = static_cast<float>(std::exchange(a.delay, int16_t{0}));
    if (a.wave.on >= 0) {
        if (a.wave.frames == 0) {
            wave.state = 0;
        } else if (wave.state == 0 || wave.frames != a.wave.frames || wave.from != a.wave.from || wave.to != a.wave.to ||
                   wave.pause != a.wave.pause || wave.runsWhileHeld != a.wave.runsWhileHeld) {
            wave.state = a.wave.on;
            wave.frames = a.wave.frames;
            wave.from = a.wave.from;
            wave.to = a.wave.to;
            wave.pause = a.wave.pause;
            wave.runsWhileHeld = a.wave.runsWhileHeld;
        }
        a.wave.on = -1;
    }
    for (size_t i = 0; i < arc.size(); ++i) {
        if (a.arc[i].frames < 0) continue;
        arc[i] = a.arc[i];
        arc[i].elapsed = 0.0f;
        arc[i].stopAtStart = 0;
        a.arc[i].frames = -1;
    }
    if (a.pageFrames != 0.0f) {
        pages.frames = std::exchange(a.pageFrames, 0.0f);
        pages.elapsed = 0.0f;
        pages.now = 0;
        pages.count = 2;
        if (services().textures && extras) services().textures->copy(extras[2], pages.second);
        pages.second.close();
    }
    if (a.path >= 0) {
        setPath(a.path, a.pathLoop);
        a.path = -1;
        a.pathLoop = 0;
    }
    if (a.raster.on >= 0) {
        raster.on = a.raster.on != 0;
        raster.amplitude.put(a.raster.amplitude);
        raster.waveLength = a.raster.waveLength;
        raster.period = a.raster.period;
        raster.start = time;
        a.raster.on = -1;
    }
    if (a.shakeList >= 0) {
        shakeList.set(shakeKeys(a.shakeList), false, static_cast<float>(a.shakeListMotor));
        a.shakeList = kUnset;
        a.shakeListMotor = 0;
    }
    if (a.shakeListAgain >= 0) shakeList.set(shakeKeys(a.shakeListAgain), true);
    if (a.shakeListAgain == -1) shakeList.stop();
    a.shakeListAgain = kUnset;
}

void Image::takeSource() {
    const auto [u, v, w, h] = asked.source;
    if (w < 0.0f) return;
    if (w == 0.0f) {
        sourceX = sourceY = 0.0f;
        sourceWidth = width = static_cast<float>(ownWidth);
        sourceHeight = height = static_cast<float>(ownHeight);
    } else if (!world_.rules.sourceInParts) {
        sourceX = u;
        sourceY = v;
        sourceWidth = width = w;
        sourceHeight = height = h;
    } else {
        // Of the whole texture, or of a plain colour's size now.
        float across = width, down = height;
        if (stateNow() > 4 && !isSolid(static_cast<uint16_t>(frames.count) + picture) && texture) {
            chooseLanguage();
            across = static_cast<float>(texture->width());
            down = static_cast<float>(texture->height());
        }
        sourceX = across * u;
        sourceY = down * v;
        sourceWidth = width = across * w;
        sourceHeight = height = down * h;
    }
    asked.source = {0.0f, 0.0f, -1.0f, -1.0f};
}

// Kanon.exe 0x14010d430, CARTAGRA.exe 0x1401671f0, LUNARiA.exe 0x1401080e0, AIR.exe 0x14010c120.
void Image::apply() {
    if (locked) return;
    if (world_.rules.early) return applyEarly();
    Asked& a = asked;
    const MotionFrame& frame = services().motion;
    if (a.stop != 0) {
        if (a.stop == 1) letShakesDie();
        else stopShakes();
        raster.on = false;
        raster.amplitude.put(0.0f);
        raster.period = raster.waveLength = 0;
        raster.start = frame.time;
        stopEndless();
        for (int i = 0; i < 2; ++i) setArc(0, 0, 0, 0.0f, 0.0f, i, 0);
        a.stop = 0;
    }
    takePlaces();
    takeAlpha();
    if (world_.rules.flipsAtOnce && a.flip >= 0) flip = static_cast<uint8_t>(std::exchange(a.flip, int8_t{-1}));
    if (a.toneAsked) {
        setTone(fromHalf(a.tone[0]), fromHalf(a.tone[1]), fromHalf(a.tone[2]));
        a.toneAsked = false;
    }
    if (a.mode >= 0) {
        switch (a.mode) {
        case 1: params.mode = kModeAdd; break;
        case 2: params.mode = kModeScreen; break;
        case 3: params.mode = kModeSubtract; break;
        case 4: params.mode = kModeMultiply; break;
        default: params.mode = kModeNormal; break;
        }
        a.mode = -1;
    }
    takeTurns();
    if (a.zoom.x >= 0.0f && a.zoom.y >= 0.0f) {
        takeScale(a.zoom);
        a.zoom.centreMode = 0;  // not "as it is", as of a layer (exe); every request for a zoom says its own
    }
    for (size_t i = 0; i < 2; ++i) takeShake(a.shake[i], shake[i]);
    takeMoves();
    takeEndless();

    if (a.maskIndex != kUnset) {
        maskIndex = static_cast<int16_t>(a.maskIndex);
        maskKind = a.maskKind;
        if (inScene.layer >= 0 && inScene.number >= 0 && world_.maskTask && world_.maskTask(maskIndex)) maskIsTask = true;
        a.maskIndex = kUnset;
        a.maskKind = 0;
    }
    if (a.shown != 0xff) {
        if (stateNow() != -1) shown = a.shown != 0;
        a.shown = 0xff;
    }
    if (a.sepia != -1) sepia = static_cast<uint8_t>(std::exchange(a.sepia, int16_t{-1}));
    if (a.quake.type >= 0) {
        shake[static_cast<size_t>(a.quake.slot & 1)].setQuake(services().motionRules, a.quake.type, a.quake.frames, a.quake.size, a.quake.direction, a.quake.runs, a.quake.fadeRuns, 0.0f);
        a.quake.type = -1;
    }
    if (a.linked) {
        linked = std::exchange(a.linked, nullptr);
        linkedSlot = a.linkedSlot;
        linkedShakes = a.linkedShakes;
    }
    if (a.spinFrames != 0x7fff) {
        if (spinFrames != a.spinFrames) {
            spinFrames = a.spinFrames;
            spinStart = frame.time;
        }
        a.spinFrames = 0x7fff;
    }
    for (const int slot : {0, 1}) {
        CustomRequest& c = askedCustomAt(slot);
        if (c.id < 0) continue;
        if (c.move) setCustom(c.id, std::move(c.move), c.data, std::move(c.text), c.waited, c.flag7, c.flag6, slot, c.more);
        else customAt(slot).ended = true;
        c.id = -1;
        c.move.reset();
        c.text.clear();
        c.waited = c.flag6 = c.flag7 = false;
    }
    if (a.addKind != 0) {
        // The kind is changed before the call, which then takes a subtracted colour for the same one added (exe slip).
        addKind = a.addKind;
        if (a.addKind == 1) addColors(a.addColor[0], a.addColor[1], a.addColor[2]);
        if (a.addKind == 2) subtractColors(a.addColor[0], a.addColor[1], a.addColor[2]);
        a.addKind = 0;
        a.addColor.fill(0);
    }
    takeSource();
    if (a.saturation != kUnset) saturation = static_cast<uint8_t>(std::exchange(a.saturation, kUnset));
    if (a.contrast != kUnset) contrast = static_cast<uint8_t>(std::exchange(a.contrast, kUnset));
    if (a.flag1288 >= 0) flag1288 = std::exchange(a.flag1288, int8_t{-1});
    if (a.level) {
        params.color2 = a.levelColor;
        a.level = false;
    }
    if (a.negative >= 0) setNegative(std::exchange(a.negative, int8_t{-1}) != 0);
    if (a.clip[2] >= 0 && a.clip[3] >= 0) {
        params.clip = a.clip;
        if (noLayerClip != 0) {
            params.clip.fill(0);
            params.clipTriangles.clear();
        }
        params.clipKind = 0;
        a.clip.fill(-1);
    }
    if (a.curve != 0xff) setCurve(std::exchange(a.curve, uint8_t{0xff}));
    takeLayer();
    a.layer = -1;
}

// ---- tone and colour ------------------------------------------------------------------------------------------------

namespace {

// The byte of a colour times a level: too large ones become 255, a negative level wraps (exe).
uint32_t scaled(float value, float level) {
    const int v = static_cast<int>(value * level);
    return v > 255 ? 255u : static_cast<uint32_t>(v) & 0xff;
}

uint32_t entry(uint32_t r, uint32_t g, uint32_t b) { return r | g << 8 | b << 16 | 0xff000000u; }

}  // namespace

float Image::toneLevelOf(int channel) const { return fromHalf(toneLevel[channel]); }

bool Image::toneIsPlain() const { return toneLevelOf(0) == 1.0f && toneLevelOf(1) == 1.0f && toneLevelOf(2) == 1.0f; }

void Image::dropToneTable() {
    toneTable.close();
    hasToneTable = false;
    params.toneOverride = nullptr;
}

void Image::sendToneTable() {
    if (!hasToneTable) {
        // Another one for each table: the exe's memory does not come back at the same place as a rule, either.
        static uint64_t lives = 0;
        toneTableLife = ++lives;
    }
    hasToneTable = true;
    if (!services().textures) return;
    // A new texture each time: a pass that is still open may use the old one.
    services().textures->create(toneTable, 256, 1, kFormatColor, reinterpret_cast<const uint8_t*>(toneEntries.data()));
    params.toneOverride = toneTable.texture();
}

std::array<std::array<int, 3>, 256> Image::toneBase() const {
    std::array<std::array<int, 3>, 256> base;
    const Bytes* bytes = curve != 0 && services().textures ? &services().textures->toneCurveBytes(curve) : nullptr;
    if (bytes && bytes->size() < 768) bytes = nullptr;
    for (int i = 0; i < 256; ++i) {
        for (int c = 0; c < 3; ++c) base[i][c] = bytes ? (*bytes)[256 * c + i] : i;
    }
    return base;
}

// Kanon.exe 0x140124bd0, CARTAGRA.exe 0x140180910, LUNARiA.exe 0x140120400, AIR.exe 0x140124520.
void Image::setTone(float r, float g, float b) {
    toneLevel = {toHalf(r), toHalf(g), toHalf(b)};
    if (r == 1.0f && g == 1.0f && b == 1.0f) {
        if (hasToneTable && addKind == 0 && !negative && !layerNegative) dropToneTable();
        return;
    }
    // Neither the tone curve nor the added colour is looked at (exe).
    for (int i = 0; i < 256; ++i) {
        const float v = static_cast<float>(negative ? 255 - i : i);
        toneEntries[i] = entry(scaled(v, r), scaled(v, g), scaled(v, b));
    }
    sendToneTable();
}

// Kanon.exe 0x1401255d0, CARTAGRA.exe 0x140181310, LUNARiA.exe 0x140120dc0, AIR.exe 0x140124f00.
void Image::addColors(int r, int g, int b) {
    if (r == 0 && g == 0 && b == 0) {
        if (hasToneTable && !negative && !layerNegative && toneIsPlain()) dropToneTable();
        addKind = 0;
        addColor.fill(0);
        return;
    }
    if (hasToneTable && addKind == 1 && addColor[0] == r && addColor[1] == g && addColor[2] == b) return;
    const auto base = toneBase();
    const auto add = [](int v, int by) { return static_cast<uint32_t>(std::min(v + by, 255)); };
    for (int i = 0; i < 256; ++i) toneEntries[i] = entry(add(base[i][0], r), add(base[i][1], g), add(base[i][2], b));
    sendToneTable();
    addColor = {static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), addColor[3]};
    addKind = 1;
}

// Kanon.exe 0x1401258d0, CARTAGRA.exe 0x140181630, LUNARiA.exe 0x1401210c0, AIR.exe 0x140125200.
void Image::subtractColors(int r, int g, int b) {
    if (r == 0 && g == 0 && b == 0) {
        addColors(0, 0, 0);
        return;
    }
    if (hasToneTable && addKind == 2 && addColor[0] == r && addColor[1] == g && addColor[2] == b) return;
    const auto base = toneBase();
    const auto take = [](int v, int by) { return static_cast<uint32_t>(std::max(v - by, 0)); };
    for (int i = 0; i < 256; ++i) toneEntries[i] = entry(take(base[i][0], r), take(base[i][1], g), take(base[i][2], b));
    sendToneTable();
    addColor = {static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), addColor[3]};
    addKind = 2;
}

// Kanon.exe 0x140125bf0, CARTAGRA.exe 0x140181960, LUNARiA.exe 0x1401213e0, AIR.exe 0x140125510.
void Image::setNegative(bool on, bool ofLayer) {
    if (on) {
        // All three channels take the level of red (exe).
        const float level = toneLevelOf(0);
        for (int i = 0; i < 256; ++i) {
            const uint32_t v = scaled(static_cast<float>(255 - i), level);
            toneEntries[i] = entry(v, v, v);
        }
        sendToneTable();
    } else if (hasToneTable && addKind == 0 && toneIsPlain()) {
        dropToneTable();
    }
    (ofLayer ? layerNegative : negative) = on;
}

// CARTAGRA.exe 0x14017f1b0, AIR.exe 0x140122f80.
void Image::setCurve(uint8_t number) {
    curve = number;
    params.tone = number != 0 && services().textures ? services().textures->toneCurve(number) : nullptr;
    const uint8_t kind = addKind;
    const std::array<uint8_t, 4> old = addColor;
    addColors(0, 0, 0);
    if (old[0] == 0 && old[1] == 0 && old[2] == 0) return;
    if (!world_.rules.curveKeepsSubtract || kind == 1) {
        addColors(old[0], old[1], old[2]);
    } else if (kind == 2) {
        subtractColors(old[0], old[1], old[2]);
    }
}

// ---- setters: place, size, colours ----------------------------------------------------------------------------------

bool Image::ownPixels(int& w, int& h) const {
    const FiberTask* task = services().tasks ? services().tasks->current() : nullptr;
    if (!task || task->ownWidth == 0) return false;
    w = task->ownWidth;
    h = task->ownHeight;
    return true;
}

size_t Image::centreIndex() const { return world_.rules.anchorPerLanguage ? static_cast<size_t>(services().language) : 0; }

int Image::middleX() const {
    const int w = services().width;
    if (static_cast<float>(ownWidth) == width) return (w - placedWidth()) / 2;
    return static_cast<int>((static_cast<float>(w) - width) * 0.5f);
}

int Image::middleY() const {
    const int h = services().height;
    if (static_cast<float>(ownHeight) == height) return (h - placedHeight()) / 2;
    return static_cast<int>((static_cast<float>(h) - height) * 0.5f);
}

float Image::middleXF() const {
    const int w = services().width;
    if (static_cast<float>(ownWidth) == width) return static_cast<float>((w - placedWidth()) / 2);
    return (static_cast<float>(w) - width) * 0.5f;
}

float Image::middleYF() const {
    const int h = services().height;
    if (static_cast<float>(ownHeight) == height) return static_cast<float>((h - placedHeight()) / 2);
    return (static_cast<float>(h) - height) * 0.5f;
}

void Image::toScreen(int& x, int& y) const {
    int w, h;
    if (!ownPixels(w, h)) return;
    if (x != kMiddle) x = (x * services().width) / w;
    if (y != kMiddle) y = (y * services().height) / h;
}

void Image::toScreen(float& x, float& y) const {
    int w, h;
    if (!ownPixels(w, h)) return;
    if (x != kMiddleF) x = (static_cast<float>(services().width) * x) / static_cast<float>(w);
    if (y != kMiddleF) y = (static_cast<float>(services().height) * y) / static_cast<float>(h);
}

// Kanon.exe 0x140112c80, CARTAGRA.exe 0x14016d410, LUNARiA.exe 0x14010df10, AIR.exe 0x140111e90.
void Image::setPlace(int x, int y) {
    finishMove();
    toScreen(x, y);
    if (x == kMiddle) x = middleX();
    if (y == kMiddle) y = middleY();
    place[0].put(static_cast<float>(x), static_cast<float>(y));
}

// Kanon.exe 0x140113150, CARTAGRA.exe 0x14016d940, LUNARiA.exe 0x14010e3e0, AIR.exe 0x140112360.
void Image::setPlace(float x, float y) {
    toScreen(x, y);
    if (x == kMiddleF) x = middleXF();
    if (y == kMiddleF) y = middleYF();
    place[0].put(x, y);
}

// Kanon.exe 0x140113300, CARTAGRA.exe 0x14016db10, LUNARiA.exe 0x14010e590, AIR.exe 0x140112510.
void Image::setPlaceMixed(int x, float y) {
    int w, h;
    if (ownPixels(w, h)) {
        if (x != kMiddle) x = (x * services().width) / w;
        if (y != kMiddleF) y = (static_cast<float>(services().height) * y) / static_cast<float>(h);
    }
    if (x == kMiddle) x = middleX();
    if (y == kMiddleF) y = middleYF();
    place[0].put(static_cast<float>(x), y);
}

// Only CARTAGRA.exe 0x14016dcd0, LUNARiA.exe 0x14010e730.
void Image::setPlaceMixed(float x, int y) {
    int w, h;
    if (ownPixels(w, h)) {
        if (x != kMiddleF) x = (static_cast<float>(services().width) * x) / static_cast<float>(w);
        if (y != kMiddle) y = (y * services().height) / h;
    }
    if (x == kMiddleF) x = middleXF();
    if (y == kMiddle) y = middleY();
    place[0].put(x, static_cast<float>(y));
}

// Only CARTAGRA.exe 0x14016de90, AIR.exe 0x1401126b0.
void Image::setMiddle(int x, int y) {
    int w, h;
    if (ownPixels(w, h)) {
        x = (x * services().width) / w;
        y = (y * services().height) / h;
    }
    place[0].put(static_cast<float>(x) - static_cast<float>(placedWidth() / 2), static_cast<float>(y) - static_cast<float>(placedHeight() / 2));
}

// Kanon.exe 0x140112e10, CARTAGRA.exe 0x14016d5c0, LUNARiA.exe 0x14010e0a0, AIR.exe 0x140112020.
void Image::setPlace2(int x, int y) {
    toScreen(x, y);
    if (x == kMiddle) x = middleX();
    if (y == kMiddle) y = middleY();
    place[2].put(static_cast<float>(x), static_cast<float>(y));
}

// Kanon.exe 0x140112fa0, CARTAGRA.exe 0x14016d770, LUNARiA.exe 0x14010e230, AIR.exe 0x1401121b0.
void Image::setPlace3(float x, float y) {
    toScreen(x, y);
    if (x == kMiddleF) x = middleXF();
    if (y == kMiddleF) y = middleYF();
    place[3].put(x, y);
}

// Kanon.exe 0x1401134a0, LUNARiA.exe 0x14010e8c0, AIR.exe 0x1401127b0.
void Image::setCentre(float x, float y) {
    int w, h;
    if (ownPixels(w, h)) {
        x = (static_cast<float>(services().width) * x) / static_cast<float>(w);
        y = (static_cast<float>(services().height) * y) / static_cast<float>(h);
    }
    centreX[centreIndex()] = x;
    centreY[centreIndex()] = y;
}

// Kanon.exe 0x140113510, CARTAGRA.exe 0x14016dfb0, LUNARiA.exe 0x14010e930, AIR.exe 0x140112820.
void Image::setSize(int w, int h) {
    int taskWidth, taskHeight;
    if (ownPixels(taskWidth, taskHeight)) {
        if (w != kOwnSize) w = (w * services().width) / taskWidth;
        if (h != kOwnSize) h = (h * services().height) / taskHeight;
    }
    if (w == kOwnSize) w = ownWidth;
    if (h == kOwnSize) h = ownHeight;
    width = static_cast<float>(w);
    height = static_cast<float>(h);
}

// Kanon.exe 0x1401135b0, CARTAGRA.exe 0x14016e050, LUNARiA.exe 0x14010e9d0, AIR.exe 0x1401128c0.
void Image::setSourceOnScreen(float u, float v, float w, float h) {
    // The exe makes a source that was never set (UNSET) a NaN here; no field ever is.
    if (u < 0.0f) u = whole(sourceX);
    if (v < 0.0f) v = whole(sourceY);
    sourceX = u;
    sourceY = v;
    sourceWidth = width = w;
    sourceHeight = height = h;
}

// Kanon.exe 0x140113640, CARTAGRA.exe 0x14016e0e0, LUNARiA.exe 0x14010ea60, AIR.exe 0x140112950.
void Image::setSource(float u, float v, float w, float h) {
    int taskWidth, taskHeight;
    if (ownPixels(taskWidth, taskHeight)) {
        const float across = static_cast<float>(taskWidth), down = static_cast<float>(taskHeight);
        if (0.0f <= u) u = (static_cast<float>(services().width) * u) / across;
        if (0.0f <= v) v = (static_cast<float>(services().height) * v) / down;
        if (0.0f <= w) w = (static_cast<float>(services().width) * w) / across;
        if (0.0f <= h) h = (static_cast<float>(services().height) * h) / down;
    }
    setSourceOnScreen(u, v, w, h);
}

// Only Kanon.exe 0x140113790.
void Image::setPart(float x, float y, float u, float v, int w, int h) {
    // The exe scales the place and the size twice for a task with pixels of its own (0x140113790 and what it calls), and
    // not the source's corner.
    int taskWidth, taskHeight;
    if (ownPixels(taskWidth, taskHeight)) {
        x = (static_cast<float>(services().width) * x) / static_cast<float>(taskWidth);
        y = (static_cast<float>(services().height) * y) / static_cast<float>(taskHeight);
        if (w >= 0) w = (w * services().width) / taskWidth;
        if (h >= 0) h = (h * services().height) / taskHeight;
    }
    setPlace(x, y);
    if (u < 0.0f) u = whole(sourceX);
    if (v < 0.0f) v = whole(sourceY);
    sourceX = u;
    sourceY = v;
    sourceWidth = static_cast<float>(w);
    sourceHeight = static_cast<float>(h);
    setSize(w, h);
}

// Kanon.exe 0x140112b80, CARTAGRA.exe 0x14016d320, LUNARiA.exe 0x14010de20, AIR.exe 0x140111da0.
void Image::setColor(int a, int r, int g, int b) {
    const std::array<int, 4> part{r, g, b, a};
    for (uint32_t& c : color) {
        for (int i = 0; i < 4; ++i) {
            if (part[i] < 0) continue;
            const uint32_t value = static_cast<uint32_t>(std::min(part[i], 255));
            c = (c & ~(0xffu << (8 * i))) | value << (8 * i);
        }
    }
}

// ---- setters: moves -------------------------------------------------------------------------------------------------

void Image::moveStarts(int slot) {
    Move& m = move[slot];
    if (asked.picture == 0) {
        m.fromX = place[slot].x.value();
        m.fromY = place[slot].y.value();
    } else {  // the place it is about to get (kUnset, if none is asked for: exe)
        m.fromX = static_cast<float>(asked.x[slot]);
        m.fromY = static_cast<float>(asked.y[slot]);
    }
}

// CARTAGRA.exe's kinds are bits; a move of kind 0 gets kind 1 there, which moves the same way.
void Image::firstKind(Move& m) const {
    if (services().motionRules.moveKinds == MotionRules::MoveKinds::Bits && m.kind == 0) m.kind = 1;
}

// Kanon.exe 0x140122210, CARTAGRA.exe 0x14017d810, LUNARiA.exe 0x14011d9a0, AIR.exe 0x1401219a0.
void Image::moveTo(int x, int y, int inFrames, int startDelay) {
    int w, h;
    if (ownPixels(w, h)) {
        x = (x * services().width) / w;
        y = (y * services().height) / h;
    }
    move[0].set(place[0], services().motionRules, static_cast<float>(x), static_cast<float>(y), inFrames, startDelay);
    if (inFrames >= 1) firstKind(move[0]);
}

// Kanon.exe 0x1401224e0, CARTAGRA.exe 0x14017dca0, LUNARiA.exe 0x14011dc70, AIR.exe 0x140121dc0.
void Image::moveTo(float x, float y, int inFrames) {
    int w, h;
    if (ownPixels(w, h)) {
        x = (static_cast<float>(services().width) * x) / static_cast<float>(w);
        y = (static_cast<float>(services().height) * y) / static_cast<float>(h);
    }
    if (inFrames < 1) {
        if (asked.picture != 0) {
            asked.x[0] = cut(x);
            asked.y[0] = cut(y);
        } else {
            place[0].put(x, y);
        }
        return;
    }
    moveStarts(0);
    Move& m = move[0];
    m.elapsed = 0.0f;
    m.toX = x;
    m.toY = y;
    m.frames = static_cast<int16_t>(inFrames);
    firstKind(m);
}

// Kanon.exe 0x140122760, CARTAGRA.exe 0x14017df60, LUNARiA.exe 0x14011def0, AIR.exe 0x140122040.
void Image::moveSlotTo(int slot, float x, float y, int inFrames, int startDelay) {
    int w, h;
    if (ownPixels(w, h)) {
        x = (static_cast<float>(services().width) * x) / static_cast<float>(w);
        y = (static_cast<float>(services().height) * y) / static_cast<float>(h);
    }
    if (inFrames < 1) {
        if (asked.picture == 0) {
            place[slot].put(x, y);
        } else {
            asked.x[slot] = cut(x);
            asked.y[slot] = cut(y);
        }
        return;
    }
    moveStarts(slot);
    Move& m = move[slot];
    m.toX = x;
    m.toY = y;
    m.frames = static_cast<int16_t>(inFrames);
    m.elapsed = 0.0f;
    if (startDelay >= 0) m.delay = static_cast<float>(startDelay);
    firstKind(m);
}

// Kanon.exe 0x140122360, CARTAGRA.exe 0x14017d9a0, LUNARiA.exe 0x14011daf0, AIR.exe 0x140121af0.
void Image::slideTo(int x) {
    int w, h;
    if (ownPixels(w, h)) x = (x * services().width) / w;
    moveStarts(0);
    if (x == kMiddle) x = (services().width - placedWidth()) / 2;
    Move& m = move[0];
    m.toX = static_cast<float>(x);
    m.toY = m.fromY;
    m.frames = 16;
    m.elapsed = 0.0f;
    firstKind(m);
}

// Only CARTAGRA.exe 0x14017db30, AIR.exe 0x140121c70.
void Image::slideToY(int y) {
    int w, h;
    if (ownPixels(w, h)) y = (y * services().height) / h;
    moveStarts(0);
    Move& m = move[0];
    m.toX = m.fromX;
    m.toY = static_cast<float>(y);
    m.frames = 0xff0;
    m.elapsed = 0.0f;
    firstKind(m);
}

// Kanon.exe 0x1401236e0, CARTAGRA.exe 0x14017f2a0, LUNARiA.exe 0x14011eed0, AIR.exe 0x140123070.
void Image::moveAgain(int inFrames, float x, float y, int pauseFrames) {
    if (world_.rules.early) return moveAgainEarly(inFrames, x, y, pauseFrames);
    const bool bits = services().motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    Move& m = move[0];
    if (inFrames == 0) {
        if (bits ? (m.kind & 0xc0) != 0 : m.kind == 20 || m.kind == 30) {
            m.elapsed = 0.0f;
            m.frames = m.kind = 0;
            m.delay = 0.0f;
            m.againDelay = 0;
        }
        return;
    }
    const int16_t again = bits ? 0x80 : 20;
    if (asked.picture != 0) {
        askedLoop.x = x;
        askedLoop.y = y;
        askedLoop.pause = static_cast<int8_t>(pauseFrames);
        askedLoop.kind = again;
        askedLoop.frames = static_cast<int16_t>(inFrames);
        m.elapsed = 0.0f;
        m.kind = again;
        return;
    }
    const bool runs = bits ? (m.kind & 0x80) != 0 : m.kind == 20;
    if (runs && m.frames == inFrames && m.toX == x && m.toY == y && m.againDelay == pauseFrames) return;
    m.kind = again;
    m.elapsed = 0.0f;
    m.frames = static_cast<int16_t>(inFrames);
    m.fromX = whole(place[0].x.value());
    m.fromY = whole(place[0].y.value());
    m.againDelay = static_cast<int8_t>(pauseFrames);
    m.toX = x;
    m.toY = y;
}

void Image::endAt(int slot, bool slip) {
    const Move& m = move[slot];
    if (asked.picture == 0) {
        place[slot].put(m.toX, m.toY);
        return;
    }
    if (asked.x[slot] == kUnset) asked.x[slot] = static_cast<int>(m.toX);
    // 0x1401230d0 looks at the next slot's y (exe slip).
    if (asked.y[slip ? slot + 1 : slot] == kUnset) asked.y[slot] = static_cast<int>(m.toY);
}

// Kanon.exe 0x140122e40, CARTAGRA.exe 0x14017e6b0, LUNARiA.exe 0x14011e5f0, AIR.exe 0x140122710.
void Image::finishMove() {
    if (world_.rules.early) return finishMoveEarly();
    const MotionFrame& now = services().motion;
    if (move[0].frames != 0 && !now.restoring && !now.rushing) endAt(0, false);
    move[0].clear();
    move[0].delay = 0.0f;
}

// Kanon.exe 0x140122fb0, CARTAGRA.exe 0x14017e870, LUNARiA.exe 0x14011e760, AIR.exe 0x140122880.
void Image::finishMove(int slot) {
    if (world_.rules.early) return finishMoveEarly();
    if (slot < 0 || slot > 3) return;
    const MotionFrame& now = services().motion;
    if (move[slot].frames != 0 && !now.restoring && !now.rushing) endAt(slot, false);
    move[slot].clear();
    move[0].delay = 0.0f;  // not its own (exe slip)
}

// Kanon.exe 0x140122f10, CARTAGRA.exe 0x14017e7a0, LUNARiA.exe 0x14011e6c0, AIR.exe 0x1401227e0.
void Image::undoMove(int slot) {
    Move& m = move[slot];
    if (m.frames != 0) place[slot].put(m.fromX, m.fromY);
    m.clear();
    m.delay = 0.0f;
}

// Kanon.exe 0x1401230d0, CARTAGRA.exe 0x14017e9b0, LUNARiA.exe 0x14011e880, AIR.exe 0x1401229a0.
void Image::finishShortMove() {
    Move& m = move[0];
    const bool bits = services().motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    if (bits ? (m.kind & 0x20) != 0 : (m.kind >= 10 && m.kind < 20) || (m.kind >= 30 && m.kind < 40)) return;
    if (m.frames > 0) endAt(0, true);
    m.frames = 0;
    if (bits) m.kind = 0;
    m.elapsed = 0.0f;
    m.keys = {};
    m.delay = 0.0f;
}

// Kanon.exe 0x1401231b0, CARTAGRA.exe 0x14017ea90, LUNARiA.exe 0x14011e960, AIR.exe 0x140122a80.
void Image::setArc(int inFrames, int from, int to, float radiusX, float radiusY, int slot, int mode) {
    constexpr float kPi = 3.14159274f;
    Arc& a = arc[slot];
    a.forEver = false;
    if (inFrames == 0) {
        if (from == 0 && to == 0 && radiusX == 0.0f && radiusY == 0.0f) a = Arc{.pause = a.pause, .pauseLeft = a.pauseLeft};
        const float last = (static_cast<float>(to) * kPi) / 180.0f, first = (static_cast<float>(from) * kPi) / 180.0f;
        place[0].nudge(whole(cosine(last) * radiusX - cosine(first) * radiusX), whole(sine(first) * radiusY - sine(last) * radiusY));
    } else {
        a.elapsed = 0.0f;
        a.forEver = mode == 2;
        a.x = a.y = 0.0f;
        a.keep = static_cast<int8_t>(mode == 1 || mode == 3 ? mode : 0);
        a.from = static_cast<float>(from);
        a.to = static_cast<float>(to);
        a.radiusX = radiusX;
        a.radiusY = radiusY;
        a.frames = static_cast<int16_t>(inFrames);
    }
    a.stopAtStart = 0;
}

// Kanon.exe 0x140123410, CARTAGRA.exe 0x14017ed10, LUNARiA.exe 0x14011ebc0, AIR.exe 0x140122ce0.
void Image::askArc(int inFrames, int from, int to, float radiusX, float radiusY, int slot, int mode) {
    Arc& a = asked.arc[slot];
    a.forEver = mode == 2;
    a.elapsed = 0.0f;
    a.x = a.y = 0.0f;
    a.from = static_cast<float>(from);
    a.to = static_cast<float>(to);
    a.keep = static_cast<int8_t>(mode == 1 || mode == 3 ? mode : 0);
    a.radiusX = radiusX;
    a.radiusY = radiusY;
    a.frames = static_cast<int16_t>(inFrames);
}

// Kanon.exe 0x1401238c0, CARTAGRA.exe 0x14017f480, LUNARiA.exe 0x14011f0b0, AIR.exe 0x140123250.
void Image::askEndlessArc(int inFrames, int from, int to, float radiusX, float radiusY, int slot, int pauseFrames) {
    if (slot >= 2) return;
    Arc& a = asked.arc[slot];
    if (inFrames == 0) {
        a.frames = world_.rules.early ? 0 : -1;  // LITBUS_WIN32.exe 0x45efa0: the next DRAW ends the one there is
        a.forEver = false;
        return;
    }
    a.frames = static_cast<int16_t>(inFrames);
    a.forEver = true;
    a.keep = 0;
    a.elapsed = 0.0f;
    a.x = a.y = 0.0f;
    a.from = static_cast<float>(from);
    a.to = static_cast<float>(to);
    a.radiusX = radiusX;
    a.radiusY = radiusY;
    a.pause = static_cast<float>(pauseFrames);
    a.pauseLeft = 0.0f;
}

// Kanon.exe 0x140123860, CARTAGRA.exe 0x14017f420, LUNARiA.exe 0x14011f050, AIR.exe 0x1401231f0.
void Image::askMoveAgain(int16_t inFrames, float x, float y, int8_t pauseFrames) {
    askedLoop.kind = services().motionRules.moveKinds == MotionRules::MoveKinds::Bits ? 0x80 : 20;
    askedLoop.frames = inFrames;
    askedLoop.pause = pauseFrames;
    askedLoop.x = x;
    askedLoop.y = y;
    // Kanon.exe also notes where it starts, the place that is asked for (+0xbc8), and no delay: only a plain move reads them.
    askedMove[0].delay = 0.0f;
    askedMove[0].x = static_cast<float>(asked.x[0]);
    askedMove[0].y = static_cast<float>(asked.y[0]);
}

// Kanon.exe 0x140123970, CARTAGRA.exe 0x14017f550, LUNARiA.exe 0x14011f180, AIR.exe 0x140123310.
void Image::setWave(int inFrames, int from, int to, int pauseFrames) {
    if (inFrames == 0) {
        wave.state = 0;
        return;
    }
    if (wave.frames == inFrames && wave.from == from && wave.to == to && wave.pause == pauseFrames && !wave.runsWhileHeld) return;
    wave.state = 1;
    wave.frames = static_cast<int16_t>(inFrames);
    wave.from = static_cast<int16_t>(from);
    wave.to = static_cast<int16_t>(to);
    wave.pause = static_cast<int16_t>(pauseFrames);
    wave.runsWhileHeld = false;
}

// Kanon.exe 0x140123a20, CARTAGRA.exe 0x14017f600, LUNARiA.exe 0x14011f230, AIR.exe 0x1401233c0.
void Image::setPath(int id, int loop) {
    float startX = 0.0f, startY = 0.0f;
    if (loop == 0) {
        startX = asked.x[0] != kUnset ? static_cast<float>(asked.x[0]) : place[0].x.value();
        startY = asked.y[0] != kUnset ? static_cast<float>(asked.y[0]) : place[0].y.value();
    }
    // The exe takes a list that was never set for an empty one.
    const auto list = world_.splines.find(id);
    static const std::vector<SplineEntry> none;
    path.set(list == world_.splines.end() ? none : list->second, loop, startX, startY, world_.splineScale());
    path.list = id;  // +0x5d4
}

// Kanon.exe 0x140123ec0, CARTAGRA.exe 0x14017fa30, LUNARiA.exe 0x14011f6d0, AIR.exe 0x140123810.
void Image::stopEndless() {
    for (Arc& a : arc) {
        if (!asked.updating) {
            a.frames = 0;
            a.forEver = false;
        } else if (a.frames == 0) {
            a.forEver = false;
        } else if (a.stopAtStart == 0) {
            a.stopAtStart = 1;  // on to its start, there it ends
        }
    }
    Move& m = move[0];
    const bool bits = services().motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    if (bits ? (m.kind & 0x20) != 0 : (m.kind >= 10 && m.kind < 20) || (m.kind >= 30 && m.kind < 40)) finishMove();
    if (bits ? (m.kind & 0x80) != 0 : m.kind == 20) {
        m.elapsed = 0.0f;
        m.frames = m.kind = 0;
        m.againDelay = 0;
    }
    // The exe also ends a wave of state 5 here, which only layers have.
    wave.state = 0;
    if (path.state == SplinePath::Again && !world_.rules.early) place[0].nudge(path.x, path.y);
    path.reset();
}

// Kanon.exe 0x140139090, CARTAGRA.exe 0x140194540, LUNARiA.exe 0x140133950, AIR.exe 0x140138880.
void Image::stopShakes() {
    if (asked.updating) letShakesDie();
    else resetShakes();
}

// Kanon.exe 0x140124120, CARTAGRA.exe 0x14017fc70, LUNARiA.exe 0x14011f930, AIR.exe 0x140123a40.
void Image::askZoom(int inFrames, float sx, float sy, int keep, int cx, int cy, int startDelay, int easing, int mode) {
    ZoomRequest& z = asked.zoom;
    z.frames = static_cast<int16_t>(inFrames);
    // What was asked for before is where it starts now.
    if (z.x != -1.0f) z.fromX = z.x;
    if (z.y != -1.0f) z.fromY = z.y;
    if (z.centreX != -1.0f) z.fromCentreX = z.centreX;
    if (z.centreY != -1.0f) z.fromCentreY = z.centreY;
    z.delay = startDelay;
    z.keep = static_cast<int8_t>(keep);
    z.easing = static_cast<uint8_t>(easing);
    z.centreX = static_cast<float>(cx);
    z.centreY = static_cast<float>(cy);
    z.x = sx;
    z.y = sy;
    z.centreMode = mode == kUnset ? -1 : static_cast<int8_t>(world_.rules.zoomCentre(mode));
}

// Kanon.exe 0x140124200, LUNARiA.exe 0x14011fa10, AIR.exe 0x140123b20.
void Image::setRaster(bool on, float amplitude, int waveLength, int period, bool restart) {
    raster.amplitude.put(amplitude);
    raster.period = static_cast<int16_t>(period);
    raster.on = on;
    raster.waveLength = static_cast<int16_t>(waveLength);
    if (restart) raster.start = services().motion.time;
}

// Kanon.exe 0x140124270, CARTAGRA.exe 0x14017fd50, LUNARiA.exe 0x14011fa80, AIR.exe 0x140123b90.
bool Image::askPages(int id, float framesEach) {
    if (id != 0) {
        asked.pageFrames = framesEach;
        return services().textures->open(pages.second, id);
    }
    if (pages.count != 0) {
        asked.pageFrames = 0.0f;
        pages.frames = 0.0f;
        pages.count = 0;
        pages.second.close();
    }
    return true;
}

// Kanon.exe 0x1401234d0, CARTAGRA.exe 0x14017edd0, LUNARiA.exe 0x14011ec80, AIR.exe 0x140122d90.
void Image::setScale(float s, int x, int y) {
    const float cx = static_cast<float>(x), cy = static_cast<float>(y);
    scale.elapsed = scale.frames = 0.0f;
    scale.breath = scale.swingX = scale.swingY = 0.0f;
    scale.x0 = scale.y0 = scale.x1 = scale.y1 = 0.0f;
    scale.time = scale.limit = 0.0f;
    scale.from = scale.to = scale.now = {s, s, cx, cy};
    scale.used = true;
    scale.thereAndBack = false;
    scale.keep = 0;
    takeScaleNow();
}

void Image::takeScaleNow() { wear(scale); }

void Image::wear(const Zoom& scale) {
    if (scale.plain() && !scale.endless() && scale.quake == 0.0f) {
        setScale(1.0f);
    } else {
        scaleX = scale.now.x;
        scaleY = scale.now.y;
        scaleCentreX = whole(scale.now.centreX);
        scaleCentreY = whole(scale.now.centreY);
    }
    scaleMode = scale.centreMode;
}

// Kanon.exe 0x140123550, CARTAGRA.exe 0x14017ee60, LUNARiA.exe 0x14011ed00, AIR.exe 0x140122e20.
void Image::setScale(float s) {
    scaleX = scaleY = s;
    if (ownWidth != 0 && ownHeight != 0) {
        scaleCentreX = static_cast<float>(ownWidth / 2);
        scaleCentreY = static_cast<float>(ownHeight / 2);
    } else {
        scaleCentreX = width * 0.5f;
        scaleCentreY = height * 0.5f;
    }
}

// Kanon.exe 0x1401235e0, CARTAGRA.exe 0x14017ef90, LUNARiA.exe 0x14011ed90, AIR.exe 0x140122eb0.
void Image::setCells(int w, int h, int first, int last, int ms, bool again) {
    if (world_.rules.early && (first == last || last == -1)) {
        // LITBUS_WIN32.exe 0x45e970: one cell, which nothing steps on.
        const int each = w != 0 ? w : canvasWidth(), perRow = each != 0 ? canvasWidth() / each : 0;
        const int row = perRow < 2 ? first : first / perRow, column = perRow < 2 ? 0 : first % perRow;
        if (first >= 0) setSource(static_cast<float>(column * w), static_cast<float>(row * h), static_cast<float>(w), static_cast<float>(h));
        cells.now = 0;
        cells.first = cells.last = cells.width = cells.height = 0;
        return;
    }
    cells.width = static_cast<int16_t>(w);
    cells.height = static_cast<int16_t>(h);
    cells.x = place[0].x.value();
    cells.y = place[0].y.value();
    cells.ms = static_cast<int16_t>(ms);
    cells.last = static_cast<int16_t>(last);
    cells.first = static_cast<int16_t>(first);
    cells.now = static_cast<int8_t>(first);
    cells.loop = again;
    cells.changed = 0.0;
    cells.atEnd = 0;
    setSize(w, h);
}

// Only CARTAGRA.exe 0x14017f060.
void Image::endCells() {
    if (cells.first != cells.last) {
        const int all = canvasWidth(), each = cells.width != 0 ? cells.width : all, perRow = each != 0 ? all / each : 0;
        int row = cells.last, column = 0;
        if (perRow > 1) {
            row = cells.now / perRow;
            column = cells.now % perRow;
        }
        if (cells.now >= 0) setSource(static_cast<float>(cells.width * column), static_cast<float>(cells.height * row), cells.width, cells.height);
    }
    cells.now = 0;
    cells.first = cells.last = cells.width = cells.height = 0;
}

// Only LUNARiA.exe 0x14011ee50.
void Image::askSaturation(float level) { asked.saturation = std::clamp(static_cast<int>(level * 128.0f), 0, 255); }

// Kanon.exe 0x1401236a0, CARTAGRA.exe 0x14017f260, LUNARiA.exe 0x14011ee90, AIR.exe 0x140123030.
void Image::askContrast(float level) { asked.contrast = std::clamp(static_cast<int>(level * 127.0f + 128.0f), 0, 255); }

// Kanon.exe 0x140122110, CARTAGRA.exe 0x14017d710, LUNARiA.exe 0x14011d8a0, AIR.exe 0x1401218a0.
bool Image::reshaped() const {
    // The exe asks for "no scale at all, or none now and no turn" (+0x1284, +0x768, +0x620 ..), then the same of the layer.
    const bool own = scaleOff != 0 || (scale.now.x == 1.0f && scale.now.y == 1.0f && turn[0].angle == 0.0f && turn[1].angle == 0.0f && turn[2].angle == 0.0f);
    if (!own) return true;
    const Layer* l = layer();
    if (!l) return false;
    return !(l->turn[0].angle == 0.0f && l->turn[1].angle == 0.0f && l->turn[2].angle == 0.0f && l->scaleX == 1.0f && l->scaleY == 1.0f);
}

// ---- ImageRef -------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140126000, CARTAGRA.exe 0x140181d50, LUNARiA.exe 0x1401217c0, AIR.exe 0x1401258f0.
void ImageRef::refer(Image& other) {
    if (other.stateNow() == -1) return;
    init();
    clearAsked();
    hide();
    follow(other);
    for (size_t i = 0; i < place.size(); ++i) place[i] = other.place[i];
    flip = other.flip;
    ownWidth = other.ownWidth;
    ownHeight = other.ownHeight;
    centreX = other.centreX;
    centreY = other.centreY;
    offsetX = other.offsetX;
    offsetY = other.offsetY;
    color = other.color;
    parent = quakeOwner = nullptr;
    depthStep = 0;
    state = 5;
    prepare();
}

// Kanon.exe 0x140126400, CARTAGRA.exe 0x140182180, LUNARiA.exe 0x140121bc0, AIR.exe 0x140125cf0.
void ImageRef::follow(Image& other) {
    source = &other;
    own = other.own;
    ofRender_ = own ? &own->render : nullptr;
    picture = other.picture;
    extra = other.extra;
    extra2 = other.extra2;
    languages = other.languages;
    onlyLanguage = other.onlyLanguage;
    texture = other.texture;
    extras = other.extras;
    width = other.width;
    height = other.height;
    sourceX = other.sourceX;
    sourceY = other.sourceY;
    sourceWidth = other.sourceWidth;
    sourceHeight = other.sourceHeight;
    loadedNow = other.loadedNow;
}

void ImageRef::follow(const RenderPicture& other) {
    source = nullptr;
    own.reset();
    ofRender_ = &other;
    extra = extra2 = 0;
    languages = 0;
    onlyLanguage = -1;
    texture = extras = nullptr;
    width = other.shownWidth;
    height = other.shownHeight;
    sourceX = other.sourceX;
    sourceY = other.sourceY;
    sourceWidth = other.sourceWidth;
    sourceHeight = other.sourceHeight;
}

// Kanon.exe 0x140126520.
bool ImageRef::load(bool now) { return source && source->load(now); }

// Kanon.exe 0x1401264c0, CARTAGRA.exe 0x140182240, LUNARiA.exe 0x140121c80, AIR.exe 0x140125db0.
void ImageRef::drop() {
    if (world_.rules.refLetsGo) letGo(false);
    languages = 0;
    onlyLanguage = -1;
    source = nullptr;
    own.reset();
    ofRender_ = nullptr;
    texture = extras = nullptr;
    width = height = 0.0f;
    params.depthMode = -1;
    hide();
    layerIndex = homeLayer;
}

}  // namespace nyan::luca

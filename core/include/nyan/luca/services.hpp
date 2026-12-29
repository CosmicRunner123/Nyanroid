#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/system_cnf.hpp"
#include "nyan/luca/text_field.hpp"

namespace nyan::luca {

class Canvas;
class FontStore;     // font_store.hpp: the games' fonts, their glyph pictures, one face chosen by the player
class FrameClock;    // frame_clock.hpp
class ImageWorld;    // image_layer.hpp: what all pictures and layers share
class Input;         // input.hpp
class Loader;        // loader.hpp: files read and decoded by threads; a task waits for its own
class Parts;         // parts.hpp: the small pictures every screen uses (frames, button icons, numbers)
class SoundOutput;   // sound_player.hpp
class SoundPlayer;   // sound_player.hpp
class Style;         // style.hpp: what the exe's cDefine holds: colours, sizes and other numbers of a game
class TaskList;      // task.hpp
class TextureStore;  // texture_store.hpp: pictures in the renderer, by id, shared and counted

// The program around the engine: the renderer, the sound device, the window. Every function is called on the engine's
// thread, at any point of a frame.
class EngineHost {
public:
    virtual ~EngineHost() = default;

    // ---- pictures, as luca::Renderer (render/src/luca/renderer.hpp) has them. Numbers are given by the engine: pictures
    // and targets count together, 0 is the back buffer.
    virtual void createPicture(uint32_t id, int width, int height, int8_t format, const uint8_t* pixels) = 0;
    virtual void updatePicture(uint32_t id, int x, int y, int width, int height, const uint8_t* pixels, int pitch) = 0;
    // A decoded movie picture into a colour picture of its size, to be drawn with kModeYuv.
    struct MoviePlanes {
        int width = 0, height = 0;
        const uint8_t* y = nullptr;
        const uint8_t* u = nullptr;
        const uint8_t* v = nullptr;
        int yPitch = 0, uPitch = 0, vPitch = 0;
    };
    virtual void updateMoviePicture(uint32_t id, const MoviePlanes& planes) = 0;
    virtual void destroyPicture(uint32_t id) = 0;
    virtual void createTarget(const RenderTarget& target) = 0;
    virtual void destroyTarget(const RenderTarget& target) = 0;
    // Runs finished passes now: Canvas::takePasses() after each endPass(), before a picture they use changes.
    virtual void run(const std::vector<DrawPass>& passes) = 0;
    // True: run() calls TextureStore::prepare() with the passes first. Then the glyph sheets of a font are only made when a
    // text needs them; the exes make all of them when they start.
    virtual bool preparesPictures() const { return false; }
    // How many bytes of pictures may be sent to the renderer in one frame besides what the frame shows: the loader makes the
    // pictures it has decoded ahead in pieces of that size (Loader::frame()). 0: pictures are made when they are opened.
    virtual size_t pictureBytesAFrame() const { return 0; }
    // R, G, B, A, top row first.
    virtual std::vector<uint8_t> readTarget(uint32_t target) = 0;

    // ---- the rest
    virtual SoundOutput& soundOutput() = 0;
    virtual void log(const std::string& line) = 0;
    // The seconds since 1970 and the local time's offset, for save dates.
    virtual int64_t wallClock() = 0;
    // The frame's passes are all there: shows the picture and comes back when the display takes the next one (Kanon.exe
    // 0x1402719a0, Present with one vertical blank). Called on the engine's thread outside of every fiber, where the exe
    // calls it; FrameClock::step() belongs right behind it.
    virtual void present() {}
    // The game has ended: the window closes, the app leaves the game.
    virtual void quit() = 0;
    // A pad's or the device's vibration, 0 to 1; 0 = off.
    virtual void vibrate(float strength) = 0;
    virtual void setWindowTitle(const std::string& title) = 0;
    // A line the player can write into, for CARTAGRA.exe's notes on the saves; nullptr = there is none, as on a Steam Deck,
    // and nothing about them is offered. It has to live as long as the engine.
    virtual TextField* textField() { return nullptr; }
    // The player asked for a picture of the screen: a PNG and the name it gets in the folder "screenshot".
    virtual void screenshot(const std::string& /*name*/, const std::vector<uint8_t>& /*png*/) {}
    // A trophy the game has just given (the exes tell Steam), by its number; 0 is the one for all the others.
    virtual void trophyGiven(int /*trophy*/) {}
};

// What the pictures, texts, buttons and lists of the engine need around them: the exe's global objects. Tasks get the
// whole Engine (engine.hpp), which is one of these. A test fills in only what it uses.
struct Services {
    LucaGame game = LucaGame::Unknown;
    EngineHost* host = nullptr;
    std::shared_ptr<const ExeImage> exe;  // the player's own, for what only the exe holds
    SystemCnf cnf;  // LITBUS_WIN32.exe's system.cnf; the defaults for every other
    GameFiles* files = nullptr;
    Loader* loader = nullptr;
    TextureStore* textures = nullptr;
    FontStore* fonts = nullptr;
    Parts* parts = nullptr;
    Canvas* canvas = nullptr;
    TaskList* tasks = nullptr;
    Input* input = nullptr;
    FrameClock* clock = nullptr;
    SoundPlayer* sound = nullptr;
    Style* style = nullptr;
    Options* options = nullptr;

    int width = 1280, height = 720;  // the design size (Kanon.exe 0x140507e00, 0x140507e04)
    Language language = Language::Japanese;  // of the texts (Kanon.exe 0x140514d64)

    // The menus' voices, for a list's entries that have one (Engine::playMenuVoice). May be empty.
    std::function<void(int event)> menuVoice;

    // What the running movements go by, filled in once per frame.
    MotionRules motionRules;
    MotionFrame motion;

    ImageWorld* images = nullptr;  // sets itself; there before the first picture is made, and longer than the last
};

}  // namespace nyan::luca

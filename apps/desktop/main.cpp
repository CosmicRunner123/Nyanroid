// nyan-desktop: plays a game in a window (development front end).
//
//   nyan-desktop <game-dir> [scene] [--auto] [--lang en] [--capture <dir> --every <frames> --frames <max>]
//   nyan-desktop <game-dir> --capture <dir> --pages <n> [--settle <frames>] [--click ...]
//     (CatSystem2) at each input with its message shown, waits --settle frames (30), saves
//     <scene>_<input index>.png and clicks on, for n pages, so that captures of the original game at
//     the same inputs compare page by page.
//   --smooth: smooth motion on (engines that have it): at each display refresh between two of the
//     game's frames, the picture that far between them. With --capture, --between <K> (K >= 2) also
//     saves, after each captured frame, the K-1 pictures between it and the next at 1/K .. (K-1)/K
//     as frame_<n>_b<i>.png.
//   --touch: the left button is a finger (Luca System games, which tell it from a mouse).
//   --lose-context <frame>: a new, empty GL context before that frame of a capture (Luca System games make their pictures anew).
//   --font-dir <dir>: a folder of fonts searched before the bundled fonts/ folder (repeatable).
//
// Controls: the game's own key and mouse bindings (CatSystem2: startup.xml KEYCUSTOMIZE), e.g.
// click/Enter advance, right click/Esc options, Space hide window, Ctrl skip. F11 toggles fullscreen.
// Innocent Grey (Flowers) runs in FLOWERS.exe's window: its title, size and single instance, the close button to the
// game's quit dialog, F11 as its Alt+Enter, full screen as the game's window mode, the game's pointer and warps.
// The scene argument, --conf, --var, --lang, --fes and --skip-to are CatSystem2 development options (White Album 2
// and Innocent Grey games take a scene argument too: the script the story starts at).

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "nyan/audio/mixer.hpp"
#include "nyan/cs2/kif_seed_search.hpp"
#include "nyan/render/game_session.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/render/gl.hpp"
#include "nyan/render/ig_session.hpp"
#include "nyan/render/luca_session.hpp"
#include "nyan/render/session.hpp"
#include "nyan/render/wa2_session.hpp"
#include "nyan/wa2/game.hpp"
#include "pulse_output.hpp"
#include "stb_image_write.h"

namespace {

// SDL key -> Windows virtual-key code (the engine's key bindings use these).
int virtualKey(SDL_Keycode k) {
    if (k >= SDLK_A && k <= SDLK_Z) return 'A' + static_cast<int>(k - SDLK_A);
    if (k >= SDLK_0 && k <= SDLK_9) return '0' + static_cast<int>(k - SDLK_0);
    if (k >= SDLK_F1 && k <= SDLK_F12) return 0x70 + static_cast<int>(k - SDLK_F1);
    switch (k) {
    case SDLK_BACKSPACE: return 0x08;
    case SDLK_TAB: return 0x09;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return 0x0D;
    case SDLK_LSHIFT:
    case SDLK_RSHIFT: return 0x10;
    case SDLK_LCTRL:
    case SDLK_RCTRL: return 0x11;
    case SDLK_LALT:
    case SDLK_RALT: return 0x12;
    case SDLK_ESCAPE: return 0x1B;
    case SDLK_SPACE: return 0x20;
    case SDLK_PAGEUP: return 0x21;
    case SDLK_PAGEDOWN: return 0x22;
    case SDLK_END: return 0x23;
    case SDLK_HOME: return 0x24;
    case SDLK_LEFT: return 0x25;
    case SDLK_UP: return 0x26;
    case SDLK_RIGHT: return 0x27;
    case SDLK_DOWN: return 0x28;
    case SDLK_DELETE: return 0x2E;
    case SDLK_KP_2: return 0x62;
    case SDLK_KP_4: return 0x64;
    case SDLK_KP_6: return 0x66;
    case SDLK_KP_8: return 0x68;
    default: return 0;
    }
}

}  // namespace

using namespace nyan;

namespace {

struct Options {
    std::string gameDir;
    std::string scene;
    bool autoAdvance = false;
    uint64_t memory = 0;  // --memory <frames>: Luca System: lists every so often what it holds in memory
    double slow = 0;      // --slow <ms>: Luca System: names the frames whose work took longer
    bool sounds = false;  // --sounds: Luca System: a line for every sound that starts and stops
    bool mix = false;  // --mix: captures keep the mixer, rendered silently in step with the frames
    bool touch = false;   // --touch: the left button is a finger (Luca System, which tells them apart)
    bool smooth = false;  // --smooth: smooth motion on (pictures between the game's frames)
    int between = 0;      // --between <K>: captures also save the K-1 pictures between frames
    std::string captureDir;
    uint64_t captureEvery = 0;
    uint64_t maxFrames = 0;
    size_t skipTo = 0;  // fast-forward to this line of the starting scene
    int32_t particleEvery = 1;
    int32_t skipToInput = -1;   // --skip-to-input <n>: fast-forward until the starting scene waits at input n
                                // (--click frames then count from there)  // --particle-every <n>: particle plugins updated every n frames (PC harness speed)
    uint64_t pages = 0;   // --pages <n>: capture n pages, clicking on after each
    uint64_t settle = 30; // --settle <frames>: wait after the message is shown before a page capture
    bool pace = false;    // --pace: captures no faster than the game (60 frames a second), for timing (NYAN_TIMES)
    std::string saveDir;  // --saves <dir>; default ~/.local/share/nyanroid/<game folder>
    std::string fallbackFont;  // --fallback-font <file>
    bool noBundledFonts = false;  // --no-bundled-fonts: as a player without the fonts/ folder's fonts
    std::vector<std::string> fontDirs;  // --font-dir <dir>: another folder of fonts, searched first
    std::string fes;           // --fes <script>: open an FE screen over the game (testing menus)
    std::string language;      // --lang <prefix>: story and system language (startup.xml <language>)
    std::vector<std::pair<std::string, int32_t>> conf;  // --conf <key>=<value>: engine settings (getconf keys)
    std::vector<std::pair<int32_t, int32_t>> vars;      // --var <n>=<value>: a variable set before the start
    struct Click {
        uint64_t frame;
        float x, y;     // virtual-screen coordinates
        int button = 1; // engine mouse code; 0 = key `vk`
        int vk = 0;
    };
    // Scripted input for captures: --click frame:x,y, --rclick frame:x,y, --key frame:vk,
    // --press / --move / --release frame:x,y (a drag with the left button), --blur / --focus frame
    // (the window losing or gaining the focus)
    std::vector<Click> clicks;
    uint64_t loseContext = 0;  // --lose-context <frame>: with a new, empty GL context from then on, as Android may do
    uint64_t loseEvery = 0;
    bool loseAwake = false;  // --lose-awake: without telling the game to sleep first, which ends a film
    // Answers to the game's dialogs (name entry, questions), in order: `--answer ok`, `--answer no`,
    // `--answer "ok:Text"`. Without one a dialog is accepted as it stands.
    std::vector<std::string> answers;
};

bool parseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--auto") o.autoAdvance = true;
        else if (a == "--capture") o.captureDir = next();
        else if (a == "--every") o.captureEvery = std::stoull(next());
        else if (a == "--frames") o.maxFrames = std::stoull(next());
        else if (a == "--skip-to") o.skipTo = std::stoull(next());
        else if (a == "--skip-to-input") o.skipToInput = std::atoi(next().c_str());
        else if (a == "--particle-every") o.particleEvery = std::max(1, std::atoi(next().c_str()));
        else if (a == "--pages") o.pages = std::stoull(next());
        else if (a == "--pace") o.pace = true;
        else if (a == "--settle") o.settle = std::stoull(next());
        else if (a == "--saves") o.saveDir = next();
        else if (a == "--mix") o.mix = true;
        else if (a == "--sounds") o.sounds = true;
        else if (a == "--smooth") o.smooth = true;
        else if (a == "--touch") o.touch = true;
        else if (a == "--memory") o.memory = std::stoull(next());
        else if (a == "--slow") o.slow = std::stod(next());
        else if (a == "--lose-context") o.loseContext = std::stoull(next());
        else if (a == "--lose-awake") o.loseAwake = true;
        else if (a == "--lose-every") o.loseEvery = std::stoull(next());  // from --lose-context on, or the start
        else if (a == "--between") o.between = std::atoi(next().c_str());
        else if (a == "--fallback-font") o.fallbackFont = next();
        else if (a == "--no-bundled-fonts") o.noBundledFonts = true;
        else if (a == "--font-dir") o.fontDirs.push_back(next());
        else if (a == "--fes") o.fes = next();
        else if (a == "--lang") o.language = next();
        else if (a == "--answer") o.answers.push_back(next());
        else if (a == "--var") {
            std::string v = next();
            if (auto eq = v.find('='); eq != std::string::npos) o.vars.emplace_back(std::atoi(v.c_str()), std::atoi(v.c_str() + eq + 1));
        } else if (a == "--conf") {
            std::string v = next();
            if (auto eq = v.find('='); eq != std::string::npos) o.conf.emplace_back(v.substr(0, eq), std::atoi(v.c_str() + eq + 1));
        }
        else if (a == "--click" || a == "--rclick" || a == "--press" || a == "--move" || a == "--release") {
            // --press / --move / --release frame:x,y: the left button's parts, for drags.
            std::string v = next();
            Options::Click c{};
            c.button = a == "--click" ? 1 : a == "--rclick" ? 3 : a == "--press" ? -4 : a == "--move" ? -5 : -6;
            unsigned long long f = 0;
            if (std::sscanf(v.c_str(), "%llu:%f,%f", &f, &c.x, &c.y) == 3) {
                c.frame = f;
                o.clicks.push_back(c);
            }
        } else if (a == "--wheel") {
            std::string v = next();
            Options::Click c{};
            c.button = -1;
            unsigned long long f = 0;
            if (std::sscanf(v.c_str(), "%llu:%i", &f, &c.vk) == 2) {
                c.frame = f;
                o.clicks.push_back(c);
            }
        } else if (a == "--suspend" || a == "--set-lang") {
            // --suspend <frame>: into the background and back, as Android does; --set-lang <frame>:<index>: the app's menu.
            std::string v = next();
            Options::Click c{};
            c.button = a == "--suspend" ? -9 : -10;
            unsigned long long f = 0;
            if (std::sscanf(v.c_str(), "%llu:%i", &f, &c.vk) >= 1) {
                c.frame = f;
                o.clicks.push_back(c);
            }
        } else if (a == "--blur" || a == "--focus") {
            Options::Click c{};
            c.button = a == "--blur" ? -7 : -8;
            c.frame = std::stoull(next());
            o.clicks.push_back(c);
        } else if (a == "--key" || a == "--keydown" || a == "--keyup") {
            std::string v = next();
            Options::Click c{};
            c.button = a == "--key" ? 0 : a == "--keydown" ? -2 : -3;
            unsigned long long f = 0;
            if (std::sscanf(v.c_str(), "%llu:%i", &f, &c.vk) == 2) {
                c.frame = f;
                o.clicks.push_back(c);
            }
        }
        else if (o.gameDir.empty()) o.gameDir = a;
        else o.scene = a;
    }
    return !o.gameDir.empty();
}

std::string defaultSaveDir(const std::string& gameDir) {
    namespace fs = std::filesystem;
    fs::path base;
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) base = xdg;
    else if (const char* home = std::getenv("HOME")) base = fs::path(home) / ".local" / "share";
    else return {};
    fs::path game = fs::path(gameDir).lexically_normal();
    if (game.filename().empty()) game = game.parent_path();
    return (base / "nyanroid" / game.filename()).string();
}

void savePng(const std::string& path, int w, int h) {
    std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    // GL's rows start at the bottom. Turned over here, not with stbi_flip_vertically_on_write: that
    // switch is global and would turn over every PNG the games write after it (save thumbnails).
    const size_t row = static_cast<size_t>(w) * 4;
    for (int y = 0; y < h / 2; ++y) {
        std::swap_ranges(px.begin() + static_cast<ptrdiff_t>(y * row), px.begin() + static_cast<ptrdiff_t>((y + 1) * row),
                         px.begin() + static_cast<ptrdiff_t>((h - 1 - y) * row));
    }
    stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4);
}

// The refresh period of the display the window is on, in seconds; 0 if the system does not say.
double displayPeriod(SDL_Window* window) {
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    if (!mode) return 0;
    if (mode->refresh_rate_numerator > 0 && mode->refresh_rate_denominator > 0) {
        return static_cast<double>(mode->refresh_rate_denominator) / mode->refresh_rate_numerator;
    }
    return mode->refresh_rate > 1 ? 1.0 / static_cast<double>(mode->refresh_rate) : 0;
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    if (!parseArgs(argc, argv, opt)) {
        std::fprintf(stderr, "usage: nyan-desktop <game-dir> [scene] [--auto] [--smooth] [--capture dir --every N --frames N [--between K]]\n");
        return 2;
    }
    bool capture = !opt.captureDir.empty();

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_WindowFlags flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (capture) flags |= SDL_WINDOW_HIDDEN;
    SDL_Window* window = SDL_CreateWindow("Nyanroid", 1024, 576, flags);
    if (!window) {
        std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GLContext ctx = SDL_GL_CreateContext(window);
    if (!ctx) {
        std::fprintf(stderr, "SDL_GL_CreateContext: %s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetSwapInterval(capture ? 0 : 1);
    std::printf("GL: %s / %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

    audio::Mixer mixer(48000);
    std::unique_ptr<render::Session> session;
    try {
        render::Session::Options so;
        // Fonts in the project's fonts/ folder (none in the public source): searched by name. A face
        // no folder has falls back to MS Gothic by name, else to the system's Japanese font (the
        // games are made for Japanese Windows), else to a Latin one.
        so.fontDirectories = opt.fontDirs;
        if (!opt.noBundledFonts) so.fontDirectories.push_back(NYAN_BUNDLED_FONT_DIR);
        if (!opt.fallbackFont.empty()) {
            if (auto f = FdFile::open(opt.fallbackFont)) so.fallbackFont = f->readAll();
        }
        for (const char* path : {"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                                 "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
                                 "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
                                 "/usr/share/fonts/OTF/NotoSansCJK-Regular.ttc",
                                 "/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf",
                                 "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"}) {
            if (!so.fallbackFont.empty()) break;
            if (auto f = FdFile::open(path)) {
                so.fallbackFont = f->readAll();
                break;
            }
        }
        so.saveDirectory = opt.saveDir.empty() ? defaultSaveDir(opt.gameDir) : opt.saveDir;
        // Archive seeds found from the names (a protected exe's): ~/.local/share/nyanroid, or the
        // --saves folder (a test run's).
        if (!so.saveDirectory.empty()) {
            cs2::setKifSeedCacheDirectory(opt.saveDir.empty() ? std::filesystem::path(so.saveDirectory).parent_path().string()
                                                              : opt.saveDir);
        }
        // User-supplied fonts (e.g. Windows system fonts a game names): ~/.local/share/nyanroid/fonts
        if (const char* home = std::getenv("HOME")) {
            so.fontDirectories.push_back(std::string(home) + "/.local/share/nyanroid/fonts");
        }
        session = render::createSession(std::make_unique<DirectoryGameFolder>(opt.gameDir), capture && !opt.mix ? nullptr : &mixer,
                                        std::move(so));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    // The CatSystem2 development options reach into the game itself.
    auto* catSystem2 =
        session->engine() == Engine::CatSystem2 ? static_cast<render::GameSession*>(session.get()) : nullptr;
    // White Album 2: a scene argument starts the story at that script; --skip-to skips (unread text
    // too) until that message line of it or a choice.
    if (session->engine() == Engine::WA2 && !opt.scene.empty()) {
        auto& wa2 = render::wa2Game(*session);
        wa2.startStory(opt.scene);
        opt.scene.clear();
        if (opt.skipTo) {
            wa2.modes.skip = wa2.modes.skipUnread = true;
            while (wa2.storyRunning() && wa2.currentLine < static_cast<int>(opt.skipTo) && !wa2.choiceShown) session->step();
            wa2.modes.skip = wa2.modes.skipUnread = false;
            std::printf("skipped to line %d at frame %llu\n", wa2.currentLine, static_cast<unsigned long long>(wa2.frame()));
            opt.skipTo = 0;
        }
    }
    // Innocent Grey: a scene argument starts that script as the title's new game does (".s" added if it has no
    // extension), so captures can begin in the story (the boot shows nothing until the menus exist).
    if (session->engine() == Engine::InnocentGrey && !opt.scene.empty()) {
        std::string name = opt.scene;
        if (name.find('.') == std::string::npos) name += ".s";
        render::igGame(*session).startScript(name);
        opt.scene.clear();
    }
    // Luca System: a scene argument is the script to play once the title is open, with :<place> from that command on.
    if (session->engine() == Engine::Luca && !opt.scene.empty()) {
        const size_t colon = opt.scene.find(':');
        const int place = colon == std::string::npos ? 0 : std::atoi(opt.scene.c_str() + colon + 1);
        if (!render::lucaStartScript(*session, opt.scene.substr(0, colon), place)) std::fprintf(stderr, "no script %s\n", opt.scene.c_str());
        for (const auto& [variable, value] : opt.vars) render::lucaSetVariable(*session, variable, value);
        opt.vars.clear();
        opt.scene.clear();
    }
    // Its --lang is the language's place in the game's list, from 0.
    if (session->engine() == Engine::Luca && !opt.language.empty()) {
        session->setLanguage(std::atoi(opt.language.c_str()));
        opt.language.clear();
    }
    if (!catSystem2 &&
        (!opt.scene.empty() || !opt.conf.empty() || !opt.vars.empty() || !opt.language.empty() || !opt.fes.empty() ||
         opt.skipTo)) {
        std::fprintf(stderr, "a scene, --conf, --var, --lang, --fes and --skip-to are for CatSystem2 games: ignored\n");
    }
    if (catSystem2) {
        auto& game = catSystem2->game();
        for (const auto& [k, v] : opt.conf) game.config_store()[k] = v;
        for (const auto& [n, v] : opt.vars) game.vars().set(n, v);
        if (!opt.language.empty()) {
            const auto& langs = game.languages();
            auto it = std::find_if(langs.begin(), langs.end(), [&](const auto& l) { return l.prefix == opt.language; });
            if (it == langs.end()) std::fprintf(stderr, "language %s not offered by this game\n", opt.language.c_str());
            else game.setLanguage(static_cast<int32_t>(it - langs.begin()));
        }
    }
    std::printf("%s (%dx%d)\n", session->title().c_str(), session->screenWidth(), session->screenHeight());
    std::string title = "Nyanroid - " + session->title();
    SDL_SetWindowTitle(window, title.c_str());
    int capW = session->screenWidth(), capH = session->screenHeight();
    if (!capture) SDL_SetWindowSize(window, capW, capH);
    // Innocent Grey: FLOWERS.exe's WinMain (render/ig_session.hpp, ig/host.hpp). Not for captures, which run several
    // at once and offscreen.
    const bool flowers = session->engine() == Engine::InnocentGrey && !capture;
    if (flowers) {
        if (std::optional<ig::ExeStartup> start = render::igExeStartup(*session)) {
            // A second instance brings the first window forward and returns (the mutex test).
            if (!render::igFirstInstance(start->mutexName)) {
                std::fprintf(stderr, "%s is already running\n", session->title().c_str());
                return 0;
            }
            // The small-display warning and the smaller client, then a fixed-size window of that client, centred.
            const SDL_DisplayMode* mode = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
            if (mode && ig::shrinkForDisplay(*start, mode->w, mode->h)) {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, start->warningCaption.c_str(), start->warningText.c_str(),
                                         nullptr);
            }
            SDL_SetWindowSize(window, start->clientWidth, start->clientHeight);
        }
        SDL_SetWindowResizable(window, false);
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        // The close button goes to the game (SDL_EVENT_WINDOW_CLOSE_REQUESTED below), not straight to SDL_EVENT_QUIT.
        SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    }
    bool flowersFullScreen = false;  // the window's full screen as last asked for the game's window mode
    uint32_t flowersCursor = 0;      // the game's pointer picture shown (Session::Cursor serial; 0 the arrow)
    SDL_Cursor* flowersSdlCursor = nullptr;
    // NYAN_CAPTURE_SCALE=<f>: captures rendered that much larger (a phone's or tablet's resolution).
    if (const char* s = std::getenv("NYAN_CAPTURE_SCALE"); s && capture && std::atof(s) > 0) {
        capW = static_cast<int>(capW * std::atof(s)), capH = static_cast<int>(capH * std::atof(s));
    }

    session->setLog([all = session->engine() == Engine::Luca](const std::string& m) {
        if (all || (!m.starts_with("unhandled") && !m.starts_with("missing"))) std::printf("%s\n", m.c_str());
    });
    if (catSystem2) {
        if (!opt.scene.empty()) {
            catSystem2->game().playScene(opt.scene);
            // Again after the flow's #START, which playScene runs and which sets variables too.
            for (const auto& [n, v] : opt.vars) catSystem2->game().vars().set(n, v);
        }
        if (!opt.fes.empty()) catSystem2->game().openSystemScreen(opt.fes);
    }
    session->setAuto(opt.autoAdvance);
    if (opt.touch && session->engine() == Engine::Luca) render::lucaSetPointer(*session, render::LucaPointer::Finger);
    if (opt.sounds && session->engine() == Engine::Luca) {
        render::lucaOnSound(*session, [&session](const std::string& line) {
            std::printf("%llu: %s\n", static_cast<unsigned long long>(session->frameNumber()), line.c_str());
        });
    }
    if (opt.smooth) {
        if (session->supportsSmoothMotion()) {
            session->setSmoothMotion(true);
            std::printf("smooth motion on\n");
        } else {
            std::fprintf(stderr, "--smooth: this game's engine has no smooth motion: ignored\n");
        }
    }
    if (opt.between && (!capture || opt.between < 2)) {
        std::fprintf(stderr, "--between is for captures (--capture), with K >= 2: ignored\n");
        opt.between = 0;
    } else if (opt.between && !session->smoothMotion()) {
        std::fprintf(stderr, "--between without smooth motion (--smooth): the pictures between are the frame itself\n");
    }
    if (catSystem2) catSystem2->game().player().setParticleEvery(opt.particleEvery);
    if (catSystem2 && opt.skipToInput >= 0) {
        // Skip quickly until the starting scene waits at that input (the PC harness counts pages
        // the same way: sscript's input index), then wait there: captures and --click go on.
        auto& player = catSystem2->game().player();
        const std::string start = player.sceneName();
        // Force skip can pass an input within one step, so it stops a few inputs short; from there
        // each input seen waiting below the target is clicked, one at a time.
        auto waitingAt = [&]() {
            return player.sceneName() == start && player.state() == cs2::ScenePlayer::State::Input ? player.inputIndex() : -1;
        };
        session->setForceSkip(true);
        const int32_t fastUntil = std::getenv("NYAN_SKIP_FAST_UNTIL") ? std::atoi(std::getenv("NYAN_SKIP_FAST_UNTIL")) : opt.skipToInput - 4;
        while (player.state() != cs2::ScenePlayer::State::Ended && waitingAt() < fastUntil) {
            session->step();
            if (player.state() == cs2::ScenePlayer::State::Choice) player.choose(0);
        }
        session->setForceSkip(false);
        for (uint64_t n = 0; player.state() != cs2::ScenePlayer::State::Ended && waitingAt() < opt.skipToInput && n < 200000; ++n) {
            if (waitingAt() >= 0 && n % 4 == 0) {
                session->pointerMove(640, 400);
                session->mouseButton(1, true, 640, 400);
                session->mouseButton(1, false, 640, 400);
            }
            session->step();
            if (player.state() == cs2::ScenePlayer::State::Choice) player.choose(0);
        }
        for (auto& c : opt.clicks) c.frame += session->frameNumber();  // relative to the skip's end
        std::printf("skipped to %s input %d at frame %llu\n", player.sceneName().c_str(), player.inputIndex(),
                    static_cast<unsigned long long>(player.framesRun()));
    }
    if (catSystem2 && opt.skipTo) {
        // Skip quickly to the requested line, then continue normally (captures start from there).
        auto& player = catSystem2->game().player();
        session->setForceSkip(true);
        // Lines count in the starting scene: the scenes it calls (`call sub_getattm2`) have their own.
        const std::string start = player.sceneName();
        while ((player.sceneName() != start || player.lineIndex() < opt.skipTo) &&
               player.state() != cs2::ScenePlayer::State::Ended) {
            session->step();
            if (opt.mix) {  // a frame's worth of sound, so sounds end and fades run in time
                static std::vector<float> silent(48000 / 60 * 2);
                mixer.render(silent.data(), 48000 / 60);
            }
            if (player.state() == cs2::ScenePlayer::State::Choice) player.choose(0);
        }
        session->setForceSkip(false);
        std::printf("skipped to %s:%zu at frame %llu\n", player.sceneName().c_str(), player.lineIndex(),
                    static_cast<unsigned long long>(player.framesRun()));
        if (std::getenv("NYAN_STAGE_TRACE")) {
            for (const auto& [n, p] : player.stage().planes) {
                std::printf("  plane %d: visible %d alpha %d pos %d,%d\n", n, p.visible, p.alpha.value(player.frame()),
                            p.x.value(player.frame()), p.y.value(player.frame()));
            }
            for (size_t l = 0; l < cs2::kLayerCount; ++l) {
                for (const auto& [i, img] : player.stage().layers[l]) {
                    std::printf("  layer %s %d: %s at %d,%d scale %d alpha %d visible %d plane %d\n",
                                cs2::toString(static_cast<cs2::Layer>(l)), i, img.spec.c_str(), img.x.value(player.frame()),
                                img.y.value(player.frame()), img.scaleX.value(player.frame()), img.alpha.value(player.frame()),
                                img.visible, img.plane);
                }
            }
            for (const auto& [n, p] : player.stage().planes) {
                std::printf("  plane %d: pos %d,%d base %d,%d alpha %d visible %d scale %.2f,%.2f rot %.1f/%.1f/%.1f size %dx%d fill %d motions %zu shape '%s' vram %d,%d\n",
                            n, p.x.value(player.frame()), p.y.value(player.frame()), p.baseX, p.baseY,
                            p.alpha.value(player.frame()), p.visible, p.scaleX, p.scaleY, p.rotX, p.rotY, p.rotation,
                            p.width, p.height, p.fill, p.motions.size(), p.shape.c_str(), p.vramX, p.vramY);
            }
        }
    }

    GLuint capFbo = 0, capTex = 0;
    // --between: the pictures between frames have a target of their own, so that the frame's target
    // still holds the frame for the captures that read it afterwards (--pages).
    GLuint betweenFbo = 0, betweenTex = 0;
    const auto makeTarget = [&](GLuint& fbo, GLuint& tex) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, capW, capH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    };
    if (capture) {
        std::filesystem::create_directories(opt.captureDir);
        if (opt.between) makeTarget(betweenFbo, betweenTex);
        makeTarget(capFbo, capTex);  // last, so that it stays bound as before
    }
    std::unique_ptr<PulseOutput> audioOut;
    if (!capture) audioOut = std::make_unique<PulseOutput>(mixer);

    // Luca System: a frame for every picture of the display, and the pointer as the game has it.
    const bool luca = session->engine() == Engine::Luca && !capture;
    bool lucaCursorShown = true;
    const auto lucaRate = [&] {
        const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
        if (luca && mode && mode->refresh_rate > 0) render::lucaSetRefreshRate(*session, mode->refresh_rate);
    };
    if (luca) session->setSmoothMotion(true);
    lucaRate();

    bool running = true;
    uint64_t shots = 0;
    float mouseX = 0, mouseY = 0;
    uint32_t dialogSerial = 0;
    std::string pageKey;    // --pages: the input waited at, and when its message was shown
    uint64_t pageFrame = 0;
    bool pageDone = false;  // captured and clicked; the next page is a new key
    uint64_t pagesSaved = 0;
    uint64_t dialogFrame = 0;
    size_t nextAnswer = 0;
    // A line of text the game asks for, at the screen: typed blind into the window's title. Return or a click takes it, Escape
    // leaves the text as it was.
    bool typing = false;
    std::string typed;
    const auto typedShown = [&] { SDL_SetWindowTitle(window, (title + ": " + typed + "_").c_str()); };
    const auto typedDone = [&](bool ok) {
        typing = false;
        SDL_StopTextInput(window);
        SDL_SetWindowTitle(window, title.c_str());
        session->answerDialog(ok, typed);
    };
    // The display's rate, which the pictures' pace is taken from: asked again when the window is on another display or the
    // display changes its mode.
    session->setDisplayPeriod(displayPeriod(window));
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            float density = SDL_GetWindowPixelDensity(window);
            switch (ev.type) {
            case SDL_EVENT_QUIT: running = false; break;
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
                session->setDisplayPeriod(displayPeriod(window));
                lucaRate();
                break;
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                // FLOWERS.exe: WM_CLOSE -> Exit -> the quit dialog; a window that does not answer is ended.
                if (flowers && render::igCloseWindow(*session)) running = false;
                break;
            case SDL_EVENT_MOUSE_MOTION:
                mouseX = ev.motion.x * density;
                mouseY = ev.motion.y * density;
                session->pointerMove(mouseX, mouseY);
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP: {
                if (typing && ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    typedDone(true);
                    break;
                }
                int button = ev.button.button == SDL_BUTTON_LEFT ? 1 : ev.button.button == SDL_BUTTON_RIGHT ? 3 : 0;
                if (button) {
                    session->mouseButton(button, ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN, ev.button.x * density,
                                         ev.button.y * density);
                }
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL:
                if (ev.wheel.y != 0) session->wheel(ev.wheel.y > 0 ? 1 : -1);
                break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                if (!capture) session->windowActive(ev.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
                break;
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP: {
                bool down = ev.type == SDL_EVENT_KEY_DOWN;
                SDL_Keycode k = ev.key.key;
                if (typing && down) {
                    if (k == SDLK_RETURN || k == SDLK_KP_ENTER) typedDone(true);
                    else if (k == SDLK_ESCAPE) typedDone(false);
                    else if (k == SDLK_BACKSPACE && !typed.empty()) {
                        while (typed.size() > 1 && (static_cast<unsigned char>(typed.back()) & 0xc0) == 0x80) typed.pop_back();
                        typed.pop_back();
                        typedShown();
                    }
                    break;
                }
                if (down && k == SDLK_F11) {
                    // Flowers: the game's own switch (Alt+Enter's), which the window then follows.
                    if (flowers) render::igToggleWindowMode(*session);
                    else SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
                    break;
                }
                if (down && ev.key.repeat && k != SDLK_RETURN) break;
                if (int vk = virtualKey(k)) session->key(vk, down);
                break;
            }
            case SDL_EVENT_TEXT_INPUT:
                if (typing) {
                    typed += ev.text.text;
                    typedShown();
                }
                break;
            default: break;
            }
        }

        // Dialogs the game opens (a window of their own on PC): answered from --answer after
        // half a second, so captures show the screen behind them. Text without a prepared answer is typed.
        if (auto d = session->dialog()) {
            if (d->serial != dialogSerial) {
                dialogSerial = d->serial;
                dialogFrame = session->frameNumber();
                if (d->input) std::printf("dialog: input \"%s\" [%s] max %d%s\n", d->title.c_str(), d->value.c_str(), d->maxChars, d->cancel ? "" : " no cancel");
                else std::printf("dialog: message %d \"%s\" %s\n", d->type, d->title.c_str(), d->message.c_str());
                if (d->input && !capture && nextAnswer >= opt.answers.size()) {
                    typing = true;
                    typed = d->value;
                    SDL_StartTextInput(window);
                    typedShown();
                }
            } else if (!typing && session->frameNumber() >= dialogFrame + 30) {
                std::string a = nextAnswer < opt.answers.size() ? opt.answers[nextAnswer++] : "ok";
                bool ok = !a.starts_with("no");
                std::string text = a.size() > 3 && a[2] == ':' ? a.substr(3) : d->value;
                std::printf("dialog answered: %s %s\n", ok ? "ok" : "no", d->input ? text.c_str() : "");
                session->answerDialog(ok, text);
            }
        }

        if (capture) {
            for (const auto& c : opt.clicks) {
                if (c.frame == session->frameNumber()) {
                    // Capture target is the virtual size, so virtual == framebuffer pixels.
                    if (c.button == -7 || c.button == -8) {
                        session->windowActive(c.button == -8);
                    } else if (c.button == -9) {
                        session->suspend();
                    } else if (c.button == -10) {
                        session->setLanguage(c.vk);
                    } else if (c.button == -2 || c.button == -3) {
                        session->key(c.vk, c.button == -2);
                    } else if (c.button == -1) {
                        session->wheel(c.vk);
                    } else if (c.button == 0) {
                        session->key(c.vk, true);
                        session->key(c.vk, false);
                    } else if (c.button <= -4) {
                        session->pointerMove(c.x, c.y);
                        if (c.button != -5) session->mouseButton(1, c.button == -4, c.x, c.y);
                    } else {
                        session->pointerMove(c.x, c.y);
                        session->mouseButton(c.button, true, c.x, c.y);
                        session->mouseButton(c.button, false, c.x, c.y);
                    }
                }
            }
            if (opt.pace) {  // not faster than the game, so threads that load ahead have their usual time
                static auto next = std::chrono::steady_clock::now();
                std::this_thread::sleep_until(next);
                next = std::max(next, std::chrono::steady_clock::now() - std::chrono::milliseconds(17)) + std::chrono::microseconds(16667);
            }
            const uint64_t at = session->frameNumber();
            if ((opt.loseContext && opt.loseContext == at) || (opt.loseEvery && at > opt.loseContext && at % opt.loseEvery == 0)) {
                if (!opt.loseAwake) session->suspend();  // as the app does before it goes to the background
                SDL_GL_DestroyContext(ctx);
                ctx = SDL_GL_CreateContext(window);
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                session->step();  // makes its own pictures before anybody else makes one
                makeTarget(capFbo, capTex);
            } else {
                session->step();
            }
            if (opt.mix) {
                static std::vector<float> silent(48000 / 60 * 2);
                mixer.render(silent.data(), 48000 / 60);
            }
            // Unattended runs take the first choice; otherwise choices wait for a (scripted) click.
            if (catSystem2 && (opt.autoAdvance || opt.pages)) {
                auto& player = catSystem2->game().player();
                if (player.state() == cs2::ScenePlayer::State::Choice) player.choose(0);
            }
            uint64_t f = session->frameNumber();
            if (session->engine() == Engine::Luca && opt.slow > 0) {
                render::lucaPacePictures(*session, true);
                const auto [passed, worked, decoding, sending] = render::lucaFrameTime(*session);
                if (passed >= opt.slow)
                    std::printf("frame %llu took %.1f ms, %.1f of work; decoding %.1f, sending %.1f\n", static_cast<unsigned long long>(f), passed, worked, decoding, sending);
            }
            if (session->engine() == Engine::Luca && opt.memory && f % opt.memory == 0)
                std::printf("memory at frame %llu\n%s", static_cast<unsigned long long>(f), render::lucaMemory(*session).c_str());
            session->renderFrame(capW, capH, capFbo);
            // NYAN_CAPTURE_FROM=<frame>: frames before it are not saved (a transition frame by frame).
            static const uint64_t captureFrom = std::getenv("NYAN_CAPTURE_FROM") ? std::strtoull(std::getenv("NYAN_CAPTURE_FROM"), nullptr, 10) : 0;
            if (opt.captureEvery && f % opt.captureEvery == 0 && f >= captureFrom) {
                char name[64];
                std::snprintf(name, sizeof(name), "/frame_%07llu.png", static_cast<unsigned long long>(f));
                glBindFramebuffer(GL_FRAMEBUFFER, capFbo);
                savePng(opt.captureDir + name, capW, capH);
                ++shots;
                // --between: the pictures smooth motion shows between this frame and the next.
                for (int i = 1; i < opt.between; ++i) {
                    session->renderBetween(capW, capH, static_cast<float>(i) / static_cast<float>(opt.between), betweenFbo);
                    std::snprintf(name, sizeof(name), "/frame_%07llu_b%d.png", static_cast<unsigned long long>(f), i);
                    glBindFramebuffer(GL_FRAMEBUFFER, betweenFbo);
                    savePng(opt.captureDir + name, capW, capH);
                }
            }
            if (catSystem2 && opt.pages) {
                auto& player = catSystem2->game().player();
                if (!player.inputReady()) {
                    pageKey.clear();
                    pageDone = false;
                } else {
                    char key[96];
                    std::snprintf(key, sizeof(key), "%s_%04d", player.sceneName().c_str(), player.inputIndex());
                    if (key != pageKey) {
                        pageKey = key;
                        pageFrame = f;
                        pageDone = false;
                    } else if (!pageDone && f >= pageFrame + opt.settle) {
                        std::string path = opt.captureDir + "/" + pageKey + ".png";
                        for (int n = 2; std::filesystem::exists(path); ++n) {
                            path = opt.captureDir + "/" + pageKey + "-" + std::to_string(n) + ".png";
                        }
                        glBindFramebuffer(GL_FRAMEBUFFER, capFbo);
                        savePng(path, capW, capH);
                        std::printf("page %s at frame %llu\n", pageKey.c_str(), static_cast<unsigned long long>(f));
                        pageDone = true;
                        // The PC harness clicks at 640,400 of 1280x720: above the message window.
                        float x = capW * 0.5f, y = capH * 400.0f / 720.0f;
                        session->pointerMove(x, y);
                        session->mouseButton(1, true, x, y);
                        session->mouseButton(1, false, x, y);
                        if (++pagesSaved >= opt.pages) running = false;
                    }
                }
            }
            if (opt.maxFrames && f >= opt.maxFrames) running = false;
            if (session->quitRequested()) {
                std::printf("game quit at frame %llu\n", static_cast<unsigned long long>(f));
                running = false;
            }
        } else {
            int w, h;
            SDL_GetWindowSizeInPixels(window, &w, &h);
            // NYAN_PACE=1: each refresh as Android's debug.nyan.pace has it (the swap's return for the time shown).
            static const bool pace = std::getenv("NYAN_PACE") != nullptr;
            const Uint64 called = pace ? SDL_GetTicksNS() : 0;
            session->frame(w, h);
            const Uint64 drawn = pace ? SDL_GetTicksNS() : 0;
            SDL_GL_SwapWindow(window);
            if (pace) {
                static Uint64 id = 0;
                const Uint64 shown = SDL_GetTicksNS();
                std::fprintf(stderr, "nyanpace: %llu,%llu,%llu,%.4f,%llu,%llu\n", static_cast<unsigned long long>(id++),
                             static_cast<unsigned long long>(called), static_cast<unsigned long long>(drawn),
                             session->shownFrame(), static_cast<unsigned long long>(shown),
                             static_cast<unsigned long long>(shown));
            }
            if (session->quitRequested()) running = false;
            if (luca) {
                if (auto warp = render::lucaTakePointerWarp(*session)) {
                    const float density = SDL_GetWindowPixelDensity(window);
                    SDL_WarpMouseInWindow(window, static_cast<float>(warp->first) / density, static_cast<float>(warp->second) / density);
                }
                if (render::lucaCursorHidden(*session) == lucaCursorShown) {
                    lucaCursorShown = !lucaCursorShown;
                    if (lucaCursorShown) SDL_ShowCursor();
                    else SDL_HideCursor();
                }
            }
            if (flowers) {
                // The window mode the game's frame applied (NotifyFrameBuffer): full screen or the window.
                const bool fs = render::igFullScreen(*session);
                if (fs != flowersFullScreen) {
                    flowersFullScreen = fs;
                    SDL_SetWindowFullscreen(window, fs);
                }
                // MoveMouseCursor's SetCursorPos.
                if (auto warp = render::igTakePointerWarp(*session)) {
                    const float density = SDL_GetWindowPixelDensity(window);
                    SDL_WarpMouseInWindow(window, static_cast<float>(warp->first) / density,
                                          static_cast<float>(warp->second) / density);
                }
                // SetMouseCursor's class cursor (FLOWERS.exe's), or the arrow.
                const render::Session::Cursor* c = session->cursor();
                const uint32_t serial = c ? c->serial : 0;
                if (serial != flowersCursor) {
                    flowersCursor = serial;
                    SDL_Cursor* made = nullptr;
                    if (c) {
                        if (SDL_Surface* sf = SDL_CreateSurfaceFrom(c->width, c->height, SDL_PIXELFORMAT_ARGB8888,
                                                                    const_cast<uint32_t*>(c->argb.data()), c->width * 4)) {
                            made = SDL_CreateColorCursor(sf, c->hotX, c->hotY);
                            SDL_DestroySurface(sf);
                        }
                    }
                    SDL_SetCursor(made ? made : SDL_GetDefaultCursor());
                    if (flowersSdlCursor) SDL_DestroyCursor(flowersSdlCursor);
                    flowersSdlCursor = made;
                }
            }
        }
    }
    if (capture) std::printf("captured %llu frames\n", static_cast<unsigned long long>(shots));

    session.reset();
    audioOut.reset();
    if (flowersSdlCursor) {
        SDL_SetCursor(SDL_GetDefaultCursor());
        SDL_DestroyCursor(flowersSdlCursor);
    }
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

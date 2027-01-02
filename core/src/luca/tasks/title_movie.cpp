#include "nyan/luca/tasks/title_movie.hpp"

#include <string>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

// The movie's name, which only the exe holds.
uint64_t nameAddress(LucaGame game) {
    switch (game) {
        case LucaGame::Harmonia: return ExeImage::kHere | 0x140485770;
        case LucaGame::Kanon: return 0x14049e288;
        case LucaGame::KousaiToshi: return ExeImage::kHere | 0x14050da74;
        case LucaGame::Cartagra: return 0x14050e990;
        case LucaGame::Lunaria: return 0x14049bf24;
        case LucaGame::SnowGlobe: return ExeImage::kHere | 0x1404ad740;
        case LucaGame::Air: return 0x140496700;
        case LucaGame::Loopers: return 0x140444870;  // Data: among the title's texts. Not checked in LOOPERS.exe
        // TODO SummerPocketsRB.exe: its title's texts have no name of a movie; two stand elsewhere (0x1406e1343, 0x1406e1374).
        default: return 0;
    }
}

}  // namespace

TitleMovie::TitleMovie(Engine& engine, TitleMenu& title) : Task(*engine.tasks), engine_(engine), title_(title) {}

void TitleMovie::main() {
    const LucaExe exe = identifyExe(*engine_.exe);
    const uint64_t name = nameAddress(exe.game);
    if (!exe.knownBuild || name == 0) fail("Luca System: the title's movie isn't known in this build of the exe");

    const auto wait = [this](Fader<int>& fade) {
        for (;;) {
            fade.look(engine_.motion, engine_.motionRules);
            if (!fade.busy()) return;
            Fiber::yield();
        }
    };
    Fader<int>& black = engine_.app().blackUnderMenus();
    black.put(255);
    black.rise(60);
    engine_.scriptSounds().stopMusic(50, false);
    wait(black);

    title_.shown = false;
    title_.capturedStep.reset();
    TitleLook::colourFadeOff(black);
    Screen& screen = engine_.screen();
    screen.showPicture(TitleLook::kBlack, 0);
    screen.forgetOldPicture();
    screen.keepOldPicture(true, false);
    engine_.script().setVariable(EngineVar{30023}, 0);
    Movie& movie = engine_.movie();
    movie.play(engine_.exe->string(name));  // nothing in a fast run
    while (movie.startedWithParents()) Fiber::yield();

    screen.showPicture(TitleLook::kBlack, 8);
    while (screen.opening()) Fiber::yield();
    title_.keepPicture();
    title_.shown = true;
    Fader<int>& cover = engine_.app().blackOver();
    cover.put(255);
    cover.fall(60);
    wait(cover);
    title_.used().wasAway = true;
}

}  // namespace nyan::luca

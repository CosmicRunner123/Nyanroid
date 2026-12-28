// What single commands do in the whole engine, on a made-up game: what the records keep and the screen gets, what is asked for
// ahead, what counts as read, how a scenario begins.

#include "check.hpp"
#include "made_game.hpp"

#include "nyan/luca/font_store.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace luca_tests {

using luca::Key;
using luca::LucaGame;
using luca::Op;

namespace {

// A game whose first script is this one, played up to its first message.
struct Scene {
    MadeGame game;
    Assembler code;
    std::unique_ptr<MadePlay> play;

    explicit Scene(LucaGame which) : game(which), code(game.dialect) {}
    void begin() {
        code.end();
        game.script("opening", code);
        play = std::make_unique<MadePlay>(game);
        CHECK(play->toTitle());
        CHECK(play->play(1));
    }
    luca::Engine& engine() { return *play->engine; }
    luca::Context& context() { return engine().script().context(); }
};

// NEGA: the records keep the lowest bit of its number, what is on the screen gets all of it.
void negativeTests(LucaGame which) {
    if (luca::ScriptDialect::forGame(which).command(Op::NEGA) < 0) return;
    Scene s(which);
    s.code.picture(0, 0, 700);
    s.code.draw(0);
    s.code.message("A picture.");
    s.code.add(Op::NEGA, Out().u8(0).u8(0).u8(2));
    s.code.add(Op::NEGA, Out().u8(-1).u8(0).u8(2));
    s.code.message("As it was, the records say.");
    s.code.add(Op::NEGA, Out().u8(0).u8(0).u8(3));
    s.code.message("Turned round.");
    s.begin();
    CHECK(s.play->goOn());
    CHECK(s.play->messageShown());
    CHECK(!s.context().records.picture(0, 0).negative);
    CHECK(s.context().records.picture(0, 0).newNegative == 2);
    CHECK(s.engine().screen().picture(0, 0).asked.negative == 2 || s.engine().screen().picture(0, 0).negative);
    CHECK(s.play->goOn());
    CHECK(s.play->messageShown());
    CHECK(s.context().records.picture(0, 0).negative);
}

// VOICE looks for the next voices and asks for them: numbers from 32768 on are none below 0.
void voiceAheadTests(LucaGame which) {
    Scene s(which);
    if (s.game.dialect.command(Op::VOICE) < 0) return;
    s.game.files[which == LucaGame::LittleBusters ? "files/VOICE0.PAK" : "files/voice/VOICE.PAK"] = madeRow(1, 40010, madeSound(1000));
    s.code.message("Before.");
    s.code.add(Op::VOICE, Out().i16(3));
    s.code.wait(600);
    s.code.message("The next one speaks.", 40000);
    s.begin();
    CHECK(s.play->messageShown());
    // Reading ahead for the story asks for it, too: not here.
    s.play->eachFrame = [&] { s.engine().script().readAhead.started = false; };
    s.engine().loader->dropUnused();
    CHECK(!s.engine().loader->loaded(luca::FileKind::Voices, 40000));
    s.play->press(Key::Decide);
    s.play->frames(60);
    s.play->eachFrame = nullptr;
    CHECK(s.engine().loader->loaded(luca::FileKind::Voices, 40000));
}

// VIB_PLAY for one frame: CARTAGRA.exe makes four of it.
void vibrationTests(LucaGame which) {
    Scene s(which);
    if (s.game.dialect.command(Op::VIB_PLAY) < 0) return;
    s.code.message("Before.");
    s.code.add(Op::VIB_PLAY, Out().f32(1.0f).i16(1).i16(0).i16(0).i16(0).i16(0));
    s.code.message("After.");
    s.begin();
    int frames = 0;
    s.play->eachFrame = [&] { frames += s.play->host.vibration > 0.0f; };
    CHECK(s.play->goOn());
    s.play->frames(30);
    s.play->eachFrame = nullptr;
    if (s.game.dialect.vibrationMore) CHECK(frames >= 3 && frames <= 5);
    else CHECK(frames <= 2);
}

// STOP ends the quaking of a layer's scale, with what the pad had of it.
void stopTests(LucaGame which) {
    if (which == LucaGame::LittleBusters) return;  // its layers have no quaking scale
    Scene s(which);
    s.code.message("Before.");
    s.begin();
    CHECK(s.play->messageShown());
    luca::Layer& layer = s.engine().screen().layer(0);
    layer.scale.quake = 1.0f;
    layer.scale.vibration = 0.5f;
    layer.asked.stop = 2;
    layer.apply();
    CHECK(layer.scale.quake == 0.0f);
    CHECK(layer.scale.vibration == 0.0f);
}

// A picture is pushed in from above or below: the text over the scene moves with it as the parts do.
void pushTests(LucaGame which) {
    MadeGame game(which);
    MadePlay play(game);
    CHECK(play->fonts->sceneShift != nullptr && play->fonts->sceneShift == play->parts->sceneShiftY);
}

// A DRAW with a text's number: it counts as read two frames after the picture has come, not before.
void readByPictureTests(LucaGame which) {
    Scene s(which);
    s.code.picture(0, 0, 700);
    s.code.draw(0);
    s.code.message("The one before.");
    s.code.picture(0, 0, 701);
    s.code.add(Op::DRAW, Out().i16(30).i16(-1), 1);
    s.code.wait(600);
    s.begin();
    CHECK(s.play->messageShown());
    const luca::ReadFlags& flags = s.engine().scriptMachine().readFlags;
    s.play->press(Key::Decide);
    CHECK(s.play->until([&] { return s.engine().screen().transition.running; }));
    CHECK(!flags.isRead(1, 1));
    CHECK(s.play->until([&] { return !s.engine().screen().transition.running; }));
    CHECK(!flags.isRead(1, 1));
    s.play->frames(4);
    CHECK(flags.isRead(1, 1));
}

// INIT while a task lets the scene go for the records alone.
void recordsOnlyTests(LucaGame which) {
    Scene s(which);
    s.code.picture(0, 0, 700);
    s.code.draw(0);
    s.code.message("A picture.");
    s.begin();
    CHECK(s.play->messageShown());
    luca::Context& c = s.context();
    luca::Script& script = s.engine().script();
    c.recordsOnly = true;
    script.commands().initPictures(c, 0, -1);
    c.recordsOnly = false;
    CHECK(c.records.picture(0, 0).picture == 0);
    CHECK(!s.engine().screen().picture(0, 0).asked.init);
    script.commands().initPictures(c, 0, -1);
    CHECK(s.engine().screen().picture(0, 0).asked.init);
}

// A scenario of the title's puts its colour over everything first; not in CARTAGRA.exe, for colour 0 (and
// SummerPocketsRB.exe, which goes by the same rules).
void coverTests(LucaGame which) {
    MadeGame game(which);
    MadePlay play(game);
    CHECK(play.toTitle());
    CHECK(play->playScript(1, 0));
    play->script().openingAsked = 1;
    play->script().startColour = 0;
    bool covered = false;
    play.eachFrame = [&] { covered = covered || play->app().blackOver().state == luca::Fader<int>::Rising; };
    CHECK(play.messageShown());
    play.eachFrame = nullptr;
    CHECK(covered == (which != LucaGame::Cartagra && which != LucaGame::SummerPocketsRB));
}

// The title's first entry.
void newGameTests(LucaGame which) {
    MadeGame game(which);
    MadePlay play(game);
    CHECK(play.toTitle());
    CHECK(play.newGame());
    CHECK(play->script().context().scriptNumber() == 1);
    CHECK(play.playToEnd());
    // And once more, with the title's own files let go in between.
    CHECK(play.newGame());
    CHECK(play.noFaults(nameOf(which) + ", a new game"));
}

// The jobs that read the saves' headers, held by a menu, go on when a scenario begins.
void saveJobsTests(LucaGame which) {
    MadeGame game(which);
    MadePlay play(game);
    CHECK(play.toTitle());
    play->saveDataMan().holdJobs();
    CHECK(play.play(1));
    CHECK(play.messageShown());
    CHECK(play->saveDataMan().jobsRun());
}

// With variable 30025 the scene fades away over the film that has begun; else the film covers it at once.
void sceneOverFilmTests(LucaGame which) {
    const bool knows = which == LucaGame::Cartagra || which == LucaGame::SummerPocketsRB;
    CHECK(static_cast<bool>(luca::systemMenuRulesFor(which).noTitleVariable) == knows);
    if (!knows) return;
    for (const int milliseconds : {0, 3000}) {
        Scene s(which);
        s.code.picture(0, 0, 700);
        s.code.draw(0);
        s.code.message("A picture.");
        s.code.add(Op::CLOSE_WINDOW);
        s.code.wait(40);  // the key that closes the message shortens nothing any more
        s.code.add(Op::INIT, Out().u8(0).u8(-1));
        s.code.set(30025, milliseconds);
        s.code.add(Op::MOVIE, Out().text("film"));
        s.code.message("Behind the film.");
        s.begin();
        CHECK(s.play->goOn());
        int with = 0, without = 0;  // frames of the film in which the render with the scene is drawn
        CHECK(s.play->until([&] {
            if (!s.engine().movie().shown()) return with + without != 0;
            bool there = false;
            for (const luca::DrawPass& pass : s.play->host.passes) {
                if (pass.target != 0) continue;
                for (const luca::DrawCommand& one : pass.commands) {
                    for (const auto& target : s.play->host.targets) there |= one.texture[0] == target.second.texture.id;
                }
            }
            ++(there ? with : without);
            return false;
        }));
        CHECK((with > 2) == (milliseconds != 0));
        CHECK(s.play->messageShown());
        CHECK(s.engine().script().variable(luca::EngineVar{30025}) == 0);
    }
}

// The time since the last input is the frame clock's, and mouse, keys and fingers all begin it anew.
void lastInputTests(LucaGame which) {
    Scene s(which);
    s.code.message("Nobody touches anything.");
    s.begin();
    CHECK(s.play->messageShown());
    luca::Script& script = s.engine().script();
    const auto quiet = [&] { return script.sinceInput.elapsed(s.engine().clock->now()); };
    const double before = quiet();
    s.play->frames(120);
    CHECK(quiet() - before > 1900.0 && quiet() - before < 2100.0);
    s.play->host.time.now += 60000.0;  // time that the clock drops doesn't count
    s.play->frames(1);
    const double after = quiet();
    s.play->frames(60);
    CHECK(quiet() - after > 900.0 && quiet() - after < 1100.0);
    s.play->hold(Key::Up, true);
    s.play->frames(1);
    CHECK(quiet() < 40.0);
    s.play->hold(Key::Up, false);
    s.play->frames(60);
    CHECK(quiet() > 900.0);
}

// What is on show may be from the script that called the one that runs: the exes keep pointers to it.
void textOfCallerTests(LucaGame which) {
    MadeGame game(which);
    Assembler outer(game.dialect);
    for (int i = 0; i < 60; ++i) outer.set(4100, i);  // the message lies behind the other script's end
    outer.picture(0, 0, 700);
    outer.draw(4);
    // Its block goes on. In LITBUS_WIN32.exe only a message that doesn't wait can do that (0x4aa350).
    const int waitsToo = which == LucaGame::LittleBusters ? 0 : Assembler::kWait;
    outer.message("Still on show.", 0, Assembler::kUndo | waitsToo | Assembler::kCont);
    outer.add(Op::FARCALL, outer.out().i16(1).name("inner").i32(0));
    outer.end();
    Assembler inner(game.dialect);
    const int32_t waits = inner.wait(200);
    inner.add(Op::FARRETURN);
    game.script("outer", outer);
    game.script("inner", inner);
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(game.number("outer")) && play.messageShown());
    const luca::Context& c = play->script().mainContext;
    const uint8_t marks = c.markByteBehind(c.shown.texts[0]);
    CHECK(marks != 0);
    // The first press may only end the typing.
    for (int i = 0; i < 3 && c.scriptNumber() != game.number("inner"); ++i) {
        play.press(Key::Decide);
        play.until([&] { return c.scriptNumber() == game.number("inner"); }, 60);
    }
    CHECK(play.until([&] { return c.scriptNumber() == game.number("inner") && c.position >= waits; }, 200));
    CHECK(c.shown.texts[0].given());
    CHECK_EQ(int{c.markByteBehind(c.shown.texts[0])}, int{marks});
    CHECK_EQ(c.shown.texts[0].placeIn(c.script()), 0);
    CHECK(play.noFaults("a text of the calling script"));
}

}  // namespace

void gameScriptTests() {
    for (const LucaGame which : madeGames) {
        negativeTests(which);
        voiceAheadTests(which);
        vibrationTests(which);
        stopTests(which);
        pushTests(which);
        readByPictureTests(which);
        recordsOnlyTests(which);
        coverTests(which);
        newGameTests(which);
        saveJobsTests(which);
        sceneOverFilmTests(which);
        lastInputTests(which);
        textOfCallerTests(which);
    }
}

}  // namespace luca_tests

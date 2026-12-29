// What single commands do in the whole engine, on a made-up game: what the records keep and the screen gets, what is asked for
// ahead, what counts as read, how a scenario begins.

#include "check.hpp"
#include "made_game.hpp"

#include "nyan/luca/font_store.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/rumble.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/tasks/litbus_layers.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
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

// LITBUS_WIN32.exe's own: what comes right behind a sound decides whether the script goes on in the same frame, and the machine's own
// commands count (0x48d1a8, 0x48d74d, but not behind the music, 0x48cdff); the sixth number of SCALECOSSIN is the size of a quake in
// hundredths (0x48b7f1); a look for voices ends at a BATTLE (0x5173f6), and any look runs GMFUNC.
void earlyCommandTests() {
    {
        Scene s(LucaGame::LittleBusters);
        s.code.message("Before.");
        s.code.add(Op::SE, Out().u8(3).i32(200001).u8(2).u8(255).u8(0).i16(0));
        s.code.set(6001, 1);
        s.code.add(Op::VOLUME, Out().u8(1).u8(3).u8(100).i16(0));
        s.code.set(6001, 2);
        s.code.add(Op::VOLUME, Out().u8(1).u8(3).u8(90).i16(0));
        s.code.add(Op::VOLUME, Out().u8(1).u8(3).u8(80).i16(0));
        s.code.message("After.");
        s.begin();
        CHECK(s.play->messageShown());
        bool afterSound = false, afterVolume = false, between = false;
        s.play->eachFrame = [&] {
            const luca::SoundRecord& record = s.engine().scriptSounds().effects[3];
            const int step = s.engine().script().variable(6001);
            const float volume = record.volume.value * 255.0f;
            afterSound = afterSound || (record.id == 200001 && step == 0);
            afterVolume = afterVolume || (step == 1 && volume < 101.0f);
            between = between || (step == 2 && volume > 89.0f && volume < 91.0f);
        };
        CHECK(s.play->goOn());
        CHECK(s.play->messageShown());
        s.play->eachFrame = nullptr;
        CHECK(afterSound);
        CHECK(afterVolume);
        CHECK(!between);  // one VOLUME behind the other
    }
    {
        Scene s(LucaGame::LittleBusters);
        s.code.message("Before.");
        s.code.add(Op::SCALECOSSIN, Out().u8(-1).u8(0).u8(3).u8(0).i16(60).i16(0).i16(0).i16(0).i16(7).i16(0).i16(0));
        s.code.message("After.");
        s.begin();
        CHECK(s.play->goOn());
        CHECK(s.play->messageShown());
        CHECK(s.engine().screen().layer(0).scale.quakeScale == 0.07f);
    }
    {
        Scene s(LucaGame::LittleBusters);
        s.code.message("Before.");
        s.code.message("In front of the fight.");
        s.code.add(Op::BATTLE, Out().i16(0));
        s.code.message("Behind it.", 7);
        s.begin();
        CHECK(s.play->messageShown());
        s.play->eachFrame = [&] { s.engine().script().readAhead.started = false; };
        s.engine().loader->dropUnused();
        s.engine().script().askForVoices(s.context());
        s.play->frames(30);
        s.play->eachFrame = nullptr;
        CHECK(!s.engine().loader->loaded(luca::FileKind::Voices, 7));
    }
    {
        // 0x4894a0 asks 0x515190 first: a look ahead reckons the match itself, in its own variables.
        Scene s(LucaGame::LittleBusters);
        s.code.set(365, 1);
        s.code.set(6229, 77);
        s.code.message("Before.");
        s.code.add(Op::GMFUNC, Out().i16(27));
        s.code.message("After.");
        s.begin();
        CHECK(s.play->messageShown());
        luca::Context look = luca::Context::light(s.context());
        look.fetch();
        CHECK(static_cast<Op>(look.command()) == Op::GMFUNC);
        CHECK(look.runOwn());
        CHECK(look.read(6229) == 0 || look.read(6229) == 1);
        CHECK_EQ(s.context().read(6229), 77);
    }
}

// LITBUS_WIN32.exe: what a save keeps of a scene effect that is just going.
void earlyEffectTests() {
    const auto first = [](luca::Engine& engine, const char* name) {
        nyan::Bytes state;
        engine.findTask(name)->writeState(state);
        return state.empty() ? -1 : int{state[0]};
    };
    const auto table = [](Scene& s) { s.game.tables["_task"] = Out().nul("task::Heart").nul("task::Gas").data; };
    {
        // The last beat, 0x54e6a3: a heart asked to stop still stands in the save while it is there.
        Scene s(LucaGame::LittleBusters);
        table(s);
        s.code.message("Before.");
        s.code.add(Op::TASK, Out().i16(1).i16(2).i16(2000));
        s.code.message("It beats.");
        s.code.add(Op::TASK, Out().i16(1).i16(0).i16(0));
        s.code.message("After.");
        s.begin();
        CHECK(s.play->goOn());
        CHECK(s.play->messageShown());
        CHECK_EQ(first(s.engine(), "task::Heart"), 1);
        const luca::Task& heart = *s.engine().findTask("task::Heart");
        s.play->press(Key::Decide);
        CHECK(s.play->until([&] { return !s.context().notAtEnd; }, 60));
        CHECK(heart.startedWithParents());
        CHECK_EQ(first(s.engine(), "task::Heart"), 1);
        CHECK(s.play->until([&] { return !heart.startedWithParents(); }, 300));
        CHECK_EQ(first(s.engine(), "task::Heart"), 0);
    }
    {
        // 0x5d30cd: gas that bursts is gone for the save from its first frame on.
        Scene s(LucaGame::LittleBusters);
        table(s);
        s.code.message("Before.");
        s.code.add(Op::TASK, Out().i16(2).i16(0).u8(1).u8(0).u8(0).u8(200).i16(0));
        s.code.picture(0, 0, 700);
        s.code.draw(4);
        s.code.message("Gas.");
        s.code.add(Op::TASK, Out().i16(2).i16(2));
        s.code.message("It flies up.");
        s.begin();
        CHECK(s.play->goOn());
        CHECK(s.play->messageShown());
        CHECK_EQ(first(s.engine(), "task::Gas"), 1);
        s.play->press(Key::Decide);
        s.play->frames(3);
        CHECK(s.engine().findTask("task::Gas")->startedWithParents());
        CHECK_EQ(first(s.engine(), "task::Gas"), 0);
    }
    {
        // Slot 44: most end with a load (0x499c60), these stay (0x438fb0). Slot 37: a new scene takes cMoji's text away, 0x49d240.
        Scene s(LucaGame::LittleBusters);
        s.code.message("Before.");
        s.begin();
        for (const char* name : {"task::Kama", "task::Noise2513", "task::TokikazeSentou", "task::ExInfo", "task::Sea", "task::Moji"}) {
            luca::Task& task = *s.engine().findTask(name);
            const std::string_view which = name;
            task.start();
            task.rebuild();
            CHECK_EQ(task.startedWithParents(), which != "task::Sea" && which != "task::Moji");
            if (task.startedWithParents()) task.end();
        }
        // The walk ahead takes the pictures' numbers from the command, 0x551bb0, 0x5529f0, 0x603b70: the task does not know them yet.
        const auto ahead = [&](const char* name, const Out& operands) {
            nyan::Bytes bytes(operands.data.begin(), operands.data.end());
            luca::OperandReader reader(nyan::ByteSpan(bytes.data(), bytes.size()), s.context().operands().dialect());
            luca::FileList list;
            dynamic_cast<luca::LitbusEffect&>(*s.engine().findTask(name)).filesAhead(reader, list);
            std::vector<int> ids;
            for (const luca::FileList::Entry& each : list.entries()) ids.push_back(static_cast<int>(each.id));
            return ids;
        };
        CHECK(ahead("task::Mission", Out().i16(3)) == std::vector<int>({0x6268, 0x626c, 0x312e0}));
        CHECK(ahead("task::Mission", Out().i16(0)) == std::vector<int>({0x6267, 0x6269}));
        CHECK(ahead("task::Moji", Out().i16(200).u8(7).u8(2)) == std::vector<int>({0x6453}));
        CHECK(ahead("task::Moji", Out().i16(200).u8(0).u8(2)).empty());
        CHECK(ahead("task::Sekizou", Out().i16(10)) == std::vector<int>({0xd4}));
        CHECK(ahead("task::Laser", Out().i16(1)).empty());
        CHECK_EQ(ahead("task::Laser", Out().i16(0)).size(), size_t{3});
        luca::Task& text = *s.engine().findTask("task::Moji");
        text.start();
        text.onPictureShown();
        CHECK(!text.startedWithParents());
        // 0x6080b5: the command puts the duel's stage in the story's fiber, so it hangs on the story (0x466c30) and moves on without the effect.
        auto& duel = dynamic_cast<luca::LitbusTokikazeSentou&>(*s.engine().findTask("task::TokikazeSentou"));
        const nyan::Bytes bytes{20, 0};
        const luca::OperandReader old = s.context().operands();
        s.context().operands() = luca::OperandReader(nyan::ByteSpan(bytes.data(), bytes.size()), old.dialect());
        duel.startFromScript(s.context());
        s.context().operands() = old;
        CHECK_EQ(duel.stage[1].value(), 2.0f);
        duel.end();
        s.play->frames(15);
        CHECK_EQ(duel.stage[1].value(), 1.0f);
    }
    {
        // cPopup, 0x559a40, 0x559d70, 0x55a1b0: none of its phases says that the next one begins at once (+0xa50, 0x471870), so each takes a
        // frame: 1 it opens, 40 it comes up, 1 it stands, 240 to read it, 30 it goes, and closing is a frame of its own.
        Scene s(LucaGame::LittleBusters);
        s.game.tables["_task"] = Out().nul("task::Popup").data;
        s.code.message("Before.");
        s.code.add(Op::TASK, Out().i16(1).i16(0).i16(0).i16('A').i16(0).i16('B').i16(0));
        s.code.message("After.");
        s.begin();
        const luca::Task& popup = *s.engine().findTask("task::Popup");
        int frames = 0;
        s.play->eachFrame = [&] { frames += popup.startedWithParents(); };
        CHECK(s.play->goOn());
        CHECK(s.play->until([&] { return popup.startedWithParents(); }, 60));
        CHECK(s.play->until([&] { return !popup.startedWithParents(); }, 600));
        s.play->eachFrame = nullptr;
        CHECK_EQ(frames, 312);
    }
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
// CARTAGRA.exe puts a figure where the longest name of its list says that the picture's name begins with (made_game.cpp: place0
// to place34, each with its number).
void placesByNameTests() {
    for (const auto& [picture, x] : {std::pair{800, 12.0f}, std::pair{801, 3.0f}, std::pair{802, 0.0f}}) {
        Scene s(LucaGame::Cartagra);
        s.code.picture(1, 0, picture);
        s.code.draw(0);
        s.code.message("A figure.");
        s.begin();
        CHECK(s.play->messageShown());
        CHECK_EQ(s.engine().screen().picture(1, 0).picture, picture);
        CHECK_EQ(s.engine().screen().picture(1, 0).place[1].x.value(), x);
    }
}

// The app goes to the background in the middle of a film: it goes on afterwards, to its end.
void filmInTheBackgroundTests(LucaGame which) {
    std::array<int, 2> shown{};
    for (const bool away : {false, true}) {
        Scene s(which);
        s.code.picture(0, 0, 700);
        s.code.draw(0);
        s.code.message("A picture.");
        s.code.add(Op::CLOSE_WINDOW);
        s.code.wait(40);
        Out film;
        if (which == LucaGame::LittleBusters) film.nul("film").u8(0).u8(0).i16(700).i16(255).i16(0).i16(0).i16(0);
        else film.text("film");
        s.code.add(Op::MOVIE, film);
        s.code.message("Behind the film.");
        s.begin();
        CHECK(s.play->goOn());
        int& frames = shown[away];
        CHECK(s.play->until([&] {
            if (!s.engine().movie().shown()) return frames != 0;
            if (++frames == 4 && away) s.engine().suspend();
            return false;
        }));
        CHECK(s.play->messageShown());
        CHECK(s.play->noFaults("a film and the background"));
    }
    // The made film has 20 pictures. (Not compared with each other: a busy machine adds frames that wait for the film's thread.)
    CHECK(shown[0] >= 18);
    CHECK(shown[1] >= 18);
}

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

// The newest undo step is asked about while the story stands in another script than that step's: the place in this script means
// nothing in that one, and must not be looked at there.
void undoStepOfAnotherScriptTests(LucaGame which) {
    MadeGame game(which);
    Assembler first(game.dialect), second(game.dialect);
    first.message("One line, and a long one, so that a wrong place is in the middle of something and not at its start.");
    first.choose(6001, "Go on$dGo on as well");  // what the undo step is made at
    first.jump("second");
    for (int i = 0; i < 12; ++i) second.message(std::string(static_cast<size_t>(3 + i), 'a'), 0, Assembler::kWait | Assembler::kFinish);
    second.end();
    game.script("opening", first);
    game.script("second", second);
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(game.number("opening")) && play.goOn());
    CHECK(play.until([&] { return play->selectWin().startedWithParents() && play->selectWin().itemCount() == 2; }));
    play.frames(30);
    play.press(Key::Decide);
    int asked = 0;
    for (int i = 0; i < 10 && play.messageShown(); ++i) {
        luca::Script& script = play->script();
        if (script.mainContext.scriptNumber() == game.number("second") && script.undo.count > 0) {
            CHECK(!script.undoWaitsForJumpPoint());
            script.undoIsScenarioStart();
            script.mayJumpBack();
            ++asked;
        }
        if (!play.goOn()) break;
    }
    CHECK(asked > 0);
    CHECK(play.noFaults(nameOf(which) + ", an undo step of another script"));
}

// The middle a picture was scaled around isn't the next picture's, neither in the record nor on the screen a save brings back:
// LUNARiA.exe 0x140192ac0, CARTAGRA.exe 0x1401f7730. The other exes keep none in the record.
void scaleCentreTests(LucaGame which) {
    if (which != LucaGame::Lunaria && which != LucaGame::Cartagra) return;
    Scene s(which);
    const auto scale = [&](float size, int x, int y) {
        s.code.add(Op::SCALE, Out().u8(0).u8(0).i16(0).f32(size).f32(size).u8(0).u8(0).i16(x).i16(y).i16(0).u8(0).u8(0).u8(0));
    };
    s.code.picture(0, 0, 700);
    scale(1.25f, 60, 40);
    s.code.draw(0);
    s.code.message("Around a place of its own.");
    s.code.picture(0, 0, 701);
    scale(1.5f, 0, 0);
    s.code.draw(0);
    s.code.message("Around its middle.");
    s.begin();
    const auto record = [&]() -> luca::PictureRecord& { return s.context().records.picture(0, 0); };
    CHECK(s.play->messageShown());
    CHECK_EQ(int{record().scaleCentreX}, 60);
    CHECK_EQ(int{record().scaleCentreY}, 40);
    CHECK(s.play->goOn());
    for (int round = 0; round < 2; ++round) {
        CHECK_EQ(record().scaleX, 1.5f);
        CHECK_EQ(int{record().scaleCentreX}, 0);
        CHECK_EQ(int{record().scaleCentreY}, 0);
        const luca::Zoom& zoom = s.engine().screen().picture(0, 0).scale;
        CHECK_EQ(zoom.now.x, 1.5f);
        CHECK_EQ(zoom.now.centreX, 0.0f);
        CHECK_EQ(zoom.now.centreY, 0.0f);
        if (round == 0) CHECK(s.play->quickSave() && s.play->quickLoad());
    }
    CHECK(s.play->noFaults("the centre of a scale"));
}

// A scenario that begins with neither cover up and start colour 0: CARTAGRA.exe asks for no picture then (0x14025d1a3), so what
// is on the screen stays; the other exes ask for picture 0, which empties the scene.
void startWithoutCoverTests(LucaGame which) {
    if (which == LucaGame::LittleBusters) return;  // its start is another function
    Scene s(which);
    s.code.wait(60);
    s.code.message("The scenario runs.");
    s.code.end();
    s.game.script("opening", s.code);
    MadePlay play(s.game);
    CHECK(play.toTitle());
    CHECK(play->playScript(1, 0));
    play->script().openingAsked = 1;
    play->script().startColour = 0;
    // The covers never come up here, in any of them. A change that is asked for forgets what the last one was given.
    play.eachFrame = [&] {
        for (luca::Fader<int>* cover : {&play->app().blackOver(), &play->app().whiteOver()}) cover->put(0);
        play->screen().transition.param1 = 77;
    };
    CHECK(play.until([&] { return play->script().openingAsked == 0; }, 200));
    play.eachFrame = nullptr;
    CHECK_EQ(play->screen().transition.param1 == 77, play->script().rules().colour0RaisesNoCover);
}

// The run modes "to the end of the message" and "to the next message" let a scene be skipped, but not a list of shakes in AIR.exe:
// 0x1400957e0 is 0x140095610 without them.
void shakesInRunModesTests(LucaGame which) {
    if (which == LucaGame::LittleBusters) return;
    Scene s(which);
    s.code.message("Before.");
    s.begin();
    CHECK(s.play->messageShown());
    luca::Script& script = s.engine().script();
    CHECK(!script.maySkipScene() && !script.maySkipScene(false));
    script.marks.runMode = luca::RunMarks::kFinish;
    CHECK(script.maySkipScene() == script.rules().runModesSkipScene);
    CHECK(!script.maySkipScene(false));
    script.marks.runMode = luca::RunMarks::kNone;
    script.marks.skipsAll = true;
    CHECK(script.maySkipScene(false));
    script.marks.skipsAll = false;
    // The vibration of a list of shakes has its own mark, too.
    luca::PadRumble& rumble = s.engine().rumble();
    luca::ShakeList shakes;
    shakes.rumble = &rumble;
    for (const bool stands : {false, true}) {
        rumble.noShakes = !stands, rumble.noShakeLists = stands;
        shakes.set({{20, 4.0f, 0.0f}}, false, 0.5f);
        CHECK_EQ(shakes.vibration, stands ? 0.0f : 0.5f);
    }
}

// A state that is put back ends the script's waits for pictures' frames and for time in CARTAGRA.exe (0x14026a8de, 0x14026a8e5).
void waitsAfterRestoreTests(LucaGame which) {
    if (which == LucaGame::LittleBusters) return;  // its restoring is another function
    Scene s(which);
    s.code.message("One.");
    s.code.message("Two.");
    s.begin();
    CHECK(s.play->goOn());
    CHECK(s.play->messageShown());
    luca::Script& script = s.engine().script();
    CHECK(script.history.count > 0);
    if (script.history.count == 0) return;
    script.mainContext.waits.pictureFrames = 40.0;
    script.mainContext.waits.time = 700;
    const luca::SavedState state = script.history.newest();
    script.restore(state, true);
    const bool ends = which == LucaGame::Cartagra || which == LucaGame::SummerPocketsRB;
    CHECK_EQ(script.mainContext.waits.pictureFrames, ends ? 0.0 : 40.0);
    CHECK_EQ(script.mainContext.waits.time, ends ? 0 : 700);
}

// MESSAGE with the text a restored state already holds one place before: CARTAGRA.exe empties the place it would have got
// (0x1401f23ca), the others leave there what is there.
void repeatedTextTests(LucaGame which) {
    if (which == LucaGame::LittleBusters) return;
    Scene s(which);
    s.code.message("One.");
    s.code.message("Two.", 0, Assembler::kWait | Assembler::kCont);
    s.code.message("Three.");
    s.begin();
    CHECK(s.play->messageShown());
    luca::Script& script = s.engine().script();
    luca::Context c(script.mainContext);
    c.shown.index = 1;
    c.shown.texts[1].text[0] = u"what is there";
    script.restoring = true;
    c.fetch();
    CHECK(c.command() == static_cast<int>(Op::MESSAGE));
    c.shown.numbers[0] = c.textNumber;
    c.run();
    const bool empties = which == LucaGame::Cartagra || which == LucaGame::SummerPocketsRB;
    CHECK(c.shown.texts[1].text[0] == (empties ? u"" : u"what is there"));
}

}  // namespace

void gameScriptTests() {
    for (const LucaGame which : madeGames) {
        negativeTests(which);
        voiceAheadTests(which);
        vibrationTests(which);
        stopTests(which);
        if (which == LucaGame::LittleBusters) earlyCommandTests(), earlyEffectTests();
        if (which == LucaGame::Cartagra) placesByNameTests();
        pushTests(which);
        readByPictureTests(which);
        recordsOnlyTests(which);
        coverTests(which);
        newGameTests(which);
        saveJobsTests(which);
        sceneOverFilmTests(which);
        filmInTheBackgroundTests(which);
        lastInputTests(which);
        textOfCallerTests(which);
        undoStepOfAnotherScriptTests(which);
        scaleCentreTests(which);
        startWithoutCoverTests(which);
        shakesInRunModesTests(which);
        waitsAfterRestoreTests(which);
        repeatedTextTests(which);
    }
}

}  // namespace luca_tests

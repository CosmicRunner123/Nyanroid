// The games' own tasks, as a script starts and ends them, in a made-up game: every one a script can name begins, lies under two
// messages and goes, also when the game is saved and loaded, the language changes and the device loses its pictures meanwhile.

#include <algorithm>
#include <string>
#include <vector>

#include "check.hpp"
#include "made_game.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/tasks/text_sample.hpp"

namespace luca_tests {

using luca::Key;
using luca::LucaGame;
using luca::Op;

namespace {

// LITBUS_WIN32.exe: what a task of a scene begins with. A battle's and a rank window's first command is 1.
int beginOf(const std::string& name) { return name == "task::Battle" || name == "task::BtRankWin" ? 1 : 0; }

// LITBUS_WIN32.exe: the state that ends a task of a scene, where it has one.
int endOf(const std::string& name) {
    if (name == "task::M134" || name == "task::MgGsT") return -1;
    if (name == "task::Sekizou") return 30;
    if (name == "task::Battle") return -1;
    if (name == "task::BtRankWin") return 3;
    if (name == "task::Sword" || name == "task::Laser") return 20;
    return 1;
}

// LITBUS_WIN32.exe's question inside the story, 0x54ee20: three buttons, of which the second is lit; the answer is variable 6001.
void infoSelectTest() {
    MadeGame game(LucaGame::LittleBusters);
    Out table;
    table.nul("task::InfoSelect");
    game.tables["_task"] = table.data;
    Assembler s(game.dialect);
    s.picture(0, 0, 700);
    s.draw(4);
    s.message("Before it.");
    s.add(Op::TASK, Out().i16(1).i16(3).i16(0));
    s.message("Behind it.");
    s.end();
    game.script("asks", s);
    MadePlay play(game);
    CHECK(play.toTitle());
    const auto answer = [&] { return play->script().variable(6001); };
    luca::Task* const task = play->findTask("task::InfoSelect");
    CHECK(task != nullptr);
    if (!task) return;
    const auto asks = [&](int snap) {
        play->options->snapPointer = snap;
        const bool there = play.play(game.number("asks")) && play.goOn() && play.until([&] { return play.open(*task); }, 300);
        play.frames(30);
        CHECK(there && answer() == 1 && play->script().context().shown.what == 102);
        return there;
    };
    const auto goesOn = [&] {
        const bool gone = play.messageShown();
        CHECK(gone && !play.open(*task));
        play.toTitle();
    };
    if (!asks(0)) return;
    play.press(Key::Right);
    CHECK(answer() == 2);
    play.press(Key::Right);
    CHECK(answer() == 0);
    CHECK(play.open(*task));
    // (As in a message the left key also goes back one, 0x4a9614, unless the options give it to nothing.)
    play->options->leftKey = 1;
    play.frames(2);
    play.press(Key::Left);
    CHECK(answer() == 2);
    // The system menu, the log and the quick save open over it, and it stays.
    CHECK(play.quickSave());
    CHECK(play.open(*task) && answer() == 2);
    play.press(Key::Escape);
    play.frames(40);
    CHECK(play.open(play->systemMenu()));
    play.press(Key::Escape);
    play.frames(60);
    CHECK(!play.open(play->systemMenu()) && play.open(*task));
    play.press(Key::Decide);
    CHECK(answer() == 2);
    goesOn();
    // It is asked again after a load.
    CHECK(play.quickLoad());
    CHECK(play.until([&] { return play.open(*task); }, 600) && answer() == 1);
    play.frames(30);
    play->input->keys.setCode(luca::Keys::kCodeY, true);
    play.frames(3);
    play->input->keys.setCode(luca::Keys::kCodeY, false);
    play.frames(3);
    CHECK(answer() == 0);
    goesOn();
    CHECK(play.noFaults("InfoSelect"));
}

// Its notices, 0x558e50: what they do with the variables, when they go and what they do to the script behind them.
void popupTest() {
    MadeGame game(LucaGame::LittleBusters);
    Out table;
    table.nul("task::Popup");
    game.tables["_task"] = table.data;
    constexpr int kPerson = 4100;  // the variable that says of whom
    const auto script = [&](int kind) {
        Assembler s(game.dialect);
        s.picture(0, 0, 700);
        s.draw(4);
        s.message("Before it.");
        s.set(kPerson, 2);
        Out words = Out().i16(1).i16(static_cast<int16_t>(kind)).i16(1);
        if (kind == 2 || kind == 3) words.i16(kPerson);
        s.add(Op::TASK, words);
        s.message("Behind it.");
        s.end();
        return s;
    };
    for (const int kind : {2, 3}) game.script("kind" + std::to_string(kind), script(kind));
    MadePlay play(game);
    CHECK(play.toTitle());
    luca::Task* const task = play->findTask("task::Popup");
    CHECK(task != nullptr);
    if (!task) return;
    const auto shows = [&](int kind) {
        CHECK(play.play(game.number("kind" + std::to_string(kind))) && play.goOn());
        CHECK(play.until([&] { return play.open(*task); }, 300));
    };
    // The next message comes under the notice of a title; the notice goes with it.
    shows(2);
    CHECK(play.messageShown() && play.open(*task));
    play.press(Key::Decide);
    CHECK(play.until([&] { return !play.open(*task); }, 60));
    play.toTitle();
    // The title is taken away: 721 and nothing. The script waits until the notice has been read.
    shows(3);
    CHECK_EQ(play->script().variable(0x1f51 + 2), 721);
    CHECK_EQ(play->script().variable(0x1f60 + 2), -1);
    play.frames(120);
    CHECK(play.open(*task));
    CHECK(play.until([&] { return !play.open(*task); }, 400));
    CHECK(play.messageShown());
    play.toTitle();
    // Going back leaves it at once.
    shows(3);
    play.frames(60);
    play.press(Key::Left);
    CHECK(play.until([&] { return !play.open(*task); }, 5) && play.messageShown());
    CHECK(play.noFaults("Popup"));
}

// The options' sample stands one pixel below the middle of its window in all but Kanon.exe: 0x14004b315 there, AIR.exe
// 0x14004b569.
void textSampleTest() {
    CHECK_EQ(textSampleRulesFor(LucaGame::Kanon).textDown, 0);
    for (const LucaGame which : {LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air}) CHECK_EQ(textSampleRulesFor(which).textDown, 1);
    CHECK_EQ(textSampleRulesFor(LucaGame::Air).insetX, 15);
}

// The key that goes back by itself ends that, too, and is used up by it: LITBUS_WIN32.exe 0x507970, 0x5089c0 on; Kanon.exe
// 0x1402b7310, whose two keys are 0x141074f20 and 0x141074f30.
void rewindSwitchTest(LucaGame which) {
    MadeGame game(which);
    Assembler s(game.dialect);
    s.picture(0, 0, 700);
    s.draw(4);
    for (int i = 0; i < 40; ++i) s.message("Number " + std::to_string(i) + ".");
    s.end();
    game.script("many", s);
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(game.number("many")));
    for (int i = 0; i < 30; ++i) play.goOn();
    play->options->skipKeyToggles = play->options->rewindKeyToggles = 1;
    play.frames(2);
    const luca::RunMarks& marks = play->script().marks;
    const int stood = play->script().history.count;
    play.press(Key::Z);
    CHECK(marks.rewindMode != 0);
    play.frames(8);
    CHECK(marks.rewindMode != 0 && play->script().history.count < stood);
    play.press(Key::Z);
    CHECK(marks.rewindMode == 0);
    play->options->skipAll = 1;
    play.press(Key::C);
    CHECK(marks.skipping || marks.skipAsked);  // in Kanon.exe the key only asks for it
    play.press(Key::C);
    CHECK(!marks.skipping && !marks.skipAsked);
    CHECK(play.noFaults("the switches"));
}

// Back to a message of the log: LITBUS_WIN32.exe 0x4bfaa0 takes just so many steps, and what is before them stays.
void goBackFromLogTest() {
    MadeGame game(LucaGame::LittleBusters);
    Assembler s(game.dialect);
    s.picture(0, 0, 700);
    s.draw(4);
    for (int i = 0; i < 40; ++i) s.message("Number " + std::to_string(i) + ".");
    s.end();
    game.script("many", s);
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(game.number("many")));
    luca::Script& script = play->script();
    std::vector<int32_t> places;  // of the message with this number
    for (int i = 0; i <= 27; ++i) {
        if (i != 0) play.goOn();
        CHECK(play.messageShown());
        places.push_back(script.mainContext.position);
    }
    const auto shows = [&](size_t number) { return play.messageShown() && script.mainContext.position == places[number]; };
    CHECK(shows(27));
    CHECK_EQ(script.history.count, 27);
    const auto jump = [&](int up) {  // from the newest line
        play.press(Key::PageUp);
        play.frames(40);
        CHECK(play.open(play->messageLog()));
        for (int i = 0; i < up; ++i) play.press(Key::Up, 6);
        play.frames(30);
        play->input->keys.setCode(luca::Keys::kCodeEnter, true);  // the log asks the keyboard's own table
        play.frames(3);
        play->input->keys.setCode(luca::Keys::kCodeEnter, false);
        CHECK(play.answer(true));
        CHECK(play.until([&] { return !play.open(play->messageLog()); }, 120));
    };
    jump(4);
    CHECK(shows(23));
    CHECK_EQ(script.history.count, 23);
    // On from there, and again, past steps of which only the texts are kept.
    CHECK(play.goOn() && shows(24));
    jump(21);
    CHECK(shows(3));
    CHECK_EQ(script.history.count, 3);
    play.press(Key::Left);
    CHECK(shows(2));  // back by one, as ever
    CHECK(play.noFaults("back from the log"));
}

// What a picture leaves to the next one in its place: LITBUS_WIN32.exe 0x44ec10; all of it goes with 0x4514f0.
void pictureLeavesTest() {
    MadeGame game(LucaGame::LittleBusters);
    Assembler s(game.dialect);
    s.picture(0, 0, 700);
    s.draw(4);
    s.message("Here.");
    s.end();
    game.script("one", s);
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(game.number("one")) && play.messageShown());
    luca::Image& image = play->screen().picture(0, 0);
    CHECK(image.stateNow() != -1);
    const auto setUp = [&] {
        for (luca::Place& p : image.place) p.put(7.0f, 8.0f);
        image.turn[2].set(30.0f, 0.0f, 0.0f, 0);
        image.raster.on = true;
        image.shake[0].state = luca::Shake::Endless;
        image.shake[0].halfPeriod = 5.0f;
        image.scale2.now.x = 2.0f;
    };
    setUp();
    image.letGo(false);
    CHECK(image.stateNow() == -1);
    CHECK(image.place[0].x.value() == 0.0f && image.place[0].y.value() == 0.0f);
    for (size_t i = 1; i < 4; ++i) CHECK(image.place[i].x.value() == 7.0f && image.place[i].y.value() == 8.0f);
    CHECK(image.raster.on);
    CHECK(image.shake[0].state != luca::Shake::Endless);
    CHECK_EQ(image.scale2.now.x, 1.0f);
    CHECK(image.turn[2].angle == 30.0f);
    setUp();
    image.reset();
    for (const luca::Place& p : image.place) CHECK(p.x.value() == 0.0f && p.y.value() == 0.0f);
    CHECK(!image.raster.on);
    CHECK(image.turn[2].angle == 0.0f);
}

// FULLQUAKE_ZOOM's operands, LITBUS_WIN32.exe 0x516efe: the size in percent, frames, one that nothing uses, how often, the centre.
void fullQuakeTest() {
    MadeGame game(LucaGame::LittleBusters);
    Assembler s(game.dialect);
    s.picture(0, 0, 700);
    s.draw(4);
    s.message("Still.");
    s.add(Op::FULLQUAKE_ZOOM, Out().i16(150).i16(40).u8(9).u8(3).i16(100).i16(-50));
    s.message("Quaking.");
    s.end();
    game.script("one", s);
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(game.number("one")) && play.goOn());
    const luca::Zoom& zoom = play->screen().layer(0).scale;
    CHECK_EQ(zoom.quake, 10.0f);
    CHECK_EQ(zoom.quakeScale, 1.5f);
    CHECK_EQ(int{zoom.runs}, 3);
    CHECK_EQ(int{zoom.fadeRuns}, 3);
    CHECK_EQ(int{zoom.framesAll}, 120);
    CHECK_EQ(zoom.from.centreX, 100.0f);
    CHECK_EQ(zoom.from.centreY, -50.0f);
    play.frames(260);
    CHECK_EQ(zoom.quake, 0.0f);  // (as often again while it dies away: 0x4856b3)
}

// Who hears the keys in the maze of LITBUS_WIN32.exe: not the story under it (0x5d72ca); and Up belongs to the cursor of the question
// at its end, though it opens the log elsewhere (0x5deba6).
void mazeKeysTest() {
    MadeGame game(LucaGame::LittleBusters);
    std::vector<std::string> names = MadePlay(game)->gameTaskNames();
    Out table;
    for (const std::string& name : names) table.nul(name);
    game.tables["_task"] = table.data;
    for (const char* name : {"task::Lb", "task::LbGameOver"}) {
        const auto at = std::find(names.begin(), names.end(), name);
        CHECK(at != names.end());
        Assembler s(game.dialect);
        s.picture(0, 0, 700);
        s.draw(4);
        s.message("Before it.");
        s.add(Op::TASK, Out().i16(static_cast<int>(at - names.begin()) + 1).i16(0));
        s.message("After it.");
        s.end();
        game.script(name + 6, s);
    }
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(game.number("Lb")) && play.goOn());
    auto* const maze = dynamic_cast<luca::FiberTask*>(play->findTask("task::Lb"));
    CHECK(maze && play.until([&] { return maze->startedWithParents(); }));
    play.frames(5);
    CHECK(maze->takesInput && maze->hasFocus() && !play->script().hasFocus());

    CHECK(play.toTitle() && play.play(game.number("LbGameOver")) && play.goOn());
    const luca::Dialog& question = play->dialog2();
    CHECK(play.until([&] { return question.startedWithParents() && question.hasFocus(); }));
    play.press(Key::Up, 30);
    CHECK(!play->messageLog().startedWithParents());
    CHECK(question.startedWithParents() && question.answer < 0);
    CHECK(play.toTitle());
}

// The batting practice: left for the title, begun again, its device lost, its language changed, its menu opened and closed, and
// played to its end.
void practice() {
    MadeGame game(LucaGame::LittleBusters);
    game.tables["_task"] = Out().nul("task::PtParameterUp").data;  // with it the game's own tasks are numbered, and end with the story
    Assembler s(game.dialect);
    s.message("Before it.");
    s.add(Op::PT, Out().nul("18").nul("0").nul("0"));
    s.message("After it.");
    s.message("Still after it.");
    s.end();
    game.script("practice", s);
    const int script = game.number("practice");

    MadePlay play(game);
    CHECK(play.toTitle());
    // The made-up game has none of its sounds and pictures.
    const auto noOtherFaults = [](MadePlay& of, const char* where) {
        std::erase_if(of.host.faults, [](const std::string& fault) { return fault.starts_with("no file "); });
        return of.noFaults(where);
    };
    const auto begins = [&] {
        CHECK(play.play(script) && play.goOn());
        luca::Task* const task = play->findTask("task::Pt");
        CHECK(task != nullptr && play.until([&] { return play.open(*task); }, 600));
        return task;
    };
    begins();
    play.frames(200);
    CHECK(play.toTitle());
    CHECK(noOtherFaults(play, "the practice, left"));

    luca::Task* const task = begins();
    play.frames(100);
    play.host.lose();
    play->textures->restore();
    for (const auto language : play->languages()) {
        play->setLanguage(language);
        play.frames(20);
    }
    for (int i = 0; i < 20; ++i) play.press(Key::Decide), play.frames(20);
    CHECK(play.open(*task));
    play.press(Key::Escape);  // its menu, and away again
    play.frames(60);
    play.press(Key::Escape);
    play.frames(60);
    CHECK(play.open(*task));
    CHECK(play.toTitle());
    CHECK(noOtherFaults(play, "the practice, left again"));

    // Played to its end: the story goes on after it.
    begins();
    int turns = 0;
    for (; turns < 4000 && play.open(*task); ++turns) play.press(Key::Decide), play.frames(6);
    CHECK(!play.open(*task));
    CHECK(noOtherFaults(play, "the practice, played"));
}

}  // namespace

void gameTaskTests() {
    if (std::find(madeGames.begin(), madeGames.end(), LucaGame::LittleBusters) != madeGames.end()) {
        infoSelectTest();
        popupTest();
        textSampleTest();
        for (const LucaGame which : {LucaGame::LittleBusters, LucaGame::Kanon}) rewindSwitchTest(which);
        goBackFromLogTest();
        pictureLeavesTest();
        fullQuakeTest();
        mazeKeysTest();
        practice();
    }
    for (const LucaGame which : madeGames) {
        MadeGame game(which);
        std::vector<std::string> names = MadePlay(game)->gameTaskNames();
        Out table;
        for (const std::string& name : names) table.nul(name);
        game.tables["_task"] = table.data;
        // SummerPocketsRB.exe: most of its tasks have no code here (UnreadTask), so a few of them say as much as all.
        // LITBUS_WIN32.exe: the batting practice begins with a command of its own, and its explanations with it; TASK can't name them.
        const auto left = [&](size_t i) {
            if (names[i] == "task::Pt" || names[i] == "task::PtEvent") return true;
            return which == LucaGame::SummerPocketsRB && i > 3 && i + 6 < names.size();
        };
        for (size_t i = 0; i < names.size(); ++i) {
            if (left(i)) continue;
            const int number = static_cast<int>(i) + 1;
            Assembler s(game.dialect);
            s.picture(0, 0, 700);
            s.draw(4);
            s.message("Before it.");
            const bool map = names[i] == "task::MapSelectRB";  // a choice: its first number is the variable for the answer
            // LITBUS_WIN32.exe's begin with 0 and go through states of their own.
            const bool early = which == LucaGame::LittleBusters;
            const bool wires = names[i] == "task::Densen";  // its number is the first of three pictures: two of them move in their own ways
            s.add(Op::TASK, Out().i16(number).i16(map ? 6001 : wires ? 0x6581 : early ? beginOf(names[i]) : 1).i16(3));
            s.message("Over it.");
            s.message("Still over it.");
            // LITBUS_WIN32.exe 0x554460: with nothing for its second number it would hold the story for good.
            const bool words = names[i] == "task::MojiKm9510";
            s.add(Op::TASK, Out().i16(number).i16(map ? 6001 : !early ? 0 : wires ? 0x6584 : words ? 2 : endOf(names[i])).i16(words ? 1 : 0));
            s.message("After it.");
            s.end();
            game.script("task" + std::to_string(number), s);
        }

        MadePlay first(game);
        CHECK(first.toTitle());
        for (size_t i = 0; i < names.size(); ++i) {
            if (left(i)) continue;
            const std::string name = nameOf(which) + " " + names[i];
            const auto bad = [&](const char* what, MadePlay& play) {
                CHECK(false);
            };
            const int script = game.number("task" + std::to_string(i + 1));
            if (!first.play(script) || !first.goOn()) { bad("can't start", first); first.toTitle(); continue; }
            // To the title from the middle of it.
            first.frames(30);
            if (!first.toTitle()) bad("keeps the title from coming", first);
            CHECK(first.noFaults(name + ", left"));
            if (!first.play(script) || !first.goOn()) { bad("can't start again", first); first.toTitle(); continue; }
            // Two end rolls go with their song, and the made-up one is short and begins again: back to the title from their middle. A maze
            // without a floor has no way out. A page is closed with a key.
            if (name.ends_with("::ED02") || name.ends_with("::ED04") || (which == LucaGame::LittleBusters && (name.ends_with("::Status") || name.ends_with("::Lb")))) {
                luca::Task* const task = first->findTask(names[i]);
                first.frames(400);
                if (task == nullptr || !first.open(*task)) bad("isn't there", first);
                if (name.ends_with("::Status")) {
                    for (int k = 0; k < 3 && first.open(*task); ++k) first.press(Key::Cancel), first.frames(60);
                    if (first.open(*task)) bad("doesn't close", first);
                }
                first.toTitle();
                CHECK(first.noFaults(name + ", closed"));
                continue;
            }
            // The line-up before a match lasts until the player leaves it, and says yes to that; the second TASK opens it again.
            if (name.ends_with("::GmMeeting")) {
                luca::Task* const task = first->findTask(names[i]);
                for (int round = 0; round < 2; ++round) {
                    int turn = 0;
                    const bool opened = first.until([&] {
                        const bool open = first.open(*task);
                        first.hold(Key::Decide, !open && turn++ % 20 < 3);
                        return open;
                    }, 2000);
                    first.hold(Key::Decide, false);
                    if (!opened) bad("isn't there", first);
                    first.frames(200);
                    first.press(Key::Escape);
                    if (!first.answer(true)) bad("doesn't ask", first);
                    if (!first.until([&] { return !first.open(*task); }, 600)) bad("doesn't close", first);
                }
                if (!first.playToEnd()) { bad("doesn't end", first); first.toTitle(); }
                CHECK(first.noFaults(name + ", played"));
                continue;
            }
            // (LITBUS_WIN32.exe's hold the story until they stand; the player can't save before.)
            if (which == LucaGame::LittleBusters) {
                int turn = 0;  // two of them wait for a key
                const bool stands = first.until([&] {
                    first.hold(Key::Decide, turn % 60 > 56);
                    return ++turn % 60 == 30 && first.messageStands();
                }, 4000);
                first.hold(Key::Decide, false);
                if (!stands) bad("holds the story", first);
            }
            first.frames(20);
            const bool kept = first.quickSave();
            if (!kept) bad("can't be saved", first);
            for (const auto language : first->languages()) {
                first->setLanguage(language);
                first.frames(6);
            }
            first.host.lose();
            first->textures->restore();
            int took = 0;
            first.eachFrame = [&] { ++took; };
            const bool ended = first.playToEnd();
            first.eachFrame = nullptr;
            if (!ended) { bad("doesn't end", first); first.toTitle(); continue; }
            CHECK(first.noFaults(name + ", played"));

            MadePlay second(game, first.saves);
            // One's credits last ten minutes: back to the title from their middle.
            const auto ends = [&] {
                if (took < 1000) return second.playToEnd();
                for (int i = 0; i < 30; ++i) second.press(Key::Decide, 5);
                return second.toTitle();
            };
            // LITBUS_WIN32.exe 0x55b750 holds the story for a line though its page isn't there: no message can lie within it.
            if (name.ends_with("::Tnr")) continue;
            if (kept && !(second.toTitle() && second.quickLoad() && ends())) bad("doesn't end after loading", second);
            CHECK(second.noFaults(name + ", loaded"));
        }
    }
}

}  // namespace luca_tests

// Playing in the whole engine, on a made-up game: back over messages and pictures, saves in the middle of effects, fingers on the
// message window, and a device with hardly any room for what is loaded.

#include "check.hpp"
#include "made_game.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/texture_store.hpp"

namespace luca_tests {

using luca::Action;
using luca::Key;
using luca::LucaGame;
using luca::Op;

namespace {

// Where the story stands: script, place, text and all pictures of the scene; of the first two also where and how large they are.
std::string scene(MadePlay& play) {
    std::string all = play.state();
    if (const size_t from = all.find(" | script"); from != std::string::npos) all = all.substr(from);
    for (const int group : {0, 1}) {
        const luca::Image& one = play->screen().picture(group, 0);
        char text[80];
        std::snprintf(text, sizeof text, " | %.3f %.3f, %.3f", static_cast<double>(one.place[0].x.value()), static_cast<double>(one.place[0].y.value()), static_cast<double>(one.scale.now.x));
        all += text;
    }
    return all;
}

// Lines with pictures, music and variables between them.
MadeGame longStory(LucaGame which, int lines) {
    MadeGame game(which);
    Assembler code(game.dialect);
    for (int i = 0; i < lines; ++i) {
        code.picture(i % 3, 0, 700 + i);
        if (i % 4 == 0) code.add(Op::BGM, Out().i32(100001 + i).i16(10));
        code.set(6001, i);
        code.draw(i % 2 == 0 ? 12 : 0);
        code.message("Line " + std::to_string(i) + ", which goes on for a while.", i + 1);
    }
    code.end();
    game.script("opening", code);
    return game;
}

// ---- going back

// Each step back stands exactly where the player was, and so does the way forth.
void backTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(1));
    std::vector<std::string> seen;
    std::vector<int> values;
    for (int i = 0; i < 5; ++i) {
        CHECK(play.messageShown());
        play.frames(30);
        seen.push_back(scene(play));
        values.push_back(play->script().variable(6001));
        if (i < 4) CHECK(play.goOn());
    }
    for (int i = 3; i >= 0; --i) {
        play.press(game.game == LucaGame::LittleBusters ? Key::Left : Key::RewindOnce);  // which has no action there
        CHECK(play.until([&] { return play->script().variable(6001) == values[static_cast<size_t>(i)]; }, 200));
        CHECK(play.messageShown());
        play.frames(60);
        CHECK(scene(play) == seen[static_cast<size_t>(i)]);
    }
    for (int i = 1; i < 5; ++i) {
        CHECK(play.goOn() && play.messageShown());
        play.frames(30);
        CHECK(scene(play) == seen[static_cast<size_t>(i)]);
    }
    CHECK(play.noFaults("going back"));
}

// ---- saves

// A quick save at any moment of a transition, a move, a quake and a wait loads again, and the story ends as it would have.
void effectSaveTest(LucaGame which) {
    MadeGame game(which);
    Assembler code(game.dialect);
    code.message("Before.");
    code.picture(0, 0, 700);
    code.draw(40);
    // All at once: the first picture goes, shakes, grows and pales while the second one comes.
    Out move, shake, scale, fade, quake;
    move.u8(0).u8(0).u8(0);
    if (game.dialect.wideMoveWay) move.i16(1);  // its ways are bits, and none of them is no move
    else move.u8(0);
    if (which == LucaGame::LittleBusters) {  // whole numbers, sizes in hundredths
        code.add(Op::MOVE, Out().u8(0).u8(0).u8(0).i16(60).i16(300).i16(80));
        code.add(Op::SHAKE, shake.u8(0).u8(0).i16(50).i16(3).i16(20).i16(10).u8(0));
        code.add(Op::SCALE, scale.u8(0).u8(0).i16(70).i16(150).i16(150).u8(0).u8(0).i16(0).i16(0).i16(0).u8(0));
        code.add(Op::FADE, fade.u8(0).u8(0).u8(128).i16(80).u8(0).u8(0));
        code.add(Op::QUAKE, quake.u8(0).u8(0).u8(1).i16(60).i16(8).u8(0).u8(1).u8(1));
    } else {
        code.add(Op::MOVE, move.i16(60).f32(300.0f).f32(80.0f).i16(0));
        code.add(Op::SHAKE, shake.u8(0).u8(0).i16(50).i16(3).i16(20).i16(10).u8(0).i16(0).u8(1).i16(0).u8(-1).u8(0));
        code.add(Op::SCALE, scale.u8(0).u8(0).i16(70).f32(1.5f).f32(1.5f).u8(0).u8(0).i16(0).i16(0).i16(0).u8(0).u8(0).u8(0));
        code.add(Op::FADE, fade.u8(0).u8(0).u8(128).i16(80).u8(0).u8(0).i16(0).u8(0).u8(0));
        quake.u8(0).u8(0).u8(1).i16(60);
        if (game.dialect.quakeFloats) quake.f32(8.0f).u8(0).u8(1).u8(1).f32(0.0f).u8(-1);
        else quake.i16(0x4800).u8(0).u8(1).u8(1).i16(0);  // half floats
        code.add(Op::QUAKE, quake);
    }
    code.picture(1, 0, 701);
    code.draw(40);
    code.wait(30);
    code.set(6001, 5);
    code.message("After.");
    code.message("The end.");
    code.end();
    game.script("opening", code);
    std::string end;
    {
        MadePlay play(game);
        CHECK(play.toTitle() && play.play(1) && play.goOn() && play.messageShown());
        play.frames(60);
        end = scene(play);
        CHECK(play->screen().picture(0, 0).place[0].x.value() == (which == LucaGame::LittleBusters ? 300.0f : 300.0f * static_cast<float>(play->width) / 1280.0f));
    }
    for (const int moment : {1, 10, 25, 45, 70, 90}) {
        MadePlay play(game);
        CHECK(play.toTitle() && play.play(1) && play.goOn());
        play.frames(moment);
        if (!play.quickSave()) continue;  // not everywhere
        MadePlay next(game, play.saves);
        CHECK(next.toTitle() && next.quickLoad() && next.messageShown());
        if (next->script().variable(6001) != 5) CHECK(next.goOn() && next.messageShown());
        next.frames(60);
        CHECK(next->script().variable(6001) == 5);
        CHECK(scene(next) == end);
        CHECK(next.playToEnd());
        CHECK(play.noFaults("saving at " + std::to_string(moment)) && next.noFaults("loading of " + std::to_string(moment)));
    }
}

// ---- fingers

// The middle of the message window.
luca::Point onWindow(MadePlay& play) {
    luca::Point least{1e6f, 1e6f}, most{0.0f, 0.0f};
    for (float x = 0; x < static_cast<float>(play->width); x += 8.0f) {
        for (float y = 0; y < static_cast<float>(play->height); y += 8.0f) {
            if (play->messageWin().areas.at({x, y}) != 1) continue;
            least = {std::min(least.x, x), std::min(least.y, y)};
            most = {std::max(most.x, x), std::max(most.y, y)};
        }
    }
    CHECK(least.x < most.x);
    return {(least.x + most.x) / 2, (least.y + most.y) / 2};
}

// A finger that comes down half the way on the other side, goes there in 30 frames and stays for some.
void drag(MadePlay& play, luca::Point middle, float way, int stays) {
    luca::Pointers& fingers = play->input->pointers;
    play->input->device = luca::Device::Touch;
    fingers.touchDown(1, middle.x - way / 2, middle.y);
    for (int i = 1; i <= 30; ++i) {
        play.frames(1);
        fingers.touchMove(1, middle.x - way / 2 + way * static_cast<float>(i) / 30.0f, middle.y);
    }
    play.frames(stays);
    fingers.touchUp(1);
    play.frames(60);
}

void fingerTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(1) && play.goOn() && play.goOn() && play.messageShown());
    const float w = static_cast<float>(play->width), h = static_cast<float>(play->height);
    const auto back = [&] {
        for (int i = 0; i < 8 && play->tasks->active() != &play->script() && play->tasks->active() != &play->messageWin(); ++i) {
            play.press(Key::Cancel);
            play.frames(60);
        }
        return play->tasks->active() == &play->script() || play->tasks->active() == &play->messageWin();
    };
    // A tap goes on.
    const int at = play->script().variable(6001);
    play.tap(w / 2, h / 2);
    CHECK(play.until([&] { return play->script().variable(6001) == at + 1; }, 120));
    CHECK(play.messageShown());
    // One finger down over the picture: the log. Another way: the system menu.
    play.swipe(w / 2, h * 0.2f, w / 2, h * 0.6f);
    play.frames(40);
    CHECK(play.open(play->messageLog()));
    CHECK(back());
    play.swipe(w / 2, h * 0.6f, w / 2, h * 0.2f);
    play.frames(60);
    CHECK(play.open(play->systemMenu()));
    CHECK(back());
    CHECK(play->script().variable(6001) == at + 1);
    // Along the message window to the left: back for as long as it stays there. To the right: forth over what was read.
    CHECK(play.messageShown());
    const luca::Point window = onWindow(play);
    drag(play, window, -300.0f, 60);
    CHECK(play->script().variable(6001) <= at - 1);
    CHECK(play.messageShown());
    drag(play, window, 300.0f, 200);
    CHECK(play->script().variable(6001) == at + 1);
    CHECK(play.messageShown());
    CHECK(play.noFaults("fingers"));
}

// The loader reads ahead while a finger that didn't begin on the message window moves about.
void aheadTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(1) && play.goOn() && play.messageShown());
    luca::Script& script = play->script();
    const luca::Point window = onWindow(play), above{window.x, static_cast<float>(play->height) * 0.3f};
    CHECK(play->messageWin().areas.at(above) != 1);
    for (const luca::Point from : {above, window}) {
        luca::Pointers& fingers = play->input->pointers;
        play->input->device = luca::Device::Touch;
        fingers.touchDown(1, from.x, from.y);
        play.frames(1);
        fingers.touchMove(1, from.x - 200.0f, from.y);
        play.frames(1);
        CHECK((fingers.rewindAmount(script.marks.swipe != 0) != 0.0f) == (from.y != above.y));
        script.startReadingAhead();
        const int place = script.readAhead.position;
        script.readAheadSome();
        const bool reads = script.readAhead.position != place || !script.readAhead.started;
        CHECK(reads == (from.y == above.y));  // not while the player goes back
        fingers.touchMove(1, from.x, from.y);
        fingers.touchUp(1);
        play.frames(60);
        CHECK(play.messageShown());
    }
    CHECK(play.noFaults("reading ahead"));
}

// ---- the device's pictures lost

// Again and again: the same story in the same frames.
void lossTest(const MadeGame& game) {
    std::vector<std::string> scenes[2];
    for (const int lost : {0, 1}) {
        MadePlay play(game);
        play.losesEvery = lost != 0 ? 5 : 0;
        CHECK(play.toTitle() && play.play(1));
        for (int i = 0; i < 9; ++i) {
            CHECK(play.messageShown());
            play.frames(20);
            scenes[lost].push_back(scene(play));
            CHECK(play.goOn());
        }
        CHECK(play.quickSave() && play.quickLoad() && play.playToEnd());
        CHECK(play.noFaults("pictures lost"));
    }
    CHECK(scenes[0] == scenes[1]);
}

// ---- little room

// Hardly anything stays loaded: the same story in the same frames, only read again and again.
void roomTest(const MadeGame& game) {
    std::vector<std::string> scenes[2];
    for (const int little : {0, 1}) {
        MadePlay play(game, nullptr, little != 0 ? 0x8000 : 0);  // two pictures of 64 x 64
        CHECK(play.toTitle() && play.play(1));
        for (int i = 0; i < 9; ++i) {
            CHECK(play.messageShown());
            play.frames(20);
            scenes[little].push_back(scene(play));
            CHECK(play.goOn());
        }
        CHECK(play.quickSave());
        CHECK(play.playToEnd());
        MadePlay next(game, play.saves, little != 0 ? 0x8000 : 0);
        CHECK(next.toTitle() && next.quickLoad() && next.messageShown());
        CHECK(play.noFaults("little room") && next.noFaults("little room, loaded"));
    }
    CHECK(scenes[0] == scenes[1]);
}

}  // namespace

void gamePlayTests() {
    for (const LucaGame which : madeGames) {
        const MadeGame game = longStory(which, 12);
        backTest(game);
        effectSaveTest(which);
        fingerTest(game);
        aheadTest(game);
        roomTest(game);
        lossTest(game);
    }
}

}  // namespace luca_tests

// A choice of a task's own (CustomSelect) in the whole engine: the base every game has for such tasks, with the smallest
// thinkable list of items.

#include "check.hpp"
#include "made_game.hpp"

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/tasks/custom_select.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace luca_tests {

using luca::Action;
using luca::CustomSelect;
using luca::Dialog;
using luca::Key;
using luca::LucaGame;
using luca::Op;

namespace {

constexpr int kAnswer = 6001;

class MadeSelect final : public CustomSelect {
public:
    explicit MadeSelect(luca::Engine& engine) : CustomSelect(engine) { takesInput = true; }

    bool stands() const { return startedWithParents() && !list_.pages.empty(); }
    int cursor() { return list_.pages.empty() ? -1 : list_.currentPage().cursor.item; }

    int turns = 0;
    void eachFrame() override { ++turns; }
    void say() { std::printf("turns %d focus %d running %d callback %d decided %d cursor %d current %d items %zu begins %d loadopen %d save %d input %d\n", turns, hasFocus(), list_.running, list_.inCallback, list_.decided, cursor(), list_.page, items_.size(), list_.begins, engine_.saveLoad().startedWithParents(), 0, takesInput); }
private:
    void showItems(const std::vector<luca::TaskChoiceItem>& items, int selected, bool) override {
        luca::ItemSelect::Page& page = list_.addPage();
        for (size_t i = 0; i < items.size(); ++i) {
            const luca::ItemCut cut{0, 0, 400, 40};
            luca::ItemSelect::Item& item = page.add(100, 100 + 60 * static_cast<int>(i), nullptr, cut, nullptr, cut, nullptr, cut);
            item.choice.value = items[i].number;
        }
        if (selected >= 0) page.cursor.item = selected;
        list_.start();
    }
    void hideItems() override { list_.unlink(); }
    bool decided() override {
        engine_.script().setVariable(command_.variable, list_.item().choice.value);
        engine_.script().context().choice.item = list_.item().choice.value;
        return true;
    }
};

// The engine of a game with that task as its first one, up to the choice.
struct Choosing {
    MadePlay play;
    std::unique_ptr<MadeSelect> select;

    explicit Choosing(const MadeGame& game, std::shared_ptr<MadeSaves> saves = nullptr) : play(game, std::move(saves)), select(std::make_unique<MadeSelect>(*play.engine)) {
        // Before App's INIT numbers the games' tasks. Behind the screen, and so behind the script: the last open task gets the input.
        play->tasks->setCurrent(&play->screen());
        play->tasks->addGameTask(*select, "task::Made");
        play->tasks->setCurrent(nullptr);
    }
    bool there() {
        const bool now = play.until([&] { return select->stands(); }, 600);
        play.frames(40);
        return now;
    }
    bool start() { return play.toTitle() && play.play(1) && play.goOn() && there(); }
};

// A key that does this.
Key keyFor(MadePlay& play, Action action) {
    for (int key = 0; key < 64; ++key) {
        if ((play->input->keys.of(action) & luca::bit(static_cast<Key>(key))) != 0) return static_cast<Key>(key);
    }
    CHECK(!"no key does it");
    return Key::Decide;
}

MadeGame gameOf(LucaGame which) {
    MadeGame game(which);
    game.tables["_task"] = Out().nul("task::Made").data;
    Assembler code(game.dialect);
    code.message("A line.");
    Out task;
    task.i16(1).i16(kAnswer).i16(0).i16(0).i16(1).i16(3);
    for (int i = 0; i < game.dialect.languages; ++i) task.text("The first$dThe second$dThe third");
    code.add(Op::TASK, task, 1);
    code.message("What comes after.");
    code.message("And that.");
    code.end();
    game.script("opening", code);
    return game;
}

// The answer is written, kept and asked for again when the player goes back.
void answerTest(const MadeGame& game) {
    Choosing at(game);
    CHECK(at.start());
std::printf("%s %s\n", at.play.state().c_str(), at.play->tasks->byScriptNumber(1) ? "task" : "none");
    at.play.press(Key::Down);
    at.play.frames(10);
at.select->say();
    CHECK(at.select->cursor() == 1);
    at.play.press(Key::Decide);
    CHECK(at.play.until([&] { return !at.play.open(*at.select); }, 300) && at.play.messageShown());
    CHECK(at.play->script().variable(kAnswer) == 1);
    at.play.press(Key::RewindOnce);
    CHECK(at.there());
    at.play.press(Key::Down);
    at.play.frames(10);
    at.play.press(Key::Decide);
    CHECK(at.play.until([&] { return !at.play.open(*at.select); }, 300) && at.play.messageShown());
    CHECK(at.play->script().variable(kAnswer) == 2);
    CHECK(at.play.playToEnd());
    CHECK(at.play.noFaults("a task's choice"));
}

void keysTest(const MadeGame& game) {
    const bool lunaria = game.game == LucaGame::Lunaria, cartagra = game.game == LucaGame::Cartagra;
    {   // Without a quick save the page itself says so in two games, the choice in the others.
        Choosing at(game);
        CHECK(at.start());
        at.play->script().setVariable(26005, 0);
        bool page = false;
        at.play.eachFrame = [&] { page = page || at.play.open(at.play->saveLoad()); };
        at.play->options->loadKey = 1;
        at.play.frames(2);
        at.play.press(keyFor(at.play, Action::QuickLoad));
        at.play.frames(60);
        CHECK(page == (lunaria || cartagra));
        CHECK(at.play.noFaults("quick load at a task's choice"));
    }
    {   // The question about the way back leaves skip mode alone in one.
        Choosing at(game);
        CHECK(at.start());
        at.play->script().marks.skipAsked = true;
        at.play.press(keyFor(at.play, Action::JumpBackward));
        CHECK(at.play.until([&] { return at.play.open(at.play->dialog()); }, 60));
        CHECK(at.play->script().marks.skipAsked == lunaria);
        at.play.press(Key::Cancel);
        at.play.frames(60);
        CHECK(at.play.noFaults("a jump at a task's choice"));
    }
    {   // A finger's flick down where no log may open: only CARTAGRA looks at the keys behind it.
        Choosing at(game);
        CHECK(at.start());
        at.select->rule(luca::TaskRule::NoLog) = true;
        at.play->options->saveKey = 1;
        at.play.frames(2);
        const Key save = keyFor(at.play, Action::QuickSave);
        const size_t before = at.play.saves->written.size();
        luca::Pointers& fingers = at.play->input->pointers;
        at.play->input->device = luca::Device::Touch;
        fingers.touchDown(1, 300.0f, 100.0f);
        for (int i = 1; i < 6; ++i) at.play.frames(1), fingers.touchMove(1, 300.0f, 100.0f + 60.0f * static_cast<float>(i));
        fingers.touchUp(1);
        at.play.hold(save, true);
        at.play.frames(1);
        at.play.hold(save, false);
        at.play.frames(60);
        CHECK(!at.play.open(at.play->messageLog()));
        CHECK((at.play.saves->written.size() > before) == cartagra);
        CHECK(at.play.noFaults("a flick at a task's choice"));
    }
}

}  // namespace

void gameCustomTests() {
    for (const LucaGame which : kMadeGames) {
        const MadeGame game = gameOf(which);
        answerTest(game);
        keysTest(game);
    }
}

}  // namespace luca_tests

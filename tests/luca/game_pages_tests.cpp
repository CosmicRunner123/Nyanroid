// The menus in the whole engine, on a made-up game: every row of every page of settings, the questions they ask, what is
// written of them, all pages of the title and of the system menu, and a player who presses whatever there is.

#include "check.hpp"
#include "made_game.hpp"

#include <algorithm>
#include <cstring>
#include <random>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/early_config_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/texture_store.hpp"

namespace luca_tests {

using luca::Dialog;
using luca::FiberTask;
using luca::Key;
using luca::LucaGame;
using luca::Op;
using luca::Options;
using luca::OptionsPage;

namespace {

MadeGame storyOf(LucaGame which, int lines) {
    MadeGame game(which);
    Assembler code(game.dialect);
    code.picture(0, 0, 700);
    code.draw(10);
    for (int i = 0; i < lines; ++i) code.message("Line " + std::to_string(i) + ", which goes on for a while.", i + 1);
    code.end();
    game.script("opening", code);
    return game;
}

OptionsPage& pageOf(MadePlay& play) {
    luca::ItemSelect::Page* page = const_cast<luca::ItemSelect&>(play->optionsMenu().list()).pageAt(play->optionsMenu().list().page);
    return *page->options;
}

bool toOptions(MadePlay& play) {
    const bool opened = play->openOptions() && play.until([&] { return play.open(play->optionsPage()); }, 300);
    play.frames(60);
    return opened;
}

bool closed(MadePlay& play, const luca::Task& page) {
    for (int i = 0; i < 5 && play.open(page); ++i) {
        play.press(Key::Cancel);
        play.until([&] { return !play.open(page); }, 120);
    }
    return !play.open(page);
}

// ---- settings

// Changes the row under the cursor with a key. The boxes that some settings open go by themselves or with Enter; what they do
// to the screen meanwhile is looked at.
void turn(MadePlay& play, Key key, bool font) {
    const int before = play->fonts->face(), wanted = play->options->font, second = play->options->secondFont;
    play.press(key, 2);
    // The Chinese texts' own: the same box, and the next key counts only when it has gone.
    if (font && play->options->secondFont != second) CHECK(play.until([&] { return !play.open(play->dialog()) && play->app().menuShade().value() == 0; }, 200));
    if (font && play->options->font != wanted) {
        // The box over the shade; the other face comes when both stand, not before.
        bool box = false, early = false;
        CHECK(play.until([&] {
            const bool shaded = play->app().menuShade().value() == 255;
            box = box || (play.open(play->dialog()) && play->dialog().kind == Dialog::kNotice && shaded);
            early = early || (play->fonts->face() != before && !box);
            return play->fonts->face() == play->options->font;
        }, 200));
        CHECK(box && !early);
        CHECK(play.until([&] { return !play.open(play->dialog()) && play->app().menuShade().value() == 0; }, 200));
    }
    for (int i = 0; i < 20 && play.open(play->dialog()); ++i) play.press(Key::Decide), play.frames(20);
    CHECK(!play.open(play->dialog()));
}

// A language that is asked for before the first frame, with settings on the disk that have another: the options have it too.
void languageAskedAtStartTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle());
    const std::vector<luca::Language> all = play->languages();
    if (all.size() < 2) return;
    play->setLanguage(all[1]);
    play.frames(30);
    CHECK(toOptions(play));
    play.press(Key::Escape);
    play.frames(60);
    MadePlay later(game, play.saves);
    CHECK(later->language == all[1]);
    later->setLanguage(all.front());
    CHECK(later.toTitle());
    CHECK(later->language == all.front());
    CHECK_EQ(later->options->language, static_cast<int>(all.front()));
    CHECK_EQ(later->options->languageIndex, 0);
}

// Every row that can be changed changes with a key and goes back with the other one.
void rowsTest(const MadeGame& game, bool inStory) {
    MadePlay play(game);
    CHECK(play.toTitle());
    if (inStory) CHECK(play.play(1) && play.messageShown());
    CHECK(toOptions(play));
    const int pages = play->optionsMenu().list().pageCount();
    CHECK(pages >= 8);
    int changed = 0;
    for (int page = 0; page < pages; ++page) {
        CHECK(play->optionsMenu().list().page == page);
        for (size_t i = 0; i < pageOf(play).rows().size(); ++i) {
            OptionsPage& shown = pageOf(play);
            OptionsPage::Row& row = shown.row(static_cast<int>(i));
            if (row.hidden() || row.grey || row.fixed || row.places < 2) continue;
            const bool font = row.value == &play->options->font || row.value == &play->options->secondFont;
            const auto pressed = [&](Key key) {
                shown.selected = static_cast<int>(i);
                play.frames(2);
                turn(play, key, font);
            };
            const int was = *row.value;
            if (was == row.lowest + row.span) pressed(Key::Left), pressed(Key::Right);
            else pressed(Key::Right), pressed(Key::Left);
            CHECK(*row.value == was);
            pressed(was == row.lowest + row.span ? Key::Left : Key::Right);
            if (*row.value != was) ++changed;
        }
        play.press(Key::PageDown);
        play.frames(40);
    }
    CHECK(changed > 25);
    CHECK(closed(play, play->optionsPage()));
    CHECK(play.noFaults("settings"));
}

// Everything goes back to the start values if the player says so. The box comes from below.
void defaultsTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && toOptions(play));
    play->optionsMenu();
    const int page = 2;  // the speeds of the texts
    for (int i = 0; i < page; ++i) play.press(Key::PageDown), play.frames(40);
    CHECK(play->optionsMenu().list().page == page);
    const int start = play->options->textSpeed;
    for (const bool yes : {false, true}) {
        pageOf(play).selected = 0;
        play.press(Key::Right);
        const int changed = play->options->textSpeed;
        CHECK(changed != start);
        play.press(Key::PadX, 2);
        CHECK(play.until([&] { return play.open(play->dialog()); }, 60));
        CHECK(play->dialog().kind == Dialog::kQuestion);
        CHECK(play->dialog().slideY == static_cast<float>(play->app().height));
        play.frames(60);
        if (yes) play.press(Key::Left);  // the cursor stands on "No"
        play.press(yes ? Key::Decide : Key::Cancel);
        CHECK(play.until([&] { return !play.open(play->dialog()); }, 200));
        CHECK(play->dialog().fromBelow || !play.open(play->dialog()));
        play.frames(10);
        if (yes) CHECK(play->options->textSpeed == start);
        if (!yes) {
            CHECK(play->options->textSpeed == changed);
            play.press(Key::Left);
            CHECK(play->options->textSpeed == start);
        }
    }
    CHECK(play.noFaults("defaults"));
}

// The settings are written within a second, as they are then, and the next start has them.
void writtenTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && toOptions(play));
    play.press(Key::PageDown), play.frames(40), play.press(Key::PageDown), play.frames(40);
    play.frames(70);
    play.saves->written.clear();
    pageOf(play).selected = 0;
    play.press(Key::Right, 1);
    CHECK(play.until([&] { return !play.saves->written.empty(); }, 70));
    play.saves->written.clear();
    play.press(Key::Right, 1);
    CHECK(play.saves->written.empty());  // once a second
    const int speed = play->options->textSpeed;
    play->options->characterWait = 11;  // changed after the settings were built
    CHECK(play.until([&] { return !play.saves->written.empty(); }, 70));
    CHECK(play.saves->files.count("config.dat") != 0);
    play.saves->written.clear();
    play.frames(130);
    CHECK(play.saves->written.empty());  // nothing new, nothing written
    MadePlay next(game, play.saves);
    CHECK(next.toTitle());
    CHECK(next->options->textSpeed == speed);
    CHECK(next->options->characterWait == 11);
}

// LITBUS_WIN32.exe's page of settings, which is another class: every row there with the keys, one step and back.
void earlyRowsTest(const MadeGame& game, bool inStory) {
    MadePlay play(game);
    CHECK(play.toTitle());
    if (inStory) CHECK(play.play(1) && play.messageShown());
    CHECK(toOptions(play));
    const auto pages = luca::early_config::pageRows();
    size_t changed = 0, rows = 0;
    for (size_t page = 0; page < pages.size(); ++page) {
        const auto values = [&] {
            std::vector<int> all;
            luca::Options& options = *play->options;
            for (const auto& row : pages[page]) all.push_back(row.character >= 0 ? options.characterVolume.at(static_cast<size_t>(row.character)) : row.value(options));
            return all;
        };
        const auto differences = [&](const std::vector<int>& a, const std::vector<int>& b) {
            int n = 0;
            for (size_t i = 0; i < a.size(); ++i) n += a[i] != b[i] && !(i > 0 && pages[page][i].value && &pages[page][i].value(*play->options) == &pages[page][i - 1].value(*play->options));  // two rows can show one setting
            return n;
        };
        std::vector<bool> seen(pages[page].size());
        for (size_t i = 0; i < pages[page].size(); ++i) {
            const std::vector<int> before = values();
            Key back = Key::Left;
            play.press(Key::Right), play.frames(20);
            if (values() == before) back = Key::Right, play.press(Key::Left), play.frames(20);
            const std::vector<int> after = values();
            CHECK(differences(before, after) <= 1);
            for (size_t k = 0; k < after.size(); ++k)
                if (after[k] != before[k]) seen[k] = true;
            if (after != before) play.press(back), play.frames(20);
            CHECK(values() == before);
            play.press(Key::Down), play.frames(20);
        }
        rows += seen.size(), changed += static_cast<size_t>(std::count(seen.begin(), seen.end(), true));
        play.press(Key::PageDown), play.frames(50);
    }
    CHECK(changed + 4 >= rows);  // a few aren't there or have one value
    CHECK(closed(play, play->optionsPage()));
    play.frames(60);
    if (inStory) CHECK(play.goOn());
    CHECK(play.noFaults("the settings"));
}

// Its question for the settings of the start, and what it writes.
void earlyDefaultsTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && toOptions(play));
    const auto pages = luca::early_config::pageRows();
    const auto speeds = std::find_if(pages.begin(), pages.end(), [&](const auto& page) { return page.front().value && &page.front().value(*play->options) == &play->options->textSpeed; });
    CHECK(speeds != pages.end());
    for (auto i = pages.begin(); i < speeds; ++i) play.press(Key::PageDown), play.frames(50);
    const int start = play->options->textSpeed;
    play.saves->written.clear();
    play.press(Key::Right), play.frames(10);
    if (play->options->textSpeed == start) play.press(Key::Left);
    const int changed = play->options->textSpeed;
    CHECK(changed != start);
    CHECK(play.until([&] { return !play.saves->written.empty(); }, 70));
    for (const bool yes : {false, true}) {
        play.press(Key::PadX, 2);
        CHECK(play.until([&] { return play.open(play->dialog()); }, 60));
        CHECK(play->dialog().kind == Dialog::kQuestion);
        play.frames(60);
        if (yes) play.press(Key::Left);
        play.press(yes ? Key::Decide : Key::Cancel);
        CHECK(play.until([&] { return !play.open(play->dialog()); }, 200));
        play.frames(30);
        CHECK(play->options->textSpeed == (yes ? start : changed));
        if (yes) continue;
        MadePlay next(game, play.saves);
        CHECK(next.toTitle() && next->options->textSpeed == changed);
    }
    CHECK(closed(play, play->optionsPage()));
    CHECK(play.noFaults("the settings of the start"));
}

// The language is changed wherever the player is, and the next start has it.
void languageTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle());
    const auto all = play->languages();
    const auto through = [&] {
        for (const luca::Language one : all) {
            play->setLanguage(one);
            play.frames(20);
            CHECK(play->language == one && play->options->language == static_cast<int>(one));
        }
    };
    through();
    CHECK(toOptions(play));
    through();
    CHECK(closed(play, play->optionsPage()));
    CHECK(play.play(1) && play.messageShown());
    through();
    CHECK(play.goOn());
    play->setLanguage(all.front());
    play.frames(130);
    MadePlay next(game, play.saves);
    CHECK(next.toTitle() && next->language == all.front());
    CHECK(play.noFaults("languages"));
}

// ---- pages

// Every page of the title and of the system menu, opened for itself, turned a little and closed again. `room`: for what is loaded.
// `losesEvery`: MadePlay's.
void menusTest(const MadeGame& game, size_t room, int losesEvery = 0) {
    MadePlay play(game, nullptr, room);
    play.losesEvery = losesEvery;
    CHECK(play.toTitle());
    play.frames(200);
    int opened = 0;
    for (FiberTask* child : play->titleMenu().children()) {
        luca::Task* const page = dynamic_cast<luca::Task*>(child);
        if (page == nullptr || (game.game == LucaGame::SummerPocketsRB && page->name() == "TitleMovie")) continue;  // its film isn't known
        // It has no film here and closes itself; drawn before that, which it is when its files take longer, it divides by their number.
        if (losesEvery != 0 && page->name() == "task::Movies") continue;
        page->start();
        play.frames(80);
        if (!play.open(*page)) continue;
        ++opened;
        for (const Key key : {Key::Down, Key::Right, Key::PageDown, Key::Up, Key::Left, Key::PageUp}) play.press(key), play.frames(20);
        CHECK(closed(play, *page));
        play.frames(60);
        if (!play.noFaults(std::string("a page of the title"))) break;
    }
    CHECK(opened >= 2);
    CHECK(play.play(1) && play.messageShown() && play.goOn() && play.messageShown());
    for (const Key key : {Key::Cancel, Key::Up, Key::F1, Key::Escape}) {
        play.press(key);
        play.frames(60);
        for (int i = 0; i < 6 && play->tasks->active() != &play->script() && play->tasks->active() != &play->messageWin(); ++i) play.press(Key::Cancel), play.frames(60);
    }
    CHECK(play.goOn());
    CHECK(play.noFaults("the pages over the story"));
}

// A place of the save page: saved, saved over, loaded from the title, let go.
void savePageTest(const MadeGame& game) {
    std::string kept;
    auto saves = std::make_shared<MadeSaves>();
    const auto pageOpens = [](MadePlay& play, int mode) {
        play->saveLoad().startWithMode(mode);
        const bool there = play.until([&] { return play.open(play->saveLoad()) && play->saveLoad().shown(); }, 120);
        play.frames(60);
        return there;
    };
    const auto files = [&] {
        int n = 0;
        for (const auto& [name, data] : saves->files) n += name.size() > 5 && name.ends_with(".dat") && name.starts_with("data") && name != "data000.dat";
        return n;
    };
    {
        MadePlay play(game, saves);
        CHECK(play.toTitle() && play.play(1) && play.goOn() && play.messageShown());
        play.frames(60);
        const int before = files();
        CHECK(pageOpens(play, luca::SaveLoad::kSave));
        play.press(Key::Decide);
        CHECK(play.answer(false));
        CHECK(files() == before);
        play.frames(60);
        play.press(Key::Decide);
        CHECK(play.answer(true));
        play.frames(100);
        CHECK(files() == before + 1);
        CHECK(closed(play, play->saveLoad()));
        play.frames(60);
        CHECK(play.goOn() && play.messageShown());
        play.frames(60);
        // Over the same one, two lines on: asked, and the file changes.
        const auto old = saves->files;
        CHECK(pageOpens(play, luca::SaveLoad::kSave));
        play.press(Key::Decide);
        CHECK(play.answer(true));
        play.frames(100);
        CHECK(files() == before + 1 && saves->files != old);
        CHECK(closed(play, play->saveLoad()));
        kept = play.state();
        CHECK(play.noFaults("saving on the page"));
    }
    MadePlay next(game, saves);
    CHECK(next.toTitle());
    CHECK(pageOpens(next, luca::SaveLoad::kLoad));
    next.press(Key::Decide);
    CHECK(next.answer(true));
    CHECK(next.until([&] { return next.open(next->script()) && next->script().rebuildStep == 0 && !next.open(next->saveLoad()); }, 400) && next.messageShown());
    next.frames(60);
    CHECK(next.state() == kept);
    const int before = files();
    CHECK(pageOpens(next, luca::SaveLoad::kSave));
    next.press(Key::PadX);
    CHECK(next.answer(true));
    next.frames(60);
    CHECK(files() == before - 1);
    CHECK(closed(next, next->saveLoad()));
    CHECK(next.goOn());
    CHECK(next.noFaults("loading from the page"));
}

// The page of LITBUS_WIN32.exe, which moves its cursor and its pages itself: the keys, the mouse, the arrows, the page numbers, and
// the quick save's own page.
// LITBUS_WIN32.exe 0x49a360: a question begins on "no", or with the mouse on "yes"; what is chosen blinks for 25 frames, the box fades
// for 12.
void earlyDialogTest(const MadeGame& game) {
    using luca::Dialog;
    MadePlay play(game);
    CHECK(play.toTitle());
    Dialog& dialog = play->dialog();
    const luca::LanguageStrings words{u"Really?", u"Really?", u"Really?"};
    const auto asks = [&](int kind, int snap) {
        play->options->snapPointer = snap;
        dialog.ask(kind, words);
        play.frames(20);
        return play.open(dialog) && dialog.answer == -1;
    };
    // How many frames go by until it is gone.
    const auto gone = [&] {
        int count = 0;
        while (play.open(dialog) && count < 200) play.frames(1), ++count;
        return count;
    };
    CHECK(asks(Dialog::kQuestion, 0));
    play.press(Key::Decide, 1);
    CHECK(dialog.answer == 2 && dialog.list.running && !dialog.leaving);
    const int whole = gone();
    CHECK(whole >= 35 && whole <= 39);
    CHECK(asks(Dialog::kQuestion, 0));
    play.press(Key::Left);
    play.press(Key::Decide);
    CHECK(dialog.answer == 1);
    gone();
    CHECK(asks(Dialog::kQuestion, 0));
    play.press(Key::Right);  // round
    play.press(Key::Decide);
    CHECK(dialog.answer == 1);
    gone();
    // The cancel key doesn't blink.
    CHECK(asks(Dialog::kQuestion, 1));
    play.press(Key::Escape, 1);
    CHECK(dialog.answer == 0 && dialog.leaving);
    CHECK(gone() <= 14);
    // A finger on a button; one beside them does nothing.
    CHECK(asks(Dialog::kQuestion, 1));
    play.tap(640.0f, 100.0f);
    CHECK(dialog.answer == -1);
    play.tap(760.0f, 390.0f);
    play.frames(3);
    CHECK(dialog.answer == 2);
    gone();
    // The box goes on to the other side after a yes; from below it goes back there.
    CHECK(asks(Dialog::kQuestion, 0));
    dialog.slideX = 1280.0f;
    play.press(Key::Left);
    play.press(Key::Decide);
    CHECK(dialog.slideX == -1280.0f);
    gone();
    // A message goes with any touch, a notice stays, a list goes round and can't be left.
    CHECK(asks(Dialog::kMessage, 0));
    play.tap(10.0f, 10.0f);
    play.frames(2);
    CHECK(dialog.answer == 1);
    CHECK(gone() < 20);
    CHECK(asks(Dialog::kNotice, 0));
    play.press(Key::Decide);
    play.press(Key::Escape);
    CHECK(play.open(dialog) && dialog.answer == -1);
    dialog.end();
    const luca::LanguageStrings rows{u"One\nTwo\nThree", u"One\nTwo\nThree", u"One\nTwo\nThree"};
    dialog.ask(Dialog::kList, rows);
    play.frames(40);
    play.press(Key::Escape);
    CHECK(play.open(dialog) && dialog.answer == -1);
    play.press(Key::Up);
    play.press(Key::Decide);
    CHECK(dialog.answer == 3);
    gone();
    CHECK(!play.open(dialog) && play.noFaults("early dialog"));
}

void earlySavePageTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(1) && play.messageShown());
    play.frames(60);
    // 0x515050: the chapter is the first string variable's, number 0. (Behind the first line there is room for nothing.)
    play->scriptMachine().strings.setConstant(0, 90, {u"First\ntwo", u"English"});
    play->script().context().strings.choice(0).numbers = {90, 90, 90};
    CHECK(play.quickSave());
    play.frames(60);
    const luca::SaveInfo& kept = play->saveDataMan().save(play->saveDataMan().quick()).info();
    CHECK(kept.pages[0].chapter == "First" && kept.pages[1].chapter == "English");
    luca::SaveLoad& page = play->saveLoad();
    const auto opens = [&](int mode) {
        page.startWithMode(mode);
        const bool there = play.until([&] { return play.open(page) && page.shown(); }, 120);
        play.frames(60);
        return there;
    };
    const auto after = [&](Key key) {
        play.press(key);
        play.frames(40);
        return page.chosenPlace();
    };
    // Saving: ten pages, and it begins at the first place without a save anywhere.
    CHECK(opens(luca::SaveLoad::kSave));
    CHECK(page.chosenPlace() == 1);
    CHECK(after(Key::Left) == 5 && after(Key::Right) == 1);  // round on its page
    CHECK(after(Key::Up) == 16 && after(Key::Down) == 1 && after(Key::Down) == 6);
    CHECK(after(Key::PageDown) == 26 && after(Key::PageUp) == 6 && after(Key::PageUp) == 186 && after(Key::PageDown) == 6);
    CHECK(after(Key::Digit2) == 26 && after(Key::Digit0) == 186);
    CHECK(after(Key::Q) == 186);  // no page of the quick save here
    CHECK(after(Key::Digit1) == 6);
    // A finger on another cell, the arrows, the page numbers.
    const auto tapped = [&](float x, float y) {
        play.tap(x, y);
        play.frames(60);
        return page.chosenPlace();
    };
    CHECK(tapped(1270.0f, 400.0f) == 26);
    CHECK(tapped(10.0f, 400.0f) == 6);
    play.tap(54.0f + 2.0f * 236.0f + 30.0f, 146.0f + 136.0f + 30.0f);
    play.frames(60);
    CHECK(page.chosenPlace() == 8 && play.open(play->dialog()));  // the cell is taken at once
    CHECK(play.answer(false));
    play.frames(60);
    CHECK(play.open(page) && !page.asking());
    CHECK(closed(play, page));
    play.frames(60);

    // Loading: the quick save has the page behind the ten.
    CHECK(opens(luca::SaveLoad::kLoad));
    CHECK(page.chosenPlace() == 201);
    CHECK(after(Key::Left) == 201 && after(Key::Up) == 201);
    CHECK(after(Key::PageDown) == 1 && after(Key::PageUp) == 201 && after(Key::Digit3) == 41 && after(Key::Q) == 201);
    CHECK(after(Key::Digit3) == 41 && after(Key::Tab) == 201);  // the newest
    play.press(Key::Delete);
    CHECK(play.answer(true));
    play.frames(60);
    CHECK(play.open(page) && page.chosenPlace() == 1 && play->saveDataMan().quickLoad() == 0);
    CHECK(after(Key::PageUp) == 181);  // it is gone
    CHECK(closed(play, page));
    play.frames(60);
    CHECK(play.goOn());
    CHECK(play.noFaults("the old save page"));
}

// ---- anything

// Keys, clicks, fingers, what the program around the engine may ask for, and the device's pictures lost now and then. It ends
// nowhere, and there is always a way back to the title.
void anythingTest(const MadeGame& game, unsigned seed) {
    std::mt19937 random(seed);
    const auto below = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    MadePlay play(game);
    CHECK(play.toTitle());
    if (seed % 2 != 0) CHECK(play.play(1));
    const std::vector<Key> often{Key::Decide, Key::Decide, Key::Decide, Key::Down, Key::Down, Key::Up, Key::Left, Key::Right, Key::Cancel};
    for (int turn = 0; turn < 90 && !play.host.over; ++turn) {
        const float x = static_cast<float>(below(play->width)), y = static_cast<float>(below(play->height));
        const float x2 = static_cast<float>(below(play->width)), y2 = static_cast<float>(below(play->height));
        const int what = below(20);
        if (what < 8) play.press(often[static_cast<size_t>(below(static_cast<int>(often.size())))], 1 + below(4));
        else if (what < 13) play.press(static_cast<Key>(below(61)), 1 + below(6));
        else if (what < 15) play.click(x, y, below(5) != 0 ? luca::Mouse::Left : luca::Mouse::Right);
        else if (what < 17) play.tap(x, y);
        else if (what == 17) play.swipe(x, y, x2, y2, 3 + below(20));
        else if (what == 18) {
            const auto all = play->languages();
            switch (below(5)) {
                case 0: play->suspend(); break;
                case 1:
                    play->openOptions();
                    break;
                case 2: play->setSkip(true); break;
                case 3: play->setLanguage(all[static_cast<size_t>(below(static_cast<int>(all.size())))]); break;
                default: play->returnToTitle(); break;
            }
        } else {
            play.frames(1);
            play.host.lose();
            play->textures->restore();
        }
        play.frames(1 + below(12) + (below(8) == 0 ? below(80) : 0));
    }
    CHECK(play.noFaults("anything, seed " + std::to_string(seed)));
}

// Quick load without a quick save: a box says so, in LITBUS_WIN32.exe a sound alone. The story stands as before.
void noQuickSaveTest(const MadeGame& game) {
    MadePlay play(game);
    CHECK(play.toTitle() && play.play(1) && play.messageShown());
    play.frames(60);
    play->saveLoad().startWithMode(luca::SaveLoad::kQuickLoad);
    play.frames(60);
    CHECK(play.open(play->dialog()) == (game.game != LucaGame::LittleBusters));
    CHECK(!play.open(play->saveLoad()));
    for (int i = 0; i < 3 && play.open(play->dialog()); ++i) play.press(Key::Decide), play.frames(60);
    CHECK(play.goOn() && play.messageShown());
    CHECK(play.noFaults("no quick save"));
}

}  // namespace

void gamePagesTests() {
    for (const LucaGame which : madeGames) {
        const MadeGame game = storyOf(which, 6);
        if (which == LucaGame::LittleBusters) {
            earlyRowsTest(game, false);
            earlyRowsTest(game, true);
            earlyDefaultsTest(game);
            earlyDialogTest(game);
            earlySavePageTest(game);
        } else {
            languageAskedAtStartTest(game);
            rowsTest(game, false);
            rowsTest(game, true);
            defaultsTest(game);
            writtenTest(game);
        }
        languageTest(game);
        savePageTest(game);
        noQuickSaveTest(game);
        menusTest(game, 0);
        menusTest(game, 0x8000);  // two small pictures
        menusTest(game, 0, 7);
        menusTest(game, 0x8000, 11);
        for (unsigned seed = 1; seed < 5; ++seed) anythingTest(game, seed);
    }
}

}  // namespace luca_tests

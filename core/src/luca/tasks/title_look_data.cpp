// The titles of LOOPERS.exe and SummerPocketsRB.exe. Their code is encrypted on disk and was not read, so NOTHING here is
// from their code: not checked in LOOPERS.exe, not checked in SummerPocketsRB.exe. What is here comes from
//   Data:   the title pictures in their archives (which there are, their sizes, where they hold something), the classes,
//           the function sizes and the constants in the plain parts of the exes;
//   fitted: places worked out from those pictures;
//   guess:  everything else: the order of things and the steps are Kanon.exe's, whose title has the same parts (a ground,
//           a sheet of entries standing in a row, two pages).
// Every number of the rules says which of the three it is. A PC screenshot of each title would settle the guesses.
//
// Known to be missing (the pictures are there, what the exes do with them is not known):
//   TODO LOOPERS.exe: the title's opening (its StartEffect, vtable 0x140444c38), the pictures of the arrows, the bar, the
//        fragments and the three lines of the extras; the page's own sounds.
//   TODO SummerPocketsRB.exe: the motion behind the entries (the game's task TitleShowAnime and two moving pictures; the script
//        behind a new game keeps how far the player is in variable 6003: 0, 1, 2, probably for that), the last row of the
//        sheet (when it is shown is not known), the entry of the records (the game's own task, not ported).

#include <algorithm>
#include <string>
#include <vector>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

enum class Opens { Scenario, SaveLoad, Chapters, Options, Manual, Exit, Gallery, Music, NextPage, FirstPage, Nothing };

struct DataTitleRules {
    struct Placed {
        int id, x, y;
    };
    struct Cell {
        int page;
        Opens opens;
        int x;             // on the screen
        int cutX, cutRow;  // on the sheet; the row counts in entryHeight
        int width;
        int story = 0;     // for Opens::Scenario: which one, see storyVariable
    };
    struct Arrow {
        int x, y;
        ItemCut normal, over;
    };

    // The title's own sounds of the archive; 0 = the system's.
    int cancelSound = 0, enterSound = 0, startSound = 0, cursorSound = 0;

    std::vector<Placed> back;      // from the lowest up; the first one is the picture MAIN waits for
    int underEntries = 0;          // a band as wide as the screen, at the entries' height; 0 = none
    uint32_t underLight = 0;       // instead of the band: a rectangle of this colour that fades out at both sides
    int overEntries = 0;           // the same, drawn over them
    int sheet = 0;                 // the entries
    int overSheet = 0;             // the look under the cursor, if it has a sheet of its own
    int glowSheet = 0;             // what glows under that look, if there is one
    int overRows = 0;              // on the sheet itself: how many rows below the plain look the lit one is
    int entriesY = 0, entryHeight = 0;
    std::vector<Cell> cells;       // at the beginning
    // The entries once the player has got further, the furthest first: the first set counts whose variables are all set.
    struct Further {
        std::vector<int> variables;
        std::vector<Cell> cells;
        std::vector<Placed> ground{};  // in place of the first picture of `back`
    };
    std::vector<Further> further;
    int storyVariable = 0;         // says to the script which entry it was started by; 0: there is only one
    uint64_t firstScript = 0;      // where the exe has the name of the script a new game begins with
    int arrows = 0;                // 0: entries turn the pages
    Arrow back1, forth;            // to the first page, to the second one
    int music = 0;
    bool whiteIntoScenario = false;
    int coverGoes = 90;            // frames
    int leaveFrames = 60, musicOut = 58;
};

// LOOPERS.exe. Data: the pictures 60047..60054 of its SYSCG (1920x1080 screen): the ground (screen-sized), the name
// (1184x300), a sheet of ten entries in two rows of 114 (plain, lit), a band and a mask of 1920x114.
DataTitleRules loopersTitleRules() {
    DataTitleRules r;
    r.back = {
        {60049, 0, 0},      // Data: as large as the screen
        {60050, 368, 644},  // fitted, to within 4: a small picture of the title in the game's own manual; in the middle of the screen
    };
    r.underEntries = 60052;
    r.overEntries = 60053;
    r.sheet = 60051;
    r.overRows = 1;      // Data: the sheet has two rows
    r.entryHeight = 114;  // Data: half the sheet, and the height of band and mask
    r.entriesY = 940;     // fitted, to within 4: the same picture
    // Data: 58, 292, 500, 814 stand together as one constant in the exe (0x14044af40). They are where the first four entries
    // begin if the sheet is cut in the middle between its words and the first page's part of it, 0 to 1804, stands in the
    // middle of the screen.
    // fitted: the other cells, by the same rule. The second page's part is the rest of the sheet, 1804 to its end at 2688;
    // that it ends half a gap behind the last word speaks for the rule there, too. The order is the sheet's.
    r.cells = {
        {0, Opens::Scenario, 58, 0, 0, 234},     {0, Opens::SaveLoad, 292, 234, 0, 208}, {0, Opens::Chapters, 500, 442, 0, 314},
        {0, Opens::Options, 814, 756, 0, 300},   {0, Opens::Manual, 1114, 1056, 0, 291}, {0, Opens::NextPage, 1405, 1347, 0, 275},
        {0, Opens::Exit, 1680, 1622, 0, 182},
        {1, Opens::Gallery, 518, 1804, 0, 336},  {1, Opens::Music, 854, 2140, 0, 266},   {1, Opens::FirstPage, 1120, 2406, 0, 282},
    };
    // Data: the name stands behind the chapters' names, as in LUNARiA.exe (0x1404970f0), and the script calls all chapters one
    // after the other. (The first script of the archive, which LUNARiA.exe and Kanon.exe take, is the first chapter itself
    // here: the game would end behind it.)
    r.firstScript = 0x14043fb88;
    r.music = 100001;  // guess: the first track. Which one the title plays is in the code.
    r.whiteIntoScenario = false;  // guess: LUNARiA.exe's, the nearest exe in time
    return r;
}

// SummerPocketsRB.exe. Data: the pictures 60088..60096 of its SYSCG: three sheets of 1920x456 with the same six rows of 76
// (light, dark, a white glow), two screen-sized pictures with one line at the bottom, arrows of 68x68 (two by two).
DataTitleRules summerPocketsTitleRules() {
    DataTitleRules r;
    // The exe has a task of its own for what is behind the entries (TitleShowAnime, which moves the pieces of a cut up sky, and two
    // moving pictures). Data: the pictures that are named for the title's ground (1920 square, the figures at the bottom) and for its
    // name. guess: that they rest here with their lower edge at the screen's (so the figures stand in the manual's picture, too).
    r.back = {
        {25179, 0, -840},
        {25160, 0, 0},  // fitted: the title in the game's own manual. Its place is in the picture's header
        {60090, 0, 0},  // Data: as large as the screen. guess: that it is the first of the two that is shown
    };
    r.underLight = 0x66ffffff;  // fitted: the title in the manual. (The picture that is named for a bar, 60089, looks otherwise.)
    r.sheet = 60092;
    r.overSheet = 60094;  // guess: the dark sheet is the look under the cursor
    r.glowSheet = 60095;  // guess: and the white one glows under it, as Kanon.exe's third row does
    r.entryHeight = 76;   // Data: the rows of the sheets
    r.entriesY = 327;     // fitted, to within 4: a small picture of the title in the game's own manual
    // fitted: the sheets are as wide as the screen and every row is centred, so an entry stands where it is on the sheet;
    // a cell is the word and half the gap to its neighbours.
    using Cells = std::vector<DataTitleRules::Cell>;
    const Cells extras = {
        {1, Opens::Gallery, 420, 420, 4, 380}, {1, Opens::Music, 800, 800, 4, 330}, {1, Opens::Nothing, 1130, 1130, 4, 370},
    };
    const auto withExtras = [&extras](Cells cells) {
        cells.insert(cells.end(), extras.begin(), extras.end());
        return cells;
    };
    r.cells = withExtras({
        {0, Opens::Scenario, 176, 176, 0, 300}, {0, Opens::SaveLoad, 476, 476, 0, 279}, {0, Opens::Options, 755, 755, 0, 362},
        {0, Opens::Manual, 1117, 1117, 0, 360}, {0, Opens::Exit, 1477, 1477, 0, 268},
    });
    // Data: the sheet has a row where a second story stands in the place of the first, one where a third does, and one with all
    // three. The script behind a new game (its name stands among the title's strings) goes to the second story if variable 6004
    // is 1 and to the third if it is 2, and no script ever sets it: so it comes from the title. The same script sets a variable
    // at the end of each of the seven parts of the first story (12003 to 12006, 12573 to 12575), of the second (12007) and of
    // the third (12008).
    // guess: that a row follows as soon as the story before it is done.
    // Data: the archive has four sounds that are named for the title, and by its method tables the title gives its list a function
    // for sounds (Kanon.exe's, LUNARiA.exe's and AIR.exe's title has none, CARTAGRA.exe's has). guess: that of the two for a
    // choice the long one, of six seconds, begins a story.
    r.cancelSound = 37;
    r.enterSound = 38;
    r.startSound = 39;
    r.cursorSound = 40;
    r.storyVariable = 6004;
    r.further = {
        {{12008},
         withExtras({
             {0, Opens::Scenario, 175, 175, 3, 218, 0}, {0, Opens::Scenario, 393, 393, 3, 198, 1}, {0, Opens::Scenario, 591, 591, 3, 208, 2},
             {0, Opens::SaveLoad, 799, 799, 3, 199},    {0, Opens::Options, 998, 998, 3, 282},     {0, Opens::Manual, 1280, 1280, 3, 279},
             {0, Opens::Exit, 1559, 1559, 3, 187},
         }),
         {{25180, 0, -840}}},  // guess: the picture with the butterflies, once all is done
        {{12007},
         withExtras({
             {0, Opens::Scenario, 182, 182, 2, 289, 2}, {0, Opens::SaveLoad, 471, 471, 2, 280}, {0, Opens::Options, 751, 751, 2, 362},
             {0, Opens::Manual, 1113, 1113, 2, 359},    {0, Opens::Exit, 1472, 1472, 2, 268},
         }),
         {{25178, 0, 0}}},  // guess: the sky above the mirrored sky belongs to the third story
        {{12003, 12004, 12005, 12006, 12573, 12574, 12575},
         withExtras({
             {0, Opens::Scenario, 185, 185, 1, 280, 1}, {0, Opens::SaveLoad, 465, 465, 1, 280}, {0, Opens::Options, 745, 745, 1, 362},
             {0, Opens::Manual, 1107, 1107, 1, 360},    {0, Opens::Exit, 1467, 1467, 1, 268},
         })},
    };
    // Data: the name stands among the title's strings, between a page's and those of the developers' parts. (The first script of
    // the archive is the developers' own menu here.)
    r.firstScript = 0x1406fd928;
    r.arrows = 60088;
    // fitted: as Kanon.exe's arrows stand to its rows: one at the right end of the first page, one left of the second.
    r.back1 = {352, 331, {0, 0, 68, 68}, {0, 68, 68, 68}};
    r.forth = {1745, 331, {68, 0, 68, 68}, {68, 68, 68, 68}};
    r.music = 100076;  // fitted: the track the archive names as this release's title piece
    r.whiteIntoScenario = true;  // guess: Kanon.exe's, one month older
    return r;
}

class DataTitleLook final : public TitleLook {
public:
    DataTitleLook(TitleMenu& title, DataTitleRules rules) : TitleLook(title), rules_(std::move(rules)) {}

    void listFiles(FileList& files) override {
        files.add(FileKind::Music, rules_.music);
        for (const auto& picture : rules_.back) files.add(FileKind::Images, picture.id);
        for (const auto& further : rules_.further)
            for (const auto& picture : further.ground) files.add(FileKind::Images, picture.id);
        for (const int id : {rules_.underEntries, rules_.overEntries, rules_.sheet, rules_.overSheet, rules_.glowSheet, rules_.arrows})
            if (id != 0) files.add(FileKind::Images, id);
    }

    // guess: Kanon.exe's order (0x1403223b0).
    void draw() override {
        title_.back.draw();
        if (title_.itemsShown) {
            if (underEntries_) underEntries_->draw(255);
            if (rules_.underLight != 0) drawLight();
            if (!title_.list.pages.empty()) title_.list.draw(255);
        }
        title_.front.draw();
    }

    int music() override { return rules_.music; }

    void layOut() override;
    void appear(StartEffect& effect) override;

    // guess: Kanon.exe's (in 0x14031fdc0), LUNARiA.exe's colour for LOOPERS.exe.
    void leaveForScenario() override {
        Fader<int>& over = rules_.whiteIntoScenario ? engine_.app().whiteOver() : engine_.app().blackOver();
        over.put(255);
        over.rise(rules_.leaveFrames);
        engine_.sound->music().stop(rules_.musicOut);
        for (;;) {
            over.look(engine_.motion, engine_.motionRules);
            if (!over.busy()) break;
            yield();
        }
    }
    int startColour() const override { return rules_.whiteIntoScenario ? kWhite : kBlack; }
    // guess: that it is told so late; the variable is empty again when a scenario starts, so it can't be before.
    void scenarioStarted(const ItemSelect::Choice& choice) override {
        if (rules_.storyVariable != 0 && choice.value2 != kUnset) engine_.script().setVariable(rules_.storyVariable, choice.value2);
    }

private:
    Task* taskOf(Opens opens) const;
    const std::vector<DataTitleRules::Cell>& cellsNow() const;
    const DataTitleRules::Further* furtherNow() const;
    std::u16string newGameScript() const;
    void turn(int by);
    void drawLight();
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);

    DataTitleRules rules_;
    PicturePointer<Image> underEntries_, overEntries_;
};

// The pages by their names (Data: in both exes; the second one of a pair is LOOPERS.exe's own). One that isn't there yet makes
// an entry that can't be chosen, rather than no title.
Task* DataTitleLook::taskOf(Opens opens) const {
    const auto page = [this](const char* name, const char* older = nullptr) {
        Task* task = older ? engine_.findTask(older) : nullptr;
        return task ? task : engine_.findTask(name);
    };
    switch (opens) {
        case Opens::Scenario: return &engine_.script();
        case Opens::SaveLoad: return page("task::SaveLoad");
        case Opens::Chapters: return page("task::ChapterSelect");
        case Opens::Options: return page("task::Options", "task::ConfigWin");
        case Opens::Manual: return page("task::Manual");
        case Opens::Exit: return &engine_.exit();
        case Opens::Gallery: return page("task::CGGallery", "task::CGMode");
        case Opens::Music: return page("task::Music", "task::MusicMode");
        case Opens::NextPage:
        case Opens::FirstPage:
        case Opens::Nothing: break;
    }
    return nullptr;
}

const std::vector<DataTitleRules::Cell>& DataTitleLook::cellsNow() const {
    const DataTitleRules::Further* further = furtherNow();
    return further ? further->cells : rules_.cells;
}

const DataTitleRules::Further* DataTitleLook::furtherNow() const {
    for (const auto& further : rules_.further) {
        if (std::ranges::all_of(further.variables, [this](int number) { return variable(number) != 0; })) return &further;
    }
    return nullptr;
}

std::u16string DataTitleLook::newGameScript() const {
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild)
        fail("Luca System: the script a new game begins with can't be read from this build of the exe");
    return utf8ToUtf16(engine_.exe->string(rules_.firstScript));
}

// guess: the shape of Kanon.exe 0x14031d770.
void DataTitleLook::layOut() {
    ItemSelect& list = title_.list;
    bool first = true;
    std::vector<DataTitleRules::Placed> back = rules_.back;
    if (const DataTitleRules::Further* further = furtherNow(); further && !further->ground.empty()) back[0] = further->ground[0];
    for (const auto& placed : back) {
        Image* picture = title_.back.open(placed.id);
        if (!picture) continue;
        picture->setPlace(placed.x, placed.y);
        if (first) title_.ground = title_.back.track(*picture);
        first = false;
        picture->show();
    }
    const auto band = [this](int id) {
        PicturePointer<Image> pointer;
        if (id == 0) return pointer;
        if (Image* picture = title_.menuPictures.open(id)) {
            picture->setPlace(0, rules_.entriesY);
            picture->show();
            pointer = title_.menuPictures.track(*picture);
        }
        return pointer;
    };
    underEntries_ = band(rules_.underEntries);
    const Image* sheet = title_.menuPictures.open(rules_.sheet);
    const Image* overSheet = rules_.overSheet != 0 ? title_.menuPictures.open(rules_.overSheet) : nullptr;
    const Image* glowSheet = rules_.glowSheet != 0 ? title_.menuPictures.open(rules_.glowSheet) : nullptr;
    overEntries_ = band(rules_.overEntries);

    const auto height = static_cast<int16_t>(rules_.entryHeight);
    for (const auto& cell : cellsNow()) {
        while (static_cast<int>(list.pages.size()) <= cell.page) list.addPage();
        ItemSelect::Page& page = *list.pages[static_cast<size_t>(cell.page)];
        const auto cut = [&](int row) {
            return ItemCut{static_cast<int16_t>(cell.cutX), static_cast<int16_t>(row * rules_.entryHeight),
                           static_cast<int16_t>(cell.width), height};
        };
        const ItemCut plain = cut(cell.cutRow), lit = cut(cell.cutRow + rules_.overRows);
        ItemSelect::Item& item = page.add(cell.x, rules_.entriesY, sheet, plain, overSheet, lit, glowSheet, glowSheet ? lit : ItemCut{});
        item.choice.task = taskOf(cell.opens);
        item.choice.value2 = kUnset;
        item.choice.text[1].clear();
        item.sound = item.soundAfter = 0;
        // What each task is started with: Kanon.exe 0x14031d770 and LUNARiA.exe 0x14031c440 agree on these.
        switch (cell.opens) {
            case Opens::Scenario:
                item.choice.value = 0;
                item.choice.value2 = cell.story;
                item.choice.text[0] = newGameScript();
                break;
            case Opens::SaveLoad:
            case Opens::Manual: item.choice.value = 1; break;
            case Opens::NextPage:
                item.choice.value = kUnset;
                item.onDecided = [this](ItemSelect::Item&) { turn(1); };
                break;
            case Opens::FirstPage:
                item.choice.value = kUnset;
                item.onDecided = [this](ItemSelect::Item&) { turn(-1); };
                break;
            case Opens::Nothing:
                // TODO SummerPocketsRB.exe: the records (the game's task RecordList). The entry is seen and can't be chosen.
                item.choice.value = kUnset;
                break;
            default: item.choice.value = 0; break;
        }
        if (!item.choice.task && cell.opens != Opens::NextPage && cell.opens != Opens::FirstPage) item.usable = false;
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
    }

    for (const auto& page : list.pages) page->layout.wrapX = 0;
    if (rules_.cursorSound != 0) {
        list.playSound = [this](ItemSelect::Item& item, int sound) {
            constexpr int kCancel = 2, kCursor = 3, kEnter = 4;
            if (sound == kCancel) sound = rules_.cancelSound;
            else if (sound == kCursor) sound = rules_.cursorSound;
            else if (sound == kEnter) sound = item.choice.task == &engine_.script() ? rules_.startSound : rules_.enterSound;
            engine_.sound->playSystem(sound);
        };
    }
    if (rules_.arrows == 0 && list.pages.size() > 1) {
        // guess: Cancel goes back to the first page, as in LUNARiA.exe 0x14031e000.
        list.pages[1]->takesOver = [this](ItemSelect::Page&) {
            if (!engine_.input->keys.isPressed(bit(Key::Cancel)) && !engine_.input->mouse.right.clicked()) return false;
            title_.list.turnByNumber(-1, true);
            return true;
        };
    }
    list.pageWidth = title_.width;
    if (rules_.arrows != 0) {
        list.cursorTurnsPages = true;
        const Image* arrows = title_.back.open(rules_.arrows);
        std::vector<ItemSelect::ItemSource> sources(2);
        const DataTitleRules::Arrow* places[2] = {&rules_.back1, &rules_.forth};
        for (size_t i = 0; i < sources.size(); ++i) {
            ItemSelect::ItemSource& source = sources[i];
            source.used = true;
            source.x = places[i]->x;
            source.y = places[i]->y;
            source.normal = arrows;
            source.normalCut = places[i]->normal;
            source.overCut = places[i]->over;
            source.value = source.value2 = kUnset;
        }
        list.setTurnButtons(sources);
    }
    list.afterDraw = [this](ItemSelect&) {
        if (overEntries_) overEntries_->draw(255);
    };
    list.goTo(title_.place);
    list.enter();
}

// guess: Kanon.exe 0x140324110; without a picture that glows, the lit look alone.
// By an entry: the choice has ended the list, so it begins anew (as LUNARiA.exe 0x14031db60).
void DataTitleLook::turn(int by) {
    title_.list.turnByNumber(by, false);
    title_.list.start();
}

// fitted, to within 6: as strong as said between 175 and 1745, nothing beside 25 and 1895, as high as the entries.
void DataTitleLook::drawLight() {
    const uint32_t full = rules_.underLight, none = full & 0xffffff;
    const float y = static_cast<float>(rules_.entriesY), h = static_cast<float>(rules_.entryHeight), right = static_cast<float>(title_.width);
    engine_.canvas->fillRectAtTask(25.0f, y, 150.0f, h, {none, full, none, full}, kModeNormal);
    engine_.canvas->fillRectAtTask(175.0f, y, right - 350.0f, h, full, kModeNormal);
    engine_.canvas->fillRectAtTask(right - 175.0f, y, 150.0f, h, {full, none, full, none}, kModeNormal);
}

void DataTitleLook::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const auto strength = [&] { return (item.usable ? item.alpha : item.greyAlpha).now(engine_) * item.page->drawnAlpha / 255; };
    if (item.index != cursor.item || !item.over) {
        if (item.normal) item.normal->drawPlain(strength());
        return;
    }
    const int alpha = strength();
    if (item.pressed) item.pressed->drawPlain(title_.list.glow(cursor) * alpha / 255);
    item.over->drawPlain(alpha);
}

// guess: Kanon.exe 0x14031f200 as it runs when the title has been open before: the screen stays covered while the title is
// made ready under it, then the cover goes. (SummerPocketsRB.exe has no class StartEffect at all; what it has instead is in
// its MAIN, 0x1403815c0, 8849 bytes against Kanon.exe's 8128.)
void DataTitleLook::appear(StartEffect& effect) {
    ImageList& pictures = effect.pictures;
    Image* cover = pictures.open(engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack);
    if (cover) cover->show();
    colourFadesOff();
    effect.stage = 1;
    do yield();
    while (effect.stage == 1);
    if (cover) cover->fadeOut(rules_.coverGoes);
    while (fading(cover)) yield();
    pictures.unlink();
    effect.done = true;
}

}  // namespace

std::unique_ptr<TitleLook> loopersTitleLook(TitleMenu& title) { return std::make_unique<DataTitleLook>(title, loopersTitleRules()); }

std::unique_ptr<TitleLook> summerPocketsTitleLook(TitleMenu& title) {
    return std::make_unique<DataTitleLook>(title, summerPocketsTitleRules());
}

}  // namespace nyan::luca

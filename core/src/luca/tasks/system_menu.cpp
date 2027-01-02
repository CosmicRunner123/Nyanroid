#include "nyan/luca/tasks/system_menu.hpp"

#include <utility>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

// Pad B and X, Escape and X (0x4000800005000).
constexpr uint64_t kBack = bits(Key::PadX, Key::Cancel, Key::Escape, Key::X);
constexpr uint64_t kStick = bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight);
constexpr int kOpenSound = 2;
constexpr int kCloseHint = 0;

// Script variables.
constexpr EngineVar kNoSaving{26005}, kNoSavingQuietly{26006}, kNoSavingEither{26019};
constexpr EngineVar kPlayedFromPage{26015};  // set by ExtraBase::playScene()

Services& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: the system menu without a task list");
    return engine;
}

}  // namespace

SystemMenuRules systemMenuRulesFor(LucaGame game) {
    SystemMenuRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // UNREAD
        case LucaGame::Kanon:  // 0x140315270
            rules.closeText = {0x140488098, 0x1404880a4, 0x1404896c0};
            return rules;
        case LucaGame::SnowGlobe:  // UNREAD
        case LucaGame::Air:  // 0x140315b80
            rules.closeText = {0x140480228, 0x140480234, 0x140481850};
            rules.keepsAfterScene = true;
            return rules;
        case LucaGame::KousaiToshi:  // UNREAD
        case LucaGame::Cartagra:  // 0x14037d320
            rules.background = rules.icons = 0;
            rules.backgroundName = 0x14050dec0;
            rules.iconsName = 0x14050dea8;
            rules.backgroundFills = true;
            rules.backgroundAlpha = 0xff;  // 0x140382f10
            rules.cellWidth = rules.cellHeight = 260;
            rules.rowWidth = {1118, 1118};
            rules.stepX = 286;
            rules.stepY = 270;
            rules.top = 278;
            rules.exitColumn = 8;  // the cell before it is the way back to a page
            rules.pressedBelow = 520;
            rules.toPage = {1820, 0, 260, 260};
            rules.toPageOver = {1820, 260, 260, 260};
            rules.toPagePressed = {1820, 520, 260, 260};
            rules.greyAlpha = 0x40;
            rules.look = SystemMenuRules::Look::Glow;
            rules.greyHints = true;
            rules.closeText = {0x1404f7600, 0x1404f760c, 0x1404f91f0};
            rules.keepsAfterScene = true;
            rules.stopsRunningAtStart = true;
            rules.noTitleVariable = EngineVar{26045};
            rules.moveSound = 11;
            return rules;
        case LucaGame::Lunaria:  // 0x140313220
            rules.background = 65000;
            rules.icons = 64394;
            rules.backgroundFills = true;
            rules.backgroundColour = {180, 0, 0, 0};
            rules.backgroundAlpha = 0xff;  // 0x140319350
            rules.chapterSelect = true;
            rules.cellWidth = rules.cellHeight = 270;
            rules.firstRow = 5;
            rules.rowWidth = {1530, 1215};
            rules.stepX = rules.stepY = 315;
            rules.top = 248;
            rules.cellY = {540, 1350};
            rules.rowsHaveCells = true;
            rules.exitColumn = 3;
            rules.hasOver = false;
            rules.pressedBelow = -270;
            rules.toPage = {1080, 540, 270, 270};
            rules.toPagePressed = {1080, 810, 270, 270};
            rules.greyAlpha = 0x50;
            rules.look = SystemMenuRules::Look::FrameOfLight;
            rules.greyHints = true;
            rules.closeText = {0x1404850b8, 0x1404850c4, 0x1404866e0};
            rules.keepsAfterScene = true;
            return rules;
        // The menus of these two stand in code that can't be read: not checked in SummerPocketsRB.exe, not checked in LOOPERS.exe.
        // Data: the pictures, cells of 315 and of 264 with the plain and the lit look below each other, and the hint's texts. guess:
        // the order (each icon says what it is), the ways of LUNARiA.exe. fitted: the places, the steps and the shade; for Summer
        // Pockets to the pixel, a PC screenshot, for LOOPERS to within 3, the small picture of the menu in the game's own manual.
        case LucaGame::SummerPocketsRB:
            rules.background = 65000;
            rules.icons = 64403;
            rules.iconsOther = 64404;
            rules.backgroundFills = true;
            rules.backgroundColour = {186, 0, 50, 95};
            rules.backgroundAlpha = 0xff;
            rules.third = "task::RecordList";
            rules.cellWidth = rules.cellHeight = 315;
            rules.firstRow = 5;
            rules.rowWidth = {1595, 1275};
            rules.stepX = rules.stepY = 320;
            rules.top = 229;
            rules.cellY = {0, 630};
            rules.rowsHaveCells = true;
            rules.exitColumn = 3;
            rules.pressedBelow = 315;
            rules.toPage = {1260, 0, 315, 315};
            rules.toPageOver = rules.toPagePressed = {1260, 315, 315, 315};
            rules.greyAlpha = 0x50;
            rules.greyHints = true;
            rules.closeText = {0x1406e2dc8, 0x1406e2dd4, 0x1406e2ddc};
            // Data: its table of functions has slot 20 (0x140378940, 141 bytes, as LUNARiA.exe's and AIR.exe's) and none for slot 17.
            rules.keepsAfterScene = true;
            // Data: a scenario of the game sets this variable together with the one against saving.
            rules.noTitleVariable = EngineVar{26045};
            return rules;
        case LucaGame::Loopers:
            rules.background = 63821;
            rules.icons = 63820;
            rules.backgroundFills = true;
            rules.third = "task::ChapterSelect";
            rules.cellWidth = rules.cellHeight = 264;
            rules.firstRow = 5;
            rules.rowWidth = {1524, 1209};
            rules.stepX = rules.stepY = 315;
            rules.top = 256;
            rules.cellY = {264, 792};  // the green frame; the pink one above it is the look under the cursor
            rules.rowsHaveCells = true;
            rules.exitColumn = 3;
            rules.overBelow = rules.pressedBelow = -264;
            rules.toPage = {1320, 264, 264, 264};
            rules.toPageOver = rules.toPagePressed = {1320, 0, 264, 264};
            rules.greyAlpha = 0x50;
            rules.greyHints = true;
            rules.hintGround = 0xff9600e6;  // alpha, blue, green, red
            rules.closeText = {0x140410830, 0x140410df4, 0x140410dfc};
            // Data: its table has no slot 17 of its own, so not Kanon.exe's way; nor a slot 20, but a longer slot 18 (240 bytes, LUNARiA.exe's
            // 139 and 141 for the two). guess: the end of the scene, as LUNARiA.exe.
            rules.keepsAfterScene = true;
            return rules;
        case LucaGame::LittleBusters: return rules;  // its menu is a class of its own: tasks/early_system_menu.hpp
        default: break;
    }
    fail("Luca System: the system menu of this game is not known");
}

SystemMenu::SystemMenu(Engine& engine)
    : Task(*checked(engine).tasks),
      engine_(engine),
      pictures_(engine),
      slide_(engine),
      hints_(engine),
      rules_(systemMenuRulesFor(engine.game)),
      list_(engine) {
    if (!engine.exe || !identifyExe(*engine.exe).knownBuild) fail("Luca System: the system menu can't be read from this build of the exe");
    // Kanon.exe 0x140314bb0, CARTAGRA.exe 0x14037cbc0, LUNARiA.exe 0x140312ac0, AIR.exe 0x1403154c0.
    // (They also set +0xdba, CARTAGRA.exe +0xd2a, which nothing reads.)
    rule(TaskRule::KeepsAutoMode) = true;
}

// Kanon.exe 0x140314f00. The exe's fourth child is DebugScriptValEdit, for developers.
void SystemMenu::init() {
    tasks().add(engine_.saveLoad(), "task::SaveLoad");
    tasks().add(engine_.optionsPage(), "task::Options");
    tasks().add(engine_.manual(), "task::Manual");
    if (rules_.chapterSelect) tasks().add(engine_.chapterSelect(), "task::ChapterSelect");  // LUNARiA.exe 0x140312e10
    if (rules_.third) {  // Data: LOOPERS.exe names the page among this menu's texts
        if (Task* task = engine_.findTask(rules_.third)) tasks().add(*task, rules_.third);
    }
}

// Kanon.exe 0x1403151a0, CARTAGRA.exe 0x14037d1f0.
void SystemMenu::onStart() {
    if (rules_.stopsRunningAtStart) engine_.script().stopSkippingForPage();  // CARTAGRA.exe 0x14037d1f0
    takesInput = true;
    tasks().findActive();
    engine_.sound->playSystem(engine_.sound->rules().openSound);
    // The exe also sets +0xda4, which nothing is known to read.
    shown_ = false;
    engine_.script().marks.finishText = 0;  // 0x140583b10
    engine_.input->pointers.use();
}

// CARTAGRA.exe plays it on its second channel (0x140fe32f0) if the system sounds' table 7 has 1 for sound 2 (0x1401284f0):
// SoundPlayer::playSystem(). The other exes have no such table.
void SystemMenu::playOpenSound() { engine_.sound->playSystem(kOpenSound); }

// The first part of Kanon.exe 0x140315270.
void SystemMenu::openPictures() {
    Image* picture = rules_.backgroundName != 0 ? pictures_.open(engine_.exe->string(rules_.backgroundName)) : pictures_.open(rules_.background);
    if (picture) {
        background_ = pictures_.track(*picture);
        if (rules_.backgroundFills) {
            picture->setSize(width, height);
            const auto& [a, r, g, b] = rules_.backgroundColour;
            picture->setColor(a, r, g, b);
        }
        picture->show(12, 0);
    }
    strength_.put(255);
    if (!withoutSaving) takeScreen_ = true;
    Fiber::yield();
    engine_.saveDataMan().holdJobs();
    engine_.clock->countNextAsOne();
}

// In Kanon.exe 0x140315270. The texts are the exe's own.
void SystemMenu::addHints() {
    GuideButtons::Texts texts;
    for (size_t i = 0; i < texts.size(); ++i) texts[i] = utf8ToUtf16(engine_.exe->string(rules_.closeText[i]));
    if (rules_.greyHints) {
        // The exes write these behind setUp(). Of the letters' other two colours, for the "/" between two keys and for rings
        // around a key, this one hint has neither, so they are left as the game has them.
        hints_.style.text = 0xffffffff;
        hints_.style.greyText = {0x50ffffff, 0x50ffffff, 0};
    }
    hints_.setUp(GuideButtons::kRight, true);
    if (rules_.greyHints) hints_.setColours(rules_.hintGround, rules_.hintGround);
    hints_.add(kCloseHint, bit(Key::Cancel), texts, 0, -1);
}

// Kanon.exe 0x140314780 (cells), 0x1403143c0, 0x1403146c0, 0x140314430 (what an icon stands for).
void SystemMenu::addEntries() {
    struct Source {
        Entry entry;
        Task* task;
        int mode;   // of the task's start, kUnset = none
        int voice;  // the menus' voice, after the wait
    };
    Task& saves = engine_.saveLoad();
    std::vector<Source> sources;
    sources.reserve(9);
    sources = {{Entry::Save, &saves, 0, 10}, {Entry::Load, &saves, 1, 11}};
    if (rules_.chapterSelect) sources.push_back({Entry::ChapterSelect, &engine_.chapterSelect(), -1, 0});
    if (rules_.third) sources.push_back({Entry::ChapterSelect, engine_.findTask(rules_.third), -1, 0});
    sources.insert(sources.end(), {{Entry::Options, &engine_.optionsPage(), -1, 7},
                                   {Entry::Title, &engine_.backToTitle(), -1, 8},
                                   {Entry::QuickSave, &saves, 2, 0},
                                   {Entry::QuickLoad, &saves, 3, 0},
                                   {Entry::Manual, &engine_.manual(), -1, 0},
                                   {Entry::Exit, &engine_.exit(), -1, 0}});

    Image* picture = rules_.iconsName != 0 ? pictures_.open(engine_.exe->string(rules_.iconsName)) : pictures_.open(rules_.iconsOther != 0 && engine_.language != Language::Japanese ? rules_.iconsOther : rules_.icons);
    if (picture) icons_ = pictures_.track(*picture);
    const Image* icons = icons_.get();
    const int w = rules_.cellWidth, h = rules_.cellHeight;
    const auto cell = [&](int x, int y) {
        return ItemCut{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h)};
    };

    ItemSelect::Page& page = list_.addPage();
    if (rules_.moveSound != 4) {
        page.playSound = [this](ItemSelect::Item&, int sound) {
            engine_.sound->system().play({.id = sound == 4 ? rules_.moveSound : sound, .mode = -1});
        };
    }
    entries_.clear();
    for (int i = 0; i < static_cast<int>(sources.size()); ++i) {
        const Source& source = sources[static_cast<size_t>(i)];
        const int row = i < rules_.firstRow ? 0 : 1;
        const int inRow = row == 0 ? i : i - rules_.firstRow;
        const int x = (width - rules_.rowWidth[static_cast<size_t>(row)]) / 2 + inRow * rules_.stepX;
        const int y = rules_.top + row * rules_.stepY;
        const int column = source.entry == Entry::Exit ? rules_.exitColumn : rules_.rowsHaveCells ? inRow : i;
        const int cellX = column * w, cellY = rules_.cellY[static_cast<size_t>(row)];
        ItemSelect::Item& item = page.add(x, y, icons, cell(cellX, cellY), rules_.hasOver ? icons : nullptr,
                                          rules_.hasOver ? cell(cellX, cellY + (rules_.overBelow != 0 ? rules_.overBelow : h)) : ItemCut{}, icons, cell(cellX, cellY + rules_.pressedBelow));
        item.choice.task = source.task;
        item.choice.value = source.mode;
        item.choice.value2 = kUnset;
        item.sound = 0;
        item.soundAfter = source.voice;
        if (rules_.greyAlpha != 128) item.greyAlpha.put(rules_.greyAlpha);
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
        entries_.push_back(source.entry);
    }
    // The scene was started from a page of the title: the way out leads back there, and says so.
    if (engine_.script().variable(kPlayedFromPage) != 0) {
        for (size_t i = 0; i < entries_.size(); ++i) {
            if (entries_[i] != Entry::Title) continue;
            const bool over = !rules_.toPageOver.empty();
            page.items[i].setPictures(icons, rules_.toPage, over ? icons : nullptr, rules_.toPageOver, icons, rules_.toPagePressed, 0, 0);
        }
    }
    switchEntriesOff(page);
}

// Kanon.exe 0x140315815 to 0x140315a3e, and the same place of the others.
void SystemMenu::switchEntriesOff(ItemSelect::Page& page) {
    const auto off = [&](std::initializer_list<Entry> which) {
        for (size_t i = 0; i < entries_.size(); ++i) {
            for (const Entry entry : which) {
                if (entries_[i] == entry) page.items[i].usable = false;
            }
        }
    };
    for (size_t i = 0; i < entries_.size(); ++i) {
        ItemSelect::Item& item = page.items[i];
        if (item.choice.task) continue;
        // The exe has the page, so its entry is lit (a PC screenshot of SummerPocketsRB.exe's menu); ours is missing, because that code can't be
        // read. Deciding on it is answered like an entry that can't be chosen: Kanon.exe's list makes sound 5 and stays.
        if (entries_[i] == Entry::ChapterSelect && rules_.third) {
            item.mayDecide = [&page](ItemSelect::Item&) {
                page.sound(5);
                return false;
            };
        } else {
            item.usable = false;  // Kanon.exe 0x14031584f
        }
    }
    Script& script = engine_.script();
    // LUNARiA.exe 0x140319660 does it with the places 0, 1, 5 and 6: the same icons.
    if (script.variable(kNoSaving) != 0 || script.variable(kNoSavingEither) != 0 || script.variable(kNoSavingQuietly) != 0)
        off({Entry::Save, Entry::Load, Entry::QuickSave, Entry::QuickLoad});
    if (withoutSaving) off({Entry::Save, Entry::QuickSave});
    if (engine_.saveDataMan().quickLoad() == 0) off({Entry::QuickLoad});
    // "Save now?" at the end of a scenario has opened the menu.
    if (engine_.clearSave().startedWithParents()) off({Entry::Save, Entry::Title, Entry::QuickSave});
    if (rules_.noTitleVariable && script.variable(rules_.noTitleVariable) != 0) off({Entry::Title});
}

// Kanon.exe 0x14031b810, AIR.exe 0x14031c060, CARTAGRA.exe 0x140383ca0, LUNARiA.exe 0x140316020.
void SystemMenu::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    using Look = SystemMenuRules::Look;
    const bool atCursor = item.index == cursor.item;
    const EntryAlphas alphas = entryAlphas(rules_.look, (item.usable ? item.alpha : item.greyAlpha).now(engine_), item.page->drawnAlpha,
                                           strength_.now(engine_), atCursor ? list_.glow(cursor) : 0, atCursor, !item.hidden && item.usable);
    Image* icon = atCursor && rules_.look != Look::FrameOfLight ? item.over : item.normal;
    if (icon) icon->draw(alphas.icon);
    if (!atCursor || !item.pressed) return;
    if (rules_.look == Look::Glow) item.pressed->params.mode = kModeAdd;  // +0x10dc = 2, which BMODE 1 sets, too (0x1401671f0)
    item.pressed->draw(alphas.over);
    // The first cell of the icons' picture is a frame that glows around the icon.
    if (rules_.look != Look::FrameOfLight || !icons_) return;
    icons_->setPlace(item.pressed->place[0].x.value(), item.pressed->place[0].y.value());
    icons_->setSource(0.0f, 0.0f, 270.0f, 270.0f);
    icons_->drawPlain(alphas.frame);
}

// Kanon.exe 0x140315270.
//
// Left out, because nobody can see or hear it: the picture behind the options' rows (0x140bf2b60) is opened again when another
// page has closed, and let go at the end; the files of the menus' voices (0x140f59820) are let go at the end.
void SystemMenu::main() {
    openPictures();
    addHints();
    list_.waitAfter = list_.waitAfterTouch = 20;
    list_.wraps = true;
    addEntries();

    shown_ = true;
    slide_.slideIn(0);
    list_.hoverOnly = 1;
    list_.start();
    std::vector<ItemSelect::Where> places = places_;
    list_.restoreWhere(places);

    while (frame()) Fiber::yield();
    leave();
}

void SystemMenu::retakeScreen() {
    if (!retakeScreen_ || engine_.saveDataMan().screenKept()) return;
    Fiber::yield();
    engine_.saveDataMan().keepScreen(true);
    retakeScreen_ = false;
}

void SystemMenu::startWith(Task& page) {
    startsWith_ = &page;
    start();
}

bool SystemMenu::frame() {
    retakeScreen();
    engine_.script().marks.finishText = 0;  // 0x140583b10
    engine_.script().noteInput();  // the open menu counts as input
    if (!slide_.step(true)) {
        list_.flags = ItemSelect::kNoPageButtons;
        hints_.update(true);
        if (Task* const page = std::exchange(startsWith_, nullptr)) {
            list_.stop();
            page->start();
            while (page->startedWithParents()) Fiber::yield();
            engine_.saveDataMan().releaseJobs();
            slide_.slideOut();
            return false;
        }
        if (GuideButtons::anyBusy(engine_)) return true;
        if (list_.decided != ItemSelect::kNothing) {
            openChosen();
            return true;
        }
        if (!closeAsked()) return true;
        engine_.saveDataMan().releaseJobs();
        engine_.input->keys.use(engine_.input->keys.held & kBack);
        engine_.input->pointers.use();
        slide_.slideOut();
        playOpenSound();
        return false;
    }
    // While the page moves the glow stays at its beginning.
    if (ItemSelect::Page* page = list_.pageAt(list_.page)) page->cursor.since = engine_.clock->counter() - static_cast<double>(-list_.glowLead);
    if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) return true;
    // The player has pulled it off the screen.
    playOpenSound();
    engine_.saveDataMan().releaseJobs();
    return false;
}

// Kanon.exe 0x1403172f0 to 0x1403178a6. The right mouse button closes the menu even when another task has the input.
bool SystemMenu::closeAsked() {
    const Input& input = *engine_.input;
    const bool listBusy = (list_.running || list_.inCallback) && (list_.target != kUnset || list_.dragging != 0 || list_.edgeX != 0 ||
                                                                  list_.edgeY != 0 || list_.marks.pressed >= 0);
    if (hasFocus() && !listBusy) {
        if ((input.keys.held & ~(kBack | kStick)) == 0 && input.keys.isPressed(kBack)) return true;
        if (input.pointers.flicksDown() && static_cast<int>(list_.currentPage().scrollY.now(engine_)) == 0) return true;
        if (hints_.pressed(kCloseHint)) return true;
    }
    return input.mouse.right.clicked();
}

// An icon was chosen: its task opens, and the menu stays behind it until it has closed.
void SystemMenu::openChosen() {
    while (list_.running || list_.inCallback) Fiber::yield();
    // The save page opens from the middle of the icon (0x140521838, which only its MAIN reads).
    if (const ItemSelect::Item* item = list_.currentPage().at(list_.chosen.item)) {
        engine_.saveLoad().opensFrom = {static_cast<int>(item->width * 0.5f + item->x), static_cast<int>(item->height * 0.5f + item->y)};
    }
    opened_ = list_.chosen.task;
    if (opened_) {
        if (list_.chosen.value == kUnset) opened_->start();
        else opened_->startWithMode(list_.chosen.value);
        while (opened_->startedWithParents()) {
            if (opened_ == &engine_.saveLoad()) retakeScreen();
            Fiber::yield();
        }
    }
    list_.start();
}

// The end of Kanon.exe 0x140315270, from 0x14031794a on. The exe also waits here for the thread that writes the settings; ours
// are written at once.
void SystemMenu::leave() {
    list_.stop();
    while (strength_.moving(engine_) || slide_.step(true)) Fiber::yield();
    shown_ = false;
    for (int i = 0; i < 2; ++i) {
        SoundChannel& voice = engine_.sound->systemVoice(i);
        if (voice.playing()) voice.fadeOut(30);
    }
    if (!rules_.stopsRunningAtStart) engine_.script().endRunModes();
}

void SystemMenu::afterCapture() {
    if (!rules_.keepsAfterScene) keepFrame();
}

void SystemMenu::afterScene() {
    if (rules_.keepsAfterScene) keepFrame();
}

// Kanon.exe 0x14031aaa0, CARTAGRA.exe 0x140382e70, LUNARiA.exe 0x1403192c0, AIR.exe 0x14031b2a0.
void SystemMenu::keepFrame() {
    if (!takeScreen_) return;
    if (!engine_.saveDataMan().screenKept()) engine_.saveDataMan().keepScreen(false);
    takeScreen_ = false;
}

// Kanon.exe 0x14031ab30, CARTAGRA.exe 0x140382f10, LUNARiA.exe 0x140319350.
void SystemMenu::draw(DrawStep step) {
    if (step != DrawStep::Menu || !(static_cast<float>(-height) < y()) || !shown_) return;
    if (background_) background_->draw(rules_.backgroundAlpha);
    hints_.draw(0xff);
    list_.draw(0xff);
}

// Kanon.exe 0x14031abc0.
void SystemMenu::onEnd() {
    pictures_.unlink();
    shown_ = false;
    engine_.saveDataMan().releaseJobs();
}

// Kanon.exe 0x14031ac00.
void SystemMenu::resetFields() {
    engine_.saveDataMan().forgetScreen();
    list_.saveWhere(places_);
    retakeScreen_ = false;
    engine_.saveLoad().opensFrom = {kUnset, kUnset};
    withoutSaving = false;
}

// Written out in the tasks that close over the menu: Kanon.exe 0x14030352b to 0x14030368f and 0x140303821 to 0x1403038c5
// (cOptions' MAIN; the second place calls 0x140235a80 and 0x1400795b0, the first has them in place). The caller has asked
// that its parent is this menu.
void SystemMenu::cursorAfterOptions() {
    if (engine_.input->device == Device::Mouse) {  // 0x141034ba8 == 2
        list_.takeCursorAway();
        return;
    }
    // 0x1400795b0: what was decided, or an empty Choice (0x140061c00) while the list still runs (+0x185).
    const int item = list_.running ? ItemSelect::Choice{}.item : list_.chosen.item;
    ItemSelect::Page* page = list_.pageAt(list_.page);
    if (!page || item < 0 || item >= page->count) return;
    page->cursor.item = item;
    list_.last.item = -1;
}

// In the save page's MAIN, after the quick save's page is gone: Kanon.exe 0x1401c8ca8 to 0x1401c8ce0. The caller has asked
// that the menu is started (0x1401c8c81).
void SystemMenu::quickSaveGone() {
    ItemSelect::Page* page = list_.pageAt(list_.page);  // 0x140026880 (an empty page if the list has none)
    // The quick load's icon: written out as 5 in Kanon.exe, AIR.exe and CARTAGRA.exe, as 6 in LUNARiA.exe 0x1401c3fa0, which has
    // one icon more before it.
    const size_t place = rules_.chapterSelect ? 6 : 5;
    if (page && page->items.size() > place) page->items[place].usable = false;  // the page's +0x38 and +0x20: its items; item +0x2a1
}

// Kanon.exe 0x14031acb0.
void SystemMenu::forgetPlace() {
    if (list_.pages.empty()) {
        if (!places_.empty()) places_[0].item = 0;
        return;
    }
    ItemSelect::Page* page = list_.pageAt(list_.page);
    if (!page || page->count <= 0) return;
    page->cursor.item = 0;
    list_.last.item = -1;
}

}  // namespace nyan::luca

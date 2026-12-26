// The list behind every menu page (class cItemSelect), part 1: making it, its pages, starting it, one frame of it from outside.
// Kanon.exe 0x140225710 to 0x1402279d0 and 0x14023eff0 to 0x140247e40. The rest is in item_select_main.cpp (what the player
// does), item_select_layout.cpp (where things are) and item_select_draw.cpp.
//
// Of the second range only 0x14023eff0 is the class's own; the others are what the compiler made of std::deque, std::vector,
// std::list and std::sort for items and pages, and copies of items. They are std's here. What an unstable sort does with equal
// elements is in exe_sort.hpp.

#include "nyan/luca/item_select.hpp"

#include <algorithm>
#include <utility>

#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/options_page.hpp"

namespace nyan::luca {

namespace {

// The last thing the player used is the mouse (Kanon.exe 0x141034ba8 == 2).
bool withMouse(const Services& services) { return services.input != nullptr && services.input->device == Device::Mouse; }

// The option that puts the mouse on what the keys select (Kanon.exe 0x140514e18): 0 off, 1 where a page wants it, 2 always.
int snapPointer(const Services& services) { return services.options != nullptr ? services.options->snapPointer : 0; }

// The task the scenario runs in (class cScript, Kanon.exe 0x1414d0f50).
const Task* scriptTask(const TaskList& tasks) {
    for (const Task* one : tasks.all()) {
        if (one->name() == "Script") return one;
    }
    return nullptr;
}

void forgetTouchedIn(std::deque<ItemSelect::Item>& items) {
    for (ItemSelect::Item& item : items) item.touched = false;
}

}  // namespace

ItemSelectRules itemSelectRulesFor(LucaGame game) {
    const bool kanon = game == LucaGame::Kanon, air = game == LucaGame::Air;
    // Not checked in LOOPERS.exe: as LUNARiA.exe, the next one after it.
    const bool lunaria = game == LucaGame::Lunaria || game == LucaGame::Loopers;
    // Not checked in SummerPocketsRB.exe: its list has CARTAGRA.exe's extra slot 1, and addPage(), removePage() and run() are as
    // long as there (its tables, 0x1406ec1f0 and .pdata).
    const bool cartagra = game == LucaGame::Cartagra || game == LucaGame::SummerPocketsRB;
    ItemSelectRules r;
    // ---- item_select.cpp
    r.enteringFlipsNone = kanon;
    r.keepsSoundItem = air || cartagra;
    r.enteringForgetsTurn = cartagra;
    r.closingClearsFlags = air || cartagra;
    r.placesBeforeStep = cartagra;
    // ---- item_select_main.cpp
    r.forgetsItem = lunaria;
    r.freeMoveHidesMouse = !lunaria;
    r.blockedStaysBeginning = r.hoverOnlyMoves = r.carriesItems = r.scrollsByDrawnBar = r.runsByTime = r.dragsFromInner = cartagra;
    r.pressGoesByStart = r.wheelIsKept = r.keysStartAtMouse = r.waitCanBeTakenBack = r.tapDecidesWhatIsHit = cartagra;
    r.centresSideways = cartagra;
    // ---- item_select_layout.cpp
    r.turnHasFrames = lunaria || cartagra;
    r.turnShowsLastRow = !lunaria;
    r.onlyInnerScrolls = r.handEndsOrder = r.plainItemsFaint = cartagra;
    // ---- item_select_draw.cpp
    r.waitsForSlides = !lunaria;
    r.captionByItsText = lunaria;
    r.captionPicksLanguage = r.narrowTextLosesWidest = air || cartagra;
    r.drawFontByLanguage = cartagra;
    r.captionFaintTwice = r.pageHasStrength = cartagra;
    r.goesByFarthestItem = cartagra;
    r.mouseToPlaceNow = r.whereTakesSelected = lunaria;
    r.marksAsAsked = lunaria || cartagra;
    r.marksSoundAtOnce = cartagra;
    return r;
}

// ---- items ------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140225710, CARTAGRA.exe 0x14028af20, LUNARiA.exe 0x140221410, AIR.exe 0x14022a730. The colours, the style, `font` and
// `drawnAs` stay.
void ItemSelect::Caption::clear() {
    text = {};
    size = spacing = lineSpacing = spaceWidth = {};
    alignX = alignY = 0;
    left = top = right = bottom = 0;
    shiftX = shiftY = kUnset;
    fontArgument = 0;
    drawFont = nullptr;
}

// Kanon.exe 0x1402258a0, CARTAGRA.exe 0x14028b0c0, LUNARiA.exe 0x1402215a0, AIR.exe 0x14022a8c0: what
// the ready-made source says besides its pictures.
// The caller sets the pictures first (0x140235d00); with `used` they are set a second time, at 0, 0.
void ItemSelect::Item::take(const ItemSource& source) {
    if (!source.used) return;
    if (source.x != kUnset && source.y != kUnset) {
        placeX.put(static_cast<float>(source.x));
        placeY.put(static_cast<float>(source.y));
    }
    if (source.normal != nullptr) {
        setPictures(source.normal, source.normalCut, source.over, source.overCut, source.pressed, source.pressedCut, 0, 0);
    }
    choice.task = source.task;
    choice.value = source.value;
    choice.value2 = source.value2;
    choice.text[0] = source.text[0];
    choice.text[1] = source.text[1];
    sound = source.sound;
    soundAfter = source.soundAfter;
}

// ---- pages ------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1400264a0, CARTAGRA.exe 0x140030e10, LUNARiA.exe 0x140028420, AIR.exe 0x140026c10. Neither its pictures nor
// its areas link themselves to the running task: they live as long as the page.
ItemSelect::Page::Page(ItemSelect& owner) : list(owner), pictures(std::make_unique<ImageList>(owner.services())) {
    pictures->noAutoLink = true;
    touch.noAutoLink = touchFixed.noAutoLink = true;
    cursor.page = this;
    cursor.since = cursor.moved = cursor.decidedAt = owner.services().clock->counter();
}

ItemSelect::Page::~Page() = default;

// ---- making the list --------------------------------------------------------------------------------------------------

// Kanon.exe 0x140225e00, CARTAGRA.exe 0x14028bb90, LUNARiA.exe 0x140221a40, AIR.exe 0x14022b100.
ItemSelect::ItemSelect(Services& services)
    : pictures(std::make_unique<ImageList>(services)), services_(services), rules_(itemSelectRulesFor(services.game)) {
    pictures->noAutoLink = true;
    buttonCursor.since = buttonCursor.moved = buttonCursor.decidedAt = services_.clock->counter();
    lastInput = services_.clock->now();
    soundTimer_.restart(services_.clock->time().milliseconds());
    reset();
    // Whole numbers first, as the exe divides them.
    stickSpeedX = stickSpeedY = static_cast<float>(services_.height * 60 / 720);
    stickStepX = stickStepY = static_cast<float>(services_.height * 30 / 544);
}

ItemSelect::~ItemSelect() = default;

// Links the list to the running task, which takes it along when it ends (Kanon.exe 0x14014a8a0, at the head of everything
// that adds something).
void ItemSelect::link() {
    if (services_.tasks != nullptr && !linked() && !noAutoLink && services_.tasks->current() != nullptr) services_.tasks->link(*this);
}

// Kanon.exe 0x1402266f0, CARTAGRA.exe 0x14028c470, LUNARiA.exe 0x1402222c0, AIR.exe
// 0x14022b9b0. What stays: the callbacks, the layout for the next page, the caption, `wraps`, `pageWidth`, `flags`, the frames
// to wait, and slideNeighbour.
void ItemSelect::reset() {
    clearPages();  // the exe has its lines again here
    pressedMark = kUnset;
    turnSide = 0;
    task = services_.tasks != nullptr ? services_.tasks->current() : nullptr;
    restarts = false;
    wasAway = false;
    marks.changed = 0;
    marks.left = marks.right = nullptr;
    marks.gap = 0;
    marks.from = marks.to = marks.at = marks.y = marks.width = marks.height = marks.widest = 0;
    marks.held = false;
    marks.over = marks.pressed = -1;
    marks.leftOne = false;
    marks.reserved2250 = 0;
    marks.shownCount = 0;
    marks.shown = {};
    marks.draw = nullptr;
    strictUpDown = strictLeftRight = false;
    mouseMoved = false;
    pressedPageButton = -1;
    touchArea = {};
    fromRight = false;
    pagesBelow = 0;
    lastSound = 0;
    drawnAlpha = 0;
}

// Kanon.exe 0x140226980, CARTAGRA.exe 0x14028c8d0, LUNARiA.exe 0x1402226f0, AIR.exe 0x14022bde0.
ItemSelect::Page& ItemSelect::addPage() {
    link();
    pages.push_back(std::make_unique<Page>(*this));
    Page& added = *pages.back();
    pageCount_ = static_cast<int>(pages.size());
    added.index = pageCount_ - 1;
    added.layout = next;
    added.inOrder = next.arrangement != kFree;  // CARTAGRA.exe 0x14028c8d0; the others don't have it and don't ask
    added.width = (next.columns - 1) * next.stepX + next.itemWidth;
    added.height = (next.rows - 1) * next.stepY + next.itemHeight;
    // (The exe sets the two alphas of the page's items here, but there are none yet.)
    if (cursorTurnsPages) added.layout.wrapX = 0;
    if (task == nullptr && services_.tasks != nullptr) task = services_.tasks->current();
    if (hoverOnly == 1 && withMouse(services_)) added.cursor.item = -1;
    return added;
}

// Kanon.exe 0x140226bc0, CARTAGRA.exe 0x14028cb50, LUNARiA.exe 0x140222930, AIR.exe 0x14022c020. The other pages
// keep their numbers: only the last one can go without leaving a gap. When it is the one that is shown, the list stands at the
// one before it at once.
void ItemSelect::removePage(int which) {
    if (which < 0 || static_cast<size_t>(which) >= pages.size()) return;
    if (page == which && static_cast<size_t>(page) == pages.size() - 1) {
        --page;
        // The exe leaves the delays of this fader as they are.
        slideX.held -= services_.width;
        slideX.state = Fader<int>::Holding;
        slideX.elapsed = slideX.length = 0.0f;
        slideX.from = slideX.to = 0;
    }
    const auto it = std::find_if(pages.begin(), pages.end(), [which](const auto& one) { return one->index == which; });
    if (it == pages.end()) return;
    pages.erase(it);
    --pageCount_;
}

// ---- running it -------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140226d80, CARTAGRA.exe 0x14028cd00, LUNARiA.exe 0x140222ac0, AIR.exe 0x14022c1e0.
void ItemSelect::start() {
    if (pages.empty()) return;
    if (restarts || !running) {
        begins = true;
        if (!running) {
            if (task != nullptr) {
                // CARTAGRA.exe 0x14028cd00.
                for (auto& one : pages)
                    if (task->parts.first != nullptr)
                        for (Item& item : one->items) item.choice.how = {};
                for (ObjectLink* part = task->parts.first; part != nullptr; part = part->next()) {
                    if (auto* screen = dynamic_cast<SlideScreen*>(part)) {
                        slide = screen;
                        slideLevel = screen->level;
                        break;
                    }
                }
            }
            if (turnFrames < 16) turnFrames = 16;
            if (turnInFrames < 16) turnInFrames = 16;  // CARTAGRA.exe 0x14028cd00; the others have no such number
            decided = kNothing;
            running = true;
            mouseMoved = false;
            enter();
        }
    }
    restarts = false;
}

// Kanon.exe 0x140226e60, CARTAGRA.exe 0x14028ce70 and 0x140293990, LUNARiA.exe 0x140222ba0, AIR.exe 0x14022c2c0.
void ItemSelect::enter() {
    const double counter = services_.clock->counter();
    if (entered) {
        // Again after a decision: the glow begins anew.
        if (!pages.empty() && currentPage().cursor.hidden) {
            currentPage().cursor.hidden = false;
            for (auto& one : pages) one->cursor.fresh = true;
        }
        return;
    }
    if (services_.input != nullptr) {
        mouseBeforeX.put(services_.input->mouse.x);
        mouseBeforeY.put(services_.input->mouse.y);
    }
    link();
    goTo(last);
    last.page = -1;
    if (page < 0 || pageCount_ <= page) page = 0;
    if (!pages.empty()) {
        Page& now = currentPage();
        if (withMouse(services_) && snapPointer(services_) < 2 && hoverOnly == 1) {
            if (now.cursor.item >= 0 || rules_.enteringFlipsNone) now.cursor.item = ~now.cursor.item;
        } else if (now.cursor.item < 0 || static_cast<int>(now.items.size()) <= now.cursor.item) {
            now.cursor.item = 0;
        }
        if (rules_.keepsSoundItem) currentPage().soundItem = currentPage().soundId = -1;
    }
    lastRun = -1.0;
    if (rules_.enteringForgetsTurn) pressedMark = target = kUnset;
    if (!wasAway) {
        if (page >= 0 && page < pageCount_) light(currentPage().cursor);
    } else {
        for (auto& one : pages) one->cursor.fresh = true;
    }
    if (!pages.empty()) currentPage().cursor.hidden = false;
    for (auto& one : pages) {
        for (Item& item : one->items) item.since = counter;
    }
    lookAndPlace();
    entered = true;
}

// Everything has a chance to look at itself before it is placed. The end of enter().
void ItemSelect::lookAndPlace() {
    const auto look = [](Item& item) {
        item.touched = false;
        if (item.onFrame) item.onFrame(item);
    };
    for (auto& one : pages) {
        if (one->onFrame) one->onFrame(*one);
        for (Item& item : one->items) look(item);
    }
    for (Item& item : turnButtons) look(item);
    for (auto& ofLanguage : pageButtons) {
        for (Item& item : ofLanguage) look(item);
    }
    for (auto& one : pages) {
        one->place(false);
        one->cursor.moved = services_.clock->counter();
    }
}

// CARTAGRA.exe 0x140293990, which its enter() (0x14028ce70) calls, too.
void ItemSelect::wakeAgain() {
    if (!pages.empty()) {
        Page& now = currentPage();
        if (withMouse(services_) && snapPointer(services_) < 2 && hoverOnly == 1) {
            if (now.cursor.item >= 0 || rules_.enteringFlipsNone) now.cursor.item = ~now.cursor.item;
        } else if (now.cursor.item < 0 || static_cast<int>(now.items.size()) <= now.cursor.item) {
            now.cursor.item = 0;
        }
        if (rules_.keepsSoundItem) now.soundItem = now.soundId = -1;
    }
    lookAndPlace();
}

// Kanon.exe 0x140227650, CARTAGRA.exe 0x14028d600, LUNARiA.exe 0x140223390, AIR.exe 0x14022cb10.
bool ItemSelect::run() {
    const double counter = services_.clock->counter();
    if (!running && !inCallback) {
        if (page >= 0 && page < pageCount_) {
            Page& now = currentPage();
            light(now.cursor);
            now.cursor.moved = counter;
            forgetTouchedIn(now.items);
        }
        forgetTouched();
        if (rules_.hoverOnlyMoves) {  // CARTAGRA.exe also clears these of the page buttons
            for (auto& ofLanguage : pageButtons) {
                for (Item& item : ofLanguage) item.cameUnder = item.wentFrom = false;
            }
        }
        light(buttonCursor);
        return false;
    }
    if (lastRun != counter) {  // once a frame, though the page and slot 2 both ask
        lastRun = counter;
        const auto forgetMouse = [](Item& item) { item.cameUnder = item.wentFrom = false; };
        if (rules_.hoverOnlyMoves) {
            for (auto& one : pages) {
                for (Item& item : one->items) forgetMouse(item);
            }
        }
        if (!fiber_.canRun()) fiber_.create(0, [this] { body(); });
        if (rules_.placesBeforeStep) {
            for (auto& one : pages) one->place(false);
        }
        fiber_.run();
        for (auto& one : pages) {
            one->place(false);
            if (!rules_.hoverOnlyMoves) continue;
            for (Item& item : one->items) item.wasTouched = item.touched;
        }
        runsThisFrame = 1;
    }
    return running || inCallback;
}

// Slot 1, CARTAGRA.exe 0x14028d100 (SummerPocketsRB.exe has one too, 0x140272d70); the others have none, and no item of theirs
// is ever carried. Escape puts back the item in the hand before any task sees the key.
void ItemSelect::beforeFibers() {
    if ((!running && !inCallback) || !fiber_.canRun() || page < 0 || static_cast<size_t>(page) >= pages.size()) return;
    Input& input = *services_.input;
    for (Item& item : currentPage().items) {
        if (item.carried.state != Item::Carried::kNow) continue;
        if (!input.pointers.down() || !input.keys.isPressed(bit(Key::Escape))) continue;
        input.pointers[0].used = true;
        input.keys.use(input.keys.held & bit(Key::Escape));
        item.carried.state = Item::Carried::kCan;
    }
}

// Slot 2, Kanon.exe 0x1402272c0: a page that doesn't ask itself still has a list that runs.
void ItemSelect::afterOwnerFiber() { run(); }

// Nothing beside the pages is touched any more.
void ItemSelect::forgetTouched() {
    for (Item& item : turnButtons) item.touched = false;
    for (auto& ofLanguage : pageButtons) forgetTouchedIn(ofLanguage);
}

std::deque<ItemSelect::Item>& ItemSelect::buttonsNow() {
    auto& own = pageButtons[static_cast<size_t>(services_.language)];
    return own.empty() ? pageButtons[0] : own;
}

// Slot 3, Kanon.exe 0x1402272d0, CARTAGRA.exe 0x14028d250, LUNARiA.exe 0x140223000, AIR.exe 0x14022c760.
void ItemSelect::prepareDraw() {
    if (pages.empty()) return;
    if (!running && !inCallback) {
        for (auto& one : pages) {
            one->cursor.moved = services_.clock->counter();
            forgetTouchedIn(one->items);
        }
        forgetTouched();
    }
    for (auto& one : pages) {
        const int screen = pageWidth != 0 ? pageWidth : services_.width;
        const int width = one->width != 0 ? one->width : screen;
        if (width + one->x < 0 || one->x >= screen) continue;
        if (one->onPrepareDraw) one->onPrepareDraw(*one);
        for (Item& item : one->items) {
            if (item.onPrepareDraw) item.onPrepareDraw(item, one->cursor);
        }
        if (one->options != nullptr && one->options->onPrepareDraw) one->options->onPrepareDraw();
    }
    // The buttons get a cursor that is on none of them.
    Cursor none = currentPage().cursor;
    none.item = -1;
    for (Item& item : turnButtons) {
        if (item.onPrepareDraw) item.onPrepareDraw(item, none);
    }
    for (Item& item : buttonsNow()) {
        if (item.index < pageCount_ && item.onPrepareDraw) item.onPrepareDraw(item, none);
    }
}

// Slot 4, Kanon.exe 0x14023eff0, CARTAGRA.exe 0x1402a6290, LUNARiA.exe 0x14023a840, AIR.exe 0x140242e60. `playSound` stays
// (the exe leaves that one out), and so do the pages' and items' own callbacks with nothing to call them.
//
// The exe would now put the mouse back where it was before the list moved it (mouseBeforeX, mouseBeforeY), but reset() has
// just cleared the mark that says it did: it never happens.
void ItemSelect::unlink() {
    if (!pages.empty()) last = where();
    reset();
    fiber_.destroy();
    ObjectLink::unlink();
    pictures->unlink();
    drawItem = nullptr;
    onFrame = nullptr;
    onTurn = nullptr;
    onTurned = nullptr;
    beforeDraw = nullptr;
    afterDraw = nullptr;
    if (rules_.closingClearsFlags) flags = 0;
}

// Kanon.exe 0x1400624c0, CARTAGRA.exe 0x1400b5080, LUNARiA.exe 0x1400610f0, AIR.exe 0x140062f30. The pages that close call it, too.
void ItemSelect::stop() {
    if (running) {
        chosen = choice();
        currentPage().cursor.hidden = true;
        wasAway = true;
    }
    decided = kNothing;
    running = false;
    slide = nullptr;
    slideLevel = 0;
}

// Kanon.exe 0x140249630, its end.
void ItemSelect::slidBack(const SlideScreen& screen, int level) {
    if (slide == &screen && slideLevel == level) stop();
}

// ---- pages from outside -----------------------------------------------------------------------------------------------

// Kanon.exe 0x140225c80, CARTAGRA.exe 0x14028b690, LUNARiA.exe 0x140221940, AIR.exe 0x14022ad60.
bool ItemSelect::turnToNext() {
    if (pageCount_ <= 1) return false;
    if (!wraps && page == (fromRight ? 0 : pageCount_ - 1)) return false;
    if (turnStyle == 2) return startFadingTurn(fromRight ? page - 1 : page + 1, true);
    return turnTo(fromRight ? page - 1 : page + 1, false, false, true);
}

// Kanon.exe 0x140225cf0, CARTAGRA.exe 0x14028b780, LUNARiA.exe 0x1402219c0, AIR.exe 0x14022add0.
bool ItemSelect::turnToPrevious() {
    if (pageCount_ <= 1) return false;
    if (!wraps && page == (fromRight ? pageCount_ - 1 : 0)) return false;
    if (turnStyle == 2) return startFadingTurn(fromRight ? page + 1 : page - 1, true);
    return turnTo(fromRight ? page + 1 : page - 1, false, false, true);
}

// CARTAGRA.exe 0x14028b510, 0x14028b5d0.
bool ItemSelect::turnByNumber(int by, bool sound) {
    if (pageCount_ <= 1) return false;
    if (!wraps && page == (by > 0 ? pageCount_ - 1 : 0)) return false;
    if (turnStyle == 2) return startFadingTurn(page + by, false);  // without the sound (exe)
    return turnTo(page + by, sound);
}

// In CARTAGRA.exe 0x14028b510, 0x14028b5d0, 0x14028b690, 0x14028b780 alike.
bool ItemSelect::startFadingTurn(int to, bool toEdge) {
    fadingTurn = {true, to, 0, turnFrames, turnInFrames, services_.clock->counter(), toEdge};
    return true;
}

// The last part of CARTAGRA.exe 0x1400314f0.
bool ItemSelect::fadesBetweenPages() const {
    if (!fadingTurn.on) return false;
    const int frames = fadingTurn.half == 0 ? fadingTurn.outFrames : fadingTurn.half == 1 ? fadingTurn.inFrames : 0;
    return (fadingTurn.half == 0 || fadingTurn.half == 1) &&
           services_.clock->counter() - fadingTurn.since < static_cast<double>(frames);
}

// Kanon.exe 0x1402278f0, CARTAGRA.exe 0x14028d970, LUNARiA.exe 0x140223630, AIR.exe 0x14022cda0. A task that draws
// inside the scenario's picture (0x14057ae10 is cTask, +0xdc0) counts as the script's: it has no keys of its own.
bool ItemSelect::inFront() const {
    if (services_.tasks == nullptr) return true;
    if (task == nullptr) {
        const FiberTask* now = services_.tasks->current();
        return now == nullptr || now->hasFocus();
    }
    if (task->hasFocus()) return true;
    const auto* scene = dynamic_cast<const Task*>(task);
    if (scene == nullptr || !scene->drawsInPicture) return false;
    const Task* script = scriptTask(*services_.tasks);
    return script != nullptr && script->hasFocus();
}

}  // namespace nyan::luca

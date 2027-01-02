#include <cmath>
#include <limits>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/slide_screen.hpp"

// What a list does in every frame (class cItemSelect): Kanon.exe 0x1402279d0, the body of the list's own fiber, and the
// steps of the cursor from item to item, 0x14022f1e0 to 0x140230c43. The exe has the body as one function of 30 KB; here it
// is cut into parts in the exe's order. A part that answers true has used the frame up: the exe goes back to the top of
// its loop there, which gives the frame back.
//
// Proven frame by frame against all four exes in the interpreter, the cursor's steps with it (private/tests/luca/
// items_main_body_exe.cpp, items_main_step_exe.cpp): LUNARiA.exe 0x140223710, AIR.exe 0x14022ce80, CARTAGRA.exe 0x14028da50.
// AIR.exe does what Kanon.exe does but for Page::soundItem and mouseCounts; what else differs is in ItemSelectRules,
// "item_select_main.cpp". Not checked in SummerPocketsRB.exe or LOOPERS.exe.
// The exes' lines of text for the debug console (Kanon.exe 0x1400a1180 on a tap, AIR.exe 0x1400a0350, CARTAGRA.exe 0x1400f9720)
// are left out.
//
// Numbers are 32-bit float in the exe's order; the file is compiled with -ffp-contract=off like the rest.

namespace nyan::luca {

namespace {

constexpr float kNowhere = -1.0f;  // a pointer that has not been anywhere yet stands at (-1, -1)

// The place the running task adds to what it draws and what is touched.
struct TaskPlace {
    float x = 0.0f, y = 0.0f;
    float drawnX = 0.0f, drawnY = 0.0f;
};
TaskPlace placeOf(const Services& services) {
    TaskPlace place;
    const FiberTask* task = services.tasks != nullptr ? services.tasks->current() : nullptr;
    if (task == nullptr) return place;
    place.x = task->x();
    place.y = task->y();
    if (task->drawnX != nullptr) place.drawnX = task->drawnX->value();
    if (task->drawnY != nullptr) place.drawnY = task->drawnY->value();
    return place;
}

bool inside(float px, float py, float x, float y, float width, float height) {
    return !(px < x) && !(width + x <= px) && !(py < y) && py < height + y;
}

// A place that was kept (where the press began) in an area of the task. Kanon.exe 0x140076650. The exe moves the place by
// what the task's drawing is moved, and the area not.
bool beganIn(const Services& services, Point point, const ItemSelect::Box& area) {
    const TaskPlace task = placeOf(services);
    return inside(point.x + task.drawnX + task.x, point.y + task.drawnY + task.y, static_cast<float>(area.x) + task.x,
                  static_cast<float>(area.y) + task.y, static_cast<float>(area.w), static_cast<float>(area.h));
}

// Where the pointer is now, in an area or an item of the task. Kanon.exe 0x1402a6ac0, 0x1402a6a00, 0x140285c60.
bool isIn(const Services& services, Point point, float x, float y, float width, float height) {
    const TaskPlace task = placeOf(services);
    return inside(point.x, point.y, x + task.x, y + task.y, width, height);
}
bool isIn(const Services& services, Point point, const ItemSelect::Box& area) {
    return isIn(services, point, static_cast<float>(area.x), static_cast<float>(area.y), static_cast<float>(area.w),
                static_cast<float>(area.h));
}
bool isIn(const Services& services, Point point, const ItemSelect::Item& item) {
    return isIn(services, point, item.x, item.y, item.width, item.height);
}

// The mouse in whole pixels in an area. Kanon.exe 0x1401de1f0.
bool mouseIn(const Services& services, const Mouse& mouse, const ItemSelect::Box& area) {
    const TaskPlace task = placeOf(services);
    int px = static_cast<int>(mouse.x), py = static_cast<int>(mouse.y);
    if (services.tasks != nullptr && services.tasks->current() != nullptr) {
        px = static_cast<int>(task.drawnX + task.x + static_cast<float>(px));
        py = static_cast<int>(task.drawnY + task.y + static_cast<float>(py));
    }
    return inside(static_cast<float>(px), static_cast<float>(py), static_cast<float>(area.x) + task.x,
                  static_cast<float>(area.y) + task.y, static_cast<float>(area.w), static_cast<float>(area.h));
}


bool canBeChosen(const ItemSelect::Item& item) { return !item.hidden && item.usable; }

ItemSelect::Box boxOf(const ItemSelect::Page& page) { return {page.x, page.y, page.width, page.height}; }

}  // namespace

// Kanon.exe 0x1402a6ea0 (with the test for a pointer that has been nowhere), CARTAGRA.exe 0x1402272a0.
int ItemSelect::Page::itemAt(Point point) const {
    if (point == Point{kNowhere, kNowhere}) return -1;
    const TaskPlace task = placeOf(services());
    const Point offset{task.x + task.drawnX, task.y + task.drawnY};
    if (!touchFixed.empty())
        if (const int fixed = touchFixed.at(point, offset); fixed > -1) return fixed;
    return touch.at(point, offset);
}

// ---- scrolling: both directions are the same code twice in the exe, but for a few slips that are kept

struct ItemSelect::Axis {
    bool vertical;
    AskedFader<float>& scroll;
    const Bar& bar;
    int wrap;       // Layout::wrapX, wrapY
    float& run;     // what it goes on by after the finger has let go
    int& edge;      // 1: the page is in the hand, -1: it is and has come to an end, 0: it is not
    float limit;    // of `run`
    float limitIfAbove;
    float& dragFrom;

    static Axis of(ItemSelect& list, Running& run, Page& on, bool vertical) {
        // Sideways the exe compares with the limit for up and down and then takes the sideways one (0x14022b7e6, b7f0).
        if (vertical) return {true, on.scrollY, on.barY, on.layout.wrapY, list.runY, list.edgeY, list.stickSpeedY, list.stickSpeedY, run.dragFromY};
        return {false, on.scrollX, on.barX, on.layout.wrapX, list.runX, list.edgeX, list.stickSpeedX, list.stickSpeedY, run.dragFromX};
    }
};

// A list that goes round: past either end follows the other one, after one size of the page.
void ItemSelect::goRound(const Services& services, AskedFader<float>& scroll, float reach, int size) {
    if (scroll.now(services) < 0.0f) scroll.put(scroll.now(services) + reach + static_cast<float>(size));
    if (static_cast<float>(size) + reach < scroll.now(services)) scroll.put((scroll.now(services) - reach) - static_cast<float>(size));
}

namespace {

// Back to the end it has gone past; true if it had.
bool keepWithin(const Services& services, AskedFader<float>& scroll, float reach) {
    bool past = false;
    if (scroll.now(services) < 0.0f) {
        scroll.put(0.0f);
        past = true;
    }
    if (reach < scroll.now(services)) {
        scroll.put(reach);
        past = true;
    }
    return past;
}

// Where a scroll that runs will end.
float goalOf(const Services& services, AskedFader<float>& scroll) {
    const float now = scroll.now(services);
    if (!scroll.busy()) return now;
    return scroll.state == AskedFader<float>::Holding && scroll.length != 0.0f ? scroll.to : scroll.held;
}

}  // namespace

// ---- the loop

// Kanon.exe 0x1402279d0, LUNARiA.exe 0x140223710, AIR.exe 0x14022ce80, CARTAGRA.exe 0x14028da50.
void ItemSelect::body() {
    Running run;
    dragging = 0;
    edgeX = edgeY = 0;
    stopRunning();
    run.startedByMouse = services_.input->pointers.isMouse;
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        frame(run);
    }
}

// The loop from its top to its end; whoever returns early goes back to the top in the exe, which gives the frame back.
void ItemSelect::frame(Running& run) {
    Input& input = *services_.input;
    run.wasInFront = run.inFront;

    callEveryFrame();
    if (input.pointers.down() || (input.keys.held & ~input.keys.used) != 0) noteInput();
    if (onFrame) onFrame(*this);
    if (!begins && (allFlags() & kNoPageButtons) == 0) pressPageButtons();

    if (turning()) {
        nothingTouched();
        if ((allFlags() & kNoPointer) == 0 && !input.keys.isHeld(bit(Key::Tab)) && input.device == Device::Mouse) touchTurnButtons();
        run.overItem = false;
        return;
    }
    if (begins && !(rules_.blockedStaysBeginning && decided == kBlocked)) {
        begins = false;
        nothingTouched();
        run.overItem = false;
        return;
    }

    if (page < 0 || pageCount_ <= page) page = 0;
    Page& on = currentPage();
    if (!on.scrollY.moving(services_)) goRound(services_, on.scrollY, on.barY.reach, on.height);
    if (!on.scrollX.moving(services_)) goRound(services_, on.scrollX, on.barX.reach, on.width);

    const auto stepOptions = [&] {
        const int at = on.x - on.options->layout.viewLeft;
        if (-services_.width < at && at < services_.width) on.options->step();
    };
    if (GuideButtons::anyBusy(services_)) {
        if (on.options != nullptr) stepOptions();
        nothingTouched();
        run.overItem = false;
        return;
    }
    run.inFront = inFront();
    if (!run.inFront || page < 0 || pageCount_ <= page || restarts || runsThisFrame == 1) {
        rest(run);
        return;
    }
    if (on.options != nullptr && on.options->inHand()) {
        stepOptions();
        nothingTouched();
        run.overItem = false;
        return;
    }

    run.hit = -1;
    run.before = on.cursor.item;
    if (static_cast<int>(on.items.size()) <= on.cursor.item) on.cursor.item = run.before = 0;
    if (hoverOnly == 0 && run.before < 0) on.cursor.item = run.before = 0;
    if (!on.items.empty()) {
        if (run.before > -1 && on.items[static_cast<size_t>(run.before)].hidden) leaveHiddenItem(on);
        on.addTouchAreas();
    }
    if (followSlideScreens()) {
        pressedPageButton = -1;
        return;
    }
    if (pressMarks(false)) return;
    run.old = on.cursor.item;
    if (pressedPageButton > -1) {
        turnTo(pressedPageButton, true, true);
        pressedPageButton = -1;
        return;
    }

    if (hover(run, on)) return;
    if (scrollWithPointer(run, on, Axis::of(*this, run, on, true))) return;
    if (scrollWithPointer(run, on, Axis::of(*this, run, on, false))) return;
    if (rules_.letsPageGoForItem) letPageGoForItem(on);
    if (rules_.pressGoesByStart) pressByStart(run, on);
    else press(run, on);
    if (rules_.carriesItems) carryItems(run, on);
    if (rules_.wheelAlsoSideways ? scrollWithWheelKept(on) : scrollWithWheel(run, on)) return;
    if (moveWithKeys(run, on)) return;
    on.place(false);
    if (turnWithInput(on)) return;
    if (on.options == nullptr && decide(run, on)) return;
    if (on.options != nullptr) on.options->step();
    if (running && decided != kNothing) {
        // The hints of the task leave out a frame. Kanon.exe 0x140224f30.
        if (const FiberTask* now = services_.tasks != nullptr ? services_.tasks->current() : nullptr)
            for (ObjectLink* part = now->parts.first; part != nullptr; part = part->next())
                if (auto* hints = dynamic_cast<GuideButtons*>(part)) hints->skipUpdate = true;
    }
}

// Another task has the keys, or the list starts again: nothing is touched and nothing goes on by itself.
void ItemSelect::rest(Running& run) {
    run.inFront = false;
    nothingTouched();
    edgeX = edgeY = 0;
    stopRunning();
    dragging = 0;
    run.overItem = false;
    if (marks.pressed > -1) pressMarks(true);
}

void ItemSelect::callEveryFrame() {
    for (const auto& one : pages) {
        if (one->onFrame) one->onFrame(*one);
        for (Item& item : one->items)
            if (item.onFrame) item.onFrame(item);
    }
    for (Item& button : turnButtons)
        if (button.onFrame) button.onFrame(button);
    for (Item& button : buttonsNow())
        if (button.index < pageCount_ && button.onFrame) button.onFrame(button);
}

void ItemSelect::nothingTouched() {
    for (const auto& one : pages) {
        one->cursor.moved = services_.clock->counter();
        for (Item& item : one->items) item.touched = false;
    }
    for (Item& button : turnButtons) button.touched = false;
    for (auto& list : pageButtons)
        for (Item& button : list) button.touched = false;
}

// A button that shows a page is remembered until no page slides any more.
void ItemSelect::pressPageButtons() {
    const Input& input = *services_.input;
    const Pointers& pointers = input.pointers;
    for (Item& button : buttonsNow()) {
        if (pageCount_ <= button.index) continue;
        const bool pressed = pointers.tapped() || pointers.firstPress() ||
                             (pointers.steady() && std::fabs(pointers.dragY()) < std::fabs(pointers.dragX()));
        if (pressed && isIn(services_, pointers[0].position, button)) pressedPageButton = button.index;
    }
    for (auto& list : pageButtons)
        for (Item& button : list) button.touched = false;
    if (input.keys.isHeld(bit(Key::Tab)) || input.device != Device::Mouse) return;
    // Only the language's own buttons here (exe): with the Japanese ones in their place none lights up.
    for (Item& button : pageButtons[static_cast<size_t>(services_.language)]) {
        if (!canBeChosen(button) || !isIn(services_, {input.mouse.x, input.mouse.y}, button)) continue;
        button.touched = true;
        if (button.page != nullptr) light(button.page->cursor);
    }
}

void ItemSelect::touchTurnButtons() {
    if (pageCount_ <= 1 || (allFlags() & kNoTurning) != 0) return;
    const Mouse& mouse = services_.input->mouse;
    for (Item& button : turnButtons) {
        if (!canBeChosen(button) || !isIn(services_, {mouse.x, mouse.y}, button)) continue;
        button.touched = true;
        if (button.page != nullptr) light(button.page->cursor);
        if (rules_.turnButtonsLight) light(buttonCursor);
    }
}

// The item under the cursor has gone: to the first one that can be chosen, or else to the first one that is there.
void ItemSelect::leaveHiddenItem(Page& on) const {
    int to = -1;
    for (int i = 0; i < on.count && to < 0; ++i)
        if (canBeChosen(on.items[static_cast<size_t>(i)])) to = i;
    for (int i = 0; i < on.count && to < 0; ++i)
        if (!on.items[static_cast<size_t>(i)].hidden) to = i;
    if (to < 0) return;
    on.cursor.item = to;
    light(on.cursor);
    on.cursor.moved = services_.clock->counter();
}

// True while a slide screen of the task moves. When one begins to go, the list forgets the decision it waits with.
bool ItemSelect::followSlideScreens() {
    if (task == nullptr) return false;
    for (ObjectLink* part = task->parts.first; part != nullptr; part = part->next()) {
        auto* screen = dynamic_cast<SlideScreen*>(part);
        if (screen == nullptr) continue;
        if (screen->state == SlideScreen::SlidingOut || screen->state == SlideScreen::SlidingBack) {
            stop();  // whatever level it is
        }
        if (screen->state != SlideScreen::Resting) return true;
        if (screen->mover != nullptr && screen->mover->y[0].busy()) return true;
    }
    return false;
}

// ---- the mouse over the items

void ItemSelect::hoverPutOn(Running& run, Page& on, int item, bool withSound, bool onlyIfMoved) {
    Item& target = on.items[static_cast<size_t>(item)];
    if (item != on.cursor.item || !run.wasInFront || !run.overItem || on.cursor.item < 0) {
        const int from = on.cursor.item;
        on.cursor.item = item;
        light(on.cursor);
        run.overItem = canBeChosen(target);
        if (run.overItem) {
            // CARTAGRA.exe, after 0x14028f6ce: not for the item it was on already, and not while an item is carried.
            if (onlyIfMoved && (from == item || carries(on))) withSound = false;
            if (withSound) on.sound(3, -1, !(onlyIfMoved && rules_.hoverSoundNeverQuiet));  // CARTAGRA.exe 0x14028f82b
            on.cursor.moved = services_.clock->counter();
        }
    }
    target.touched = true;
    light(on.cursor);
}

// The mouse on the items, the buttons of the pages and the turn buttons. True: the page itself wants the frame.
bool ItemSelect::hover(Running& run, Page& on) {
    Input& input = *services_.input;
    const Mouse& mouse = input.mouse;
    const Point mouseAt{mouse.x, mouse.y};
    const int snap = services_.options->snapPointer;
    const bool snaps = (snap != 0 && on.mouseFollows != 0) || snap == 2;
    const bool mouseCame = mouse.moved && !mouse.ignorePosition;  // Kanon.exe 0x140247e20

    // One list puts it in a frame.
    double& lastPut = input.listPutMouseAt;
    bool put = false;
    if (lastPut != services_.clock->counter() && (allFlags() & kKeepMouse) == 0 && !mouseMoved && snaps) {
        put = on.putMouseOnCursor(false);
        lastPut = services_.clock->counter();
    }
    // The keys have put the mouse somewhere, and the cursor is on nothing: it is where the mouse is.
    bool sameItem = false;
    if (mouseMoved && snaps && input.device == Device::Keys && on.cursor.item < 0) {
        run.hit = on.itemAt(mouseAt);
        if (run.hit > -1) {
            if (run.hit < on.count && !on.items[static_cast<size_t>(run.hit)].hidden) {
                hoverPutOn(run, on, run.hit, run.startedByMouse || hoverOnly != 0 || mouseCame || mouseCounts, false);
                sameItem = true;
            } else {
                run.overItem = false;
                run.hit = -1;
            }
        }
    }
    // AIR.exe 0x14022e3cb, CARTAGRA.exe 0x14028f248: the next sound of moving is made whatever item the last one was for.
    if (rules_.keepsSoundItem && !sameItem) on.soundItem = -1;
    if (on.takesOver && on.takesOver(on)) return true;

    for (Item& item : on.items) item.touched = false;
    for (Item& button : turnButtons) button.touched = false;
    const bool tab = input.keys.isHeld(bit(Key::Tab));
    if ((allFlags() & kNoPageButtons) == 0 && !tab)
        for (Item& button : pageButtons[static_cast<size_t>(services_.language)])
            if (canBeChosen(button) && isIn(services_, mouseAt, button) && button.page != nullptr) light(button.page->cursor);

    if ((allFlags() & kNoPointer) == 0 && !tab && (input.device == Device::Mouse || put)) {
        // CARTAGRA.exe, after 0x14028f48d: not while a page is in the hand.
        const bool inHand = rules_.hoverByInner && (edgeX != 0 || edgeY != 0);
        if ((cut.w == 0 || cut.h == 0 || mouseIn(services_, mouse, cut)) && !inHand) {
            if (!run.startedByMouse && hoverOnly == 0 && !mouseCame && !mouseCounts && !put) {
                // The mouse rests: what it is on only lights up.
                const int item = on.itemAt(mouseAt);
                if (item > -1 && canBeChosen(on.items[static_cast<size_t>(item)])) {
                    on.items[static_cast<size_t>(item)].touched = true;
                    light(on.cursor);
                }
            } else {
                run.hit = on.itemAt(mouseAt);
                bool taken = false;
                if (run.hit > -1 && rules_.hoverByInner && !pointerInInner(on, run.hit)) {
                    run.hit = -1;
                } else if (run.hit > -1) {
                    if (run.hit < on.count) {
                        const Item& item = on.items[static_cast<size_t>(run.hit)];
                        taken = !item.hidden && (input.device != Device::Mouse || hoverOnly == 0 || canBeChosen(item));
                    }
                    if (taken) hoverPutOn(run, on, run.hit, run.startedByMouse || hoverOnly != 0 || mouseCame, rules_.hoverSoundsIfMoved);
                    else run.hit = -1;
                }
                if (!taken) run.overItem = false;
            }
        }
        touchTurnButtons();
    }

    // With a mouse the cursor may be on nothing, but it is remembered where it was.
    if (input.device == Device::Mouse && hoverOnly != 0 && decided == kNothing) {
        bool any = false;
        for (const Item& item : on.items) any = any || item.touched;
        if (!any && on.cursor.item > -1) on.cursor.item = rules_.forgetsItem ? -1 : ~on.cursor.item;
    }
    run.startedByMouse = false;
    if (rules_.tellsOfMouse) {
        // CARTAGRA.exe 0x14028fa5c: the frame in which the pointer comes on an item and the one in which it leaves it (`wasTouched`
        // is this frame's `touched`, kept by 0x14028d600), and what the item wants to know about the mouse.
        for (Item& item : on.items) {
            item.cameUnder = item.touched && !item.wasTouched;
            item.wentFrom = !item.touched && item.wasTouched;
        }
        for (Item& item : on.items) {
            if (!item.onMouse) continue;
            const Point corner{static_cast<float>(static_cast<int>(item.x)), static_cast<float>(static_cast<int>(item.y))};
            item.onMouse(item, {mouse.x - corner.x, mouse.y - corner.y});
        }
    }
    return false;
}

// CARTAGRA.exe, before 0x14028f6a2: an item that scrolls counts only while the pointer is in the part of the page that shows such
// items; a finger that is not down is asked nothing.
bool ItemSelect::pointerInInner(const Page& on, int item) const {
    if (item >= on.count || !on.items[static_cast<size_t>(item)].inInner || on.inner.w == 0 || on.inner.h == 0) return true;
    const Input& input = *services_.input;
    Point at{input.mouse.x, input.mouse.y};
    if (input.device != Device::Mouse) {
        if (!input.pointers.down()) return true;
        at = input.pointers[0].position;
    }
    const int left = on.inner.x + on.x, top = on.inner.y + on.y;
    return static_cast<float>(left) <= at.x && at.x < static_cast<float>(on.inner.w + left) && static_cast<float>(top) <= at.y &&
           at.y < static_cast<float>(top + on.inner.h);
}

// CARTAGRA.exe: an item of the page is in the hand or has just been let go.
bool ItemSelect::carries(const Page& on) {
    for (const Item& item : on.items)
        if (item.carried.state == Item::Carried::kNow || item.carried.state == Item::Carried::kLetGo) return true;
    return false;
}

// ---- scrolling with the mouse and the finger

// One direction: the bar, the page in the hand, and how it goes on afterwards. True: the frame is used up.
bool ItemSelect::scrollWithPointer(Running& run, Page& on, const Axis& axis) {
    Pointers& pointers = services_.input->pointers;
    // CARTAGRA.exe 0x14028fc6c, 0x1402900f0: only along a bar that has been drawn, and not while an item is carried.
    const bool drawn = !rules_.scrollsByDrawnBar || ((axis.vertical ? on.barTouch.h : on.barTouch.w) != 0 && !carries(on));
    if (axis.bar.reach != 0.0f && drawn && (allFlags() & kNoPointerScroll) == 0) {
        if (!pointers.down()) dragging = 0;
        if (axis.edge == 0 && dragBar(run, on, axis)) return true;
        if (dragging != 0) return true;
        if (pointers.down()) dragPage(run, on, axis);
        else runOn(on, axis);
    }
    // A finger that is put down again stops it: also on a page that can't be scrolled this way (0x14022ab89, 0x14022bdb1).
    if (axis.edge == 0 && axis.run != 0.0f && pointers.pressed()) axis.run = 0.0f;
    return false;
}

// The groove of the bar takes the page there, its thumb takes it along. True: the groove was tapped.
bool ItemSelect::dragBar(Running& run, Page& on, const Axis& axis) {
    const Pointers& pointers = services_.input->pointers;
    const Pointer& pointer = pointers[0];
    // Up and down the press has to begin on the bar, sideways it is enough that the pointer is there now (exe 0x14022ac7b).
    const bool onBar = axis.vertical ? beganIn(services_, pointer.start, on.barTouch) : isIn(services_, pointer.position, on.barTouch);
    if (pointers.down() && (onBar || dragging == 2)) {
        noteInput();
        axis.run = 0.0f;
        const float reach = axis.bar.reach;
        if (!isIn(services_, pointer.position, on.thumb) && dragging != 2) {
            const int track = axis.vertical ? on.barTouch.h : on.barTouch.w;
            const float from = axis.vertical ? pointer.position.y - static_cast<float>(on.barTouch.y) : pointer.position.x - static_cast<float>(on.barTouch.x);
            const float room = static_cast<float>(track + axis.bar.length * -2);
            float at = from - static_cast<float>(axis.bar.length);
            at = 0.0f <= at ? at : 0.0f;
            at = at <= room ? at : room;
            axis.scroll.put((at * reach) / room);
            dragging = 1;
        } else {
            const int size = axis.vertical ? on.height : on.width;
            const int thumb = axis.vertical ? on.thumb.h : on.thumb.w;
            // Sideways the place is taken from the groove's left end, up and down from the screen's top.
            const float at = axis.vertical ? pointer.position.y : pointer.position.x - static_cast<float>(on.barTouch.x);
            float& grabbed = axis.vertical ? run.grabbedY : run.grabbedX;
            float& scrollAtGrab = axis.vertical ? run.scrollAtGrabY : run.scrollAtGrabX;
            if (static_cast<unsigned>(dragging) < 2) {
                grabbed = at;
                scrollAtGrab = axis.scroll.now(services_);
            }
            axis.scroll.put(((at - grabbed) * reach) / static_cast<float>(size - thumb) + scrollAtGrab);
            keepWithin(services_, axis.scroll, reach);
            dragging = 2;
        }
    }
    return pointers.tapped() && isIn(services_, pointer.position, on.barTouch);
}

// The page follows the finger.
void ItemSelect::dragPage(Running& run, Page& on, const Axis& axis) {
    (void)run;
    Pointers& pointers = services_.input->pointers;
    const Pointer& pointer = pointers[0];
    noteInput();
    const Box area{on.areaX, on.areaY, on.areaW, on.areaH};
    const bool ownArea = (axis.vertical ? on.areaH : on.areaW) != 0;
    if (rules_.dragsFromInner && (axis.vertical ? on.inner.h : on.inner.w) != 0) {
        // CARTAGRA.exe 0x14028ff0b, 0x140290687: the press has to begin where the items that scroll are seen.
        if (!beganIn(services_, pointer.start, {on.inner.x + on.x, on.inner.y + on.y, on.inner.w, on.inner.h})) return;
    } else if (!beganIn(services_, pointer.start, ownArea ? area : boxOf(on))) {
        return;
    }
    // CARTAGRA.exe 0x14028ff5d: not while an item is carried (it asks the items in the order they are drawn in).
    if (rules_.dragsFromInner)
        for (const Item* item : on.drawOrder)
            if (item->carried.state == Item::Carried::kNow || item->carried.state == Item::Carried::kLetGo) return;
    pointers.hold();
    if (axis.edge == 0) axis.dragFrom = axis.scroll.now(services_);
    axis.scroll.put(axis.dragFrom - (axis.vertical ? pointers.dragY() : pointers.dragX()));
    if (axis.wrap == 2) {
        goRound(services_, axis.scroll, axis.bar.reach, on.height);  // the height sideways, too (exe 0x14022b3c8)
        axis.edge = 1;
    } else {
        axis.edge = keepWithin(services_, axis.scroll, axis.bar.reach) ? -1 : 1;
    }
    if (!pointer.used) {
        const float mean = axis.vertical ? pointer.mean.y : pointer.mean.x;
        const float movement = axis.vertical ? pointer.movement.y : pointer.movement.x;
        axis.run = -(std::fabs(mean) <= std::fabs(movement) ? movement : mean);
    } else {
        axis.run = -0.0f;
    }
}

// Let go, it goes on by itself and gets slower.
void ItemSelect::runOn(Page& on, const Axis& axis) {
    if (axis.run != 0.0f) {
        services_.input->pointers.useFlick();
        float step = axis.run;
        if (rules_.runsByTime && axis.vertical) {
            // CARTAGRA.exe 0x1402902de: as far as the time that has passed takes it.
            step = stickSpeedY < step ? stickSpeedY : step;
            step = -stickSpeedY > step ? -stickSpeedY : step;
            axis.scroll.put(static_cast<float>(static_cast<double>(step) * services_.clock->units() +
                                               static_cast<double>(axis.scroll.now(services_))));
        } else if (rules_.runsByTime) {
            // CARTAGRA.exe 0x1402908ba: sideways the time is in the limit and not in the step, the limit is the one for up and down,
            // and the time is a frame's at the display's rate.
            const double limit = static_cast<double>(stickSpeedY) * services_.clock->unitsPerFrame();
            if (static_cast<double>(step) > limit) step = static_cast<float>(limit);
            if (-limit > static_cast<double>(step)) step = static_cast<float>(-limit);
            axis.scroll.put(axis.scroll.now(services_) + step);
        } else {
            if (axis.vertical) step = step <= axis.limit ? step : axis.limit;
            else if (axis.limitIfAbove < step) step = axis.limit;
            step = -axis.limit <= step ? step : -axis.limit;
            axis.scroll.put(axis.vertical ? step + axis.scroll.now(services_) : axis.scroll.now(services_) + step);
        }
        if (axis.wrap == 2) goRound(services_, axis.scroll, axis.bar.reach, on.height);  // see dragPage()
        else if (keepWithin(services_, axis.scroll, axis.bar.reach)) axis.run = 0.0f;
        if (rules_.runsByTime) {
            // CARTAGRA.exe 0x14029044d, 0x140290a33: by the time, and by the width of the screen.
            const double slower = (axis.vertical ? services_.clock->units() : services_.clock->unitsPerFrame()) * 1280.0 /
                                  static_cast<double>(services_.width);
            if (0.0f < axis.run) {
                axis.run = static_cast<float>(static_cast<double>(axis.run) - slower);
                if (0.0f >= axis.run) axis.run = 0.0f;
            } else if (axis.run < 0.0f) {
                axis.run = static_cast<float>(slower + static_cast<double>(axis.run));
                if (!(axis.run < 0.0f)) axis.run = 0.0f;
            }
        } else {
            const float slower = static_cast<float>(services_.height) / 720.0f;
            if (0.0f < axis.run) {
                axis.run = axis.run - slower;
                if (!(0.0f < axis.run)) axis.run = 0.0f;
            } else if (axis.run < 0.0f) {
                axis.run = slower + axis.run;
                if (0.0f <= axis.run) axis.run = 0.0f;
            }
        }
    }
    axis.edge = 0;
}

// ---- finger and mouse button on an item: the cursor goes there; decide() has the rest

void ItemSelect::press(Running& run, Page& on) {
    if ((allFlags() & kNoPointer) != 0) return;
    Pointers& pointers = services_.input->pointers;
    Pointer& pointer = pointers[0];
    const bool here = on.width == 0 || on.height == 0 || beganIn(services_, pointer.start, boxOf(on)) ||
                      (on.areaW != 0 && beganIn(services_, pointer.start, {on.areaX, on.areaY, on.areaW, on.areaH})) ||
                      (rules_.handEndsOrder && on.layout.arrangement != kFree && !on.inOrder);
    if (!here) return;
    if (!pointers.tapped() && !pointers.anyPress() && !pointers.steady()) return;
    if (pointers.earlyFlickX() != 0.0f || pointers.earlyFlickY() != 0.0f) return;
    noteInput();
    run.hit = on.itemAt(pointer.position);
    if (run.hit < 0) return;
    if (on.count <= run.hit) {
        run.hit = -1;
        return;
    }
    const Item& item = on.items[static_cast<size_t>(run.hit)];
    if (item.hidden || (services_.input->device == Device::Mouse && !canBeChosen(item))) {
        run.hit = -1;
        return;
    }
    const int from = on.cursor.item;
    if (run.hit != from) {
        on.cursor.item = run.hit;
        if (on.onMove) on.onMove(on, run.hit, from, -1);
        if (!on.cursorSeen() || !pointers.tapped()) {
            on.sound(3);
            on.cursor.moved = services_.clock->counter();
            if (!pointers.down() || pointers.anyPress()) {
                if (on.scrollToCursor(5)) pointers.use();
            }
        }
    }
    light(on.cursor);
    // planetarian_SnowGlobe.exe 0x140234500, before 0x1402377fd: a finger that rests on an item that can be carried picks it up.
    if (!rules_.carriesItems || carries(on) || !pointers.steady() || run.hit != on.itemAt(pointer.start)) return;
    Item& picked = on.items[static_cast<size_t>(run.hit)];
    if (picked.carried.state == Item::Carried::kCan) picked.carried.state = Item::Carried::kNow;
}

// CARTAGRA.exe 0x140290b1a to 0x140290cd3: a page in the hand is let go for an item that can be carried, when the finger that
// came down on it moves more across the way the page scrolls than along it. The press then begins where the finger is.
void ItemSelect::letPageGoForItem(Page& on) {
    Pointers& pointers = services_.input->pointers;
    const Point downAt = pointers[0].downAt;
    const Box area{on.areaX + on.x, on.areaY + on.y, on.areaW, on.areaH};
    const auto canBeCarried = [&] {
        const int item = on.itemAt(downAt);
        if (item < 0) return false;
        const Item& under = on.items[static_cast<size_t>(item)];
        return (!under.inInner || area.w == 0 || beganIn(services_, downAt, area)) && under.carried.state == Item::Carried::kCan;
    };
    if (edgeX != 0 && canBeCarried()) {
        const float across = std::fabs(pointers.speedX()), along = std::fabs(pointers.speedY());
        if (across != 0.0f && 0.55f <= along / across && edgeX != 0) {
            edgeX = 0;
            pointers.holdHere();
        }
    }
    if (edgeY != 0 && canBeCarried()) {
        const float across = std::fabs(pointers.speedX()), along = std::fabs(pointers.speedY());
        if (along != 0.0f && 0.55f <= across / along && edgeY != 0) {
            edgeY = 0;
            pointers.holdHere();
        }
    }
}

// CARTAGRA.exe 0x140290cd3 to 0x140291150: its press. The item has to be under the finger where it is and where it came down
// (moved along with what the page has scrolled since); nothing while the page is in the hand; a finger that rests on an
// item that can be carried picks it up.
void ItemSelect::pressByStart(Running& run, Page& on) {
    if ((allFlags() & kNoPointer) != 0 || edgeX != 0 || edgeY != 0) return;
    Pointers& pointers = services_.input->pointers;
    Pointer& pointer = pointers[0];
    const Box area{on.areaX + on.x, on.areaY + on.y, on.areaW, on.areaH};
    const bool here = on.width == 0 || on.height == 0 || beganIn(services_, pointer.downAt, boxOf(on)) ||
                      (area.w != 0 && beganIn(services_, pointer.downAt, area)) || (on.layout.arrangement != kFree && !on.inOrder);
    if (!here) return;
    Point began = pointer.downAt;
    if (area.w != 0 && beganIn(services_, began, area)) {
        began.x = began.x + (run.dragFromX - on.scrollX.now(services_));
        began.y = began.y + (run.dragFromY - on.scrollY.now(services_));
    }
    if (!pointers.tapped() && !pointers.anyPress() && !pointers.steady()) return;
    if (pointers.earlyFlickX() != 0.0f || pointers.earlyFlickY() != 0.0f) return;
    noteInput();
    const auto inArea = [&] { return area.w == 0 || beganIn(services_, began, area); };
    const int now = on.itemAt(pointer.position);
    if (now > -1) {
        const Item& item = on.items[static_cast<size_t>(now)];
        if (canBeChosen(item) && (!item.inInner || inArea())) run.hit = now;
    }
    const int first = inArea() || !pointers.tapped() ? on.itemAt(began) : now;
    if (first < 0) return;
    if (run.hit < 0 && now > -1) run.hit = now;
    if (on.count <= first || on.items[static_cast<size_t>(first)].hidden ||
        (services_.input->device == Device::Mouse && !canBeChosen(on.items[static_cast<size_t>(first)]))) {
        run.hit = -1;
        return;
    }
    const int from = on.cursor.item;
    if (run.hit != from) {
        if (run.hit > -1) on.cursor.item = run.hit;
        if (on.onMove) on.onMove(on, run.hit, from, -1);
        if (!on.cursorSeen(true) || !pointers.tapped()) {
            if (run.hit > -1 && (canBeChosen(on.items[static_cast<size_t>(run.hit)]) || services_.input->device != Device::Mouse))
                on.sound(3, run.hit, true);
            on.cursor.moved = services_.clock->counter();
            if (!pointers.down() || pointers.anyPress()) {
                if (on.scrollToCursor(5)) pointers.use();
            }
        }
    }
    light(on.cursor);
    if (carries(on)) return;
    if (pointers.steady() && run.hit == first) {
        Item& item = on.items[static_cast<size_t>(first)];
        if (item.carried.state == Item::Carried::kCan) {
            item.carried.state = Item::Carried::kNow;
            on.cursor.item = first;
        }
    }
}

// CARTAGRA.exe 0x140291150 to 0x1402913d9: the items in the hand. One that is carried is told in every frame where the finger
// is and which item is under it, and says whether it may go there; when the finger lets go it is told once more.
void ItemSelect::carryItems(Running& run, Page& on) {
    const Input& input = *services_.input;
    const Pointers& pointers = input.pointers;
    for (Item& item : on.items) {
        Item::Carried& carried = item.carried;
        if (carried.state == Item::Carried::kNow) {
            if (!pointers.down()) {
                carried.state = Item::Carried::kLetGo;
            } else if (carried.move) {
                carried.pointer = pointers[0].position;
                if (!carried.move(item, Item::Carried::kNow, carried.pointer, run.hit)) {
                    carried.onto = -1;
                } else if (run.hit < 0) {
                    if (carried.onto > -1) carried.onto = -1;
                } else {
                    carried.onto = run.hit;
                    if (item.index != run.hit) {
                        // The item under it does not light up, and with a mouse the cursor is not on it.
                        Item& under = on.items[static_cast<size_t>(run.hit)];
                        under.touched = false;
                        under.cameUnder = false;
                        if (input.device == Device::Mouse && on.cursor.item == run.hit) on.cursor.item = -1;
                    }
                }
            }
        } else if (carried.state == Item::Carried::kLetGo) {
            if (carried.move) carried.move(item, Item::Carried::kLetGo, carried.pointer, carried.onto);
            carried.state = Item::Carried::kCan;
        }
    }
}

// ---- wheel, stick and keys

// Up or down to where the next row begins, in 8 frames. False: there is no way to go.
bool ItemSelect::scrollStep(Page& on, bool down, float goal) const {
    const float row = static_cast<float>(on.layout.itemHeight);
    if (down) {
        if (!(goal < on.barY.reach)) return false;
        const float to = (goal - std::fmod(goal, row)) + row;
        on.scrollY.glide(on.barY.reach < to ? on.barY.reach : to, 8, 0);
        return true;
    }
    if (!(0.0f < goal)) return false;
    const float rest = std::fmod(goal, row);
    float to = goal - rest;
    if (rest == 0.0f) to -= row;
    on.scrollY.glide(0.0f > to ? 0.0f : to, 8, 0);
    return true;
}

bool ItemSelect::scrollWithWheel(Running& run, Page& on) {
    if (on.barY.reach == 0.0f || (allFlags() & kNoPointerScroll) != 0 || on.options != nullptr) return false;
    const int wheel = services_.input->mouse.wheel;
    for (int notch = 0; notch < std::abs(wheel); ++notch) {
        const bool down = wheel > 0;
        if (scrollStep(on, down, goalOf(services_, on.scrollY)) && (down || on.cursor.item != run.before)) on.sound(3);
    }
    return wheel != 0;
}

// CARTAGRA.exe 0x1402913d9 to 0x1402917e4: its wheel. Where the page has an area for it, the mouse has to be in it. While
// the page can be scrolled the wheel does nothing else (no action of the keys' list; planetarian_SnowGlobe.exe 0x140234500 has
// neither the area nor this), it scrolls sideways too if the page
// says so, and every notch that scrolls makes the sound. True: the wheel was turned.
bool ItemSelect::scrollWithWheelKept(Page& on) {
    Input& input = *services_.input;
    if (rules_.wheelIsKept && on.wheelArea.w != 0) {
        const Box area{on.wheelArea.x + x + slideX.now(services_) + on.layout.x, on.wheelArea.y + y + slideY.now(services_) + on.layout.y,
                       on.wheelArea.w, on.wheelArea.h};
        if (!beganIn(services_, {input.mouse.x, input.mouse.y}, area)) return false;
        input.keys.withhold(Key::WheelDown);
        input.keys.withhold(Key::WheelUp);
    }
    const auto turned = [&](AskedFader<float>& scroll, float reach, int size) {
        if (rules_.wheelIsKept) {
            input.keys.withhold(Key::WheelDown);
            input.keys.withhold(Key::WheelUp);
        }
        const int wheel = input.mouse.wheel;
        const float row = static_cast<float>(size);
        for (int notch = 0; notch < std::abs(wheel); ++notch) {
            const float goal = goalOf(services_, scroll);
            if (wheel < 0) {
                if (!(0.0f < goal)) continue;
                const float rest = std::fmod(goal, row);
                float to = goal - rest;
                if (rest == 0.0f) to -= row;
                scroll.glide(0.0f > to ? 0.0f : to, 8, 0);
            } else {
                if (!(goal < reach)) continue;
                const float to = (goal - std::fmod(goal, row)) + row;
                scroll.glide(reach < to ? reach : to, 8, 0);
            }
            on.sound(3, -1, true);
        }
        return wheel != 0;
    };
    const bool may = (allFlags() & kNoPointerScroll) == 0 && on.options == nullptr &&
                     (!rules_.scrollsByDrawnBar || (on.barTouch.w != 0 && on.barTouch.h != 0));
    if (on.wheelSideways && on.barX.reach != 0.0f && may && turned(on.scrollX, on.barX.reach, on.layout.itemWidth)) return true;
    return on.barY.reach != 0.0f && may && turned(on.scrollY, on.barY.reach, on.layout.itemHeight);
}

bool ItemSelect::scrollWithStick(Page& on, const Axis& axis) {
    const Keys& keys = services_.input->keys;
    const float stick = axis.vertical ? keys.stickY : keys.stickX;
    if ((axis.vertical ? keys.stickYUsed : keys.stickXUsed) || stick == 0.0f) return false;
    // CARTAGRA.exe 0x140291821, 0x140291959: it asks for the bar that was drawn and not for how far the page can go, and up and
    // down for the bar's width, sideways for its height.
    if (rules_.scrollsByDrawnBar ? (axis.vertical ? on.barTouch.w : on.barTouch.h) == 0 : axis.bar.reach == 0.0f) return false;
    if (axis.scroll.moving(services_)) return false;
    noteInput();
    axis.scroll.put(stick * (axis.vertical ? stickStepY : stickStepX) + axis.scroll.now(services_));
    keepWithin(services_, axis.scroll, axis.bar.reach);
    return true;
}

// The cursor has gone with a key from `run.old`. `always`: with the sound even if it is where the frame found it.
void ItemSelect::movedByKey(Running& run, Page& on, int direction, bool always) {
    light(on.cursor);
    on.cursor.moved = services_.clock->counter();
    if (on.onMove) on.onMove(on, on.cursor.item, run.old, direction);
    if (!always && on.cursor.item == run.before) return;
    on.sound(3);
    if (mouseMoved) on.putMouseOnCursor(false);
}

bool ItemSelect::moveWithKeys(Running& run, Page& on) {
    if ((allFlags() & (kNoKeys | kNoMoveKeys)) != 0 || on.options != nullptr) return false;
    if (scrollWithStick(on, Axis::of(*this, run, on, true))) return true;
    if (scrollWithStick(on, Axis::of(*this, run, on, false))) return true;

    Input& input = *services_.input;
    const Keys& keys = input.keys;
    const bool left = keys.leftRepeated();
    const bool right = keys.rightRepeated();
    // Kanon.exe 0x140225d60, 0x140225db0.
    const bool up = (allFlags() & kStickNotUpDown) != 0 ? keys.isRepeated(bit(Key::Up)) : keys.upRepeated();
    const bool down = (allFlags() & kStickNotUpDown) != 0 ? keys.isRepeated(bit(Key::Down)) : keys.downRepeated();
    const int direction = down ? kDown : up ? kUp : right ? kRight : left ? kLeft : -1;
    // KOUSAI_TOSHI.exe 0x140264460, after 0x140262310: also without a key.
    if (on.itemByStick) {
        const int to = on.itemByStick(on);
        if (to != on.cursor.item) {
            noteInput();
            stopRunning();
            if (to < 0 || to >= on.count) return false;
            input.hideCursor();
            on.cursor.item = to;
            movedByKey(run, on, direction, false);
            return false;
        }
    }
    if (direction == -1) return false;

    if (on.nextItem) {
        noteInput();
        stopRunning();
        const int to = on.nextItem(on, on.cursor.item, static_cast<Direction>(direction));
        if (to > -1 && to < on.count && to != on.cursor.item) {
            if (rules_.freeMoveHidesMouse) input.hideCursor();
            on.cursor.item = to;
            movedByKey(run, on, direction, false);
        }
        return false;
    }
    if (on.layout.arrangement == kFree) {
        noteInput();
        stopRunning();
        if (on.moveCursor(on.cursor.item, static_cast<Direction>(direction))) {
            if (rules_.freeMoveHidesMouse) input.hideCursor();
            movedByKey(run, on, direction, false);
        }
        return false;
    }
    if (up || down) return moveAlong(run, on, !up);
    if (left && on.layout.columns != 0) return moveAcross(run, on, false);
    if (right && on.layout.columns != 0) return moveAcross(run, on, true);
    return false;
}

// CARTAGRA.exe, before 0x140291c75 (left), 0x140291fd4 (right), 0x14029228d (down), 0x140292424 (up): a key that moves a cursor that is
// on no item starts at the item under the mouse, if that is one that can't be chosen. It answers where the cursor was, for
// a step that leads nowhere, or kUnset. All but the key to the left also take what is under the mouse for what was hit.
int ItemSelect::startAtMouse(Running& run, Page& on, bool setsHit) const {
    if (!rules_.keysStartAtMouse || on.cursor.item > -1) return kUnset;
    const int under = on.itemAt({services_.input->mouse.x, services_.input->mouse.y});
    if (setsHit) run.hit = under;
    if (under < 0 || on.count <= under) return kUnset;
    const Item& item = on.items[static_cast<size_t>(under)];
    if (item.hidden || canBeChosen(item)) return kUnset;
    const int was = on.cursor.item;
    on.cursor.item = under;
    return was;
}

// Up and down. The first key brings a cursor back that was scrolled out of sight.
bool ItemSelect::moveAlong(Running& run, Page& on, bool down) {
    Input& input = *services_.input;
    const int back = startAtMouse(run, on, true);
    stopRunning();
    noteInput();
    if (on.barX.reach != 0.0f) {  // (sic) the other direction's
        if (!on.cursorIn(false)) return true;
        if (!on.cursorIn(true)) {
            on.scrollToCursor(5);
            return true;
        }
    }
    const Layout& grid = on.layout;
    if (grid.rows != 0) {
        input.hideCursor();
        if (step(on, on.cursor.item, {grid.arrangement, grid.columns, grid.rows, grid.wrapY, grid.skipsGaps}, down ? kDown : kUp))
            movedByKey(run, on, down ? kDown : kUp, down);
        else if (back != kUnset) on.cursor.item = back;
        input.hideCursor();
        return true;
    }
    if (on.barY.reach == 0.0f) return false;
    // A column without rows (one item as high as all of them): the keys only scroll.
    input.hideCursor();
    if (scrollStep(on, down, goalOf(services_, on.scrollY)) && (down || on.cursor.item != run.before)) {
        on.sound(3);
        if (mouseMoved) on.putMouseOnCursor(false);
    }
    return true;
}

// Left and right.
bool ItemSelect::moveAcross(Running& run, Page& on, bool right) {
    Input& input = *services_.input;
    const int back = startAtMouse(run, on, right);
    stopRunning();
    noteInput();
    if (on.barY.reach != 0.0f) {
        if (!on.cursorIn(false)) return true;
        if (!on.cursorIn(true)) {
            on.scrollToCursor(5);
            return true;
        }
    }
    input.hideCursor();
    const Layout& grid = on.layout;
    if (step(on, on.cursor.item, {grid.arrangement, grid.columns, grid.rows, grid.wrapX, grid.skipsGaps}, right ? kRight : kLeft))
        movedByKey(run, on, right ? kRight : kLeft, false);
    else if (back != kUnset) on.cursor.item = back;
    if (right) return false;  // (sic) the rest of the frame goes on
    input.hideCursor();
    return true;
}

// ---- turning pages

namespace {

// Everything that turns the pages one way.
struct Turner {
    uint64_t keys;
    bool sideButton;
    bool swipe;
    int arrow;       // which turn button has to be there ...
    int arrowPlace;  // ... and where it is touched: another one when the pages go the other way (exe)
    uint64_t wheel;
};

}  // namespace

bool ItemSelect::turnWithInput(Page& on) {
    if (pageCount_ <= 1 || (allFlags() & kNoTurning) != 0) return false;
    if (pagesBelow != 0 && pagesBelow != 1) return false;
    Input& input = *services_.input;
    const Pointers& pointers = input.pointers;
    const bool pageKeys = (allFlags() & kNoPageKeys) == 0;
    const uint64_t onKeys = bits(Key::C, Key::PadR1) | (pageKeys ? bit(Key::PageDown) : 0);
    const uint64_t backKeys = bits(Key::Z, Key::PadL1) | (pageKeys ? bit(Key::PageUp) : 0);
    const bool side = services_.options->sideButtons == 1;
    const bool forward = side && input.mouse.forward.down();
    const bool back = side && input.mouse.back.down();

    // Where a swipe has to begin: on the page, or in an area of the list's own (only for pages side by side).
    Box area = boxOf(on);
    if (area.w == 0 || area.h == 0) area = {0, 0, services_.width, services_.height};
    if (pagesBelow == 0 && touchArea.w != 0 && touchArea.h != 0) area = touchArea;
    const auto swiped = [&](bool did) { return did && beganIn(services_, pointers[0].start, area); };

    const auto asked = [&](const Turner& turner) {
        if (input.keys.isHeld(turner.keys) || turner.sideButton || turner.swipe) return true;
        const Item& arrow = turnButtons[static_cast<size_t>(turner.arrow)];
        if (arrow.index > -1 && canBeChosen(arrow) && pointers.down() &&
            isIn(services_, pointers[0].position, turnButtons[static_cast<size_t>(turner.arrowPlace)]))
            return true;
        return turner.wheel != 0 && input.keys.isPressed(turner.wheel);
    };

    Turner toNext, toPrevious;
    if (pagesBelow == 0) {
        const Turner rightwards{onKeys, forward, swiped(pointers.flicksLeft()), 1, 1, 0};
        const Turner leftwards{backKeys, back, swiped(pointers.flicksRight()), 0, 0, 0};
        toNext = fromRight ? leftwards : rightwards;
        toPrevious = fromRight ? rightwards : leftwards;
    } else {
        const Turner upwards{backKeys, forward, swiped(pointers.flicksDown()), 1, 1, bit(Key::WheelUp)};
        const Turner downwards{onKeys, back, swiped(pointers.flicksUp()), 0, 0, bit(Key::WheelDown)};
        toNext = fromRight ? downwards : upwards;
        toPrevious = fromRight ? upwards : downwards;
    }
    toNext.arrowPlace = 1;
    toPrevious.arrowPlace = 0;

    if (asked(toNext) && turnedBy(1)) return true;
    return asked(toPrevious) && turnedBy(-1);
}

// 1: to the next page, -1: to the one before. A finger that did it does no more.
bool ItemSelect::turnedBy(int by) {
    noteInput();
    const int last = by > 0 ? pageCount_ - 1 : 0;
    if (pageCount_ <= 1 || (!wraps && page == last)) return false;
    if (!turnByNumber(by, true)) return false;  // CARTAGRA.exe 0x14028b510, 0x14028b5d0, which may let the pages fade
    Pointers& pointers = services_.input->pointers;
    if (pointers.down()) pointers[0].usedTap = true;
    return true;
}

// ---- the decision

// CARTAGRA.exe 0x140292e95 and 0x140292f3d: the keys that decide are the page's, or those of the item under the cursor if
// it has its own; none = Key::Decide. `forOnlyItem`: as the exe works them out for the page with one item, where a cursor
// on no item is put on it: there it compares the cursor with the number of pages and, with a cursor that is on none or
// beyond that, takes the first page's keys if the first item has some (sic).
uint64_t ItemSelect::decideKeys(const Page& on, bool forOnlyItem) const {
    uint64_t keys = on.decideKeys;
    const int at = on.cursor.item;
    const bool onItem = at > -1 && static_cast<size_t>(at) < on.items.size();
    if (!forOnlyItem) {
        if (onItem && on.items[static_cast<size_t>(at)].decideKeys != 0) keys = on.items[static_cast<size_t>(at)].decideKeys;
    } else if (!on.items.empty()) {
        if (at < 0 || pages.size() <= static_cast<size_t>(at)) {
            if (on.items[0].decideKeys != 0) keys = pages.front()->decideKeys;
        } else if (onItem && on.items[static_cast<size_t>(at)].decideKeys != 0) {
            keys = on.items[static_cast<size_t>(at)].decideKeys;
        }
    }
    return keys != 0 ? keys : bit(Key::Decide);
}

// The menus' voices, Kanon.exe 0x1402f2dd0 (with the character of the options).
void ItemSelect::sayFor(int event) const {
    if (playVoice) playVoice(event);
    else if (services_.menuVoice) services_.menuVoice(event);
}

// True: the frame is used up.
bool ItemSelect::decide(Running& run, Page& on) {
    Input& input = *services_.input;
    Pointers& pointers = input.pointers;
    const bool mayKey = (allFlags() & kNoKeys) == 0;
    if (input.keys.isPressed(decideKeys(on, true)) && mayKey && on.cursor.item < 0 && on.count == 1) on.cursor.item = 0;
    const uint64_t keys = decideKeys(on, false);
    const bool key = input.keys.isPressed(keys) && mayKey;
    if (decided == kNothing && !key && (run.hit < 0 || !pointers.tapped())) return false;
    if (on.cursor.item < 0) return false;
    // CARTAGRA.exe 0x140293060: a tap decides the item it is on, wherever the cursor is; and how it was decided is kept.
    Choice::How how;
    if (rules_.tapDecidesWhatIsHit && pointers.tapped() && run.hit > -1) on.cursor.item = run.hit;
    how.keys = input.keys.pressed & ~input.keys.used & keys;
    if (pointers.tapped() && run.hit > -1) (input.device == Device::Mouse ? how.byMouse : how.byFinger) = true;
    noteInput();

    // First the item has to be seen, all of it.
    const bool onlySelects = (allFlags() & kTapsOnlySelect) != 0;
    if (!onlySelects || pointers.tapped()) {
        for (const float reach : {on.barY.reach, on.barX.reach}) {
            if (reach == 0.0f) continue;
            if (on.scrollToCursor(5) && !on.scrolledByHand) return true;
            if (!on.cursorSeen()) {
                on.sound(5);
                return true;
            }
        }
    }
    if (onlySelects) {
        if (pointers.tapped() && run.before != on.cursor.item) on.sound(3);
        return false;
    }

    const int at = on.cursor.item;
    if (page < 0 || pageCount_ <= page || at < 0 || on.count <= at || !canBeChosen(on.items[static_cast<size_t>(at)])) {
        if (!on.items.empty()) on.sound(5);
        decided = kNothing;
        return false;
    }
    if (decided != kBlocked) {
        decided = kDecided;
        if (pointers[0].down || pointers[0].tap) pointers[0].usedTap = true;
        Item& item = on.items[static_cast<size_t>(at)];
        if (item.mayDecide) {
            if (!item.mayDecide(item)) decided = kNothing;
        } else {
            on.sound(4);
            if (item.sound != 0) sayFor(item.sound);
        }
        if (decided == kNothing) return true;
        if (!waitAfterDecision(run, on)) return true;
    }
    choice().how = how;  // CARTAGRA.exe 0x1402935a5; the others have no such record, and nothing of theirs asks for it
    chosen = choice();
    running = false;
    // Somebody took the cursor away during the wait: the exe goes on with what lies before the items.
    if (chosen.item < 0 || on.count <= chosen.item) return false;
    Item& item = on.items[static_cast<size_t>(chosen.item)];
    if (item.soundAfter != 0) sayFor(item.soundAfter);
    if (item.onDecided) {
        inCallback = true;
        item.onDecided(item);
        inCallback = false;
    }
    return false;
}

// The item flashes for a while. The task it opens starts already and may use the time to load. False: somebody has taken
// the decision back in that time (CARTAGRA.exe alone).
bool ItemSelect::waitAfterDecision(Running& run, Page& on) {
    Cursor& cursor = on.cursor;
    // CARTAGRA.exe 0x140293310, 0x140293368: an item's own times come first (in the others an item has none).
    const Item& decidedItem = on.items[static_cast<size_t>(cursor.item)];
    const int own = decidedItem.waitAfter, ownTouch = decidedItem.waitAfterTouch;
    float waits = static_cast<float>(own != kUnset ? own : on.waitAfter == kUnset ? waitAfter : on.waitAfter);
    const int touch = ownTouch != kUnset ? ownTouch : on.waitAfterTouch == kUnset ? waitAfterTouch : on.waitAfterTouch;
    if (run.hit > -1 && touch != kUnset) waits = static_cast<float>(touch);
    cursor.waits = waits;
    cursor.decided = true;
    cursor.decidedAt = services_.clock->counter();
    if (waits != 0.0f) {
        Task* const opens = choice().task;
        const auto waiting = [&] { return opens != nullptr && !opens->startedWithParents(); };
        if (waiting()) {
            const int value = on.items[static_cast<size_t>(cursor.item)].choice.value;
            opens->setMode(value != kUnset ? value : -1);
        }
        int step = 0;
        const auto left = [&] {
            cursor.waits = static_cast<float>(static_cast<double>(cursor.waits) - services_.clock->units());
            return cursor.waits;
        };
        while (0.0f <= left()) {
            // CARTAGRA.exe 0x1402934b0: the cursor stays as it is then, still marked as decided.
            if (rules_.waitCanBeTakenBack && decided == kNothing) return false;
            if (waiting()) {
                FiberTask* const now = services_.tasks->current();
                services_.tasks->setCurrent(opens);
                opens->onLongStep(step++, static_cast<int>(waits));
                services_.tasks->setCurrent(now);
            }
            Fiber::yield();
        }
    }
    if (rules_.waitCanBeTakenBack && decided == kNothing) return false;  // CARTAGRA.exe 0x140293574
    cursor.waits = 0.0f;
    light(cursor);
    cursor.decided = false;
    return true;
}

// ---- the cursor's step from item to item, 0x14022f1e0 to 0x140230c43: the exe has four functions that differ only in what
// is a line and what the way along it

namespace {

struct Grid {
    const ItemSelect::Page& on;
    int arrangement, columns, rows;

    bool isRows() const { return arrangement == ItemSelect::kRows || arrangement == ItemSelect::kRowsFromRight; }
    int index(int column, int row) const {
        if (isRows()) return row * columns + column;
        if (arrangement == ItemSelect::kColumns) return rows * column + row;
        return -1;
    }
    int columnOf(int item) const { return isRows() ? item % columns : arrangement == ItemSelect::kColumns ? item / rows : -1; }
    int rowOf(int item) const { return isRows() ? item / columns : arrangement == ItemSelect::kColumns ? item % rows : -1; }
    bool there(int column, int row) const {
        const int item = index(column, row);
        return item > -1 && item < on.count && !on.items[static_cast<size_t>(item)].hidden;
    }
};

// A step along a line of items; `along` counts on the way, `across` says which line. Lines that are not full are looked at
// from their neighbours, too (`crosses`).
struct Line {
    const Grid& grid;
    bool vertical;  // the way is up and down
    int length;     // columns or rows
    int lines;
    bool crosses;

    bool there(int along, int across) const { return vertical ? grid.there(across, along) : grid.there(along, across); }

    // The exe looks for ever when the cursor stands on an item it can't be on and the line has no other; here the search
    // ends when everything was seen, and the cursor stays.
    int64_t mostTries() const { return (static_cast<int64_t>(length) + 1) * (static_cast<int64_t>(lines) + 1); }

    // Down in number: from `first` on, round to it. `along` and `across` come in as where the cursor is and go out as what
    // was found; false: nothing.
    bool backward(int first, int& along, int& across) const {
        const int line = across;
        along = first;
        int64_t tries = mostTries();
        while (!there(along, across)) {
            if (--tries < 0) return false;
            bool end = false;
            if (crosses && --across < 0) {
                across = 0;
                end = !there(along, 0);
                if (end) across = line;
            }
            if (!end && across != line) continue;
            if (--along == first) return true;
            if (along < 0) along = length - 1;
        }
        return true;
    }
    // Up in number.
    bool forward(bool wraps, int& along, int& across) const {
        const int line = across;
        const int from = along;
        const auto nextLine = [&] {
            if (crosses && --across < 0) across = lines - 1;
        };
        if (length <= from + 1) {
            along = wraps ? 0 : from;
            for (int64_t tries = mostTries(); tries > 0; --tries) {
                if (there(along, across)) return true;
                nextLine();
                if (across == line && length <= ++along) along = 0;
            }
            return false;
        }
        along = from + 1;
        for (;;) {
            if (there(along, across)) return true;
            nextLine();
            if (across != line) continue;
            if (length <= ++along) {
                if (!wraps) return false;
                along = 0;
            }
            if (along == from) return true;
        }
    }
};

}  // namespace

// Kanon.exe 0x14022f1e0 (left), 0x140230030 (up), 0x14022f8e0 (right), 0x1402305e0 (down); in this order LUNARiA.exe
// 0x14022ac10, 0x14022b7d0, 0x14022b1d0, 0x14022bc40, AIR.exe 0x1402318b0, 0x140232730, 0x140231fd0, 0x140232d50, CARTAGRA.exe
// 0x140293bd0, 0x140294990, 0x140294290, 0x140294fb0.
bool ItemSelect::step(Page& on, int& item, const StepGrid& how, Direction direction) {
    const bool vertical = direction == kUp || direction == kDown;
    const bool forth = direction == kRight || direction == kDown;
    const Grid grid{on, how.arrangement, how.columns, how.rows};
    const int length = vertical ? how.rows : how.columns;
    AskedFader<float>& scroll = vertical ? on.scrollY : on.scrollX;
    const float reach = vertical ? on.barY.reach : on.barX.reach;
    const int size = vertical ? on.height : on.width;
    const int base = vertical ? on.layout.y : on.layout.x;
    const int offset = vertical ? y : x;
    AskedFader<int>& slid = vertical ? slideY : slideX;

    // From nowhere: into the line where the cursor was, on the side the key comes from.
    const bool fromNone = item < 0 && !rules_.forgetsItem;
    if (fromNone && how.arrangement != kFree) {
        const int was = ~item;
        int column = grid.columnOf(was), row = grid.rowOf(was);
        if (column > -1 && row > -1) {
            int& along = vertical ? row : column;
            const int start = forth ? 0 : length - 1;
            along = start;
            bool found = false;
            do {
                found = grid.there(column, row);
                if (!found) along += forth ? 1 : -1;
            } while (!found && (forth ? along < length : along > -1));
            if (!found) along = start;
            // Kanon.exe 0x140225c40: by the page's own grid, which is the one asked for wherever the exe calls this.
            item = Grid{on, on.layout.arrangement, on.layout.columns, on.layout.rows}.index(column, row);
        }
    }

    // The cursor can't be seen (the page was scrolled by hand): to the item that can, on the side the key comes from.
    if (reach != 0.0f || fromNone) {
        if (!on.cursorSeen(false)) {
            const float origin = static_cast<float>(base + slid.now(services_) + offset);
            int best = -1;
            int bestAt = forth ? size : 0;
            for (const Item& one : on.items) {
                const float from = vertical ? one.y : one.x, extent = vertical ? one.height : one.width;
                const int at = static_cast<int>(from - origin);
                if (!(-extent * 3.0f * 0.25f <= static_cast<float>(at))) continue;
                if (size < static_cast<int>((extent * 0.25f + from) - origin)) continue;
                if (forth ? at < bestAt : bestAt < at) {
                    best = one.index;
                    bestAt = at;
                }
            }
            if (best > -1) {
                item = best;
                on.scrollToCursor(5);
                return true;
            }
        }
        stopRunning();
        if (fromNone) return true;
    }

    int column = grid.columnOf(item), row = grid.rowOf(item);
    if (on.cursor.item == -1) {
        column = direction == kRight ? how.columns - 1 : 0;
        row = direction == kDown ? how.rows - 1 : 0;
    }
    if (column < 0 || row < 0) return false;
    const int fromColumn = column, fromRow = row;
    int& along = vertical ? row : column;
    int& across = vertical ? column : row;
    // Lines that begin at the right run the other way.
    const bool countsUp = !vertical && how.arrangement == kRowsFromRight ? !forth : forth;
    const bool crosses = (vertical ? grid.isRows() : how.arrangement == kColumns) && how.skipsGaps == 0;
    const Line line{grid, vertical, length, vertical ? how.columns : how.rows, crosses};
    const bool atEnd = countsUp ? length <= along + 1 : along - 1 < 0;
    if (atEnd && how.wrap == 0 && !vertical && cursorTurnsPages) {
        if (countsUp) turnToNext();
        else turnToPrevious();
        return true;
    }
    const bool found = countsUp ? line.forward(how.wrap != 0, along, across)
                                : line.backward(!atEnd ? along - 1 : how.wrap != 0 ? length - 1 : along, along, across);
    if (!found) return false;
    if (column == fromColumn && row == fromRow) return false;
    item = grid.index(column, row);
    if (reach == 0.0f) return true;

    // Scrolls along if the item isn't seen in full; a new press goes slower than a key that is held.
    const Item& to = on.items[static_cast<size_t>(item)];
    const Keys& keys = services_.input->keys;
    const auto frames = [&] {
        static constexpr Key kKeys[4] = {Key::Left, Key::Up, Key::Right, Key::Down};
        static constexpr Key kSticks[4] = {Key::StickLeft, Key::StickUp, Key::StickRight, Key::StickDown};
        const uint64_t mask = bit(kKeys[direction]) | (services_.input->options().stickIsDirection ? bit(kSticks[direction]) : 0);
        return keys.isPressed(mask) ? 8 : 5;
    };
    const float scrolled = scroll.now(services_);
    const float place = ((scrolled + (vertical ? to.y : to.x)) + static_cast<float>(slid.now(services_))) - static_cast<float>(base);
    const int at = static_cast<int>(place - static_cast<float>(offset));
    if (forth) {
        const int end = static_cast<int>(static_cast<float>(at) + (vertical ? to.height : to.width));
        if (static_cast<float>(size) + scrolled < static_cast<float>(end)) {
            scroll.glide(static_cast<float>(end - size), frames(), 0);
            return true;
        }
    } else if (static_cast<float>(at) < scrolled) {
        scroll.glide(static_cast<float>(at), frames(), 0);
        return true;
    }
    // CARTAGRA.exe 0x140293bd0, 0x140294290: to the left and right as well.
    if ((vertical || rules_.centresSideways) && !on.cursorSeen(false)) on.centreCursor();
    return true;
}

}  // namespace nyan::luca

#include "nyan/luca/options_page.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/fiber.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::luca {

namespace {

// What the system sounds stand for on a page.
constexpr int kMoveSound = 3, kValueSound = 6;
constexpr int kVoiceChosen = 0x14, kVoiceVolume = 0x15;
constexpr int kBarArea = 0xcd;

constexpr uint64_t kDecideKeys = bit(Key::Decide) | bit(Key::Space);

float number(int value) { return static_cast<float>(value); }

bool inside(Point p, int x, int y, int width, int height) {  // Kanon.exe 0x140052690
    return number(x) <= p.x && p.x < number(x) + number(width) && number(y) <= p.y && p.y < number(y) + number(height);
}

}  // namespace

// ---- where the rows stand

// Kanon.exe 0x14003eaf0, CARTAGRA.exe and the others the same.
void OptionsLayout::place(int screenWidth, int screenHeight) {
    viewWidth = choicesWidth + columnGap + nameWidth;
    viewLeft = (((screenWidth - choicesWidth) - columnGap) - nameWidth) / 2;
    viewHeight = givenHeight;
    if (top == 0) {
        if (givenHeight == 0) {
            const int room = screenHeight - bottomGap;
            viewHeight = ((room - room % (rowHeight + rowGap)) - (rowHeight + rowGap)) - rowGap;
        }
        viewTop = ((screenHeight - viewHeight) - marginY) - bottomGap;
    } else {
        viewTop = top;
        if (givenHeight == 0) viewHeight = (((topExtra - marginY) - bottomGap) - top) + screenHeight;
    }
    outerHeight = viewHeight + marginY * 2;
    outerWidth = viewWidth + marginX * 2;
    top = viewTop;
}

// Each of these was looked for in all four readable exes: the step in Kanon.exe 0x14003f4f0, AIR.exe 0x14003f990, LUNARiA.exe
// 0x140040890 and CARTAGRA.exe 0x1400494e0, the drawing in 0x140046800, 0x140046c70, 0x140047230 and 0x1400509a0, the row of a
// slider in 0x140051020, 0x140050f10, 0x1400512e0 and 0x14005b480.
OptionsPageRules optionsPageRulesFor(LucaGame game) {
    OptionsPageRules rules;
    switch (game) {
        case LucaGame::Harmonia:
            // HarmoniaFHD.exe: the step 0x14003e810, the drawing 0x1400454b0, the slider 0x14004fce0, compared with Kanon.exe's
            rules.knobTakesTap = false;
            rules.showsLastRow = false;
            rules.opensWithoutRows = true;
            rules.drawnChoiceBox = true;  // 0x14004b0e0
            rules.fixedBarEnds = true;
            break;
        case LucaGame::Kanon:
            rules.knobTakesTap = false;
            break;
        case LucaGame::SnowGlobe:
            // planetarian_SnowGlobe.exe: the step 0x1400414b0, the drawing 0x140048f20, the slider 0x140053200, compared with AIR.exe's
            rules.stillMouseIsQuiet = true;
            rules.opensWithoutRows = true;
            rules.drawnChoiceBox = true;
            break;
        case LucaGame::Air:
            rules.stillMouseIsQuiet = true;
            break;
        case LucaGame::SummerPocketsRB:
            // guess: the knob as in the three exes that aren't Kanon.exe; not checked in SummerPocketsRB.exe
            rules.opensWithoutRows = true;  // Data: slot 3 (0x140081a90) is as long as CARTAGRA.exe's, 695 bytes; Kanon.exe's has 996
            rules.drawnChoiceBox = true;   // guess: its sheet's plate is one flat colour with round corners
            break;
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x140075810, 0x14007cdf0, 0x14007c6f0, compared with CARTAGRA.exe's
        case LucaGame::Cartagra:
            rules.opensWithoutRows = true;
            rules.rollsByTime = true;
            rules.pressHolds = true;
            rules.lineBelowSlider = true;
            rules.drawnChoiceBox = true;
            rules.iconNarrowsName = true;
            rules.backsFirst = true;
            rules.middleTickNeedsMinus = true;
            rules.touchIsRemembered = false;
            rules.stillMouseIsQuiet = true;
            rules.pageHasActions = true;
            rules.hintIsRemembered = true;
            rules.languageByIndex = true;
            break;
        case LucaGame::Lunaria:
        case LucaGame::Loopers:  // not checked in LOOPERS.exe: its code can't be read; the oldest exe that can is LUNARiA's
            rules.showsLastRow = false;
            rules.opensWithoutRows = true;
            rules.drawnChoiceBox = true;
            rules.touchIsRemembered = false;
            rules.remembersRow = false;
            rules.mouseLeavesNone = true;
            rules.fixedBarEnds = true;
            rules.lightNeedsFront = false;
            rules.lightHalf = 30.0;
            rules.lightBehind = -15.0;
            break;
        default:
            break;
    }
    return rules;
}

// ---- the page

// Kanon.exe 0x14003ec10.
OptionsPage::OptionsPage(Services& services, Host& host, const OptionsLayout& placed)
    : hints(services), layout(placed), nameWidth(placed.nameWidth), choicesWidth(placed.choicesWidth), columnGap(placed.columnGap), boxHeight(placed.look.boxHeight),
      boxRadius(placed.look.boxRadius),
      rowHeight(placed.rowHeight), rowGap(placed.rowGap), nextY(placed.viewTop), arrowLeft(services), arrowRight(services),
      icons(services), services_(services), host_(host) {
    rules = optionsPageRulesFor(services.game);
    hints.setUp(GuideButtons::kLeft, false);
    selectedSince = hoverSince_ = lastValueSound_ = services.motion.time;
    for (const uint32_t colour : placed.look.edge[0])
        if (colour >> 24 != 0) iconNameX = -placed.rowGap;
    if (services_.tasks != nullptr) services_.tasks->link(*this);
}

// Kanon.exe 0x14004e7c0: the next row of the list (a std::deque), made new by 0x14003e7d0. The other exes have it inside
// their row makers.
OptionsPage::Row& OptionsPage::addRow() {
    rows_.push_back(std::make_unique<Row>());
    rows_.back()->index = static_cast<int>(rows_.size()) - 1;
    return *rows_.back();
}

void OptionsPage::unlink() {
    rows_.clear();
    nextY = layout.viewTop;
    hints.unlink();
}

// Kanon.exe 0x140046410, CARTAGRA.exe 0x1400502f0, LUNARiA.exe 0x140046f70, AIR.exe 0x1400469b0.
void OptionsPage::prepareDraw() {
    if (!opened_ && (!rows_.empty() || rules.opensWithoutRows)) {
        if (rules.showsLastRow)
            showLastRow();
        else
            selected = touchedRow = lastSelected;
        hoverGlow_ = 0;
        barState_ = 0;
        sliding_ = false;
        heldRow_ = startRow_ = -1;
        drag_ = Drag::None;
        slideLimit_ = -1.0f;
        speed_ = 0.0f;
        // The bar's box is looked at when a finger comes, not now.
        TouchAreas::Area bar;
        bar.id = kBarArea;
        bar.box = [this] { return track; };
        barArea_.add(bar);
        barAreaDragged_.add(bar);
        opened_ = true;
    }
    rowAreas_.unlink();
    rowAreasExact_.unlink();
    for (const auto& row : rows_) {
        if (row->hidden()) continue;
        const float width = number(nameWidth + columnGap), left = number(layout.viewLeft + moreLeft);
        rowAreas_.add(row->index, {left, number(row->y - rowGap), width, number(row->height + rowGap)});
        rowAreasExact_.add(row->index, {left, number(row->y), width, number(row->height)});
    }
}

// Kanon.exe 0x1400519e0, CARTAGRA.exe 0x14005bc20, LUNARiA.exe 0x140051ac0, AIR.exe 0x140051720.
void OptionsPage::addHint(int hint) {
    switch (hint) {
        case kDefaults:
            hints.add(hint, bit(Key::W), host_.hintTexts(hint), 4, -1);
            break;
        case kDecide:
            hints.add(hint, bit(Key::Decide), host_.hintTexts(hint));
            break;
        case kHelp:
            hints.add(hint, bit(Key::F1), host_.hintTexts(hint), 4, -1);
            if (!host_.hasManual()) hints.setState(hint, GuideButtons::kGrey);
            break;
        default:
            break;
    }
}

// Kanon.exe 0x14004b430, CARTAGRA.exe 0x140055a60.
void OptionsPage::showLastRow() {
    selected = touchedRow = lastSelected;
    if (rows_.empty() || selected < 0) return;
    const Row& r = at(selected);
    if (number(r.y) - scrolled() < number(layout.viewTop + insetTop)) {
        const int up = (r.y - insetTop) - layout.viewTop;
        if (number(up) - scrolled() < 0.0f) glideTo(selected == 0 ? 0.0f : number(up), 0);
    }
    const float bottom = number(r.height) + (number(((r.y - insetTop) - layout.scrollExtra) - layout.viewTop) - scrolled()) + number(rowGap);
    if (number((layout.viewHeight - insetTop) - insetBottom) < bottom)
        glideTo(scrolled() + (((bottom - number(layout.viewHeight)) + number(insetTop)) + number(insetBottom)), 0);
}

// ---- small things

void OptionsPage::light(int units) { selectedSince = services_.motion.time - static_cast<double>(units); }

void OptionsPage::sound(int id) {
    if (services_.sound != nullptr) services_.sound->system().play({.id = id});
}

// The sound of whatever opens (SoundRules::openSound).
void OptionsPage::openingSound() {
    if (services_.sound != nullptr) sound(services_.sound->rules().openSound);
}

// Kanon.exe 0x14003e9b0.
void OptionsPage::valueSound() {
    if (services_.motion.time - lastValueSound_ < 4.0) return;
    sound(kValueSound);
    lastValueSound_ = services_.motion.time;
}

// Where a page opens again.
void OptionsPage::noteSelected() {
    if (rules.remembersRow) lastSelected = selected;
}

void OptionsPage::remember() {
    for (const auto& row : rows_) row->before = *row->value;
}

float OptionsPage::scrolled() {
    scroll.step(services_.motion, services_.motionRules);
    return scroll.value();
}

bool OptionsPage::scrolling() {
    scroll.step(services_.motion, services_.motionRules);
    return scroll.busy();
}

void OptionsPage::clampScroll(int most) {
    if (scrolled() < 0.0f) scroll.put(0.0f);
    if (number(most) < scrolled()) scroll.put(number(most));
}

Point OptionsPage::placeOfTask() const {
    const FiberTask* task = services_.tasks != nullptr ? services_.tasks->current() : nullptr;
    if (task == nullptr) return {};
    return {task->x() + (task->drawnX != nullptr ? task->drawnX->value() : 0.0f),
            task->y() + (task->drawnY != nullptr ? task->drawnY->value() : 0.0f)};
}

int OptionsPage::underFinger(const TouchAreas& areas) {
    return areas.underQuickPlace(services_.input->pointers, {0.0f, scrolled()}, placeOfTask());
}

int OptionsPage::underMouse(const TouchAreas& areas) {
    return areas.underMouse(*services_.input, {0.0f, scrolled()}, placeOfTask());
}

// The place of a character's volume among them, -1 = it isn't one. The exe compares the address with 0x140514e38 on.
int OptionsPage::voiceIndex(const int* value) const {
    const std::vector<int>& volumes = services_.options->characterVolume;
    for (size_t i = 0; i < volumes.size(); ++i)
        if (&volumes[i] == value) return static_cast<int>(i);
    return -1;
}

bool OptionsPage::isMenuVoice(const int* value) const { return value == &services_.options->systemVoice; }

// A choice without a text in any language (0x14017d190) or switched off can't be chosen.
bool OptionsPage::canChoose(const Row& r, int choice) const {
    if (r.grey || choice < 0 || static_cast<size_t>(choice) >= r.choices.size()) return false;
    const Texts& texts = r.choices[static_cast<size_t>(choice)];
    const bool some = std::any_of(texts.begin(), texts.end(), [](const std::u16string& t) { return !t.empty(); });
    return some && r.usable[static_cast<size_t>(choice)];
}

// ---- one frame

struct OptionsPage::Gesture {
    int row = -1;    // whose places the finger is on
    int place = -1;  // which one
};

// The rows need more room than there is.
bool OptionsPage::scrollable() const {
    return (layout.outerHeight - insetBottom) + layout.viewTop < contentBottom;
}

int OptionsPage::mostScroll() {
    const Row& last = *rows_.back();
    return ((((insetBottom + rowGap) - layout.viewHeight) - layout.scrollExtra) - layout.viewTop) + last.y + last.height;
}

void OptionsPage::step() {
    if (rows_.empty()) return;
    Input& input = *services_.input;
    Pointers& finger = input.pointers;
    Options& options = *services_.options;

    if (input.device != Device::Mouse && (static_cast<int>(rows_.size()) <= selected || (rules.mouseLeavesNone && selected < 0))) {
        selected = 0;
        scroll.put(0.0f);
    }
    contentBottom = insetTop;
    for (const auto& row : rows_) {
        if (row->onFrame) row->onFrame(*row);
        if (!row->hidden()) contentBottom = rowHeight + row->y;
    }
    if (!scrollable()) scroll.put(0.0f);

    updateHints();
    hints.update(!busy);
    if (hints.reacting()) return;
    if (waits) {
        light(30);
        return;
    }
    leaveHiddenRow();

    const int font = options.font, secondFont = options.secondFont, rumble = options.rumble, output = options.soundOutput,
              languageBefore = options.language;
    onBar_ = pressedRow_ = -1;
    if (!finger.down() && !finger.tapped()) pressedValue_ = -1;
    Gesture g;
    const int most = mostScroll();

    if (followScrollBar(most)) return;
    // A drag moves the rows, else the finger may be on something. A finger that stops rows that roll does nothing else.
    bool look = true;
    if (scrollable() && !sliding_) {
        look = followDrag(most) != 0;
    } else {
        drag_ = Drag::None;
        look = false;
    }
    if (!look && speed_ != 0.0f && finger.pressed())
        speed_ = 0.0f;
    else
        findTouched(g);

    if (input.device == Device::Mouse) followMouse();
    selectTouched();
    changeTouched(g);
    scrollWithStickAndWheel(most);

    const Keys& keys = input.keys;
    const bool up = keys.upRepeated(), down = keys.downRepeated();
    if (keys.leftRepeated() && !up && !down) {
        changeWithKeys(true);
    } else if (keys.rightRepeated() && !up && !down) {
        changeWithKeys(false);
    } else if (up) {
        if (selectAbove()) return;
    } else if (down) {
        if (selectBelow()) return;
    } else if (decides()) {
        decide();
    } else {
        otherHints();
    }

    help();
    extras();
    if (rules.pageHasActions) pageActions();
    if (rumble != options.rumble) host_.tryRumble();
    // The exes compare with what the output is now, too (+0xcb58); it is always the same one.
    if (output != options.soundOutput) host_.soundOutputChanged();
    if (font != options.font || secondFont != options.secondFont)
        host_.changeFonts(font != options.font, secondFont != options.secondFont);
    asked = false;
    if (rules.languageByIndex) options.language = host_.languageAt(options.languageIndex);
    if (languageBefore != options.language) host_.languageChanged();
}

// The hint that says "try this voice" can be used only on a row that has one and is in view.
void OptionsPage::updateHints() {
    if (!hints.has(kDecide)) return;
    GuideButtons::State state = GuideButtons::kGrey;
    if (selected >= 0) {
        const Row& r = at(selected);
        const float from = scrolling() ? scroll.to : scrolled();
        const float middle = number(r.y + r.height / 2) - from;
        if (number(layout.viewTop) <= middle && middle < number(layout.outerHeight + layout.viewTop) &&
            (voiceIndex(r.value) >= 0 || isMenuVoice(r.value)) && r.usable[0])
            state = GuideButtons::kUsable;
    }
    hints.setState(kDecide, state);
}

// The selected row has gone: the one that stands in its place now, or the first.
void OptionsPage::leaveHiddenRow() {
    if (selected < 0 || !hidden(selected)) return;
    for (int i = 0; valid(i); ++i) {
        if (!hidden(i) && at(selected).y == at(i).y) {
            selected = i;
            return;
        }
    }
    selected = 0;
}

// The scroll bar: a press beside the knob brings it there, the knob follows the finger. True while it is used.
bool OptionsPage::followScrollBar(int most) {
    const Pointers& finger = services_.input->pointers;
    if (!finger.down()) barState_ = 0;
    if (drag_ == Drag::None && !sliding_) {
        const int area = (barState_ == 0 ? barArea_ : barAreaDragged_).under(finger, placeOfTask());
        if (finger.down() && (area == kBarArea || barState_ == 2)) {
            speed_ = 0.0f;
            const int width = services_.width;
            const int end = rules.fixedBarEnds ? 32 : width * 24 / 1280, ends = rules.fixedBarEnds ? 64 : width * 48 / 1280;
            const float length = track.height - number(ends);
            const Point p = finger[0].position;
            const float along = rules.fixedBarEnds ? (p.y - track.y) - number(end) : p.y - (number(end) + track.y);
            TouchAreas knobArea;
            knobArea.add(0, knob);
            const FiberTask* task = services_.tasks != nullptr ? services_.tasks->current() : nullptr;
            const Point place = task != nullptr ? Point{task->x(), task->y()} : Point{};
            if (knobArea.at(p, place) < 0 && barState_ != 2) {
                const float whole = number(static_cast<int>(length));
                scroll.put(std::min(whole, std::max(along, 0.0f)) * number(most) / whole);
                barState_ = 1;
            } else {
                if (barState_ < 2) {
                    knobFrom_ = scrolled();
                    fingerFrom_ = rules.fixedBarEnds ? along : p.y;
                }
                const float way = (rules.fixedBarEnds ? track.height : length) - knob.height;
                scroll.put(((rules.fixedBarEnds ? along : p.y) - fingerFrom_) * number(most) / way + knobFrom_);
                clampScroll(most);
                barState_ = 2;
            }
        }
    }
    return barState_ != 0;
}

// Moves the rows with the finger, and on after it has gone. What is left of the drag: 0 = none.
int OptionsPage::followDrag(int most) {
    Pointers& finger = services_.input->pointers;
    if (!finger.down()) {
        if (speed_ != 0.0f) {
            finger.useFlick();
            if (rules.rollsByTime) {
                const int most60 = services_.height * 60 / 720;
                const float way = std::max(std::min(speed_, number(most60)), number(-most60));
                scroll.put(static_cast<float>(way * services_.motion.step + scrolled()));
            } else {
                scroll.put(scrolled() + speed_);
            }
            if (scrolled() < 0.0f) {
                scroll.put(0.0f);
                speed_ = 0.0f;
            }
            if (number(most) < scrolled()) {
                scroll.put(number(most));
                speed_ = 0.0f;
            }
            const double less = rules.rollsByTime ? services_.motion.step * 1280.0 / services_.width : 1.0;
            if (speed_ > 0.0f) speed_ = std::max(static_cast<float>(speed_ - less), 0.0f);
            else if (speed_ < 0.0f) speed_ = std::min(static_cast<float>(speed_ + less), 0.0f);
        }
        drag_ = Drag::None;
        return 0;
    }
    const OptionsLayout& l = layout;
    if (!inside(finger[0].start, l.viewLeft, l.viewTop, l.outerWidth, l.outerHeight)) return static_cast<int>(drag_);
    if (drag_ == Drag::None && !inside(finger[0].position, l.viewLeft, l.viewTop, l.outerWidth, l.outerHeight - insetBottom)) return 0;
    if ((finger.earlyFlickY() != 0.0f || finger.steady()) && std::abs(finger.speedX()) < std::abs(finger.speedY())) {
        if (drag_ == Drag::None) {
            finger.holdHere();
            dragFrom_ = scrolled();
        }
        scroll.put(dragFrom_ - finger.dragY());
        if (scrolled() < 0.0f) {
            scroll.put(0.0f);
            drag_ = Drag::Stopped;
        } else if (number(most) < scrolled()) {
            scroll.put(number(most));
            drag_ = Drag::Stopped;
        } else {
            drag_ = Drag::Moving;
        }
    }
    if (drag_ != Drag::None) speed_ = -finger.speedY();
    return static_cast<int>(drag_);
}

// The row and the place of its value under the finger.
void OptionsPage::findTouched(Gesture& g) {
    const Pointers& finger = services_.input->pointers;
    const OptionsLayout& l = layout;
    const float top = number(insetTop + l.marginY + l.viewTop);
    const float bottom = number(((l.viewTop - insetBottom) - l.marginY) + l.outerHeight);
    const float y = finger[0].position.y;
    const auto flies = [&] { return finger.earlyFlickX() != 0.0f || finger.earlyFlickY() != 0.0f; };
    int hit = -1;
    if ((!finger.down() && !finger.tapped()) ||
        (!sliding_ && (flies() || finger.flickX() != 0.0f || finger.flickY() != 0.0f || y < top || bottom <= y))) {
        if (!flies() && !sliding_) startRow_ = -1;
        heldRow_ = -1;
        afterTouch(g, hit);
        return;
    }

    onBar_ = underFinger(barArea_);
    const int row = underFinger(rowAreas_);
    if (row >= 0) {
        const float below = number((l.marginY * -2 - insetBottom) + l.viewTop + l.outerHeight);
        const float at0 = number(at(row).y) - scrolled();
        // (Below that line rowAreasExact_ would be asked, too; the condition before it has shut that out already.)
        if (top <= number(rowHeight) + at0 && at0 < below) pressedRow_ = row;
    }

    // Is it on a value's places? 1 = yes, 0 = no, and a slider does not count while the rows are dragged: -1.
    const auto onPlaces = [&](int index) {
        Row& r = at(index);
        const int place = underFinger(r.areas[static_cast<size_t>(language())]);
        if (!(slideLimit_ < 0.0f) || place < 0) return 0;
        if (drag_ != Drag::None && r.kind == Kind::Slider) return -1;
        g.row = index;
        if (finger.pressed()) selected = index;
        touchedRow = index;
        g.place = hit = place;
        return 1;
    };
    const auto lit = [&] {
        if (finger.tapped() || finger.firstPress() || finger.steady()) light(-15);
        afterTouch(g, hit);
    };
    if (sliding_ && touchedRow >= 0 && !hidden(touchedRow)) {
        // A value that follows the finger stays the one, as long as its row can be seen.
        const float at0 = number(at(touchedRow).y) - scrolled();
        if (top <= number(rowHeight) + at0 && at0 < bottom) {
            const int answer = onPlaces(touchedRow);
            if (answer > 0) noteSelected();
            if (answer != 0) return lit();
        }
    }
    for (int i = 0; valid(i); ++i)
        if (!hidden(i) && onPlaces(i) != 0) return lit();
    if (valid(pressedRow_) && !hidden(pressedRow_)) {
        if (!flies()) {
            g.row = pressedRow_;
            if (startRow_ != g.row) sliding_ = false;
            startRow_ = g.row;
        }
        light(-15);
    }
    afterTouch(g, hit);
}

void OptionsPage::afterTouch(const Gesture& g, int hit) {
    const Pointers& finger = services_.input->pointers;
    if (drag_ != Drag::None) return;
    if (finger.pressed()) {
        if (hit >= 0) startRow_ = g.row;
        remember();
    }
    if (!finger.steadySideways())
        heldRow_ = -1;
    else if ((sliding_ || std::abs(finger.speedY()) < std::abs(finger.speedX())) && g.row >= 0)
        heldRow_ = g.row;
    if (!finger.down() && finger.earlyFlickX() == 0.0f) {
        sliding_ = false;
        remember();
    }
}

// The row under the mouse is the selected one. As long as it is on none, the keys go on from the selected one.
void OptionsPage::followMouse() {
    const Mouse& mouse = services_.input->mouse;
    const OptionsLayout& l = layout;
    const auto overRows = [&](float x, float y) {
        return number(l.viewLeft) <= x && x < number((extraWidth - insetRight) + choicesWidth + nameWidth + columnGap) &&
               number(l.viewTop) <= y && y < number((l.viewTop - insetBottom) + l.outerHeight);
    };
    const auto select = [&](int index) {
        if (selected == index) return;
        selected = index;
        // Both exes also look for a row under the mouse in the frame before, but at the place where the mouse is now: there
        // always is one here.
        if (rules.stillMouseIsQuiet && (offMouseRow_ < 0 || offMouseRow_ == index) && (!mouse.moved || mouse.ignorePosition) &&
            overRows(mouse.previous.x, mouse.previous.y))
            return;
        sound(kMoveSound);
    };
    if (overRows(mouse.x, mouse.y)) {
        const int row = underMouse(rowAreas_);
        const bool found = valid(row) && !hidden(row);
        if (found) select(row);
        for (int i = 0; valid(i); ++i) {
            const TouchAreas& areas = at(i).areas[static_cast<size_t>(language())];
            const int place = underMouse(areas);
            const bool on = place >= 0 && place < areas.count() && !hidden(i);
            if (on) select(i);
            if (on || found) {
                light(-15);
                return;
            }
            offMouseRow_ = selected;
        }
    }
    if (rules.mouseLeavesNone)
        selected = -1;
    else if (selected >= 0)
        lastShown = selected;
}

// The row under the finger becomes the selected one, and all of it moves into view.
void OptionsPage::selectTouched() {
    const Pointers& finger = services_.input->pointers;
    const OptionsLayout& l = layout;
    const int below = (l.marginY * -2 - insetBottom) + l.viewTop + l.outerHeight;
    if (!valid(pressedRow_) || hidden(pressedRow_) ||
        (drag_ != Drag::None && number(((l.marginY * -2 - insetBottom) - rowHeight) + l.viewTop + l.outerHeight) < finger[0].position.y)) {
        if (0.0 <= services_.motion.time - hoverSince_) hoverGlow_ = -1;
        return;
    }
    touchedRow = pressedRow_;
    if ((!finger.down() && !finger.steady() && !finger.tapped()) || finger.flickX() != 0.0f) return;
    const float y = finger[0].position.y;
    if (std::abs(finger.speedY()) < std::abs(finger.speedX()) || y < number(l.viewTop - rowHeight) ||
        number((l.viewTop - insetBottom) + l.outerHeight) <= y)
        return;
    if (rules.pressHolds && finger.down() && !finger.steady()) services_.input->pointers.hold();
    const Row& r = at(pressedRow_);
    const int end = r.y + (r.height + rowGap);
    const auto bring = [this](int edge, int line) {
        const float now = scrolled();
        glideTo(now - (number(line) - (number(edge) - now)), 4);
    };
    if (number(r.y) - scrolled() < number(insetTop + l.viewTop))
        bring(r.y, insetTop + l.viewTop);
    else if (number(below) < number(end) - scrolled())
        bring(end, below);
    if (selected != pressedRow_ && services_.input->device != Device::Mouse) sound(kMoveSound);
    selected = pressedRow_;
}

void OptionsPage::changeTouched(Gesture& g) {
    if (drag_ != Drag::None || g.row < 0 || g.place < 0 || startRow_ != g.row) return;
    if (!sliding_) {
        const Pointers& finger = services_.input->pointers;
        if (underFinger(rowAreas_) >= 0) return;
        const Row& r = at(g.row);
        const float middle = number(r.y + r.height / 2) - scrolled();
        if (middle < number(layout.viewTop) || number((layout.viewTop - insetBottom) + layout.outerHeight) <= middle) return;
        if (finger.earlyFlickX() != 0.0f || finger.earlyFlickY() != 0.0f) return;
    }
    changeWithFinger(g);
}

// The finger is on a place of the row's value: takes it, or takes hold of the slider.
void OptionsPage::changeWithFinger(Gesture& g) {
    Pointers& finger = services_.input->pointers;
    const OptionsLayout& l = layout;
    Row& r = at(g.row);
    int under = underFinger(r.areas[static_cast<size_t>(language())]);
    if (!(slideLimit_ < 0.0f) || under < 0) under = -1;

    const auto bring = [this](int edge, int line) {
        const float now = scrolled();
        glideTo(now - (number(line) - (number(edge) - now)), 4);
    };
    const int end = r.y + (r.height + rowGap), below = (l.viewTop - insetBottom) + l.outerHeight;
    if (number(r.y) - scrolled() < number(insetTop + l.viewTop))
        bring(r.y, insetTop + l.viewTop);
    else if (number(below) < number(end) - scrolled())
        bring(end, below);

    const int now = r.reversed ? r.span - *r.value : *r.value;
    g.place = g.place * r.step + r.lowest;
    int underNow = under * r.step + r.lowest;
    if (r.reversed) underNow = r.span - underNow;
    const int value = r.reversed ? r.span - g.place : g.place;
    // A finger is about 60 pixels wide: so many places beside the knob still take hold of it.
    const int near = static_cast<int>(60.0f / number(choicesWidth / r.places) + 0.5f);

    const auto hold = [&] {
        sliding_ = true;
        finger.useFlick();
        finger.hold();
    };
    if (r.kind == Kind::Choices && finger.steady() && now == underNow) hold();
    const bool slides = r.kind == Kind::Slider || r.kind == Kind::Slider6 || r.kind == Kind::Steps1 || r.kind == Kind::Steps2 ||
                        r.kind == Kind::Steps4;
    if (slides && finger.pressed()) {
        if (std::abs(g.place - now) <= near) {
            hold();
            Pointer& first = finger[0];
            if (rules.knobTakesTap && (first.down || first.tap)) first.usedTap = true;
        } else if (rules.pressHolds) {
            finger.hold();
        }
    }
    if (!sliding_ && !(finger.steadySideways() && std::abs(finger.dragY()) < std::abs(finger.dragX())) && !finger.tapped() &&
        !finger.pressed() && !finger.firstPress())
        return;

    selected = g.row;
    if (rules.touchIsRemembered) noteSelected();
    if (r.kind == Kind::Choices && !canChoose(r, g.place)) return;
    if (r.fixed || r.grey) return;
    if ((!finger.tapped() && *r.value == value) || !isMenuVoice(r.value)) {
        if (*r.value == value || ((r.kind == Kind::Choices || under < 0) && ((!finger.tapped() && !finger.anyPress()) || under < 0))) {
            if (*r.value == value && finger.pressed()) pressedValue_ = selected;
        } else {
            valueSound();
            *r.value = value;
            sliding_ = true;
            if (under >= 0) {
                finger.hold();
                finger.useFlick();
            }
            host_.settingsChanged();
            changedRow = selected;
        }
    } else if (*r.value != value && r.kind != Kind::Choices) {
        valueSound();
        *r.value = value;
        host_.settingsChanged();
        changedRow = selected;
        sliding_ = true;
        if (heldRow_ >= 0) finger.useFlick();
        host_.playMenuVoice(kVoiceChosen, value);
    }
    light(-15);
}

void OptionsPage::scrollWithStickAndWheel(int most) {
    const Input& input = *services_.input;
    const Keys& keys = input.keys;
    // Kanon.exe 0x14003e0b0: not while another task has taken the stick for itself.
    const float stick = keys.stickYUsed ? 0.0f : keys.stickY;
    if (!input.options().stickIsDirection && stick != 0.0f && scrollable() && !scrolling()) {
        scroll.put(number(services_.height) * (stick * 30.0f) / 544.0f + scrolled());
        clampScroll(most);
    }
    const int wheel = input.mouse.wheel;
    if (wheel == 0 || !scrollable() || scrolling()) return;
    // From one row's edge to the next.
    const int rowsAbove = static_cast<int>(scrolled() / number(rowHeight));
    const float edge = number(rowsAbove * rowHeight);
    const bool onEdge = std::fmod(scrolled(), number(rowHeight)) == 0.0f;
    if (wheel < 0) {
        if (scrolled() > 0.0f) glideTo(std::max(edge + number((onEdge ? wheel : wheel + 1) * rowHeight), 0.0f), 4);
    } else if (scrolled() < number(most)) {
        glideTo(std::min(edge + number((onEdge ? wheel : wheel - 1) * rowHeight), number(most)), 4);
    }
}

// ---- the keys

// The first row that can be seen, by its middle.
void OptionsPage::selectFirstShown() {
    for (const auto& row : rows_) {
        if (number(((row->height / 2 + row->y) - insetTop) - layout.viewTop) - scrolled() < 0.0f) continue;
        selected = row->index;
        return;
    }
}

// Nothing is selected yet: the row the mouse was on, or one that can be seen. True if that is where it was.
bool OptionsPage::selectAnything() {
    selected = lastShown;
    if (selected < 0) selected = 0;
    const Row& r = at(selected);
    const float top = number((r.y - insetTop) - layout.viewTop) - scrolled();
    if (0.0f < number(layout.scrollExtra) + number(r.height) + top && top < number((layout.viewHeight - insetBottom) - insetTop)) return true;
    selectFirstShown();
    return false;
}

// True: the frame ends here.
bool OptionsPage::selectBelow() {
    const OptionsLayout& l = layout;
    const int from = selected;
    speed_ = 0.0f;
    touchedRow = -1;
    if (from < 0) {
        if (!selectAnything()) light(-15);
        sound(kMoveSound);
        noteSelected();
        return true;
    }
    if ((l.viewHeight - insetBottom) + l.viewTop < contentBottom) {
        const float room = number((l.viewHeight - insetBottom) - insetTop);
        const float top = number((at(from).y - insetTop) - l.viewTop) - scrolled();
        if (number(l.scrollExtra) + number(at(from).height) + top <= 0.0f || room <= top) {
            selectFirstShown();
            selectionMoved(-1);
            return false;
        }
        do {
            ++selected;
            if (!valid(selected)) {
                selected = from;
                break;
            }
        } while (hidden(selected));
        if (selected != from) {
            const Row& r = at(selected);
            float bottom = number(r.height) + (number(((r.y - insetTop) - l.scrollExtra) - l.viewTop) - scrolled());
            if (room < bottom) {
                bottom = ((bottom - number(l.viewHeight)) + number(insetTop)) + number(insetBottom);
                glideTo(scrolled() + bottom, services_.input->keys.downPressed() ? 8 : 5);
            }
        }
    } else {
        int next = from;
        do {
            next = valid(next + 1) ? next + 1 : 0;
            selected = next;
        } while (hidden(next) && next != from);
    }
    selectionMoved(from);
    return false;
}

bool OptionsPage::selectAbove() {
    const OptionsLayout& l = layout;
    const int from = selected, count = static_cast<int>(rows_.size());
    speed_ = 0.0f;
    touchedRow = -1;
    const float room = number(((l.marginY * -2 - insetBottom) - insetTop) + l.outerHeight);
    const auto topOf = [&](int index) {
        return (number((at(index).y - insetTop) - l.viewTop) - scrolled()) - number(l.marginY - l.scrollExtra);
    };
    // The last row whose middle can be seen; -1 = there is none.
    const auto lastShownRow = [&] {
        for (int i = count - 1; i >= 0; --i) {
            const Row& r = at(i);
            if (number((r.y - l.viewTop) + (r.height / 2 - insetTop)) - scrolled() < number((l.outerHeight - insetTop) - insetBottom)) return i;
        }
        return -1;
    };
    if (from < 0) {
        selected = lastShown;
        if (selected < 0) selected = count - 1;
        const float top = topOf(selected);
        if (!(0.0f < number(at(selected).height) + top && top < room)) {
            if (const int row = lastShownRow(); row >= 0) selected = row;
            light(-15);
        }
        sound(kMoveSound);
        noteSelected();
        return true;
    }
    if (scrollable()) {
        const float top = topOf(from);
        if (number(at(from).height) + top <= 0.0f || room <= top) {
            if (const int row = lastShownRow(); row >= 0) selected = row;
            selectionMoved(-1);
            return false;
        }
        do {
            --selected;
            if (selected < 0) {
                selected = from;
                break;
            }
        } while (hidden(selected));
        if (selected != from) {
            const int up = (at(selected).y - insetTop) - l.viewTop;
            if (number(up) - scrolled() < 0.0f) glideTo(selected == 0 ? 0.0f : number(up), services_.input->keys.upPressed() ? 8 : 5);
        }
    } else {
        int next = from;
        do {
            next = next > 0 ? next - 1 : count - 1;
            selected = next;
        } while (hidden(next) && next != from);
    }
    selectionMoved(from);
    return false;
}

// `from`: the row that was selected, -1 = it moves in any case.
void OptionsPage::selectionMoved(int from) {
    if (selected != from) {
        light(-15);
        sound(kMoveSound);
    }
    services_.input->hideCursor();
    noteSelected();
}

void OptionsPage::changeWithKeys(bool left) {
    const OptionsLayout& l = layout;
    speed_ = 0.0f;
    if (selected < 0 && !selectAnything()) light(-15);
    if (selected >= 0 && !at(selected).fixed && !at(selected).grey) {
        Row& r = at(selected);
        const float top = number(insetTop + l.viewTop), bottom = number((l.viewTop - insetBottom) + l.viewHeight);
        bool moves = false;
        if (top < number(r.y + r.height) - scrolled() && number(r.y) - scrolled() < top) {
            const int up = (r.y - insetTop) - l.viewTop;
            if (number(up) - scrolled() < 0.0f) {
                const bool first = selected == 0;
                glideTo(first ? 0.0f : number(up), first && services_.input->keys.upPressed() ? 8 : 4);
                moves = true;
            }
        }
        if (bottom < number(r.y + r.height) - scrolled() && number(r.y) - scrolled() < bottom) {
            float end = number(((r.y - insetTop) - l.scrollExtra) - l.viewTop) - scrolled();
            end = number(rowGap) + (number(r.height) + end);
            if (number((l.viewHeight - insetBottom) - insetTop) < end) {
                end = ((end - number(l.viewHeight)) + number(insetTop)) + number(insetBottom);
                glideTo(scrolled() + end, 4);
                moves = true;
            }
        }
        // A row out of sight only comes into view. The exe looks at the row's top for the left key, at its middle for the
        // right one.
        const float middle = number(r.y + r.height / 2) - scrolled();
        const float high = left ? number(r.y) - scrolled() : middle;
        if (moves || (top <= high && middle < bottom)) {
            if (r.places != 0) moveValue(left);
            remember();
            host_.settingsChanged();
            noteSelected();
            changedRow = -1;
        }
    }
    services_.input->hideCursor();
}

void OptionsPage::moveValue(bool left) {
    Row& r = at(selected);
    const int before = *r.value, highest = r.span + r.lowest;
    const bool around = r.kind == Kind::Choices || r.kind == Kind::Wrapping || ((r.kind == Kind::Steps1 || r.kind == Kind::Steps4) && r.wraps);
    for (;;) {
        if (left != r.reversed) {
            *r.value -= r.step;
            if (*r.value < r.lowest) *r.value = around ? highest : r.lowest;
        } else {
            *r.value += r.step;
            if (highest < *r.value) *r.value = around ? r.lowest : highest;
        }
        if (r.kind != Kind::Choices) break;
        if (canChoose(r, r.reversed ? r.span - *r.value : *r.value)) break;
        if (*r.value == before) break;  // (none can be chosen, not even the old one: the exe never comes back)
    }
    if (before != *r.value) {
        light(-15);
        valueSound();
    }
    if (isMenuVoice(r.value)) host_.playMenuVoice(kVoiceChosen, *r.value);
}

// ---- hints and what a tap or the decide key does

bool OptionsPage::decides() {
    const Pointers& finger = services_.input->pointers;
    if (!finger.down() && services_.input->keys.isPressed(kDecideKeys)) return true;
    if (finger.tapped() && (valid(pressedRow_) || valid(pressedValue_))) return true;
    return hints.pressed(kDecide);
}

void OptionsPage::decide() {
    const Pointers& finger = services_.input->pointers;
    const bool key = services_.input->keys.isPressed(kDecideKeys);
    speed_ = 0.0f;
    tapped_ = finger.tapped();
    if (selected < 0) return;
    const int touched = valid(pressedRow_) ? pressedRow_ : selected;
    const Row& t = at(touched);
    const float middle = number(t.y + t.height / 2) - scrolled();
    if (middle < number(layout.viewTop) || number((layout.viewTop - insetBottom) + layout.outerHeight) <= middle) return;
    if (voiceIndex(at(selected).value) < 0 || finger.earlyFlickX() != 0.0f || finger.earlyFlickY() != 0.0f) {
        Row& r = at(selected);
        if ((key || (tapped_ && !r.onTap)) && r.onAction) {
            if (hints.usable(kRowAction)) {
                if (r.actionSound != 0) sound(r.actionSound);
                r.onAction(r);
            }
        } else if (tapped_ && r.onTap) {
            if (r.tapSound != 0) sound(r.tapSound);
            r.onTap(r);
        }
    } else {
        const int voice = voiceIndex(t.value);
        if (key || hints.pressed(kDecide) || (voice >= 0 && t.usable[0] && pressedRow_ >= 0)) {
            host_.playMenuVoice(kVoiceVolume, voice);
            voiceTried = true;
            if (pressedRow_ >= 0) selected = pressedRow_;
        }
    }
    if (valid(selected) && isMenuVoice(at(selected).value)) host_.playMenuVoice(kVoiceChosen, *at(selected).value);
    noteSelected();
}

void OptionsPage::otherHints() {
    const Keys& keys = services_.input->keys;
    if (hints.pressed(kRowAction) && selected >= 0) {
        Row& r = at(selected);
        if (r.onAction) {
            r.onAction(r);
            if (rules.hintIsRemembered) noteSelected();
        }
        return;
    }
    const bool asks = ((keys.isPressed(bit(Key::PadX) | bit(Key::W)) || hints.pressed(kDefaults)) && hints.usable(kDefaults)) ||
                      ((keys.isPressed(bit(Key::PadStart)) || hints.pressed(kDefaultsToo)) && hints.usable(kDefaultsToo));
    // (The exe has one more condition, about an area 0xcc of the scroll bar; nothing ever makes one.)
    if (asks && !host_.asks()) askForDefaults();
}

void OptionsPage::askForDefaults() {
    busy = true;
    asked = true;
    for (const auto& row : rows_) *row->value = row->before;
    host_.settingsChanged();
    if (!hints.pressed(kDefaults)) openingSound();
    if (host_.askForDefaults()) {
        // Kanon.exe 0x140093890: whatever lies among the settings gets what it was at the first start.
        const Options& start = host_.startValues();
        Options& options = *services_.options;
        for (const auto& row : rows_) {
            const auto* place = reinterpret_cast<const char*>(row->value);
            const auto* begin = reinterpret_cast<const char*>(&options);
            if (const int voice = voiceIndex(row->value); voice >= 0) {
                if (static_cast<size_t>(voice) < start.characterVolume.size()) *row->value = start.characterVolume[static_cast<size_t>(voice)];
            } else if (!std::less<>()(place, begin) && std::less<>()(place, begin + sizeof(Options))) {
                *row->value = *reinterpret_cast<const int*>(reinterpret_cast<const char*>(&start) + (place - begin));
            }
        }
        if (onDefaults) onDefaults();
        Keys& keys = services_.input->keys;
        keys.use(keys.held);
        host_.settingsChanged();
        changedRow = -1;
    }
    busy = false;
}

void OptionsPage::help() {
    const Keys& keys = services_.input->keys;
    if (!keys.isPressed(bit(Key::F1)) && !keys.isPressed(bit(Key::PadY)) && !hints.pressed(kHelp) && !hints.pressed(kRowHelp)) return;
    if (host_.hasHelp()) {
        helpOpen = true;
        busy = true;
        if (!hints.pressed(kHelp)) openingSound();
        host_.openHelp(helpPage[0]);
        busy = false;
    } else if (selected >= 0 && !rules.pageHasActions) {
        // (Before this the exes look whether the page has help pictures of its own, three cImageList at +0x6688, one for each
        // language, and turn them over full screen: Kanon.exe 0x140044630 to 0x140045af0. No page gets there: only three pages
        // of CARTAGRA.exe have such pictures, and those have a help task, too.)
        openRowHelp();
    }
    helpOpen = false;
}

void OptionsPage::openRowHelp() {
    Row& r = at(selected);
    if (!r.onHelp || !hints.usable(kRowHelp)) return;
    if (r.helpSound != 0) sound(r.helpSound);
    r.onHelp(r);
}

// CARTAGRA.exe 0x14004fc2e to 0x14004feb0.
void OptionsPage::pageActions() {
    const Keys& keys = services_.input->keys;
    if (keys.isPressed(bits(Key::PadY, Key::D)) || hints.pressed(kRowHelp)) {
        if (selected >= 0 && at(selected).onHelp) {
            openRowHelp();
        } else if (onHelp) {
            if (helpSound != 0) sound(helpSound);
            onHelp();
        }
    }
    if ((keys.isPressed(kDecideKeys) || hints.pressed(kRowAction)) && (selected < 0 || !at(selected).onAction) && onAction) {
        if (actionSound != 0) sound(actionSound);
        onAction();
    }
}

void OptionsPage::extras() {
    const Keys& keys = services_.input->keys;
    if ((keys.isPressed(bit(Key::PadStart)) || hints.pressed(kRowExtra1)) && selected >= 0) {
        Row& r = at(selected);
        if (r.onExtra1 && hints.usable(kRowExtra1)) {
            if (r.extra1Sound != 0) sound(r.extra1Sound);
            r.onExtra1(r);
        }
    }
    if ((keys.isPressed(bit(Key::PadSelect)) || hints.pressed(kRowExtra2)) && selected >= 0) {
        Row& r = at(selected);
        if (r.onExtra2 && hints.usable(kRowExtra2)) {
            if (r.extra2Sound != 0) sound(r.extra2Sound);
            r.onExtra2(r);
        }
    }
}

}  // namespace nyan::luca

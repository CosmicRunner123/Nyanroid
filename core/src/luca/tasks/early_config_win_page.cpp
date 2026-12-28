// One page of LITBUS_WIN32.exe's settings (class cConfigPage): what the player does with its rows (0x4c67d0) and how they look
// (0x4c90e0). See early_config_win.hpp.
#include <algorithm>
#include <cmath>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_config_win.hpp"

namespace nyan::luca {

using namespace early_config;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMoveSound = 3, kChangeSound = 6;
constexpr int kSampleHint = 0x3e9, kDefaultsHint = 1000;
constexpr uint64_t kDecide = bits(Key::Decide, Key::Space);
constexpr int kNameSize = 28;
constexpr int kSliderWidth = kChoicesWidth - 8 - 0x20;  // 0x9c4d60 - 32
constexpr uint32_t kDark = 0xff3c3c3c, kLine = 0xffbfbfbf, kTick = 0x803c3c3c, kNameGround = 0xffdcd2ff;
constexpr uint32_t kBlue = 0xffe6a078;  // the bar's
constexpr std::array<uint32_t, 4> kTrackAbove{0x803c3c3c, 0x803c3c3c, 0x003c3c3c, 0x003c3c3c};
constexpr std::array<uint32_t, 4> kTrackBelow{0x00ffffff, 0x00ffffff, 0x50ffffff, 0x50ffffff};
constexpr std::array<uint32_t, 4> kFilledAbove{0x505ae6ff, 0x505ae6ff, 0xff5ae6ff, 0xff5ae6ff};
constexpr std::array<uint32_t, 4> kFilledBelow{0xff5ae6ff, 0xff5ae6ff, 0x505ae6ff, 0x505ae6ff};
// The frame around the choice that is taken, on the sheet 0xfa1a (0x9c4cb0).
constexpr std::array<Parts::Cell, 9> kChosenFrame{{{0x4e, 0x22, 0x18, 0x18}, {0x66, 0x22, 0x18, 0x18}, {0x7e, 0x22, 0x18, 0x18},
                                                   {0x4e, 0x3a, 0x18, 0x18}, {0x66, 0x3a, 0x18, 0x18}, {0x7e, 0x3a, 0x18, 0x18},
                                                   {0x4e, 0x52, 0x18, 0x18}, {0x66, 0x52, 0x18, 0x18}, {0x7e, 0x52, 0x18, 0x18}}};

float real(int value) { return static_cast<float>(value); }
int whole(float value) { return static_cast<int>(value); }

bool inside(const TouchAreas::Box& box, Point point) {
    return box.x <= point.x && point.x < box.x + box.width && box.y <= point.y && point.y < box.y + box.height;
}

}  // namespace

// ---- where things are -----------------------------------------------------------------------------------------------

bool EarlyConfigWin::scrolls(const Page& page) const { return page.bottom > kFirstRow + kViewHeight; }

// The middle of the row is on the screen.
bool EarlyConfigWin::inView(Page& page, const Row& row) {
    const float middle = real(row.height / 2 + row.y) - page.scroll.value();
    return middle >= real(kRowsTop) && middle < real(kRowsTop + kViewHeight);
}

int EarlyConfigWin::placeUnder(const Row& row, float x, float y, float scroll) const {
    const float top = real(row.y) - scroll;
    if (y < top || y >= top + real(row.height + 4)) return -1;
    const auto& places = row.cells[static_cast<size_t>(language())].touch;
    for (size_t i = 0; i < places.size(); ++i) {
        const float left = real(places[i].x + kPageX);
        if (left <= x && x < left + real(places[i].width)) return static_cast<int>(i);
    }
    return -1;
}

int EarlyConfigWin::rowUnder(const Page& page, float x, float y, float scroll) const {
    if (x < real(kPageX) || x >= real(kPageX + kNameWidth)) return -1;
    for (int i = 0; i < static_cast<int>(page.rows.size()); ++i) {
        const Row& row = page.rows[static_cast<size_t>(i)];
        const float top = real(row.y) - scroll;
        if (top <= y && y < top + real(row.height)) return i;
    }
    return -1;
}

void EarlyConfigWin::light(Page& page) { page.lightSince = engine_.clock->counter() + 15.0; }

void EarlyConfigWin::keepValues(Page& page) {
    for (int i = 0; i < page.count; ++i) page.rows[static_cast<size_t>(i)].kept = valueOf(page.rows[static_cast<size_t>(i)]);
}

void EarlyConfigWin::changeSound(Page& page) {
    const double now = engine_.clock->counter();
    if (now - page.soundAt <= 3.0) return;
    sound(kChangeSound);
    page.soundAt = now;
}

void EarlyConfigWin::openPage(Page& page) {
    page.chosen = page.first;
    page.barHeld = page.scrolling = 0;
    page.holdsValue = false;
    page.heldRow = -1;
    page.speed = 0.0f;
    page.lightSince = engine_.clock->counter();
    keepValues(page);
}

// ---- one frame ------------------------------------------------------------------------------------------------------

void EarlyConfigWin::stepPage(Page& page) {
    Input& input = *engine_.input;
    if (page.hints.has(kSampleHint)) {
        const Row& row = page.rows[static_cast<size_t>(page.chosen)];
        page.hints.setState(kSampleHint, row.spec.character >= 0 && inView(page, row) ? GuideButtons::kUsable : GuideButtons::kGrey);
    }
    page.hints.update(true);
    if (GuideButtons::anyBusy(engine_)) return;

    Options& all = options();
    const int fontBefore = all.font;
    const Language languageBefore = engine_.language;
    const int languageOption = all.language;
    const float most = real(page.bottom - kViewHeight - kRowsTop);
    if (!input.pointers.down()) page.barHeld = 0;
    if (page.scrolling == 0 && !page.holdsValue) dragBar(page, most);
    if (page.barHeld != 0) return;
    if (dragRows(page, most)) touchRows(page);
    // The mouse chooses what it is moved over.
    if (input.mouse.moved && !input.mouse.ignorePosition) {
        // (0x4c72f1: also while its button is down, until it has rested there.)
        if (!input.pointers.steady() && input.mouse.y >= real(kRowsTop) && input.mouse.y < real(kRowsTop + kViewHeight)) {
            const float scroll = page.scroll.value();
            if (input.mouse.cursorMode == 0 && input.pointers.isMouse) {
                const int row = rowUnder(page, input.mouse.x, input.mouse.y, scroll);
                if (row >= 0 && row < page.count) page.chosen = row;
                for (int i = 0; i < page.count; ++i) {
                    if (placeUnder(page.rows[static_cast<size_t>(i)], input.mouse.x, input.mouse.y, scroll) >= 0) page.chosen = i;
                }
            }
        }
    }
    scrollByStick(page, most);
    scrollByWheel(page, most);
    keys(page);

    if (all.language != languageOption || engine_.language != languageBefore) host_->languageChanged();
    if (all.font != fontBefore) {
        host_->changeFonts(true, false);
        input.keys.used |= input.keys.held;
    }
}

// The bar at the right side: a press beside the thumb jumps there, one on it takes it along.
void EarlyConfigWin::dragBar(Page& page, float most) {
    Pointers& pointers = engine_.input->pointers;
    const Pointer& finger = pointers[0];
    if (!pointers.down() || !(inside(page.bar, finger.position) || page.barHeld == 2)) return;
    page.speed = 0.0f;
    const float range = real(whole(page.bar.height) - 0x40);
    const float at = finger.position.y - page.bar.y - 32.0f;
    if (!inside(page.thumb, finger.position) && page.barHeld != 2) {
        page.scroll.fader.put(most * std::min(std::max(at, 0.0f), range) / range);
        page.barHeld = 1;
        return;
    }
    if (page.barHeld == 0 || page.barHeld == 1) {
        page.barFrom = at;
        page.barScroll = page.scroll.value();
    }
    const float to = (at - page.barFrom) * real(page.bottom - kRowsTop) / range + page.barScroll;
    page.scroll.fader.put(std::min(std::max(to, 0.0f), most));
    page.barHeld = 2;
}

// A finger moves the rows, and they run on a little when it lets go. False: a press has stopped them, and does nothing else.
bool EarlyConfigWin::dragRows(Page& page, float most) {
    Pointers& pointers = engine_.input->pointers;
    const Pointer& finger = pointers[0];
    if (scrolls(page) && !page.holdsValue) {
        if (!pointers.down()) {
            if (page.speed != 0.0f) {
                pointers.useFlick();
                const float to = page.scroll.value() + page.speed;
                page.scroll.fader.put(std::min(std::max(to, 0.0f), most));
                if (to < 0.0f || to > most) page.speed = 0.0f;
                if (page.speed > 0.0f) page.speed = std::max(page.speed - 1.0f, 0.0f);
                if (page.speed < 0.0f) page.speed = std::min(page.speed + 1.0f, 0.0f);
            }
            page.scrolling = 0;
        } else if (finger.start.x >= real(kPageX) && finger.start.x < real(kPageX + kNameWidth + kChoicesWidth + 24) &&
                   finger.start.y >= real(kRowsTop) && finger.start.y < real(kRowsTop + kViewHeight)) {
            if ((pointers.earlyFlickY() != 0.0f || pointers.steady()) && std::fabs(pointers.speedX()) < std::fabs(pointers.speedY())) {
                if (page.scrolling == 0) page.scrollFrom = page.scroll.value();
                const float to = page.scrollFrom - pointers.dragY();
                page.scroll.fader.put(std::min(std::max(to, 0.0f), most));
                page.scrolling = to < 0.0f || to > most ? -1 : 1;
            }
            if (page.scrolling != 0) page.speed = -pointers.speedY();
        }
    }
    if (page.scrolling == 0 && page.speed != 0.0f && pointers.pressed()) {
        page.speed = 0.0f;
        return false;
    }
    return true;
}

void EarlyConfigWin::touchRows(Page& page) {
    Pointers& pointers = engine_.input->pointers;
    const Pointer& finger = pointers[0];
    const Point at = finger.position;
    const bool early = pointers.earlyFlickX() != 0.0f || pointers.earlyFlickY() != 0.0f;
    const bool still = !early && pointers.flickX() == 0.0f && pointers.flickY() == 0.0f;
    int row = -1, place = -1, name = -1;
    if ((pointers.down() || pointers.tapped()) && (page.holdsValue || still) && at.y >= real(kRowsTop) && at.y < real(kRowsTop + kViewHeight)) {
        const float scroll = page.scroll.value();
        name = rowUnder(page, at.x, at.y, scroll);
        if (name >= page.count) name = -1;
        bool hit = false;
        for (int i = 0; i < page.count && !hit; ++i) {
            const int under = placeUnder(page.rows[static_cast<size_t>(i)], at.x, at.y, scroll);
            if (under < 0) continue;
            hit = true;
            if (page.scrolling == 0 || page.rows[static_cast<size_t>(i)].spec.kind != RowKind::Slider) {
                if (pointers.pressed()) page.chosen = i;
                row = i;
                place = under;
            }
            if (pointers.tapped() || pointers.firstPress() || pointers.steady()) light(page);
        }
        if (!hit && name >= 0) {
            if (!early) {
                row = name;
                if (page.heldRow != row) page.holdsValue = false;
                page.heldRow = row;
            }
            light(page);
        }
    } else if (!early && !page.holdsValue) {
        page.heldRow = -1;
    }

    if (page.scrolling == 0) {
        if (pointers.pressed()) {
            if (place >= 0) page.heldRow = row;
            keepValues(page);
        }
        if (!pointers.down() && pointers.earlyFlickX() == 0.0f) {
            page.holdsValue = false;
            keepValues(page);
        }
    }
    if (name >= 0 && (pointers.down() || pointers.tapped()) && pointers.flickX() == 0.0f &&
        std::fabs(pointers.speedX()) <= std::fabs(pointers.speedY())) {
        page.chosen = name;
    }
    if (page.scrolling == 0 && row >= 0 && place >= 0) setByTouch(page, row);
}

// A choice is taken by a tap, a slider or a row of steps follows the finger from the handle on.
void EarlyConfigWin::setByTouch(Page& page, int number) {
    Pointers& pointers = engine_.input->pointers;
    const Point at = pointers[0].position;
    const float scroll = page.scroll.value();
    Row& row = page.rows[static_cast<size_t>(number)];
    if (!pointers[0].used && rowUnder(page, at.x, at.y, scroll) >= 0) return;
    if (!inView(page, row) || page.heldRow != number) return;
    if (!page.holdsValue && (pointers.earlyFlickX() != 0.0f || pointers.earlyFlickY() != 0.0f)) return;
    const int place = placeUnder(row, at.x, at.y, scroll);
    if (place < 0) return;
    int& value = valueOf(row);
    const int wanted = valueAt(row.spec, place);
    const bool there = value == wanted;
    const bool isChoice = row.spec.kind == RowKind::Choices;
    if (there && (isChoice ? pointers.steady() : pointers.pressed())) {
        page.holdsValue = true;
        pointers.useFlick();
        pointers.hold();
    }
    if (!page.holdsValue) {
        const bool sideways = pointers.steadySideways() && std::fabs(pointers.dragY()) < std::fabs(pointers.dragX());
        if (!sideways && !pointers.tapped() && !pointers.firstPress()) return;
    }
    page.chosen = number;
    if (value != wanted && (!isChoice || pointers.tapped() || pointers.anyPress())) {
        if (isChoice) changeSound(page);
        value = wanted;
        page.holdsValue = true;
        save();
    }
    light(page);
}

void EarlyConfigWin::scrollByStick(Page& page, float most) {
    Input& input = *engine_.input;
    if (!scrolls(page) || page.scroll.busy()) return;
    const float amount = input.keys.stickYIn(32);
    if (amount == 0.0f) return;
    const float to = page.scroll.value() + amount * 30.0f * real(height) / 544.0f;
    page.scroll.fader.put(std::min(std::max(to, 0.0f), most));
}

void EarlyConfigWin::scrollByWheel(Page& page, float most) {
    const int wheel = engine_.input->mouse.wheel;  // below 0 upwards
    if (wheel == 0 || !scrolls(page) || page.scroll.busy()) return;
    const float now = page.scroll.value();
    const int row = whole(now / real(page.rowHeight)) * page.rowHeight;
    const bool between = std::fmod(now, real(page.rowHeight)) != 0.0f;
    if (wheel < 0) {
        if (now > 0.0f) page.scroll.fader.glide(std::max(real((wheel + (between ? 1 : 0)) * page.rowHeight + row), 0.0f), 4);
    } else if (now < most) {
        // (Down it takes one row less if it stands between two, although the row was cut off below: exe slip.)
        page.scroll.fader.glide(std::min(real((wheel - (between ? 1 : 0)) * page.rowHeight + row), most), 4);
    }
}

void EarlyConfigWin::changeByKey(Page& page, int direction) {
    Input& input = *engine_.input;
    page.speed = 0.0f;
    if (page.chosen >= 0 && page.chosen < page.count) {
        Row& row = page.rows[static_cast<size_t>(page.chosen)];
        if (inView(page, row)) {
            int& value = valueOf(row);
            const int before = value;
            // (Choices without a text are passed over; no row has one.)
            value = moved(row.spec, value, direction);
            if (value != before) {
                light(page);
                changeSound(page);
            }
            keepValues(page);
            save();
        }
    }
    input.hideCursor();
}

void EarlyConfigWin::moveUp(Page& page) {
    Input& input = *engine_.input;
    page.speed = 0.0f;
    const int frames = input.keys.isPressed(bit(Key::Up)) ? 8 : 4;
    if (!scrolls(page)) {
        const int before = page.chosen;
        if (--page.chosen < 0) page.chosen = page.count - 1;
        if (page.chosen != before) light(page), sound(kMoveSound);
        input.hideCursor();
        return;
    }
    const auto topOf = [&](int i) { return real(page.rows[static_cast<size_t>(i)].y - kRowsTop) - page.scroll.value(); };
    const float top = topOf(page.chosen);
    if (top + real(page.rows[static_cast<size_t>(page.chosen)].height) <= 0.0f || top >= real(kViewHeight)) {
        // Out of sight: the last one that can be seen is taken instead.
        for (int i = page.count - 1; i >= 0; --i) {
            if (topOf(i) + real(page.rows[static_cast<size_t>(i)].height / 2) < real(kViewHeight)) {
                page.chosen = i;
                break;
            }
        }
    } else {
        if (--page.chosen < 0) {
            page.chosen = 0;
            input.hideCursor();
            return;
        }
        const float above = topOf(page.chosen);
        if (above < 0.0f) page.scroll.fader.glide(page.chosen == 0 ? 0.0f : page.scroll.value() + above, frames);
    }
    light(page);
    sound(kMoveSound);
    input.hideCursor();
}

void EarlyConfigWin::moveDown(Page& page) {
    Input& input = *engine_.input;
    page.speed = 0.0f;
    const int frames = input.keys.isPressed(bit(Key::Down)) ? 8 : 4;
    if (!scrolls(page)) {
        const int before = page.chosen;
        if (++page.chosen >= page.count) page.chosen = 0;
        if (page.chosen != before) light(page), sound(kMoveSound);
        input.hideCursor();
        return;
    }
    const auto topOf = [&](int i) { return real(page.rows[static_cast<size_t>(i)].y - kRowsTop) - page.scroll.value(); };
    const float top = topOf(page.chosen);
    if (top + real(page.rows[static_cast<size_t>(page.chosen)].height) <= 0.0f || top >= real(kViewHeight)) {
        for (int i = 0; i < page.count; ++i) {
            if (topOf(i) + real(page.rows[static_cast<size_t>(i)].height / 2) >= 0.0f) {
                page.chosen = i;
                break;
            }
        }
    } else {
        if (++page.chosen >= page.count) {
            page.chosen = page.count - 1;
            input.hideCursor();
            return;
        }
        const float below = topOf(page.chosen) + real(page.rows[static_cast<size_t>(page.chosen)].height) - real(kViewHeight);
        if (below > 0.0f) page.scroll.fader.glide(page.scroll.value() + below, frames);
    }
    light(page);
    sound(kMoveSound);
    input.hideCursor();
}

void EarlyConfigWin::keys(Page& page) {
    Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    if (input.keys.isRepeated(bit(Key::Left))) return changeByKey(page, -1);
    if (input.keys.isRepeated(bit(Key::Right))) return changeByKey(page, 1);
    if (input.keys.isRepeated(bit(Key::Up))) return moveUp(page);
    if (input.keys.isRepeated(bit(Key::Down))) return moveDown(page);

    int name = -1;
    if (pointers.tapped()) name = rowUnder(page, pointers[0].position.x, pointers[0].position.y, page.scroll.value());
    if (name >= page.count) name = -1;
    const bool sample = page.hints.pressed(kSampleHint);
    if ((!pointers.down() && input.keys.isPressed(kDecide)) || name >= 0 || sample) {
        page.speed = 0.0f;
        const Row& row = page.rows[static_cast<size_t>(name >= 0 ? name : page.chosen)];
        // (0x4c89e2: it is the chosen row that must be a character's.)
        if (inView(page, row) && page.rows[static_cast<size_t>(page.chosen)].spec.character >= 0 && row.spec.character >= 0 && pointers.earlyFlickX() == 0.0f && pointers.earlyFlickY() == 0.0f) {
            playSample(row.spec.character);
            if (name >= 0) page.chosen = name;
        }
        return;
    }
    const bool byHint = page.hints.pressed(kDefaultsHint);
    if ((input.keys.isPressed(bits(Key::PadX, Key::W)) || byHint) && !host_->asks()) {
        for (int i = 0; i < page.count; ++i) valueOf(page.rows[static_cast<size_t>(i)]) = page.rows[static_cast<size_t>(i)].kept;
        save();
        if (!byHint) sound(2);
        backToDefaults(page);
    }
}

void EarlyConfigWin::backToDefaults(Page& page) {
    if (!host_->askForDefaults()) return;
    // All of its rows, also one that isn't there at the moment.
    Options start = host_->startValues();
    Options& all = options();
    for (const Row& row : page.rows) {
        if (row.spec.character >= 0) {
            const size_t character = static_cast<size_t>(row.spec.character);
            valueOf(row) = character < start.characterVolume.size() ? start.characterVolume[character] : Options::kFull;
        } else {
            row.spec.value(all) = row.spec.value(start);
        }
    }
    engine_.input->keys.used |= engine_.input->keys.held;
    save();
}

// The two rows for all other characters have several voices, one after the other.
void EarlyConfigWin::playSample(int character) {
    SoundPlayer& player = *engine_.sound;
    for (SoundChannel* channel : {&player.voice(0), &player.systemVoice(0), &player.systemVoice(1)}) {
        if (channel->busy()) channel->fadeOutStop(8);
    }
    int id = 65000 + character;
    if (character == 12) {
        id = 0xfdfa + nextMale_;
        nextMale_ = (nextMale_ + 1) % 2;
    } else if (character == 13) {
        id = 0xfdf7 + nextFemale_;
        nextFemale_ = (nextFemale_ + 1) % 3;
    }
    const std::vector<int>& volumes = options().characterVolume;
    SoundChannel& voice = player.systemVoice(0);
    voice.ownVolume = static_cast<size_t>(character) < volumes.size() ? volumes[static_cast<size_t>(character)] : Options::kFull;
    voice.play({.id = id, .mode = -1});
}

// ---- how it looks ---------------------------------------------------------------------------------------------------

void EarlyConfigWin::drawPage(Page& page, int number, int x) {
    page.x = x;
    if (x + width <= 0 || x >= width) return;
    if (!hasFocus()) light(page);
    const int scroll = whole(page.scroll.value());
    Canvas& canvas = *engine_.canvas;
    page.bar = {};
    if (page.bottom > kViewHeight + kRowsTop) {
        const int track = kViewHeight - 0x14, range = page.bottom - kViewHeight - kRowsTop;
        const int thumb = std::max(std::min(whole(real(track) / real(page.bottom - kRowsTop) * real(track)), track), 0x14);
        if (range != 0) {
            const int left = x + kChoicesWidth + kNameWidth + 24 - 0x13, top = kRowsTop + 0x10;
            const float at = real(track - thumb) * page.scroll.value() / real(range) + real(top);
            canvas.fillRectAtTask(real(left + 2), real(top + 2), 4.0f, real(track - 4), kBlue, kModeNormal);
            engine_.parts->earlyFrame(Parts::EarlyFrame::Round4, 1, real(left + 2), at + 4.0f, 4, thumb - 8, {0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff});
            engine_.parts->earlyFrame(Parts::EarlyFrame::Round4, 3, real(left + 2), at + 4.0f, 4, thumb - 8, {kBlue, kBlue, kBlue, kBlue});
            page.bar = {real(left - 4), real(top), 44.0f, real(track)};
            page.thumb = {real(left), at, 8.0f, real(thumb)};
        }
    }
    int wide = width - 2 * kPageX;
    if (x + wide > width) wide = width - x;
    canvas.clipRect(x, kFirstRow - 10, wide + 4, kViewHeight + 11 - 0x23 + 20);
    drawNames(page, scroll);
    for (int i = 0; i < page.count; ++i) {
        const Row& row = page.rows[static_cast<size_t>(i)];
        const int y = whole(real(row.y) - page.scroll.value());
        if (row.height + y >= kRowsTop && y < kRowsTop + kViewHeight) drawRow(page, i, y);
    }
    canvas.clipRect(0, 0, 0, 0);

    // What the pages have besides (the functions behind +0x20358).
    if (number == 1) {
        page.count = options().readTexts != 1 || options().keywordMarks != 0 ? 6 : 5;  // else the colour has no use
        page.chosen = std::min(page.chosen, page.count - 1);
    }
    drawNote(page, number);
    if (number == 1 || number == 2) {
        // Between the two pages the sample stands still.
        const float at = mover_.value();
        const bool between = at >= real(width) && at <= real(width * 2);
        const Note& note = notes_[1];  // page 2's first one: as high as three lines
        drawSample(between ? kPageX : x, note.text[static_cast<size_t>(language())]->textHeight() + kRowsTop + 0x1b8);
    }
}

void EarlyConfigWin::drawNames(Page& page, int scroll) {
    const double now = engine_.clock->counter();
    Canvas& canvas = *engine_.canvas;
    for (int i = 0; i < page.count; ++i) {
        const Row& row = page.rows[static_cast<size_t>(i)];
        int glow = 0;
        if (page.chosen == i) {
            const double since = now - page.lightSince;
            glow = since < 0.0 ? 0xff : 0x80 - static_cast<int>(static_cast<float>(std::cos(since * kPi / 30.0)) * -127.0f);
        }
        const float x = real(page.x), y = real(row.y - scroll), h = real(row.height);
        canvas.fillRectAtTask(x, y, real(kNameWidth), h, kLine, kModeNormal);
        canvas.fillRectAtTask(x + 2.0f, y + 2.0f, real(kNameWidth - 4), h - 4.0f, kNameGround, kModeNormal);
        if (glow > 0) canvas.fillRectAtTask(x + 2.0f, y + 2.0f, real(kNameWidth - 4), h - 4.0f, static_cast<uint32_t>(std::min(glow, 0xff)) << 24 | 0x5ae6ff, kModeNormal);
        if (row.spec.character < 0) continue;
        if (Image* face = faces_.get()) {
            face->setSource(real(i * 64), 0.0f, 64.0f, 64.0f);
            face->setSize(64, 64);
            face->setPlace(page.x + 6, row.y - scroll - 1);
            face->drawPlain(0xff);
        }
    }
}

void EarlyConfigWin::drawRow(Page& page, int number, int y) {
    const Row& row = page.rows[static_cast<size_t>(number)];
    const auto& name = row.name[static_cast<size_t>(language())];
    if (const TextFont* font = engine_.fonts->find(kNameSize)) {
        const float centre = real(kNameWidth / 2 + page.x + (row.spec.character >= 0 ? 0x1e : 0));
        if (name[1].empty()) {
            engine_.fonts->drawCentred(*font, centre, real((row.height - kNameSize) / 2 + y), real(kNameSize), 0xff000000, name[0]);
        } else {
            const int top = y + 2 + (row.height - (2 * kNameSize + 4)) / 2;
            engine_.fonts->drawCentred(*font, centre, real(top), real(kNameSize), 0xff000000, name[0]);
            engine_.fonts->drawCentred(*font, centre, real(top + kNameSize + 4), real(kNameSize), 0xff000000, name[1]);
        }
    }
    const auto line = [&] {
        engine_.canvas->fillRectAtTask(real(page.x), real(y + row.height - 2), real(kNameWidth + kChoicesWidth + 4), 2.0f, kLine, kModeNormal);
    };
    switch (row.spec.kind) {
        case RowKind::Choices:
            // Two rows of arrows belong together: only the second one has the line, from the sheet.
            if (!row.spec.arrows) {
                line();
            } else if (number % 2 == 1 && sheet_) {
                Image& sheet = *sheet_;
                sheet.setSource(4.0f, 148.0f, 120.0f, 2.0f);
                sheet.setSize(kNameWidth + kChoicesWidth + 4, 2);
                sheet.setPlace(page.x, y + row.height - 2);
                sheet.drawPlain(0xff);
            }
            drawChoices(page, number, y);
            break;
        case RowKind::Steps:
            line();
            drawSteps(page, row, y);
            break;
        case RowKind::LinedSlider: line(); [[fallthrough]];
        case RowKind::Slider: drawSlider(page, row, y); break;
    }
}

void EarlyConfigWin::drawChoices(Page& page, int number, int y) {
    const Row& row = page.rows[static_cast<size_t>(number)];
    const size_t l = static_cast<size_t>(language());
    const int now = placeOf(row.spec, valueOf(row));
    const int size = row.spec.smallSize();
    int x = page.x + kNameWidth + 4;
    for (int i = 0; i < static_cast<int>(row.choices[l].size()); ++i) {
        const std::u16string& words = row.choices[l][static_cast<size_t>(i)];
        const int cell = row.cells[l].touch[static_cast<size_t>(i)].width;
        const bool chosen = i == now;
        if (row.spec.arrows) {
            if (chosen && sheet_) engine_.parts->windowFrame(*sheet_->texture, kChosenFrame, 0, cell / 4 + x, y + 16, cell - cell / 2, row.height - 0x20, 0xff);
            if (Image* arrow = i == 0 ? toRight_.get() : toLeft_.get()) {
                arrow->setPlace((cell - static_cast<int>(arrow->width)) / 2 + x, (row.height - static_cast<int>(arrow->height)) / 2 + y);
                arrow->drawPlain(chosen ? 0xff : 0x40);
            }
        } else {
            if (chosen && sheet_) {
                engine_.parts->windowFrame(*sheet_->texture, kChosenFrame, 0, x + 8, y + 16 - (0x50 - row.height) / 2, cell - 16, row.height - 0x20, 0xff);
            }
            int top = y + (row.height - size) / 2;
            if (words.find(u'\n') != std::u16string::npos || words.find(u'\r') != std::u16string::npos) top -= size / 2;
            if (const TextFont* font = engine_.fonts->find(size)) {
                engine_.fonts->drawCentred(*font, real(cell / 2 + x), real(top), real(size), chosen ? 0xffffffff : kDark, words);
            }
        }
        x += cell;
    }
}

// The knob of a slider and of a row of steps, from the sheet (0x9c4c98, 0x9c4ca0).
void EarlyConfigWin::drawHandle(int x, int y) {
    Image* const sheet = sheet_.get();
    if (!sheet) return;
    sheet->setSource(292.0f, 114.0f, 28.0f, 40.0f);
    sheet->setSize(28, 40);
    sheet->setPlace(x, y);
    sheet->drawPlain(0xff);
}

void EarlyConfigWin::drawSteps(Page& page, const Row& row, int y) {
    const size_t l = static_cast<size_t>(language());
    const Cells& cells = row.cells[l];
    const auto& texts = row.choices[l];
    const int size = row.spec.smallSize();
    const int textTop = y + (row.height - 0x28 - size) / 2 + 2;
    const int track = textTop + size + 0x14, left = page.x + kNameWidth;
    Canvas& canvas = *engine_.canvas;
    for (int i = 0; i < static_cast<int>(texts.size()); ++i) {
        const float x = real(cells.step * i + cells.indent + left);
        if (texts[static_cast<size_t>(i)].empty()) canvas.fillRectAtTask(x, real(track - 10), 1.0f, 6.0f, kTick, kModeNormal);
        else canvas.fillRectAtTask(x - 1.0f, real(track - 12), 2.0f, 8.0f, kDark, kModeNormal);
    }
    canvas.fillRectAtTask(real(left + 12), real(track - 4), real(kChoicesWidth - 16), 4.0f, kTrackAbove, kModeNormal);
    canvas.fillRectAtTask(real(left + 12), real(track), real(kChoicesWidth - 16), 4.0f, kTrackBelow, kModeNormal);
    if (const TextFont* font = engine_.fonts->find(size)) {
        for (int i = 0; i < static_cast<int>(texts.size()); ++i) {
            const std::u16string& words = texts[static_cast<size_t>(i)];
            if (words.empty()) continue;
            const int half = engine_.fonts->width(*font, real(size), words) / 2;
            const int x = std::min(cells.step * i + cells.indent + left, left + kChoicesWidth + 4 - half);
            if (x - half < left + 8) engine_.fonts->draw(*font, real(left + 8), real(textTop), real(size), kDark, words);
            else engine_.fonts->drawCentred(*font, real(x), real(textTop), real(size), kDark, words);
        }
    }
    drawHandle(placeOf(row.spec, valueOf(row)) * cells.step - 14 + cells.indent + left, track - 24);
}

void EarlyConfigWin::drawSlider(Page& page, const Row& row, int y) {
    const int middle = y + row.height / 2 + 2, left = page.x + kNameWidth + 0x14;
    const int count = row.spec.count(), value = row.spec.reversed ? row.spec.most - valueOf(row) : valueOf(row);
    Canvas& canvas = *engine_.canvas;
    for (int i = 0; i < count; ++i) {
        const int x = kSliderWidth * i / (count - 1) + left - (i == row.spec.most / row.spec.step ? 2 : 0);
        canvas.fillRectAtTask(real(x), real(middle - 10), 1.0f, 7.0f, kTick, kModeNormal);
    }
    canvas.fillRectAtTask(real(left), real(middle - 4), real(kSliderWidth), 4.0f, kTrackAbove, kModeNormal);
    canvas.fillRectAtTask(real(left), real(middle), real(kSliderWidth), 4.0f, kTrackBelow, kModeNormal);
    const int filled = value * kSliderWidth / row.spec.most;
    if (value != 0) {
        canvas.fillRectAtTask(real(left), real(middle - 3), real(filled), 3.0f, kFilledAbove, kModeNormal);
        canvas.fillRectAtTask(real(left), real(middle), real(filled), 3.0f, kFilledBelow, kModeNormal);
    }
    drawHandle(filled - 14 + left, middle - 24);
}

}  // namespace nyan::luca

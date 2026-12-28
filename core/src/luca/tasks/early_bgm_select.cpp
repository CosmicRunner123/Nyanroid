#include "nyan/luca/tasks/early_bgm_select.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"

namespace nyan::luca {

namespace {

constexpr int kFirstMusic = 100000;
constexpr uint64_t kCloseKeys = bits(Key::Cancel, Key::Escape, Key::X), kOwnKeys = bits(Key::PadX, Key::W);
constexpr uint64_t kHeading = 0x79c73c, kHeadingEnglish = 0x79c730;
constexpr uint64_t kCloseText = 0x795570, kCloseEnglish = 0x79557c, kOwnText = 0x795584, kOwnEnglish = 0x79559c;
constexpr uint64_t kNote = 0x7955a8;
constexpr int kShadeFrames = 12, kBlinkFrames = 20;
constexpr int kHintHeight = 24;                // [0xf5e91c] - 4
constexpr float kFastest = 46.0f;
constexpr uint32_t kBox = 0xffff5a28, kInk = 0xffffffff, kLight = 0xffffc8;
constexpr double kPi = 3.14159274101257324;

float real(int value) { return static_cast<float>(value); }
uint32_t withAlpha(int alpha, uint32_t color) { return static_cast<uint32_t>(std::min(alpha, 0xff)) << 24 | (color & 0xffffff); }

// 0x4a0e50.
uint32_t mixed(uint32_t color, uint32_t over) {
    const uint32_t a = over >> 24;
    uint32_t out = color & 0xff000000;
    for (int s = 0; s < 24; s += 8) out |= std::min(((over >> s & 0xff) * a + (color >> s & 0xff) * (0xff - a)) / 0xff, 0xffu) << s;
    return out;
}
uint32_t blinking(uint32_t color, int frames) {
    if (frames <= 0) return color;
    return mixed(color, withAlpha(static_cast<int>(real(frames & 4) * 0.25f * 127.0f + 128.0f), kLight));
}

}  // namespace

EarlyBgmSelect::EarlyBgmSelect(Engine& engine) : Task(*engine.tasks), engine_(engine), slide_(engine) {
    shade_.services = &engine;
    top_.services = &engine;
}

void EarlyBgmSelect::open(int& chosen) {
    chosen_ = &chosen;
    if (!startedWithParents()) start();
}

// ---- the list's arithmetic

float EarlyBgmSelect::rowAbove(float top) {
    const float whole = std::trunc(top);
    return top == whole && whole > 0.0f ? whole - 1.0f : whole;
}
float EarlyBgmSelect::rowBelow(float top, int rows) { return std::min(std::trunc(top) + 1.0f, real(rows - kRows)); }

float EarlyBgmSelect::stickSpeed(float stick) {
    const float v = stick * 128.0f;
    if (std::abs(v) < 32.0f) return 0.0f;
    return v > 0.0f ? (v - 32.0f) * 46.0f / 96.0f : (-v - 32.0f) * -46.0f / 96.0f;
}

EarlyBgmSelect::Step EarlyBgmSelect::stepUp(int cursor, float top) {
    const float whole = std::trunc(top), rest = top - whole;
    Step s{cursor, -1, true};
    if (real(cursor) < whole || top + 11.0f < real(cursor)) {
        s.cursor = static_cast<int>(whole) + 10 + (rest != 0.0f ? 1 : 0);
    } else if (cursor > 0) {
        s.cursor = cursor - 1;
        if (s.cursor < static_cast<int>(top) || (rest != 0.0f && static_cast<int>(top) == s.cursor)) s.glideTo = s.cursor;
    } else {
        s.moved = false;
    }
    return s;
}

EarlyBgmSelect::Step EarlyBgmSelect::stepDown(int cursor, float top, int rows) {
    const float whole = std::trunc(top);
    Step s{cursor, -1, true};
    if (real(cursor) < whole || top + 11.0f < real(cursor)) {
        s.cursor = static_cast<int>(whole);
    } else if (cursor < rows - 1) {
        s.cursor = cursor + 1;
        if (static_cast<int>(top) + kRows <= s.cursor) s.glideTo = std::min(s.cursor - 10, rows - kRows);
    } else {
        s.moved = false;
    }
    return s;
}

// ---- the pieces

int EarlyBgmSelect::rowOf(int number) const {
    for (size_t i = 0; i < pieces_.size(); ++i) {
        if (pieces_[i].number != number) continue;
        for (size_t row = 0; row < rows_.size(); ++row) {
            if (rows_[row].piece == static_cast<int>(i)) return static_cast<int>(row);
        }
        return -1;  // one that hasn't been heard
    }
    return 0;
}
int EarlyBgmSelect::rowPlaying() const { return rowOf(*chosen_ < 0 ? kTitleMusic : *chosen_); }

void EarlyBgmSelect::measure() {
    const int language = engine_.language == Language::English ? 1 : 0;
    const int size = language == 1 ? 24 : 28;
    const TextFont* const font = engine_.fonts->find(size);
    int longest = 0;
    for (const MusicTrack& piece : pieces_) {
        if (font) longest = std::max(longest, engine_.fonts->width(*font, real(size), piece.title[static_cast<size_t>(language)]));
    }
    width_ = longest + static_cast<int>(size * 1.75) + 2 * size;
}

void EarlyBgmSelect::choose(int row) {
    *chosen_ = numberOf(row);
    if (*chosen_ == 0) engine_.scriptSounds().stopMusic(0, false);
    else engine_.scriptSounds().playMusic(*chosen_, 2, 1.0f);
    engine_.app().buildSettings(false);  // 0x49ecb8, 0x49f08b, 0x49f8d9: 0x50c660(0)
}

void EarlyBgmSelect::scrollTo(float top) { top_.fader.put(std::max(std::min(top, real(last())), 0.0f)); }
void EarlyBgmSelect::light() { lightSince_ = engine_.clock->counter() + 15.0; }

void EarlyBgmSelect::beforeFibers() {
    if (hasFocus()) engine_.languageIndicator().nextLanguage();
}

void EarlyBgmSelect::useAll() {
    engine_.input->pointers.use(0);
    engine_.input->keys.use(engine_.input->keys.held);
}

// ---- the page

void EarlyBgmSelect::main() {
    if (pieces_.empty()) pieces_ = readMusicTracks(engine_);
    measure();
    rows_.assign(1, Row{});
    for (size_t i = 1; i < pieces_.size(); ++i) {
        const int number = pieces_[i].number == -1 ? engine_.scriptSounds().music.id : pieces_[i].number;
        if (number > kFirstMusic && engine_.systemData().musicHeard(number - kFirstMusic)) rows_.push_back({static_cast<int>(i)});
    }
    cursor_ = rowPlaying();
    top_.fader.put(real(cursor_ < 0 ? 0 : std::max(std::min(cursor_ - 5, last()), 0)));
    closeBlink_ = ownBlink_ = 0;
    closes_ = takesOwn_ = onBar_ = false;
    dragFrom_ = -1.0f;
    speed_ = 0.0f;
    closeArea_ = ownArea_ = {};
    shown_ = true;
    takesInput = true;
    tasks().findActive();
    shade_.fader.put(0x80);
    shade_.fader.rise(kShadeFrames);
    slide_.slideInAlone(52);  // 0x4d2790

    Input& input = *engine_.input;
    Pointers& pointers = input.pointers;
    const auto inside = [&](const TouchAreas::Box& box) {
        const Point p = pointers[0].position, at{x(), y()};
        return box.width > 0.0f && box.x + at.x <= p.x && p.x < box.x + at.x + box.width && box.y + at.y <= p.y && p.y < box.y + at.y + box.height;
    };
    const auto onList = [&](Point p) {
        const Point at{x(), y()};
        return real(left()) + at.x <= p.x && p.x < real(left() + width_ - (engine_.language == Language::English ? 12 : 14)) + at.x && real(kTop) + at.y <= p.y &&
               p.y < real(kTop + kHeight) + at.y;
    };
    const auto counts = [&](int& frames, bool& done) {
        if (frames == 0) return false;
        if (--frames > 0) return true;
        done = true;
        useAll();
        return false;
    };

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (counts(closeBlink_, closes_) || counts(ownBlink_, takesOwn_)) continue;
        if (pointers.tapped() && inside(closeArea_)) {
            closeBlink_ = kBlinkFrames;
            continue;
        }
        if (pointers.tapped() && inside(ownArea_) && rowPlaying() >= 0 && numberOf(rowPlaying()) != kTitleMusic) {
            engine_.sound->system().play({.id = 4, .mode = -1});
            ownBlink_ = kBlinkFrames;
            continue;
        }
        const bool pulled = pointers.flicksDown() && !onList(pointers[0].position) && !onBar_ && dragFrom_ < 0.0f;
        if (input.keys.isPressed(kCloseKeys) || closes_ || pulled || input.mouse.right.clicked()) {
            pointers.use(0);
            engine_.sound->system().play({.id = 2, .mode = -1});
            slide_.slideOut();
            break;
        }
        if (slide_.step(true)) {
            if (slide_.state != SlideScreen::SlidingOut) continue;
            engine_.sound->system().play({.id = 2, .mode = -1});
            break;
        }
        const int count = static_cast<int>(rows_.size());
        if (!onBar_ && count > kRows) scrollByFinger();
        if (onBar_ && !pointers.down()) onBar_ = false;

        if (input.keys.isPressed(kOwnKeys) || takesOwn_) {
            const int row = rowPlaying();
            if (row < 0 || numberOf(row) != kTitleMusic) {
                if (input.keys.isPressed(kOwnKeys)) engine_.sound->system().play({.id = 6, .mode = -1});
                *chosen_ = -1;
                cursor_ = rowPlaying();
                // 0x49ea3a: the piece comes to the middle, as when the page opens.
                if (real(cursor_) < top_.value() || top_.value() + 11.0f <= real(cursor_)) scrollTo(real(cursor_ - 5));
                engine_.app().buildSettings(false);  // 0x49ea75
                engine_.scriptSounds().playMusic(kTitleMusic, 2, 1.0f);
                takesOwn_ = false;
            }
        }

        const Keys& keys = input.keys;
        const bool canScroll = count > kRows;
        if (pointers.tapped() && onList(pointers[0].position)) {
            const int row = static_cast<int>(std::floor((pointers[0].position.y - y() - real(kTop)) / real(kRowHeight) + top_.value()));
            if (row >= 0 && row < count) {
                cursor_ = row;
                choose(row);
                light();
            }
        } else if (keys.isPressed(bit(Key::Decide))) {
            const float top = std::trunc(top_.value());
            if (cursor_ < 0 || real(cursor_) < top || top_.value() + 11.0f < real(cursor_)) engine_.sound->system().play({.id = 5, .mode = -1});
            else choose(cursor_);
        } else if (keys.isRepeated(bit(Key::Up)) || keys.isRepeated(bit(Key::Down))) {
            const bool up = keys.isRepeated(bit(Key::Up));
            const Step step = up ? stepUp(cursor_, top_.value()) : stepDown(cursor_, top_.value(), count);
            cursor_ = step.cursor;
            if (step.moved) engine_.sound->system().play({.id = 3, .mode = -1});
            if (step.glideTo >= 0) top_.fader.glide(real(step.glideTo), keys.isPressed(bit(up ? Key::Up : Key::Down)) ? 8 : 5, 2);
            light();
            speed_ = 0.0f;
        } else if (keys.isRepeated(bit(Key::PageUp)) || keys.isRepeated(bit(Key::PageDown))) {
            const bool up = keys.isRepeated(bit(Key::PageUp));
            if (keys.isHeld(bit(up ? Key::PageUp : Key::PageDown))) input.hideCursor();
            for (int i = 0; i < kRows; ++i) scrollTo(up ? rowAbove(top_.value()) : rowBelow(top_.value(), count));
        } else if (input.mouse.wheel != 0) {
            scrollTo(input.mouse.wheel < 0 ? rowAbove(top_.value()) : rowBelow(top_.value(), count));
        } else if (canScroll && !keys.stickYUsed && !top_.busy() && dragFrom_ == -1.0f) {
            const float way = stickSpeed(keys.stick().y) * static_cast<float>(engine_.motion.step);
            if (way != 0.0f) scrollTo(top_.value() + std::clamp(way, -kFastest, kFastest) / real(kRowHeight));
        }
        if (dragFrom_ == -1.0f && canScroll) runOut();
    }

    shade_.fader.fall(kShadeFrames);
    while (slide_.step(true)) Fiber::yield();
    while (shade_.busy()) Fiber::yield();
    shown_ = false;
    engine_.app().buildSettings(false);  // 0x49fafe
}

void EarlyBgmSelect::scrollByFinger() {
    Pointers& pointers = engine_.input->pointers;
    const Point p = pointers[0].position;
    const float fromLeft = p.x - x() - real(left()), fromTop = p.y - y();
    const bool inHeight = fromTop >= real(kTop) && fromTop < real(kTop + kHeight);
    const bool list = inHeight && fromLeft >= 0.0f && fromLeft < real(width_ - (engine_.language == Language::English ? 12 : 14));
    const bool bar = inHeight && !list && fromLeft >= real(width_ + 2 - 8) && fromLeft < real(width_ + 2 - 8 + 70);
    if (pointers.pressed() && speed_ != 0.0f) {
        speed_ = 0.0f;  // the finger stops the list
        if (list) pointers.use(0);
    }
    if (dragFrom_ == -1.0f && pointers.down() && list && std::abs(pointers.speedY()) > std::abs(pointers.speedX())) {
        dragFrom_ = top_.value();
        dragFromPixels_ = dragFrom_ * real(kRowHeight);
        speed_ = 0.0f;
    }
    if (dragFrom_ >= 0.0f) {
        if (pointers.down()) {
            scrollTo((dragFromPixels_ - pointers.dragY()) / real(kRowHeight));
            speed_ = -pointers.speedY();
        } else {
            dragFrom_ = -1.0f;
        }
    }
    if (dragFrom_ < 0.0f && pointers.down() && bar) {
        speed_ = 0.0f;
        const float along = std::clamp(fromTop - 32.0f - 20.0f - 20.0f, 0.0f, 574.0f);
        scrollTo(real(last()) * along / 574.0f);
        onBar_ = true;
    }
}

// Its speed is in pixels a frame and goes down by one with each.
void EarlyBgmSelect::runOut() {
    if (speed_ == 0.0f) return;
    const bool down = speed_ > 0.0f;
    const float to = top_.value() + std::clamp(speed_, -kFastest, kFastest) / real(kRowHeight);
    scrollTo(to);
    if (to < 0.0f || to > real(last())) speed_ = 0.0f;
    else speed_ = down ? std::max(speed_ - 1.0f, 0.0f) : std::min(speed_ + 1.0f, 0.0f);
}

// ---- drawing

void EarlyBgmSelect::prepareDraw() {
    shade_.step();
    top_.step();
}

// 0x471b10: a hint whose right end is `right`. Gives where its left end is.
int EarlyBgmSelect::drawHint(int right, const TouchAreas::Box& cap, uint32_t box, uint32_t ink, int size, std::u16string_view text, TouchAreas::Box& area) {
    const TextFont* const font = engine_.fonts->find(size);
    const int icon = static_cast<int>(cap.width) + 8;
    const int wide = icon + 4 + (font ? engine_.fonts->width(*font, real(size), text) : 0);
    const int at = right - size / 2 - wide;
    const int strength = static_cast<int>(box >> 24);
    const auto layer = [&](int style, uint32_t colour) {
        engine_.parts->earlyFrame(Parts::EarlyFrame::Round4, style, real(at - 2), 22.0f, wide + 4, kHintHeight, {colour, colour, colour, colour});
    };
    layer(3, withAlpha(strength * 0x3c / 0xff, 0));
    layer(1, box);
    layer(2, withAlpha(strength * 200 / 0xff, 0xffffff));
    engine_.parts->key(1, 0, {1, 1, 22, 22}, real(at), 24.0f, static_cast<int>((ink >> 24) * 0x46 / 100));
    engine_.parts->key(1, 0, {static_cast<int16_t>(cap.x), static_cast<int16_t>(cap.y), 22, 22}, real(at), 24.0f, static_cast<int>(ink >> 24));
    if (font) engine_.fonts->draw(*font, real(at + icon), 23.0f, real(size), ink, text);
    area = {real(at), 11.0f, real(wide + (right == width ? size / 2 : 0)), 38.0f};
    return at;
}

void EarlyBgmSelect::draw(DrawStep step) {
    if (step != DrawStep::Popup || !shown_) return;
    Canvas& canvas = *engine_.canvas;
    if (engine_.app().menuShade().value() == 0) {
        if (const int shade = std::min(static_cast<int>(shade_.value()), 0xff); shade > 0) {
            canvas.fillRect(0.0f, 0.0f, real(width), real(height), static_cast<uint32_t>(shade) << 24, kModeNormal);
        }
    }
    const bool english = engine_.language == Language::English;
    const size_t language = english ? 1 : 0;
    const int left = this->left(), size = english ? 24 : 28;
    FontStore& fonts = *engine_.fonts;
    const auto frame8 = [&](int x, int y, int w, int h, int style, uint32_t colour) {
        engine_.parts->earlyFrame(Parts::EarlyFrame::Round8, style, real(x), real(y), w, h, {colour, colour, colour, colour});
    };
    const auto text = [&](uint64_t at) { return utf8ToUtf16(engine_.exe->string(at)); };

    frame8(left - 4, 20, width_ + 0x14, 0x29e, 1, 0xfff0aa64);
    if (const TextFont* font = fonts.find(24)) fonts.draw(*font, real(left), 22.0f, 24.0f, 0xff783c28, text(english ? kHeadingEnglish : kHeading));

    const int hintSize = english ? 20 : 24;
    const int end = drawHint(left + width_ + 0x18, {169, 73, 22, 22}, blinking(kBox, closeBlink_), kInk, hintSize, text(english ? kCloseEnglish : kCloseText), closeArea_);
    const int playing = rowPlaying();
    uint32_t box = blinking(kBox, ownBlink_), ink = kInk;
    if (playing >= 0 && numberOf(playing) == kTitleMusic) {
        box = withAlpha(static_cast<int>((box >> 24) * 0x28 / 0xff), box);
        ink = withAlpha(static_cast<int>((ink >> 24) * 0x28 / 0xff), ink);
    }
    drawHint(end, {145, 73, 22, 22}, box, ink, hintSize, text(english ? kOwnEnglish : kOwnText), ownArea_);

    canvas.fillRectAtTask(real(left - 2), 50.0f, real(width_ + 0x14), 642.0f, 0xff643228, kModeNormal);
    canvas.clipRect(0, kTop, width, height < 0x2b7 ? height - kTop : kHeight);
    const int count = static_cast<int>(rows_.size());
    const float top = top_.value();
    const auto rowAt = [&](int row) { return static_cast<int>(52.0f - top * 58.0f + real(row * kRowHeight)); };
    const auto visible = [](int y) { return y + kRowHeight > 51 && y < 0x2b2; };
    for (int i = 0; i < count; ++i) {
        const int y = rowAt(i);
        if (!visible(y)) continue;
        frame8(left + 6, y + 6, width_ - 12, 0x2c, 1, 0xffc87834);
        if (i == cursor_) {
            const double since = engine_.clock->counter() - lightSince_;
            const int light = since < 0.0 ? 0xff : 0x80 - static_cast<int>(static_cast<float>(std::cos(since * kPi / 30.0)) * -127.0f);
            frame8(left + 6, y + 6, width_ - 12, 0x2c, 1, withAlpha(light * 0x80 / 0xff, kLight));
        }
        if (i == playing) {
            for (int ring = 0; ring < 3; ++ring) frame8(left + 7 + ring, y + 7 + ring, width_ - 14 - 2 * ring, 0x2a - 2 * ring, 3, 0xff000000 | kLight);
        }
    }
    const TextFont* const font = fonts.find(size);
    for (int i = 0; i < count && font; ++i) {
        const int y = rowAt(i);
        if (!visible(y)) continue;
        int x = size / 2 + left;
        const int down = (0x38 - size) / 2 + y;
        const int piece = rows_[static_cast<size_t>(i)].piece;
        if (i == playing && i > 0) {
            if (const TextFont* sign = fonts.find(28)) fonts.draw(*sign, real(x - size / 4), real(down + (english ? -2 : 0)), 28.0f, 0xff000000 | kLight, text(kNote));
            x += size;
        }
        if (i > 0) {
            char number[16];
            std::snprintf(number, sizeof number, "%02d.", piece);
            fonts.draw(*font, real(x), real(down), real(size), 0xffffffff, utf8ToUtf16(number));
            x += static_cast<int>(size * 1.75);
        }
        fonts.draw(*font, real(x), real(down), real(size), 0xffffffff, pieces_[static_cast<size_t>(piece)].title[language]);
    }
    if (count > kRows) {
        int along = kHeight, thumb = static_cast<int>(11.0f / real(count) * 638.0f);
        if (thumb < 0x20) along = thumb + 0x25e, thumb = 0x20;
        const float at = std::max(top / real(count) * real(along), 0.0f) + 52.0f;
        const int bar = left + 2 + width_;
        canvas.fillRectAtTask(real(bar + 6), 54.0f, 4.0f, real(along - 4), 0xffb4b4b4, kModeNormal);
        canvas.clipRect(0, 0, 0, 0);
        canvas.clipRect(0, kTop, width, kHeight);
        engine_.parts->earlyFrame(Parts::EarlyFrame::Round4, 1, real(bar) + 4.0f, at + 4.0f, 6, thumb - 8, {0xfffafafa, 0xfffafafa, 0xfffafafa, 0xfffafafa});
    }
    canvas.clipRect(0, 0, 0, 0);
}

}  // namespace nyan::luca

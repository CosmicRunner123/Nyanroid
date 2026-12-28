#include "nyan/luca/tasks/early_extra.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"

namespace nyan::luca {

namespace {

constexpr double kPi = 3.1415927410125732;
constexpr int kTurnFrames = 16;
constexpr int kSettleFrames = 12;
constexpr double kLightDelay = 15.0;
constexpr int kBaseSheet = 0xfa24, kNumbers = 0xfa53;
constexpr int kMostMarkWidth = 0xa0;

float real(int value) { return static_cast<float>(value); }

}  // namespace

EarlyExtra::EarlyExtra(Engine& engine)
    : Task(*engine.tasks), engine_(engine), slide_(engine), hints_{GuideButtons(engine), GuideButtons(engine), GuideButtons(engine), GuideButtons(engine)} {
    mover_.services = &engine;
}

void EarlyExtra::beforeFibers() {
    if (hasFocus()) engine_.languageIndicator().nextLanguage();
}

bool EarlyExtra::hasItem(int, int, int) { return true; }
void EarlyExtra::onPageComing(int) {}
void EarlyExtra::onPageShown(int) {}

void EarlyExtra::sound(int number) const {
    if (number != 0) engine_.sound->system().play({.id = number, .mode = -1});
}

int EarlyExtra::percentSeen() {
    const int all = total(), seen = all - unseen();
    if (all == 0) return 0;
    const int percent = seen * 100 / all;
    return seen != 0 && percent == 0 ? 1 : percent;
}

// ---- what every page has

void EarlyExtra::openBase(ImageList& pictures) {
    // (Of the sheet 0xfa24 the exe cuts six pieces here; the pages of this game draw none of them.)
    if (Image* sheet = pictures.open(kBaseSheet)) pictures.track(*sheet);
    if (Image* left = leftArrow_.get()) left->setSource(0.0f, 0.0f, 40.0f, 40.0f), left->setSize(40, 40);
    if (Image* right = rightArrow_.get()) right->setSource(40.0f, 0.0f, 40.0f, 40.0f), right->setSize(40, 40);
    for (size_t i = 0; i < hints_.size(); ++i) {
        GuideButtons& row = hints_[i];
        row.setUp(i % 2 == 0 ? GuideButtons::kLeft : GuideButtons::kRight);
        if (i >= 2) row.place.y.put(real(height) + row.place.y.value());
        row.setColours(0xffbe8214, 0xffa0640a);
        row.setTextColours({0xffffffff, 0xffffffff, 0}, {0x50be8214, 0x50a0640a}, {0x50ffffff, 0x50ffffff, 0});
    }
    if (Image* numbers = pictures.open(kNumbers)) numbers_ = pictures.track(*numbers);
}

void EarlyExtra::setArrows(Image* left, Image* right) {
    int id = kPreviousArrow;
    for (Image* arrow : {left, right}) {
        if (arrow) {
            TouchAreas::Area area;
            area.id = id;
            area.box = [arrow] { return TouchAreas::Box{arrow->placeX(true), arrow->placeY(true), arrow->width, arrow->height}; };
            area.left = area.top = area.right = area.bottom = 40.0f;
            arrows_.add(std::move(area));
        }
        ++id;
    }
}

void EarlyExtra::addMarks() {
    int x = hints_[0].extent() + 8, right = hints_[1].extent() - 8;
    const int least = width - right;
    if (least > x) x = least;
    else right = width - x;
    if ((right - x) / pages_ > kMostMarkWidth) {
        x = (width - pages_ * kMostMarkWidth) / 2;
        right = pages_ * kMostMarkWidth + x;
    }
    stripX_ = x;
    stripWidth_ = right - x;
    for (int i = 0; i < pages_; ++i) {
        marks_.add(kFirstMark + i, {real(stripWidth_ * i / pages_ + stripX_), real(height - 40), real(stripWidth_ / pages_), 70.0f});
    }
    dragBegins_ = false;
    dragged_ = -1;
}

// ---- turning pages

void EarlyExtra::waitForPage() {
    while (mover_.busy()) Fiber::yield();
    page_ = coming_;
    coming_ = -1;
    mover_.fader.put(widthOf(page_));
}

bool EarlyExtra::turn(int by, int number, bool edge) {
    if (pages_ < 2 || (!goesRound_ && page_ == (by > 0 ? pages_ - 1 : 0))) return false;
    sound(number);
    engine_.input->pointers.useFlick();
    mover_.fader.glide(widthOf(page_ + by), kTurnFrames);
    coming_ = (page_ + by + pages_) % pages_;
    const size_t to = static_cast<size_t>(coming_), from = static_cast<size_t>(page_);
    column_[to] = column_[from];
    row_[to] = row_[from];
    if (edge || !hasItem(coming_, column_[from], 0)) column_[to] = by > 0 ? 0 : columns_ - 1;
    // The cell isn't there: the one above it, and then the next column.
    const int first = row_[to];
    while (!hasItem(coming_, column_[to], row_[to])) {
        if (--row_[to] < 0) row_[to] = rows_ - 1;
        if (row_[to] != first) continue;
        column_[to] += by;
        if (column_[to] >= columns_ || column_[to] < 0) {
            column_[to] = by > 0 ? columns_ - 1 : 0;
            break;
        }
    }
    onPageComing(coming_);
    waitForPage();
    onPageShown(page_);
    return true;
}

bool EarlyExtra::nextPage(int number, bool edge) { return turn(1, number, edge); }
bool EarlyExtra::previousPage(int number, bool edge) { return turn(-1, number, edge); }

int EarlyExtra::turnAsked() {
    const Input& input = *engine_.input;
    const auto at = [&](int id) { return input.pointers.down() && arrows_.under(input.pointers, offset()) == id; };
    if (input.keys.isHeld(kForward) || input.pointers.flicksLeft() || at(kNextArrow) || input.mouse.sideWheel < 0) return 1;
    if (input.keys.isHeld(kBackward) || input.pointers.flicksRight() || at(kPreviousArrow) || input.mouse.sideWheel > 0) return -1;
    return 0;
}

// ---- the cursor

void EarlyExtra::lightCursor() { lightSince_ = engine_.clock->counter() + kLightDelay; }

int EarlyExtra::cursorLight() {
    if (!hasFocus()) return 0;
    if (blink_ != 0) return static_cast<int>(real(blink_ & 4) * 0.25f * 127.0f + 128.0f);
    const double since = engine_.clock->counter() - lightSince_;
    if (since < 0.0) return 0xff;
    return static_cast<int>(static_cast<float>(std::cos(since * kPi / 30.0)) * 127.0f + 128.0f);
}

bool EarlyExtra::moveCell() {
    const Keys& keys = engine_.input->keys;
    const auto asked = [&](Key key) { return keys.isRepeated(bit(key)); };
    const size_t p = static_cast<size_t>(page_);
    int& column = column_[p];
    int& row = row_[p];
    if (asked(Key::Up) || asked(Key::Down)) {
        const int by = asked(Key::Up) ? -1 : 1, first = row;
        do {
            row += by;
            if (row < 0) row = rows_ - 1;
            if (row >= rows_) row = 0;
        } while (row != first && !hasItem(page_, column, row));
        if (row != first) {
            lightCursor();
            sound(kMoveSound);
        }
        engine_.input->hideCursor();
        return true;
    }
    if (!asked(Key::Left) && !asked(Key::Right)) return false;
    engine_.input->hideCursor();
    const int by = asked(Key::Left) ? -1 : 1;
    const int fromColumn = column, fromRow = row;
    column += by;
    if (column < 0 || column >= columns_) {
        if (pages_ > 1 && !staysOnPage_) {
            if (goesRound_ && page_ == (by > 0 ? pages_ - 1 : 0)) {
                column = fromColumn;
                return true;
            }
            column = 0;
            if (turn(by, kMoveSound, by < 0)) lightCursor();
            return true;
        }
        column = by > 0 ? 0 : columns_ - 1;
    }
    const int start = column;
    while (!hasItem(page_, column, row)) {
        // (Two rows too far down, as the exe has it: nothing is there, either.)
        if (--row < 0) row = rows_ + 1;
        if (row != fromRow) continue;
        column += by;
        if (column == start) break;
        if (column >= columns_ && !staysOnPage_) {
            column = start;
            break;
        }
        if (column < 0) column = columns_ - 1;
        if (column >= columns_) column = 0;
    }
    if (column == fromColumn && row == fromRow) {
        if (!staysOnPage_) turn(by, 0, true);
        return true;
    }
    lightCursor();
    sound(kMoveSound);
    return true;
}

int EarlyExtra::hover(TouchAreas& areas, bool byRow, bool tapSounds) {
    Input& input = *engine_.input;
    int found = -1;
    const auto cell = [&](int id, int& column, int& row) {
        column = byRow ? id % columns_ : id / rows_;
        row = byRow ? id / columns_ : id % rows_;
    };
    const auto isOn = [&](int column, int row) { return column == column_[static_cast<size_t>(page_)] && row == row_[static_cast<size_t>(page_)]; };
    const auto put = [&](int column, int row) { column_[static_cast<size_t>(page_)] = column, row_[static_cast<size_t>(page_)] = row; };
    int column = 0, row = 0;
    if (input.mouse.moved && !input.mouse.ignorePosition && !input.keys.isHeld(bit(Key::Tab)) && hasFocus()) {
        found = areas.underMouse(input, {}, offset());
        if (found >= 0 && found < columns_ * rows_) {
            cell(found, column, row);
            if (!hasItem(page_, column, row)) {
                found = -1;
            } else if (!isOn(column, row)) {
                put(column, row);
                lightCursor();
            }
        }
    }
    const Pointers& pointers = input.pointers;
    const bool steady = pointers[0].steady && !pointers[0].used;
    if (!pointers.tapped() && !pointers.anyPress() && !steady) return found;
    if (pointers.earlyFlickX() != 0.0f || pointers.earlyFlickY() != 0.0f) return found;
    found = areas.under(pointers, offset());
    if (found < 0 || found >= columns_ * rows_) return found;
    cell(found, column, row);
    if (!hasItem(page_, column, row)) return -1;
    if (!isOn(column, row)) {
        put(column, row);
        if (!pointers.tapped() || tapSounds) sound(kMoveSound);
    }
    lightCursor();
    return found;
}

// ---- the strip of page numbers

bool EarlyExtra::dragStrip(bool moves) {
    Input& input = *engine_.input;
    Pointers& pointers = input.pointers;
    if (!pointers.down()) {
        if (dragged_ >= 0) {
            const float to = widthOf(page_);
            if (mover_.busy() || mover_.value() != to) {
                const int frames = static_cast<int>(std::fabs(to - mover_.value()) * 12.0f) / width;
                mover_.fader.glide(to, std::min(frames, kSettleFrames));
            }
            lightSince_ = engine_.clock->counter() - 30.0;
            coming_ = page_;
            onPageComing(page_);
            coming_ = -1;
            onPageShown(page_);
        }
        dragged_ = -1;
    } else if (!input.keys.isHeld(kForward) && !input.keys.isHeld(kBackward)) {
        const int under = marks_.under(pointers, offset());
        if (under >= kFirstMark && marks_.at(pointers[0].start, offset()) >= kFirstMark) {
            dragged_ = under;
            if (pointers.pressed()) {
                dragBegins_ = true;
                dragFrom_ = under - kFirstMark;
            }
            pointers[0].usedTap = true;
            pointers.useFlick();
        }
    }

    if (dragged_ >= 0) {
        const float along = pointers.down() ? pointers[0].drag.x : 0.0f;
        const float wanted = std::min(std::max(real(width) * along / real(stripWidth_) * real(pages_) + widthOf(dragFrom_), 0.0f), widthOf(pages_ - 1));
        const int to = std::min(static_cast<int>(wanted / real(width) + 0.5f), pages_ - 1);
        if (!dragBegins_) {
            if (!mover_.busy()) mover_.fader.put(wanted);
        } else {
            if (mover_.value() != wanted) mover_.fader.glide(wanted, kSettleFrames, 2);
            dragBegins_ = false;
        }
        onPageComing(page_ - 1);
        onPageComing(page_ + 1);
        if (to != page_) {
            sound(kPageSound);
            if (moves) {
                const size_t from = static_cast<size_t>(page_), at = static_cast<size_t>(to);
                const bool there = hasItem(to, column_[from], row_[from]);
                column_[at] = there ? column_[from] : 0;
                row_[at] = there ? row_[from] : 0;
            }
            page_ = to;
            onPageComing(page_);
            onPageShown(page_);
        }
        arrowsSince_ = engine_.clock->counter();
        return true;
    }

    int digit = input.keys.digitPressed() - 1;
    if (digit == -1) digit = 9;
    if (digit < 0 || digit >= pages_) return false;
    coming_ = digit;
    if (digit == page_) return false;
    sound(kPageSound);
    const size_t to = static_cast<size_t>(digit);
    column_[to] = 0;
    row_[to] = row_[static_cast<size_t>(page_)];
    page_ = digit;
    if (moves) {
        const int first = row_[to];
        while (!hasItem(digit, column_[to], row_[to])) {
            if (--row_[to] < 0) row_[to] = rows_ - 1;
            if (row_[to] == first && ++column_[to] >= columns_) {
                column_[to] = columns_ - 1;
                break;
            }
        }
    }
    mover_.fader.glide(widthOf(page_), kTurnFrames);
    waitForPage();
    onPageComing(page_);
    onPageShown(page_);
    return true;
}

// ---- drawing

void EarlyExtra::drawDigit(Image* digits, int x, int y, int height, int digit) {
    if (!digits) return;
    const float u = digits->sourceX, v = digits->sourceY;
    digits->setSource(u, real(height * digit) + v, real(static_cast<int>(digits->width)), real(height));
    digits->setSize(static_cast<int>(digits->width), height);
    digits->setPlace(x, y);
    digits->drawPlain(0xff);
    digits->sourceX = u;
    digits->sourceY = v;
}

void EarlyExtra::drawPercent(Image* digits) {
    const int percent = percentSeen();
    drawDigit(digits, 0x4a9, 0x1e, 0x2c, percent % 10);
    if (percent > 9) drawDigit(digits, 0x488, 0x1e, 0x2c, percent / 10 % 10);
    if (percent > 99) drawDigit(digits, 0x46c, 0x1e, 0x2c, percent / 100 % 10);
}

void EarlyExtra::drawArrows(int y, int page, int pages, bool round) {
    if (!startedWithParents()) return;  // 0x4388f0
    const float sway = static_cast<float>(std::cos((engine_.clock->counter() - arrowsSince_) * kPi / 20.0)) * 4.0f;
    if (Image* left = leftArrow_.get(); left && (round || page > 0)) {
        left->setPlace(sway + 2.0f, real(y));
        left->drawPlain(0xff);
    }
    if (Image* right = rightArrow_.get(); right && (round || page < pages - 1)) {
        right->setPlace(real(width - 0x2a) - sway, real(y));
        right->drawPlain(0xff);
    }
}

void EarlyExtra::drawGlowingArrows(int y) {
    if (!startedWithParents()) return;
    const int alpha = static_cast<int>(static_cast<float>(std::cos((engine_.clock->counter() - arrowsSince_) * kPi / 30.0)) * 127.0f + 128.0f);
    if (Image* left = leftArrow_.get()) {
        left->setPlace(0, y);
        left->drawPlain(alpha);
    }
    if (Image* right = rightArrow_.get()) {
        right->setPlace(width - 0x28, y);
        right->drawPlain(alpha);
    }
}

void EarlyExtra::drawStrip(int bottom, uint32_t colour, const Label& label) {
    int least = hints_[0].extent() + 8, right = hints_[1].extent() - 8;
    if (width - right > least) least = width - right;
    else right = width - least;
    int x = least + 2, along = right - least - 4;
    if (along / pages_ > kMostMarkWidth) {
        along = pages_ * kMostMarkWidth;
        x = (width - along) / 2;
    }
    const int shown = page_ > pages_ - 1 ? 0 : page_ < 0 ? page_ + pages_ : page_;
    const int top = bottom - 0x1a, step = along / pages_;
    Canvas& canvas = *engine_.canvas;
    canvas.fillRectAtTask(real(x - 2), real(top - 1), real(along + 4), 28.0f, 0x64ffffff, kModeNormal);
    canvas.fillRectAtTask(real(x - 2), real(top - 1), real(along + 4), real(height - top), std::array<uint32_t, 4>{0xffffffff, 0xffffffff, 0x64ffffff, 0x64ffffff}, kModeNormal);
    int at = shown * along / pages_ + x;
    if (dragged_ >= 0) at = static_cast<int>(mover_.value() * real(along) / real(pages_ * width) + real(x));
    canvas.clipRect(x + 1, top, along - 2, 28);
    for (const auto& [style, ink] : {std::pair<int, uint32_t>{1, colour}, {2, 0xb4ffffff}}) {
        engine_.parts->earlyFrame(Parts::EarlyFrame::Round4, style, real(at + 3), real(top + 3), step - 6, 0x13, {ink, ink, ink, ink});
    }
    canvas.clipRect(0, 0, 0, 0);
    const int now = static_cast<int>(real(at - x) / real(step) + 0.5f);
    for (int i = 0; label && i < pages_; ++i) label(i * along / pages_ + x, top + 2, step, i, now);
    Image* const numbers = label ? nullptr : numbers_.get();
    for (int i = 0; numbers && i < pages_; ++i) {
        numbers->setPart(real(i * along / pages_ + x - 16) + real(step) * 0.5f, real(top + 2), 0.0f, real((i + 1) * 0x18), 0x20, 0x18);
        const uint32_t ink = i == now ? 0xffffffff : colour;
        numbers->color = {ink, ink, ink, ink};
        numbers->drawPlain(0xff);
    }
}

void EarlyExtra::drawHints() {
    hints_[0].draw(0xff);
    hints_[1].draw(0xff);
}

}  // namespace nyan::luca

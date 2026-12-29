// The menu of Little Busters! batting practice: litbus_practice_menu.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/litbus_practice_menu.hpp"

#include <cmath>

namespace nyan::luca::practice {

Menu::Menu(const ExeImage& exe) {
    for (uint32_t i = 0; i < rows_.size(); ++i) {
        rows_[i] = exe.i32(0x76a0d0 + 4 * i);
        figures_[i] = exe.i32(0x76a110 + 4 * i);
    }
}

void Menu::reset() {
    second = false;
    marks = {};
    marks[kFree] = 1;  // 0x595e00
}

void Menu::dim(const Field& field) {
    for (size_t i = 0; i < figures_.size(); ++i)
        if (const int f = figures_[i]; field.ending == 2 && (f == 13 || f == -1 || (f >= 0 && f < kFigures && field.figures[static_cast<size_t>(f)].present))) marks[i] = 4;
    if (field.flag90) marks[kHold] = 4;
    if (field.flag91) marks[kEnd] = 4;
}

// 0x597480
void Menu::left(const There& there) {
    do {
        if (current == -1 || current == 0 || current == kRow) current = kEnd;
        else if (current == kHold) current = second ? kRow * 2 - 1 : kRow - 1;
        else --current;
        if (there(current) || (0 < current && there(current - 1))) continue;
        if (current < kRow) {
            if (there(current + kRow)) current += kRow;
        } else if (there(current - kRow)) {
            current -= kRow;
        }
    } while (!there(current));
}

// 0x5975a0
void Menu::right(const There& there) {
    do {
        if (current == -1 || current == kEnd) current = second ? kRow : 0;
        else if (current == kRow - 1 || current == kRow * 2 - 1) current = kHold;
        else ++current;
        if (there(current) || (current < kHold && there(current + 1))) continue;
        if (current < kRow) {
            if (there(current + kRow)) current += kRow;
        } else if (there(current - kRow)) {
            current -= kRow;
        }
    } while (!there(current));
}

// 0x5976b0
bool Menu::upOrDown(const There& there) {
    if (kHold <= current) return false;
    do {
        current += current < kRow ? kRow : -kRow;
        second = !second;
    } while (!there(current));
    return true;
}

bool Menu::choose(Field& field) {
    for (int& mark : marks)
        if (mark == 1) mark = 0;
    marks[static_cast<size_t>(current)] = 1;
    if (current == kFree) {
        field.ownCamera = false;
        return false;
    }
    // Field::target, by the jump table behind 0x5979ff.
    static constexpr std::array<int, kFree> kTargets{10, 11, 12, 14, 13, 15, 22, 16, 19, 17, 18, 4, 21};
    field.target = kTargets[static_cast<size_t>(current)];
    field.ownCamera = true;
    field.cameraCount = field.cameraLength;
    return true;
}

// 0x59a170 on
Menu::Look Menu::look(int button, const Field& field) const {
    Look look;
    if (button >= kHold) {
        const bool off = button == kHold ? field.flag90 : field.flag91;
        look.shown = true;
        look.active = !off;
        look.plain = {off ? 0x100 : 0, button == kEnd ? 0x40 : field.held ? 0x80 : 0};
        look.lit = {0x80, look.plain.v};
        return look;
    }
    const auto i = static_cast<size_t>(button);
    const int figure = figures_[i], v = rows_[i] * 0x40;
    look.plain = {0, v};
    look.lit = {0x40, v};
    look.shown = (field.ending == 0 || field.ending == 2) &&
                 (figure == 13 || figure == -1 || (figure >= 0 && figure < kFigures && field.figures[static_cast<size_t>(figure)].present));
    if (!look.shown) return look;
    if (field.flag9b && marks[i] == 1) (button == current ? look.lit : look.plain).u = 0x80;
    if (!field.flag9b || field.ending == 2 || (button == kDisc && !field.discShown)) look.plain.u = 0xc0;
    if (figure == 8 && field.flag92) {
        look.plain.v += 3 * 0x40;
        look.lit = {0x40, look.plain.v};
    }
    look.active = field.flag9b && field.ending == 0 && (button != kDisc || field.discShown);
    return look;
}

int Menu::glow(int since, int left) {
    if (left != 0) return static_cast<int>(static_cast<float>(left & 4) * 0.25f * 127.0f + 128.0f);
    if (since < 0) return 255;
    return static_cast<int>(static_cast<float>(std::cos(static_cast<double>((static_cast<float>(since) * 3.14159274f) / 30.0f))) * 127.0f + 128.0f);
}

}  // namespace nyan::luca::practice

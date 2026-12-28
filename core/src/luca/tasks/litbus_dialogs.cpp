// What Little Busters! English Edition tells and asks inside the story: tasks/litbus_dialogs.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_dialogs.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr int kMiddle = Image::kMiddle;
constexpr uint32_t kBlack = 0;
constexpr float kPi = std::numbers::pi_v<float>;

constexpr int kVarAnswer = 0x1771, kVarMonth = 0x1772, kVarDay = 0x1773, kVarWeekday = 0x1774;

}  // namespace

// ---- cCalender

LitbusCalender::LitbusCalender(Engine& engine) : LitbusEffect(engine), list_(engine) {
    rule(TaskRule::Selection) = true;
    black_.skips = true;
}

void LitbusCalender::startFromScript(ScriptVm& script) {
    if (jumping()) return;
    hurry_ = this->script().marks.runMode != 0;
    script.running = false;
    if (!startedWithParents()) start();
}

void LitbusCalender::listFiles(FileList& list) {
    for (const int id : {0x6507, 0x6508, 0x6509}) list.add(FileKind::Images, id);
}

void LitbusCalender::wait(int frames) {
    for (int left = frames - 1; left >= 0; --left) {
        if (focused() && goOnPressed()) break;
        if (hurried()) {
            left -= 20;
            for (const std::unique_ptr<DrawNode>& node : list_.nodes())
                if (Image* const image = node->image()) image->alpha.finishWhole();
            date_->finishMove();
        }
        Fiber::yield();
    }
}

void LitbusCalender::main() {
    Image& month = open(list_, 0x6507);
    Image& week = open(list_, 0x6508);
    Image& date = open(list_, 0x6509);
    date_ = &date;
    // A sheet of seven rows, and one of eighteen: the days the story has, and one more at its end.
    const int weekHeight = week.canvasHeight() / 7, dateHeight = date.canvasHeight() / 18;
    month.setPlace(0, 0);
    showAs(month, 36, 0, 0);
    week.setSource(0.0f, static_cast<float>(variable(kVarWeekday) * weekHeight), static_cast<float>(week.canvasWidth()),
                   static_cast<float>(weekHeight));
    week.setPlace(36, engine_.height - weekHeight);
    showAs(week, 36, 0, 0);
    int row = variable(kVarDay) - 13;
    if (variable(kVarMonth) == 10 && variable(kVarDay) == 23) row = 17;
    showAs(date, 36, 0, 0);
    date.setSource(0.0f, static_cast<float>(row * dateHeight), static_cast<float>(date.canvasWidth()), static_cast<float>(dateHeight));
    date.setPlace(394, 664 - dateHeight);
    slideX(date, 266, 36);
    wait(36);
    if (hurry_) script().setRunMode(RunMarks::kNone);
    wait(180);
    black_.put(255);
    black_.rise(goOnPressed() ? 20 : 60);
    while (changes(black_) && !cut()) Fiber::yield();
    engine_.screen().showPicture(65001, 0);
    goOn();
}

void LitbusCalender::draw(DrawStep step) {
    if (step != DrawStep::Scene) return;
    list_.draw();
    plate(kBlack, valueOf(black_));
}

bool LitbusCalender::rebuild() {
    end();
    return false;
}

// ---- cMeigen

LitbusMeigen::LitbusMeigen(Engine& engine) : LitbusEffect(engine), list_(engine) { black_.skips = true; }

void LitbusMeigen::startFromScript(ScriptVm& script) {
    const int which = script.asContext()->operands().i16();
    if (jumping()) return;
    which_ = which;
    if (!startedWithParents()) start();
}

void LitbusMeigen::listFiles(FileList& list) {
    for (const int id : {0x6279, 0x627a, 0x627b + which_ * 2}) list.add(FileKind::Images, id);
    list.add(FileKind::Effects, 0x312e5);
}

void LitbusMeigen::onStart() {
    if (!jumping()) engine_.scriptSounds().stopMusic(0, false);
    script().context().sounds.music.id = 0;
    time_ = 0;
    drawn_ = false;
    hold();
}

void LitbusMeigen::finishAll() {
    ground_->alpha.finishWhole();
    words_->alpha.delay = 0.0f;
    words_->alpha.finishWhole();
    light_->finishMove();
}

void LitbusMeigen::main() {
    ground_ = &open(list_, 0x6279);
    words_ = &open(list_, 0x627b + which_ * 2);
    light_ = &open(list_, 0x627a);
    drawn_ = true;
    if (hurried()) {
        showAs(*ground_, 0, 0, 0);
    } else {
        ground_->wait = 30;
        showAs(*ground_, 90, 0, 0);
    }
    ground_->setPlace(0, kMiddle);
    if (!jumping()) {
        ScriptSounds::Effect effect;
        effect.channel = 0;
        effect.id = 0x312e5;
        engine_.scriptSounds().playEffect(effect);
    }
    bool quick = false;
    for (; ground_->fades(); Fiber::yield()) {
        if (!asked() && !cut()) continue;
        ground_->alpha.finishWhole();
        quick = true;
        break;
    }
    showAs(*words_, 225, 0, 0);
    words_->alpha.delay = 95.0f;
    words_->setPlace(0, kMiddle);
    showAs(*light_, 0, 0, 0);
    light_->setPlace(-static_cast<int>(light_->width), kMiddle);
    slideX(*light_, engine_.width, 360);
    light_->params.mode = kModeAdd;
    time_ = 0;
    if (quick || script().marks.runMode != 0 || script().marks.emptyTexts != 0) {
        finishAll();
        Fiber::yield();
        clearHurry();
    }
    bool toBlack = true;
    for (;; Fiber::yield()) {
        if (time_ >= 300 && time_ < 360) ground_->setAlpha((300 - time_) * 128 / 60 + 255);
        if (focused()) {
            if (asked()) {
                finishAll();
                break;
            }
            if (hurried()) {
                finishAll();
                engine_.scriptSounds().stopEffect(0, 0, 0);
                engine_.scriptSounds().stopEffect(1, 0, 0);
                toBlack = false;
                break;
            }
        }
        time_ += frameStep();
        if (time_ < 720) continue;
        ground_->setAlpha(127);
        break;
    }
    if (toBlack) {
        black_.put(255);
        black_.rise(60);
    }
    while (changes(black_) && !hurried()) Fiber::yield();
    engine_.scriptSounds().stopEffect(0, 20, 0);
    goOn();
}

void LitbusMeigen::draw(DrawStep step) {
    if (step != DrawStep::Scene || !drawn_) return;
    if (isThere(*ground_)) {
        // It drifts to the left all the time, by the frame.
        const float x = ground_->place[0].x.value() - static_cast<float>(engine_.width) * 0.2f / 961.0f;
        ground_->place[0].x.put(x);
    }
    list_.draw();
    const int bar = (engine_.height - static_cast<int>(ground_->height)) / 2;
    engine_.canvas->fillRect(0.0f, 0.0f, static_cast<float>(engine_.width), static_cast<float>(bar), 0xff000000u, kModeNormal);
    engine_.canvas->fillRect(0.0f, static_cast<float>(engine_.height - bar), static_cast<float>(engine_.width), static_cast<float>(bar),
                             0xff000000u, kModeNormal);
    plate(kBlack, valueOf(black_));
}

bool LitbusMeigen::rebuild() {
    end();
    return false;
}

// ---- cInfoSelect

LitbusInfoSelect::LitbusInfoSelect(Engine& engine) : LitbusEffect(engine), list_(engine), litList_(engine) {}

void LitbusInfoSelect::startFromScript(ScriptVm& script) {
    kind_ = script.asContext()->operands().i16();
    current_ = kind_ == 3 ? 1 : 0;
    // (0x490df0 and the title of the scene for a save, 0x769600, belong to the scenario's history.)
    if (!startedWithParents()) start();
    hold();
}

void LitbusInfoSelect::listFiles(FileList& list) {
    list.add(FileKind::Images, kind_ * 2 + 0x6253);
    if (kind_ <= 2) list.add(FileKind::Images, 0x625f);
    if (kind_ == 3) list.add(FileKind::Images, 0x6265);
    if (kind_ == 3) list.add(FileKind::Images, 0x6266);
    if (kind_ <= 3) list.add(FileKind::Images, 0x6260);
    if (kind_ == 4) list.add(FileKind::Images, 0x6261);
    if (kind_ == 4) list.add(FileKind::Images, 0x6263);
}

void LitbusInfoSelect::onStart() {
    pressedOn_ = false;
    ground_ = nullptr;
    count_ = 0;
    rule(TaskRule::NoSkipMode) = true;
}

// Each button's picture has two halves: as it is, and lit.
void LitbusInfoSelect::makeButtons() {
    const auto pictures = [this]() -> std::array<int, 3> {
        if (kind_ == 3) return {0x6265, 0x6266, 0x6260};
        if (kind_ == 4) return {0x6261, 0x6263, 0};
        return {0x625f, 0x6260, 0};
    }();
    count_ = kind_ == 3 ? 3 : 2;
    const int left = static_cast<int>(ground_->place[0].x.value()), top = static_cast<int>(ground_->place[0].y.value());
    for (int i = 0; i < count_; ++i) {
        const size_t n = static_cast<size_t>(i);
        Image& sheet = open(list_, pictures[n]);
        const int w = sheet.canvasWidth(), h = sheet.canvasHeight() / 2;
        int x, y;
        if (count_ == 3) {
            x = left + 320 - 194 + i * 132;
            y = top + 144;
            areas_[n] = {x, y - 20, 128, 88};
        } else {
            x = i == 0 ? left + 316 - 16 - 128 : left + 316 + 8;
            y = top + 136;
            areas_[n] = {i == 0 ? left + 316 - 16 - 150 : left + 316 + 8, y - 20, 150, 80};
        }
        const auto part = [&](ImageList& list, int row) {
            Image& image = list.add(sheet);
            image.setSource(0.0f, static_cast<float>(row * h), static_cast<float>(w), static_cast<float>(h));
            image.setPlace(x, y);
            return &image;
        };
        buttons_[n] = part(list_, 0);
        lit_[n] = part(litList_, 1);
        showAs(*buttons_[n], 12, 0, 0);
        showAs(*lit_[n], 0, 0, 0);
    }
}

int LitbusInfoSelect::areaAt(float x, float y) const {
    for (int i = 0; i < count_; ++i) {
        const Area& a = areas_[static_cast<size_t>(i)];
        if (x >= static_cast<float>(a.x) && x < static_cast<float>(a.x + a.w) && y >= static_cast<float>(a.y) && y < static_cast<float>(a.y + a.h))
            return i;
    }
    return -1;
}

void LitbusInfoSelect::choose(int which, bool sounds) {
    if (which == current_) return;
    current_ = which;
    since_ = clock() + 15;
    if (sounds) playSystemSound(3);
    setVariable(kVarAnswer, current_);
}

bool LitbusInfoSelect::chosen() {
    if (jumping()) return true;
    if (!focused()) return false;
    const Keys& keys = engine_.input->keys;
    const Pointer& pointer = engine_.input->pointers[0];
    if (pointer.pressed) pressedOn_ = areaAt(pointer.position.x, pointer.position.y) >= 0;
    if (tapped()) {
        const int under = areaAt(pointer.tapPlace.x, pointer.tapPlace.y);
        if (under >= 0) {
            choose(under, false);
            return true;
        }
    }
    if (engine_.input->mouse.moved) {
        if (const int under = areaAt(engine_.input->mouse.x, engine_.input->mouse.y); under >= 0) choose(under, true);
    }
    if (pressedOn_ && pointer.down) {
        if (const int under = areaAt(pointer.position.x, pointer.position.y); under >= 0) choose(under, false);
    } else if (!pointer.down) {
        pressedOn_ = false;
    }
    if (keys.leftRepeated()) choose((current_ + count_ - 1) % count_, true);
    else if (keys.rightRepeated()) choose((current_ + 1) % count_, true);
    if (keys.isPressed(Action::NextWholeMessage)) {
        script().setRunMode(RunMarks::kNextWhole);
        return true;
    }
    return keys.isPressed(bit(Key::Decide));
}

void LitbusInfoSelect::main() {
    followSkipping(list_);
    ground_ = &open(list_, kind_ * 2 + 0x6253);
    showAs(*ground_, 12, 0, 0);
    ground_->setPlace(kMiddle, (windowTop() - ground_->canvasHeight()) / 2);
    ground_->place[0].x.put(ground_->place[0].x.value() + 2.0f);
    makeButtons();
    since_ = clock() + 15;
    setVariable(kVarAnswer, current_);
    clearMarks();
    engine_.messageWin().close(-1, false);
    while (!chosen()) Fiber::yield();
    step = 1;
    since_ = clock();
    if (!jumping()) playSystemSound(4);
    do {
        Fiber::yield();
        rule(TaskRule::NoSkipMode) = false;
        if (hurried()) since_ -= frameStep() * 2;
    } while (clock() - since_ < 30 && !jumping());
    for (int i = 0; i < count_; ++i) lit_[static_cast<size_t>(i)]->fadeOut(0);
    fadeOutAll(list_, 30);
    step = 2;
    while (stillMoves(list_) && !hurried() && !jumping()) {
        if (focused()) wholeKey();
        Fiber::yield();
    }
    goOn();
}

int LitbusInfoSelect::glow(float angle) const {
    const int alpha = std::clamp(static_cast<int>(ground_->alpha.value()), 0, 255);
    if (clock() < since_) return alpha;
    return static_cast<int>(std::cos(static_cast<float>(clock() - since_) * angle) * 127.0f + 128.0f) * alpha / 255;
}

void LitbusInfoSelect::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !ground_ || count_ == 0) return;
    list_.draw();
    if (!focused() || step > 1) return;
    Image* const lit = lit_[static_cast<size_t>(current_)];
    if (lit) lit->draw(glow(step == 0 ? kPi / 15.0f : kPi * 0.5f));
}

// ---- cPopup

namespace {

constexpr uint32_t kFormGotItem = 0x7a19f4, kFormGotItemEnglish = 0x7a1a10;
constexpr uint32_t kFormGotTitle = 0x7a1a2c, kFormGotTitleEnglish = 0x7a1a4c;
constexpr uint32_t kProvisional = 0x7a1a84;
constexpr uint32_t kFormGaveBack = 0x7a1aa0, kFormGaveBackEnglish = 0x7a1ae8;
constexpr uint32_t kFormProvisional = 0x7a1b94, kFormProvisionalEnglish = 0x7a1bc8;
constexpr uint32_t kPeople = 0x769770, kColours = 0x7a5a98;  // names by person and language; "write in this colour"

constexpr int kVarTitle = 0x1f51, kVarSecondTitle = 0x1f60;
constexpr int kProvisionalTitle = 0x2d1;
constexpr int kComes = 40;      // frames
constexpr int kReadTime = 4000;

}  // namespace

LitbusPopup::LitbusPopup(Engine& engine) : LitbusEffect(engine), letters_(engine), texts_{Text(engine), Text(engine)} { usesPhases = true; }

const LitbusNames* LitbusPopup::names() const {
    for (const Task* task : engine_.tasks->all())
        if (const auto* names = dynamic_cast<const LitbusNames*>(task)) return names;
    return nullptr;
}

std::u16string LitbusPopup::wide(uint32_t address) const { return utf8ToUtf16(engine_.exe->wideString(address)); }

std::u16string LitbusPopup::textAt(uint32_t table, int index) const {
    return wide(engine_.exe->u32(table + 4 * static_cast<uint32_t>(index)));
}

// 0x55a3b0: every form has nothing but "%s".
std::u16string LitbusPopup::filled(std::u16string_view form, std::initializer_list<std::u16string> values) const {
    std::u16string out(form);
    size_t at = 0;
    for (const std::u16string& value : values) {
        at = out.find(u"%s", at);
        if (at == std::u16string::npos) break;
        out.replace(at, 2, value);
        at += value.size();
    }
    return out;
}

void LitbusPopup::write(const Words& words) {
    if (letters_.stateNow() == -1)
        if (const std::optional<int> id = engine_.files->find(FileKind::Images, "PARTS/EXTFONT01")) letters_.open(*id);
    for (size_t i = 0; i < texts_.size(); ++i) {
        Text& text = texts_[i];
        text.create(768, 4, 400);
        text.setShadow(0, 0, 0);
        text.baseSize = i == 0 ? 32 : 28;
        TextIcons& icons = text.icons[0];  // 0x47cd50
        icons.loaded = letters_.stateNow() != -1;
        icons.picture = letters_.textures[0].texture();
        icons.first = 0;
        icons.width = icons.height = 18;
        icons.count = icons.loaded ? static_cast<int16_t>(letters_.canvasWidth() / 18) : int16_t{0};
        icons.outlined = 1;
        text.setText(words[i], -1);
    }
}

void LitbusPopup::tell(int sound, const Words& words, bool goesOn, int ms) {
    goesOn_ = goesOn;
    if (jumping()) return;  // (0x559900: its files count as asked for)
    sound_ = sound;
    stay_ = ms == 0 ? Stay::UntilRead : Stay::ForTime;
    time_ = ms == 0 ? kReadTime : ms;
    write(words);
    if (startedWithParents()) {
        since_ = milliseconds();
        step = 1;
    } else {
        requestFiles();
        start();
    }
    hold();
}

void LitbusPopup::startFromScript(ScriptVm& script) {
    if (jumping()) return;
    clearHurry();
    OperandReader& operands = script.asContext()->operands();
    const int kind = operands.i16(), sound = operands.i16();
    script.running = false;
    const auto words = [&] {
        Words two;
        for (std::u16string& each : two) each = operands.utf16Text().str();
        return two;
    };
    const auto person = [&](int who, size_t language) { return textAt(kPeople, who * 2 + static_cast<int>(language)); };
    const auto item = [&](int which, int language) {
        const LitbusNames* const all = names();
        return all ? std::pair(textAt(kColours, all->itemColour(which)), all->itemName(which, language)) : std::pair<std::u16string, std::u16string>{};
    };
    const auto title = [&](int who, int language) {
        const LitbusNames* const all = names();
        return all ? all->titleOf(who, language) : std::u16string();
    };
    Words told;
    switch (kind) {
        case 0: tell(sound, words(), false, 0); break;
        case 1: {
            const int who = variable(operands.i16()), what = variable(operands.i16()) & 0xff;
            const Words before = words(), after = words();
            for (size_t l = 0; l < 2; ++l) {
                const auto [colour, name] = item(what, static_cast<int>(l));
                told[l] = filled(wide(l == 0 ? kFormGotItem : kFormGotItemEnglish), {person(who, l), before[l], colour, name, after[l]});
            }
            tell(sound, told, false, 0);
            break;
        }
        case 2: {
            const int who = variable(operands.i16());
            for (size_t l = 0; l < 2; ++l)
                told[l] = filled(wide(l == 0 ? kFormGotTitle : kFormGotTitleEnglish), {person(who, l), title(who, static_cast<int>(l))});
            tell(sound, told, true, 0);
            break;
        }
        case 3: {
            const int who = variable(operands.i16());
            const std::u16string old = title(who, 0);
            if (old != wide(kProvisional)) {
                for (size_t l = 0; l < 2; ++l) {
                    if (old.empty()) told[l] = filled(wide(l == 0 ? kFormProvisional : kFormProvisionalEnglish), {person(who, l)});
                    else told[l] = filled(wide(l == 0 ? kFormGaveBack : kFormGaveBackEnglish), {person(who, l), title(who, static_cast<int>(l))});
                }
                tell(sound, told, false, 0);
            }
            setVariable(who + kVarTitle, kProvisionalTitle);
            setVariable(who + kVarSecondTitle, -1);
            break;
        }
        case 4: {
            const Words two = words();
            tell(sound, two, true, operands.i16());
            break;
        }
        case 5: {
            if (startedWithParents() && step == 0) return script.repeat();
            if (startedWithParents()) write(words());
            break;
        }
        case 6: {
            const int what = variable(operands.i16()) & 0xff;
            const Words forms = words();
            for (size_t l = 0; l < 2; ++l) {
                const auto [colour, name] = item(what, static_cast<int>(l));
                told[l] = filled(forms[l], {colour, name});
            }
            tell(sound, told, false, 0);
            break;
        }
        case -1:
            if (startedWithParents()) script.repeat();
            break;
        default: break;
    }
}

void LitbusPopup::listFiles(FileList& list) {
    if (sound_ >= 1 && sound_ <= 4) list.add(FileKind::Effects, 0x312e0 + sound_);
}

void LitbusPopup::onStart() {
    there_.put(255);
    left_ = kComes;
    takesInput = true;
    engine_.tasks->findActive();
}

void LitbusPopup::musicTo(float volume, int frames) { script().context().sounds.music.volume.fadeTo(volume, frames); }

void LitbusPopup::stopSound() {
    if (channel_ >= 0) engine_.scriptSounds().stopEffect(channel_, 0, 0);
    channel_ = -1;
}

bool LitbusPopup::onOpen() {
    if (sound_ != 0) {
        music_ = script().context().sounds.music.volume.value;
        musicTo(72.0f / 255.0f, 36);
    }
    there_.rise(left_);
    if (sound_ >= 1 && sound_ <= 4 && !jumping()) {
        ScriptSounds::Effect effect;
        effect.id = 0x312e0 + sound_;
        channel_ = engine_.scriptSounds().playEffect(effect);
    }
    if (goesOn_) goOn();
    return Task::onOpen();
}

bool LitbusPopup::onContinue() {
    const Keys& keys = engine_.input->keys;
    if (stay_ == Stay::UntilRead && hasFocus() && goesOn_ && (keys.isPressed(Action::GoOn) || hurried())) {
        end();
        return true;
    }
    if (step == 2) {
        if (stateOf(there_) == Fader<int>::Falling && !hurried()) return true;
        if (hurried()) stopSound();
        if (sound_ != 0) musicTo(music_, 0);
        return Task::onContinue();
    }
    if (!hasFocus() || step > 2) return true;
    if (step == 0) {
        wholeKey();
        if (left_ > 0 && !hurried()) {
            left_ -= frameStep();
            return true;
        }
        left_ = 0;
        there_.rise(0);
        ++step;
        since_ = milliseconds();
        script().setRunMode(RunMarks::kNone);
        if (stay_ == Stay::Open) {
            goOn();
            step = 3;
        }
        return true;
    }
    languageKey();
    if (stay_ == Stay::UntilRead) {
        wholeKey();
        if (milliseconds() - since_ < kReadTime && !goOnPressed() && !hurried()) return true;
        there_.fall(30);
        if (sound_ != 0) musicTo(music_, 30);
        ++step;
        return true;
    }
    if (milliseconds() - since_ < time_ && !hurried()) return true;
    if (hurried()) stopSound();
    step = 3;
    goOn();
    return true;
}

bool LitbusPopup::onClose() {
    if (!goesOn_) goOn();
    goesOn_ = false;
    if (sound_ != 0) musicTo(1.0f, 0);
    return Task::onClose();
}

void LitbusPopup::onEnd() {
    goesOn_ = false;
    left_ = 0;
    if (sound_ != 0) musicTo(1.0f, 0);
}

void LitbusPopup::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    Text& text = texts_[english() ? 1 : 0];
    // It comes up from 40 pixels below.
    const float away = 1.0f - std::fabs(std::sin(static_cast<float>(kComes - left_) * kPi / 80.0f));
    const int high = text.textHeight();
    text.y = (windowTop() - high) / 2 + static_cast<int>(away * 40.0f);
    text.x = (engine_.width - text.widest) / 2;
    const int alpha = valueOf(there_);
    if (alpha == 0) return;
    const uint32_t colour = static_cast<uint32_t>(std::min(alpha, 255)) << 24 | 0xffffffu;
    engine_.parts->earlyFrame(Parts::EarlyFrame::Window, 0, static_cast<float>(text.x - 8), static_cast<float>(text.y - 8), text.widest + 16, high + 16,
                              {colour, colour, colour, colour});
    text.draw(alpha);
}

bool LitbusPopup::rebuild() {
    end();
    return false;
}

}  // namespace nyan::luca

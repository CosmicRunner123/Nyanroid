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
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {
namespace {

constexpr int kMiddle = Image::kMiddle;
constexpr uint32_t kBlack = 0;
constexpr float kPi = std::numbers::pi_v<float>;

constexpr uint32_t kQuestionTexts = 0x769600;  // Japanese and English, by kind
constexpr int kVarAnswer = 0x1771, kVarMonth = 0x1772, kVarDay = 0x1773, kVarWeekday = 0x1774;

}  // namespace

// ---- cCalender

LitbusCalender::LitbusCalender(Engine& engine) : LitbusEffect(engine), list_(engine) {
    stepsItself(black_);
    rule(TaskRule::Selection) = true;
    black_.skips = true;
}

void LitbusCalender::startFromScript(ScriptVm& script) {
    if (jumping()) return;
    hurry_ = this->script().marks.runMode != 0;
    holdFrom(script);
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

LitbusMeigen::LitbusMeigen(Engine& engine) : LitbusEffect(engine), list_(engine) {
    black_.skips = true;
    stepsItself(black_);
}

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
    showAs(*words_, 225, 3, 0);  // 0x5513aa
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
    for (;;) {
        pass();
        if (time_ >= 300 && time_ < 360) ground_->setAlpha((300 - time_) * 128 / 60 + 255);
        if (focused()) {
            if (asked()) {
                finishAll();
                break;
            }
            if (hurried()) {  // 0x5516ef: the words' delay stays as it is
                ground_->alpha.finishWhole();
                words_->alpha.finishWhole();
                light_->finishMove();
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
        const float x = ground_->place[0].x.value() - static_cast<float>(engine_.width) * 0.2f / 960.0f;  // [0x7bfdb0]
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

LitbusInfoSelect::LitbusInfoSelect(Engine& engine) : LitbusEffect(engine), list_(engine), litList_(engine) {
    rule(TaskRule::KeepsAutoMode) = true;  // +0x9f0, 0x54ea20
}

void LitbusInfoSelect::startFromScript(ScriptVm& script) {
    kind_ = script.asContext()->operands().i16();
    current_ = kind_ == 3 ? 1 : 0;
    // What stood in the window is over, and the question is the text of a save made now: 0x769600, by kind and language.
    Context& context = *script.asContext();
    context.endBlock();
    context.shown.what = 102;
    for (size_t language = 0; language < 2; ++language)
        context.shown.texts[0].text[language] =
            utf8ToUtf16(engine_.exe->wideString(engine_.exe->u32(0x769600 + 8 * static_cast<uint32_t>(kind_) + 4 * static_cast<uint32_t>(language))));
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
    fingerMoves_ = false;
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
    places_.unlink();
    const int left = static_cast<int>(ground_->place[0].x.value()), top = static_cast<int>(ground_->place[0].y.value());
    for (int i = 0; i < count_; ++i) {
        const size_t n = static_cast<size_t>(i);
        Image& sheet = open(list_, pictures[n]);
        const int w = sheet.canvasWidth(), h = sheet.canvasHeight() / 2;
        int x, y;
        TouchAreas::Box box;
        if (count_ == 3) {
            x = left + 320 - 194 + i * 132;
            y = top + 144;
            box = {static_cast<float>(x), static_cast<float>(y - 20), 128.0f, 88.0f};
        } else {
            x = i == 0 ? left + 316 - 16 - 128 : left + 316 + 8;
            y = top + 136;
            box = {static_cast<float>(i == 0 ? left + 316 - 16 - 150 : left + 316 + 8), static_cast<float>(y - 20), 150.0f, 80.0f};
        }
        places_.add({.id = i, .box = [box] { return box; }});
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

void LitbusInfoSelect::choose(int which) {
    current_ = which;
    setVariable(kVarAnswer, current_);
}

void LitbusInfoSelect::shine() { since_ = clock() + 15; }

// The mouse goes to the lit button.
void LitbusInfoSelect::putMouse() {
    const Image& lit = *lit_[static_cast<size_t>(current_)];
    engine_.input->moveCursor({lit.place[0].x.value() + static_cast<float>(lit.canvasWidth() / 2),
                               lit.place[0].y.value() + static_cast<float>(lit.canvasHeight() / 2 / 2)});
}

// The mouse, then the finger. True: a button was tapped, or at least touched where one is.
bool LitbusInfoSelect::point() {
    const Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    const int under = places_.under(pointers);
    if (pointers.steady() && under >= 0) fingerMoves_ = true;
    bool tapped = false;
    if (pointers.tapped() && under >= 0) {
        tapped = true;
        choose(under);
        script().readAheadAnew();
    }
    if (engine_.options->unused != 0 && input.mouse.moved && !input.mouse.ignorePosition && pointers.isMouse) {
        if (const int at = places_.at({input.mouse.x, input.mouse.y}); at >= 0 && at != current_) {
            playSystemSound(3);
            choose(at);
            shine();
        }
    }
    if (!fingerMoves_ || !pointers.down()) {
        fingerMoves_ = false;
    } else if (under >= 0) {
        choose(under);
        shine();
        script().readAheadAnew();
    }
    return tapped;
}

// The system menu, the log, the quick load and the quick save: 0x5502a7 to 0x5503b5.
void LitbusInfoSelect::menus() {
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    TaskList& tasks = *engine_.tasks;
    if (keys.isPressed(Action::SystemMenu) || input.pointers.flicksUp() || (engine_.options->rightClick == 0 && input.mouse.right.clicked())) {
        if (!engine_.systemMenu().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus)) engine_.systemMenu().start();
    } else if ((keys.isPressedAlone(Action::Log) || input.pointers.flicksDown()) && !tasks.anyTask(TaskRule::NoLog)) {
        input.pointers.use(0);
        if (engine_.messageLog().open(true)) playSystemSound(2);
    } else if (keys.isPressedAlone(Action::QuickLoad)) {
        if (!engine_.saveLoad().startedWithParents()) engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
    } else if (keys.isPressedAlone(Action::QuickSave) && !input.pointers.down() && !tasks.anyTask(TaskRule::NoMenus)) {
        engine_.saveDataMan().quickSave();
        input.keys.use(keys.held & keys.of(Action::QuickSave));  // 0x499c70
    }
}

// One frame of choosing.
LitbusInfoSelect::Turn LitbusInfoSelect::turn() {
    if (!focused()) return Turn::Goes;
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const bool tapped = point();
    const bool left = keys.isRepeated(bit(Key::Left));
    if (left || keys.isRepeated(bit(Key::Right))) {
        current_ = left ? (current_ == 0 ? count_ - 1 : current_ - 1) : (current_ + 1 >= count_ ? 0 : current_ + 1);
        shine();
        playSystemSound(3);
        choose(current_);
        script().readAheadAnew();
        input.hideCursor();
        return Turn::Goes;
    }
    if (script().rewindBegins()) return Turn::Back;
    const bool y = keys.codePressed(Keys::kCodeY);
    if (y || keys.codePressed(Keys::kCodeN)) {
        choose(y ? 0 : 1);
        playSystemSound(4);
        return Turn::Decided;
    }
    const bool decide = keys.isPressed(bit(Key::Decide)), whole = keys.isPressed(Action::NextWholeMessage), skip = keys.isPressed(Action::SkipSwitch);
    if (decide || whole || skip || tapped || jumping()) {
        if (decide) input.hideCursor();
        if (whole) script().setRunMode(RunMarks::kNextWhole);
        if (skip) script().marks.skipping = true;
        if (!jumping()) playSystemSound(4);
        script().pushUndo();
        script().pushHistory();
        return Turn::Decided;
    }
    menus();
    return Turn::Goes;
}

void LitbusInfoSelect::main() {
    MessageWin& window = engine_.messageWin();
    if (!window.startedWithParents()) window.start();
    script().endRestore();
    if (script().jumpedBack) engine_.dialog().end();
    script().jumpedBack = false;
    followSkipping(list_);
    ground_ = &open(list_, kind_ * 2 + 0x6253);
    showAs(*ground_, 12, 0, 0);
    ground_->setPlace(kMiddle, (windowTop() - ground_->canvasHeight()) / 2);
    ground_->place[0].x.put(ground_->place[0].x.value() + 2.0f);
    makeButtons();
    shine();
    choose(current_);
    Input& input = *engine_.input;
    input.pointers.use(0);
    input.keys.used |= input.keys.held & bits(Key::PadL1, Key::PadR1);
    clearMarks();
    if (window.startedWithParents()) window.close(-1, false);
    if (engine_.options->snapPointer != 0) putMouse();
    for (Turn now = turn(); now != Turn::Decided; now = turn()) {
        if (now == Turn::Back) {
            script().goBack(false);
            end();
            Fiber::yield();
            return;
        }
        Fiber::yield();
    }
    step = 1;
    since_ = clock();
    do {
        Fiber::yield();
        rule(TaskRule::NoSkipMode) = false;
        if (hurried()) since_ -= frameStep() * 2;
    } while (clock() - since_ < 30 && !jumping());
    for (int i = 0; i < count_; ++i) lit_[static_cast<size_t>(i)]->fadeOut(0);
    fadeOutAll(list_, 30);
    step = 2;
    for (;;) {
        wholeKey();
        window.runsDuring[1] = true;  // [0xc3e879]
        if (!stillMoves(list_) || hurried() || jumping()) break;
        Fiber::yield();
    }
    goOn();
}

int LitbusInfoSelect::glow(float angle) const {
    const int alpha = std::clamp(static_cast<int>(ground_->alpha.value()), 0, 255);
    if (clock() < since_) return alpha;
    return static_cast<int>(cosineOf(static_cast<float>(clock() - since_) * angle) * 127.0f + 128.0f) * alpha / 255;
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
constexpr uint32_t kPeople = 0x769770, kIcons = 0x7a5a98;  // names by person and language; letters
constexpr uint32_t kBetween = 0x7685f8;

constexpr int kVarTitle = 0x1f51, kVarSecondTitle = 0x1f60;
constexpr int kProvisionalTitle = 0x2d1;
constexpr int kComes = 40;      // frames
constexpr int kReadTime = 4000;

}  // namespace

LitbusPopup::LitbusPopup(Engine& engine) : LitbusEffect(engine), letters_(engine), texts_{Text(engine), Text(engine)} {
    usesPhases = true;
    stepsItself(there_);
    there_.skips = true;  // 0x558d34
}

std::u16string LitbusPopup::titleOf(int person, int language) const {
    return script().commands().battleWords.title(variable(person + kVarTitle), variable(person + kVarSecondTitle), language, wide(kBetween));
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

void LitbusPopup::filesAhead(OperandReader& in, FileList& list) {
    in.i16();
    listWith(sound_, int{in.i16()}, list);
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
    // What a fighter can own: the letter that is its picture, and the name. A script that reads the battles' words in comes first.
    const auto item = [&](int which, int language) {
        const BattleWords::Thing* const thing = this->script().commands().battleWords.thing(which);
        return thing ? std::pair(textAt(kIcons, thing->icon), thing->name[static_cast<size_t>(language)]) : std::pair<std::u16string, std::u16string>{};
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
                told[l] = filled(wide(l == 0 ? kFormGotTitle : kFormGotTitleEnglish), {person(who, l), titleOf(who, static_cast<int>(l))});
            tell(sound, told, true, 0);
            break;
        }
        case 3: {
            const int who = variable(operands.i16());
            const std::u16string old = titleOf(who, 0);
            if (old != wide(kProvisional)) {
                for (size_t l = 0; l < 2; ++l) {
                    if (old.empty()) told[l] = filled(wide(l == 0 ? kFormProvisional : kFormProvisionalEnglish), {person(who, l)});
                    else told[l] = filled(wide(l == 0 ? kFormGaveBack : kFormGaveBackEnglish), {person(who, l), titleOf(who, static_cast<int>(l))});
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
            // 0x559300. With no words it ends; it waits only after it has read them.
            const Words two = words();
            if (two[0].empty()) end();
            else if (startedWithParents() && step == 0) script.repeat();
            else write(two);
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

// 0x559e15, 0x55a040: every effect that does not go on by itself.
void LitbusPopup::stopSounds() {
    for (int i = 0; i < SoundPlayer::kEffects; ++i)
        if (SoundChannel& effect = engine_.sound->effect(i); effect.busy() && !effect.looping()) effect.stop(0);
}

// [0xa6b9a0] = 0: until the script's next step the music does not listen to the script's volume.
void LitbusPopup::letGoOfMusic() {
    if (sound_ != 0) engine_.sound->music().follow(nullptr);
}

bool LitbusPopup::onOpen() {
    if (sound_ != 0) {
        music_ = script().context().sounds.music.volume.value;
        musicTo(72.0f / 255.0f, 36);
        letGoOfMusic();
    }
    there_.rise(left_);
    if (sound_ >= 1 && sound_ <= 4 && !jumping()) {
        ScriptSounds::Effect effect;
        effect.id = 0x312e0 + sound_;
        engine_.scriptSounds().playEffect(effect);
    }
    if (goesOn_) goOn();
    return false;  // 0x559d54: +0xa50 stays 0, so the next phase begins a frame later, 0x471870; so do the others
}

bool LitbusPopup::onContinue() {
    const Keys& keys = engine_.input->keys;
    if (stay_ == Stay::UntilRead && hasFocus() && goesOn_ && (keys.isPressed(Action::GoOn) || hurried())) {
        end();  // (and goes on below)
    }
    if (step == 2) {
        if (stateOf(there_) == Fader<int>::Falling && !hurried()) return true;
        if (hurried()) stopSounds();
        if (sound_ != 0) musicTo(music_, 0);
        return false;
    }
    if (!hasFocus() || step > 2) return true;
    const auto wayBack = [this] {  // 0x55a0dc, 0x559eab
        if (!script().rewindBegins()) return false;
        script().goBack(false);
        end();
        return true;
    };
    const auto skipSwitch = [&] {  // [0x8bbf58]: 0x55a0c9, 0x559f23
        if (keys.isPressed(Action::SkipSwitch)) script().marks.skipping = true;
    };
    if (step == 0) {
        engine_.messageWin().runsDuring[1] = true;  // [0xc3e879], 0x55a0a0: skipping reaches it
        wholeKey();
        skipSwitch();
        if (wayBack()) return false;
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
    if (wayBack()) {
        if (sound_ != 0) musicTo(music_, 0);  // 0x559edf
        return false;
    }
    if (stay_ == Stay::UntilRead) {
        wholeKey();
        skipSwitch();
        languageKey();
        if (milliseconds() - since_ < kReadTime && !goOnPressed() && !hurried()) return true;
        there_.fall(30);
        if (sound_ != 0) musicTo(music_, 30);
        ++step;
        return true;
    }
    languageKey();
    if (milliseconds() - since_ < time_ && !hurried()) return true;
    if (hurried()) stopSounds();
    step = 3;
    goOn();
    return true;
}

bool LitbusPopup::onClose() {
    if (!goesOn_) goOn();
    goesOn_ = false;
    // (The exe puts a volume of its own, +0x12d4, back to 255 here and in onEnd(): it is not the music's.)
    letGoOfMusic();
    return false;
}

void LitbusPopup::onEnd() {
    goesOn_ = false;
    left_ = 0;
    letGoOfMusic();
}

void LitbusPopup::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    Text& text = texts_[english() ? 1 : 0];
    // It comes up from 40 pixels below.
    const float away = 1.0f - std::fabs(sineOf(static_cast<float>(kComes - left_) * kPi / 80.0f));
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

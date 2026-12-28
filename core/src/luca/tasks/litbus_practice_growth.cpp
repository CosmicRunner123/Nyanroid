// What stands beside the batting practice of LITBUS_WIN32.exe: the explanations over it and the bars afterwards; see
// tasks/litbus_practice.hpp. Addresses are LITBUS_WIN32.exe's.

#include <algorithm>
#include <cmath>
#include <string>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/early_message_look.hpp"
#include "nyan/luca/tasks/litbus_practice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/script_file.hpp"

namespace nyan::luca {

namespace {

float real(int v) { return static_cast<float>(v); }

// The curve of the day's light: [0xa349a0] by 100 and 101.
const Texture* lightOf(const Engine& engine, int light) {
    return light == 1 || light == 2 ? engine.textures->toneCurve(99 + light) : nullptr;
}

constexpr int kVarGains = 0x17bc, kVarAbilities = 0x1f6f, kPerAbility = 15;  // 0x5c8620
constexpr int kGrows = 0x314fc;                                              // the sound
constexpr int kGrounds = 0x799c, kStripe = 0x799a, kLetters = 0x79a2;

}  // namespace

// ---- cPtEvent

LitbusPracticeEvent::LitbusPracticeEvent(Engine& engine) : LitbusEffect(engine), list_(engine), texts_{Text(engine), Text(engine)} {}

void LitbusPracticeEvent::show(LitbusPractice& practice, std::vector<practice::EventPage> pages) {
    if (startedWithParents() || !practice.startedWithParents() || practice.over()) return;
    practice_ = &practice;
    pages_ = std::move(pages);
    if (pages_.empty()) return;
    for (int i = 0; i < SoundPlayer::kEffects; ++i) engine_.sound->effect(i).stop(0);  // 0x5c56d0: all from 0xa66dd0 to 0xa6acd0
    engine_.sound->voice(0).stop(0);
    page_ = 0;
    start();
    hold();
}

void LitbusPracticeEvent::listFiles(FileList& list) {
    for (const practice::EventPage& page : pages_) {
        if (page.picture > 0) list.add(FileKind::Images, page.picture);
        if (page.voice > 0) list.add(FileKind::Voices, page.voice);
    }
}

void LitbusPracticeEvent::onStart() {
    takesInput = true;
    engine_.tasks->findActive();
    windowOpen_ = false;
    picture_ = nullptr;
}

void LitbusPracticeEvent::write(const practice::EventPage& page, bool always) {
    if (always || picture_->picture != page.picture) {
        if (!always) picture_->open(page.picture);
        picture_->params.toneOverride = lightOf(engine_, practice_->light());
        picture_->setPlace(0, 0);
        picture_->show(0);
    }
    std::array<uint64_t, 2> words{page.words[0], page.words[1]};
    if (words[0] == 0 && page.voice != 0) {
        const practice::Words::Text of = practice_->words().find(page.voice);
        words = {of.japanese, of.english};
    }
    MessageLook& look = engine_.messageWin().look();
    for (size_t i = 0; i < texts_.size(); ++i) {
        texts_[i].x = look.textX();
        texts_[i].y = look.textY();
        texts_[i].clear();
        texts_[i].setText(words[i] ? utf8ToUtf16(engine_.exe->wideString(words[i])) : std::u16string(), -1);
    }
    SoundChannel& voice = engine_.sound->voice(0);
    if (page.voice != 0) voice.play({.id = page.voice, .mode = -1});
    else voice.stop(0);
}

// What begins the next page: 0x5c5f00 on.
bool LitbusPracticeEvent::goesOn() {
    const Keys& keys = engine_.input->keys;
    const bool goOn = keys.isPressed(Action::GoOn);
    if (!goOn && !keys.isPressed(bits(Key::Cancel, Key::PadR1)) && !tapped() && !hurried()) return false;
    if (goOn) engine_.input->hideCursor();  // 0x4eefe0
    return true;
}

void LitbusPracticeEvent::main() {
    const auto ended = [this] { return practice_->over(); };
    Input& input = *engine_.input;
    input.keys.use(input.keys.held);
    input.pointers.use();
    input.mouse.useAll();
    Fiber::yield();

    const auto* early = dynamic_cast<const EarlyMessageLook*>(&engine_.messageWin().look());
    const EarlyWindowRules rules = early ? early->rules() : EarlyWindowRules{};
    for (size_t i = 0; i < texts_.size(); ++i) {
        texts_[i].create(756, 4, 400);
        texts_[i].baseSize = rules.textSize[i];
        texts_[i].lineSpacing = rules.lineSpacing[i];
        texts_[i].setShadow(0, 0, 0);
    }
    picture_ = &open(list_, pages_[page_].picture);
    MessageWin& window = engine_.messageWin();
    if (!ended()) {
        if (!window.startedWithParents()) window.start();
        window.look().readySign();
        window.window.show(0);
        write(pages_[page_], true);
        if (!ended()) windowOpen_ = true;
    }
    while (!ended()) {
        pass();  // 0x5c5df0: the first look comes in the same frame
        if (ended()) break;
        if (!isThere(window.window) || window.window.fadesOut() || !hasFocus()) continue;  // its own, 0x5c5f02
        languageKey();
        if (!goesOn()) continue;
        if (++page_ == pages_.size()) {
            engine_.sound->voice(0).stop(0);
            break;
        }
        script().setRunMode(RunMarks::kNone);  // [0x8bbf68] alone
        script().tellOthers();
        write(pages_[page_], false);
    }
    while (engine_.sound->voice(0).busy()) Fiber::yield();
    for (Text& text : texts_) text.clear();
    if (windowOpen_) window.window.hide();
    windowOpen_ = false;
    list_.unlink();
    picture_ = nullptr;
    clearHurry();
    clearMarks();
}

void LitbusPracticeEvent::draw(DrawStep step) {
    if (!windowOpen_) return;
    if (step == DrawStep::Scene) {
        list_.draw();
    } else if (step == DrawStep::Message) {
        MessageWin& window = engine_.messageWin();
        const int alpha = window.window.alphaNow(255);
        texts_[english() ? 1 : 0].draw(alpha);
        window.look().drawSign(alpha, false);
    }
}

// ---- cPtParameterUp

LitbusPracticeGrowth::LitbusPracticeGrowth(Engine& engine) : LitbusEffect(engine), list_(engine), growing_(engine) {
    stepsItself(black_);
    black_.skips = true;  // +0x40: 0x5c665a
}

void LitbusPracticeGrowth::listFiles(FileList& list) { listFiles(list, light_); }

void LitbusPracticeGrowth::listFiles(FileList& list, int light) {
    list.add(FileKind::Images, kGrounds + 2 * light);
    list.add(FileKind::Images, kStripe);
    list.add(FileKind::Images, kLetters);
    for (int id = 0x79a3; id <= 0x79ad; ++id) list.add(FileKind::Images, id);
    list.add(FileKind::Effects, kGrows);
}

void LitbusPracticeGrowth::startFromScript(ScriptVm& vm) {
    const int light = vm.asContext()->operands().i16();  // 0x5c6820 leaves the context's +0xe4 as it is
    if (jumping()) return;  // it asks for its files alone
    light_ = light;
    if (!startedWithParents()) start();
    hold();
}

void LitbusPracticeGrowth::scriptCommand(ScriptVm& vm) {
    FileList ahead;
    listFiles(ahead, vm.asContext()->operands().i16());
    ahead.request(*engine_.loader);
    ahead.clear(*engine_.loader);
}

void LitbusPracticeGrowth::beforeFibers() {
    if (!startedWithParents()) return;
    wholeKey();
    languageKey();  // 0x5c6ae6
    if (jumping()) {
        book(-1, -1);
        end();
    }
}

void LitbusPracticeGrowth::onStart() {
    black_.put(255);
    drawn_ = false;
    clearHurry();
    script().marks.windowBusy = 1;
    hold();
}

void LitbusPracticeGrowth::onEnd() { script().marks.windowBusy = 0; }

bool LitbusPracticeGrowth::present(int who) const {
    for (const Task* task : engine_.tasks->all())
        if (const auto* practice = dynamic_cast<const LitbusPractice*>(task)) return practice->present(who);
    return false;
}

void LitbusPracticeGrowth::book(int ability, int who) {
    practice::bookGains([this](int number) { return variable(number); }, [this](int number, int32_t value) { setVariable(number, value); },
                        [this](int each) { return present(each); }, ability, who);
}

void LitbusPracticeGrowth::main() {
    // 0x76a150: who comes after whom; 0x7ab000: their plates.
    const auto from = [this](uint32_t table, int i) { return engine_.exe->i32(table + 4 * static_cast<uint32_t>(i)); };
    rows_.clear();
    ground_ = &open(list_, kGrounds + 2 * light_);
    ground_->show(0);
    letters_ = &open(list_, kLetters);
    std::array<Image*, 2> stripes{&open(list_, kStripe), &open(list_, kStripe)};
    for (int i = 0; i < practice::kTeam; ++i) {
        const int who = from(0x76a150, i);
        if (!present(who)) continue;
        Row row;
        row.who = who;
        const int k = static_cast<int>(rows_.size());
        row.plate = &open(list_, from(0x7ab000, who) + (who == 8 && variable(0x95) == 0 ? 1 : 0));
        row.plate->setPlace(210 + 200 * (k % 5), 104 + 300 * (k / 5));
        row.plate->show(20);
        for (int a = 0; a < practice::kAbilityKinds; ++a) {
            const int gain = variable(kVarGains + who + kPerAbility * a);
            if (gain < 1) continue;
            const auto cut = [&](uint32_t table) {  // {u, v, w, h}
                Image& image = growing_.add(*letters_);
                const auto n = [&](uint32_t at) { return static_cast<int16_t>(engine_.exe->u16(table + 8 * static_cast<uint32_t>(gain) + at)); };
                image.setSource(real(n(0)), real(n(2)), real(n(4)), real(n(6)));
                image.setSize(n(4), n(6));
                image.setCentre(6.0f, 8.0f);
                return &image;
            };
            row.numbers[static_cast<size_t>(a)] = cut(0x805c70);
            row.words[static_cast<size_t>(a)] = cut(0x805c20);
        }
        rows_.push_back(row);
    }
    stripes[0]->setPlace(0, 0x80);
    stripes[0]->show(0);
    if (rows_.size() > 5) {
        stripes[1]->setPlace(0, 0x1ac);
        stripes[1]->show(0);
    }
    // (The variable 0x4e makes the colour of the fifth plate white, which it is, 0x5c70f2; with fewer plates the exe writes to 0x460 and stops.)
    drawn_ = true;
    black_.put(255);
    black_.fall(30);
    if (!rows_.empty())
        while (stillMoves(*rows_[0].plate) && !jumping()) Fiber::yield();

    int64_t since = milliseconds();
    const auto shows = [&](int ability) {
        bool any = false;
        for (Row& row : rows_) {
            Image* const image = row.numbers[static_cast<size_t>(ability)];
            if (image) image->show(0);
            if (image || ability == 0) book(ability, row.who);
            any = any || image;
        }
        return any;
    };
    const auto sizes = [&](int ability, float size, bool middle) {
        for (Row& row : rows_)
            if (Image* const image = row.numbers[static_cast<size_t>(ability)])
                zoomAt(image->scale, size, size, middle ? image->width * 0.5f : 0.0f, middle ? image->height * 0.5f : 0.0f);
    };
    int ability = 0;
    shows(0);
    if (!hurried() && !jumping()) playSound(kGrows);
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        const int64_t t = milliseconds() - since;
        if (0 <= t && t < 250 && !hurried() && !jumping()) {
            sizes(ability, static_cast<float>(std::sin(static_cast<double>(real(static_cast<int>(t)) * 3.14159274f / 250.0f))) * 1.25f, true);
            continue;
        }
        sizes(ability, 1.0f, false);
        since = milliseconds();
        if (++ability == practice::kAbilityKinds) break;
        if (shows(ability) && !hurried() && !jumping()) playSound(kGrows);
    }
    for (Row& row : rows_)
        for (Image* image : row.words)
            if (image) image->show(0);
    do {
        Fiber::yield();
        if (focused() && (engine_.input->keys.isPressed(bit(Key::Decide)) || tapped())) break;
    } while (!hurried() && !jumping());
    black_.put(255);
    black_.rise(30);
    while (changes(black_) && !hurried() && !jumping()) Fiber::yield();
    drawn_ = false;
    book(-1, -1);
    goOn();
    script().marks.windowBusy = 0;
}

// 0x5c8560: "%3d", 12 to a place, a blank one too.
void LitbusPracticeGrowth::drawNumber(int value, int x, int y, int alpha) {
    std::string digits = std::to_string(value);
    if (digits.size() < 3) digits.insert(0, 3 - digits.size(), ' ');
    for (const char digit : digits) {
        if (digit >= '0' && digit <= '9') letters_->drawStrip(alpha, real(x), real(y), 14.0f, real(18 * (digit - '0')), 14, 18);  // 0x805cc0
        x += 12;
    }
}

void LitbusPracticeGrowth::draw(DrawStep step) {
    if (step != DrawStep::Scene || !drawn_) return;
    list_.draw();
    const int phase = static_cast<int>(static_cast<float>(std::sin(static_cast<double>(real(static_cast<int>(milliseconds())) * 3.14159274f / 500.0f))) * 127.0f);
    for (Row& row : rows_) {
        const int x = static_cast<int>(row.plate->left()), y = static_cast<int>(row.plate->top());
        const int alpha = row.plate->params.color[0] >> 24;  // +0x487: as it was drawn
        for (int a = 0; a < practice::kAbilityKinds; ++a) {
            drawNumber(variable(kVarAbilities + row.who + kPerAbility * a), x + 0x70, y + 0x3a + 22 * a, alpha);
            for (Image* image : {row.numbers[static_cast<size_t>(a)], row.words[static_cast<size_t>(a)]})
                if (image) image->setPlace(real(x + 88), real(y + 58 + 22 * a + 8));
            if (Image* const word = row.words[static_cast<size_t>(a)]; word && 0x80 - phase >= 0) word->setColor(std::min(0x80 - phase, 255), 255, 255, 255);
        }
    }
    growing_.draw();
    if (const int black = valueOf(black_); black != 0) plate(0, std::min(black, 255));
}

}  // namespace nyan::luca

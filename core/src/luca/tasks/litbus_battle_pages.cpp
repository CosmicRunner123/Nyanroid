// The pages around a battle of Little Busters!: tasks/litbus_battle_pages.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_battle_pages.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/litbus_battle.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kVarPerson = 0x1818, kVarPlace = 0x1933, kVarCat = 0x1795, kVarStranger = 0x179a, kVarOtherLook = 0x3eb;
constexpr int kVarWindow = 0x401, kVarWindowPerson = 0x1981;
constexpr int kPersons = 15, kBlackPicture = 65001;
constexpr uint32_t kCats = 0x769760;

int tableNumber(const ExeImage& exe, uint32_t table, int index) { return exe.i32(table + 4 * static_cast<uint32_t>(index)); }

BattleLetters::Cut cutAt(const ExeImage& exe, uint32_t table, int index) {
    const auto at = [&](uint32_t i) { return static_cast<int16_t>(exe.u16(table + 8 * static_cast<uint32_t>(index) + 2 * i)); };
    return {at(0), at(1), at(2), at(3)};
}

void cutTo(Image& image, const BattleLetters::Cut& part) { image.setSource(part.u, part.v, part.w, part.h); }  // 0x433c60

// Which of a person's pictures: `each` how many stand together for one look of the three who have more than one.
int lookOf(Context& c, const ExeImage& exe, int person, int each) {
    switch (person) {
        case 5: return each == 1 ? c.read(kVarOtherLook) : c.read(kVarOtherLook) != 0 ? each : 0;
        case 8: return each * tableNumber(exe, kCats, c.read(kVarCat));
        case 13: return each * c.read(kVarStranger);
        default: return 0;
    }
}

// The date on the scene leaves upwards: 0xee00f4 is the first picture of the fifth group.
Image& datePicture(Engine& engine) { return engine.screen().picture(4, 0); }

}  // namespace

template <typename Page>
Page* battlePage(Engine& engine) {
    for (FiberTask* const task : engine.tasks->all())
        if (auto* const page = dynamic_cast<Page*>(task)) return page;
    return nullptr;
}
template LitbusRankWindow* battlePage(Engine&);
template LitbusBattleVs* battlePage(Engine&);
template LitbusBattleRanking* battlePage(Engine&);
template LitbusBattle* battlePage(Engine&);

// ---- LitbusRankWindow

LitbusRankWindow::LitbusRankWindow(Engine& engine) : LitbusEffect(engine), list_(engine) { usesPhases = true; }

int LitbusRankWindow::pictureOf(int side, Context& c) const {
    const int person = c.read(kVarWindowPerson + side);
    if (person < 0 || person >= 14) return 0;
    return tableNumber(*engine_.exe, side == 0 ? 0x7a5f10 : 0x7a5ed8, person) + lookOf(c, *engine_.exe, person, 2);
}

void LitbusRankWindow::filesOf(int mode, Context& c, FileList& files) const {
    if (mode == 0 || mode == 10) files.add(FileKind::Images, 0x755b);
    for (int side = 0; side < 2; ++side)
        if (mode == side + 1 || mode == 10)
            if (const int picture = pictureOf(side, c); picture != 0) files.add(FileKind::Images, picture);
}

void LitbusRankWindow::listFiles(FileList& files) { filesOf(mode_, script().context(), files); }

// What the fighters are is asked of the walk's own variables, not of the script's: a battle ahead has others.
void LitbusRankWindow::scriptCommand(ScriptVm& walker) {
    Context& c = *walker.asContext();
    FileList list;
    filesOf(c.operands().i16(), c, list);
    askAhead(list);
}

void LitbusRankWindow::startFromScript(ScriptVm& vm) { startWithMode(vm.asContext()->operands().i16()); }

int LitbusRankWindow::frames() const { return jumping() || engine_.motion.restoring ? 0 : 18; }

int LitbusRankWindow::home(int side) const { return side == 0 ? 0 : engine_.width - 240; }

void LitbusRankWindow::takePicture(int side) {
    const size_t s = static_cast<size_t>(side);
    const int picture = pictureOf(side, script().context());
    if (windows_[s]->stateNow() == -1 || windows_[s]->picture != picture) take(*windows_[s], picture);
    if (!cutsRead_) {
        for (int i = 0; i < kPersons; ++i) cuts_[static_cast<size_t>(i)] = cutAt(*engine_.exe, 0x8045b0, i);
        cutsRead_ = true;
    }
    const int place = std::clamp(variable(kVarPlace + variable(kVarWindowPerson + side)), 0, kPersons - 1);
    cutTo(*plates_[s], cuts_[static_cast<size_t>(place)]);
}

// The window comes from its side of the screen; one that is there already stands still. `standsAgain`: and is put into its place, which
// the exe does not say in the one place 0x57bd95.
void LitbusRankWindow::shows(int side, bool standsAgain) {
    const size_t s = static_cast<size_t>(side);
    Image& window = *windows_[s];
    Image& plate = *plates_[s];
    const int x = home(side), plateX = side == 0 ? 148 : x;
    if (isThere(window)) {
        window.finishMove();
        plate.finishMove();
        if (!standsAgain) return;
        window.setPlace(x, 0);
        plate.setPlace(plateX, 90);
        return;
    }
    const int time = frames();
    const auto comes = [&](Image& image, int from, int to, int y) {
        showAs(image, time, 0, 0);
        image.setPlace(hurried() ? to : from, y);
        if (!hurried()) slideX(image, to, time);
    };
    comes(window, side == 0 ? -300 : engine_.width, x, 0);
    comes(plate, side == 0 ? -152 : engine_.width, plateX, 90);
}

void LitbusRankWindow::startWithMode(int mode) {
    Context& main = script().context();
    if (mode == 0 || mode == 10) {
        mode_ = mode;
        if (startedWithParents()) return;
        start();
        if (mode_ == 0) main.running = false;
        return;
    }
    if (mode < 0) {
        state_ = -1;
        return;
    }
    {
        FileList wanted;
        filesOf(mode, main, wanted);
        if (!wanted.allLoaded(*engine_.loader)) {
            wanted.requestOnly(*engine_.loader);
            main.running = false;
            main.repeat();
            return;
        }
    }
    mode_ = mode;
    const bool open = startedWithParents() && made_;
    if (mode == 1 || mode == 2) {
        const int side = mode - 1;
        if (open) {
            takePicture(side);
            const bool there = isThere(*windows_[static_cast<size_t>(side)]);
            shows(side, side == 0);
            if (!there) main.running = false;
        }
        setVariable(kVarWindow + side, 1);
        return;
    }
    if (mode != 3 && mode != 4) return;
    const int side = mode - 3;
    const size_t s = static_cast<size_t>(side);
    if (open) {
        const int time = frames();
        windows_[s]->fadeOut(time);
        slideX(*windows_[s], side == 0 ? -228 : engine_.width, time);
        plates_[s]->fadeOut(time);
        slideX(*plates_[s], side == 0 ? -140 : engine_.width, time);
        main.running = false;
    }
    setVariable(kVarWindow + side, 0);
    refresh();
    if (variable(kVarWindow + 1 - side) != 0 || !startedWithParents()) return;
    state_ = -1;
    hold();
    goesOnAtEnd_ = true;
}

void LitbusRankWindow::onStart() {
    if (Image& date = datePicture(engine_); date.stateNow() != -1) slideY(date, -160, 20);
    state_ = 0;
    made_ = false;
}

void LitbusRankWindow::resetFields() {
    windows_ = {};
    plates_ = {};
    made_ = false;
}

bool LitbusRankWindow::onOpen() {
    if (files.wait(*engine_.loader)) return true;
    if (step == 0) {
        for (Image*& window : windows_) window = &list_.add();
        for (Image*& plate : plates_) plate = &open(list_, 0x755b);
        made_ = true;
        followSkipping(list_);
        ++step;
    }
    if (stillMoves(list_)) return true;
    if (mode_ == 10) {
        state_ = 10;
        return false;
    }
    LitbusEffect::goOn();
    return false;
}

bool LitbusRankWindow::onContinue() {
    if (state_ < 0) return false;
    if (mode_ == 0) return true;
    if (variable(kVarWindow) == 0 && variable(kVarWindow + 1) == 0) return false;
    if (state_ == 10) {
        if (!files.allLoaded(*engine_.loader)) {
            files.requestOnly(*engine_.loader);
            return true;
        }
        refresh();
        state_ = 0;
    }
    return true;
}

bool LitbusRankWindow::onClose() {
    followSkipping(list_);
    if (stillMoves(list_)) return true;
    if (goesOnAtEnd_) {
        LitbusEffect::goOn();
        goesOnAtEnd_ = false;
    }
    return false;
}

void LitbusRankWindow::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::SceneOver && made_) list_.draw();
}

void LitbusRankWindow::refresh() {
    if (!startedWithParents() || !made_) return;
    for (int side = 0; side < 2; ++side) {
        const size_t s = static_cast<size_t>(side);
        if (variable(kVarWindow + side) != 0) {
            takePicture(side);
            shows(side, true);
        } else if (!windows_[s]->leaving) {
            windows_[s]->drop();
            if (plates_[s]->visible) plates_[s]->leavesAtEnd ? plates_[s]->drop() : plates_[s]->hide();
        }
    }
}

void LitbusRankWindow::leaveSideways() {
    if (!startedWithParents() || !made_) return;
    const int time = frames();
    const auto leaves = [&](Image& image, int x) {
        image.fadeOut(time);
        slideX(image, x, time);
    };
    leaves(*windows_[0], -228);
    leaves(*plates_[0], -140);
    leaves(*windows_[1], engine_.width);
    leaves(*plates_[1], engine_.width);
}

void LitbusRankWindow::fade() {
    if (!startedWithParents() || !made_) return;
    for (size_t s = 0; s < 2; ++s) {
        if (!isThere(*windows_[s])) continue;
        windows_[s]->fadeOut(frames());
        plates_[s]->fadeOut(frames());
    }
}

bool LitbusRankWindow::rebuild() {
    if (variable(kVarWindow) == 0 && variable(kVarWindow + 1) == 0) {
        if (startedWithParents()) end();
    } else if (!startedWithParents()) {
        startWithMode(10);
    } else {
        files.clear(*engine_.loader);
        files.add(FileKind::Images, 0x755b);
        for (int side = 0; side < 2; ++side)
            if (variable(kVarWindow + side) != 0)
                if (const int picture = pictureOf(side, script().context()); picture != 0) files.add(FileKind::Images, picture);
        files.requestOnly(*engine_.loader);
        state_ = 10;
    }
    goesOnAtEnd_ = false;
    return false;
}

// ---- LitbusBattleVs

LitbusBattleVs::LitbusBattleVs(Engine& engine)
    : LitbusEffect(engine), list_(engine), titles_{std::array<Text, 2>{Text(engine), Text(engine)}, std::array<Text, 2>{Text(engine), Text(engine)}} {
    usesPhases = true;
    rule(TaskRule::NoSaving) = true;  // +0x9de
}

int LitbusBattleVs::portrait(int person, Context& c) const {
    if (person < 0 || person >= 14) return 0;
    return tableNumber(*engine_.exe, 0x769404, person) + lookOf(c, *engine_.exe, person, 1);
}

void LitbusBattleVs::filesOf(Context& c, FileList& files) const {
    files.add(FileKind::Images, 0x7614);
    files.add(FileKind::Images, 0x7615);
    for (int side = 0; side < 2; ++side) {
        const int person = c.read(kVarPerson + side);
        if (const int picture = portrait(person, c); picture > 0) files.add(FileKind::Images, picture);
        files.add(FileKind::Images, 0x762a + 2 * person);
    }
    files.add(FileKind::Images, 0x7646);
    files.add(FileKind::Images, 0x7647);
    files.add(FileKind::Effects, 0x312b3);
    files.add(FileKind::Effects, 0x312b4);
}

void LitbusBattleVs::listFiles(FileList& files) { filesOf(script().context(), files); }

void LitbusBattleVs::scriptCommand(ScriptVm& walker) {
    Context& c = *walker.asContext();
    c.operands().i16();  // (0x57981b reads it and does nothing with it)
    FileList list;
    filesOf(c, list);
    askAhead(list);
}

// Two numbers; the first one is not used.
void LitbusBattleVs::startFromScript(ScriptVm& vm) {
    Context& c = *vm.asContext();
    c.operands().i16();
    if (jumping()) return;
    ranked_ = c.operands().i16();
    hold();
    if (LitbusRankWindow* const windows = battlePage<LitbusRankWindow>(engine_)) windows->leaveSideways();
    if (!startedWithParents()) start();
}

void LitbusBattleVs::makeTexts() {  // 0x579110
    for (std::array<Text, 2>& side : titles_)
        for (Text& text : side) text.create(engine_.width * 2 / 3, 2, 200, 0);
}

void LitbusBattleVs::onStart() {
    if (Image& date = datePicture(engine_); date.stateNow() != -1) slideY(date, -160, 40);
    makeTexts();
    since_ = clock();
    holds_ = 0;
    made_ = false;
    state_ = 0;
    channel_ = 0;
    hold();
}

void LitbusBattleVs::resetFields() {
    sheet_ = sign_ = nullptr;
    bars_ = {};
    portraits_ = names_ = plates_ = ranks_ = {};
    made_ = false;
}

void LitbusBattleVs::open() {
    Context& c = script().context();
    sheet_ = &LitbusEffect::open(list_, 0x7614);
    static constexpr std::array<std::array<int, 2>, 4> parts{{{0, 720}, {720, 46}, {766, 46}, {812, 12}}};
    for (size_t i = 0; i < bars_.size(); ++i) {
        bars_[i] = &list_.add(*sheet_);
        bars_[i]->setSource(0, static_cast<float>(parts[i][0]), 1280, static_cast<float>(parts[i][1]));
    }
    for (size_t s = 0; s < 2; ++s) {
        const int person = c.read(kVarPerson + (s == 0 ? 1 : 0));
        portraits_[s] = &LitbusEffect::open(list_, portrait(person, c));
        names_[s] = &LitbusEffect::open(list_, 0x762a + 2 * person);
    }
    sign_ = &LitbusEffect::open(list_, 0x7615);
    for (size_t s = 0; s < 2; ++s) {
        plates_[s] = &LitbusEffect::open(list_, 0x7646);
        ranks_[s] = &LitbusEffect::open(list_, 0x7647);
    }
    followSkipping(list_);
    ++step;
    made_ = true;
}

void LitbusBattleVs::begins() {
    const int height = engine_.height;
    for (ImageRef* const bar : bars_) showAs(*bar, 8, 0, 0);
    bars_[0]->setPlace(0, 0);
    for (uint32_t& colour : bars_[0]->color) colour = (colour & 0x00ffffff) | 0x80000000;
    const int above = static_cast<int>(bars_[1]->height), below = static_cast<int>(bars_[2]->height);
    bars_[1]->setPlace(0, -above);
    slideY(*bars_[1], 0, 16);
    bars_[2]->setPlace(0, height);
    slideY(*bars_[2], height - below, 16);
    bars_[3]->setPlace(0, (height - static_cast<int>(bars_[3]->height)) / 2);
    showAs(*sign_, 40, 0, 0);
    sign_->setCentre(static_cast<float>(sign_->canvasWidth() / 2), static_cast<float>(sign_->canvasHeight() / 2));
    turnOver(*sign_, 1440.0f, 0, 0, 40, 0, 0);  // four times round while it falls back
    zoomAt(sign_->scale, 6.0f, 6.0f, 0, 0);
    if (hurried()) zoomAt(sign_->scale, 1.0f, 1.0f, 0, 0);
    else zoomOver(sign_->scale, 1.0f, 1.0f, 0, 0, 40, 0, 0);
    sign_->setPlace(engine_.width / 2, height / 2);
    since_ = clock();
    channel_ = 0;
}

void LitbusBattleVs::comes(int side) {
    const size_t s = static_cast<size_t>(side);
    const int person = variable(kVarPerson + (side == 0 ? 1 : 0));
    const int width = engine_.width;
    Image& portrait = *portraits_[s];
    showAs(portrait, 0, 0, 0);
    // By the picture's number, 30230 being the first.
    const int x = tableNumber(*engine_.exe, side == 0 ? 0x769710 : 0x7696c0, std::clamp(portrait.picture - 30230, 0, 18)) * 1280 / 960;
    portrait.setPlace(2 * (side == 0 ? x - width : x + width), side == 0 ? 46 : 366);
    slideX(portrait, 2 * x, 32);
    showAs(*names_[s], 16, 0, 0);
    if (ranked()) {
        plates_[s]->setPlace(498, side == 0 ? 234 : 453);
        showAs(*plates_[s], 16, 0, 0);
        ranks_[s]->setPlace(722, side == 0 ? 205 : 426);
        cutTo(*ranks_[s], cutAt(*engine_.exe, 0x804468, std::clamp(variable(kVarPlace + person), 0, kPersons - 1)));
        showAs(*ranks_[s], 16, 0, 0);
    }
    const LitbusBattle* const battle = battlePage<LitbusBattle>(engine_);
    for (int l = 0; l < 2; ++l) {
        const std::u16string title = battle ? battle->titleOf(person, l) : std::u16string();
        const int half = static_cast<int>(title.size()) / 2;  // (of the letters: 0x57a137)
        if (half == 0) continue;
        Text& text = titles_[s][static_cast<size_t>(l)];
        text.baseSize = std::min((side == 0 ? width - 44 : 1248) / half, 36);
        text.setText(title, -1);
        if (side == 0) {
            text.x = 21;
            text.y = 53;
        } else {
            const Text& now = titles_[1][english() ? 1 : 0];
            text.x = 1248 - text.widest;
            text.y = 528 - (now.lineSpacing + now.baseSize) * (text.lineCount - 1);
        }
        text.setStyle(Text::kOutline, 0xffffffff);
        for (int i = 0; i < text.lineCount; ++i) {  // 0x47c5e0: black
            const TextLine& line = text.line(i);
            TextGlyph* const glyphs = const_cast<TextGlyph*>(text.glyphs(line));
            for (int g = 0; glyphs && g < line.glyphs; ++g) glyphs[g].colour = 0xff000000;
        }
    }
}

bool LitbusBattleVs::onOpen() {
    if (files.wait(*engine_.loader)) return true;
    const auto flashes = [&](int64_t strength) {
        const uint32_t white = strength == 0 ? 0 : static_cast<uint32_t>(std::min<int64_t>(strength, 255)) << 24 | 0xffffff;  // 0x576e90
        for (Image* const portrait : portraits_) portrait->params.color2 = white;
    };
    const auto sounds = [&](int id) { engine_.sound->effect(std::min(channel_, 23)).play({.id = id, .mode = -1}); };
    switch (step) {
        case 0: open(); [[fallthrough]];
        case 1:
            begins();
            ++step;
            return true;
        case 2:
            if (passed() % 7 == 0 && !hurried()) {
                sounds(0x312b3);
                if (++channel_ >= 24) channel_ = 0;
            }
            if (passed() < 32 && !hurried()) return true;
            comes(0);
            comes(1);
            ++step;
            return true;
        case 3:
            if (hurried()) {
                for (size_t s = 0; s < 2; ++s) {
                    portraits_[s]->finishMove();
                    showAs(*names_[s], 0, 0, 0);
                    if (!ranked()) continue;
                    showAs(*plates_[s], 0, 0, 0);
                    showAs(*ranks_[s], 0, 0, 0);
                }
                since_ = clock() - 48;
            }
            if (passed() < 48 || stillMoves(list_)) return true;
            sounds(0x312b4);
            ++step;
            since_ = clock();
            [[fallthrough]];
        case 4:
            if (hurried() || passed() > 4) since_ = clock() - 4;
            flashes(passed() * 255 / 4);
            if (passed() < 4) return true;
            ++step;
            since_ = clock();
            return true;
        case 5:
            if (hurried() || passed() > 8) since_ = clock() - 8;
            flashes((8 - passed()) * 255 / 8);
            if (passed() < 8) return true;
            holds_ = 200;
            return false;
        default: return true;
    }
}

bool LitbusBattleVs::onContinue() {
    if (state_ == 0) {
        if (goOnPressed() || engine_.input->keys.isPressed(bits(Key::Cancel, Key::X)) || hurried()) holds_ = 0;
        if (holds_ != 0) {
            --holds_;
            return true;
        }
        ++state_;
        since_ = clock();
    }
    if (hurried() || passed() > 30) since_ = clock() - 30;
    black_ = static_cast<int>(passed() * 255 / 30);
    if (passed() < 30) return true;
    for (std::array<Text, 2>& side : titles_)
        for (Text& text : side) text.clear();
    engine_.screen().showPicture(kBlackPicture, 1);
    return false;
}

bool LitbusBattleVs::onClose() {
    black_ = 0;
    LitbusEffect::goOn();
    return false;
}

void LitbusBattleVs::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !made_) return;
    const size_t l = english() ? 1 : 0;
    const Text& upper = titles_[0][l];
    names_[0]->setPlace(21, (upper.lineSpacing + upper.baseSize) * (upper.lineCount - 1) + 112);
    names_[1]->setPlace(1248 - names_[1]->canvasWidth(), 581);
    list_.draw();
    for (size_t s = 0; s < 2; ++s)
        if (isThere(*names_[s]))
            if (const int alpha = names_[s]->alphaNow(255); alpha != 0) titles_[s][l].draw(alpha);
    if (black_ != 0) plate(0, std::min(black_, 255));
}

// ---- LitbusBattleRanking

namespace {

constexpr int kFirstOfRanks = 0x75d5, kSheetOfRanks = 0x75de;

}  // namespace

LitbusBattleRanking::LitbusBattleRanking(Engine& engine)
    : LitbusEffect(engine), list_(engine), badges_(engine), titles_{Text(engine), Text(engine)} {
    stepsItself(black_);
    black_.skips = true;  // 0x577050
}

int LitbusBattleRanking::personAt(int place) const {
    for (int person = 0; person < kPersons; ++person)
        if (variable(kVarPlace + person) == place) return person;
    return -1;
}

// Three numbers: the two who have met, and whether their places are to be compared.
void LitbusBattleRanking::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    Context& c = *vm.asContext();
    first_ = c.value();
    second_ = c.value();
    changed_ = c.value();
    hold();
    if (!startedWithParents()) start();
}

void LitbusBattleRanking::listFiles(FileList& files) {
    for (int picture = kFirstOfRanks; picture <= kSheetOfRanks; ++picture) files.add(FileKind::Images, picture);
}

void LitbusBattleRanking::onStart() {
    if (LitbusRankWindow* const windows = battlePage<LitbusRankWindow>(engine_)) windows->fade();
    shows_ = false;
    black_.put(0);
}

void LitbusBattleRanking::resetFields() {
    sheet_ = nullptr;
    plates_ = {};
    portraits_ = {};
    rows_ = {};
    badge_ = numbers_ = changes_ = {};
    shows_ = false;
    black_.reset();
}

void LitbusBattleRanking::open() {
    Context& c = script().context();
    count_ = std::clamp(variable(0x1942), 0, 11);
    sheet_ = &LitbusEffect::open(list_, kSheetOfRanks);
    sheet_->setSource(0, 0, static_cast<float>(engine_.width), static_cast<float>(engine_.height));
    // (Two more parts of the sheet are cut out and never shown, 0x57759d and 0x5776e4.)
    plates_[0] = &list_.add(*sheet_);
    plates_[0]->setSource(0, 745, 1280, 77);
    plates_[1] = &list_.add(*sheet_);
    plates_[1]->setSource(0, 822, 1280, 27);
    for (ImageRef*& row : rows_) row = &list_.addRef();
    badge_ = {&LitbusEffect::open(badges_, 0x75d8), &LitbusEffect::open(badges_, 0x75da)};
    numbers_ = {&LitbusEffect::open(list_, 0x75dc), &LitbusEffect::open(list_, 0x75dd)};
    changes_ = {&LitbusEffect::open(list_, 0x75d5), &LitbusEffect::open(list_, 0x75d6)};
    for (Image* const badge : badge_) showAs(*badge, 0, 0, 0);
    for (int place = 0; place < 3; ++place) {
        Image& portrait = LitbusEffect::open(list_, 0x75d7);
        portraits_[static_cast<size_t>(place)] = &portrait;
        const int person = personAt(place);
        if (person < 0 || person >= 14) continue;
        const int look = person == 5 ? (c.read(kVarOtherLook) != 0 ? 1 : 0) : lookOf(c, *engine_.exe, person, 1);
        cutTo(portrait, cutAt(*engine_.exe, 0x8043c8, tableNumber(*engine_.exe, 0x7a2c70, person) + look));
    }
}

void LitbusBattleRanking::makeTitles() {
    const LitbusBattle* const battle = battlePage<LitbusBattle>(engine_);
    for (int l = 0; l < 2; ++l) {
        Text& text = titles_[static_cast<size_t>(l)];
        text.create(800, 22, 2200, 0);
        for (int place = 0; place < count_; ++place) {
            const int person = personAt(place);
            const std::u16string title = battle && person >= 0 ? battle->titleOf(person, l) : std::u16string();
            const bool large = place < 3;
            const size_t length = title.size();
            const int smaller = l == 0 ? 20 : 18;
            text.baseSize = large ? 24 : 20;
            if (length >= (large ? 0x37u : 0x2eu)) text.baseSize = smaller;
            if (length >= (large ? 0x3cu : 0x34u)) text.baseSize = smaller - 2;
            text.setText(title, 0);
        }
        text.setStyle(Text::kOutline, 0xff000000);
        for (int i = 0; i < text.lineCount; ++i) text.line(i).y = 0;  // each is drawn at its row
    }
}

void LitbusBattleRanking::main() {
    while (files.wait(*engine_.loader)) Fiber::yield();
    Screen& screen = engine_.screen();
    open();
    makeTitles();
    shows_ = true;
    int y = 77;
    for (int place = 0; place < std::max(count_, 3); ++place) {  // the three large ones always come (0x5780b9)
        ImageRef& row = *rows_[static_cast<size_t>(place)];
        ImageRef& from = *plates_[place < 3 ? 0 : 1];
        row.refer(from);
        row.setSource(0, from.sourceY, from.sourceWidth, from.sourceHeight);
        showAs(row, 30, 0, 0);
        row.setPlace(0, engine_.height + y);
        slideY(row, y, 45);
        row.move[0].kind = 2;
        row.move[0].delay = static_cast<float>(place * 4);
        y += place < 3 ? (count_ == 11 ? 78 : 82) : (count_ == 11 ? 28 : 30);
    }
    const int background = script().context().records.picture(0, 0).picture;
    if (background != kBlackPicture) {
        screen.initPicture(1, -1);
        screen.showPicture(background, 20);
    }
    showAs(*sheet_, 30, 0, 0);
    sheet_->setPlace(0, 0);
    followSkipping(list_);
    for (bool appears = true;;) {
        Fiber::yield();
        if (appears) {
            if (sheet_->stateNow() != -1 && sheet_->alpha.edgeLength != 0.0f && sheet_->visible) continue;
            since_ = clock();
            clearHurry();
            script().marks.skipAsked = script().marks.skipping = false;
            appears = false;
            continue;
        }
        languageKey();
        wholeKey();
        if (goOnPressed() || hurried()) break;
        if (script().marks.autoMode == 1 && engine_.logVoice().readingTime() != 0 && clock() - since_ >= 600) break;
        if (script().rewindBegins()) {
            end();
            script().goBack(false);
            return;
        }
    }
    black_.put(255);
    black_.rise(30);
    while (changes(black_)) Fiber::yield();
    screen.initPicture(1, -1);
    screen.showPicture(kBlackPicture, 1);
    shows_ = false;
    screen.showPicture(background, 30);
    LitbusEffect::goOn();
}

void LitbusBattleRanking::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::SceneOver || !shows_) return;
    list_.draw();
    for (int place = 0; place < count_; ++place) drawRow(place);
    if (const int black = valueOf(black_); black != 0) plate(0, std::min(black, 255));
}

void LitbusBattleRanking::drawRow(int place) {
    const int person = personAt(place);
    if (person < 0) return;
    const ExeImage& exe = *engine_.exe;
    Image& row = *rows_[static_cast<size_t>(place)];
    row.params.color2 = 0;
    // What the row says about its person: 0 up, 1 down, 2 as before, 3 nothing.
    int mark = 3;
    if (first_ >= 0 && second_ >= 0 && (person == first_ || person == second_)) {
        mark = 2;
        if (changed_ != 0) {
            const int a = variable(kVarPlace + first_), b = variable(kVarPlace + second_);
            if (a != b) mark = (a < b) == (person == second_) ? 1 : 0;
        }
        const float turn = static_cast<float>(milliseconds() + 1000) * 3.14159274f / 1000.0f;
        const int white = 128 - static_cast<int>(static_cast<float>(std::cos(static_cast<double>(turn))) * -127.0f);
        row.params.color2 = white == 0 ? 0 : static_cast<uint32_t>(std::min(white, 255)) << 24 | 0xffffff;
    }
    row.draw(255);
    const int x = static_cast<int>(row.drawX() + 64.0f), y = static_cast<int>(row.drawY());
    const int alpha = row.alphaNow(255);
    const auto part = [&](Image& image, uint32_t table, int index, int atX, int atY) {
        cutTo(image, cutAt(exe, table, index));
        image.setPlace(atX, atY);
        image.drawPlain(alpha);
    };
    const bool large = place < 3;
    const size_t kind = large ? 0 : 1;
    Text& titles = titles_[english() ? 1 : 0];
    part(*numbers_[kind], large ? 0x804330 : 0x804200, place, x + 36, y + (large ? 16 : -2));
    part(*changes_[kind], large ? 0x804298 : 0x804168, mark, x + 108, y + (large ? 22 : 4));
    if (large) {
        Image& portrait = *portraits_[static_cast<size_t>(place)];
        portrait.setPlace(x + 162, y + 2);
        portrait.drawPlain(alpha);
    }
    int badgeX = x + 512;
    if (place < titles.lineCount) {
        TextLine& line = titles.line(place);
        const TextGlyph* const glyphs = titles.glyphs(line);
        line.x = static_cast<int16_t>(x + (large ? 312 : 164));
        const int size = glyphs && line.glyphs > 0 ? glyphs->size : 24;
        line.top = static_cast<float>(large ? y + 8 : y + 2 + (24 - size) / 2);
        if (glyphs && line.width != 0 && line.glyphs != 0 && alpha != 0) titles.drawLine(line, alpha, true);
        if (!large) {  // behind the longest one of the small rows
            badgeX = x + 630;
            for (int i = 3; i < std::min(count_, titles.lineCount); ++i) badgeX = std::max(badgeX, x + 172 + titles.line(i).width);
            badgeX = std::min(badgeX, engine_.width - 190);
        }
    }
    Image& badge = *badge_[kind];
    cutTo(badge, cutAt(exe, large ? 0x8042b8 : 0x804188, person));
    // The whole width of what its sheet shows (+0x46c), whatever the table says: 0x578bfe, 0x578e5e.
    badge.sourceWidth = badge.width = static_cast<float>(badge.ownWidth);
    badge.setPlace(badgeX, y + (large ? 36 : 2));
    badge.draw(alpha);
}

}  // namespace nyan::luca

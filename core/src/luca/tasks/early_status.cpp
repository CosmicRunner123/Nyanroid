#include "nyan/luca/tasks/early_status.hpp"

#include <algorithm>
#include <cstdio>

#include "nyan/luca/battle_words.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

// The exe's tables and texts.
constexpr uint32_t kOrder = 0x79f790;          // the fighters as their tabs stand
constexpr uint32_t kPortraits = 0x79f75c;
constexpr uint32_t kCostumes = 0x769760;       // which picture more, by a variable: one fighter has several
constexpr uint32_t kTabRects = 0x8020f8;       // two rectangles each, dark and lit; the last one is an empty tab's
constexpr uint32_t kNameRects = 0x8020a8, kRankRects = 0x802010;
constexpr uint32_t kIcons = 0x7a5a98;          // tags of small pictures in the text
constexpr uint32_t kBetween = 0x7685f8, kLetters = 0x79f73c, kClosed = 0x795570, kClosedEnglish = 0x79557c;
constexpr uint32_t kThingsScript = 0x7a28c8, kPartsScript = 0x7a28d4;

constexpr int kSheet = 0xfa34, kTabs = 0xfa46, kNames = 0xfa43, kRanks = 0xfa45;
constexpr int kPanelWidth = 470, kPanelHeight = 522, kTabWidth = 40, kTabHeight = 48, kTabY = 475;
constexpr int kTextWidth = 0x198;
constexpr int kWithCostumes = 8, kCostume = 0x1795;

// The variables, each with a row of 15 fighters.
constexpr int kInRanking = 0x18f6, kRank = 0x1933, kFirstPart = 0x1f51, kSecondPart = 0x1f60, kNumbers = 0x1f6f;
constexpr int kFirstThing = 0x1905, kRow = 15;

constexpr uint64_t kClose = bits(Key::Cancel, Key::Escape, Key::X);
constexpr uint64_t kPrevious = bits(Key::PadL1, Key::Left, Key::Z, Key::PageUp), kNext = bits(Key::PadR1, Key::Right, Key::C, Key::PageDown);
constexpr uint64_t kTurning = bits(Key::PadL1, Key::Left, Key::Z, Key::PadR1, Key::Right, Key::C);  // 0xca0, 0xa0000: without the page keys

float real(int value) { return static_cast<float>(value); }

}  // namespace

EarlyStatus::EarlyStatus(Engine& engine)
    : Task(*engine.tasks), engine_(engine), pictures_(engine), portraits_(engine), slide_(engine), hints_(engine), titles_{Text(engine), Text(engine)},
      things_{Text(engine), Text(engine)}, letters_(engine) {}

int32_t EarlyStatus::variable(int number) const { return engine_.script().variable(number); }
BattleWords& EarlyStatus::words() const { return engine_.script().commands().battleWords; }

void EarlyStatus::init() {
    for (Text& text : titles_) {
        text.create(kTextWidth, 2, 200);
        text.baseSize = 20;
        text.lineSpacing = 2;
        text.setStyle(Text::kOutline, 0xff000000);
    }
    for (size_t l = 0; l < things_.size(); ++l) {
        things_[l].create(kTextWidth, 3, 300);
        things_[l].baseSize = l == 0 ? 20 : 16;
        things_[l].lineSpacing = l == 0 ? 6 : 10;
        things_[l].setStyle(Text::kOutline, 0xff000000);
    }
    if (const auto id = engine_.files->find(FileKind::Images, engine_.exe->string(kLetters))) letters_.open(*id);
    // The exe walks these two scripts with cBattle's start (0x56b2b0). Each has nothing but one command.
    for (const uint32_t name : {kThingsScript, kPartsScript}) {
        const auto file = engine_.scriptMachine().scripts().script(engine_.exe->string(name));
        if (!file) continue;
        const ByteSpan data = file->data();
        if (data.size() < 4) continue;
        const int flags = data[3];
        const size_t head = 4 + (flags & 1 ? 2u : 0u) + (flags & 2 ? 2u : 0u);
        if (head >= data.size()) continue;
        OperandReader in(data.subspan(head), engine_.scriptMachine().dialect());
        in.i16();
        const int function = in.i16();
        words().read(function, in);
    }
}

void EarlyStatus::onStart() {
    takesInput = true;
    tasks().findActive();
    shown_ = false;
    hints_.setUp(GuideButtons::kRight);
    hints_.add(0, bit(Key::Cancel), {utf8ToUtf16(engine_.exe->string(kClosed)), utf8ToUtf16(engine_.exe->string(kClosedEnglish)), {}}, 0, -1);
    hints_.setColours(0xffbe8214, 0xffa0640a);
    hints_.setTextColours({0xffffffff, 0xffffffff, 0}, {0x50be8214, 0x50a0640a}, {0x50ffffff, 0x50ffffff, 0});
}

void EarlyStatus::openPictures() {
    const auto open = [](ImageList& list, int id) {
        Image* image = list.open(id);
        return image ? list.track(*image) : PicturePointer<Image>();
    };
    const auto cut = [this](ImageList& list, float u, float v, int w, int h) {
        if (!sheet_) return PicturePointer<Image>();
        Image& image = list.add(*sheet_);
        image.setSource(u, v, real(w), real(h));
        image.setSize(w, h);
        return list.track(image);
    };
    for (auto& tab : tabs_) tab = pictures_.track(pictures_.addRef());
    sheet_ = open(pictures_, kSheet);
    tabSheet_ = open(pictures_, kTabs);
    panel_ = cut(pictures_, 0.0f, 0.0f, kPanelWidth, kPanelHeight);
    now_ = portraits_.track(portraits_.add());
    before_ = portraits_.track(portraits_.add());
    glass_ = cut(portraits_, 480.0f, 30.0f, 428, 430);
    lit_ = pictures_.track(pictures_.addRef());
    names_ = open(portraits_, kNames);
    ranks_ = open(portraits_, kRanks);
    digits_ = cut(portraits_, 922.0f, 0.0f, 12, 20);
}

// 0x47cd50: the small pictures before the things' names.
void EarlyStatus::giveIcons() {
    for (Text& text : things_) {
        TextIcons& icons = text.icons[0];
        icons.loaded = letters_.stateNow() != -1;
        icons.picture = letters_.textures[0].texture();
        icons.first = 0;
        icons.width = icons.height = 18;
        icons.count = icons.loaded ? static_cast<int16_t>(letters_.canvasWidth() / 18) : int16_t{0};
        icons.outlined = 1;
        icons.coloured = 0;
    }
}

// ---- a page

namespace {
std::array<int, 4> rectAt(const ExeImage& exe, uint32_t at) {
    std::array<int, 4> r{};
    for (uint32_t i = 0; i < 4; ++i) r[i] = static_cast<int16_t>(exe.u16(at + i * 2));
    return r;
}
void cutTo(Image& image, const std::array<int, 4>& r) {
    image.setSource(real(r[0]), real(r[1]), real(r[2]), real(r[3]));
    image.setSize(r[2], r[3]);
}
int numberAt(const ExeImage& exe, uint32_t table, int index) { return static_cast<int>(exe.u32(table + static_cast<uint32_t>(index) * 4)); }
}  // namespace

bool EarlyStatus::portraitMoves() const {
    const Image* const image = now_.get();
    return image && image->stateNow() != -1 && image->visible && image->move[0].kind < 20 && (image->move[0].frames > 0 || image->move[0].delay != 0.0f);
}

void EarlyStatus::change(int direction) {
    Image *const now = now_.get(), *const before = before_.get(), *const panel = panel_.get();
    if (!now || !before || !panel) return;
    const ExeImage& exe = *engine_.exe;
    if (direction != 0) before->open(now->picture);
    int picture = numberAt(exe, kPortraits, fighter());
    if (const int costume = variable(kCostume); fighter() == kWithCostumes && costume >= 0 && costume < 4) picture += numberAt(exe, kCostumes, costume);
    now->open(picture);
    const int panelX = static_cast<int>(panel->drawX()), panelY = static_cast<int>(panel->drawY());
    for (Image* image : {now, before}) {
        // As far as the box with the things.
        image->params.clip = {static_cast<int16_t>(panelX + 8), 32, 450, 436};
        image->params.clipKind = 0;
    }
    const int panelWidth = static_cast<int>(panel->width);
    const float atX = real(panelX + panelWidth - static_cast<int>(now->width) + 94), atY = real(panelY + static_cast<int>(panel->height) - static_cast<int>(now->height));
    if (direction == 0) {
        now->show(0);
        now->setPlace(atX, atY);
    } else {
        const float way = real(direction < 0 ? -panelWidth : panelWidth);
        now->show(15);
        now->setPlace(atX + way, atY);
        now->moveTo(atX, atY, 20);
        before->show(0);
        before->setPlace(atX, atY);
        before->moveTo(atX - way, atY, 20);
        before->fadeOut(20);
    }
    now->move[0].kind = before->move[0].kind = 2;
    if (Image* names = names_.get()) {
        cutTo(*names, rectAt(exe, kNameRects + static_cast<uint32_t>(fighter()) * 8));
        names->setPlace(panelX + 19, panelY + 108);
        names->show(0);
    }
    // (Without a rank the one of the page before stays: exe.)
    if (const int rank = variable(kRank + fighter()); rank >= 0 && ranks_) {
        cutTo(*ranks_, rectAt(exe, kRankRects + static_cast<uint32_t>(rank) * 8));
        ranks_->setPlace(panelX + 377, panelY + 111);
        ranks_->show(0);
    }
    fillTexts();
}

void EarlyStatus::fillTexts() {
    const ExeImage& exe = *engine_.exe;
    const std::u16string between = utf8ToUtf16(exe.wideString(kBetween));
    for (int l = 0; l < 2; ++l) {
        Text& text = titles_[static_cast<size_t>(l)];
        text.clear();
        text.setText(words().title(variable(kFirstPart + fighter()), variable(kSecondPart + fighter()), l, between), -1);
    }
    for (Text& text : things_) text.clear();
    for (int i = 0; i < 3; ++i) {
        const BattleWords::Thing* const thing = words().thing(variable(kFirstThing + kRow * i + fighter()) & 0xff);
        if (!thing) continue;
        const std::u16string icon = utf8ToUtf16(exe.wideString(exe.u32(kIcons + static_cast<uint32_t>(std::max<int>(thing->icon, 0)) * 4)));
        things_[0].setText(icon + thing->name[0]);
        things_[1].setText(icon + u" " + thing->name[1]);
    }
}

void EarlyStatus::turn(int by) {
    engine_.sound->system().play({.id = 6, .mode = -1});
    page_ += by;
    if (page_ < 0) page_ = count_ - 1;
    if (page_ >= count_) page_ = 0;
    change(by);
}

// ---- the frames

void EarlyStatus::main() {
    openPictures();
    const ExeImage& exe = *engine_.exe;
    Image* const panel = panel_.get();
    if (!panel || !tabSheet_ || !lit_) return;  // (the game's pictures are missing)
    shown_ = true;
    giveIcons();
    panel->show(0);
    panel->setPlace((width - static_cast<int>(panel->width)) / 2, (height - static_cast<int>(panel->height)) / 2);
    if (Image* glass = glass_.get()) {
        glass->show(0);
        glass->parent = panel;
        glass->setPlace(18, 30);
    }
    const auto place = [&](ImageRef& tab, uint32_t rect, int at) {
        tab.refer(*tabSheet_);
        cutTo(tab, rectAt(exe, rect));
        tab.show(0);
        tab.parent = panel;
        tab.setPlace(at * kTabWidth, kTabY);
    };
    for (int i = 0; i < kFighters; ++i) place(*tabs_[static_cast<size_t>(i)], kTabRects + kFighters * 16, i);
    count_ = 0;
    fighters_ = {};
    for (int i = 0; i < kFighters; ++i) {
        const int who = numberAt(exe, kOrder, i);
        if (variable(kInRanking + who) == 0) continue;
        fighters_[static_cast<size_t>(count_)] = who;
        place(*tabs_[static_cast<size_t>(count_)], kTabRects + static_cast<uint32_t>(who) * 16, count_);
        tabAreas_.add(count_, {panel->drawX() + real(count_ * kTabWidth), panel->drawY() + real(kTabY), real(kTabWidth), real(kTabHeight)});
        ++count_;
    }
    place(*lit_, kTabRects + 8 + static_cast<uint32_t>(fighter()) * 16, page_);
    change(0);
    slide_.slideIn(0);

    Input& input = *engine_.input;
    Pointers& pointers = input.pointers;
    const auto usePointer = [&] {
        if (pointers.down() || pointers.tapped() || pointers.flickX() != 0.0f || pointers.flickY() != 0.0f) pointers.use(0);
    };
    bool first = true;
    do {
        Fiber::yield();
        if (slide_.step(true)) continue;
        if (first && engine_.options->snapPointer == 2) {
            input.moveCursor({static_cast<float>(static_cast<int>(lit_->drawX() + real(static_cast<int>(lit_->width) / 2))),
                              static_cast<float>(static_cast<int>(lit_->drawY() + real(static_cast<int>(lit_->height) / 2)))});
        }
        first = false;
        hints_.update(true);
        if (input.keys.isPressed(kClose) || pointers.flicksDown() || hints_.pressed(0) || input.mouse.right.clicked()) {
            slide_.slideOut();
            break;
        }
        if (hasFocus()) engine_.languageIndicator().nextLanguage();
        if (pointers.tapped() || pointers.pressed() || pointers.anyPress() || pointers.down()) {
            const int tab = tabAreas_.under(pointers, {x(), y()});
            if (tab >= 0 && tab < count_ && tab != page_) {
                engine_.sound->system().play({.id = 3, .mode = -1});
                page_ = tab;
                change(0);
                pointers.useFlick();
            }
            if (tab != -1) continue;
        }
        // A turned page rests before the wheel turns the next one, and a flick counts once.
        const Keys& keys = input.keys;
        const bool held = keys.isHeld(kTurning), moves = portraitMoves();
        const int side = input.mouse.sideWheel;
        if (keys.isRepeated(kPrevious) || (pointers.flicksRight() && !held) || (side > 0 && !moves)) {
            const bool byFlick = pointers.flicksRight();
            if (keys.isHeld(bit(Key::PageUp))) input.hideCursor();
            turn(-1);
            if (byFlick) usePointer();
        } else if (keys.isRepeated(kNext) || (pointers.flicksLeft() && !held) || (side < 0 && !moves)) {
            const bool byFlick = pointers.flicksLeft();
            if (keys.isHeld(bit(Key::PageDown))) input.hideCursor();
            turn(1);
            if (byFlick) usePointer();
        }
    } while (slide_.state != SlideScreen::SlidingOut);
    engine_.sound->system().play({.id = 2, .mode = -1});
    while (slide_.step(true)) Fiber::yield();
}

// ---- drawing

void EarlyStatus::prepareDraw() {
    if (!shown_ || !tabSheet_ || !lit_) return;
    for (int i = 0; i < kFighters; ++i) {
        if (ImageRef* tab = tabs_[static_cast<size_t>(i)].get()) tab->visible = i != page_;
    }
    cutTo(*lit_, rectAt(*engine_.exe, kTabRects + 8 + static_cast<uint32_t>(fighter()) * 16));
    lit_->setPlace(page_ * kTabWidth, kTabY);
}

void EarlyStatus::drawNumber(int x, int y, int value) {
    char digits[16];
    std::snprintf(digits, sizeof digits, "%3d", value);  // 0x79f74c
    for (const char* c = digits; *c != 0; ++c, x += 13) {
        const int digit = *c - '0';
        if (digit < 0 || digit > 9) continue;
        cutTo(*digits_, {922, digit * 20, 12, 20});
        digits_->setPlace(x, y);
        digits_->drawPlain(0xff);
    }
}

void EarlyStatus::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_ || !panel_ || !digits_) return;
    engine_.canvas->fillRectAtTask(0, 0, width, height, 0xa0000000, 1);
    pictures_.draw();
    portraits_.draw();
    const int panelX = static_cast<int>(panel_->drawX()), panelY = static_cast<int>(panel_->drawY());
    const size_t l = engine_.language == Language::English ? 1 : 0;
    Text& title = titles_[l];
    title.x = panelX + 0x1c;
    title.y = panelY + (title.lineCount == 1 ? 0x40 : 0x34);
    title.scroll.put(0.0f);
    title.draw(0xff);
    Text& things = things_[l];
    things.x = panelX + 0x20;
    things.y = panelY + (l == 0 ? 0x180 : 0x182);
    things.scroll.put(0.0f);
    things.draw(0xff);
    for (int i = 0; i < 7; ++i) drawNumber(panelX + 0x8e, panelY + 0xc3 + i * 22, variable(kNumbers + kRow * i + fighter()));
    hints_.draw(0xff);
}

}  // namespace nyan::luca

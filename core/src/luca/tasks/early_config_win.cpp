// The settings of LITBUS_WIN32.exe: the window around the nine pages (early_config_win.hpp).
#include "nyan/luca/tasks/early_config_win.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/stage.hpp"

namespace nyan::luca {

using namespace early_config;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kCloseSound = 2, kPageSound = 6;
constexpr int kTurnFrames = 16;
constexpr int kFirstTab = 0x26;                        // areas: 0 and 1 are the arrows
constexpr int kTabsX[2] = {213, 233};                  // where the pictures of all tabs lie
constexpr uint32_t kTabRects = 0x801f80;               // x, y, width, height of each tab, first the Japanese nine
constexpr uint32_t kClosed = 0x795570, kClosedEnglish = 0x79557c, kInitialize = 0x795584, kInitializeEnglish = 0x79559c;
constexpr uint32_t kSampleVoice = 0x796be8, kSampleVoiceEnglish = 0x796bd8, kFaces = 0x79d210;
constexpr uint64_t kClose = bits(Key::Cancel, Key::Escape, Key::X);
constexpr uint64_t kForward = bits(Key::PadR1, Key::PageDown, Key::C);
constexpr uint64_t kBackward = bits(Key::PadL1, Key::PageUp, Key::Z);
constexpr uint32_t kHintGround = 0xffff5a28;
// The page's frame, on the sheet 0xfa1a (0x9c4d00).
constexpr std::array<Parts::Cell, 9> kPageFrame{{{0, 0x20, 0x1a, 0x1a}, {0x1a, 0x20, 0x18, 0x1a}, {0x32, 0x20, 0x1a, 0x1a},
                                                 {0, 0x3a, 0x1a, 0x18}, {0x1a, 0x3a, 0x18, 0x18}, {0x32, 0x3a, 0x1a, 0x18},
                                                 {0, 0x52, 0x1a, 0x1a}, {0x1a, 0x52, 0x18, 0x1a}, {0x32, 0x52, 0x1a, 0x1a}}};

float real(int value) { return static_cast<float>(value); }

}  // namespace

EarlyConfigWin::Page::Page(Services& services) : hints(services) { scroll.services = &services; }

EarlyConfigWin::EarlyConfigWin(Engine& engine)
    : Task(*engine.tasks),
      engine_(engine),
      host_(makeOptionsHost(engine)),
      pictures_(engine),
      parts_(engine),
      hints_(engine),
      slide_(engine),
      sample_(engine) {
    mover_.services = &engine;
    reveal_.rules = textRulesFor(engine.game);
    // 0x52a690 makes them, the functions 0x52c6c0, 0x52c860, 0x52c9f0, 0x52cb10 and 0x52cc50 draw them.
    notes_.push_back({0, 2, 0x14, 24, 3, {0x79c988, 0x79ca50}, {}});
    notes_.push_back({2, 1, 0x20, 24, 3, {0x79ccf0, 0x79ce48}, {}});
    notes_.push_back({2, 2, 0x20, 28, 3, {0x79cdd0, 0x79cee0}, {}});
    notes_.push_back({6, 3, 0x14, 28, 2, {0x79d540, 0x79d5e8}, {}});
    notes_.push_back({7, 0, 0x14, 24, 2, {0x79d720, 0x79d920}, {}});
    notes_.push_back({7, 1, 0x14, 24, 2, {0x79d7a8, 0x79d970}, {}});
    notes_.push_back({7, 2, 0x14, 24, 2, {0x79d838, 0x79d9c8}, {}});
    notes_.push_back({7, 3, 0x14, 24, 2, {0x79d8c0, 0x79da24}, {}});
    notes_.push_back({8, 4, 0x14, 28, 2, {0x79dc30, 0x79dc80}, {}});
}

EarlyConfigWin::~EarlyConfigWin() = default;

Options& EarlyConfigWin::options() const { return *engine_.options; }
int EarlyConfigWin::language() const { return engine_.language == Language::Japanese ? 0 : 1; }

int& EarlyConfigWin::valueOf(const Row& row) const {
    Options& all = options();
    if (row.spec.character < 0) return row.spec.value(all);
    const size_t character = static_cast<size_t>(row.spec.character);
    if (all.characterVolume.size() <= character) all.characterVolume.resize(character + 1, Options::kFull);
    return all.characterVolume[character];
}

std::u16string EarlyConfigWin::text(uint32_t address) const {
    return address == 0 ? std::u16string() : utf8ToUtf16(engine_.exe->string(address));
}

void EarlyConfigWin::sound(int number) const { engine_.sound->system().play({.id = number, .mode = -1}); }
void EarlyConfigWin::save() { host_->settingsChanged(); }

void EarlyConfigWin::init() { takesInput = true; }

void EarlyConfigWin::listFiles(FileList& files) {
    for (const int picture : {0xfa19, 0xfa1a, 0xfa1b, 0xfa1c, 0xfa1e, 0xfa20, 0xfa74}) files.add(FileKind::Images, picture);
}

// 0x52a3a0. What the exe writes into the actions here is done by Input from the same numbers (Keys::applyOptions).
void EarlyConfigWin::frameStartSecond() {
    const Options& o = options();
    if (soundOutput_ < 0) soundOutput_ = o.soundOutput;
    engine_.fonts->keywords.marked = o.keywordMarks != 0;  // (one and the same number in the exe, 0x88e5a8)
    InputOptions input;
    input.r1 = o.skipKeyToggles;
    input.l1 = o.rewindKeyToggles;
    input.right = o.rightKey;
    input.left = o.leftKey;
    input.up = o.upKey;
    input.pageUp = o.pageUpKey;
    input.start = o.saveKey;
    input.stick = 0;                 // (+0x58, which no page changes)
    input.stickIsDirection = false;  // no menu of the exe asks for the stick as a direction
    input.wheelUp = o.wheelUp;
    input.wheelDown = o.wheelDown;
    input.mouseGestures = o.gestures != 0;
    input.swipeSkips = o.skipAll;
    input.swipeDirection = o.dragReversed;
    input.wheelTurnsPages = o.wheelTurnsPages != 0;
    engine_.input->setOptions(input);
}

void EarlyConfigWin::beforeFibers() {
    if (hasFocus() && engine_.languageIndicator().nextLanguage()) restartSample();  // (the row of the languages doesn't: 0x4c67d0)
}

void EarlyConfigWin::resetFields() { shown_ = false; }

// ---- opening --------------------------------------------------------------------------------------------------------

void EarlyConfigWin::openPictures() {
    const auto open = [](ImageList& list, auto&& name) {
        Image* image = list.open(name);
        return image ? list.track(*image) : PicturePointer<Image>();
    };
    const auto cut = [this](float u, float v, int w, int h) {
        if (!sheet_) return PicturePointer<Image>();
        Image& image = parts_.add(*sheet_);
        image.setSource(u, v, real(w), real(h));
        image.setSize(w, h);
        return parts_.track(image);
    };
    sampleGround_ = open(parts_, 0xfa1b);
    sheet_ = open(parts_, 0xfa1a);
    if (Image* ground = pictures_.open(0xfa19)) ground->show(0);
    tabs_ = open(parts_, 0xfa1c);
    chosenTab_ = open(parts_, 0xfa1e);
    // (The exe opens 0xfa20 and 0xfa74, too, and never shows them.)
    leftArrow_ = cut(0x108, 0x26, 0x1c, 0x28);
    rightArrow_ = cut(0x13a, 0x26, 0x1c, 0x28);
    toRight_ = cut(0x166, 0x22, 0x50, 0x40);
    toLeft_ = cut(0x1ba, 0x22, 0x50, 0x40);
    faces_ = open(parts_, std::string_view(engine_.exe->string(kFaces)));
}

void EarlyConfigWin::makePages() {
    pages_.clear();
    int number = 0;
    for (std::vector<RowSpec>& specs : pageRows()) {
        auto page = std::make_unique<Page>(engine_);
        page->rowHeight = number == 3 || number == 4 ? 70 : 60;
        int y = kFirstRow;
        for (RowSpec& spec : specs) {
            Row row;
            row.y = y;
            row.height = page->rowHeight - 4;
            for (size_t l = 0; l < 2; ++l) {
                for (size_t line = 0; line < 2; ++line) row.name[l][line] = text(spec.name[l][line]);
                std::vector<int> widths;
                for (const uint32_t one : spec.choices[l]) {
                    row.choices[l].push_back(text(one));
                    const TextFont* font = engine_.fonts->find(spec.smallSize());
                    widths.push_back(font ? engine_.fonts->width(*font, real(spec.smallSize()), row.choices[l].back()) : 1);
                }
                const bool english = l == 1;
                switch (spec.kind) {
                    case RowKind::Choices: row.cells[l] = spec.byWidth[l] ? choiceCells(widths) : choiceCells(spec.count()); break;
                    case RowKind::Steps: row.cells[l] = stepCells(spec.count(), english); break;
                    default: row.cells[l] = sliderCells(spec.count(), english); break;
                }
            }
            row.spec = std::move(spec);
            page->rows.push_back(std::move(row));
            y += page->rowHeight;
        }
        page->count = static_cast<int>(page->rows.size());
        page->bottom = y;
        openPage(*page);
        pages_.push_back(std::move(page));
        ++number;
    }
}

void EarlyConfigWin::addHints() {
    const GuideButtons::Texts close{text(kClosed), text(kClosedEnglish), {}};
    const GuideButtons::Texts initialize{text(kInitialize), text(kInitializeEnglish), {}};
    hints_.setUp(GuideButtons::kRight);
    hints_.add(0, bit(Key::Cancel), close, 0, -1);
    const auto colour = [](GuideButtons& row) {
        row.setColours(kHintGround, kHintGround);
        row.setTextColours({0xffffffff, 0xffffffff, 0}, {0x50ff5a28, 0x50ff5a28}, {0x50ffffff, 0x50ffffff, 0});
    };
    colour(hints_);
    for (size_t p = 0; p < pages_.size(); ++p) {
        GuideButtons& row = pages_[p]->hints;
        row.setUp(GuideButtons::kLeft);
        if (p == 4) row.add(0x3e9, bit(Key::Decide), {text(kSampleVoice), text(kSampleVoiceEnglish), {}});
        row.add(1000, bit(Key::PadX), initialize, 4, -1);  // 0x4cbeb0, when it is drawn for the first time
        colour(row);
    }
}

void EarlyConfigWin::onStart() {
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) fail("Luca System: the settings can't be read from this build of the exe");
    tasks().findActive();
    openPictures();
    // The sample text (0x4c5f60).
    const Style& style = *engine_.style;
    sample_.create(width, 1, style.keptLines * 2, 0);
    sample_.setShadow(0, 0, 0);
    sample_.baseColour = style.messageColor;
    sample_.paletteColours = sampleColours_.data();
    restartSample();
    makePages();
    addHints();
    for (Note& note : notes_) {
        for (size_t l = 0; l < 2; ++l) {
            note.text[l] = std::make_unique<Text>(engine_);
            Text& t = *note.text[l];
            t.create(0x454, note.lines, style.keptLines * 2, 0);
            t.language = static_cast<int>(l);
            t.baseSize = l == 0 ? 28 : note.size;
            t.baseColour = 0xff000000;
            if (note.page == 6) t.lineSpacing = 8;
            // (One of them lies in the exe as UTF-16.)
            t.setText(note.address[l] == 0x79cee0 ? utf8ToUtf16(engine_.exe->wideString(note.address[l])) : text(note.address[l]));
        }
    }
    areas_.add(0, {0.0f, real((height - 80) / 2), 60.0f, 80.0f});
    areas_.add(1, {real(width - 30), real((height - 80) / 2), 30.0f, 80.0f});
    for (int p = 0; p < static_cast<int>(pages_.size()); ++p) {
        TouchAreas::Area area;
        area.id = kFirstTab + p;
        area.box = [this, p] {
            const uint32_t at = kTabRects + static_cast<uint32_t>(p + language() * 9) * 8;
            const auto number = [this](uint32_t address) { return static_cast<float>(static_cast<int16_t>(engine_.exe->u16(address))); };
            return TouchAreas::Box{number(at) + real(kTabsX[language()]), 0.0f, number(at + 4), 54.0f};
        };
        areas_.add(std::move(area));
    }
    page_ = std::clamp(page_, 0, static_cast<int>(pages_.size()) - 1);
    mover_.fader.reset();
    mover_.fader.put(real(page_ * width));
    if (row_ >= 0) pages_[static_cast<size_t>(page_)]->chosen = std::min(row_, pages_[static_cast<size_t>(page_)]->count - 1);
    arrowsSince_ = engine_.clock->counter();
    engine_.clock->countNextAsOne();
    shown_ = true;
}

// ---- what the player does -------------------------------------------------------------------------------------------

// A tab under the finger. While the finger stays down on them nothing else happens.
bool EarlyConfigWin::turnByTab() {
    Pointers& pointers = engine_.input->pointers;
    const Page& now = *pages_[static_cast<size_t>(page_)];
    if (now.holdsValue) return false;
    const Pointer& first = pointers[0];
    const int area = first.used ? -1 : areas_.at(first.position);
    const bool tapped = first.tap && !first.used && !first.usedTap;
    // 0x52cef0 to 0x52cfcf: a tap, a finger that has just come to rest, or one that rests and is drawn along the tabs.
    const bool along = pointers.steady() && std::fabs(pointers.dragY()) < std::fabs(pointers.dragX());
    if (tapped || pointers.firstPress() || along) {
        const bool drawnDown = first.start.x >= 0.0f && first.start.x < real(width) && first.start.y >= 0.0f && first.start.y < 4.0f &&
                               std::fabs(pointers.dragX()) <= std::fabs(pointers.dragY());
        if (!GuideButtons::anyBusy(engine_) && !hints_.anyPressed() && now.barHeld == 0 && area >= kFirstTab && !drawnDown) {
            if (page_ != area - kFirstTab) {
                page_ = area - kFirstTab;
                mover_.fader.finish();
                mover_.fader.glide(real(width * page_), kTurnFrames);
                sound(kPageSound);
            }
            tabHeld_ = true;
        }
    }
    return tabHeld_ && pointers.down();
}

bool EarlyConfigWin::snapToChoice() {
    Page& page = *pages_[static_cast<size_t>(page_)];
    const Row& row = page.rows[static_cast<size_t>(page.chosen)];
    const auto& places = row.cells[static_cast<size_t>(language())].touch;
    const int place = placeOf(row.spec, valueOf(row));
    if (place < 0 || place >= static_cast<int>(places.size())) return false;
    const Cells::Span& span = places[static_cast<size_t>(place)];
    engine_.input->moveCursor({static_cast<float>(static_cast<int>(real(span.width) * 0.5f + real(span.x + kPageX))),
                               static_cast<float>(static_cast<int>(real(page.rowHeight) * 0.5f + real(row.y)))});
    return true;
}

void EarlyConfigWin::turn(int by) {
    Input& input = *engine_.input;
    if (input.keys.isHeld(bit(by > 0 ? Key::PageDown : Key::PageUp))) input.hideCursor();
    sound(kPageSound);
    input.pointers.useFlick();
    page_ += by;
    mover_.fader.glide(real(width * page_), kTurnFrames);
    while (mover_.busy()) {
        arrowsSince_ = engine_.clock->counter();
        Fiber::yield();
    }
    const int count = static_cast<int>(pages_.size());
    if (page_ < 0) page_ = count - 1;
    if (page_ >= count) page_ = 0;
    mover_.fader.put(real(width * page_));
}

void EarlyConfigWin::main() {
    tabHeld_ = false;
    slide_.slideIn(16);
    for (bool snaps = true, yields = false;; yields = true) {
        if (yields) Fiber::yield();
        Input& input = *engine_.input;
        if (turnByTab()) continue;
        tabHeld_ = false;
        if (slide_.step(true)) {
            engine_.images->framesStandStill = false;  // [0xee00e2], 0x52d19a
            if (slide_.state == SlideScreen::SlidingOut) break;
            continue;
        }
        if (snaps && options().snapPointer == 2) snaps = !snapToChoice();  // 0x52d1a1: also when it is chosen on the page
        engine_.images->framesStandStill = true;  // 0x52d27a: the page covers what is behind it
        Page& page = *pages_[static_cast<size_t>(page_)];
        if (page.scrolling != 0 || page.barHeld != 0) {
            stepPage(page);
            continue;
        }
        hints_.update(true);
        if (GuideButtons::anyBusy(engine_) || !hasFocus()) continue;
        if (input.keys.isPressed(kClose) || (page.scroll.value() == 0.0f && input.pointers.pullsDown()) || hints_.pressed(0) ||
            input.mouse.right.clicked()) {
            slide_.slideOut();
            break;
        }
        if (mover_.busy()) continue;
        const int area = input.pointers.down() && !page.holdsValue ? areas_.under(input.pointers) : -1;
        if (input.keys.isHeld(kForward) || input.pointers.flicksLeft() || area == 1 || input.mouse.sideWheel < 0) turn(1);
        else if (input.keys.isHeld(kBackward) || input.pointers.flicksRight() || area == 0 || input.mouse.sideWheel > 0) turn(-1);
        else stepPage(page);
    }
    sound(kCloseSound);
    row_ = pages_[static_cast<size_t>(page_)]->chosen;
    engine_.images->framesStandStill = false;  // 0x52d67a
    SoundChannel& voice = engine_.sound->systemVoice(0);  // 0x46bb60(12)
    if (voice.busy()) voice.fadeOut(12);
    while (slide_.step(true)) Fiber::yield();
}

// ---- drawing --------------------------------------------------------------------------------------------------------

void EarlyConfigWin::drawTabs() {
    const int l = language(), count = static_cast<int>(pages_.size());
    const int now = page_ < 0 ? count - 1 : page_ >= count ? 0 : page_;
    // The picture has the Japanese tabs above, the English ones below (the places are the exe's own).
    if (Image* all = tabs_.get()) {
        all->setPlace(kTabsX[l], 0);
        all->drawPlain(0xff);
    }
    if (Image* one = chosenTab_.get()) {
        const uint32_t at = kTabRects + static_cast<uint32_t>(now + l * 9) * 8;
        const auto number = [this](uint32_t address) { return static_cast<int>(static_cast<int16_t>(engine_.exe->u16(address))); };
        const int x = number(at), y = number(at + 2), w = number(at + 4), h = number(at + 6);
        one->setSource(real(x), real(y), real(w), real(h));
        one->setSize(w, h);
        one->setPlace(x + kTabsX[l], 0);
        one->drawPlain(0xff);
    }
}

void EarlyConfigWin::drawPageFrame(int x) {
    if (x + width <= 0 || x >= width || !sheet_) return;
    engine_.parts->windowFrame(*sheet_->texture, kPageFrame, 16, x, kFirstRow, kChoicesWidth + kNameWidth + 8, kViewHeight + 11 - 0x23, 0xff);
}

void EarlyConfigWin::drawArrows() {
    const double now = engine_.clock->counter();
    if (!hasFocus()) arrowsSince_ = now;  // (and turn() does it; a tab doesn't: 0x52dd32, 0x52d3c5)
    if (!hasFocus()) return;
    const double since = now - arrowsSince_;
    const int alpha = since < 0.0 ? 0 : static_cast<int>(static_cast<float>(std::cos((since + 30.0) * kPi / 30.0)) * 127.0f + 128.0f);
    if (Image* right = rightArrow_.get()) {
        right->setPlace(width - static_cast<int>(right->width) - 2, (height - static_cast<int>(right->height)) / 2);
        right->drawPlain(alpha);
    }
    if (Image* left = leftArrow_.get()) {
        left->setPlace(2, (height - static_cast<int>(left->height)) / 2);
        left->drawPlain(alpha);
    }
}

void EarlyConfigWin::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_ || pages_.empty()) return;
    pictures_.draw();
    drawTabs();
    const int scrolled = static_cast<int>(mover_.value()), count = static_cast<int>(pages_.size());
    // The first and the last page stand beyond the other end, too: the pages go round.
    const auto each = [&](auto&& draw) {
        for (int p = 0; p < count; ++p) {
            draw(p, width * p - scrolled + kPageX);
            if (p == 0) draw(p, count * width - scrolled + kPageX);
            if (p == count - 1) draw(p, -(scrolled + width) + kPageX);
        }
    };
    each([this](int, int x) { drawPageFrame(x); });
    each([this](int p, int x) { drawPage(*pages_[static_cast<size_t>(p)], p, x); });
    pages_[static_cast<size_t>(std::clamp(page_, 0, count - 1))]->hints.draw(0xff);
    hints_.draw(0xff);
    drawArrows();
}

void EarlyConfigWin::drawNote(Page& page, int number) {
    if (number == 8 && options().soundOutput == soundOutput_) return;
    const size_t l = static_cast<size_t>(language());
    Note* note = nullptr;
    int highest = 0;
    for (Note& one : notes_) {
        if (one.page != number) continue;
        if (one.row == page.chosen) note = &one;
        highest = std::max(highest, one.text[l]->textHeight() + 12);
    }
    if (!note) return;
    Text& text = *note->text[l];
    const int y = page.bottom + note->gap;
    const uint32_t ground = 0xffaafaff;  // 0x792d68
    const int high = number == 7 ? highest : text.textHeight() + 12;
    engine_.parts->earlyFrame(Parts::EarlyFrame::LongRow, 0, real(page.x + 0x1a), real(y), 0, high, {ground, ground, ground, ground});
    text.x = (0x468 - text.width) / 2 + page.x + 0x10;
    text.y = y + 6;
    text.draw(0xff);
}

// ---- the sample text ------------------------------------------------------------------------------------------------

void EarlyConfigWin::restartSample() {
    samplePhase_ = 0;
    reveal_.finish(true);
}

void EarlyConfigWin::drawSample(int x, int y) {
    const Style& style = *engine_.style;
    const Options& o = options();
    const double now = engine_.clock->counter();
    if (now != sampleDrawn_) {  // two pages that slide past each other both ask for it
        if (samplePhase_ == 0) {
            constexpr uint32_t kTexts[2][2] = {{0x796b10, 0x796b38}, {0x796b50, 0x796b90}};
            const size_t l = static_cast<size_t>(language());
            sample_.clear();
            sample_.basePalette = 1;
            sample_.language = static_cast<int>(l);
            sample_.baseSize = style.textSize[l];
            sample_.setText(text(kTexts[sampleNext_][l]));
            sampleNext_ = 1 - sampleNext_;
            reveal_.setting = o.textSpeed;
            reveal_.language = static_cast<int>(l);
            reveal_.start(sample_, 0, 1, -1, -1);
            samplePhase_ = 1;
        }
        if (samplePhase_ == 1 && !reveal_.running()) {
            int wait = o.baseWait * 30;
            if (o.characterWait != 0) {
                int glyphs = 0;
                for (int i = 0; i < sample_.lineCount; ++i) glyphs += sample_.line(i).mainGlyphs;
                wait += glyphs * o.characterWait * 12 / 16;
            }
            sampleUntil_ = now + wait;
            samplePhase_ = 2;
        }
        if (samplePhase_ == 2 && sampleUntil_ <= now) samplePhase_ = 0;
    }

    Image* const ground = sampleGround_.get();
    const int high = ground ? static_cast<int>(ground->height) : 0;
    if (ground) {
        ground->setPlace(x, y);
        ground->drawPlain(0xff);
    }
    // The faders 0xf08b98 and 0xf08c00 hold 12 and 9 (0x529f30) and never move.
    constexpr int kInsetX = 12, kInsetY = 9;
    const uint32_t strength = std::min(0xffu * static_cast<uint32_t>(o.windowTransparency) / 0xffu, 0xffu);
    const uint32_t window = strength << 24 | 0x3c0000;
    engine_.canvas->fillRectAtTask(real(x + kInsetX), real(y + kInsetY), 1136.0f, real(high - 24), window, kModeNormal);
    reveal_.step(engine_.clock->units());
    sampleColours_ = {style.messageColor, o.readTexts == 1 ? style.messageColor : style.readColor(o.readColour, o.readColourSet)};
    sample_.x = x + 20 + kInsetX;
    sample_.y = (high - sample_.textHeight() - 24) / 2 + y + kInsetY;
    KeywordLook& look = engine_.fonts->keywords;
    const KeywordLook before = look;
    if (o.keywordMarks != 0) {
        look.chosen = 1;
        look.glow = 0xff;
        look.colour = sampleColours_[1];
        look.textColour = style.messageColor;
    }
    sample_.draw(0xff);
    look = before;
    sampleDrawn_ = now;
}

}  // namespace nyan::luca

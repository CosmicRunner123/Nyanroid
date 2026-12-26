// task::cShortcutMenuMinimum of CARTAGRA.exe: 0x14037a1c0 to 0x14037c410, and its slots 0x140360720 and 0x1403626b0.
// The other exes have no such class; nothing here is checked against them.

#include "nyan/luca/tasks/shortcut_menu.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kStripOfScreen = 0x34;    // where the window can be pulled down
constexpr int kShade = 0xaa;            // how dark everything behind it gets
constexpr int kShadeFrames = 12;
constexpr int kLighter = 0x8c;          // of 255: the shade over the options' own rows
constexpr int kOptionsPage = 1;         // the page of the options that stays lighter
constexpr int kCloseHint = 0, kDefaultsHint = 1;
constexpr uint64_t kCloseKeys = 0x4000, kDefaultsKeys = 0x1000;  // the hints' pictures
constexpr uint64_t kClose = 0x4000800004000;                     // Escape and the pad's buttons for it
constexpr uint64_t kDefaults = 0x100000001000;
constexpr int kCloseSound = 2;          // of SYSSE.PAK

// The rows.
constexpr int kLetters = 42;            // 0x2a: the size the widths are measured in, and of the box
constexpr int kRoom = 0x96;             // the widest name and so much more is their width ...
constexpr int kNarrowest = 0x208;       // ... but not less than this
constexpr int kRowHeight = 0x3c, kRowStep = 0x42;
constexpr int kDown = 0x46;             // the rows stand so much below the middle
constexpr int kRadius = 12;
constexpr uint32_t kRow = 0xff191308;   // 0x14059f4e8
constexpr uint32_t kGlow = 0xffffaa64;  // 0x1404eec14: laid over the row under the cursor, at most 40 of 255 strong,
constexpr int kGlowMost = 0x28;         // and drawn over it once more as a shine (style 9), at most 200 strong
constexpr int kShineStyle = 9, kShineMost = 0xc8;
constexpr int kFaint = 0x50;            // the alpha of what can't be chosen
constexpr int kTickPicture = 0xf82d;
constexpr int kStripX = 0x36, kStripUp = 4, kStripWidth = 0xdc, kStripHeight = 0x34;

// The question above them.
constexpr std::array<int, 3> kTitleSize{42, 40, 42};
constexpr int kTitleLineSpacing = 0x12;
constexpr uint32_t kTitleColour = 0xffdcdcdc, kTitleEdge = 0xc8696969;
constexpr uint32_t kTitleBox = 0xe61e1e1e;
constexpr uint64_t kBase = 0x140000000;
constexpr std::array<uint32_t, 3> kTitleWords{0x50d930, 0x50d9c0, 0x50d9a0};  // CARTAGRA.exe 0x14037a4cf: Japanese, English, Chinese

// The window around the rows, and the hints.
constexpr uint32_t kWindow = 0xff808080;  // 0x1404eec08
constexpr uint32_t kLine = 0xff505050;    // 0x1404eec0c: a box right behind the rows, 4 of 1280 larger
constexpr int kWindowSide = 15, kWindowTop = 0x48, kWindowBelow = 15;
constexpr int kHintAbove = 0x30;
constexpr float kHintDown = 15.0f;        // 0x1405184a8

uint32_t fainter(uint32_t colour, int amount) {
    const uint32_t alpha = (colour >> 24) * static_cast<uint32_t>(std::min(amount, 255)) / 255;
    return alpha << 24 | (colour & 0xffffff);
}

}  // namespace

// CARTAGRA.exe 0x140362910
uint32_t ShortcutMenuMinimum::mixed(uint32_t under, uint32_t over) {
    const uint32_t alpha = over >> 24;
    const uint32_t rest = (under >> 24) * (0xff - alpha) / 0xff;
    const uint32_t all = rest + alpha;
    if (all == 0) return under & 0xffffff;
    const auto channel = [&](int shift) {
        const uint32_t value = ((under >> shift & 0xff) * rest + (over >> shift & 0xff) * alpha) / all;
        return std::min<uint32_t>(value, 0xff) << shift;
    };
    return all << 24 | channel(16) | channel(8) | channel(0);
}

int ShortcutMenuMinimum::ticked(const int* switches) {
    int count = 0;
    for (int i = 0; i < kItems; ++i) count += switches[i] != 0;
    return count;
}

// CARTAGRA.exe 0x14037c300 (Item::onFrame of every row)
bool ShortcutMenuMinimum::usable(const int* switches, int item) { return !(ticked(switches) > kMost - 1 && switches[item] == 0); }

ShortcutMenuMinimum::ShortcutMenuMinimum(Engine& engine)
    : Task(*engine.tasks), engine_(engine), slide_(engine), list_(engine), hint_(engine), tick_(engine), title_(engine) {
    if (engine.game != LucaGame::Cartagra) fail("Luca System: this game has no choice of shortcuts");
}

// Options::own: [0] the message window's pictures, then the 13 switches (CARTAGRA.exe 0x14059f4d8).
int* ShortcutMenuMinimum::switches() const {
    std::vector<int>& own = engine_.options->own;
    if (own.size() < 1 + static_cast<size_t>(kItems)) fail("Luca System: the settings have no switches for the shortcut menu");
    return own.data() + 1;
}

// INIT, CARTAGRA.exe 0x140360720: the hints' look.
void ShortcutMenuMinimum::init() {
    GuideStyle& style = hint_.style;
    style.lineHeight = 0x39;
    const float up = width == 1280 ? 2.0f : 4.0f;
    for (size_t i = 0; i < 3; ++i) {
        style.iconOffset[i].y -= up;
        style.textOffset[i].y -= up;
    }
    style.box = {0xff505050, 0xff505050};
    style.greyBox = {0, 0};
    open_ = false;
}

// CARTAGRA.exe 0x1403626b0
void ShortcutMenuMinimum::resetFields() { open_ = false; }

// CARTAGRA.exe 0x14037ba50. The shade is stepped here alone, once a frame. (It also empties +0x7788 and +0x7790, which
// nothing reads.)
void ShortcutMenuMinimum::prepareDraw() {
    shade_.stepsWhenAsked = false;
    shade_.step(engine_.motion, engine_.motionRules);
    // "Defaults" is grey while every switch is what it is at first: off (0x140592938 to 44, 13 zero bytes that only
    // cOptionsData's slot 2, 0x1400b3420, and the options read).
    const int* now = switches();
    bool changed = false;
    for (int i = 0; i < kItems; ++i) changed = changed || now[i] != 0;
    hint_.setState(kDefaultsHint, changed ? GuideButtons::kUsable : GuideButtons::kGrey);
}

// CARTAGRA.exe 0x1403626d0 (the rows' sounds; ItemSelect::Page::playSound) and 0x1400f4ec0.
// TODO: CARTAGRA.exe plays it on a channel of the game's own (0x140fe32f0) if its archive of kind 7 has this sound
// (0x1401284f0), as SystemMenu::playOpenSound(): SoundPlayer has no such channel yet.
void ShortcutMenuMinimum::playSound(int sound) { engine_.sound->system().play({.id = sound, .mode = -1}); }

ItemSelect::Box ShortcutMenuMinimum::rows() const {
    const ItemSelect::Page& page = *list_.pages[static_cast<size_t>(list_.page)];
    if (page.width == 0 || page.height == 0) return {page.x, page.y, engine_.width, engine_.height};
    return {page.x, page.y, page.width, page.height};
}

// The first part of 0x14037a1c0.
void ShortcutMenuMinimum::openParts() {
    hint_.setUp(GuideButtons::kRight, true);
    hint_.add(kCloseHint, kCloseKeys, fixedText(*engine_.exe, FixedText::HintClose));
    hint_.add(kDefaultsHint, kDefaultsKeys, fixedText(*engine_.exe, FixedText::HintDefaults));
    hint_.mayLeaveScreen = true;  // +0x3da6

    // The rows are as wide as the names of the game's two languages ask for (0x140592a0c, 0x140592a10), as in the other
    // games' list of languages, though no name stands in them.
    const LanguageStrings names = fixedText(*engine_.exe, FixedText::LanguageName);
    columnWidth_ = 0;
    if (const TextFont* font = engine_.fonts->find(kLetters)) {
        for (const int language : optionsRulesFor(engine_.game, 0, 1).languages) {
            const std::u16string& name = names[static_cast<size_t>(languageWithText(names, language))];
            columnWidth_ = std::max(columnWidth_, engine_.fonts->width(*font, static_cast<float>(kLetters), name) + kRoom);
        }
    }
    columnWidth_ = std::max(columnWidth_, kNarrowest);

    tick_.open(kTickPicture);

    for (int language = 0; language < 3; ++language) {
        Text& text = title_[language];
        text.create(width, 2, engine_.style->keptLines);
        text.baseColour = kTitleColour;
        text.baseSize = kTitleSize[static_cast<size_t>(language)];
        text.baseSpacing = 0;
        text.lineSpacing = kTitleLineSpacing;
        text.setStyle(Text::kWideOutline, kTitleEdge);
        text.centred = true;  // +0x3a7
    }
    // Over the options the question isn't asked; its box is drawn all the same.
    if (!overOptions_) {
        if (!identifyExe(*engine_.exe).knownBuild) fail("Luca System: the words of the shortcut menu's window are only known for the known build of the exe");
        title_.setTexts(exeTexts(*engine_.exe, {kBase + kTitleWords[0], kBase + kTitleWords[1], kBase + kTitleWords[2]}));
    }
}

void ShortcutMenuMinimum::addRows() {
    ItemSelect::Page& page = list_.addPage();
    // 0x1400b4dc0 with (1, 2), (width, 0x3c), (width, 0x42): one column; the two rows it names are widened by fitToItems().
    page.layout.arrangement = ItemSelect::kRows;
    page.layout.columns = 1;
    page.layout.rows = 2;
    page.layout.itemWidth = page.layout.stepX = columnWidth_;
    page.layout.itemHeight = kRowHeight;
    page.layout.stepY = kRowStep;
    page.layout.skipsGaps = 0;
    page.width = columnWidth_;
    page.height = (2 - 1) * kRowStep + kRowHeight;
    page.touch.unlink();
    page.touchFixed.unlink();

    for (int number = 0; number < kItems; ++number) {
        ItemSelect::Item& item = page.add(kUnset, kUnset, nullptr);
        // The caption has no text: what a row is for is in its picture.
        ItemSelect::Caption& caption = item.caption;
        caption.clear();
        caption.size.fill(kLetters);
        caption.colour = 0xff000000;  // 0x1404eec18
        caption.style = 0;
        caption.backColour = 0xff000000;
        caption.alignX = -1;
        caption.alignY = 0;
        caption.left = 102;           // 0x140518a50
        caption.top = 0;
        caption.right = 48;
        caption.bottom = 0;
        item.draw = [this, number](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawRow(one, cursor, number); };
        item.onFrame = [this](ItemSelect::Item& one) { one.usable = usable(switches(), one.index); };
    }
    page.fitToItems();
    page.layout.x = (width - columnWidth_) / 2;
    page.layout.y = (height - (page.width == 0 || page.height == 0 ? engine_.height : page.height)) / 2 + kDown;
    page.place(false);
    // (+0x7798 and +0x779c = 0: nothing reads them.)
    list_.waitAfter = list_.waitAfterTouch = 0;
    page.playSound = [this](ItemSelect::Item&, int sound) { playSound(sound == 4 ? 6 : sound); };
}

// CARTAGRA.exe 0x14037a1c0
void ShortcutMenuMinimum::main() {
    // The options are started (0x1417cdb54 == 2, and so are their parents) and show their second page (0x1417d26d4).
    OptionsMenu& options = engine_.optionsMenu();
    overOptions_ = options.startedWithParents() && options.list().page == kOptionsPage;

    openParts();
    takesInput = true;
    tasks().findActive();
    shade_.put(kShade);
    shade_.rise(kShadeFrames);
    slide_.slideInAlone(kStripOfScreen);
    addRows();
    open_ = true;
    list_.start();

    Input& input = *engine_.input;
    bool pulledAway = false;
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            pulledAway = true;
            break;
        }
        // The exe: every cGuideButtons among the running task's parts whose +0x92d is set; this task has one.
        hint_.update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing) {
            while (list_.running || list_.inCallback) Fiber::yield();
            // (Without a row under the cursor the exe turns the byte in front of the switches, 0x14059f4d7.)
            if (const int row = list_.cursorItem(); row >= 0 && row < kItems) switches()[row] ^= 1;
            list_.start();
            continue;
        }
        bool closes = input.keys.isPressed(kClose) || hint_.pressed(kCloseHint);
        if (!closes && input.pointers.flicksDown()) {  // 0x14030b1d0 with no keys to leave out
            // CARTAGRA.exe 0x14030b510 (Kanon.exe 0x1402a6ac0): a flick down or the wheel beside the rows.
            const ItemSelect::Page& page = *list_.pages[static_cast<size_t>(list_.page)];
            const bool sized = page.width != 0 && page.height != 0;
            const ItemSelect::Box area = sized ? ItemSelect::Box{page.x, page.y, page.width, page.height}
                                               : ItemSelect::Box{0, 0, engine_.width, engine_.height};
            const Point at = input.pointers[0].position;
            const float left = static_cast<float>(area.x) + x(), top = static_cast<float>(area.y) + y();
            const bool on = !(at.x < left) && !(left + static_cast<float>(area.w) <= at.x) && !(at.y < top) && at.y < static_cast<float>(area.h) + top;
            closes = !on;
        }
        if (!closes && !input.mouse.right.clicked()) {
            if (input.keys.isPressed(kDefaults) || hint_.pressed(kDefaultsHint)) std::fill_n(switches(), kItems, 0);
            continue;
        }
        input.pointers.use();
        playSound(kCloseSound);
        slide_.slideOut();
        break;
    }
    if (pulledAway) playSound(kCloseSound);

    shade_.fall(kShadeFrames);
    while (slide_.step(true)) Fiber::yield();
    while (shade_.moving(engine_)) Fiber::yield();
    engine_.app().writeSettings();  // 0x140331c50(0), 0x1403336a0
}

// Where the box of a row stands. In 0x14037b540.
std::array<int, 2> ShortcutMenuMinimum::markPlace(int width, int left, int top, int height) {
    return {(width << 4) / 1280 + left, top + (height - kLetters) / 2};
}

// CARTAGRA.exe 0x14037b540 (Item::draw of every row, called through 0x14037c400)
void ShortcutMenuMinimum::drawRow(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int number) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const int across = static_cast<int>(item.width), down = static_cast<int>(item.height);
    const auto box = [&](int style, uint32_t colour) {
        engine_.parts->frame(kRadius, static_cast<float>(left), static_cast<float>(top), static_cast<float>(across),
                             static_cast<float>(down), style, colour);
    };
    if (item.index == cursor.item) {
        box(1, mixed(kRow, fainter(kGlow, list_.glow(cursor) * kGlowMost / 255)));
        box(kShineStyle, fainter(kGlow, list_.glow(cursor) * kShineMost / 255));
    } else {
        box(1, kRow);
    }

    const std::array<int, 2> mark = markPlace(width, left, top, down);
    const int markX = mark[0], markY = mark[1];
    const uint32_t strength = !item.hidden && item.usable ? 0xff : kFaint;
    drawTexts(*engine_.fonts, static_cast<float>(markX), static_cast<float>(markY), static_cast<float>(kLetters), strength << 24 | 0xffffff,
              {u"\u25a1", u"", u""});
    if (switches()[item.index] != 0) {
        tick_.setPlace(markX, markY);
        tick_.params.color.fill(0xffffffff);
        tick_.drawRect();
    }
    // The strip of the picture that the message window has for its shortcuts (0x14128e2f0): 0x1400d45d0, 0x14016eb50. The
    // exe finds it through two tables in MAIN's own frame, which give every row its own number (see kKind, kStrip; the
    // thirteenth entry of the second is the 0 that the 8 bytes written for the twelfth leave there, 0x14037a5ad).
    Image& strips = engine_.messageWin().shortcutIcons();
    strips.setPart(static_cast<float>(markX + kStripX), static_cast<float>(markY - kStripUp), 0.0f,
                   static_cast<float>(kStrip[static_cast<size_t>(kKind[static_cast<size_t>(number)])] * kStripHeight), kStripWidth, kStripHeight);
    strips.drawPlain(static_cast<int>(strength));
    list_.drawCaption(item, item.caption);  // 0x1400b4c50
}

// 0x14037bc42 to 0x14037be2c: around the first row of the options' page, and that row itself.
std::array<ShortcutMenuMinimum::Rect, 5> ShortcutMenuMinimum::shadeRects(int width, int height, const Rect& page, int row) {
    return {{{0, 0, width, page.y},
             {0, page.y, page.x, row},
             {page.w + page.x, page.y, width - page.w - page.x, row},
             {0, page.y + row, width, height - page.y - row},
             {page.x, page.y, page.w, row}}};
}

// Its own shade, unless there is one behind the menus already. Over the options their rows' first line stays lighter.
void ShortcutMenuMinimum::drawShade(int shade) {
    const auto fill = [&](const Rect& r, int alpha) {
        engine_.canvas->fillRect(static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h),
                                 static_cast<uint32_t>(std::min(alpha, 255)) << 24, kModeNormal);
    };
    if (!overOptions_) {
        fill({0, 0, width, height}, shade);
        return;
    }
    // The second page of the options' list (0x1417d2408) and the height of a row of its options page (0x1417d2428, +0x3570).
    const ItemSelect& list = engine_.optionsMenu().list();
    if (list.pages.size() <= static_cast<size_t>(kOptionsPage) || list.pages[kOptionsPage]->options == nullptr)
        fail("Luca System: the options have no second page");
    const ItemSelect::Page& page = *list.pages[kOptionsPage];
    const bool sized = page.width != 0 && page.height != 0;
    const Rect at{sized ? page.x : 0, sized ? page.y : 0, sized ? page.width : engine_.width, 0};
    const std::array<Rect, 5> rects = shadeRects(width, height, at, page.options->rowHeight);
    // The exe asks the fader for its value before each of the five.
    fill(rects[0], shade);
    for (size_t i = 1; i < 4; ++i) fill(rects[i], shade_.now(engine_));
    fill(rects[4], shade_.now(engine_) * kLighter / 255);
}

// The arithmetic of 0x14037bbc0.
ShortcutMenuMinimum::Layout ShortcutMenuMinimum::layout(const Rect& rows, int width, int titleWidth, int titleHeight, int hintGap, bool hintOver) {
    Layout l;
    if (titleWidth + 0x48 < rows.w + 0x1e) titleWidth = rows.w - 0x2a;
    l.titleY = (rows.y - titleHeight - kDown) / 2;
    l.titleBox = {(width - titleWidth) / 2 - 0x24, l.titleY - 0x10, titleWidth + 0x48, titleHeight + 0x20};
    l.window = {rows.x - kWindowSide, rows.y - kWindowTop, rows.w + 2 * kWindowSide, rows.h + kWindowTop + kWindowBelow};
    l.hintX = static_cast<float>(rows.w - width * 2 / 1280 - hintGap + kWindowSide + rows.x);
    if (hintOver) l.hintX -= static_cast<float>(width * 2 / 1920);
    l.hintY = static_cast<float>(rows.y - kHintAbove) - kHintDown;
    const int around = width * 4 / 1280, wider = width * 8 / 1280;
    l.line = {rows.x - around, rows.y - around, rows.w + wider, rows.h + wider};
    return l;
}

// CARTAGRA.exe 0x14037bbc0
void ShortcutMenuMinimum::draw(DrawStep step) {
    if (step != DrawStep::Popup || !open_) return;
    const auto box = [&](int radius, const Rect& r, uint32_t colour) {
        engine_.parts->frame(radius, static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.w), static_cast<float>(r.h), 1, colour);
    };
    if (engine_.app().menuShade().value() == 0) {
        if (const int shade = shade_.now(engine_); shade != 0) drawShade(shade);
    }

    const ItemSelect::Box at = rows();
    Text& title = title_.current();
    const bool hintOver = hint_.style.over[0] >> 24 != 0 || hint_.style.over[1] >> 24 != 0;
    const Layout l = layout({at.x, at.y, at.w, at.h}, width, title.widest, title.textHeight(), hint_.style.gap, hintOver);
    box(8, l.titleBox, kTitleBox);
    title.x = 0;
    title.y = l.titleY;
    title.draw(0xff);

    box(kRadius, l.window, kWindow);

    hint_.place.put(l.hintX, l.hintY);
    hint_.draw(255);

    engine_.canvas->fillRectAtTask(static_cast<float>(l.line.x), static_cast<float>(l.line.y), static_cast<float>(l.line.w),
                                   static_cast<float>(l.line.h), kLine, kModeNormal);
    list_.draw(255);
}

}  // namespace nyan::luca

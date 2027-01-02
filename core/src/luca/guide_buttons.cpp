#include "nyan/luca/guide_buttons.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {

constexpr int kSkipHint = 4;  // the page's number for "skip", which setSkipText() looks for

// ---- The pictures of the keys ----
//
// Cells of two sheets, in pixels of a screen 1280 wide: Kanon.exe 0x140521840 with what 0x140093c20 changes in it (CARTAGRA.exe
// 0x14059f5c0, LUNARiA.exe 0x140523500, AIR.exe 0x14051b520: the same without the four pictures of F5 to F8).
// The exes have a second assignment of keys to pictures, from the first sheet; the switch for it (0x140521820) is 0 in all four
// and nothing writes to it, so it is left out here.
struct Cell {
    int16_t x = 0, y = 0, width = 0, height = 0;
};
struct Picture {
    uint64_t keys;
    Cell cell;
    // How wide it counts when a row is measured, where that isn't its own width.
    int16_t measured = 0;
};

constexpr Cell kNothing{96, 0, 24, 24};  // cell 0: room for it is left, but it isn't drawn
constexpr Cell kUpKey{289, 26, 22, 22}, kLeftKey{337, 26, 22, 22}, kRightKey{361, 26, 22, 22};
constexpr Cell kButtonX{145, 73, 22, 22}, kButtonY{73, 49, 22, 22}, kButtonB{169, 73, 22, 22};
constexpr Cell kSheetSelect{312, 0, 54, 24}, kSheetA{0, 0, 24, 24};  // on the first sheet
constexpr Cell kLetterA{1, 49, 22, 22}, kLetterQ{1, 73, 22, 22}, kLetterStep{361, 1, 22, 22};
constexpr Cell kShadow{1, 1, 22, 22}, kWideShadow{25, 1, 31, 22};

constexpr uint64_t kSelectAndA = bits(Key::PadSelect, Key::Decide);
constexpr uint64_t kXAndB = bits(Key::PadX, Key::Cancel);
constexpr uint64_t kYAndB = bits(Key::PadY, Key::Cancel);
constexpr uint64_t kLeftAndRight = bits(Key::Left, Key::Right);  // side by side

constexpr Picture kPictures[] = {
    {0, {223, 1, 31, 22}},
    {bit(Key::PadSelect), {49, 73, 22, 22}},
    {bit(Key::PadStart), {1, 49, 22, 22}},
    {bit(Key::Up), kUpKey, 24},
    {bit(Key::Right), kRightKey},
    {bit(Key::Down), {313, 26, 22, 22}, 24},
    {bit(Key::Left), kLeftKey},
    {kLeftAndRight, kLeftKey},
    {bit(Key::PadX), kButtonX},
    {bit(Key::Decide), {322, 1, 31, 22}, 24},
    {kSelectAndA, kSheetSelect},
    {bit(Key::Cancel), kButtonB},
    {kXAndB, kButtonX},
    {bit(Key::PadY), kButtonY},
    {kYAndB, kButtonY},
    {bit(Key::F1), {1, 25, 22, 22}},
    {bit(Key::F2), {25, 25, 22, 22}},
    {bit(Key::F3), {49, 25, 22, 22}},
    {bit(Key::F4), {73, 25, 22, 22}},
    {bit(Key::F5), {97, 25, 22, 22}},
    {bit(Key::F6), {121, 25, 22, 22}},
    {bit(Key::F7), {145, 25, 22, 22}},
    {bit(Key::F8), {169, 25, 22, 22}},
    {bit(Key::Ctrl), {361, 1, 31, 22}},
    {bit(Key::Space), {322, 1, 31, 22}},
    {bit(Key::Tab), {91, 1, 31, 22}},
    {bit(Key::Escape), {58, 1, 31, 22}},
    {bit(Key::PageUp), {0, 0, 31, 22}},
    {bit(Key::PageDown), {0, 0, 31, 22}},
    {bit(Key::Delete), {157, 1, 31, 22}},
    {bit(Key::Q), {1, 73, 22, 22}},
    {bit(Key::W), {145, 73, 22, 22}},
    {bit(Key::E), {97, 49, 22, 22}},
    {bit(Key::A), {1, 49, 22, 22}},
    {bit(Key::S), {49, 73, 22, 22}},
    {bit(Key::D), {73, 49, 22, 22}},
    {bit(Key::Z), {217, 73, 22, 22}},
    {bit(Key::X), {169, 73, 22, 22}},
    {bit(Key::C), {49, 49, 22, 22}},
    {bit(Key::Unnamed), {289, 1, 31, 22}, 24},
    {bit(Key::M), kNothing, 22},
};

// The picture of these keys, nullptr if there is none.
const Picture* pictureOf(uint64_t keys, const GuideRules& rules) {
    if (!rules.laterFunctionKeys && (keys & ~bits(Key::F5, Key::F6, Key::F7, Key::F8)) == 0 && keys != 0) return nullptr;
    for (const Picture& p : kPictures)
        if (p.keys == keys) return &p;
    return nullptr;
}

// Two pictures with a "/" between them: the second one.
const Cell* secondOf(uint64_t keys) {
    if (keys == kSelectAndA) return &kSheetA;
    if (keys == kXAndB || keys == kYAndB) return &kButtonB;
    return nullptr;
}

int scaled(int value, int width) { return value * width / 1280; }
Cell scaled(const Cell& c, int width) {
    const auto to = [width](int v) { return static_cast<int16_t>(scaled(v, width)); };
    return {to(c.x), to(c.y), to(c.width), to(c.height)};
}

// ---- What the shared pictures do ----

// A box with round corners: 0x140097500 (CARTAGRA.exe 0x1400f01f0, LUNARiA.exe 0x1400972a0, AIR.exe 0x140097ba0) and, of one
// colour, 0x1400969a0 (0x1400eebd0, 0x140096730, 0x140097040).
struct Box {
    int radius, x, y, width, height;
};
void drawBox(Services& services, const Box& b, int style, uint32_t top, uint32_t bottom) {
    services.parts->frame(b.radius, static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.width), static_cast<float>(b.height),
                          style, top, bottom);
}
void drawFrame(Services& services, const Box& b, int style, uint32_t color) {
    services.parts->frame(b.radius, static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.width), static_cast<float>(b.height),
                          style, color);
}
// A cell of one of the two sheets (0x141029770, 0x14102f110; 0x1de0 bytes further the black one), which picture objects draw:
// 0x140113150 or 0x140113300, 0x140113640, 0x140114220.
void drawKey(Services& services, bool keyboard, int style, const Cell& c, float x, float y, uint32_t alpha) {
    services.parts->key(keyboard ? 1 : 0, style, {c.x, c.y, c.width, c.height}, x, y, static_cast<int>(alpha));
}

// ---- Colours ----

uint32_t withAlpha(uint32_t color, uint32_t alpha) { return alpha << 24 | (color & 0xffffff); }
uint32_t dimmed(uint32_t color, int by) { return withAlpha(color, std::min((color >> 24) * static_cast<uint32_t>(by) / 0xff, 0xffu)); }

// Lays `over` on a colour, by its alpha. Kanon.exe 0x14017b580.
uint32_t laidOver(uint32_t color, uint32_t over) {
    const uint32_t a = over >> 24, rest = (0xff - a) * (color >> 24) / 0xff, sum = rest + a;
    if (sum == 0) return color;
    uint32_t r = sum << 24;
    for (int s = 0; s < 24; s += 8) r |= std::min(((over >> s & 0xff) * a + (color >> s & 0xff) * rest) / sum, 0xffu) << s;
    return r;
}
void layOver(std::array<uint32_t, 2>& box, uint32_t over) {
    if (box[0] >> 24 == 0 && box[1] >> 24 == 0)
        box = {over, over};
    else
        for (uint32_t& c : box) c = laidOver(c, over);
}

// A text that begins with U+3010 and has U+3011 behind it (Kanon.exe 0x140490860, 0x140490864) gets less room, as if the
// brackets were not drawn and the part between them stood in the second colour. The code for that is in the exes, but it
// makes the inner part only of UTF-16 strings, while the search reads UTF-8: no text can pass both, and it is always drawn
// whole, brackets included (Kanon.exe 0x140223a2a).
bool isBracketed(std::u16string_view text) {
    return !text.empty() && text[0] == 0x3010 && text.find(char16_t{0x3011}, 1) != text.npos;
}

// The exes' own texts are UTF-8.
std::u16string utf16Of(std::string_view text) {
    std::u16string out;
    for (size_t i = 0; i < text.size();) {
        const auto byte = [&](size_t k) { return k < text.size() ? static_cast<uint32_t>(static_cast<uint8_t>(text[k])) : 0; };
        const uint32_t b = byte(i);
        if (b < 0x80) {
            out += static_cast<char16_t>(b), i += 1;
        } else if (b < 0xe0) {
            out += static_cast<char16_t>((b & 0x1f) << 6 | (byte(i + 1) & 0x3f)), i += 2;
        } else {
            out += static_cast<char16_t>((b & 0xf) << 12 | (byte(i + 1) & 0x3f) << 6 | (byte(i + 2) & 0x3f)), i += 3;
        }
    }
    return out;
}

size_t at(int language) { return static_cast<size_t>(language); }

}  // namespace

// Kanon.exe 0x1402f3070, CARTAGRA.exe 0x140355d30, LUNARiA.exe 0x1402de920, AIR.exe 0x1402f1e50.
GuideStyle guideStyleFor(LucaGame game) {
    GuideStyle s;
    // Those made for 1920 x 1080.
    const auto large = [&s] {
        s.radius = 6;
        s.box = {0xff414141, 0xff414141};
        s.greyBox = {0x50414141, 0x50414141};
        s.highlight = 0xf0ffebe1;
        s.lineHeight = 60;
        s.down = 0;
        s.margin = 9;
        s.iconGap = 12;
        s.gap = 6;
        s.shine = 40;
        s.size = {37, 37, 37};
        s.leftPad = s.rightPad = {18, 18, 18};
        s.iconOffset = {{{0.0f, 10.0f}, {0.0f, 10.0f}, {0.0f, 10.0f}}};
        s.textOffset = {{{0.0f, 10.0f}, {0.0f, 9.0f}, {0.0f, 10.0f}}};
        s.highlightKind = 5;
    };
    switch (game) {
        case LucaGame::KousaiToshi:  // KOUSAI_TOSHI.exe 0x140331130
            large();
            s.icons = 1;
            s.size = {38, 38, 38};
            break;
        case LucaGame::Cartagra: large(); break;
        case LucaGame::SummerPocketsRB:  // fitted: PC screenshots, English, to the pixel; the rest is CARTAGRA.exe's (guess)
            large();
            s.lineHeight = 62;
            s.size = {40, 40, 40};
            s.box = {0xffffffff, 0xffa0bebe};  // guess: that it is so on every page but the system menu, which sets its own
            s.text = 0xff000000;
            s.greyBox = {0x50ffffff, 0x50a0bebe};  // guess: as faint as in all exes that can be read
            s.greyText = {0x50000000, 0x50000000, 0};
            break;
        case LucaGame::Loopers:  // (guess: as LUNARiA.exe, the exe next in age made for 1920 x 1080; not checked in LOOPERS.exe)
        case LucaGame::Lunaria:
            large();
            s.lineHeight = 58;
            break;
        case LucaGame::SnowGlobe:  // planetarian_SnowGlobe.exe 0x1402faa00
            s.box = {0xff414141, 0xff414141};
            s.greyBox = {0x50414141, 0x50414141};
            s.highlight = 0xf0ffebe1;
            s.down = 0;
            s.shine = 40;
            s.size = {27, 27, 27, 27, 27};
            s.leftPad = s.rightPad = {12, 12, 12, 12, 12};
            s.iconOffset.fill({0.0f, 5.0f});
            s.textOffset.fill({0.0f, 5.0f});
            s.highlightKind = 5;
            break;
        case LucaGame::Air:
            s.box = {0xffc8785f, 0xffc8785f};
            s.greyBox = {0x50c8785f, 0x50c8785f};
            break;
        case LucaGame::LittleBusters:  // 0x4d0730; the height is 0xf5e91c, that of the touched place above it +0xfc
            s.box = {0xffb9b9b9, 0xffa0a0a0};
            s.text = 0xff000000;
            s.greyBox = {0x50b9b9b9, 0x50a0a0a0};
            s.greyText = {0x3c000000, 0x3c000000, 0};
            s.highlight = 0xffffffff;
            s.lineHeight = 28;
            s.down = 0;
            s.touchAbove = 10;
            s.size = {24, 20, 24};
            break;
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x1402d4380
            large();
            s.lineHeight = 62;
            s.shine = 100;
            s.size = {40, 40, 40};
            s.highlightKind = 4;
            break;
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return s;
}

GuideRules guideRulesFor(LucaGame game) {
    GuideRules r;
    switch (game) {
        // Data: SummerPocketsRB.exe's functions are as long as CARTAGRA.exe's: 0x14026ac70 364 bytes (the others 347 to 374) and
        // 0x140131490 2992 (CARTAGRA.exe 2993, the others 2613 to 2632).
        case LucaGame::SummerPocketsRB:
        case LucaGame::Cartagra:
            r.zeroDelayIsLong = r.heavyRight = r.padWidthCounts = true;
            r.padDropsAt1920 = 1;
            break;
        // KOUSAI_TOSHI.exe 0x14025c100, 0x1401250a0, 0x14025cc20, 0x14025d560
        case LucaGame::KousaiToshi: r.zeroDelayIsLong = r.heavyRight = r.padWidthCounts = true; break;
        // planetarian_SnowGlobe.exe 0x14022c180, 0x1400f8a20, 0x14022cd20, 0x14022d6b0
        case LucaGame::SnowGlobe: r.zeroDelayIsLong = r.padWidthCounts = true; break;
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x140219000
        case LucaGame::Kanon: r.laterFunctionKeys = true; break;
        // (guess: as the other three; not checked in LOOPERS.exe. Data: 0x1400a05c0 has 2609 bytes, theirs 2613 to 2632, CARTAGRA.exe's 2993)
        case LucaGame::Loopers:
        case LucaGame::Air:
        case LucaGame::Lunaria:
        case LucaGame::Unknown: break;
        case LucaGame::LittleBusters: r.laterFunctionKeys = r.early = r.zeroDelayIsLong = true; break;
    }
    return r;
}

GuideButtons::GuideButtons(Services& services) : style(guideStyleFor(services.game)), rules(guideRulesFor(services.game)), services_(services) {}

// ---- Making a row ----

void GuideButtons::setUp(Side side, bool argument) {
    side_ = side;
    place.y.put(static_cast<float>(services_.height - style.bottomMargin - style.lineHeight));
    if (side == kLeft) place.x.put(static_cast<float>(style.margin + style.sideMargin));
    if (side == kRight) place.x.put(static_cast<float>(services_.width - style.margin - style.sideMargin));
    for (size_t l = 0; l < static_cast<size_t>(languageCount(services_.game)); ++l) {
        size_[l] = style.size[l];
        scale[l] = 1.0f;
        textPlace[l].put(style.textOffset[l].x, style.textOffset[l].y);
        iconPlace[l].put(0.0f, 0.0f);
    }
    padPlace.put(0.0f, 0.0f);
    lineHeight_ = style.lineHeight;
    touchAbove_ = style.touchAbove;
    clipHeight_ = style.lineHeight + 5;
    box_ = style.box;
    over_ = style.over;
    shine_.fill(static_cast<uint32_t>(std::min(style.shine, 0xff)) << 24 | 0xffffff);
    text_ = {style.text, 0xff555555, 0};
    highlight = style.highlight;
    greyBox_ = style.greyBox;
    greyText_ = style.greyText;
    radius_ = style.radius;
    icons_ = style.icons;
    highlightKind = style.highlightKind;
    skipUpdate = mayLeaveScreen = false;
    argument_ = argument;
    if (services_.tasks != nullptr) services_.tasks->link(*this);
}

GuideButtons::Entry& GuideButtons::append(int id, uint64_t keys, int sound, int delay, const std::array<int, kMostLanguages>& widths) {
    if (side_ == kNone) setUp(kRight, true);
    Entry& e = entries_.emplace_back();
    e.id = id;
    e.keys = keys;
    e.sound = sound;
    e.delay = delay > 0 ? delay : 20;
    e.widths = widths;
    return e;
}

void GuideButtons::add(int id, uint64_t keys, const Texts& texts, int sound, int delay, const std::array<int, kMostLanguages>& widths) {
    append(id, keys, sound, delay == 0 ? 1 : delay, widths).texts = texts;
}

void GuideButtons::add(int id, uint64_t keys, std::u16string_view text, int sound, int delay, const std::array<int, kMostLanguages>& widths) {
    Texts texts{std::u16string(text)};
    if (rules.early && services_.exe && identifyExe(*services_.exe).knownBuild) {  // LITBUS_WIN32.exe 0x4d08d0: it knows one text in English
        constexpr uint64_t kClose = 0x795570, kCloseEnglish = 0x79557c;
        texts[1] = utf8ToUtf16(services_.exe->string(kClose)) == text ? utf8ToUtf16(services_.exe->string(kCloseEnglish)) : texts[0];
    }
    append(id, keys, sound, delay == 0 && !rules.zeroDelayIsLong ? 1 : delay, widths).texts = std::move(texts);
}

void GuideButtons::setSkipText(std::u16string_view text) {
    for (Entry& e : entries_) {
        if (e.id != kSkipHint) continue;
        e.keys = bit(Key::PadY);
        e.texts = {std::u16string(text)};
    }
}

void GuideButtons::setColours(uint32_t top, uint32_t bottom) {
    box_ = {top, bottom};
    over_ = {};
    shine_.fill(std::min((top >> 24) * static_cast<uint32_t>(style.shine) / 0xff, 0xffu) << 24 | 0xffffff);
    greyBox_ = {dimmed(top, 0x50), dimmed(bottom, 0x50)};  // LITBUS_WIN32.exe 0x4d0ba0 too
}

void GuideButtons::setLook(const Look& look) {
    box_ = look.box, over_ = look.over, shine_ = look.shine;
    text_ = look.text;
    greyBox_ = look.greyBox;
    greyText_ = look.greyText;
    radius_ = look.radius;
}

void GuideButtons::copyColours(const GuideButtons& from) {
    box_ = from.box_;
    over_ = from.over_;
    shine_ = from.shine_;
    text_ = from.text_;
    greyBox_ = from.greyBox_;
    greyText_ = from.greyText_;
    highlight = from.highlight;
    highlightKind = from.highlightKind;
}

// The table's slot 4, Kanon.exe 0x140224f00.
void GuideButtons::unlink() {
    entries_.clear();
    ObjectLink::unlink();
}

// ---- One hint ----

GuideButtons::Entry* GuideButtons::find(int id) {
    const auto it = std::find_if(entries_.begin(), entries_.end(), [id](const Entry& e) { return e.id == id; });
    return it == entries_.end() ? nullptr : &*it;
}
const GuideButtons::Entry* GuideButtons::find(int id) const { return const_cast<GuideButtons*>(this)->find(id); }

bool GuideButtons::has(int id) const { return find(id) != nullptr; }

bool GuideButtons::usable(int id) const {
    return std::any_of(entries_.begin(), entries_.end(), [id](const Entry& e) { return e.id == id && e.state == kUsable; });
}

bool GuideButtons::pressed(int id) {
    for (Entry& e : entries_) {
        if (e.id != id || e.pressed <= 0) continue;
        e.pressed = 2;
        return true;
    }
    return false;
}

void GuideButtons::press(int id) {
    if (Entry* const e = find(id)) e->countdown = 1;
}

void GuideButtons::setState(int id, State state) {
    for (Entry& e : entries_)
        if (e.id == id) e.state = state;
}

void GuideButtons::setWidths(int id, const std::array<int, kMostLanguages>& widths) {
    if (Entry* e = find(id)) e->widths = widths;
}

void GuideButtons::setReactsToDown(int id, bool down) {
    if (Entry* e = find(id)) e->onTap = !down;
}

void GuideButtons::setLetter(int id, int letter) {
    if (Entry* e = find(id)) e->letter = letter;
}

TouchAreas::Box GuideButtons::area(int id) const {
    const Entry* e = find(id);
    return e != nullptr ? e->area : TouchAreas::Box{};
}

// ---- Input ----

bool GuideButtons::inside(const TouchAreas::Box& area, Point point) const {
    float x = area.x, y = area.y;
    if (const FiberTask* task = services_.tasks != nullptr ? services_.tasks->current() : nullptr) {
        x += task->x();
        y += task->y();
    }
    return x <= point.x && point.x < area.width + x && y <= point.y && point.y < area.height + y;
}

bool GuideButtons::anyBusy(const Services& services) {
    const FiberTask* task = services.tasks != nullptr ? services.tasks->current() : nullptr;
    if (task == nullptr) return false;
    for (const ObjectLink* o = task->parts.first; o != nullptr; o = o->next()) {
        const auto* row = dynamic_cast<const GuideButtons*>(o);
        if (row == nullptr) continue;
        const auto& list = row->entries_;
        if (std::any_of(list.begin(), list.end(), [](const Entry& e) { return 0.0f < e.glow || e.countdown != 0; }) &&
            std::none_of(list.begin(), list.end(), [](const Entry& e) { return e.pressed > 0; }))
            return true;
    }
    return false;
}

bool GuideButtons::anyPressed() const {
    const FiberTask* task = services_.tasks != nullptr ? services_.tasks->current() : nullptr;
    if (task == nullptr) return false;
    for (const ObjectLink* o = task->parts.first; o != nullptr; o = o->next()) {
        const auto* row = dynamic_cast<const GuideButtons*>(o);
        if (row != nullptr && std::any_of(row->entries_.begin(), row->entries_.end(), [](const Entry& e) { return e.pressed > 0; })) return true;
    }
    return false;
}

// Kanon.exe 0x140224fa0, CARTAGRA.exe 0x14028a810, LUNARiA.exe 0x140220d20, AIR.exe 0x140229fb0 (the same in all four):
// every row among the running task's parts (task +0xc00) that was set up with `argument` (+0x9ad) is updated.
void GuideButtons::updateAll(const Services& services, bool enabled) {
    FiberTask* task = services.tasks != nullptr ? services.tasks->current() : nullptr;
    if (task == nullptr) return;
    for (ObjectLink* o = task->parts.first; o != nullptr; o = o->next()) {
        auto* row = dynamic_cast<GuideButtons*>(o);
        if (row != nullptr && row->argument_) row->update(enabled);
    }
}

void GuideButtons::update(bool enabled) {
    enabled_ = enabled;
    if (skipUpdate) {
        skipUpdate = false;
        return;
    }
    Input& input = *services_.input;
    for (Entry& e : entries_) {
        if (e.pressed != 1) e.pressed = 0;
        if (!enabled || e.state != kUsable) {
            if (0.0f < e.glow) e.glow = 0.0f;
            e.countdown = 0;
            continue;
        }
        Pointer& pointer = input.pointers[0];
        if (e.countdown != 0 && --e.countdown == 0) {
            // The page sees the press now: nothing else may act on the finger or the key that did it.
            if (e.onTap && (pointer.down || pointer.tap || pointer.flick.x != 0.0f || pointer.flick.y != 0.0f)) pointer.used = true;
            input.keys.used |= input.keys.held;
            e.pressed = 1;
        }
        const bool touched = e.onTap ? pointer.tap && !pointer.used && !pointer.usedTap : pointer.down && !pointer.used;
        if (!busy() && !anyPressed() && touched && inside(e.area, pointer.position)) {
            if (0.0f <= e.glow) e.glow = std::max(static_cast<float>(e.delay), 20.0f);
            e.countdown = e.delay;
            // (CARTAGRA.exe has a second channel for sounds a table marks; none is.)
            if (e.sound != 0 && services_.sound != nullptr) services_.sound->system().play({.id = e.sound});
        }
        e.updated = true;
    }
}

bool GuideButtons::held() const {
    const Pointer& pointer = services_.input->pointers[0];
    return std::any_of(entries_.begin(), entries_.end(), [&](const Entry& e) {
        return e.state == kUsable && pointer.down && !pointer.used && inside(e.area, pointer.position);
    });
}

// ---- Widths ----

const TextFont* GuideButtons::font(int language) const { return services_.fonts->find(size_[at(language)], language); }

int GuideButtons::measured(const TextFont* font, std::u16string_view text, int language) const {
    return font == nullptr ? 0 : services_.fonts->width(*font, static_cast<float>(size_[at(language)]) * scale[at(language)], text);
}

// The keys' picture or pictures, and the gap behind.
int GuideButtons::pictureWidth(uint64_t keys, bool drawn, const TextFont* font, int language) const {
    const Picture* p = pictureOf(keys, rules);
    const int own = p == nullptr ? kNothing.width : drawn || p->measured == 0 ? p->cell.width : p->measured;
    int width = scaled(own, services_.width) + style.iconGap;
    if (rules.padWidthCounts && services_.parts->padPresent()) width = services_.parts->padKeyWidth(keys) + style.iconGap;
    if (const Cell* second = secondOf(keys)) width += scaled(second->width, services_.width) + measured(font, u"/", language);
    return width;
}

GuideButtons::WidthHook& GuideButtons::widthHook() {
    static WidthHook hook;
    return hook;
}

GuideButtons::WidthHook GuideButtons::widthHookOf(LucaGame game, const ExeImage& exe) {
    uint64_t english = 0, chinese = 0;
    int chineseLanguage = 2;
    switch (game) {
        case LucaGame::Harmonia: english = ExeImage::kHere | 0x140471628, chinese = ExeImage::kHere | 0x140472cb0; break;  // 0x1402d4ce0
        case LucaGame::KousaiToshi: english = ExeImage::kHere | 0x1404f2970, chinese = ExeImage::kHere | 0x1404f45c0; break;  // 0x140331a80
        case LucaGame::SnowGlobe:  // 0x1402fb940: in Simplified Chinese, which is its language 3
            english = ExeImage::kHere | 0x140492e20, chinese = ExeImage::kHere | 0x1404954f8, chineseLanguage = 3;
            break;
        case LucaGame::Kanon: english = 0x140488098, chinese = 0x140489720; break;
        case LucaGame::Cartagra: english = 0x1404f7600, chinese = 0x1404f9250; break;
        case LucaGame::Lunaria: english = 0x1404850b8, chinese = 0x140486740; break;
        case LucaGame::Air: english = 0x140480228, chinese = 0x1404818b0; break;
        // fitted: a PC screenshot shows it for the English one; the same two texts are among its data.
        case LucaGame::SummerPocketsRB: english = 0x1406e2dc8, chinese = 0x1406e49a0; break;
        case LucaGame::Loopers: english = 0x140410830; break;  // guess: as in all others; the second text is not in LOOPERS.exe
        case LucaGame::LittleBusters:  // it has no such hook
        case LucaGame::Unknown: return {};
    }
    return [english = utf16Of(exe.string(english)), chinese = chinese != 0 ? utf16Of(exe.string(chinese)) : std::u16string(),
            chineseLanguage](
               const GuideButtons& row, const TextFont& font, int language, const Texts& texts, bool& centred) {
        const std::u16string& japanese = texts[at(languageWithText(texts, 0))];
        const bool isEnglish = language == 1 && japanese == english, isChinese = language == chineseLanguage && !chinese.empty() && japanese == chinese;
        if (!isEnglish && !isChinese) return 0;
        centred = isChinese;
        return row.services_.fonts->width(font, static_cast<float>(row.size_[0]) * row.scale[0], japanese, 0);
    };
}

int GuideButtons::extent(int language) const {
    if (language < 0) language = static_cast<int>(services_.language);
    if (rules.early) return earlyExtent(language);
    if (entries_.empty()) return static_cast<int>(place.x.value());
    const TextFont* f = font(language);
    const int pads = style.rightPad[at(language)] + style.leftPad[at(language)];
    int x = static_cast<int>(shift.x.value() + place.x.value());
    for (size_t i = 0; i < entries_.size(); ++i) {
        const Entry& e = entries_[i];
        const int icon = e.keys == kLeftAndRight ? style.iconGap + scaled(kLeftKey.width, services_.width) + scaled(kRightKey.width, services_.width)
                                              : pictureWidth(e.keys, false, f, language);
        const std::u16string& text = e.texts[at(languageWithText(e.texts, language))];
        int width = measured(f, text, language);
        bool centred = false;
        if (widthHook() && f != nullptr)
            if (const int other = widthHook()(*this, *f, language, e.texts, centred)) width = other;
        width += icon;
        if (isBracketed(text))
            width = static_cast<int>(static_cast<float>(width) - static_cast<float>(size_[at(language)]) * scale[at(language)] * 0.5f) + style.iconGap / 2;
        if (e.widths[at(language)] != 0) width = e.widths[at(language)];
        if (side_ == kRight) {
            x -= style.gap + width + pads;
        } else if (side_ == kLeft) {
            x += pads + width;
            if (i + 1 < entries_.size()) x += style.gap;
        }
    }
    return side_ == kRight ? x + style.gap : x;
}

// ---- Drawing ----

// A text with rings around it: they come first.
void GuideButtons::drawText(const TextFont* font, float x, float y, int language, uint32_t color, std::u16string_view text, int ring,
                            uint32_t ringColor) {
    if (font == nullptr) return;
    StringLook look;
    look.height = static_cast<float>(size_[at(language)]);
    look.width = look.height * scale[at(language)];
    if (ring != 0) {
        look.colors.fill(ringColor);
        look.heavyRight = rules.heavyRight && ring == 1;
        services_.fonts->drawOutline(*font, x, y, look, text, ring + 1);
        look.heavyRight = false;
    }
    look.colors.fill(color);
    services_.fonts->draw(*font, x, y, look, text);
}

void GuideButtons::draw(int alpha) {
    if (rules.early) return drawEarly(alpha);
    Canvas& canvas = *services_.canvas;
    const int current = static_cast<int>(services_.language), screenWidth = services_.width, screenHeight = services_.height;
    const int pads = style.leftPad[at(current)] + style.rightPad[at(current)];
    int x = static_cast<int>(shift.x.value() + place.x.value());
    if (side_ == kRight) x += style.gap;
    const int y = static_cast<int>(static_cast<float>(style.down) + (shift.y.value() + place.y.value()));

    for (Entry& e : entries_) {
        if (e.state == kHidden) continue;
        const int language = languageWithText(e.texts, current);
        const size_t l = at(language);
        const std::u16string& text = e.texts[l];
        const TextFont* f = font(language);
        const bool grey = e.state == kGrey;

        // -- its colours
        std::array<uint32_t, 2> box = grey ? greyBox_ : box_;
        const auto [plain, slash, rings] = grey ? greyText_ : text_;
        const uint32_t strength = highlight >> 24;
        int pulse = 0;
        if (0.0f < e.glow) {
            const float blink = static_cast<float>(static_cast<int>(e.glow) & 6) * 0.25f;
            if (strength == 0) {
                pulse = static_cast<int>(blink * 127.0f + 128.0f);
            } else {
                pulse = static_cast<int>(static_cast<uint32_t>(static_cast<int>(blink * 50.0f + 128.0f)) * strength / 0xff);
                layOver(box, withAlpha(highlight, static_cast<uint32_t>(pulse)));
            }
            e.glow = std::max(static_cast<float>(static_cast<double>(e.glow) - services_.motion.step), 0.0f);
        }
        const bool underMouse = services_.input != nullptr && services_.input->device == Device::Mouse &&
                                inside(e.area, {services_.input->mouse.x, services_.input->mouse.y});
        const bool hot = enabled_ && e.updated && (underMouse || pulse != 0 || e.glow < 0.0f || e.countdown != 0);
        if ((e.glow < 0.0f || (hot && highlightKind == 4)) && strength != 0) layOver(box, withAlpha(highlight, strength >> 1));
        const int ringAlpha = 0.0f < e.glow ? pulse * alpha / 0xff : alpha;

        // -- how wide it is
        const int iconWidth = pictureWidth(e.keys, true, f, language);
        float textX = textPlace[l].x.value();
        const float textY = textPlace[l].y.value();
        const int own = measured(f, text, language);
        int width = own;
        bool centred = false;
        if (widthHook() && f != nullptr)
            if (const int other = widthHook()(*this, *f, language, e.texts, centred)) width = other;
        if (centred && width != own) textX = static_cast<float>((width - own) / 2);
        width += iconWidth;
        const Picture* picture = pictureOf(e.keys, rules);
        const bool noPicture = picture == nullptr || e.keys == bit(Key::M);  // M is only known where a row is measured
        const Cell first = scaled(picture != nullptr ? picture->cell : kNothing, screenWidth);
        if (e.keys == kLeftAndRight) width += first.width;
        if (isBracketed(text))
            width = static_cast<int>(static_cast<float>(width) - static_cast<float>(size_[l]) * scale[l] * 0.5f) + style.iconGap / 2;
        if (e.widths[l] != 0) width = e.widths[l];
        if (side_ == kRight) x -= style.gap + width + pads;

        // -- the box
        Box b{radius_, boxChange[0] + x, boxChange[1] + y, boxChange[2] + width + pads, boxChange[3] + lineHeight_};
        int bottom = screenHeight;  // of the screen the row is on, if it stands further down
        while (bottom < y) bottom += screenHeight;
        const float standsAt = place.y.value();
        if (!mayLeaveScreen) {
            int height = standsAt == static_cast<float>(bottom - b.height) ? clipHeight_ : b.height;
            height = std::min(height, style.down - y + bottom);
            int from = -style.down;
            if (over_[0] >> 24 != 0 || over_[1] >> 24 != 0) {
                from -= 2;
                height += 2;
            }
            canvas.clipRect(0, from + y, screenWidth, height);
        }
        // At the bottom edge the lower corners hang out of the picture.
        if (standsAt == static_cast<float>(bottom - b.height) || !mayLeaveScreen) b.height += flatBottom ? 0 : radius_;
        drawBox(services_, b, 1, dimmed(box[0], alpha), dimmed(box[1], alpha));
        if ((!grey || greyBox_[0] >> 24 != 0 || greyBox_[1] >> 24 != 0) && shine_[0] >> 24 != 0)
            drawBox(services_, b, 2, dimmed(shine_[0], alpha), dimmed(shine_[1], alpha));
        if (hot && highlightKind == 5) {
            drawFrame(services_, b, 9, highlight);
            if (standsAt == static_cast<float>(bottom - b.height) || !mayLeaveScreen) {
                // The part of the frame that would be under the edge: lines, weaker upwards.
                const int lines = screenWidth * 4 / 1280, from = b.y - 1 + boxChange[3] + lineHeight_;
                for (int i = 0; i < lines; ++i) {
                    const float a = 1.0f - std::fabs(std::sin(static_cast<float>(i) * 3.14159274f / static_cast<float>(lines * 2)));
                    const uint32_t c = withAlpha(highlight, std::min(static_cast<uint32_t>(static_cast<int>(a * 255.0f)) * strength / 0xff, 0xffu));
                    canvas.lineAtTask(static_cast<float>(b.x), static_cast<float>(from - i), static_cast<float>(b.x + b.width),
                                      static_cast<float>(from - i), c);
                }
            }
        }
        if (over_[0] >> 24 != 0 && over_[1] >> 24 != 0)
            drawBox(services_, {radius_, x, b.y, b.width, b.height}, 3, dimmed(over_[0], alpha), dimmed(over_[1], alpha));

        // -- the picture
        const int start = x;
        x += style.leftPad[l];
        const float iconX = style.iconOffset[l].x, iconY = style.iconOffset[l].y;
        const float lifted = iconPlace[l].y.value();
        const uint32_t iconAlpha = (plain >> 24) * static_cast<uint32_t>(alpha) / 0xff;
        const uint32_t shadowAlpha = (plain >> 24) * 0x46 / 100 * static_cast<uint32_t>(alpha) / 0xff;
        const auto withShadow = [&](const Cell& c, float px, float py) {
            for (const Cell& s : {scaled(kShadow, screenWidth), scaled(kWideShadow, screenWidth)})
                if (s.width == c.width) drawKey(services_, true, icons_, s, px, py, shadowAlpha);
            drawKey(services_, true, icons_, c, px, py, iconAlpha);
        };
        if (services_.parts->padPresent()) {
            const auto move = services_.parts->padKeyShift(e.keys);
            const float px = static_cast<float>(x) + iconX, py = static_cast<float>(screenWidth == 1920 ? y + rules.padDropsAt1920 : y + 1) + iconY;
            if (screenWidth == 1920)
                services_.parts->padKey(e.keys, padPlace.x.value() + px, padPlace.y.value() + py, static_cast<int>(iconAlpha));
            else
                services_.parts->padKey(e.keys, padPlace.x.value() + (px - 3.0f + static_cast<float>(move.x)),
                                        padPlace.y.value() + (py + static_cast<float>(move.y)), static_cast<int>(iconAlpha));
        } else if (noPicture) {
            if (e.letter != 0) {
                const float px = static_cast<float>(x) + iconX, py = static_cast<float>(y + 3) + iconY;
                Cell cap = scaled(kShadow, screenWidth);  // stays for what isn't a letter
                drawKey(services_, true, icons_, cap, px, py, shadowAlpha);
                const int step = scaled(kLetterStep.x, screenWidth) - scaled(kLetterA.x, screenWidth);
                if (e.letter >= 'A' && e.letter <= 'P') {
                    cap = scaled(kLetterA, screenWidth);
                    cap.x = static_cast<int16_t>(cap.x + step * (e.letter - 'A'));
                } else if (e.letter >= 'Q' && e.letter <= 'Z') {
                    cap = scaled(kLetterQ, screenWidth);
                    cap.x = static_cast<int16_t>(cap.x + step * (e.letter - 'Q'));
                }
                drawKey(services_, true, icons_, cap, px, py, iconAlpha);
            }
        } else if (e.keys == kSelectAndA) {
            int px = static_cast<int>(static_cast<float>(x) + iconX);
            const float py = static_cast<float>(y + 2) + iconY + lifted;
            drawKey(services_, false, icons_, first, static_cast<float>(px), py, iconAlpha);
            px += first.width;
            drawText(f, static_cast<float>(px), static_cast<float>(y) + textY + 2.0f, language, dimmed(slash, alpha), u"/", 0, 0);
            px += measured(f, u"/", language);
            drawKey(services_, false, icons_, scaled(kSheetA, screenWidth), static_cast<float>(px), py, iconAlpha);
        } else {
            withShadow(first, static_cast<float>(x) + iconX, static_cast<float>(y + 4) + iconY + lifted);
            Cell last = first;
            if (e.keys == kLeftAndRight) {
                x += first.width;
                last = scaled(kRightKey, screenWidth);
                withShadow(last, static_cast<float>(x) + iconX, static_cast<float>(y + 3) + iconY + lifted);
            }
            if (hot && rings >> 24 != 0 && highlightKind >= 1 && highlightKind <= 3) {
                const Box r{style.ringRadius, static_cast<int>(static_cast<float>(x) + iconX), static_cast<int>(static_cast<float>(y + 3) + iconY),
                            last.width, last.height};
                const uint32_t a = (rings >> 24) * static_cast<uint32_t>(ringAlpha);
                drawFrame(services_, r, 3, withAlpha(rings, std::min(a / 0xff, 0xffu)));
                for (int twice = 0; twice < 2; ++twice)
                    for (int i = 0; i < highlightKind; ++i)
                        drawFrame(services_, {r.radius, r.x - i, r.y - i, r.width + 2 * i, r.height + 2 * i}, 3,
                                  withAlpha(rings, std::min((rings >> 24) * static_cast<uint32_t>((4 - i) * ringAlpha / 6) / 0xff, 0xffu)));
            }
        }

        // -- the text
        const uint32_t c3 = dimmed(plain, alpha), c5 = dimmed(rings, ringAlpha);
        float ty = static_cast<float>(y) + textY + 2.0f;
        if (language != 0) {
            drawText(f, static_cast<float>(iconWidth + x) + textX, ty, language, c3, text, 0, 0);
        } else {
            ty += lifted;
            const int ring = hot && rings >> 24 != 0 && highlightKind >= 1 && highlightKind <= 3 ? highlightKind : 0;
            drawText(f, static_cast<float>(iconWidth + x) + textX, ty, language, c3, text, ring, c5);
        }

        e.iconWidth = iconWidth;
        e.area = {static_cast<float>(b.x), static_cast<float>(b.y - touchAbove_), static_cast<float>(b.width), static_cast<float>(lineHeight_ + touchAbove_)};
        if (side_ == kLeft)
            x += style.rightPad[l] + style.gap + width;
        else if (side_ == kRight)
            x = noPicture ? start + iconWidth : start;
        if (!mayLeaveScreen) canvas.clipShape(0, 0, 0, 0, 0);
        e.updated = false;
    }
}

// ---- The older row -----------------------------------------------------------------------------------------------------

namespace {

constexpr int kEarlyTextGap = 8, kEarlyBehind = 4;  // between picture and text, and behind the text
constexpr int kEarlyOverhang = 6;                   // what the end of a row is told short

// Cells of the key sheet: LITBUS_WIN32.exe 0x7e1800 with what 0x42e090 changes on a PC. They are those of the others, but F1 to F8
// stand a pixel lower.
Cell earlyCell(const Picture& picture) {
    Cell c = picture.cell;
    if (picture.keys >= bit(Key::F1) && picture.keys <= bit(Key::F8)) ++c.y;
    return c;
}

// 0x4a0e50: the colour changes, its alpha stays.
uint32_t mixed(uint32_t color, uint32_t over) {
    const uint32_t a = over >> 24;
    uint32_t out = color & 0xff000000;
    for (int s = 0; s < 24; s += 8) out |= ((over >> s & 0xff) * a + (color >> s & 0xff) * (0xff - a)) / 0xff << s;
    return out;
}

}  // namespace

// LITBUS_WIN32.exe 0x4d1200. A key among those of 0x4d17a0 alone (the arrows) counts as cell 0, 24 wide, and so does
// the key for deciding; M, which has no picture there, counts with its own here.
int GuideButtons::earlyExtent(int language) const {
    const int half = size_[at(language)] / 2;
    int x = static_cast<int>(shift.x.value() + place.x.value()) + (side_ == kRight ? 7 : side_ == kLeft ? 5 : 0);
    for (const Entry& e : entries_) {
        const Picture* const picture = pictureOf(e.keys, rules);
        const uint64_t arrows = bits(Key::Up, Key::Down, Key::Left, Key::Right);
        const bool unknown = picture == nullptr || (e.keys & arrows) != 0 || e.keys == bit(Key::Decide) || e.keys == bit(Key::Unnamed);
        const int icon = unknown ? kNothing.width : e.keys == bit(Key::M) ? 22 : picture->cell.width;  // M: 0x7e1998
        const int width = icon + kEarlyTextGap + kEarlyBehind + measured(font(language), e.texts[at(languageWithText(e.texts, language))], language);
        x += side_ == kRight ? -(half + width) : side_ == kLeft ? half + width : 0;
    }
    return x - kEarlyOverhang;
}

// LITBUS_WIN32.exe 0x4d17a0. (Its first pictures are those of a pad's buttons; on a PC the keyboard's take their place, which is what
// remains here.)
void GuideButtons::drawEarly(int alpha) {
    Canvas& canvas = *services_.canvas;
    const int language = static_cast<int>(services_.language);
    const int half = size_[at(language)] / 2;
    const TextFont* const f = font(language);
    int x = static_cast<int>(shift.x.value() + place.x.value()) + (side_ == kRight ? 7 : side_ == kLeft ? 5 : 0);
    const int y = static_cast<int>(shift.y.value() + place.y.value());
    for (Entry& e : entries_) {
        if (e.state == kHidden) continue;
        const bool grey = e.state == kGrey;
        std::array<uint32_t, 2> box = grey ? greyBox_ : box_;
        const uint32_t ink = dimmed(grey ? greyText_[0] : text_[0], alpha);
        if (0.0f < e.glow) {
            const float blink = static_cast<float>(static_cast<int>(e.glow) & 4) * 0.25f;
            const uint32_t over = withAlpha(highlight, static_cast<uint32_t>(static_cast<int>(blink * 127.0f + 128.0f)));
            for (uint32_t& c : box) c = mixed(c, over);
            e.glow = std::max(e.glow - 1.0f, 0.0f);  // by frames, however long they take
        }
        if (e.glow < 0.0f) box = {highlight, highlight};

        canvas.clipRect(0, y - 4, services_.width, lineHeight_ + 4);
        const Picture* const picture = pictureOf(e.keys, rules);
        const Cell cell = picture != nullptr ? earlyCell(*picture) : kNothing;
        const std::u16string& text = e.texts[at(languageWithText(e.texts, language))];
        const int icon = cell.width + kEarlyTextGap;
        int width = icon + kEarlyBehind + measured(f, text, language);
        if (e.keys == kLeftAndRight) width += cell.width;
        const bool atEdge = x == services_.width;
        if (side_ == kRight) x -= half + width;

        // -- the box, 0x431030 and 0x431210
        const uint32_t strength = box[0] >> 24;
        const auto drawPart = [&](int part, uint32_t top, uint32_t bottom) {
            services_.parts->earlyFrame(Parts::EarlyFrame::Round4, part, static_cast<float>(x - 2), static_cast<float>(y + 1), width + 4,
                                        lineHeight_ - 4, {top, top, bottom, bottom});
        };
        const uint32_t shadow = dimmed(std::min(strength * 0x3c / 0xff, 0xffu) << 24, alpha);
        const uint32_t shine = dimmed(std::min(strength * 200 / 0xff, 0xffu) << 24 | 0xffffff, alpha);
        drawPart(3, shadow, shadow);
        drawPart(1, dimmed(box[0], alpha), dimmed(box[1], alpha));
        drawPart(2, shine, shine);

        // -- the picture
        const uint32_t weak = (ink >> 24) * 0x46 / 100;
        const auto drawCap = [&](const Cell& c) {
            const float px = static_cast<float>(x), py = static_cast<float>(y + 3);
            for (const Cell& s : {kShadow, kWideShadow})
                if (s.width == c.width) drawKey(services_, true, icons_, s, px, py, weak);
            drawKey(services_, true, icons_, c, px, py, ink >> 24);
        };
        if (picture != nullptr && e.keys != bit(Key::M)) {
            drawCap(cell);
            if (e.keys == kLeftAndRight) {
                x += cell.width;
                drawCap(kRightKey);
            }
        } else if (e.letter != 0) {
            Cell cap = kShadow;
            drawKey(services_, true, icons_, cap, static_cast<float>(x), static_cast<float>(y + 3), weak);
            if (e.letter >= 'A' && e.letter <= 'P') cap = kLetterA, cap.x = static_cast<int16_t>(cap.x + 24 * (e.letter - 'A'));
            if (e.letter >= 'Q' && e.letter <= 'Z') cap = kLetterQ, cap.x = static_cast<int16_t>(cap.x + 24 * (e.letter - 'Q'));
            drawKey(services_, true, icons_, cap, static_cast<float>(x), static_cast<float>(y + 3), ink >> 24);
        }

        drawText(f, static_cast<float>(x + icon), static_cast<float>(y + (language == 0 ? 2 : 3)), language, ink, text, 0, 0);

        e.iconWidth = cell.width;
        e.area = {static_cast<float>(x), static_cast<float>(y - touchAbove_), static_cast<float>(width + (atEdge ? half : 0)),
                  static_cast<float>(touchAbove_ + lineHeight_)};
        if (side_ == kLeft) x += half + width;
        canvas.clipShape(0, 0, 0, 0, 0);
        e.updated = false;
    }
}

}  // namespace nyan::luca

#include "nyan/luca/tasks/manual.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

// Not ported, because nobody needs it: the exe's log lines for a page whose languages have different numbers of links
// (Kanon.exe 0x14002bbd0, 0x14002bd40, 0x14002beb0 in slot 15), its vectors and std::function helpers (0x1401c5100..0x1401c5210).
// 0x1401c52f0, 0x1401c5520 and 0x1401c5990 lie behind this class but are cSaveLoad's destructor, constructor and its cPngThread.

namespace nyan::luca {

namespace {

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr uint64_t kCloseKeys = bits(Key::Cancel, Key::X, Key::Escape);  // 0x4000800004000
constexpr int kSoundClose = 2, kSoundLink = 4, kSoundBack = 6;           // of the system's sounds

// The exe's whole numbers for a frame's place: "not set" (0xcccccccc) becomes NaN.
float orNaN(int value) { return value != kUnset ? static_cast<float>(value) : kNaN; }

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; }

// In front of the names, by language.
constexpr std::array<std::string_view, 3> kPrefixes = {"JP_", "EN_", "ZC_"};
constexpr std::array<std::string_view, kMostLanguages> kPrefixesOfFive = {"JP_", "EN_", "FR_", "ZC_", "ZT_"};  // planetarian_SnowGlobe.exe 0x14048cf9f

}  // namespace

ManualRules manualRulesFor(LucaGame game) {
    ManualRules rules;
    switch (game) {
        case LucaGame::Harmonia:
            rules.arrows = 0xfa6e;  // 0x140026880, 0x1402e80c0
            rules.arrowLeft = 5;
            rules.arrowRight = 0x37;
            rules.arrowUp = 0x19;
            rules.arrowPlain = {{{0, 0, 50, 50}, {50, 0, 50, 50}}};
            rules.arrowOver = {{{0, 50, 50, 50}, {50, 50, 50, 50}}};
            rules.markHeight = 0x25;
            rules.markGap = 0x12;
            rules.markWidest = 0xea;
            rules.hintLook = ManualRules::HintLook::Harmonia;
            rules.languageKeyAlways = true;
            rules.wrapHidesMouse = false;  // 0x14002c740
            rules.bandBehindHints = true;  // 0x1401bfd00
            rules.band = 0x961e0000;
            rules.marksDown = 0;  // 0x1402e7cd0
            rules.marksTrack = 0xff3c1e0f;
            rules.marksThumb = 0xffdcdcdc;
            rules.markShown = 0xff1e1e1e;
            rules.mark = 0xffdcdcdc;
            break;
        case LucaGame::SnowGlobe:
            rules.arrows = 0;
            rules.arrowName = ExeImage::kHere | 0x1404a6ed0;
            rules.arrowLeft = 10;
            rules.arrowRight = 40;
            rules.arrowUp = 21;
            rules.arrowPlain = rules.arrowOver = {{{204, 4, 30, 42}, {234, 4, 30, 42}}};  // 0x14048c908
            rules.hintLook = ManualRules::HintLook::SnowGlobe;
            rules.downFromNoneIsFirst = true;  // 0x1401d0dc0
            rules.markLook = ManualRules::MarkLook::Ring;
            rules.marksDown = 0;
            rules.marksTrack = 0x3cc85000;
            rules.marksThumb = 0xffff7800;
            rules.markShown = 0xffffffff;
            rules.mark = 0xffff8c3c;
            break;
        case LucaGame::KousaiToshi:
            rules.arrows = 0xf8a2;
            rules.arrowSecond = 0xf8a3;
            rules.arrowLeft = 8;
            rules.arrowRight = 0x48;
            rules.arrowUp = 44;
            rules.downFromNoneIsFirst = true;  // 0x1400572e0
            rules.stopsSkipping = true;        // 0x1400500c0
            rules.markHeight = 0x25;
            rules.markGap = 0x12;
            rules.markWidest = 0xea;
            rules.hintLook = ManualRules::HintLook::Kousai;
            rules.markLook = ManualRules::MarkLook::Shadow;
            rules.marksDown = 0;
            rules.marksTrack = 0xffe6e6e6;
            rules.marksThumb = 0xffc49a00;
            rules.markShown = 0xffffffff;
            rules.mark = 0xff000000;
            break;
        case LucaGame::Cartagra:
            rules.arrows = 0;
            rules.downFromNoneIsFirst = true;
            break;
        case LucaGame::Loopers:  // Data: a sheet of the same name, size and cells as LUNARiA.exe's. guess: used as there
        case LucaGame::Lunaria:
            rules.arrows = game == LucaGame::Loopers ? 63537 : 0xfa6a;
            rules.arrowLeft = 5;
            rules.arrowRight = 0x37;
            rules.arrowUp = 0x19;
            rules.arrowPlain = {{{0, 0, 50, 50}, {50, 0, 50, 50}}};
            rules.arrowOver = {{{0, 50, 50, 50}, {50, 50, 50, 50}}};
            rules.wrapHidesMouse = false;
            break;
        case LucaGame::Air:
            rules.arrows = 0xfa79;
            break;
        case LucaGame::SummerPocketsRB:
            // guess: as Kanon.exe but for this. Data: 0x14020d7c0 is as long as CARTAGRA.exe's 0x140227130, 111 bytes (Kanon.exe, AIR.exe: 107).
            rules.downFromNoneIsFirst = true;
            // Data: 0x140063710 is as long as Kanon.exe's 0x140027040, so there are arrows, and the archive has a sheet of four, 60 x 60 each,
            // named for the manual. guess: which are for the mouse, and the places, as LUNARiA.exe's.
            rules.arrows = 64104;
            rules.arrowLeft = 5;
            rules.arrowRight = 65;
            rules.arrowUp = 30;
            rules.arrowPlain = {{{0, 0, 60, 60}, {60, 0, 60, 60}}};
            rules.arrowOver = {{{120, 0, 60, 60}, {180, 0, 60, 60}}};
            // guess: the row of marks as large as in LUNARiA.exe and CARTAGRA.exe, the two readable exes for 1920 pixels. Data: its drawing
            // (0x14035b820) has 797 bytes, LUNARiA.exe's 813, Kanon.exe's 987.
            rules.markHeight = 0x25;
            rules.markGap = 0x12;
            rules.markWidest = 0xea;
            rules.marksDown = 0;
            break;
        default:
            break;  // Kanon.exe
    }
    // guess: LOOPERS.exe as LUNARiA.exe, the nearest in time, in the pink of its other pages. Not checked in LOOPERS.exe.
    if (game == LucaGame::Cartagra || game == LucaGame::Lunaria || game == LucaGame::Loopers) {
        rules.markHeight = 0x25;
        rules.markGap = 0x12;
        rules.markWidest = 0xea;
        rules.hintLook = game == LucaGame::Cartagra ? ManualRules::HintLook::Cartagra : ManualRules::HintLook::Lunaria;
        rules.stopsSkipping = game == LucaGame::Cartagra;
        rules.bandBehindHints = true;
        rules.marksDown = 0;
        rules.marksTrack = 0xff1e1e1e;
        rules.marksThumb = 0xffdcdcdc;
        rules.markShown = 0xff1e1e1e;
        rules.mark = 0xffdcdcdc;
        if (game == LucaGame::Loopers) rules.marksThumb = 0xff9600e6, rules.markShown = 0xffffffff;
    }
    return rules;
}

int manualArrowSheet(const Engine& engine, int picture, uint64_t name, int width) {
    if (name == 0) return picture;
    std::string text = engine.exe->string(name);
    if (const size_t at = text.find("%d"); at != std::string::npos) text.replace(at, 2, std::to_string(width));
    return engine.files->find(FileKind::Images, text).value_or(0);
}

void drawFaintTurnButton(const Engine& engine, ItemSelect::Item& button) {
    if (!button.normal) return;
    bool lit = button.touched;
    if (const Pointers& pointers = engine.input->pointers; !lit && pointers.down()) {
        const Point at = pointers[0].position;
        const float left = button.touchFrom.x + (button.task ? button.task->x() : 0.0f);
        const float top = button.touchFrom.y + (button.task ? button.task->y() : 0.0f);
        lit = !(at.x < left) && at.x < button.touchSize.x + left && !(at.y < top) && at.y < button.touchSize.y + top;
    }
    button.normal->color.fill(lit ? 0xffffffff : 0x80ffffff);
    button.normal->draw(0xff);
}

// ---- the names of the pictures ---------------------------------------------------------------------------------------

// Kanon.exe 0x1400c2610. Without a digit nothing is read, not even the sign; too large a number wraps.
int ManualName::number(std::string_view name, size_t& at) {
    size_t i = at;
    uint32_t sign = 1;
    if (i < name.size() && (name[i] == '-' || name[i] == '+')) sign = name[i++] == '-' ? ~uint32_t{0} : 1;
    if (i >= name.size() || name[i] < '0' || name[i] > '9') return 0;
    uint32_t value = 0;
    for (; i < name.size() && name[i] >= '0' && name[i] <= '9'; ++i) value = value * 10 + static_cast<uint32_t>(name[i] - '0');
    at = i;
    return static_cast<int>(value * sign);
}

bool ManualName::take(std::string_view name, size_t& at, std::string_view text) {
    if (name.size() - at < text.size()) return false;
    for (size_t i = 0; i < text.size(); ++i)
        if (lower(name[at + i]) != lower(text[i])) return false;
    at += text.size();
    return true;
}

// In Kanon.exe 0x1401c0a80, at 0x1401c0d70.
std::string_view ManualName::prefix(int languages, int language) {
    const auto l = static_cast<size_t>(language);
    if (languages > 3) return l < kPrefixesOfFive.size() ? kPrefixesOfFive[l] : std::string_view{};
    return l < kPrefixes.size() ? kPrefixes[l] : std::string_view{};
}

bool ManualName::page(std::string_view name, int languages, int& language, int& number) {
    size_t at = 0;
    take(name, at, "deck_");
    take(name, at, prefix(languages, 0));
    language = 0;
    for (int l = 1; l < languages; ++l)
        if (take(name, at, prefix(languages, l))) language = l;
    if (take(name, at, "ZT_")) return false;  // the traditional characters, in an exe that hasn't them as a language
    if (!take(name, at, "MANUAL")) return false;
    number = ManualName::number(name, at);
    return at >= name.size();
}

// In Kanon.exe 0x1401c0a80, at 0x1401c1b2a (the first page), and 0x1401c40f0 (any).
bool ManualName::link(std::string_view name, int languages, int language, bool ofFirstPage, int& place, int& target) {
    size_t at = 0;
    take(name, at, "deck_");
    const bool prefixed = take(name, at, prefix(languages, language));
    if (!prefixed && language > 0 && !ofFirstPage) return false;
    if (!take(name, at, ofFirstPage ? "MANUAL01" : "MANUAL")) return false;
    number(name, at);
    if (!take(name, at, "_LINKTO_")) return false;
    place = number(name, at);
    take(name, at, "_");
    target = number(name, at);
    return true;
}

void ManualChapters::finish(int last, int pages) {
    // The exe would write into the next language's numbers; no game has so many.
    if (last < 0 || last + 1 >= kChapters || pages > kPages) fail("The manual has too many chapters or pages.");
    starts[static_cast<size_t>(last) + 1] = pages - 1;
    for (size_t i = 0; i <= static_cast<size_t>(last); ++i) counts[i] = starts[i + 1] - starts[i];
    for (int p = 0; p < pages; ++p)
        for (int i = 0; i <= last; ++i)
            if (starts[static_cast<size_t>(i)] <= p && p < starts[static_cast<size_t>(i) + 1]) ofPage[static_cast<size_t>(p)] = i;
}

int ManualChapters::same(int page, const ManualChapters& other) const {
    if (page < 0 || page >= kPages) return -1;
    const auto chapter = static_cast<size_t>(ofPage[static_cast<size_t>(page)]);
    if (counts[chapter] == 0) return -1;
    return ((page - starts[chapter]) * other.counts[chapter]) / counts[chapter] + other.starts[chapter];
}

// ---- the task --------------------------------------------------------------------------------------------------------

// Kanon.exe 0x140020860 (part of the global objects' making).
Manual::Manual(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(manualRulesFor(engine.game)), leftHints_(engine), rightHints_(engine), slide_(engine), images_(engine) {
    for (auto& list : lists_) list = std::make_unique<ItemSelect>(engine);
    // Kanon.exe 0x1401c0660, CARTAGRA.exe 0x140222320, LUNARiA.exe 0x1401bd620, AIR.exe 0x1401c5460.
    rule(TaskRule::NoSkipping) = true;     // +0xda8
    rule(TaskRule::KeepsAutoMode) = true;  // +0xdb8
}

Manual::~Manual() = default;

int Manual::languageNow() const { return static_cast<int>(engine_.language); }
ItemSelect& Manual::listNow() { return *lists_[static_cast<size_t>(languageNow())]; }

// 0x140026950 for a list without option pages: it is being turned, dragged or pressed.
bool Manual::listBusy(const ItemSelect& list) {
    if (!list.running && !list.inCallback) return false;
    return list.target != kUnset || list.dragging != 0 || list.edgeY != 0 || list.edgeX != 0 || list.marks.pressed > -1;
}

// Slot 1, Kanon.exe 0x1401c09c0, CARTAGRA.exe 0x140222710, LUNARiA.exe 0x1401bd990, AIR.exe 0x1401c57d0: the key for the next
// language, while nothing moves and nothing is decided.
void Manual::beforeFibers() {
    bool moving = slide_.state != SlideScreen::Resting;
    if (slide_.state > SlideScreen::Resting && slide_.mover && slide_.mover->y[static_cast<size_t>(slide_.pair)].value() == 0.0f) moving = false;
    if (!hasFocus() || moving) return;
    const ItemSelect& list = listNow();
    if (rules_.languageKeyAlways || (!listBusy(list) && list.decided == ItemSelect::kNothing)) engine_.languageIndicator().nextLanguage();
}

// Slot 14, Kanon.exe 0x140027040, CARTAGRA.exe 0x140222690, LUNARiA.exe 0x140028fb0, AIR.exe 0x140027830.
void Manual::onStart() {
    if (rules_.stopsSkipping && parent() != &engine_.systemMenu()) {
        const Task* active = dynamic_cast<const Task*>(tasks().active());
        if (!active || !active->skippingGoesOn) engine_.script().stopSkipping();  // CARTAGRA.exe 0x1400edda0
    }
    takesInput = true;
    tasks().findActive();
    shown_ = false;
    arrows_.reset();
    arrowSecond_.reset();
    if (const int sheet = manualArrowSheet(engine_, rules_.arrows, rules_.arrowName, width); sheet != 0)
        if (Image* picture = images_.open(sheet)) arrows_ = images_.track(*picture);
    if (rules_.arrowSecond != 0)
        if (Image* picture = images_.open(rules_.arrowSecond)) arrowSecond_ = images_.track(*picture);
}

// Slot 31, Kanon.exe 0x140027160 with 0x1400e8870: all pictures of the manual.
void Manual::listFiles(FileList& files) {
    for (int id : engine_.files->filesOfGroup(FileKind::Images, "manual")) files.add(FileKind::Images, id);
}

// Slot 26, Kanon.exe 0x14002a4e0, CARTAGRA.exe 0x140035060, LUNARiA.exe 0x14002c590, AIR.exe 0x14002aeb0.
void Manual::resetFields() {
    for (auto& of : opened_) of.clear();
    for (auto& of : linkCounts_) of.clear();
    for (auto& of : links_) of.clear();
    engine_.saveLoad().opensFrom = {kUnset, kUnset};  // 0x140521838. Why the manual does this isn't known; the options do it too
}

// Slot 68, Kanon.exe 0x140027170, CARTAGRA.exe 0x140031b70, LUNARiA.exe 0x1400290e0, AIR.exe 0x140027960.
void Manual::onLanguageChange() {
    TitleMenu& title = engine_.titleMenu();
    if (title.startedWithParents()) title.retakePicture(false);
    Pointer& first = engine_.input->pointers[0];
    if (first.down || first.tap) first.usedDrag = true;  // 0x141633358
}

// Slot 18, Kanon.exe 0x14002a740, CARTAGRA.exe 0x140035210, LUNARiA.exe 0x14002c7f0, AIR.exe 0x14002b060. (First it asks a picture of
// its own at +0x3c08 (class cRender), which nothing in the class ever draws into.)
void Manual::draw(DrawStep step) {
    if (!shown_ || step != DrawStep::Menu) return;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0xff000000, kModeNormal);
    listNow().draw(0xff);
    leftHints_.draw(0xff);
    rightHints_.draw(0xff);
}

// ---- making it -------------------------------------------------------------------------------------------------------

// The beginning of Kanon.exe 0x1401c0a80.
void Manual::setUpHints() {
    Dialog& texts = engine_.dialog();
    std::array<int, kMostLanguages> close{}, back{}, link{};  // widths by language, 0 = the text's own
    if (rules_.hintLook != ManualRules::HintLook::Usual) {
        const bool small = width == 0x500;
        back[1] = small ? 0x6a : 0;
        link[1] = small ? 0xb0 : 0x10a;
        close[1] = small ? 0x73 : 0xa8;
    }
    if (rules_.hintLook == ManualRules::HintLook::Harmonia) back.fill(0x8c), link.fill(0x10c), close.fill(0x9a);
    rightHints_.setUp(GuideButtons::kRight, true);
    rightHints_.add(kHintClose, bit(Key::Cancel), texts.fixedText(FixedText::HintClose), 0, -1, close);
    leftHints_.setUp(GuideButtons::kLeft, true);
    leftHints_.add(kHintBack, bit(Key::Left), texts.fixedText(FixedText::HintBack), kSoundBack, 12, back);
    leftHints_.add(kHintLink, bit(Key::Right), texts.fixedText(FixedText::HintLink), kSoundLink, 12, link);

    const std::array<uint32_t, 3> white{0xffffffff, 0xffffffff, 0}, faint{0x50ffffff, 0x50ffffff, 0};
    if (rules_.hintLook == ManualRules::HintLook::Lunaria) {  // LUNARiA.exe 0x1402fdef0
        // guess: LOOPERS.exe's in the pink of its system menu.
        const uint32_t box = engine_.game == LucaGame::Loopers ? 0xff9600e6 : 0xffd7462d;
        rightHints_.setColours(box, box);
        rightHints_.setTextColours(white, {0x3c805040, 0x3c805040}, faint);
        leftHints_.copyColours(rightHints_);
    }
    if (rules_.hintLook == ManualRules::HintLook::Cartagra) {  // CARTAGRA.exe 0x140362e90
        rightHints_.setColours(0xff1e1e1e, 0xff1e1e1e);
        rightHints_.setTextColours(white, {0, 0}, faint);
        leftHints_.copyColours(rightHints_);
    }
    if (rules_.hintLook == ManualRules::HintLook::Harmonia) {  // HarmoniaFHD.exe 0x1402e7290
        rightHints_.setColours(0xffa05050, 0xffa05050);
        rightHints_.setTextColours(white, {0, 0}, faint);
        leftHints_.copyColours(rightHints_);
    }
    if (rules_.hintLook == ManualRules::HintLook::SnowGlobe) {  // planetarian_SnowGlobe.exe 0x14030d7a0
        leftHints_.setColours(0xffffd269, 0xffaa7300);
        leftHints_.setTextColours(white, faint);
        rightHints_.copyColours(leftHints_);
    }
    if (rules_.hintLook == ManualRules::HintLook::Kousai) {  // KOUSAI_TOSHI.exe 0x1403517b0: the boxes keep the game's colours
        rightHints_.setTextColours({0xff000000, 0xff000000, 0}, {0, 0}, {0x50000000, 0x50000000, 0});
        leftHints_.copyColours(rightHints_);
    }
}

// Which picture each page is. In Kanon.exe 0x1401c0a80, at 0x1401c0d20.
void Manual::findPages() {
    for (int id : engine_.files->filesOfGroup(FileKind::Images, "manual")) {
        int language = 0, number = 0;
        if (!ManualName::page(engine_.files->name(FileKind::Images, id), languageCount(engine_.game), language, number)) continue;
        if (number <= 0) continue;  // the exe writes in front of its list
        std::vector<int>& ids = pageIds_[static_cast<size_t>(language)];
        if (ids.size() < static_cast<size_t>(number)) ids.resize(static_cast<size_t>(number), 0);
        ids[static_cast<size_t>(number) - 1] = id;
    }
    for (size_t l = 0; l < kLanguages; ++l) pageCounts_[l] = static_cast<int>(pageIds_[l].size());
}

// Where the chapters begin: the links of the first page. In Kanon.exe 0x1401c0a80, at 0x1401c1a6c.
void Manual::findChapters() {
    for (int l = 0; l < kLanguages; ++l) {
        ManualChapters& chapters = chapters_[static_cast<size_t>(l)];
        chapters.starts.fill(0);
        chapters.counts.fill(0);
    }
    for (int l = 0; l < kLanguages; ++l) {
        const std::vector<int>& ids = pageIds_[static_cast<size_t>(l)];
        if (ids.empty() || ids[0] < 0) continue;
        ManualChapters& chapters = chapters_[static_cast<size_t>(l)];
        int last = 0;
        for (int id = ids[0] + 1;; ++id) {
            const std::string name = engine_.files->name(FileKind::Images, id);
            int chapter = 0, target = 0;
            if (name.empty() || !ManualName::link(name, languageCount(engine_.game), l, true, chapter, target)) break;
            if (chapter < 0 || chapter >= ManualChapters::kChapters) fail("The manual has too many chapters.");
            last = std::max(last, chapter);
            chapters.starts[static_cast<size_t>(chapter)] = target - 1;
        }
        chapters.finish(last, pageCounts_[static_cast<size_t>(l)]);
    }
}

// The two buttons at the sides. Kanon.exe 0x1403013f0, LUNARiA.exe 0x1402fe450, AIR.exe 0x140300420; CARTAGRA.exe has none.
void Manual::addTurnButtons(ItemSelect& list) {
    if (rules_.arrows == 0 && rules_.arrowName == 0) return;
    std::vector<ItemSelect::ItemSource> buttons(2);
    for (size_t i = 0; i < 2; ++i) {
        ItemSelect::ItemSource& button = buttons[i];
        button.used = true;
        button.x = i == 0 ? rules_.arrowLeft : width - rules_.arrowRight;
        button.y = height / 2 - rules_.arrowUp;
        button.normal = button.over = i == 1 && rules_.arrowSecond != 0 ? arrowSecond_.get() : arrows_.get();
        button.normalCut = rules_.arrowPlain[i];
        button.overCut = rules_.arrowOver[i];
        if (rules_.arrowSecond != 0 && button.normal) {
            button.normalCut = {0, 0, static_cast<int16_t>(button.normal->width), static_cast<int16_t>(button.normal->height)};
            button.overCut = button.normalCut;
        }
        button.value = button.value2 = kUnset;
    }
    list.setTurnButtons(buttons);
    if (rules_.arrowSecond != 0) return;  // drawn as any item
    for (ItemSelect::Item& item : list.turnButtons) {
        if (rules_.arrowName != 0) {
            item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) { drawFaintTurnButton(engine_, one); };
            continue;
        }
        item.draw = [](ItemSelect::Item& one, ItemSelect::Cursor&) {  // 0x140300fc0
            if (one.normal && one.over) (one.touched ? one.over : one.normal)->draw(0xff);
        };
    }
}

// In Kanon.exe 0x1401c0a80, from 0x1401c2270 on.
void Manual::setUpLists() {
    pagePictures_.clear();
    const int most = *std::max_element(pageCounts_.begin(), pageCounts_.end());
    for (int i = 0; i < most; ++i) pagePictures_.push_back(images_.track(images_.add()));

    const GuideStyle& guide = engine_.style->guide;
    for (size_t l = 0; l < kLanguages; ++l) {
        ItemSelect& list = *lists_[l];
        for (int i = 0; i < pageCounts_[l]; ++i) {
            ItemSelect::Page& page = list.addPage();
            page.nextItem = [this](ItemSelect::Page& on, int item, ItemSelect::Direction direction) { return nextItem(on, item, direction); };
            page.beforeDraw = [this](ItemSelect::Page& on) { drawPagePicture(on); };
            opened_[l].push_back(false);
            linkCounts_[l].push_back(0);
            links_[l].push_back({});
        }
        list.wraps = true;
        list.waitAfter = 0;
        list.waitAfterTouch = 20;
        const int y = (((guide.lineHeight - rules_.markHeight) / 2 - guide.bottomMargin) - guide.lineHeight) + height;
        list.setMarks(
            &leftHints_, &rightHints_, y, rules_.markHeight,
            [this](int current, int count, int x, int top, int w, int h, float at, int markWidth) { drawMarks(current, count, x, top, w, h, at, markWidth); },
            rules_.markGap, rules_.markWidest);
        addTurnButtons(list);
        list.afterDraw = [this](ItemSelect&) { afterList(); };
    }
}

// The page that is shown, or the one that is sliding in once it has begun to. Kanon.exe asks the two faders for +0x68.
int Manual::pageComing(ItemSelect& list) {
    if (!list.pagesSlide() || list.target == kUnset) return list.page;
    if (list.slideX.elapsed == 0.0f && list.slideNeighbour.elapsed == 0.0f) return list.page;
    return list.target;
}

// An item under the cursor of a page; one that isn't there changes nothing.
void Manual::setCursor(ItemSelect& list, int page, int item) {
    ItemSelect::Page* on = list.pageAt(page);
    if (!on || item < 0 || item >= on->count) return;
    on->cursor.item = item;
    list.last.item = -1;
}

// The links of a page: the pictures that follow its own. Kanon.exe 0x1401c40f0.
bool Manual::openPage(int language, int page) {
    const auto l = static_cast<size_t>(language), p = static_cast<size_t>(page);
    ItemSelect& list = *lists_[l];
    ItemSelect::Page* on = list.pageAt(page);
    if (!on || p >= opened_[l].size() || p >= pageIds_[l].size() || opened_[l][p]) return false;
    linkCounts_[l][p] = 0;
    for (int id = pageIds_[l][p] + 1;; ++id) {
        const std::string name = engine_.files->name(FileKind::Images, id);
        int place = 0, target = 0;
        if (name.empty() || !ManualName::link(name, languageCount(engine_.game), language, false, place, target)) break;
        if (target > pageCounts_[l]) continue;
        const Image* picture = on->pictures->open(id);
        if (!picture) continue;  // the name has no file; the exe ends here
        ItemSelect::Item& item = on->add(0, 0, picture);
        const Image& own = *item.normal;
        const float x = own.placeX(true), y = own.placeY(true);
        item.x = static_cast<float>(static_cast<int>(x));
        item.y = static_cast<float>(static_cast<int>(y));
        item.width = static_cast<float>(static_cast<int>(own.width));
        item.height = static_cast<float>(static_cast<int>(own.height));
        item.circle = {};
        // Its ends don't react: the picture is wider than what is seen of it.
        item.touchX = static_cast<float>(static_cast<int>(x) + 0x26);
        item.touchY = static_cast<float>(static_cast<int>(y));
        item.touchW = static_cast<float>(static_cast<int>(own.width) - 0x4c);
        item.touchH = static_cast<float>(static_cast<int>(own.height));
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawLink(one, cursor); };
        if (linkCounts_[l][p] >= kLinks) fail("A page of the manual has too many links.");
        links_[l][p][static_cast<size_t>(linkCounts_[l][p]++)] = target - 1;
    }
    opened_[l][p] = true;
    if (p < places_.size()) setCursor(list, page, places_[p].item);
    return true;
}

// Slot 15, Kanon.exe 0x1401c3d50, CARTAGRA.exe 0x140225cc0, LUNARiA.exe 0x1401c0e70, AIR.exe 0x1401c8cf0: the links of the pages that are
// seen or will be, and which hints can be used.
void Manual::afterFibers() {
    for (int l = 0; l < kLanguages; ++l) openPage(l, pageComing(*lists_[static_cast<size_t>(l)]));

    const auto now = static_cast<size_t>(languageNow());
    leftHints_.setState(kHintBack, steps_[now] != 0 ? GuideButtons::kUsable : GuideButtons::kGrey);
    bool usable = false;
    ItemSelect& list = listNow();
    if (!linkCounts_[now].empty()) {
        const ItemSelect::Page* page = list.pageAt(list.page);
        if (page && page->cursor.item >= 0 && page->cursor.item < page->count) usable = linkCounts_[now][static_cast<size_t>(list.page)] != 0;
    }
    leftHints_.setState(kHintLink, usable ? GuideButtons::kUsable : GuideButtons::kGrey);
}

// ---- while it is open ------------------------------------------------------------------------------------------------

// The lists of the other languages show the same place. In Kanon.exe 0x1401c0a80, at 0x1401c2927.
void Manual::followLanguages() {
    const int now = languageNow();
    for (int l = 0; l < kLanguages; ++l) {
        if (l == now) continue;
        ItemSelect& list = *lists_[static_cast<size_t>(l)];
        list.begins = true;
        if (list.pages.empty()) continue;  // CARTAGRA.exe asks for it; the others get nothing done with their stand-in page
        ItemSelect& shown = listNow();
        const int page = chapters_[static_cast<size_t>(now)].same(pageComing(shown), chapters_[static_cast<size_t>(l)]);
        if (page != -1) list.showPage(page);
        const ItemSelect::Page* from = shown.pageAt(shown.page);
        ItemSelect::Page* to = list.pageAt(list.page);
        if (!from || !to) continue;
        if (from->cursor.item == -1) {
            to->cursor.item = -1;
            list.last.item = -1;
        } else {
            setCursor(list, list.page, from->cursor.item);
        }
    }
}

// A link has been chosen: a tap or the decision, the key to the right, or the hint. In Kanon.exe 0x1401c0a80, at 0x1401c306c.
bool Manual::linkAsked() {
    const auto now = static_cast<size_t>(languageNow());
    const auto page = static_cast<size_t>(listNow().page);
    if (page >= linkCounts_[now].size() || linkCounts_[now][page] <= 0) return false;
    return listNow().decided != ItemSelect::kNothing || engine_.input->keys.rightRepeated() || leftHints_.pressed(kHintLink);
}

// Goes there, in all languages. False: there is no item under the cursor. In Kanon.exe 0x1401c0a80, at 0x1401c3156.
bool Manual::followLink() {
    {
        ItemSelect& list = listNow();
        const ItemSelect::Page* page = list.pageAt(list.page);
        if (!page || page->cursor.item < 0 || page->cursor.item >= page->count) return false;
        if (list.decided != ItemSelect::kNothing)
            while (listNow().running || listNow().inCallback) Fiber::yield();
    }
    if (engine_.input->keys.rightRepeated()) engine_.sound->playSystem(kSoundLink);
    for (size_t l = 0; l < kLanguages; ++l) {
        // The oldest step goes when there is no room.
        if (steps_[l] != kHistory - 1) continue;
        std::copy(history_[l].begin() + 1, history_[l].end(), history_[l].begin());
        --steps_[l];
    }
    for (size_t l = 0; l < kLanguages; ++l) {
        ItemSelect& list = *lists_[l];
        ItemSelect::Page* page = list.pageAt(list.page);
        if (!page || page->items.empty()) continue;
        const int item = page->cursor.item >= 0 && page->cursor.item < page->count ? page->cursor.item : -1;
        history_[l][static_cast<size_t>(steps_[l]++)] = {list.page, item};
        // With no item under it the exe reads the number in front of the page's: the last one of the page before, which is 0.
        // (In front of the first page's there is whatever the heap has; 0 here.)
        const int target = item >= 0 ? links_[l][static_cast<size_t>(list.page)][static_cast<size_t>(item)] : 0;
        if (static_cast<int>(l) == languageNow()) list.turnTo(target, false, true, false);
        const ItemSelect::Page* to = list.pageAt(target);
        history_[l][static_cast<size_t>(steps_[l])] = {target, to ? to->cursor.item : -1};
    }
    engine_.input->pointers.useFlick();
    listNow().start();
    return true;
}

// The step back, if it was asked for and there is one. In Kanon.exe 0x1401c0a80, at 0x1401c34d4.
bool Manual::goBack() {
    const bool key = engine_.input->keys.leftRepeated();
    if (!key && !leftHints_.pressed(kHintBack)) return false;
    if (steps_[static_cast<size_t>(languageNow())] == 0) return false;
    if (key) engine_.sound->playSystem(kSoundBack);
    for (size_t l = 0; l < kLanguages; ++l) {
        if (steps_[l] <= 0) continue;
        ItemSelect& list = *lists_[l];
        // Where the last link has led; if the player is still there, the page the link was on.
        if (history_[l][static_cast<size_t>(steps_[l])].page == list.page) --steps_[l];
        const Step step = history_[l][static_cast<size_t>(steps_[l])];
        if (step.page < 0) continue;
        setCursor(list, step.page, step.item);
        if (static_cast<int>(l) == languageNow()) list.turnTo(step.page, false, true, false);
    }
    engine_.input->pointers.useFlick();
    return true;
}

// In Kanon.exe 0x1401c0a80, at 0x1401c36c5.
bool Manual::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kCloseKeys) || input.pointers.flicksDown() || rightHints_.pressed(kHintClose) || input.mouse.right.clicked();
}

void Manual::putCursorBack() {
    if (parent() == &engine_.titleMenu()) engine_.titleMenu().retakePicture(true);
    if (parent() == &engine_.systemMenu()) engine_.systemMenu().cursorAfterOptions();
}

// In Kanon.exe 0x1401c0a80, at 0x1401c3aae.
void Manual::leave() {
    listNow().saveWhere(places_);
    while (slide_.step(true)) Fiber::yield();
    for (auto& ids : pageIds_) ids.clear();
}

// Slot 12, Kanon.exe 0x1401c0a80, CARTAGRA.exe 0x1402227d0, LUNARiA.exe 0x1401bda50, AIR.exe 0x1401c5890.
void Manual::main() {
    setUpHints();
    findPages();
    findChapters();
    setUpLists();
    for (auto& list : lists_) {
        list->hoverOnly = 1;
        list->start();
    }
    shown_ = true;
    slide_.slideIn(0);

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        followLanguages();
        if (listNow().pagesSlide()) continue;
        if (slide_.step(true)) {
            if (slide_.state >= 0) putCursorBack();
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            engine_.sound->playSystem(kSoundClose);  // pulled off the screen
            return leave();
        }
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (linkAsked() && followLink()) continue;
        if (goBack()) continue;
        if (!closeAsked()) continue;
        engine_.sound->playSystem(kSoundClose);
        putCursorBack();
        slide_.slideOut();
        return leave();
    }
}

// ---- what the lists call back ----------------------------------------------------------------------------------------

// A link (Item::draw): only the one under the cursor shows its picture, as bright as the cursor's glow. Kanon.exe 0x14002cfd0,
// CARTAGRA.exe 0x1400383c0, LUNARiA.exe 0x14002eea0, AIR.exe 0x14002e2f0.
void Manual::drawLink(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    ItemSelect::Cursor copy = cursor;  // the exe asks about a copy: what glow() notes in it is lost
    if (item.index != copy.item) return;
    item.normal->draw(item.page->list.glow(copy, kNaN));
}

// Where the cursor goes from a link: down from the last one to the first, up from the first one to the last; left and right
// stay. Kanon.exe 0x14002d330, CARTAGRA.exe 0x140227130, LUNARiA.exe 0x14002f200, AIR.exe 0x14002e660.
int Manual::nextItem(ItemSelect::Page& page, int item, ItemSelect::Direction direction) {
    const int count = static_cast<int>(page.items.size());
    if (direction == ItemSelect::kDown) {
        if (rules_.wrapHidesMouse) engine_.input->hideCursor();
        if (item < 0 && rules_.downFromNoneIsFirst) return 0;
        if (++item >= count) return 0;
    } else if (direction == ItemSelect::kUp) {
        if (rules_.wrapHidesMouse) engine_.input->hideCursor();
        if (--item < 0) return count - 1;
    }
    return item;
}

// Before a page draws (Page::beforeDraw): its picture, in the language of the texts. Kanon.exe 0x14002d170, CARTAGRA.exe
// 0x1400385d0, LUNARiA.exe 0x14002f040, AIR.exe 0x14002e4a0.
void Manual::drawPagePicture(ItemSelect::Page& page) {
    const auto index = static_cast<size_t>(page.index);
    const std::vector<int>& ids = pageIds_[static_cast<size_t>(languageNow())];
    if (index >= pagePictures_.size() || index >= ids.size()) return;
    Image* picture = pagePictures_[index].get();
    if (!picture) return;
    picture->open(ids[index]);
    picture->show();
    picture->smooth = 0;
    picture->params.linear = false;
    picture->setPlace(page.x, page.y);
    picture->draw(255);
}

// After a list has drawn. Kanon.exe, AIR.exe: nothing. CARTAGRA.exe 0x140038450, LUNARiA.exe 0x1401c2310.
void Manual::afterList() {
    if (!rules_.bandBehindHints) return;
    const GuideStyle& guide = engine_.style->guide;
    engine_.canvas->fillRectAtTask(0.0f, static_cast<float>(height - guide.bottomMargin - guide.lineHeight), static_cast<float>(width),
                                   static_cast<float>(guide.lineHeight), rules_.band, kModeNormal);
}

// The row of marks between the hints: a box behind all, a box for the page that is shown, a dot for each page and a number for
// every tenth. Kanon.exe 0x140301010, CARTAGRA.exe 0x140363170, LUNARiA.exe 0x1402fe120, AIR.exe 0x140300010.
void Manual::drawMarks(int current, int count, int x, int y, int boxWidth, int boxHeight, float at, int markWidth) {
    Parts& parts = *engine_.parts;
    const bool small = width == 0x500;
    const int radius = small ? 8 : 12;
    y += rules_.marksDown;
    const int smaller = width * 4 / 0x500, in = width * 2 / 0x500;
    const bool shadow = rules_.markLook == ManualRules::MarkLook::Shadow;
    if (shadow) {
        const auto line = [&](int right, int down, int wider, int higher) {
            parts.outline(orNaN(x + right), orNaN(y + down), orNaN(boxWidth + wider), orNaN(boxHeight + higher), 0xff999999);
        };
        line(-3, -8, 6, 13);
        line(1, -3, -2, 3);
        line(2, -2, -4, 1);
        engine_.canvas->fillRectAtTask(orNaN(x + 3), orNaN(y - 1), orNaN(boxWidth - 6), orNaN(boxHeight - 1), rules_.marksTrack, kModeNormal);
        engine_.canvas->fillRectAtTask(static_cast<float>(in) + at, orNaN(y - 4 + in), orNaN(markWidth - smaller), orNaN(boxHeight - smaller + 5),
                                       rules_.marksThumb, kModeNormal);
    } else {
        parts.frame(radius, orNaN(x), orNaN(y), orNaN(boxWidth), orNaN(boxHeight), 1, rules_.marksTrack);
        if (rules_.markLook == ManualRules::MarkLook::Ring)
            parts.frameWithMode(kModeAdd, radius, orNaN(x), orNaN(y), orNaN(boxWidth), orNaN(boxHeight), 9, 0x20ffffff);
        parts.frame(radius, static_cast<float>(in) + at, orNaN(in + y), orNaN(markWidth - smaller), orNaN(boxHeight - smaller), 1, rules_.marksThumb);
    }
    for (int i = 0, across = 0; i < count; ++i, across += boxWidth) {
        const uint32_t colour = i == current ? rules_.markShown : rules_.mark;
        const int left = across / count + x;
        if (shadow ? (i + 1) % 5 == 0 || i == 0 || i + 1 == count : (i + 1) % 10 == 0) {
            const int size = small ? 14 : 20;
            parts.number(size, left, (boxHeight - size) / 2 + y, markWidth, static_cast<unsigned>(i + 1), colour);
            continue;
        }
        const int size = small ? 15 : 24;
        if (const TextFont* font = engine_.fonts->find(size))
            engine_.fonts->drawCentred(*font, orNaN(markWidth / 2 + left), orNaN((boxHeight - size) / 2 + y), static_cast<float>(size), colour, u"\u30fb");
    }
}

}  // namespace nyan::luca

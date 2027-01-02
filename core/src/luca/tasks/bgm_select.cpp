#include "nyan/luca/tasks/bgm_select.hpp"

#include <algorithm>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/text_object.hpp"
#include "nyan/luca/title_text.hpp"

namespace nyan::luca {

namespace {

constexpr int kStrip = 0x34;      // where the window can be pulled down
constexpr int kShadeFrames = 12;
constexpr int kBeside = 32;       // a flick down so near the rows is meant for them
constexpr int kFirstMusic = 100000;  // the first id of the music files (Kanon.exe 0x140f5b3c4)
constexpr int kClose = 0, kOwn = 1;  // the hints
constexpr uint64_t kCloseKey = 0x4000, kOwnKey = 0x1000;  // their pictures
constexpr uint64_t kCloseKeys = 0x4000800004000;          // Escape and the pad's buttons for it
constexpr uint64_t kOwnKeys = 0x100000001000;
constexpr int kCloseSound = 2, kOwnSound = 6;             // of SYSSE.PAK

uint32_t fainter(uint32_t colour, int amount) {
    const uint32_t alpha = (colour >> 24) * static_cast<uint32_t>(amount) / 255;
    return std::min<uint32_t>(alpha, 255) << 24 | (colour & 0xffffff);
}

}  // namespace

// Values: the slots and functions named in the header, and the exes' start-up code (LUNARiA.exe 0x14001c600 to 0x14001c730,
// CARTAGRA.exe 0x14001ddc0, AIR.exe 0x14001c620, Kanon.exe 0x14001c1a0).
BGMSelectRules bgmSelectRulesFor(LucaGame game) {
    BGMSelectRules rules;
    // LUNARiA.exe and CARTAGRA.exe draw it for a screen of 1920 pixels.
    const auto large = [&] {
        rules.rows = 11;
        rules.rowHeight = 87;
        rules.textSize = 44;
        rules.numberSize = {42, 42, 42};
        rules.numberDown = {0, 0, 0};
        rules.rowRoom = 56;
        rules.headingSize = 40;
        rules.headingRoom = 0;
        rules.headingByItsLanguage = false;
        rules.scrollRoom = 24;
        rules.radius = 12;
        rules.inset = 6;
        rules.hasShine = true;
        rules.noteSize = 48;
        rules.barFromRow = 7;
        rules.barGroove = 4;
        rules.barGrooveWidth = 6.0f;
        rules.barThumbInset = 2;
        rules.windowRadius = 12;
        rules.windowSide = 15;
        rules.windowTop = 78;
        rules.windowBelow = 15;
        rules.hintUp = 57;
        rules.hintUpMore = {3, 6};
        rules.hintInWindow = true;
        rules.lineAround = 4;
        rules.up = 65;
        rules.down = 63;
        rules.hintLineHeight = 57;
        rules.hintLift = 4;
        rules.hintLowerAt35 = false;
        rules.hintMayLeaveScreen = false;
    };
    switch (game) {
        case LucaGame::Lunaria:
            large();
            rules.row = {0xffffffff, 0xffffffff};
            rules.glow = {0xffe6d28c, 0xffe6d28c};
            rules.shine = {0x00d7462d, 0x00d7462d};
            rules.ring = rules.note = rules.number = 0xffd7462d;
            rules.name = {{{0xff000000, 0, 0xff000000}, {0xff000000, 4, 0x00ffaf50}}};
            rules.barGrooveColour = 0xffffffff;
            rules.barThumbColour = 0xffc8aa32;
            rules.shade = 0x80000000;
            rules.window = 0xffc8c8c8;
            rules.headingUp = 60;
            rules.heading = 0xff505050;
            rules.line = 0xff808080;
            rules.hintBox = {0xffededed, 0xffededed};
            rules.hintOver = {0x3c000000, 0x3c000000};
            rules.ownHintOver = true;
            rules.hintNoShine = true;
            rules.hintGreyBox = {0x20ededed, 0x20ededed};
            rules.hintGreyText = {0x20000000, 0x20555555, 0};
            rules.hintHighlight = 0xffd7462d;
            break;
        case LucaGame::Harmonia:  // its colours: 0x14046d75c to 0x14046d85c, 0x1405589c8, 0x140558a18, 0x140558f00, 0x14050782c, 0x140507a98
            large();
            rules.rows = 10;
            rules.rowHeight = 96;
            rules.textSize = 48;
            rules.textSpaceWidth = 13;
            rules.numberSize = {44, 44, 44};  // 0x140558ee0; the third comes from the start-up code
            rules.numberDown = {-2, -2, -2};
            rules.rowRoom = 52;
            rules.inset = 2;
            rules.noteSize = 44;
            rules.row = {0xffffffff, 0xffffffff};
            rules.glow = {0xffe6d296, 0xffe6d296};
            rules.ring = rules.note = rules.number = 0xff965a0f;
            rules.name = {{{0xff000000, 0, 0xff000000}, {0xff000000, 0, 0xff000000}}};
            rules.barGrooveColour = 0xffffffff;
            rules.barThumbColour = 0xffc8aa32;
            rules.shade = 0x80000000;
            rules.window = 0xffc8c8c8;
            rules.headingUp = 63;
            rules.heading = 0xff505050;
            rules.line = 0xff808080;
            rules.hintLineHeight = 62;
            rules.hintLift = 0;
            rules.hintWidest = true;
            rules.hintBox = {0xffededed, 0xffededed};
            rules.hintOver = {0x3c000000, 0x3c000000};
            rules.ownHintOver = true;
            rules.hintNoShine = true;
            rules.hintGreyBox = {0x28ededed, 0x28ededed};
            rules.hintGreyText = {0x28000000, 0x28000000, 0};
            rules.hintHighlight = 0xffe6d296;
            break;
        case LucaGame::KousaiToshi:  // its colours: 0x1404eac5c to 0x1404ead5c, 0x14059de58, 0x14059dea8, 0x14059ebe0, 0x140583c2c, 0x140583c3c
            large();
            rules.rows = 10;
            rules.rowHeight = 96;
            rules.radius = 0;
            rules.row = {0x00000000, 0xfff0dcaf};
            rules.glow = {0xffc49a00, 0xffc49a00};
            rules.glowIsBorder = true;
            rules.mark = {60005, 60006};
            rules.name = {{{0xff000000, 0, 0xff000000}, {0xff000000, 0, 0xff000000}}};
            rules.barThumbInset = 1;
            rules.barThumbLess = 1;
            rules.barThumbRadius = 0;
            rules.barGrooveColour = 0xff999999;
            rules.barThumbColour = 0xffc49a00;
            rules.windowRadius = 0;
            rules.window = 0xdc999999;
            rules.headingUp = 63;
            rules.heading = 0xffffffff;
            rules.line = 0xffffffff;
            rules.hintBox = {0xff3c3c3c, 0xff3c3c3c};
            rules.hintGreyBox = {0, 0};
            rules.shade = 0xbe000000;
            rules.ownHintText = false;
            rules.hintHighlight = 0xfff0dcaf;
            break;
        case LucaGame::Cartagra:
            large();
            rules.row = {0x00000000, 0x3cffa564};
            rules.glow = {0x00ffa564, 0x78ffa564};
            rules.shine = {0xe6ffffff, 0x64ffa564};
            rules.ring = rules.note = rules.number = 0xffffa564;
            rules.name = {{{0xffffffff, 0, 0xff000000}, {0xffffffff, 4, 0xb4ffaf50}}};
            rules.barGrooveColour = 0xc850372f;
            rules.shade = 0xbe000000;
            rules.window = 0xdc50372f;
            rules.headingUp = 63;
            rules.heading = 0xffc8c8c8;
            rules.line = 0x50000000;
            rules.hintBox = {0xff3c3c3c, 0xff3c3c3c};
            rules.hintGreyBox = {0, 0};
            rules.ownHintText = false;
            rules.hintHighlight = 0xffffa564;
            break;
        case LucaGame::SnowGlobe:  // its colours: 0x14048c75c to 0x14048c85c, 0x140532e58, 0x140532ea8, 0x140583d48, 0x140516d4c, 0x140516d5c
            rules.rows = 11;
            rules.rowHeight = 58;
            rules.rowRoom = 38;
            rules.headingRoom = 0;
            rules.headingByItsLanguage = false;
            rules.numberDown = {0, 0, 0};  // 0x1418244c0
            rules.hasShine = true;
            rules.noteSize = 30;
            rules.row = {0xffffffff, 0xffffffff};
            rules.glow = {0xffffd269, 0xffffd269};
            rules.ring = rules.note = rules.number = 0xffcda55a;
            rules.name = {{{0xff000000, 0, 0xff000000}, {0xff000000, 0, 0xff000000}}};
            rules.barFromRow = 5;
            rules.barGrooveColour = 0xff4b413c;
            rules.windowSide = 10;
            rules.windowTop = 52;
            rules.windowBelow = 10;
            rules.window = 0xffc8c8c8;
            rules.headingUp = 42;
            rules.shade = 0x80000000;  // 0x140516d6c
            rules.heading = 0xff505050;
            rules.hintUpMore = {3, 6};
            rules.hintInWindow = true;
            rules.line = 0x37808080;
            rules.up = 44;
            rules.down = 42;
            rules.hintLineHeight = 38;
            rules.hintTextLower = {0.0f, 2.0f, 2.0f, 0.0f, 0.0f};
            rules.hintLowerAt35 = false;
            rules.hintBox = {0xfff0f0f0, 0xfff0f0f0};
            rules.hintGreyBox = {0, 0};
            rules.hintHighlight = 0xffcda55a;
            rules.hintMayLeaveScreen = false;
            break;
        case LucaGame::Air:
            rules.ownTrackIsTitles = false;
            rules.headingRoom = 0;
            rules.headingByItsLanguage = false;
            rules.glow = {0x4cc8b464, 0x4cc8b464};
            rules.ring = rules.note = rules.number = 0xffc8b464;
            rules.window = 0xbfb9553c;
            break;
        case LucaGame::SummerPocketsRB:
            // Not checked in SummerPocketsRB.exe, whose code can't be read. Data: the colours, at the places of its .rdata and .data that belong
            // to those CARTAGRA.exe and LUNARiA.exe read (0x1406dd15c, 0x1406dd18c, 0x1406dd19c, 0x1406dd1ac, 0x1406dd25c, 0x1407fcd98,
            // 0x1407fce28, 0x1407fdba0, 0x1407ef8fc, 0x1407e2c1c). Its drawing of the bar (0x140207510) is as long as CARTAGRA.exe's.
            // guess: the sizes, which are the same in the two exes for 1920 pixels, but for headingUp (CARTAGRA.exe's); no box in the rows
            // (nothing like CARTAGRA.exe's 0x14059fe38 is in its .data); the hints' plates, the game's own.
            large();
            rules.row = {0, 0};
            rules.glow = {0x00ffa564, 0x78ffa564};
            rules.shine = {0xe6ffffff, 0x64ffa564};
            rules.ring = rules.note = rules.number = 0xffdacc8d;
            rules.barGrooveColour = 0xff6d6100;
            rules.barThumbColour = 0xffdacc8d;  // 0x1407ef8f8, between the groove's and the shade's, as in the others
            rules.shade = 0xbe000000;
            rules.window = 0xbf8b7f00;
            rules.headingUp = 63;
            rules.heading = 0xfff8eabf;
            rules.line = 0x00776b00;
            rules.hintBox = guideStyleFor(game).box;
            rules.hintGreyBox = guideStyleFor(game).greyBox;
            rules.hintHighlight = 0xffdacc8d;
            break;
        case LucaGame::Loopers:
            // guess: as LUNARiA.exe, the nearest in age, in the game's pink: 0x14042ea34 holds it three times in a row, as the others hold the
            // colour of ring, number and note. Not checked in LOOPERS.exe.
            rules = bgmSelectRulesFor(LucaGame::Lunaria);
            rules.ring = rules.note = rules.number = rules.hintHighlight = 0xff9600e6;
            break;
        default: break;
    }
    return rules;
}

// The constructors (Kanon.exe 0x1401bbe00, LUNARiA.exe 0x1401b8dc0, CARTAGRA.exe 0x14021d720) and INIT: Kanon.exe 0x1401bc020,
// CARTAGRA.exe 0x14021d960, LUNARiA.exe 0x1401b8ff0, AIR.exe 0x1401c0d60: the hints' look. INIT also makes the list
// of the extras' music page, listedMusicTracks().
BGMSelect::BGMSelect(Engine& engine)
    : Task(*engine.tasks), engine_(engine), rules_(bgmSelectRulesFor(engine.game)), slide_(engine), list_(engine), hints_(engine),
      marks_{Image(engine), Image(engine)} {
    GuideStyle& style = hints_.style;
    if (rules_.hintLift != 0) {
        const float up = engine.width == 1280 ? static_cast<float>(rules_.hintLift / 2) : static_cast<float>(rules_.hintLift);
        for (size_t i = 0; i < 3; ++i) {
            style.iconOffset[i].y -= up;
            style.textOffset[i].y -= up;
        }
    }
    if (rules_.hintLowerAt35 && style.lineHeight == 35) {
        constexpr std::array<float, 3> kTextDown{2.0f, 3.0f, 2.0f};
        for (size_t i = 0; i < 3; ++i) {
            style.iconOffset[i].y += 2.0f;
            style.textOffset[i].y += kTextDown[i];
        }
    }
    for (size_t i = 0; i < style.textOffset.size(); ++i) style.textOffset[i].y += rules_.hintTextLower[i];
    if (rules_.hintLineHeight != 0) style.lineHeight = rules_.hintLineHeight;
    style.box = rules_.hintBox;
    style.greyBox = rules_.hintGreyBox;
    if (rules_.ownHintText) {
        // (And the "/" between two keys is black in Kanon.exe and AIR.exe; no hint here has two.)
        style.text = rules_.hintText;
        style.greyText = rules_.hintGreyText;
    }
    if (rules_.ownHintOver) style.over = rules_.hintOver;
    if (rules_.hintNoShine) style.shine = 0;
    style.highlight = rules_.hintHighlight;
}

void BGMSelect::listFiles(FileList& files) {
    for (const int id : rules_.mark)
        if (id != 0) files.add(FileKind::Images, id);
}

void BGMSelect::open(int& chosen) {
    heading_ = fixedText(*engine_.exe, FixedText::HintMusic);
    hasOwnTrack_ = true;
    chosen_ = &chosen;
    start();
}

void BGMSelect::open(const std::array<std::u16string, kMostLanguages>& heading, int& chosen) {
    heading_ = heading;
    hasOwnTrack_ = false;
    chosen_ = &chosen;
    start();
}

void BGMSelect::beforeFibers() {
    if (hasFocus()) engine_.languageIndicator().nextLanguage();
}

size_t BGMSelect::languageNow() const {
    const int language = static_cast<int>(engine_.language);
    return language < int(kMostLanguages) ? static_cast<size_t>(language) : 0;
}

// The title's track: 100001 in LUNARiA.exe, 100012 in Kanon.exe, by the state of the game in CARTAGRA.exe (0x140220910), and none
// in AIR.exe, whose title has a sound instead.
int BGMSelect::ownTrack() const { return hasOwnTrack_ && rules_.ownTrackIsTitles ? engine_.titleMenu().look().music() : 0; }

int BGMSelect::current() const { return chosen_ != nullptr && *chosen_ >= 0 ? *chosen_ : ownTrack(); }

int BGMSelect::shownWidth() const { return rowWidth_[languageNow()]; }

void BGMSelect::prepareDraw() {
    shade_.stepsWhenAsked = false;
    shade_.step(engine_.motion, engine_.motionRules);
    // The exe takes the page for granted: slot 3 is only called while the task is open. Here MAIN may not have been there yet.
    if (list_.pages.empty()) return;

    ItemSelect::Page& page = list_.currentPage();
    for (ItemSelect::Item& item : page.items) item.width = static_cast<float>(shownWidth());
    page.fitWidth();
    const bool whole = page.width == 0 || page.height == 0;
    const int across = whole ? engine_.width : page.width, down = whole ? engine_.height : page.height;
    const int bar = page.barY.reach != 0.0f ? rules_.scrollRoom : 0;
    page.layout.y = (height - down - rules_.up) / 2 + rules_.down;
    page.layout.x = (width - across - bar) / 2;
    page.place(false);
    page.place(false);
    if (hasOwnTrack_) hints_.setState(kOwn, current() == ownTrack() ? GuideButtons::kGrey : GuideButtons::kUsable);
}

// How wide the rows are in each language: for every track, heard or not.
void BGMSelect::measure() {
    Text text(engine_);
    text.create(width, 1, 200);
    for (size_t i = 0; i < rowWidth_.size(); ++i) {
        const int language = static_cast<int>(i);
        numberWidth_[i] = static_cast<int>(static_cast<double>(rules_.numberSize[i]) * 2.75);
        int widest = 0;
        for (const MusicTrack& track : tracks_) {
            text.baseSize = text.size = rules_.textSize;
            text.baseSpacing = 0;
            text.spaceWidth = rules_.textSpaceWidth;
            text.language = language;
            text.setRawText(shownTitle(track.title[static_cast<size_t>(languageWithText(track.title, language))], static_cast<int>(TitleUse::Plain)));
            widest = std::max(widest, text.widest);
            text.clear();
        }
        widest += numberWidth_[i] + rules_.numberSize[i] / 2 + rules_.textSize / 2 + rules_.rowRoom;

        // Heading and hint have to fit over them.
        const std::u16string& heading = heading_[static_cast<size_t>(languageWithText(heading_, language))];
        const TextFont* font = rules_.headingByItsLanguage ? engine_.fonts->find(rules_.headingSize, language) : engine_.fonts->find(rules_.headingSize);
        const int headingWidth = font != nullptr ? engine_.fonts->width(*font, static_cast<float>(rules_.headingSize), heading) : 0;
        // (The exe asks for the row's side, which is the right one here.)
        const float hint = hints_.place.x.value() - static_cast<float>(hints_.extent(language));
        rowWidth_[i] = std::max(widest, static_cast<int>(hint) + headingWidth + rules_.headingRoom);
    }
    text.unlink();
}

void BGMSelect::addRows() {
    const int across = *std::max_element(rowWidth_.begin(), rowWidth_.end());
    list_.hoverOnly = 1;
    ItemSelect::Page& page = list_.addPage();
    page.scrolledByHand = true;
    page.standInRows(rules_.rows, across, rules_.rowHeight, across, rules_.rowHeight);

    for (size_t i = 0; i < tracks_.size(); ++i) {
        const MusicTrack& track = tracks_[i];
        // (With App's debug switch 0x140583b04 all of them are there.)
        if (i > 0 && !engine_.systemData().musicHeard(track.number - kFirstMusic)) continue;
        // Kanon.exe 0x1400622b0: an item without pictures.
        ItemSelect::Item& item = page.add(kUnset, kUnset, nullptr);
        ItemSelect::Caption& caption = item.caption;
        caption.clear();
        caption.text = shownTitles(track, static_cast<int>(TitleUse::Plain));
        caption.size.fill(rules_.textSize);
        caption.spaceWidth.fill(rules_.textSpaceWidth);
        caption.spacing.fill(0);
        caption.lineSpacing.fill(0);
        caption.colour = rules_.name[0].colour;
        caption.style = rules_.name[0].style;
        caption.backColour = rules_.name[0].back;
        caption.alignX = -1;
        caption.alignY = 0;
        caption.left = caption.top = caption.right = caption.bottom = 0;
        item.choice.value = static_cast<int>(i);
        item.choice.value2 = track.number;
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawRow(one, cursor); };
    }
    page.waitAfter = page.waitAfterTouch = 0;
    // Kanon.exe 0x1400857b0: the decision itself is silent, the track is heard.
    page.playSound = [this](ItemSelect::Item&, int sound) {
        if (sound != 4) engine_.sound->system().play({.id = sound, .mode = -1});
    };
    page.barY.x = -1;
    page.barY.y = 0;
    page.barY.before = page.barY.after = 0;
    page.barY.width = width * 12 / 1280;
    page.drawBarY = [this](ItemSelect::Page&, int x, int y, int w, int h, float thumbAt, int thumbLength) { drawBar(x, y, w, h, thumbAt, thumbLength); };
    if (page.barY.reach != 0.0f) page.layout.wrapY = 0;
    // Kanon.exe 0x1401bf160: the rows are cut to the page.
    list_.onFrame = [](ItemSelect& list) {
        const ItemSelect::Page& shown = list.currentPage();
        if (shown.width != 0 && shown.height != 0) list.cut = {shown.x, shown.y, shown.width, shown.height};
        else list.cut = {0, 0, list.services().width, list.services().height};
    };
}

// The key, the hint, a flick down or the wheel (unless it is over rows that are scrolled down), the right button.
bool BGMSelect::closeAsked() {
    Input& input = *engine_.input;
    if (input.keys.isPressed(kCloseKeys)) return true;
    if (hints_.pressed(kClose)) return true;
    if (input.pointers.flicksDown()) {  // or the wheel
        ItemSelect::Page& page = list_.currentPage();
        const bool whole = page.width == 0 || page.height == 0;
        // Where the press began, moved with what the task draws; the area moves with the task alone.
        Point at = input.pointers[0].start;
        at.x += x() + (drawnX ? drawnX->value() : 0.0f);
        at.y += y() + (drawnY ? drawnY->value() : 0.0f);
        const float left = static_cast<float>((whole ? 0 : page.x) - kBeside) + x(), top = static_cast<float>(whole ? 0 : page.y) + y();
        const float across = static_cast<float>((whole ? engine_.width : page.width) + 2 * kBeside);
        const float down = static_cast<float>(whole ? engine_.height : page.height);
        const bool on = left <= at.x && at.x < across + left && top <= at.y && at.y < down + top;
        if (!on || static_cast<int>(page.scrollY.now(engine_)) == 0) return true;
    }
    return input.mouse.right.clicked();
}

bool BGMSelect::ownTrackAsked() {
    return hasOwnTrack_ && (engine_.input->keys.isPressed(kOwnKeys) || hints_.pressed(kOwn));
}

void BGMSelect::backToOwnTrack() {
    if (current() == ownTrack()) return;
    if (engine_.input->keys.isPressed(kOwnKeys)) engine_.sound->system().play({.id = kOwnSound, .mode = -1});
    *chosen_ = -1;
    const int track = current();
    ItemSelect::Page& page = list_.currentPage();
    for (const ItemSelect::Item& item : page.items) {
        if (item.choice.value2 != track) continue;
        list_.setCursor(item.index);
        if (item.index >= rules_.rows) page.scrollToCursor(0);
        else page.scrollY.put(static_cast<float>(page.barY.reach < 0.0f ? static_cast<int>(page.barY.reach) : 0));
        break;
    }
    engine_.titleMenu().playTrack(track);
}

void BGMSelect::main() {
    takesInput = true;
    tasks().findActive();
    if (tracks_.empty()) tracks_ = readMusicTracks(engine_);

    for (size_t i = 0; i < marks_.size(); ++i)
        if (rules_.mark[i] != 0) marks_[i].open(rules_.mark[i]);

    hints_.setUp(GuideButtons::kRight);
    hints_.add(kClose, kCloseKey, fixedText(*engine_.exe, FixedText::HintClose));
    if (hasOwnTrack_) hints_.add(kOwn, kOwnKey, fixedText(*engine_.exe, FixedText::HintDefaults));
    if (rules_.hintMayLeaveScreen) hints_.mayLeaveScreen = true;
    if (rules_.hintWidest) {
        const std::array<std::u16string, kMostLanguages> close = fixedText(*engine_.exe, FixedText::HintClose);
        int widest = 0;
        for (int language = 0; language < languageCount(engine_.game); ++language) {
            const int size = engine_.style->guide.size[static_cast<size_t>(language)];
            const TextFont* font = engine_.fonts->find(size, language);
            const int wide = font ? engine_.fonts->width(*font, static_cast<float>(size), close[static_cast<size_t>(language)], language) : 0;
            widest = std::max(widest, size + wide);
        }
        std::array<int, kMostLanguages> widths{};
        widths.fill(widest);
        hints_.setWidths(kClose, widths);
    }
    measure();
    addRows();

    shade_.put(255);
    shade_.rise(kShadeFrames);
    slide_.slideInAlone(kStrip);
    list_.enter();
    while (slide_.step(true)) Fiber::yield();
    list_.start();

    const auto closingSound = [&] { engine_.sound->system().play({.id = kCloseSound, .mode = -1}); };
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            closingSound();  // pulled off the screen
            break;
        }
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (!list_.running && !list_.inCallback) {
            *chosen_ = list_.choice().value2;
            engine_.titleMenu().playTrack(*chosen_);
            list_.start();
        }
        if (closeAsked()) {
            engine_.input->pointers.use();
            closingSound();
            slide_.slideOut();
            break;
        }
        if (ownTrackAsked()) backToOwnTrack();
    }

    shade_.fall(kShadeFrames);
    while (slide_.step(true)) Fiber::yield();
    while (shade_.moving(engine_)) Fiber::yield();
}

// In 0x1401bdcd0: two digits, or three if there are a hundred tracks, each in the middle of a cell, and a full stop.
void BGMSelect::drawNumber(int number, int x, int y) {
    const size_t language = languageNow();
    const int size = rules_.numberSize[language];
    const TextFont* font = engine_.fonts->find(size);
    if (font == nullptr) return;
    std::string digits = std::to_string(number);
    const size_t least = tracks_.size() >= 100 ? 3 : 2;
    if (digits.size() < least) digits.insert(0, least - digits.size(), '0');
    const int cell = size * 21 / 32;
    for (const char digit : digits) {
        const std::u16string text(1, static_cast<char16_t>(digit));
        const int wide = engine_.fonts->width(*font, static_cast<float>(size), text);
        engine_.fonts->draw(*font, static_cast<float>((cell - wide) / 2 + x), static_cast<float>(y), static_cast<float>(size), rules_.number, text);
        x += cell;
    }
    engine_.fonts->draw(*font, static_cast<float>(x), static_cast<float>(y), static_cast<float>(size), rules_.number, u".");
}

void BGMSelect::drawRow(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const size_t isChosen = item.choice.value2 == current() ? 1 : 0;
    const auto box = [&](int inset, int style, uint32_t colour) {
        engine_.parts->frame(rules_.radius, static_cast<float>(left + inset), static_cast<float>(top + inset), static_cast<float>(shownWidth() - 2 * inset),
                             static_cast<float>(rules_.rowHeight - 2 * inset), style, colour);
    };
    if (rules_.row[isChosen] >> 24 != 0) box(rules_.inset, 1, rules_.row[isChosen]);
    if (item.index == cursor.item && rules_.glowIsBorder) {
        // Each bar asks for the glow anew, which is the same within a frame.
        constexpr int kThick = 4;
        const uint32_t colour = fainter(rules_.glow[isChosen], std::min(list_.glow(cursor), 255));
        const int across = shownWidth() - 2 * rules_.inset, inner = rules_.rowHeight - 2 * rules_.inset - 2 * kThick;
        const auto bar = [&](int x, int y, int w, int h) {
            engine_.parts->frame(0, static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h), 1, colour);
        };
        const int x = left + rules_.inset, y = top + rules_.inset;
        bar(x, y, across, kThick);
        bar(x, y + kThick, kThick, inner);
        bar(x, y + kThick + inner, across, kThick);
        bar(x + across - kThick, y + kThick, kThick, inner);
    } else if (item.index == cursor.item) {
        box(rules_.inset, 1, fainter(rules_.glow[isChosen], std::min(list_.glow(cursor), 255)));
        if (rules_.hasShine) box(rules_.inset, 9, fainter(rules_.shine[isChosen], std::min(list_.glow(cursor), 255)));
    }
    if (isChosen != 0 && rules_.mark[0] == 0) {
        for (int i = 1; i <= 3; ++i) box(rules_.inset + i, 3, rules_.ring);
    }

    const ItemSelect::Box text = list_.captionBox(item);
    const size_t language = languageNow();
    const int size = item.caption.size[language];
    int x = size / 2 + left;
    const int y = top + text.y;
    if (item.index > 0 && rules_.mark[0] != 0) {
        Image& mark = marks_[isChosen];
        mark.setPlace(x, y + 1 + (size - static_cast<int>(mark.height)) / 2);
        mark.drawRect();
        x += static_cast<int>(mark.width) + 8;
    } else if (item.index > 0) {
        if (isChosen != 0) {
            drawTexts(*engine_.fonts, static_cast<float>(x - size / 4), static_cast<float>(y + (size - rules_.noteSize) / 2),
                      static_cast<float>(rules_.noteSize), rules_.note, {u"\u266a", u"", u""});
            x += rules_.noteSize;
        }
        drawNumber(item.choice.value, x, rules_.numberDown[language] - rules_.numberSize[language] + text.h + y);
        x += numberWidth_[language];
    }
    ItemSelect::Caption caption = item.caption;
    const BGMSelectRules::NameLook& look = rules_.name[isChosen];
    caption.colour = look.colour;
    caption.style = look.style;
    caption.backColour = look.back;
    caption.left = x - left;
    list_.drawCaption(item, caption);
}

void BGMSelect::drawBar(int x, int y, int w, int h, float thumbAt, int thumbLength) {
    const int alpha = list_.currentPage().drawnAlpha;
    const int from = x + rules_.barFromRow;
    engine_.canvas->fillRectAtTask(static_cast<float>(from - rules_.barGroove + w / 2), static_cast<float>(y), rules_.barGrooveWidth,
                                   static_cast<float>(h), fainter(rules_.barGrooveColour, alpha), kModeNormal);
    engine_.parts->frame(width * rules_.barThumbRadius / 1280, static_cast<float>(from + rules_.barThumbInset - 1), thumbAt,
                         static_cast<float>(w - 2 * rules_.barThumbInset - rules_.barThumbLess), static_cast<float>(thumbLength), 1, fainter(rules_.barThumbColour, alpha));
}

void BGMSelect::draw(DrawStep step) {
    if (step != DrawStep::Popup || list_.pages.empty()) return;
    // Its own shade, unless there is one behind the menus already.
    if (engine_.app().menuShade().value() == 0) {
        if (const int shade = shade_.now(engine_); shade != 0) {
            engine_.canvas->fillRect(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), fainter(rules_.shade, shade), kModeNormal);
        }
    }

    ItemSelect::Page& page = list_.currentPage();
    const int left = page.x, top = page.y;
    const int bar = page.barY.reach != 0.0f ? rules_.scrollRoom : 0;
    const int down = page.width == 0 || page.height == 0 ? engine_.height : page.height;
    const int across = shownWidth();
    engine_.parts->frame(rules_.windowRadius, static_cast<float>(left - rules_.windowSide), static_cast<float>(top - rules_.windowTop),
                         static_cast<float>(across + 2 * rules_.windowSide + bar), static_cast<float>(down + rules_.windowTop + rules_.windowBelow), 1,
                         rules_.window);

    if (const TextFont* font = engine_.fonts->find(rules_.headingSize)) {
        const std::u16string& heading = heading_[static_cast<size_t>(languageWithText(heading_, static_cast<int>(engine_.language)))];
        engine_.fonts->draw(*font, static_cast<float>(left), static_cast<float>(top - rules_.headingUp), static_cast<float>(rules_.headingSize),
                            rules_.heading, heading);
    }

    float hintX = static_cast<float>(across + bar + left);
    if (rules_.hintInWindow) {
        hintX = static_cast<float>(across - hints_.style.gap - width * 2 / 1280 + left + rules_.windowSide + bar);
        if (hints_.style.over[0] >> 24 != 0 || hints_.style.over[1] >> 24 != 0) hintX -= static_cast<float>(width * 2 / 1920);
    }
    hints_.place.put(hintX, static_cast<float>(top - rules_.hintUpMore[width == 1280 ? 0 : 1] - rules_.hintUp));
    hints_.draw(255);

    if (rules_.line >> 24 != 0) {
        const int around = width * rules_.lineAround / 1280, wider = width * 2 * rules_.lineAround / 1280;
        engine_.canvas->fillRectAtTask(static_cast<float>(left - around), static_cast<float>(top - around), static_cast<float>(across + wider + bar),
                                       static_cast<float>(wider + rules_.rows * rules_.rowHeight), rules_.line, kModeNormal);
    }
    list_.draw(255);
}

}  // namespace nyan::luca

#include "nyan/luca/tasks/music.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/tasks/trophy.hpp"
#include "nyan/luca/title_text.hpp"

namespace nyan::luca {

// Addresses without a name are Kanon.exe's.

namespace {

constexpr int kFirstMusic = 100000;   // the archive's numbers begin behind it (0x140f5b3c4)

constexpr int kBackHint = 0;
constexpr uint64_t kBackKeys = 0x4000;       // the hint's picture
constexpr uint64_t kBack = 0x4000800004000;  // Escape, the pad's B, and its button for the menu
constexpr int kCloseSound = 2;               // of SYSSE.PAK
constexpr int kDecideSound = 4;              // which this list doesn't make: the music is what is to be heard
constexpr int kLouderFrames = 60, kBackFrames = 12;
constexpr int kFullLoudness = 0x8000;

// AIR.exe 0x140082ca0: the background of the second and of the third end.
constexpr int32_t kSecondBackground = 12076, kThirdBackground = 12077;
// LUNARiA.exe 0x140081f20: what the end roll plays counts as heard when the scenario has been read.
constexpr int32_t kRollsHeard = 12013;
constexpr std::array<int, 2> kRollPieces = {100029, 100030};
constexpr int kLongTitlesFrom = 25;          // LUNARiA.exe 0x140084090: their bars are longer in English

// The bars of LUNARiA.exe, 0x140081be0: left end, middle, right end.
std::array<Parts::Cell, 3> barAt(int y, int length) {
    const auto v = static_cast<int16_t>(y);
    return {{{0, v, 40, 74}, {200, v, 40, 74}, {static_cast<int16_t>(length - 40), v, 40, 74}}};
}

// Data: SummerPocketsRB.exe's painted lists: titles in rows of 72, and in rows of 90 with who wrote them; the 45 of the first game
// behind a first row for one not heard yet, then 15 more in pictures of their own. Each picture is there in three languages.
constexpr int kPanelX = 76, kPanelY = 118, kPanelFirst = 45;

Engine& checked(Engine& engine) {
    if (!engine.tasks) fail("Luca System: a page of music without a task list");
    return engine;
}

bool under(const ItemSelect::Item& item, const ItemSelect::Cursor& cursor) { return item.index == cursor.item; }

void drawAt(const PicturePointer<Image>& picture, int x, int y) {
    if (!picture) return;
    picture->setPlace(x, y);
    picture->drawRect();
}

void drawAt(const PicturePointer<Image>& picture, int x, int y, int alpha) {
    if (!picture) return;
    picture->setPlace(x, y);
    picture->drawPlain(alpha);
}

// CARTAGRA.exe 0x1400b4b90: the item's own alpha, the page's, and the page's strength.
int alphaOf(Services& services, ItemSelect::Item& item) {
    const int own = (item.usable ? item.alpha : item.greyAlpha).now(services);
    if (!item.page) return own;
    return item.page->strength.now(services) * (own * item.page->drawnAlpha / 0xff) / 0xff;
}

}  // namespace

// Read in the four exes: the list in MAIN, Kanon.exe 0x1400822d0, AIR.exe 0x140082ca0, LUNARiA.exe 0x140082160, CARTAGRA.exe
// 0x1400d9d40; the edges and shifts of its titles at 0x1404a5bc0, 0x14049d5f0, 0x1404a30e0, 0x140518a40, their colours at
// 0x140483980, 0x14047a780, 0x140480180, 0x1404eea80; the page numbers under the list in slot 18 (Kanon.exe and AIR.exe).
MusicRules musicRulesFor(LucaGame game) {
    MusicRules rules;
    const auto painted = [&] {
        rules.stepX = 580;
        rules.stepY = 91;
        rules.itemWidth = 580;
        rules.itemHeight = 76;
        rules.listWidth = 1160;
        rules.listY = 120;
        rules.turnY = 385;
        rules.drawsPageNumber = true;
    };
    switch (game) {
        case LucaGame::KousaiToshi:  // 0x1400b7b60, 0x1400b78a0, 0x140515180
            rules.rows = MusicRules::Rows::Whole;
            rules.files = {60255, 60256, 60219, 60217, 60218, 60222, 60220, 60221, 60225, 60223, 60224, 60228, 60226, 60227, 60229};
            rules.unheardText = ExeImage::kHere | 0x1404f1ec8;
            rules.stepX = 829;
            rules.stepY = 101;
            rules.itemWidth = 808;
            rules.itemHeight = 83;
            rules.listX = 136;
            rules.listY = 144;
            rules.pageMarks = true;
            rules.textSize = 48;
            rules.spaceWidth = 13;
            rules.alignX = -1;
            rules.left = 113;
            rules.top = 7;
            rules.right = 13;
            rules.textColour = 0xff000000;
            rules.unheardColour = 0x50000000;
            rules.languageKey = true;
            rules.secondChannel = true;
            rules.showsCredits = true;
            break;
        case LucaGame::Cartagra:  // 0x1400d9d40, 0x1400d9c20
            rules.rows = MusicRules::Rows::Frames;
            rules.files = {60029, 60027, 60028, 60030};
            rules.cells = 60029;
            rules.frames = 60027;
            rules.unheardText = 0x1404f17bc;
            rules.stepX = 750;
            rules.stepY = 120;
            rules.itemWidth = 732;
            rules.itemHeight = 82;
            rules.listWidth = 1482;
            rules.listY = 226;
            rules.turnY = 567;
            rules.pageMarks = true;
            rules.textSize = 44;
            rules.spaceWidth = 13;
            rules.left = rules.right = 20;
            rules.languageKey = true;
            rules.secondChannel = true;
            break;
        case LucaGame::Lunaria:  // 0x140082160, 0x140081ed0
        case LucaGame::Loopers:  // guess: the same page, its pictures have the same names and nearly the same cells
            rules.rows = MusicRules::Rows::Bars;
            rules.page = 2;
            rules.files = {60044, 60045, 60008, 60009};
            rules.cells = 60011;
            rules.mark = 60008;
            rules.plate = 60009;
            rules.unheardText = 0x140483bf8;
            rules.stepX = 874;
            rules.stepY = 102;
            rules.itemWidth = 848;
            rules.itemHeight = 74;
            rules.listWidth = 1722;
            rules.listY = 150;
            rules.turnY = 442;
            rules.pageMarks = true;
            rules.textSize = 48;
            rules.spaceWidth = 13;
            rules.alignX = -1;
            rules.left = 40;
            rules.right = 38;
            rules.shiftX = 38;
            rules.shiftY = -1;
            rules.textColour = 0xff000000;
            rules.unheardColour = 0x50000000;
            rules.trophy = 13;
            rules.languageKey = true;
            rules.showsCredits = true;
            if (game == LucaGame::Loopers) {  // Data: the pictures; not checked in LOOPERS.exe
                rules.files = {60030, 60031};
                rules.cells = 60033;
                rules.barRows = {200, 348, 274};
                rules.longTitles = false;
                rules.stepX = 840;
                rules.itemWidth = 800;
                rules.listWidth = 1640;
                rules.textSize = 36;
                rules.plateX = 168;
                rules.hintColour = 0xff9600e6;
                rules.mark = 60030;
                rules.plate = 60031;
                rules.unheardText = 0x1404435d8;
            }
            break;
        case LucaGame::SnowGlobe:  // 0x140087170, 0x140087050
            rules.rows = MusicRules::Rows::Lines;
            rules.page = 2;
            rules.files = {60005, 60023, 60024, 60002};
            rules.unheardText = ExeImage::kHere | 0x140492308;
            rules.noteSign = ExeImage::kHere | 0x140492354;
            for (size_t i = 0; i < 3; ++i) {
                constexpr uint64_t kPairs[3][2] = {{0x140492320, 0x140492318}, {0x140492330, 0x140492328}, {0x140492348, 0x140492338}};
                rules.replaced[i] = {ExeImage::kHere | kPairs[i][0], ExeImage::kHere | kPairs[i][1]};
            }
            rules.rowCount = 9;
            rules.stepX = 0x265;
            rules.stepY = 0x40;
            rules.itemWidth = 0x23c;
            rules.itemHeight = 0x34;
            rules.listX = 0x5a;
            rules.listY = 100;
            rules.turnY = 0x17e;
            rules.pageMarks = true;
            rules.textSizes = {30, 28, 28, 30, 30};
            rules.unheardSize = 30;
            rules.alignX = -1;
            rules.left = 35;
            rules.right = 9;
            rules.textColour = 0xff000000;
            rules.unheardColour = 0x50000000;
            rules.trophy = 11;
            rules.languageKey = true;
            rules.seenShown = false;
            break;
        case LucaGame::Air:  // 0x140082ca0, 0x140082b50
            painted();
            rules.files = {60039, 60040, 60038};
            rules.backgrounds = {60035, 60036, 60037};
            rules.cells = 60038;
            rules.unheardText = 0x14047ed70;
            rules.trophy = 14;
            rules.opensWithNone = true;
            rules.languageKey = true;
            break;
        case LucaGame::Harmonia:  // 0x140080e20, 0x140080cf0
            rules.rows = MusicRules::Rows::Sheet;
            rules.files = {60032, 60033, 60009};
            rules.unheardText = ExeImage::kHere | 0x14046fdd8;
            rules.inRows = true;
            rules.columns = rules.rowCount = 3;
            rules.stepX = 558;
            rules.stepY = 96;
            rules.itemWidth = 558;
            rules.itemHeight = 80;
            rules.listWidth = 1674;
            rules.listY = 169;
            rules.turnY = 270;
            rules.pageMarks = true;
            rules.textSize = 40;
            rules.spaceWidth = 13;
            rules.alignX = -1;
            rules.left = 88;
            rules.right = 26;
            rules.textColour = 0xff32506e;
            rules.unheardColour = 0x5032506e;
            rules.trophy = 12;
            break;
        case LucaGame::Kanon:  // 0x1400822d0, 0x1400821f0
        case LucaGame::SummerPocketsRB:  // guess, as Kanon.exe but for the look: not checked in SummerPocketsRB.exe
        case LucaGame::LittleBusters:  // not used: it has its own page, early_music.hpp
        case LucaGame::Unknown:
            painted();
            rules.titlesPainted = true;
            rules.files = {60029, 60030, 60028};
            rules.backgrounds = {60007, 0, 0};
            rules.cells = 60028;
            rules.unheardText = game == LucaGame::LittleBusters ? 0 : 0x140486c10;
            rules.textColour = 0xff4a4a4a;
            rules.unheardColour = 0x50000000;
            rules.trophy = 13;
            if (game == LucaGame::SummerPocketsRB) {
                rules.rows = MusicRules::Rows::Panel;
                rules.page = 1;
                rules.titlesPainted = rules.drawsPageNumber = false;
                rules.files = {60085, 60078, 60081};
                rules.backgrounds = {};
                rules.cells = 60085;
                rules.unheardText = 0x1406e1868;
                rules.rowCount = 9;
                rules.stepX = 884;
                rules.stepY = 74;
                rules.itemWidth = 884;
                rules.itemHeight = 72;
                rules.listWidth = 1768;
                rules.listY = 220;
                rules.turnY = 385;
                rules.pageMarks = rules.languageKey = true;
                rules.textColour = 0xffffffff;  // Data: 0x1406dd170 for Kanon.exe's 0x140483980, though the titles are painted
                rules.unheardColour = 0x50000000;
            }
            break;
    }
    return rules;
}

Music::Music(Engine& engine)
    : ExtraBase(checked(engine)), engine_(engine), musicRules_(musicRulesFor(engine.game)), look_(engine), basePictures_(engine),
      pictures_(engine), itemPictures_(engine), list_(engine), title_(engine), credits_{Text(engine), Text(engine)} {}

Music::~Music() = default;

float Music::gainOf(int tenths) { return std::pow(10.0f, static_cast<float>(tenths) / 10.0f / 20.0f); }

// 0x140082050, CARTAGRA.exe 0x1400d9980, LUNARiA.exe 0x140081be0, AIR.exe 0x1400828b0.
void Music::init() {
    const LucaExe exe = engine_.exe ? identifyExe(*engine_.exe) : LucaExe{};
    // Without the exe's table the page stays empty; MAIN says so if somebody opens it.
    if (!exe.knownBuild) return;
    pieces_ = listedMusicTracks(engine_);
    if (musicRules_.unheardText != 0) unheardTitle_[0] = utf8ToUtf16(engine_.exe->string(musicRules_.unheardText));
    count_ = static_cast<int>(pieces_.size());
    gaps_ = static_cast<int>(std::count_if(pieces_.begin(), pieces_.end(), [](const MusicTrack& one) { return one.number == 0; }));
    tenths_.clear();
    for (const MusicTrack& piece : pieces_) tenths_.push_back(static_cast<int>(piece.volume * 10.0f));
}

// 0x1400821f0, CARTAGRA.exe 0x1400d9c20, LUNARiA.exe 0x140081ed0, AIR.exe 0x140082b50.
void Music::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    for (const int picture : musicRules_.files) files.add(FileKind::Images, picture);
}

// 0x140082280, CARTAGRA.exe 0x1400d9c70, LUNARiA.exe 0x140081f20, AIR.exe 0x140082be0.
void Music::onStart() {
    takesInput = true;
    tasks().findActive();
    const SoundChannel& music = engine_.sound->music();
    if (musicRules_.opensWithNone) {
        playing_ = -1;
        return;
    }
    playing_ = music.busy() ? music.id() : 0;
    if (!musicRules_.showsCredits) return;
    const bool kousai = musicRules_.rows == MusicRules::Rows::Whole;
    if (!kousai && engine_.script().variable(kRollsHeard) != 0) {
        for (const int piece : kRollPieces) engine_.systemData().hearMusic(piece - kFirstMusic);
    }
    shownPiece_ = 0;
    for (size_t i = 0; i < pieces_.size(); ++i) {
        // (The exe goes on beyond the table's end for a number that isn't in it.)
        if (pieces_[i].number == music.id()) {
            shownPiece_ = static_cast<int>(i) + 1;
            break;
        }
    }
    const auto line = [kousai](Text& text, int size, int spacing) {
        text.create(1920, 2, 200, 0);
        text.baseSize = size;
        text.lineSpacing = spacing;
        text.baseColour = kousai ? 0xff000000 : 0xffffffff;
    };
    line(title_, 48, 0);
    title_.spaceWidth = 13;
    for (Text& text : credits_) line(text, 44, 7);
}

bool Music::heard(int number) const {
    if (number == -1) number = engine_.scriptSounds().music.id;
    return engine_.systemData().musicHeard(number - kFirstMusic);
}

// 0x140084130.
int Music::total(int) { return count_ - gaps_; }

// 0x140084140, CARTAGRA.exe 0x1400db800, LUNARiA.exe 0x140084310, AIR.exe 0x140084730. (With App's debug switch 0x140583b04
// everything counts as heard.)
int Music::unseen(int) {
    return static_cast<int>(std::count_if(pieces_.begin(), pieces_.end(), [this](const MusicTrack& one) { return one.number != 0 && !heard(one.number); }));
}

// 0x140026950 for a list without option pages: it is being turned, dragged or pressed.
bool Music::listBusy() const {
    if (!list_.running && !list_.inCallback) return false;
    return list_.target != kUnset || list_.dragging != 0 || list_.edgeY != 0 || list_.edgeX != 0 || list_.marks.pressed > -1;
}

// CARTAGRA.exe 0x1400d9cb0, LUNARiA.exe 0x1400820d0, AIR.exe 0x140082c10.
void Music::beforeFibers() {
    if (!musicRules_.languageKey) return;
    if (hasFocus() && !scenePlaying() && slide_.state == SlideScreen::Resting && !listBusy()) engine_.languageIndicator().nextLanguage();
}

// 0x1400822c0, CARTAGRA.exe 0x1400d9cf0, LUNARiA.exe 0x140082110, AIR.exe 0x140082c50.
void Music::onLanguageChange() {
    engine_.titleMenu().retakePicture(false);
    if (!musicRules_.languageKey || !listBusy()) return;
    Pointer& first = engine_.input->pointers[0];
    if (first.down || first.tap) first.usedDrag = true;
}

void Music::afterFibers() {
    if (!ownLoudness_) return;
    loudness_.look(engine_.motion, engine_.motionRules);
    engine_.sound->music().ownVolume = loudness_.value();
}

// 0x140084120. (The channel's own fader would go on after the page has closed.)
void Music::resetFields() {
    shown_ = false;
    if (!ownLoudness_) return;
    ownLoudness_ = false;
    engine_.sound->music().ownVolume = engine_.options->musicVolume;
}

// The first part of 0x1400822d0, CARTAGRA.exe 0x1400d9d40, LUNARiA.exe 0x140082160, AIR.exe 0x140082ca0. A sheet is opened for
// every piece of it, as in the exe.
void Music::openPictures() {
    const auto open = [](ImageList& list, int id) {
        Image* const picture = id != 0 ? list.open(id) : nullptr;
        return picture ? list.track(*picture) : PicturePointer<Image>();
    };
    const auto cut = [&](ImageList& list, int id, float v, float w, float h) {
        PicturePointer<Image> piece = open(list, id);
        if (piece) piece->setSource(0.0f, v, w, h);
        return piece;
    };
    size_t which = 0;
    if (musicRules_.backgrounds[2] != 0 && engine_.script().variable(kThirdBackground) != 0) which = 2;
    else if (musicRules_.backgrounds[1] != 0 && engine_.script().variable(kSecondBackground) != 0) which = 1;
    if (const PicturePointer<Image> background = open(pictures_, musicRules_.backgrounds[which])) background->show(0);
    look_.open(pictures_, musicRules_.page);
    // (LUNARiA.exe 0x140082160 shows the title, +0x6110, once more here: open() has done it.)
    openSeenPictures(basePictures_, pictures_);

    const int cells = musicRules_.cells;
    switch (musicRules_.rows) {
        case MusicRules::Rows::Painted:
            row_ = cut(pictures_, cells, 2052.0f, 580.0f, 76.0f);
            playingRow_ = cut(pictures_, cells, 2128.0f, 580.0f, 76.0f);
            light_ = cut(pictures_, cells, 2204.0f, 580.0f, 76.0f);
            sign_ = cut(itemPictures_, cells, 2280.0f, 35.0f, 35.0f);
            titles_ = open(pictures_, cells);
            break;
        case MusicRules::Rows::Frames: {
            const PicturePointer<Image> rows = open(pictures_, cells), frames = open(pictures_, musicRules_.frames);
            const auto part = [&](const PicturePointer<Image>& sheet, float v, float w, float h) {
                if (!sheet) return PicturePointer<Image>();
                Image& piece = pictures_.add(*sheet);
                piece.setSource(0.0f, v, w, h);
                return pictures_.track(piece);
            };
            unheardRow_ = part(rows, 0.0f, 732.0f, 82.0f);
            row_ = part(rows, 82.0f, 732.0f, 82.0f);
            frame_ = part(frames, 0.0f, 764.0f, 116.0f);
            light_ = part(frames, 116.0f, 764.0f, 116.0f);
            for (const PicturePointer<Image>& piece : {frame_, light_}) {
                if (piece) piece->setPlace2(-16, -17);
            }
            playingRow_ = part(rows, 410.0f, 732.0f, 82.0f);
            break;
        }
        case MusicRules::Rows::Bars:
            cells_ = open(pictures_, cells);
            mark_ = open(itemPictures_, musicRules_.mark);
            plate_ = open(pictures_, musicRules_.plate);
            break;
        case MusicRules::Rows::Sheet: openSheet(); break;
        case MusicRules::Rows::Lines: openTitleBox(); break;
        case MusicRules::Rows::Whole: openBars(); break;
        case MusicRules::Rows::Panel: {
            plate_ = cut(pictures_, cells, 0.0f, 1768.0f, 770.0f);
            row_ = cut(pictures_, cells, 770.0f, 884.0f, 72.0f);
            light_ = cut(pictures_, cells, 842.0f, 884.0f, 72.0f);
            sign_ = cut(itemPictures_, cells, 914.0f, 884.0f, 72.0f);
            for (int language = 0; language < languageCount(engine_.game); ++language) {
                auto& titles = painted_[static_cast<size_t>(language)];
                titles = {open(pictures_, 60078 + language), open(pictures_, 60081 + language)};
                auto& lines = paintedNow_[static_cast<size_t>(language)];
                lines = {open(pictures_, 60072 + language), open(pictures_, 60075 + language)};
            }
            break;
        }
    }
    look_.hints[ExtraLook::kRight].add(kBackHint, kBackKeys, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
    addNewerHint();
    if (musicRules_.rows == MusicRules::Rows::Bars) look_.hints[ExtraLook::kRight].setColours(musicRules_.hintColour, musicRules_.hintColour);
}

// One piece of the list, or a free place for a record without a number.
void Music::addPiece(int index) {
    const MusicTrack& piece = pieces_[static_cast<size_t>(index)];
    // LUNARiA.exe 0x14006a630: a new page when the last one is full.
    ItemSelect::Page* page = list_.pageAt(list_.pageCount() - 1);
    if (!page || (page->layout.arrangement != ItemSelect::kFree && page->count == page->layout.columns * page->layout.rows)) page = &list_.addPage();
    if (piece.number == 0) {
        page->addPlain();  // a free place: 0x140236fe0
        return;
    }
    ItemSelect::Item& item = page->add(kUnset, kUnset, nullptr);  // 0x1400691a0, 0x1400622b0

    const auto fill = [this](ItemSelect::Caption& caption, uint32_t colour) {
        caption.size = musicRules_.textSizes;
        for (int& size : caption.size) size = size == 0 ? musicRules_.textSize : size;
        caption.spacing.fill(0);
        caption.lineSpacing.fill(0);
        caption.spaceWidth.fill(musicRules_.spaceWidth);
        caption.colour = colour;
        caption.style = 0;
        caption.backColour = 0xff000000;
        caption.alignX = musicRules_.alignX;
        caption.alignY = 0;
        caption.left = musicRules_.left;
        caption.right = musicRules_.right;
        caption.top = musicRules_.top;
        caption.bottom = 0;
    };
    item.caption.text = shownTitles(piece, static_cast<int>(TitleUse::Marked));
    fill(item.caption, musicRules_.textColour);
    item.caption2.text = unheardTitle_;
    fill(item.caption2, musicRules_.unheardColour);
    if (musicRules_.unheardSize != 0) item.caption2.size.fill(musicRules_.unheardSize);
    // planetarian_SnowGlobe.exe 0x140087170: the last ones in the left column and all behind it are narrower than their places.
    if (musicRules_.rows == MusicRules::Rows::Lines && index >= 6) item.width = index >= 9 ? 522.0f : 519.0f;
    item.choice.value = index;
    item.choice.value2 = piece.number;
    // 0x140085860.
    item.onFrame = [this](ItemSelect::Item& one) { one.usable = heard(one.choice.value2); };
    item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) {
        switch (musicRules_.rows) {
            case MusicRules::Rows::Painted: return drawItem(one, cursor);
            case MusicRules::Rows::Frames: return drawFramed(one, cursor);
            case MusicRules::Rows::Bars: return drawBar(one, cursor);
            case MusicRules::Rows::Sheet: return drawOfSheet(one, cursor);
            case MusicRules::Rows::Lines: return drawOnLine(one, cursor);
            case MusicRules::Rows::Whole: return drawWhole(one, cursor);
            case MusicRules::Rows::Panel: return drawOnPanel(one, cursor);
        }
    };
}

void Music::addItems() {
    const MusicRules& rules = musicRules_;
    // (The exe never empties the list here: its slot 4 has, when the page was closed.)
    list_.clearPages();
    list_.next.arrangement = rules.inRows ? ItemSelect::kRows : ItemSelect::kColumns;
    list_.next.skipsGaps = 0;
    list_.next.columns = rules.columns;
    list_.next.rows = rules.rowCount;
    list_.next.itemWidth = rules.itemWidth;
    list_.next.itemHeight = rules.itemHeight;
    list_.next.stepX = rules.stepX;
    list_.next.stepY = rules.stepY;
    const int x = rules.listX >= 0 ? rules.listX : (width - rules.listWidth) / 2;
    list_.next.x = x;
    list_.next.y = rules.listY;
    for (int i = 0; i < count_; ++i) addPiece(i);
    if (rules.pageMarks) look_.setMarks(list_);
    look_.addTurnButtons(list_, x, rules.turnY, rules.page);
    list_.wraps = true;
    list_.waitAfter = list_.waitAfterTouch = 0;
    // 0x1400857b0.
    list_.playSound = [this](ItemSelect::Item&, int sound) {
        if (sound != kDecideSound) playSystem(sound);
    };
    list_.hoverOnly = 1;
}

// The music gets louder while the page is open, and what plays goes over to the loudness its piece has here.
void Music::openSound() {
    const int option = engine_.options->musicVolume;
    loudness_.reset();
    loudness_.put(std::clamp(option, 0, kFullLoudness));
    loudness_.glide(static_cast<int>(gainOf(kPageTenths) * static_cast<float>(option)), kLouderFrames);
    ownLoudness_ = true;
    const SoundChannel& music = engine_.sound->music();
    const int sounds = music.busy() ? music.id() : 0;
    for (size_t i = 0; i < pieces_.size(); ++i) {
        if (pieces_[i].number == sounds) engine_.scriptSounds().music.volume.fadeTo(gainOf(tenths_[i]), kLouderFrames);
    }
}

// CARTAGRA.exe has a second channel for some of these sounds (0x1400f4ec0 and in 0x1400d9d40).
void Music::playSystem(int sound) {
    if (musicRules_.secondChannel) engine_.sound->playSystem(sound);
    else engine_.sound->system().play({.id = sound, .mode = -1});
}

// In LUNARiA.exe 0x140082160: which record of the table the one that plays is.
void Music::findShown() {
    shownPiece_ = 0;
    for (size_t i = 0; i < pieces_.size() && playing_ != 0; ++i) {
        if (pieces_[i].number != playing_) continue;
        shownPiece_ = static_cast<int>(i) + 1;
        return;
    }
}

// 0x140083949 to 0x140083af7. (In LUNARiA.exe the end of the music is written out, to the same effect.)
void Music::choose() {
    while (list_.running || list_.inCallback) Fiber::yield();
    const ItemSelect::Choice& choice = list_.choice();
    ScriptSounds& sounds = engine_.scriptSounds();
    if (playing_ == choice.value2) {
        sounds.stopMusic(0, false);
        playing_ = 0;
    } else {
        playing_ = choice.value2;
        const SoundChannel& music = engine_.sound->music();
        if (music.busy() && music.id() != playing_) sounds.stopMusic(8, true);
        const size_t index = static_cast<size_t>(choice.value);
        sounds.playMusic(playing_, 2, gainOf(index < tenths_.size() ? tenths_[index] : 0));
    }
    list_.start();
    if (musicRules_.showsCredits) findShown();
}

bool Music::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kBack) || input.pointers.flicksDown() || look_.hints[ExtraLook::kRight].pressed(kBackHint) || input.mouse.right.clicked();
}

// 0x1400822d0, CARTAGRA.exe 0x1400d9d40, LUNARiA.exe 0x140082160, AIR.exe 0x140082ca0.
void Music::main() {
    if (!stage) fail("Luca System: a page without a stage");
    if (pieces_.empty()) fail("Luca System: the titles of the music can't be read from this build of the exe");
    openPictures();
    addItems();
    engine_.clock->countNextAsOne();
    shown_ = true;
    openSound();
    slide_.slideIn(60);
    list_.start();
    // (The exe asks slot 84 and twice slot 83, and divides.)
    if (musicRules_.trophy != 0 && total(-1) != 0 && (total(-1) - unseen(-1)) * 100 / total(-1) == 100) engine_.trophy().startWithMode(musicRules_.trophy);

    const bool fromTitle = parent() == &engine_.titleMenu();
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (engine_.input->device == Device::Mouse && slide_.state >= SlideScreen::Resting && fromTitle) engine_.titleMenu().retakePicture(true);
            if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;  // pulled off the screen
            continue;
        }
        // (Nor while the film [0x140583aa0] hides the page; nothing in the exe writes that pointer.)
        if (!hasFocus() || scenePlaying() || listBusy()) continue;
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing) {
            choose();
            continue;
        }
        // (Key 0x1000 and hint 1 open VolumeSetting, with the developers' switch.)
        if (closeAsked()) {
            slide_.slideOut();
            break;
        }
    }
    playSystem(kCloseSound);
    list_.stop();
    if (engine_.sound->music().busy()) {
        loudness_.glide(engine_.options->musicVolume, kBackFrames);
    } else {
        ownLoudness_ = false;
        engine_.sound->music().ownVolume = engine_.options->musicVolume;
    }
    while (slide_.step(true)) Fiber::yield();
}

// 0x140083de0, AIR.exe 0x1400844c0.
void Music::drawItem(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const bool open = !item.hidden && item.usable;
    drawAt(row_, left, top);
    const bool plays = open && item.choice.value2 == playing_;
    if (plays) drawAt(playingRow_, left, top);
    if (under(item, cursor)) drawAt(light_, left, top, list_.glow(cursor));
    if (plays) drawAt(sign_, left, top + 21);
    if (musicRules_.titlesPainted && titles_) {
        titles_->setSource(0.0f, open ? static_cast<float>(item.choice.value * 76) : 1976.0f, 580.0f, 76.0f);
        drawAt(titles_, left, top);
    }
    list_.drawItemText(item);
}

// CARTAGRA.exe 0x1400db570.
void Music::drawFramed(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    if (!item.hidden && item.usable) {
        drawAt(row_, left, top);
        if (under(item, cursor)) {
            drawAt(frame_, left, top);
            drawAt(light_, left, top, list_.glow(cursor));
        }
        if (item.choice.value2 == playing_) drawAt(playingRow_, left, top);
    } else {
        drawAt(unheardRow_, left, top);
        if (under(item, cursor)) {
            drawAt(frame_, left, top, alphaOf(engine_, item));
            const int glow = list_.glow(cursor);
            drawAt(light_, left, top, glow * alphaOf(engine_, item) / 0xff);
        }
    }
    list_.drawItemText(item);
}

// LUNARiA.exe 0x140084090.
void Music::drawBar(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    int length = musicRules_.itemWidth;
    // (The exe looks for the number in the table with the empty first record.)
    if (musicRules_.longTitles && item.choice.value + 1 >= kLongTitlesFrom && engine_.language == Language::English) length = 1068;
    item.width = static_cast<float>(length);
    item.height = 74.0f;
    const bool plays = item.choice.value2 == playing_;
    const Image* const sheet = cells_.get();
    if (sheet && sheet->texture) {
        const auto bar = [&](const std::array<Parts::Cell, 3>& cells, int alpha) { engine_.parts->bar(*sheet->texture, cells, left, top, length, alpha); };
        const std::array<int, 3>& rows = musicRules_.barRows;
        bar(barAt(rows[0], musicRules_.itemWidth), 255);
        // (Row +0xb670 of one not heard yet is the same bar as +0xb590; the light of the one that plays the same as the other's.)
        if (!item.hidden && item.usable && plays) bar(barAt(rows[1], musicRules_.itemWidth), 255);
        if (under(item, cursor)) bar(barAt(rows[2], musicRules_.itemWidth), list_.glow(cursor));
    }
    if (plays) drawAt(mark_, left + 4, top);
    for (ItemSelect::Caption* caption : {&item.caption, &item.caption2}) {
        caption->shiftX = musicRules_.shiftX;
        caption->shiftY = musicRules_.shiftY;
    }
    list_.drawItemText(item);
}

// Rows::Panel.
void Music::drawOnPanel(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int left = static_cast<int>(item.x), top = static_cast<int>(item.y);
    const bool open = !item.hidden && item.usable;
    const bool plays = open && item.choice.value2 == playing_;
    if (plays) drawAt(row_, left, top);
    if (under(item, cursor)) drawAt(light_, left, top, list_.glow(cursor));
    const int number = open ? item.choice.value : -1;
    const bool later = number >= kPanelFirst;
    if (Image* const titles = painted_[static_cast<size_t>(engine_.language)][later ? 1 : 0].get()) {
        titles->setSource(0.0f, static_cast<float>((later ? number - kPanelFirst : number + 1) * 72), 884.0f, 72.0f);
        titles->setPlace(left, top);
        titles->drawRect();
    }
    if (plays) drawAt(sign_, left, top);
}

void Music::drawPanel() {
    drawAt(plate_, kPanelX, kPanelY);
    const auto found = std::find_if(pieces_.begin(), pieces_.end(), [this](const MusicTrack& one) { return one.number != 0 && one.number == playing_; });
    if (found == pieces_.end()) return;
    const int number = static_cast<int>(found - pieces_.begin());
    const bool later = number >= kPanelFirst;
    if (Image* const line = paintedNow_[static_cast<size_t>(engine_.language)][later ? 1 : 0].get()) {
        line->setSource(0.0f, static_cast<float>((later ? number - kPanelFirst : number + 1) * 90), 1768.0f, 90.0f);
        line->setPlace(kPanelX, kPanelY);
        line->drawRect();
    }
}

// In LUNARiA.exe 0x140083d30: the piece that plays, who wrote it and who sings it.
void Music::drawShown() {
    title_.clear();
    for (Text& text : credits_) text.clear();
    if (shownPiece_ <= 0 || shownPiece_ > count_) return;
    const MusicTrack& piece = pieces_[static_cast<size_t>(shownPiece_ - 1)];
    const bool sung = !inLanguage(piece.credits[1]).empty();
    const auto drawLine = [this](Text& text, const std::u16string& line, int y) {
        text.setRawText(line, -1);
        text.x = (width - text.widest) / 2;
        text.y = y;
        text.draw(255);
    };
    std::u16string title = inLanguage(piece.title);
    if (musicRules_.rows == MusicRules::Rows::Whole) title = withoutTags(std::move(title));
    drawLine(title_, title, sung ? 791 : 817);
    for (Text& text : credits_) text.spaceWidth = engine_.language == Language::Japanese ? 8 : 0;
    drawLine(credits_[0], inLanguage(piece.credits[0]), sung ? 857 : 883);
    drawLine(credits_[1], inLanguage(piece.credits[1]), sung ? 914 : 933);
}

// 0x140083d50, CARTAGRA.exe 0x1400db500, LUNARiA.exe 0x140083d30, AIR.exe 0x140084430.
void Music::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_) return;
    if (musicRules_.rows == MusicRules::Rows::Whole && plate_) plate_->drawRect();  // KOUSAI_TOSHI.exe 0x1400b97e0
    pictures_.draw();
    // HarmoniaFHD.exe 0x140080e20 opens its background behind the written name, into the same list: it covers the name.
    if (musicRules_.rows == MusicRules::Rows::Sheet) drawWritten();
    if (musicRules_.rows == MusicRules::Rows::Panel) drawPanel();
    list_.draw(255);
    if (musicRules_.showsCredits) {
        if (musicRules_.rows != MusicRules::Rows::Whole) drawAt(plate_, musicRules_.plateX, 766);
        drawShown();
    }
    if (musicRules_.rows == MusicRules::Rows::Lines) drawTitleBox();
    if (musicRules_.seenShown) drawSeen(-30, 0, -2);  // of everything; the exe says -2
    if (musicRules_.drawsPageNumber) drawPageNumber(0, list_.page, list_.pageCount());
    look_.hints[ExtraLook::kLeft].draw(255);
    look_.hints[ExtraLook::kRight].draw(255);
}

}  // namespace nyan::luca

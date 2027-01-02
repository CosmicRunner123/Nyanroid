#include "nyan/luca/tasks/cg_gallery.hpp"

#include <algorithm>
#include <cctype>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/tasks/trophy.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/tasks/bgm_select.hpp"

namespace nyan::luca {
namespace {

// Pictures that every game numbers the same.
constexpr int kBackground = 60007, kFrame = 60008, kParts = 60009, kCells = 60003, kStrip = 60004, kTitles = 60001, kNumbers = 60002;

constexpr int kWhite = 65000, kBlack = 65001;  // pictures of one colour, made by the engine
constexpr int kFadeFrames = 60;

constexpr int kMusicHint = 0, kBackHint = 1;
constexpr uint64_t kMusicKeys = 0x100000001000, kBackKeys = 0x4000800004000;
constexpr uint64_t kMusicKey = 0x1000, kBackKey = 0x4000;  // their pictures; the first is also the one with a sound
constexpr int kCloseSound = 2;
// In the viewer.
constexpr uint64_t kOnKeys = 0x200002000, kNextKeys = 0x8002000000800, kPreviousKeys = 0x2001000000400;

template <class T>
PicturePointer<T> tracked(ImageList& list, T* picture) {
    return picture ? list.track(*picture) : PicturePointer<T>();
}

// What the exe's formatters (Kanon.exe 0x140068580, 0x1400775a0, 0x140076d30) make of "%d", "%02d", "%03d", in order.
std::string filledIn(const std::string& format, std::initializer_list<int> numbers) {
    std::string out;
    auto next = numbers.begin();
    for (size_t i = 0; i < format.size(); ++i) {
        size_t end = i + 1;
        while (end < format.size() && std::isdigit(static_cast<unsigned char>(format[end]))) ++end;
        if (format[i] != '%' || end >= format.size() || format[end] != 'd' || next == numbers.end()) {
            out += format[i];
            continue;
        }
        const std::string width = format.substr(i + 1, end - i - 1);
        std::string digits = std::to_string(*next++);
        const size_t wanted = width.empty() ? 0 : static_cast<size_t>(std::stoi(width));
        if (digits.size() < wanted) digits.insert(0, wanted - digits.size(), width[0] == '0' ? '0' : ' ');
        out += digits;
        i = end;
    }
    return out;
}

}  // namespace

CGGalleryRules cgGalleryRulesFor(const Services& services) {
    if (!services.exe || !identifyExe(*services.exe).knownBuild) return {};
    CGGalleryRules r;
    using NumberIn = CGGalleryRules::Flat::NumberIn;
    const auto names = [&r](uint64_t black, uint64_t white, uint64_t sideways, uint64_t upDown, uint64_t thumb, uint64_t ofSet) {
        r.patternBlackName = black, r.patternWhiteName = white, r.markSidewaysName = sideways, r.markUpDownName = upDown;
        r.thumbName = thumb, r.thumbOfSetName = ofSet;
    };
    switch (services.game) {
        case LucaGame::Harmonia:  // 0x14006baf0, 0x14006a960
            names(ExeImage::kHere | 0x14046f920, ExeImage::kHere | 0x14046f938, ExeImage::kHere | 0x14046f950, ExeImage::kHere | 0x14046f978,
                  ExeImage::kHere | 0x14046f8e8, ExeImage::kHere | 0x14046f8c8);
            r.specialPictureName = ExeImage::kHere | 0x14046f99c;
            r.mainKnown = r.listsThumbs = r.languageWaitsForPages = true;
            r.viewerScreens = 1;
            r.trophy = 11;
            r.flat = {true, 0, 3, 2, 554, 312, 594, 358, 89, 225, 0x59, 0x230, {{{500, 112, 100, 62}, {0, 112, 50, 62}}}, NumberIn::Frame};
            r.hintColours = {0xff65728a, 0xff64738c};
            r.wideCloseHint = true;
            r.musicSound = 4;
            break;
        case LucaGame::Kanon:
            names(0x140486728, 0x140486740, 0x140486758, 0x140486780, 0x1404866f0, 0x1404866d0);
            r.specialPictureName = 0x1404867a4;
            r.mainKnown = true;
            r.files = {kTitles, kFrame, kBackground, kCells, kStrip, kNumbers};
            break;
        case LucaGame::SnowGlobe:  // 0x140070e20, 0x1400701a0
            names(ExeImage::kHere | 0x1404908d8, ExeImage::kHere | 0x1404908f0, ExeImage::kHere | 0x140490908, ExeImage::kHere | 0x140490930,
                  ExeImage::kHere | 0x140490880, ExeImage::kHere | 0x140490860);
            r.specialPictureName = ExeImage::kHere | 0x140490954;
            r.mainKnown = r.listsThumbs = r.languageWaitsForPages = true;
            r.viewerScreens = 1;
            r.trophy = 10;
            r.flat = {true, 1, 4, 3, 280, 158, 292, 170, 62, 116, 0, 0x276, {{{0, 26, 65, 42}, {65, 26, 54, 42}}}, NumberIn::Pattern};
            r.snow = true;
            break;
        case LucaGame::Air:
            names(0x14047e880, 0x14047e898, 0x14047e8b0, 0x14047e8d8, 0x14047e848, 0x14047e828);
            r.files = {60001, 60002, 60003, 60004, 60005, 60006, 60007, 60008};  // 0x14006d530
            r.languageWaitsForPages = r.threeTabs = true;
            r.specialPictureName = 0x14047e8fc;
            // 0x14006dbc0, 0x14007d990, 0x14007d200.
            r.mainKnown = true;
            r.trophy = 13;
            r.trophyTabs = 4;
            r.back = 60003;
            r.backsBelow = {60004, 60005, 60006, 60007};
            r.tabs = {60008, 300, 305, 240, 0, 305, true};
            r.tabsXOfThree = {179, 489, 799};
            r.tabsX = {28, 338, 648, 958};
            r.titleOfTab = true;
            break;
        case LucaGame::Lunaria:
            names(0x140483740, 0x140483758, 0x140483770, 0x140483798, 0x140483688, 0x140483668);
            r.listsThumbs = r.languageWaitsForPages = true;
            r.viewerScreens = 1;
            // 0x14006d0e0.
            r.specialPictureName = 0x1404837bc;
            r.mainKnown = true;
            r.flat = {true, 1, 3, 2, 554, 312, 594, 358, 89, 225, 81, 560, {{{0, 39, 98, 62}, {98, 39, 82, 62}}}, NumberIn::Pattern};
            r.hintColours = {0xffd7462d, 0xffd7462d};
            r.films = {{0x1404836a0, 1.059f, kBlack, kBlack, 30}, {0x1404836dc, 1.059f, kBlack, kWhite, 30}};
            break;
        case LucaGame::KousaiToshi:  // 0x1400a18e0, 0x1400a0b80
            names(ExeImage::kHere | 0x1404f0f68, ExeImage::kHere | 0x1404f0f80, ExeImage::kHere | 0x1404f0f98, ExeImage::kHere | 0x1404f0fc0,
                  ExeImage::kHere | 0x1404f0eb8, ExeImage::kHere | 0x1404f0e98);
            r.specialPictureName = ExeImage::kHere | 0x1404f0fe4;
            r.mainKnown = r.viewerKeepsLanguage = r.listsThumbs = r.languageWaitsForPages = true;
            r.viewerScreens = 1;
            r.trophy = 0;
            r.flat = {true, 0, 3, 2, 430, 242, 0x227, 0x156, 0xc2, 0xf1, 0, 0, {{{0, 39, 98, 62}, {98, 39, 82, 62}}}, NumberIn::Pattern};
            r.hintTexts = {0xff000000, 0x3c000000};
            r.films = {{ExeImage::kHere | 0x1404f0ed0, 1.0f, kBlack, kBlack, 30}, {ExeImage::kHere | 0x1404f0f18, 1.0f, kWhite, kBlack, 30}};
            break;
        case LucaGame::Cartagra:
            names(0x1404f5668, 0x1404f5680, 0x1404f5698, 0x1404f56c0, 0x1404f5630, 0x1404f5610);
            r.files = {60020};
            r.listsThumbs = r.languageWaitsForPages = true;
            r.viewerScreens = 1;
            // 0x1400c0e00.
            r.specialPictureName = 0x1404f56e4;
            r.mainKnown = r.viewerKeepsLanguage = r.givesLastPictures = true;
            r.trophy = 0;
            r.flat = {true, 0, 5, 3, 301, 169, 351, 241, 107, 240, 101, 565, {{{34, 679, 84, 62}, {118, 679, 34, 62}}}, NumberIn::List};
            break;
        case LucaGame::Loopers:  // guess: LUNARiA.exe's page. Data: its pictures, which have the same cells. Not checked in LOOPERS.exe
            r.namesByTable = true;
            r.markPictures = {60037, 60040};
            r.listsThumbs = r.languageWaitsForPages = true;
            r.viewerScreens = 1;
            r.mainKnown = true;
            r.flat = {true, 1, 3, 2, 512, 288, 552, 334, 152, 235, 81, 560, {{{330, 1362, 98, 62}, {428, 1362, 82, 62}}}, NumberIn::List};
            r.hintColours = {0xff9600e6, 0xff9600e6};
            break;
        case LucaGame::SummerPocketsRB:  // guess: Kanon.exe's page. Data: names and pictures. Not checked in SummerPocketsRB.exe
            names(0x1406e13a0, 0x1406e13b8, 0x1406e13d0, 0x1406e13f8, 0x1406e1328, 0x1406e1308);
            r.specialPictureName = 0x1406e141c;
            r.mainKnown = r.languageWaitsForPages = true;
            r.back = 60051;
            r.backsBelow = {60051};
            r.files = {60012, 60046, 60051};
            r.tabs = {60046, 346, 342, 140, 0, 342, true, 5, 400};
            r.tabsX = {95, 441, 787, 1133, 1479};
            r.grid = {4, 3, 384, 216, 432, 264, 120, 220, 580};
            r.underThumb = {0, 60012};
            r.closedThumb = 60002;
            r.heading = 60013;
            r.headingX = 108, r.headingY = 134;
            r.numbersInPattern = true;
            break;
        case LucaGame::LittleBusters:  // not used: it has its own page, early_gallery.hpp
        case LucaGame::Unknown: break;
    }
    return r;
}

// Kanon.exe 0x14006cc70.
CGGallery::CGGallery(Engine& engine)
    : ExtraBase(engine),
      lastView_(engine),
      engine_(engine),
      galleryRules_(cgGalleryRulesFor(engine)),
      look_(engine),
      render_(engine),
      basePictures_(engine),
      tabs_(engine),
      pictures_(engine),
      thumbPictures_(engine),
      tabPictures_(engine),
      list_(engine),
      scroll_(engine) {
    listWhere_ = {};
}

CGGallery::~CGGallery() = default;

// ---- the table ------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14001f130; 0x14006c750 with the page counted from the first one shown.
int CGGallery::picturesOf(const CgGallery& table, int page, int slot) {
    if (page < 0 || page >= static_cast<int>(table.pages.size())) return 0;
    const std::vector<int16_t>& slots = table.pages[static_cast<size_t>(page)].slots;
    if (slot < 0 || slot >= static_cast<int>(slots.size())) return 0;
    const int value = slots[static_cast<size_t>(slot)];
    if (value >= 0) return 1;
    const size_t set = static_cast<size_t>(~value);
    return set < table.sets.size() ? static_cast<int>(table.sets[set].size()) : 0;
}

// CARTAGRA.exe has the counts of one place by themselves: 0x140023060, and 0x1400231a0 for those not seen.
int CGGallery::picturesOfPage(const CgGallery& table, int page) {
    if (page < 0 || page >= static_cast<int>(table.pages.size())) return 0;
    int count = 0;
    const int slots = static_cast<int>(table.pages[static_cast<size_t>(page)].slots.size());
    for (int slot = 0; slot < slots; ++slot) count += picturesOf(table, page, slot);
    return count;
}

bool CGGallery::seen(int picture) const {
    return engine_.systemData().pictureSeen(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture)));
}

int CGGallery::unseenOfPage(const CgGallery& table, int page, const std::function<bool(int picture)>& seen) {
    if (page < 0 || page >= static_cast<int>(table.pages.size())) return 0;
    int count = 0;
    const int slots = static_cast<int>(table.pages[static_cast<size_t>(page)].slots.size());
    for (int slot = 0; slot < slots; ++slot) {
        for (int i = 0; i < picturesOf(table, page, slot); ++i) {
            if (!seen(galleryPicture(table, page, slot, i, seen))) ++count;
        }
    }
    return count;
}
int CGGallery::unseenOfPage(int page) const {
    return unseenOfPage(engine_.galleryTable(), page, [this](int picture) { return seen(picture); });
}

// ---- the slots ------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14006d350, CARTAGRA.exe 0x1400c0020, LUNARiA.exe 0x14006c2a0, AIR.exe 0x14006d410.
void CGGallery::init() {
    tasks().registerTask(scroll_, "EvScroll");
    tasks().add(engine_.bgmSelect(), "task::BGMSelect");
    if (galleryRules_.snow) findSnow();
    const CgGallery& table = engine_.galleryTable();
    if (table.pages.size() > static_cast<size_t>(kMaxPages)) fail("Luca System: the gallery has too many pages");
    for (int page = 0; page < static_cast<int>(table.pages.size()); ++page) totals_[static_cast<size_t>(page)] = picturesOfPage(table, page);
}

// Kanon.exe 0x14006d5c0, CARTAGRA.exe 0x1400c0140, LUNARiA.exe 0x14006c510, AIR.exe 0x14006d530.
void CGGallery::listFiles(FileList& files) {
    ExtraBase::listFiles(files);
    if (galleryRules_.thumbName == 0 && !galleryRules_.namesByTable) return;
    if (galleryRules_.listsThumbs) {
        const CgGallery& table = engine_.galleryTable();
        const int page = tab_ + firstPage_;
        const int slots = page < static_cast<int>(table.pages.size()) ? static_cast<int>(table.pages[static_cast<size_t>(page)].slots.size()) : 0;
        for (int slot = 0; slot < slots; ++slot) {
            // One for the whole slot; without it one for each picture of it.
            const std::optional<int> whole = engine_.files->find(FileKind::Images, thumbFileName(tab_, slot, -1));
            if (whole) files.add(FileKind::Images, *whole);
            for (int i = 0; !whole && i < picturesOf(table, tab_, slot); ++i) {
                const std::optional<int> one = engine_.files->find(FileKind::Images, thumbFileName(tab_, slot, i));
                if (one) files.add(FileKind::Images, *one);
            }
        }
    }
    for (const uint64_t name : {galleryRules_.patternBlackName, galleryRules_.patternWhiteName, galleryRules_.markSidewaysName,
                                galleryRules_.markUpDownName}) {
        if (name == 0) continue;
        const std::optional<int> id = engine_.files->find(FileKind::Images, filledIn(engine_.exe->string(name), {width}));
        if (id && *id >= 0) files.add(FileKind::Images, *id);
    }
    for (const int picture : galleryRules_.files) files.add(FileKind::Images, picture);
}

// Kanon.exe 0x14006db20, CARTAGRA.exe 0x1400c09e0, LUNARiA.exe 0x14006cd30, AIR.exe 0x14006da80.
void CGGallery::onStart() {
    takesInput = true;
    tasks().findActive();
    // (The table 0x140468680 of the kinds has 1 for each of them.)
    pages_ = only_ < 0 ? static_cast<int>(engine_.galleryTable().pages.size()) : 1;
    if (galleryRules_.threeTabs) pages_ = stage && stage->variable(12079) != 0 ? 4 : 3;
    for (int page = 0; page < pages_; ++page) unseens_[static_cast<size_t>(page)] = unseenOfPage(page);
    twoScreens_ = height * galleryRules_.viewerScreens;
}

// Kanon.exe 0x14006de30 with 0x14006b9c0, LUNARiA.exe 0x14006d040, AIR.exe 0x14006db20. (The movie it also asks for,
// [0x140583aa0], is never there: nothing writes that pointer.) CARTAGRA.exe 0x1400c0d00.
void CGGallery::beforeFibers() {
    if (!(hasFocus() && !scenePlaying()) && !scroll_.hasFocus()) return;
    if (slide_.state != SlideScreen::Resting) return;
    // The language doesn't change under two fingers that zoom.
    Pointers& pointers = engine_.input->pointers;
    if (!galleryRules_.viewerKeepsLanguage) {
        if (wantsFingers_ && pointers.pressed(1)) return;
    } else if (!engine_.input->keys.isPressed(Action::Language) &&
               !(engine_.options->bothButtons == 1 && engine_.input->mouse.both.clicked())) {
        const auto down = [&pointers](int i) { return pointers[i].down && !pointers[i].used; };
        if ((!down(0) && !down(1)) || wantsFingers_) return;
    }
    if (galleryRules_.languageWaitsForPages && listBusy()) return;
    engine_.languageIndicator().nextLanguage(false);
}

// CARTAGRA.exe 0x1400ccb30, LUNARiA.exe 0x1400755a0, AIR.exe 0x140076850: the finger that has changed the language goes on
// moving nothing.
void CGGallery::onLanguageChange() {
    if (!galleryRules_.languageWaitsForPages || !listBusy()) return;
    Pointer& first = engine_.input->pointers[0];
    if (first.down || first.tap) first.usedDrag = true;
}

// ---- MAIN with tabs: Kanon.exe 0x14006dec0, AIR.exe 0x14006dbc0 ------------------------------------------------------------------------------------

void CGGallery::openPictures() {
    back_ = tracked(pictures_, pictures_.open(galleryRules_.back));
    if (back_) back_->show(0);
    backsBelow_.clear();
    for (const int picture : galleryRules_.backsBelow) {
        PicturePointer<Image>& below = backsBelow_.emplace_back(tracked(pictures_, pictures_.open(picture)));
        if (!below) continue;
        below->setPlace(0, height);
        below->show(0);
    }
    look_.open(pictures_, 0);
    openSeenPictures(basePictures_, pictures_);
    tabCells_ = tracked(tabPictures_, tabPictures_.open(galleryRules_.tabs.picture));
    tabCellsOver_ = tracked(tabPictures_, tabPictures_.open(galleryRules_.tabs.picture));

    // The tabs. 0x14007d140, AIR.exe 0x14007d990.
    const CGGalleryRules::Tabs& look = galleryRules_.tabs;
    const std::vector<int>& places = pages_ == 3 ? galleryRules_.tabsXOfThree : galleryRules_.tabsX;
    const auto cellAt = [&look](int x, int y) {
        return ItemCut{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(look.width), static_cast<int16_t>(look.height)};
    };
    tabs_.hoverOnly = 1;
    ItemSelect::Page& page = tabs_.addPage();
    for (int i = 0; i < pages_; ++i) {
        const ItemCut cell = cellAt(i * look.width, 0);
        const int row = look.perRow != 0 ? i / look.perRow : 0, column = look.perRow != 0 ? i % look.perRow : i;
        const int at = static_cast<size_t>(column) < places.size() ? places[static_cast<size_t>(column)] : column * 229 + 74;
        ItemSelect::Item& item = page.add(at, look.y + row * look.rowStep, tabCells_.get(), cell, nullptr, cell, tabCellsOver_.get(),
                                          cellAt(look.glowX + (look.glowPerTab ? i * look.width : 0), look.glowY));
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawTab(one, cursor); };
    }

    struct Cut {
        float u, v, w, h;
    };
    static constexpr std::array<Cut, 3> kPieces{{{280.0f, 134.0f, 68.0f, 40.0f}, {0.0f, 134.0f, 28.0f, 40.0f}, {0.0f, 42.0f, 24.0f, 32.0f}}};
    for (size_t i = 0; i < framePieces_.size(); ++i) {
        framePieces_[i] = look_.frame ? pictures_.track(pictures_.add(*look_.frame)) : PicturePointer<ImageRef>();
        if (framePieces_[i]) framePieces_[i]->setSource(kPieces[i].u, kPieces[i].v, kPieces[i].w, kPieces[i].h);
    }
    if (galleryRules_.numbersInPattern) {
        pattern_ = tracked(pictures_, openMark(pictures_, galleryRules_.patternBlackName, 0));
        static constexpr std::array<Cut, 3> kInPattern{{{0.0f, 39.0f, 98.0f, 62.0f}, {98.0f, 39.0f, 82.0f, 62.0f}, {28.0f, 0.0f, 30.0f, 38.0f}}};
        for (size_t i = 0; i < framePieces_.size(); ++i) {
            framePieces_[i] = pattern_ ? pictures_.track(pictures_.add(*pattern_)) : PicturePointer<ImageRef>();
            if (framePieces_[i]) framePieces_[i]->setSource(kInPattern[i].u, kInPattern[i].v, kInPattern[i].w, kInPattern[i].h);
        }
    }
    closed_.clear();
    for (int i = 0; galleryRules_.closedThumb != 0 && i < pages_; ++i) {
        closed_.push_back(tracked(pictures_, pictures_.open(galleryRules_.closedThumb + i)));
    }
    if (galleryRules_.underThumb[0] != 0) titles_ = tracked(pictures_, pictures_.open(galleryRules_.underThumb[0]));
    numbers_ = tracked(pictures_, pictures_.open(galleryRules_.underThumb[1]));
    if (pageRules_.thumb.digitSheet != 0) openThumbParts();  // guess: SummerPocketsRB.exe's
    openCommonPictures();
}

// By its name, or, where the exe's isn't known, by its number.
Image* CGGallery::openMark(ImageList& list, uint64_t name, int number) {
    if (name != 0) return list.open(filledIn(engine_.exe->string(name), {width}));
    return number != 0 ? list.open(number) : nullptr;
}

std::string CGGallery::thumbFormat(bool ofSet) const {
    if (!galleryRules_.namesByTable) return engine_.exe->string(ofSet ? galleryRules_.thumbOfSetName : galleryRules_.thumbName);
    const std::string_view table = engine_.files->rules().galleryTable;
    return std::string(table.substr(1)) + (ofSet ? "_ch%02d_%03d_%02d" : "_ch%02d_%03d");
}

void CGGallery::openCommonPictures() {
    // As many as the fullest of the pages that count has slots.
    const CgGallery& table = engine_.galleryTable();
    int most = 0;
    for (int i = 0; i < table.countedPages; ++i) most = std::max(most, static_cast<int>(table.pages[static_cast<size_t>(i)].slots.size()));
    if (most > kMaxThumbs) fail("Luca System: a page of the gallery has too many pictures");
    thumbs_.clear();
    for (int i = 0; i < most; ++i) thumbs_.push_back(thumbPictures_.track(thumbPictures_.add()));
    viewed_ = thumbPictures_.track(thumbPictures_.add());
    for (size_t i = 0; i < viewerA_.size(); ++i) {
        viewerA_[i] = thumbPictures_.track(thumbPictures_.add());
        viewerB_[i] = thumbPictures_.track(thumbPictures_.add());
    }
    markSideways_ = tracked(thumbPictures_, openMark(thumbPictures_, galleryRules_.markSidewaysName, galleryRules_.markPictures[0]));
    markUpDown_ = tracked(thumbPictures_, openMark(thumbPictures_, galleryRules_.markUpDownName, galleryRules_.markPictures[1]));
    if (!pageRules_.fades) return;
    copy_ = thumbPictures_.track(thumbPictures_.add());
    for (size_t i = 0; i < copyA_.size(); ++i) {
        copyA_[i] = thumbPictures_.track(thumbPictures_.add());
        copyB_[i] = thumbPictures_.track(thumbPictures_.add());
        sheets_[i] = tracked(thumbPictures_, thumbPictures_.open(60001 + static_cast<int>(i)));
    }
}

// The words are the ones the dialog's task keeps: 0x1410366b0, 0x141036030, 0x1410361b0; AIR.exe 0x14108d390, 0x14108cc40,
// 0x14108cdf0.
void CGGallery::addHints() {
    const GuideButtons::Texts music = fixedText(*engine_.exe, FixedText::HintMusic);
    look_.hints[ExtraLook::kLeft].add(kMusicHint, kMusicKey, music, 4, -1);
    look_.hints[ExtraLook::kRight].add(kBackHint, kBackKey, fixedText(*engine_.exe, FixedText::HintClose), 0, -1);
    if (galleryRules_.hintColours[0] != 0) {
        look_.hints[ExtraLook::kLeft].setColours(galleryRules_.hintColours[0], galleryRules_.hintColours[1]);
        look_.hints[ExtraLook::kRight].copyColours(look_.hints[ExtraLook::kLeft]);
    }
    if (const auto [text, grey] = galleryRules_.hintTexts; text != 0) {
        look_.hints[ExtraLook::kLeft].setTextColours({text, text, 0}, {grey, grey, 0});
        look_.hints[ExtraLook::kRight].copyColours(look_.hints[ExtraLook::kLeft]);
    }
    if (galleryRules_.wideCloseHint) look_.widen(look_.hints[ExtraLook::kRight], kBackHint, fixedText(*engine_.exe, FixedText::HintClose));
    if (galleryRules_.flat.on) return;
    look_.hints[ExtraLook::kLeftBelow].add(kMusicHint, kMusicKey, music, 4, -1);
    look_.hints[ExtraLook::kRightBelow].add(kBackHint, kBackKey, fixedText(*engine_.exe, FixedText::HintBack2), 0, -1);
}

void CGGallery::giveTrophy() {
    if (galleryRules_.trophy == 0) return;
    if (galleryRules_.trophyTabs != 0 && pages_ != galleryRules_.trophyTabs) return;
    const int all = total(-1);
    if (all <= 0) return;  // (the exe would divide by 0)
    if ((all - unseen(-1)) * 100 / all == galleryRules_.trophyPercent) engine_.trophy().give(galleryRules_.trophy);
}

void CGGallery::restoreTab() {
    ItemSelect::Page* const page = tabs_.pageAt(tabs_.page);
    if (!page || tab_ < 0 || tab_ >= page->count) return;
    page->cursor.item = tab_;
    tabs_.last.item = -1;
}

bool CGGallery::musicAsked(GuideButtons& first, GuideButtons& second) {
    if (engine_.input->keys.isPressed(kMusicKeys)) return true;
    return first.pressed(kMusicHint) || second.pressed(kMusicHint);
}

bool CGGallery::backAsked(GuideButtons& first, GuideButtons* second) {
    if (engine_.input->keys.isPressed(kBackKeys) || engine_.input->pointers.flicksDown()) return true;
    if (first.pressed(kBackHint) || (second && second->pressed(kBackHint))) return true;
    return engine_.input->mouse.right.clicked();
}

// 0x14006ee8f and 0x1400702bc. While the choice is open the list behind it doesn't glow, whichever level is seen.
void CGGallery::chooseMusic() {
    list_.restarts = true;
    if (engine_.input->keys.isPressed(kMusicKey) || engine_.input->pointers.flicksUp()) {
        play(galleryRules_.musicSound);
    }
    engine_.bgmSelect().open(music_);  // 0x1401bc260
    while (engine_.bgmSelect().startedWithParents()) {
        if (ItemSelect::Page* const page = list_.pageAt(list_.page)) page->cursor.since = engine_.clock->counter() - static_cast<double>(list_.glowLead);
        Fiber::yield();
    }
    if (list_.restarts) list_.begins = true;
    list_.restarts = false;
}

// 0x14007dbb0, AIR.exe 0x14007e500.
void CGGallery::drawTab(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const int alpha = (item.usable ? item.alpha : item.greyAlpha).now(engine_);
    if (item.normal) item.normal->draw(alpha * item.page->drawnAlpha / 255);
    if (item.index == cursor.item && item.pressed) item.pressed->draw(tabs_.glow(cursor));
}

// 0x14006ec10 to 0x14006ef80.
bool CGGallery::chooseTab() {
    keepMusic();
    tabs_.start();
    tabs_.hoverOnly = 1;
    if (engine_.input->device != Device::Mouse) restoreTab();
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            retakeTitleIfMouse();
            if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;
            continue;
        }
        if (tabs_.decided != ItemSelect::kNothing) {
            if (tabs_.running || tabs_.inCallback) continue;
            return true;
        }
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (musicAsked(look_.hints[ExtraLook::kLeft], look_.hints[ExtraLook::kLeftBelow]) || engine_.input->pointers.flicksUp()) {
            chooseMusic();
            continue;
        }
        if (backAsked(look_.hints[ExtraLook::kRight], nullptr)) {
            slide_.slideOut();
            break;
        }
    }
    play(kCloseSound);
    tabs_.stop();
    list_.stop();
    while (slide_.step(true)) Fiber::yield();
    return false;
}

// The thumbnail of a slot: the one of the first of its pictures that has been seen and has one, else one for the whole slot,
// else the first there is. Slots whose picture has a certain name take the last that has been seen. 0x14006f0e9 to 0x14006f831,
// LUNARiA.exe 0x14006df80, CARTAGRA.exe in 0x1400c0e00, AIR.exe in 0x14006dbc0.
std::string CGGallery::thumbName(int tab, int slot) const {
    const CgGallery& table = engine_.galleryTable();
    const auto there = [this](const std::string& name) {
        const std::optional<int> id = engine_.files->find(FileKind::Images, name);
        return id && *id >= 0;
    };
    const auto isSeen = [this](int picture) { return seen(picture); };
    const int page = tab + firstPage_;
    std::string name = filledIn(thumbFormat(false), {page + 1, slot + 1});
    if (!there(name)) name.clear();
    std::string first;
    const std::string special = galleryRules_.specialPictureName != 0 ? engine_.exe->string(galleryRules_.specialPictureName) : std::string("\x01");
    // (The exe counts the slot's pictures by the tab and not by the page; the first page is always 0.)
    for (int number = 0; number < picturesOf(table, tab, slot); ++number) {
        const std::string one = filledIn(thumbFormat(true), {page + 1, slot + 1, number + 1});
        if (!there(one)) continue;
        if (first.empty()) first = one;
        const int picture = galleryPicture(table, page, slot, number, isSeen);
        if (picture < 0 || !seen(picture)) continue;  // 0x14001f180
        name = one;
        // 0x1400c3800 with 1: the name begins so, without regard to case.
        const std::string shown = engine_.files->name(FileKind::Images, galleryPicture(table, tab, slot, -1, isSeen));
        const bool goesOn = shown.size() >= special.size() && std::equal(special.begin(), special.end(), shown.begin(), [](char a, char b) {
            return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
        });
        if (!goesOn) break;
    }
    return name.empty() ? first : name;
}

// 0x14006f0e9 to 0x14006fb00.
void CGGallery::addThumbs(int tab) {
    const CgGallery& table = engine_.galleryTable();
    const int page = tab + firstPage_;
    const int slots = page < static_cast<int>(table.pages.size()) ? static_cast<int>(table.pages[static_cast<size_t>(page)].slots.size()) : 0;
    for (int slot = 0; slot < slots; ++slot) {
        const std::optional<int> id = engine_.files->find(FileKind::Images, thumbName(tab, slot));
        if (list_.pages.empty() ||
            (list_.pages.back()->layout.arrangement != ItemSelect::kFree &&
             list_.pages.back()->count == list_.pages.back()->layout.rows * list_.pages.back()->layout.columns)) {
            list_.addPage();
        }
        ItemSelect::Page& last = *list_.pages.back();
        Image* picture = nullptr;
        if (id && *id >= 0) {
            while (!(picture = last.pictures->open(*id))) Fiber::yield();
        }
        ItemSelect::Item& item = last.add(kUnset, kUnset, picture);
        item.choice.value = tab;
        item.choice.value2 = slot;
        item.onFrame = [this](ItemSelect::Item& one) { thumbFrame(one); };
        item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawThumb(one, cursor); };
        if (galleryRules_.flat.on) continue;  // the whole of it reacts
        item.circle = {};
        item.touchX = static_cast<float>(static_cast<int>(item.x) - 3);
        item.touchY = static_cast<float>(static_cast<int>(item.y) - 3);
        item.touchW = static_cast<float>(static_cast<int>(item.width) - 4);
        item.touchH = static_cast<float>(static_cast<int>(item.height) - 4);
    }
}

// All of them go and the tab's comes; where there is only one it does both. In 0x14006dec0, AIR.exe 0x14006eb4a.
void CGGallery::showBackOf(int tab) {
    for (PicturePointer<Image>& below : backsBelow_) {
        if (below && below->visible) below->fadeOut(0);  // hidden, or let go
    }
    const size_t which = backsBelow_.size() > 1 ? static_cast<size_t>(std::max(tab, 0)) : 0;
    if (which < backsBelow_.size() && backsBelow_[which]) backsBelow_[which]->show(0);
}

// The exe only waits. Its files stay until they are let go; the port's loader gives one back when its texture is made or room
// is short, unless somebody goes on asking for it.
void CGGallery::waitForTab() {
    while (!tabReady(tab_)) {
        showTab(tab_);
        Fiber::yield();
    }
}

// 0x14006ecdf to 0x14006fd30.
void CGGallery::openTab() {
    const int chosen = tabs_.choice().item;
    if (tab_ != chosen) {
        listWhere_.page = 0;
        listWhere_.item = 0;
    }
    tab_ = chosen;
    showBackOf(tab_);
    showTab(tab_);
    while (tabs_.running || tabs_.inCallback) Fiber::yield();
    look_.showTitleBelow(0);
    if (ImageRef* const name = galleryRules_.titleOfTab ? look_.cells[1].get() : nullptr) {
        name->setPart(0.0f, static_cast<float>(height), 0.0f, static_cast<float>((tab_ + 2) * 120), 421, 120);
        name->show();
    }
    if (galleryRules_.heading != 0) {
        for (int language = 0; language < languageCount(engine_.game); ++language) {
            PicturePointer<Image>& one = headings_[static_cast<size_t>(language)];
            one = tracked(tabPictures_, tabPictures_.open(galleryRules_.heading + tab_ * 3 + language));
        }
    }
    showTab(tab_);
    waitForTab();

    list_.clearPages();
    list_.hoverOnly = 1;
    list_.next.arrangement = 1;
    list_.next.skipsGaps = 1;
    const CGGalleryRules::Grid& grid = galleryRules_.grid;
    list_.next.columns = grid.columns;
    list_.next.rows = grid.rows;
    list_.next.itemWidth = grid.itemWidth;
    list_.next.itemHeight = grid.itemHeight;
    list_.next.stepX = grid.stepX;
    list_.next.stepY = grid.stepY;
    list_.next.x = grid.x;
    list_.next.y = height + grid.y;
    addThumbs(tab_);
    look_.addTurnButtons(list_, grid.x, height + grid.turnY);  // (only SummerPocketsRB.exe's arrows stand in the space beside the list)
    list_.wraps = true;
    list_.goTo(listWhere_);
    list_.onTurned = [this](ItemSelect::Page&, ItemSelect::Page&) { list_.begins = true; };  // 0x140078680
    list_.hoverOnly = 1;
    engine_.clock->countNextAsOne();
    list_.enter();
    slide_.slideDeeper(0);
    while (slide_.state != SlideScreen::Resting || (slide_.mover && slide_.mover->y[0].busy())) Fiber::yield();
    list_.start();
}

// 0x14006fd30 to 0x1400707a0.
bool CGGallery::chooseThumb() {
    GuideButtons& right = look_.hints[ExtraLook::kRight];
    GuideButtons& rightBelow = look_.hints[ExtraLook::kRightBelow];
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (const ItemSelect::Page* const page = list_.pageAt(list_.page)) {
            const int item = page->cursor.item;
            if (item >= 0 && item < page->count) tab_ = page->items[static_cast<size_t>(item)].choice.value;
        }
        if (!hasFocus() || scenePlaying()) continue;
        if (listBusy()) continue;
        if (slide_.step(true)) {
            if (engine_.input->device == Device::Mouse)
                tabs_.takeCursorAway();
            else
                restoreTab();
            list_.begins = true;
            if (slide_.state != SlideScreen::SlidingOut && slide_.state != SlideScreen::SlidingBack) continue;
            play(kCloseSound);
            while (slide_.step(true)) Fiber::yield();
            return false;
        }
        keepMusic();
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided == ItemSelect::kNothing) {
            if (backAsked(right, &rightBelow)) return true;
            if (musicAsked(look_.hints[ExtraLook::kLeft], look_.hints[ExtraLook::kLeftBelow]) || flicksUpOnList()) chooseMusic();
            // (With a developers' switch, 0x140583b0c, a key writes a list of what hasn't been seen.)
            continue;
        }

        askForSlot(list_.choice());
        while (list_.running || list_.inCallback) Fiber::yield();
        if (view(list_.choice().value, list_.choice().value2)) {
            while (slide_.step(true)) Fiber::yield();
        }
        list_.start();
    }
}

// The list turns its pages or is held by a scroll bar, a mark or an edge. In 0x14006fd30, LUNARiA.exe
// 0x1400288a0, AIR.exe 0x140027120. (Its question about a page of options, 0x140026430, is left out: this list has none.)
bool CGGallery::listBusy() {
    if (!list_.running && !list_.inCallback) return false;
    return list_.target != kUnset || list_.dragging != 0 || list_.edgeX != 0 || list_.edgeY != 0 || list_.marks.pressed >= 0;
}

// The wheel or a flick up that began on the page itself. 0x140026880, 0x140076650.
bool CGGallery::flicksUpOnList() {
    const Pointers& pointers = engine_.input->pointers;
    if (!pointers.flicksUp()) return false;
    ItemSelect::Box area;
    if (const ItemSelect::Page* const page = list_.pageAt(list_.page)) area = {page->x, page->y, page->width, page->height};
    if (area.w == 0 || area.h == 0) area = {0, 0, engine_.width, engine_.height};
    // (The exe moves the finger by what the task's own drawing is moved, and the page not.)
    const float left = static_cast<float>(area.x) + x(), top = static_cast<float>(area.y) + y();
    const Point start = pointers[0].start;
    const float px = start.x + (drawnX ? drawnX->value() : 0.0f) + x(), py = start.y + (drawnY ? drawnY->value() : 0.0f) + y();
    return !(px < left) && !(static_cast<float>(area.w) + left <= px) && !(py < top) && py < static_cast<float>(area.h) + top;
}

// 0x1400707a6.
void CGGallery::backToTabs() {
    listWhere_ = list_.where();
    play(kCloseSound);
    if (engine_.input->device == Device::Mouse)
        tabs_.takeCursorAway();
    else
        restoreTab();
    slide_.slideBack();
    while (slide_.step(true)) Fiber::yield();
    engine_.input->pointers.use(0);
}

// ---- the viewer: Kanon.exe 0x140070a10, AIR.exe 0x140070800, LUNARiA.exe 0x14006fec0, CARTAGRA.exe 0x1400c3610 -------------------------------------------------------------------------------

int CGGallery::nextSeen(int tab, int slot, int from, int step) const {
    const CgGallery& table = engine_.galleryTable();
    const auto isSeen = [this](int picture) { return seen(picture); };
    const int count = picturesOf(table, tab + firstPage_, slot);
    for (int i = from; i >= 0 && i < count; i += step) {
        const int picture = galleryPicture(table, tab + firstPage_, slot, i, isSeen);
        if (picture >= 0 && seen(picture)) return i;  // 0x14001f180
    }
    return -1;
}

void CGGallery::stopFifthPlace() {
    if (!viewed_) return;
    for (Fader<float>* const fader : {&viewed_->place[4].x, &viewed_->place[4].y}) {
        fader->look(engine_.motion, engine_.motionRules);
        if (fader->busy()) fader->finish();
    }
}

// 0x140071826 and 0x140071ee6 on.
void CGGallery::turnTo(int picture, int side) {
    play(6);
    captureView();
    showPicture(picture, Arrival::AtOnce, true);
    for (Image* const one : viewerPictures()) {
        if (one->stateNow() != -1 || one == viewed_.get()) one->show(0);
    }
    if (!viewed_) return;
    Place& fifth = viewed_->place[4];
    fifth.put(static_cast<float>(side * width), 0.0f);
    fifth.x.glide(0.0f, 16);
    fifth.y.glide(0.0f, 16);
    lastViewFollows_ = true;
    lastViewX_ = -side * width;
}

bool CGGallery::view(int tab, int slot) {
    if (pageRules_.fades) return viewFading(tab, slot);
    const CgGallery& table = engine_.galleryTable();
    const auto isSeen = [this](int picture) { return seen(picture); };
    const auto pictureOf = [&](int number) { return galleryPicture(table, tab + firstPage_, slot, number, isSeen); };
    const int count = picturesOf(table, tab + firstPage_, slot);
    Pointers& pointers = engine_.input->pointers;
    FileLoader& loader = tasks().host().files();
    const auto showAll = [this] {
        for (Image* const one : viewerPictures()) {
            if (one->stateNow() != -1 || one == viewed_.get()) one->show(0);
        }
    };

    viewedNumber_ = 0;
    const int first = nextSeen(tab, slot, 0, 1);
    if (first >= 0) viewedNumber_ = first;
    if (first < 0 || pictureOf(first) <= 0) {
        play(5);
        wantsFingers_ = false;
        return false;
    }
    FileList firstFile;
    forViewFiles(pictureOf(first), [&](int file) { firstFile.add(FileKind::Images, file); });
    while (!firstFile.allLoaded(loader)) {
        firstFile.requestOnly(loader);  // see waitForTab()
        Fiber::yield();
    }
    if (!showPicture(pictureOf(first), Arrival::FromBelow, false)) {
        engine_.clock->countNextAsOne();
        Fiber::yield();
        showAll();
        captureView();
        slide_.slideDeeper(width * 32 / 1280);
    }
    while (!leaves_ && slide_.step(!scroll_.dragging())) {
        Fiber::yield();
        pointers.use(0);
    }

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (viewed_) viewed_->prepareDraw();
        scroll_.zoomByStick = true;
        scroll_.waits = false;
        if (!leaves_ && slide_.step(true)) {
            scroll_.waits = true;
            stopFifthPlace();
            captureView();
            if (slide_.state == SlideScreen::SlidingBack) break;  // pulled away
            continue;
        }

        bool comes = false;  // a picture is still coming in from the side
        bool wide = false;   // wider than the screen: a flick that is still under way moves it
        if (viewed_) {
            for (Fader<float>* const fader : {&viewed_->place[4].x, &viewed_->place[4].y}) {
                fader->look(engine_.motion, engine_.motionRules);
                comes = comes || fader->busy();
            }
            wide = static_cast<int>(viewed_->width) > width;
        }
        if (!comes) {
            const Keys& keys = engine_.input->keys;
            const uint64_t held = keys.held & ~keys.used;
            const int wheel = engine_.input->mouse.sideWheel;
            if (keys.isPressed(kOnKeys) || (!scroll_.dragging() && pointers.tapped())) {
                // On to the next one; behind the last one the viewer closes.
                ++viewedNumber_;
                const int next = nextSeen(tab, slot, viewedNumber_, 1);
                if (next >= 0) viewedNumber_ = next;
                if (next < 0 || pictureOf(next) < 1) {
                    // 0x14007248f: the number goes, unless it still waits to come.
                    if (numberSign_.state != Fader<int>::Off && !(numberSign_.state == Fader<int>::Rising && numberSign_.delay != 0.0f)) {
                        numberSign_.switchOff();
                    }
                    slide_.slideBack();
                    break;
                }
                play(3);
                captureView();
                showPicture(pictureOf(next), Arrival::OverOld, true);
                showAll();
                if (lastView_.visible()) lastView_.fadeOut(20);
            } else if ((held & kNextKeys) != 0 || (wide ? pointers.flickedLeft() : pointers.flicksLeft()) || wheel < 0) {
                pointers.useFlick();
                const int next = nextSeen(tab, slot, viewedNumber_ + 1, 1);
                if (next >= 0) {
                    viewedNumber_ = next;
                    if (pictureOf(next) > 0) turnTo(pictureOf(next), 1);
                }
            } else if ((held & kPreviousKeys) != 0 || (wide ? pointers.flickedRight() : pointers.flicksRight()) || wheel > 0) {
                pointers.useFlick();
                const int previous = nextSeen(tab, slot, viewedNumber_ - 1, -1);
                if (previous >= 0) {
                    viewedNumber_ = previous;
                    if (pictureOf(previous) > 0) turnTo(pictureOf(previous), -1);
                }
            }
        }

        // 0x1400721e7. A tall picture has to be at its top before a flick down closes it.
        const bool mayFlickAway = (scroll_.scrolls() & 2) == 0 || (scroll_.y() == 0.0f && !scroll_.dragging());
        if (!engine_.input->keys.isPressed(kBackKeys) && !(mayFlickAway && pointers.flicksDown()) && !engine_.input->mouse.right.clicked() &&
            !leaves_) {
            continue;
        }
        stopFifthPlace();
        if (engine_.input->device == Device::Mouse) {
            if (ItemSelect::Page* const page = list_.pageAt(list_.page)) {
                page->cursor.item = -1;
                list_.last.item = -1;
            }
        }
        slide_.slideBack();
        break;
    }

    // 0x140072573.
    play(kCloseSound);
    captureView();
    Fiber::yield();
    for (Image* const one : viewerPictures()) one->drop();
    endSnow();
    scroll_.end();
    pointers.use(0);
    // The files that were asked for have to be there before they can be let go. (The port's loader gives a file back once its
    // texture is made; one that is neither there nor on its way isn't asked for again.)
    FileList all;
    for (int i = 0; i < count; ++i) forViewFiles(pictureOf(i), [&](int file) { all.add(FileKind::Images, file); });
    const auto there = [&] {
        return std::ranges::all_of(all.entries(), [&](const FileList::Entry& file) { return loader.loaded(file.kind, file.id); });
    };
    while (!there() && !engine_.loader->idle()) {
        Fiber::yield();
        slide_.step(true);
    }
    pointers.use(0);
    while (slide_.state != SlideScreen::Resting) {
        slide_.step(true);
        Fiber::yield();
    }
    pointers.use(0);
    for (const FileList::Entry& file : all.entries()) loader.release(file.kind, file.id);
    // (0x1402a1190 gives the textures back that nobody uses; the port's TextureStore does that itself.)
    slide_.strip = 60;
    wantsFingers_ = false;
    return true;
}

void CGGallery::play(int sound) { engine_.sound->playSystem(sound); }

// While the page moves over the title, the mouse may light up another entry there.
void CGGallery::retakeTitleIfMouse() {
    if (engine_.input->device == Device::Mouse && slide_.state >= SlideScreen::Resting && parent() == &engine_.titleMenu()) {
        engine_.titleMenu().retakePicture(true);
    }
}

void CGGallery::askForSlot(const ItemSelect::Choice& choice) {
    const CgGallery& table = engine_.galleryTable();
    const auto isSeen = [this](int picture) { return seen(picture); };
    for (int i = 0; i < picturesOf(table, choice.value + firstPage_, choice.value2); ++i) {
        forViewFiles(galleryPicture(table, choice.value + firstPage_, choice.value2, i, isSeen),
                     [this](int file) { Image::askForFiles(engine_, file); });
    }
}

// ---- MAIN without tabs: LUNARiA.exe 0x14006d0e0, CARTAGRA.exe 0x1400c0e00 ------------------------------------------------

// (LUNARiA.exe opens picture 60015 for the digits here, CARTAGRA.exe the white pattern, 60020 and a green rectangle as large as a
// thumbnail besides, which it never shows.)
void CGGallery::openFlatPictures() {
    look_.open(pictures_, galleryRules_.flat.page);
    openSeenPictures(basePictures_, pictures_);
    pattern_ = tracked(pictures_, openMark(pictures_, galleryRules_.patternBlackName, 0));
    using NumberIn = CGGalleryRules::Flat::NumberIn;
    const NumberIn in = galleryRules_.flat.numberIn;
    const Image* const sheet = in == NumberIn::Pattern ? pattern_.get() : in == NumberIn::Frame ? look_.frame.get() : look_.list.get();
    for (size_t i = 0; i < galleryRules_.flat.number.size(); ++i) {
        framePieces_[i] = sheet ? pictures_.track(pictures_.add(*sheet)) : PicturePointer<ImageRef>();
        const std::array<int, 4>& cut = galleryRules_.flat.number[i];
        if (framePieces_[i]) {
            framePieces_[i]->setSource(static_cast<float>(cut[0]), static_cast<float>(cut[1]), static_cast<float>(cut[2]),
                                       static_cast<float>(cut[3]));
        }
    }
    openThumbParts();
    openCommonPictures();
}

void CGGallery::openFlatList() {
    const CGGalleryRules::Flat& look = galleryRules_.flat;
    showTab(tab_);
    waitForTab();
    list_.clearPages();
    list_.next.arrangement = 1;
    list_.next.skipsGaps = 1;
    list_.next.columns = look.columns;
    list_.next.rows = look.rows;
    list_.next.itemWidth = look.itemWidth;
    list_.next.itemHeight = look.itemHeight;
    list_.next.stepX = look.stepX;
    list_.next.stepY = look.stepY;
    list_.next.x = look.x;
    list_.next.y = look.y;
    // The pages of the table follow each other without a gap; addThumbs() waits for the files that showTab() didn't ask for.
    for (int tab = 0; tab < pages_; ++tab) addThumbs(tab);
    look_.setMarks(list_);
    look_.addTurnButtons(list_, look.arrowsLeft, look.arrowsY);
    list_.wraps = true;
    list_.goTo(listWhere_);
    list_.hoverOnly = 1;
    engine_.clock->countNextAsOne();
    list_.enter();
    giveLastPictures();
    list_.start();
}

// CARTAGRA.exe 0x1400c2b38 to 0x1400c2bcf: two pictures count as seen once no more than two are missing, whichever these are.
void CGGallery::giveLastPictures() {
    if (!galleryRules_.givesLastPictures || unseen(-1) != 2) return;
    while (slide_.step(true)) Fiber::yield();
    for (const int picture : {0x4c7, 0x4c6}) engine_.script().markCgSeen(picture);
    engine_.saveDataMan().writeSystemData(false);
    for (int page = 0; page < pages_; ++page) unseens_[static_cast<size_t>(page)] = unseenOfPage(page);
}

// LUNARiA.exe and KOUSAI_TOSHI.exe (0x1400a18e0): a place of the gallery that plays a film.
void CGGallery::playFilm(int number) {
    if (number >= static_cast<int>(galleryRules_.films.size())) fail("Luca System: the gallery has a film the exe doesn't know");
    const CGGalleryRules::Film& film = galleryRules_.films[static_cast<size_t>(number)];
    const std::string name = engine_.exe->string(film.name);
    rule(TaskRule::NoLanguageChange) = true;
    FilmTask* const own = engine_.script().commands().filmTask(name);  // 0x1400782b0
    auto* const task = dynamic_cast<FiberTask*>(own);
    if (task) task->requestFiles();
    while (list_.running || list_.inCallback) Fiber::yield();
    // (+0xf6d0 = 1 until the end: nothing asks for it.)
    engine_.sound->music().stop(kFadeFrames);

    Fader<int>& black = engine_.app().blackUnderMenus();
    Fader<int>& white = engine_.app().whiteUnderMenus();
    Fader<int>& before = film.before == kWhite ? white : black;
    rise(before, kFadeFrames);
    while (busy(before)) Fiber::yield();
    ready_ = false;
    if (before.state != Fader<int>::Off && (before.state != Fader<int>::Rising || before.delay == 0.0f)) before.switchOff();
    TitleMenu& title = engine_.titleMenu();
    title.shown = false;
    title.capturedStep.reset();
    Screen& screen = engine_.screen();
    screen.showPicture(film.before == kWhite ? kWhite : kBlack, 0);
    // The name of a language that was just chosen goes first (0x1416e3de0).
    while (engine_.languageIndicator().startedWithParents()) Fiber::yield();

    bool stopped = false;
    if (own) {
        for (int i = 0; i < 30; ++i) Fiber::yield();
        own->playFilm(name, film.after);
        while (task && task->startedWithParents()) Fiber::yield();
        stopped = own->filmStopped();
    } else {
        Movie& movie = engine_.movie();
        movie.play(name, film.volume, film.after);  // 0x1402b3780
        stopped = movie.stopped();
        while (movie.startedWithParents()) {
            Fiber::yield();
            stopped = movie.stopped();
        }
    }
    screen.showPicture(film.after == kWhite ? kWhite : kBlack, stopped ? 0 : 8);
    if (!stopped) {
        for (int i = film.wait - 1; i > 0; --i) Fiber::yield();
    }
    while (screen.opening()) Fiber::yield();

    title.keepPicture();  // 0x140321720
    ready_ = true;
    Fader<int>& after = film.after == kWhite ? white : black;
    fall(after, kFadeFrames);
    // 0x14022f050: the glow stays only if the mouse is on a place.
    ItemSelect::Page* const page = list_.pageAt(list_.page);
    if (engine_.input->device == Device::Mouse && page && list_.hoverOnly != 0) {
        const double now = engine_.clock->counter();
        page->cursor.since = now;
        for (ItemSelect::Item& item : page->items) item.touched = false;
        const Mouse& mouse = engine_.input->mouse;
        const int at = mouse.x != -1.0f || mouse.y != -1.0f ? page->itemAt({mouse.x, mouse.y}) : -1;
        ItemSelect::Item* const under = at >= 0 && at < page->count ? &page->items[static_cast<size_t>(at)] : nullptr;
        if (under && !under->hidden && under->usable) {
            under->touched = true;
            page->cursor.since = now - static_cast<double>(list_.glowLead);
        } else {
            page->cursor.item = -1;
        }
    }
    while (busy(after)) Fiber::yield();
    list_.start();
    rule(TaskRule::NoLanguageChange) = false;
}

void CGGallery::flatLoop() {
    GuideButtons& left = look_.hints[ExtraLook::kLeft];
    GuideButtons& right = look_.hints[ExtraLook::kRight];
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (const ItemSelect::Page* const page = list_.pageAt(list_.page)) {
            const int item = page->cursor.item;
            if (item >= 0 && item < page->count) tab_ = page->items[static_cast<size_t>(item)].choice.value;
        }
        if (!hasFocus() || scenePlaying() || listBusy()) continue;
        if (slide_.step(true)) {
            retakeTitleIfMouse();
            if (slide_.state == SlideScreen::SlidingOut || slide_.state == SlideScreen::SlidingBack) break;  // pulled off the screen
            continue;
        }
        keepMusic();
        GuideButtons::updateAll(engine_, true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (list_.decided != ItemSelect::kNothing) {
            const ItemSelect::Choice choice = list_.choice();
            const int film = galleryRules_.films.empty() ? -1 : specialOfSlot(choice.value, choice.value2);
            if (film != -1) {
                playFilm(film);
                continue;
            }
            askForSlot(choice);
            while (list_.running || list_.inCallback) Fiber::yield();
            if (view(choice.value, choice.value2)) {
                while (slide_.step(true)) Fiber::yield();
            }
            list_.start();
            continue;
        }
        if (backAsked(right, &look_.hints[ExtraLook::kRightBelow])) {
            listWhere_ = list_.where();
            retakeTitleIfMouse();
            slide_.slideOut();
            break;
        }
        if (musicAsked(left, look_.hints[ExtraLook::kLeftBelow]) || flicksUpOnList()) chooseMusic();
        // (With a developers' switch, LUNARiA.exe 0x14058914c, CARTAGRA.exe 0x1405c1de8, a key writes a list of what hasn't been seen.)
    }
    play(kCloseSound);
    list_.stop();
    while (slide_.step(true)) Fiber::yield();
}

void CGGallery::main() {
    if (!stage) fail("Luca System: a page without a stage");
    if (!galleryRules_.mainKnown) fail("Luca System: the gallery's names can't be read from this build of the exe");
    if (galleryRules_.flat.on) {
        openFlatPictures();
        addHints();
        ready_ = true;
        engine_.clock->countNextAsOne();
        slide_.slideIn(60);
        giveTrophy();
        openFlatList();
        flatLoop();
        return;
    }
    openPictures();
    addHints();
    ready_ = true;
    engine_.clock->countNextAsOne();
    slide_.slideIn(60);
    giveTrophy();
    listWhere_.page = 0;
    listWhere_.item = 0;
    while (chooseTab()) {
        openTab();
        if (chooseThumb()) backToTabs();
    }
}

}  // namespace nyan::luca

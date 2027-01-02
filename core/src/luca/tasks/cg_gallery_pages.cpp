#include "nyan/luca/tasks/cg_gallery.hpp"

// The second half of task::cCGGallery: the viewer's picture, what the page draws, the thumbnails' files and pictures, and the
// small slots (Kanon.exe 0x140072910 to 0x1400787e0; the first half is cg_gallery.cpp). Addresses without a name are
// Kanon.exe's.

#include <algorithm>
#include <cctype>
#include <numeric>
#include <optional>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

// 0x140032170: the picture is there and seen, and doesn't wait before it appears.
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

char lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

}  // namespace

// The numbers and names the exes have in the functions of this file.
CGGalleryPageRules cgGalleryPageRulesFor(const Services& services) {
    using Name = CGGalleryPageRules::Name;
    CGGalleryPageRules rules;
    // Names can only be looked up in the build that was read; in another one no picture has a rule of its own.
    const bool known = services.exe && identifyExe(*services.exe).knownBuild;
    switch (services.game) {
        case LucaGame::Harmonia:  // 0x1400703d0, 0x140072850, 0x140073970
            rules.viewerLevel = 2;
            rules.hintsBelowAlways = true;
            rules.seenOfTab = false;
            rules.seenX = 0, rules.seenGroup = -2;
            rules.placesFromMiddle = rules.placesFromMiddleDown = true;
            rules.number = {0x52, 100, 50, 0xa8, 0x44, 0xda, 0x76, 0x44};
            rules.music = -2;
            rules.thumb.wholeBack = {60004, -7, -7};
            rules.thumb.wholeGlow = {60005, -7, -7};
            rules.thumb.fills = {{0x32, 0xeab464, 2, true}};
            rules.thumb.width = 554, rules.thumb.height = 312;
            rules.thumb.digitSheet = -2;
            rules.thumb.digit = {0, 65, 30, 38};
            rules.thumb.digitsX = 0x1c5, rules.thumb.digitsY = 0x106;
            rules.thumb.step = rules.thumb.stepAfterStroke = 0x1e;
            rules.thumb.sidewaysX = 5, rules.thumb.sidewaysWithBothX = 20, rules.thumb.sidewaysY = -5;
            rules.thumb.upDownX = -6, rules.thumb.upDownY = 5;
            rules.thumb.marksGrow = true;
            if (!known) break;
            rules.scrolling = {{Name{ExeImage::kHere | 0x14046fa10}, 1}, {Name{ExeImage::kHere | 0x14046fa18}, 2}, {Name{ExeImage::kHere | 0x14046fa20}, 3}};
            rules.places = {{.name = Name{ExeImage::kHere | 0x14046fa00, true}, .y = -30, .still = true}};
            break;
        case LucaGame::Kanon:
            if (known) rules.scrolling = {{Name{0x140486808}, 1}, {Name{0x140486810}, 2}, {Name{0x140486818}, 3}};
            break;
        case LucaGame::KousaiToshi:  // 0x1400a6c70, 0x1400a9310, 0x1400aa6c0
            rules.viewerLevel = 2;
            rules.hintsBelowAlways = true;
            rules.seenOfTab = false;
            rules.seenX = 0, rules.seenGroup = -2;
            rules.number = {0x52, 0x62, 0x35, 0xa9, 0x47, 0xde, 0x7c, 0x47};
            rules.music = 100020;  // 0x1400aa950
            rules.fades = rules.anchorAside = true;
            rules.onBlack = {0x61e2, 0x61e3, 0x61e4, 0x49a, 0x49b, 0x49c, 0x49e, 0x4a7, 0x4aa, 0x4ad, 0x4b0, 0x4b3, 0x4b6, 0x4cb};
            rules.thumb.wholeBack = {60213, -37, -36, true};
            rules.thumb.wholeGlow = {60215, -37, -36, true};
            rules.thumb.wholeSpecial = {60214, -189, -236};
            rules.thumb.specialPictures = {0x509, 0x508};
            rules.thumb.width = 430, rules.thumb.height = 242;
            rules.thumb.marks = false;
            if (!known) break;
            // 0x1400a8f90.
            rules.scrolling = {{Name{ExeImage::kHere | 0x1404f1048}, 1}, {Name{ExeImage::kHere | 0x1404f1050}, 2}, {Name{ExeImage::kHere | 0x1404f1058}, 3},
                               {Name{ExeImage::kHere | 0x1404f1060}, 2}, {Name{ExeImage::kHere | 0x1404f1068}, 2}};
            break;
        case LucaGame::Cartagra: {
            rules.placesTall = rules.placesFromMiddle = rules.upDownToo = rules.signsNearNumber = true;
            rules.viewerLevel = 2;
            rules.overOther = {{0x6285, 0x6282}, {0x62bf, 0x62c0}};
            rules.hintsBelowAlways = true;
            rules.seenOfTab = false;
            rules.number = {0x52, 0x54, 0x22, 0xa9, 0x55, 0xcb, 0x77, 0x55};
            rules.music = -1;
            // 0x1400cc310; the cuts: 0x1400c1011 to 0x1400c130a.
            rules.thumb.sheet = rules.thumb.digitSheet = -1;
            rules.thumb.back = {0, 0, 342, 210};
            rules.thumb.over = {0, 210, 342, 210};
            rules.thumb.glow = {0, 420, 342, 210};
            rules.thumb.shift = -20;
            rules.thumb.width = 301, rules.thumb.height = 169;
            rules.thumb.digit = {24, 636, 33, 43};
            rules.thumb.digitsX = 0xd0, rules.thumb.digitsY = 0x7a;
            rules.thumb.step = 0x21, rules.thumb.stepAfterStroke = 0x18, rules.thumb.stroke = 0x18;
            rules.thumb.marks = false;
            if (!known) break;
            constexpr uint64_t at = 0x1404f5000;
            const auto starts = [](uint64_t place) { return Name{at + place, false}; };
            const auto whole = [](uint64_t place) { return Name{at + place, true}; };
            // 0x1400c9780, in its order.
            for (const uint64_t place : {0x748, 0x750, 0x828, 0x758, 0x830, 0x838, 0x840, 0x848, 0x850, 0x860, 0x868, 0x870, 0x878, 0x760,
                                         0x768, 0x778, 0x880, 0x888, 0x8a0, 0x780, 0x788, 0x8b0, 0x790, 0x798, 0x7a0, 0x8c0, 0x7b0, 0x7b8,
                                         0x8c8, 0x7c0, 0x7c8, 0x7d0, 0x8d0, 0x8d8, 0x8e0, 0x7e0, 0x7a8, 0x7e8, 0x8f8, 0x7d8}) {
                rules.scrolling.push_back({starts(place), 2});
            }
            for (const uint64_t place : {0x858, 0x890, 0x898, 0x8b8, 0x8e8, 0x918, 0x920, 0x928}) rules.scrolling.push_back({starts(place), 1});
            for (const uint64_t place : {0x770, 0x8f0}) rules.scrolling.push_back({starts(place), 3});
            for (const uint64_t place : {0x900, 0x908, 0x7f0, 0x7f8}) rules.scrolling.push_back({whole(place), 2});
            for (const uint64_t place : {0x8a8, 0x910}) rules.scrolling.push_back({whole(place), 1});
            // 0x1400c5370.
            rules.places = {
                {starts(0x748), -100},  {starts(0x750), -1264}, {starts(0x758), -120}, {whole(0x760), -100}, {whole(0x768), -480},
                {whole(0x770), -139},   {whole(0x778), -200},   {whole(0x780), -200},  {whole(0x788), -50},  {whole(0x790), -120},
                {whole(0x798), -250},   {whole(0x7a0), -100},   {whole(0x7a8), -920},  {whole(0x7b0), -200}, {whole(0x7b8), -660},
                {whole(0x7c0), -100},   {whole(0x7c8), -150},   {whole(0x7d0), -330},  {whole(0x7d8), -150}, {whole(0x7e0), -100},
                {whole(0x7e8), -353},   {whole(0x7f0), -1099},  {whole(0x7f8), -682},
                {whole(0x800), 173, kUnset, at + 0x808, 0, 392},
                {whole(0x810), kUnset, 110, at + 0x818, 900, 0},
            };
            rules.notFromMiddle = {starts(0x820), starts(0x824)};
            break;
        }
        case LucaGame::SnowGlobe:  // 0x140075330, 0x1400786e0, 0x1400798c0
            rules.viewerLevel = 2;
            rules.hintsBelowAlways = true;
            rules.seenOfTab = false;
            rules.seenX = 0, rules.seenGroup = -2;
            rules.planetPictures = rules.tallByAnchor = rules.fingersByScroll = true;
            rules.overOther = {{21, 22}, {21, 25045}, {16, 25042}, {1001, 25040}, {1001, 25041}};  // 0x14006eb40
            rules.number = {0x30, 0x40, 0x24, 0x68, 0x2a, 0x88, 0x4a, 0x2a};
            rules.music = 100011;  // 0x14007a2d0
            rules.thumb.wholeBack = {60001, -4, -4};
            rules.thumb.sheet = 64047;
            rules.thumb.glow = {2, 316, 280, 158};
            rules.thumb.shift = 0;
            rules.thumb.fills = {{0x6c, 0x8cffff, 1}, {0x23, 0x8cffff, 2}};
            rules.thumb.width = 280, rules.thumb.height = 158;
            rules.thumb.digitSheet = 64046;
            rules.thumb.digit = {60, 100, 19, 22};  // cut 18 wide, but drawn so
            rules.thumb.digitStep = 22;
            rules.thumb.digitsX = 0xd9, rules.thumb.digitsY = 0x84;
            rules.thumb.step = 0x15, rules.thumb.stepAfterStroke = 0x11;
            rules.thumb.sidewaysX = 5, rules.thumb.sidewaysWithBothX = 20, rules.thumb.sidewaysY = -5;
            rules.thumb.upDownX = -6, rules.thumb.upDownY = 5;
            rules.thumb.marksGrow = true;
            break;
        case LucaGame::Air:  // 0x140072c70, 0x140075020
            rules.music = 0;  // 0x140076890
            break;
        case LucaGame::Lunaria:  // 0x140071ca0, 0x140073bc0
        case LucaGame::Loopers:  // guess: as its nearest neighbour. Not checked in LOOPERS.exe
            rules.forgetsAnchor = true;
            rules.viewerLevel = 2;
            rules.hintsBelowAlways = true;
            rules.seenOfTab = false;
            rules.seenX = 0;  // the exe's function takes none
            rules.seenGroup = -2;
            rules.number = {0x52, 0x62, 0x35, 0xa9, 0x47, 0xde, 0x7c, 0x47};
            rules.music = 100001;  // 0x1400755e0
            // 0x140074bb0; the cuts: 0x14006d3e9 to 0x14006d603.
            rules.thumb.sheet = 60011;
            rules.thumb.back = {0, 644, 578, 336};
            rules.thumb.over = {578, 644, 578, 336};
            rules.thumb.glow = {0, 980, 578, 336};
            rules.thumb.special = {578, 980, 578, 336};
            rules.thumb.specialPictures = {0x500, 0x501};
            rules.thumb.shift = -7;
            rules.thumb.width = 554, rules.thumb.height = 312;
            rules.thumb.digitSheet = 60015;
            rules.thumb.digit = {28, 0, 30, 38};
            rules.thumb.digitsX = 0x1c9, rules.thumb.digitsY = 0x105;
            rules.thumb.step = 0x1f, rules.thumb.stepAfterStroke = 0x1a, rules.thumb.stroke = 0x1a;
            rules.thumb.sidewaysX = 5, rules.thumb.sidewaysWithBothX = 20, rules.thumb.sidewaysY = -5;
            rules.thumb.upDownX = -6, rules.thumb.upDownY = 5;
            rules.thumb.marksGrow = true;
            if (services.game != LucaGame::Loopers) break;
            // Data: where its picture of the parts, laid out as LUNARiA.exe's, has them.
            rules.thumb.sheet = rules.thumb.digitSheet = -1;
            rules.thumb.back = {0, 496, 526, 302};
            rules.thumb.over = {526, 496, 526, 302};
            rules.thumb.glow = {0, 798, 526, 302};
            rules.thumb.special = {526, 798, 526, 302};
            rules.thumb.specialPictures.clear();
            rules.thumb.width = 512, rules.thumb.height = 288;
            rules.thumb.digit = {21, 1363, 28, 38};
            rules.thumb.digitsX = 0x1a0, rules.thumb.digitsY = 0xee;
            rules.thumb.step = 0x1c, rules.thumb.stepAfterStroke = rules.thumb.stroke = 0x15;
            break;
        case LucaGame::SummerPocketsRB:  // guess: as Kanon.exe, a month older. Not checked in SummerPocketsRB.exe
            if (known) rules.scrolling = {{Name{0x1406e1480}, 1}, {Name{0x1406e1488}, 2}, {Name{0x1406e1490}, 3}};
            rules.number = {0x52, 0x62, 0x35, 0xa9, 0x47, 0xde, 0x7c, 0x47};
            rules.thumb.shift = -12;
            // Data: a row of small numbers in the picture of the pages' titles; the place is a guess.
            rules.thumb.digitsX = 294, rules.thumb.digitsY = 170;
            rules.thumb.digitSheet = 64060;
            rules.thumb.digit = {0, 524, 34, 44};
            rules.thumb.step = 27, rules.thumb.stepAfterStroke = 24;
            break;
        case LucaGame::LittleBusters:  // not used: it has its own page, early_gallery.hpp
        case LucaGame::Unknown:
            break;
    }
    return rules;
}

// ---- the viewer's picture ---------------------------------------------------------------------------------------------

// The exes' 0x1400c3800 with its last argument 1.
bool CGGallery::named(int picture, const CGGalleryPageRules::Name& name) const {
    const std::string wanted = engine_.exe->string(name.address);
    const std::string is = engine_.files->name(FileKind::Images, picture);
    if (is.size() < wanted.size() || (name.whole && is.size() != wanted.size())) return false;
    return std::equal(wanted.begin(), wanted.end(), is.begin(), [](char a, char b) { return lower(a) == lower(b); });
}

// 0x140074660, CARTAGRA.exe 0x1400c9780.
int CGGallery::waysOf(int picture) const {
    int ways = 0;
    for (const CGGalleryPageRules::Scrolling& s : pageRules_.scrolling) {
        if (named(picture, s.name)) ways |= s.ways;
    }
    return ways;
}

// 0x14006c7b0, CARTAGRA.exe 0x1400bf4b0.
int CGGallery::waysOfSlot(int tab, int slot) const {
    const CgGallery& table = engine_.galleryTable();
    const int page = firstPage_ + tab;
    const int count = picturesOf(table, page, slot);
    for (int i = 0; i < count; ++i) {
        // (With a number of 0 or more nothing is asked about what has been seen.)
        const int ways = waysOf(galleryPicture(table, page, slot, i, [](int) { return false; }));
        if (ways != 0) return ways;
    }
    return 0;
}

std::vector<Image*> CGGallery::viewerPictures() const {
    std::vector<Image*> all;
    const auto add = [&all](const PicturePointer<Image>& picture) {
        if (picture) all.push_back(picture.get());
    };
    for (const auto& picture : viewerA_) add(picture);
    add(viewed_);
    for (const auto& picture : viewerB_) add(picture);
    return all;
}

// 0x140074440, CARTAGRA.exe 0x1400c95a0.
void CGGallery::captureView() {
    lastViewFollows_ = false;
    lastViewX_ = 0;
    if (engine_.images->effects) engine_.images->effects->forgetNextRender();
    lastView_.begin();
    if (fades_ != 0) drawPage(true);
    else engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0xff000000, 1);
    drawViewer();
    drawSnow(0.0f, false);
    lastView_.end();
    lastView_.show(0);
}

void CGGallery::drawViewer() {
    const bool deeper = liesDeeper();
    for (Image* picture : viewerPictures()) {
        if (deeper && picture == viewed_.get()) {  // planetarian_SnowGlobe.exe 0x140078160, 0x1400786e0
            engine_.canvas->moveBaseZ(-10.0f);
            engine_.canvas->setDepth(1);
        }
        picture->draw(255);
        if (deeper && picture == viewed_.get()) {
            engine_.canvas->setDepth(2);
            engine_.canvas->moveBaseZ(1.0f);
        }
    }
}

// Where the viewer's picture stands: 0x140072f3f to 0x1400730d0, CARTAGRA.exe 0x1400c5880 to 0x1400c84d0.
void CGGallery::placeView(int picture) {
    Image& view = *viewed_;
    const int w = view.canvasWidth(), h = view.canvasHeight();
    int x = w < width ? (width - w) / 2 : 0;
    int y = h < height ? (height - h) / 2 : 0;
    for (const CGGalleryPageRules::Place& place : pageRules_.places) {
        if (!named(picture, place.name)) continue;
        if (place.y != kUnset) y = place.y;
        if (place.x != kUnset) x = place.x;
        if (place.still) {
            view.centreX.fill(0.0f);
            view.centreY.fill(0.0f);
            view.setPlace(x, y);
            return;
        }
        if (place.second != 0) {
            if (Image* second = viewerB_[0].get()) {
                if (const std::optional<int> id = engine_.files->find(FileKind::Images, engine_.exe->string(place.second))) second->open(*id);
                second->setPlace(place.secondX, place.secondY);
            }
        }
        break;
    }
    if (h > height) {
        if (pageRules_.tallByAnchor) y = static_cast<int>(-view.centreY[0]);
        view.centreY.fill(0.0f);
        if (!pageRules_.placesTall && !pageRules_.tallByAnchor) return;
    } else if (pageRules_.placesFromMiddle) {
        const bool stays = std::any_of(pageRules_.notFromMiddle.begin(), pageRules_.notFromMiddle.end(),
                                       [&](const CGGalleryPageRules::Name& name) { return named(picture, name); });
        if (!stays) x += width / 2;
        if (!stays && pageRules_.placesFromMiddleDown) y += height / 2;
    }
    view.setPlace(x, y);
}

// 0x140072910, CARTAGRA.exe 0x1400c5370, LUNARiA.exe 0x140071ca0, AIR.exe 0x140072c70, HarmoniaFHD.exe 0x1400703d0,
// planetarian_SnowGlobe.exe 0x140075330, KOUSAI_TOSHI.exe 0x1400a6c70.
bool CGGallery::showPicture(int picture, Arrival arrival, bool keepsLook) {
    leaves_ = deeper_ = false;
    forViewFiles(picture, [this](int file) {
        Image::askForFiles(engine_, file);                               // 0x14006ba20
        while (!Image::filesReady(engine_, file)) {                      // 0x14006c2b0
            Image::askForFiles(engine_, file);                           // see waitForTab()
            Fiber::yield();
        }
    });

    const EvScroll::View look = scroll_.view();
    const float startX = scroll_.startX(), startY = scroll_.startY();
    scroll_.end();
    scroll_.reset();

    for (size_t i = 0; i < viewerA_.size(); ++i) {
        for (Image* extra : {viewerA_[i].get(), viewerB_[i].get()}) {
            if (!extra) continue;
            extra->drop();
            extra->parent = nullptr;
            extra->linked = nullptr;
            extra->linkedSlot = -1;
            extra->linkedShakes = false;
        }
    }
    Image& view = *viewed_;
    view.open(picture);
    if (pageRules_.forgetsAnchor) {
        view.centreX.fill(0.0f);
        view.centreY.fill(0.0f);
    }
    if (pageRules_.anchorAside) view.setPlace3(view.centreX[static_cast<size_t>(engine_.language)], view.centreY[static_cast<size_t>(engine_.language)]);
    if (onBlack(picture) && viewerA_[0]) {
        viewerA_[0]->open(65000);
        viewerA_[0]->setColor(0x80, 0, 0, 0);
    }
    placeView(picture);
    if (pageRules_.planetPictures) placePlanetPicture(picture, !keepsLook);
    view.setPlace2(0, twoScreens_);
    engine_.systemData().seePicture(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture)));
    engine_.clock->countNextAsOne();  // 0x14170b100
    std::vector<Image*> all{&view};
    for (size_t i = 0; i < viewerA_.size(); ++i) {
        for (Image* extra : {viewerA_[i].get(), viewerB_[i].get()}) {
            if (!extra) continue;
            extra->parent = &view;
            extra->linkedSlot = 0;
            all.push_back(extra);
        }
    }
    if (pageRules_.planetPictures) linkPlanetPicture(picture, !keepsLook);
    // The picture itself always, the others if they show something (slot 10).
    const auto forAll = [&](auto&& what) {
        for (Image* image : all) {
            if (image == &view || image->stateNow() != -1) what(*image);
        }
    };
    const auto finish = [&] {
        forAll([](Image& image) {
            image.wait = 0.0f;
            image.finishMove();
        });
    };

    bool moved = false;
    if (arrival == Arrival::AtOnce || look.zoom == -1.0f) {
        finish();
    } else {
        if (view.move[0].frames != 0) {
            forAll([](Image& image) { image.show(0); });
            if (arrival == Arrival::OverOld) {
                forAll([](Image& image) { image.wait = 20.0f; });
                lastView_.fadeOut(20);
            } else if (arrival == Arrival::FromBelow) {
                lastView_.hide();
                slide_.slideDeeper(0);
            }
            if (pageRules_.fades) {  // KOUSAI_TOSHI.exe 0x1400a6c70
                fades_ = 1;
                if (!keepsLook) {
                    captureView();
                    lastView_.show(20);
                }
                fadesFirst_ = !keepsLook;
                viewGone_ = false;
            }
        }
        Input& input = *engine_.input;
        while (view.gliding()) {
            if (slide_.state != SlideScreen::Resting || (slide_.mover && slide_.mover->y[0].busy())) {
                forAll([](Image& image) { image.move[0].delay = 1.0f; });  // they wait for the page
            }
            moved = true;
            Fiber::yield();
            const Keys& keys = input.keys;
            if (pageRules_.planetPictures && (keys.isPressed(bits(Key::Cancel, Key::Escape, Key::X)) || input.mouse.right.clicked() || input.pointers.flicksDown())) {
                leaves_ = true;  // planetarian_SnowGlobe.exe 0x1400775f2 on
                return true;
            }
            // (0x1416324c8, c9: somebody has asked for the fingers. Nothing in the port reads it.)
            const bool stop = keys.isPressed(bit(Key::Decide)) || input.pointers.tapped() ||
                              keys.isPressed(bits(Key::Cancel, Key::Escape, Key::X)) ||
                              ((scroll_.scrolls() & 2) == 0 && input.pointers.flicksDown()) ||
                              keys.isHeld(bits(Key::PadR1, Key::PageDown, Key::C)) || input.mouse.sideWheel < 0 ||
                              keys.isHeld(bits(Key::PadL1, Key::PageUp, Key::Z)) || input.mouse.sideWheel > 0;
            if (stop) {
                finish();
                input.keys.use(input.keys.held);
                break;
            }
        }
    }

    // A picture made of a part and what lies behind it doesn't scroll; numbers from 1000 on are something else.
    const auto plain = [&view] { return view.extra == 0 || static_cast<uint16_t>(view.extra) > 999; };
    const bool still = std::any_of(pageRules_.places.begin(), pageRules_.places.end(),
                                   [&](const CGGalleryPageRules::Place& place) { return place.still && named(picture, place.name); });
    if (plain() && !still) {
        scroll_.setWide(false, &view);
        scroll_.open(0);
        if (keepsLook && (look.zoom != 0.0f || look.x != startX || look.y != startY)) scroll_.setView(look);
    }

    // The signs. (The exes end the ones there are first, and make those that come rise over 30 frames; but setting the value,
    // which happens in between, already makes them whole.)
    const ItemSelect::Choice& at = list_.choice();
    if (picturesOf(engine_.galleryTable(), at.value + firstPage_, at.value2) > 1) numberSign_.put(255);
    sidewaysSign_.switchOff();
    upDownSign_.switchOff();
    if (pageRules_.upDownToo) {
        if (plain() && width < static_cast<int>(view.width)) sidewaysSign_.put(255);
        if (height < static_cast<int>(view.height)) upDownSign_.put(255);
    } else if (plain()) {
        if (width < static_cast<int>(view.width)) {
            sidewaysSign_.put(255);
        } else if (height < static_cast<int>(view.height)) {
            upDownSign_.put(255);
        }
    }
    wantsFingers_ = (pageRules_.fingersByScroll ? scroll_.scrolls() : waysOf(picture)) != 0;
    return moved;
}

// ---- a frame ------------------------------------------------------------------------------------------------------------

// Slot 3, 0x1400747a0, CARTAGRA.exe 0x1400cafd0, LUNARiA.exe 0x140073a10, AIR.exe 0x140074e60: a sign that has come stays for
// a second and fades out.
void CGGallery::prepareDraw() {
    for (Fader<int>* sign : {&numberSign_, &sidewaysSign_, &upDownSign_}) {
        if ((sign->state == Fader<int>::Rising && sign->delay != 0.0f) || sign->state == Fader<int>::Off) continue;
        sign->look(engine_.motion, engine_.motionRules);
        if (sign->busy()) continue;
        sign->delay = 60.0f;
        sign->fall(30, engine_.motionRules);
    }
}

// Slot 18, 0x140074950, CARTAGRA.exe 0x1400cb1c0, LUNARiA.exe 0x140073bc0, AIR.exe 0x140075020.
void CGGallery::draw(DrawStep step) {
    if (step != DrawStep::Scene || !ready_) return;
    if (pageRules_.fades) return drawFading();
    basePictures_.draw();
    pictures_.draw();
    look_.drawWritten();  // HarmoniaFHD.exe 0x14006baf0: in that list, and nothing there covers it
    if (Image* const heading = headings_[static_cast<size_t>(engine_.language)].get()) {
        heading->setPlace(galleryRules_.headingX, height + galleryRules_.headingY);
        heading->drawRect();
    }
    tabs_.draw(255);
    list_.draw(255);
    drawSeen(pageRules_.seenX, 0, pageRules_.seenGroup);
    if (pageRules_.seenOfTab) {
        drawSeen(pageRules_.seenX, height, tab_);
        drawPageNumber(height, list_.page, list_.pageCount());
    }
    look_.hints[ExtraLook::kLeft].draw(255);
    look_.hints[ExtraLook::kRight].draw(255);
    if (pageRules_.hintsBelowAlways || pages_ > 1) {
        look_.hints[ExtraLook::kLeftBelow].draw(255);
        look_.hints[ExtraLook::kRightBelow].draw(255);
    }
    if (!viewed_) return;

    const auto drawLast = [this] {
        // Beside the new one when the viewer turns to it: it moves with that one's fifth place (cRender +0x15e0, set in view()).
        float x = static_cast<float>(lastViewX_), y = static_cast<float>(twoScreens_);
        if (lastViewFollows_) x += viewed_->place[4].x.value(), y += viewed_->place[4].y.value();
        lastView_.setPlace(x, y);
        lastView_.draw(255);
    };
    if (slide_.level == pageRules_.viewerLevel && slide_.state != SlideScreen::Resting) {
        drawLast();
    } else if (onShow(*viewed_)) {
        engine_.canvas->fillRectAtTask(0.0f, static_cast<float>(twoScreens_), static_cast<float>(width), static_cast<float>(height),
                                       0xff000000, 1);
        engine_.canvas->clipRect(0, twoScreens_, width, height);
        drawViewer();
        engine_.canvas->setDepth(1);
        // 0x140079540 of the picture's fifth place, which view() moves when a picture comes from the side.
        Place& fifth = viewed_->place[4];
        fifth.x.look(engine_.motion, engine_.motionRules);
        fifth.y.look(engine_.motion, engine_.motionRules);
        if (fifth.x.busy() || fifth.y.busy() || lastView_.fading()) drawLast();
        drawSnow(viewed_->place[0].y.value(), true);
    }
    if (!viewed_->gliding()) drawViewerNumber();
}

void CGGallery::drawViewerNumber() {
    const CGGalleryPageRules::Number& n = pageRules_.number;
    const int y = height + twoScreens_ - n.bottom;
    int signsAt = width - 0x47;
    if (numberSign_.stepOwn(engine_.motion, engine_.motionRules) != 0) {
        const int alpha = numberSign_.value();
        for (size_t i = 0; i < 2; ++i) {
            if (framePieces_[i]) framePieces_[i]->setColor(alpha, 255, 255, 255);
        }
        Image* const caption = framePieces_[0].get();
        Image* const digits = framePieces_[1].get();
        const int number = viewedNumber_ + 1;
        if (number < 10) {
            drawCell(caption, width - n.captionAtOne, y, n.caption, 0);
            drawCell(digits, width - n.one, y, n.digit, number);
        } else {
            drawCell(caption, width - n.captionAtTwo, y, n.caption, 0);
            if (number / 10 != 0) drawCell(digits, width - n.ten, y, n.digit, number / 10);
            drawCell(digits, width - n.unit, y, n.digit, number % 10);
        }
        signsAt = width - 0xef;
    }
    if (pageRules_.signsNearNumber) drawScrollSigns(signsAt, y);
}

// CARTAGRA.exe 0x1400cb79d to the end.
void CGGallery::drawScrollSigns(int x, int y) {
    const int sideways = sidewaysSign_.stepOwn(engine_.motion, engine_.motionRules);
    if (sideways != 0) {
        const ItemSelect::Choice& at = list_.choice();
        const int ways = waysOfSlot(at.value, at.value2);
        if ((ways & 1) != 0) {
            const int up = width * 5 / 1280;
            const int right = (ways & 2) != 0 ? width * 20 / 1280 : up;
            if (markSideways_) {
                markSideways_->setPlace(right - 30 + x, y + 12 - up);
                markSideways_->drawPlain(sidewaysSign_.value());
            }
            x -= 38;
        }
    }
    const int upDown = upDownSign_.stepOwn(engine_.motion, engine_.motionRules);
    if (upDown != 0) {
        const ItemSelect::Choice& at = list_.choice();
        if ((waysOfSlot(at.value, at.value2) & 2) != 0 && markUpDown_) {
            markUpDown_->setPlace(x - 6, y + 5);
            markUpDown_->drawPlain(upDownSign_.value());
        }
    }
}

// ---- the thumbnails ---------------------------------------------------------------------------------------------------

// The name of a slot's thumbnail, or (number from 0) of one of its pictures'. The numbers in the names begin with 1.
std::string CGGallery::thumbFileName(int tab, int slot, int number) const {
    std::string name = thumbFormat(number >= 0);
    for (const int value : {tab + firstPage_ + 1, slot + 1, number + 1}) {
        const size_t percent = name.find('%');
        if (percent == std::string::npos) break;
        const size_t end = name.find('d', percent);
        if (end == std::string::npos) fail("Luca System: a gallery's file name can't be made");
        const size_t digits = end - percent > 2 ? static_cast<size_t>(name[end - 1] - '0') : 1;  // %02d, %03d or %d
        std::string number10 = std::to_string(value);
        if (number10.size() < digits) number10.insert(0, digits - number10.size(), '0');
        name.replace(percent, end + 1 - percent, number10);
    }
    return name;
}

// Which files a tab's thumbnails need: one of the slot's own, or, where there is none, one for each picture of it. False from
// `each` ends it. The loop of 0x140075040 and 0x140075530. (The exe counts the pictures on the page with the tab's own
// number, without firstPage_, so that a gallery of a single kind can miss some; kept.)
template <typename Each>
bool CGGallery::forThumbFiles(int tab, Each&& each) const {
    const CgGallery& table = engine_.galleryTable();
    const int page = firstPage_ + tab;
    const int slots = page < static_cast<int>(table.pages.size()) ? static_cast<int>(table.pages[static_cast<size_t>(page)].slots.size()) : 0;
    const auto find = [this](const std::string& name) { return engine_.files->find(FileKind::Images, name); };
    for (int slot = 0; slot < slots; ++slot) {
        if (const std::optional<int> id = find(thumbFileName(tab, slot, -1))) {
            if (!each(*id)) return false;
            continue;
        }
        const int count = picturesOf(table, tab, slot);
        for (int i = 0; i < count; ++i) {
            const std::optional<int> one = find(thumbFileName(tab, slot, i));
            if (one && !each(*one)) return false;
        }
    }
    return true;
}

// 0x140075040, CARTAGRA.exe 0x1400cb990.
void CGGallery::showTab(int tab) {
    forThumbFiles(tab, [this](int id) {
        engine_.loader->requestPicture(id);  // 0x1400d10a0
        return true;
    });
}

// 0x140075530, CARTAGRA.exe 0x1400cbe10.
bool CGGallery::tabReady(int tab) {
    return forThumbFiles(tab, [this](int id) { return engine_.loader->pictureLoaded(id); });  // 0x1400cdae0
}

void CGGallery::openThumbParts() {
    const CGGalleryPageRules::Thumb& look = pageRules_.thumb;
    const auto sheetOf = [this](int number) -> Image* {
        if (number == -2) return look_.frame.get();
        if (number <= 0) return look_.list.get();
        return pictures_.open(number);
    };
    const auto cut = [this](Image* sheet, const CGGalleryPageRules::Thumb::Cut& part) {
        if (!sheet || part.w == 0) return PicturePointer<ImageRef>();
        ImageRef& piece = pictures_.add(*sheet);
        piece.setSource(static_cast<float>(part.u), static_cast<float>(part.v), static_cast<float>(part.w), static_cast<float>(part.h));
        return pictures_.track(piece);
    };
    if (look.sheet != 0) {
        Image* const sheet = sheetOf(look.sheet);
        thumbBack_ = cut(sheet, look.back);
        thumbOver_ = cut(sheet, look.over);
        thumbGlow_ = cut(sheet, look.glow);
        thumbSpecial_ = cut(sheet, look.special);
    }
    if (look.digitSheet != 0) thumbDigits_ = cut(sheetOf(look.digitSheet), look.digit);
    const auto whole = [this](const CGGalleryPageRules::Thumb::Whole& one) {
        Image* const picture = one.picture != 0 ? pictures_.open(one.picture) : nullptr;
        if (!picture) return PicturePointer<Image>();
        if (one.dropsMargins) picture->textures[0].dropMargins(false);
        return pictures_.track(*picture);
    };
    wholeBack_ = whole(look.wholeBack);
    wholeSpecial_ = whole(look.wholeSpecial);
    wholeGlow_ = whole(look.wholeGlow);
    if (wholeSpecial_) wholeSpecial_->setPlace3(static_cast<float>(look.wholeSpecial.x), static_cast<float>(look.wholeSpecial.y));
}

int CGGallery::specialOfSlot(int tab, int slot) const {
    const CgGallery& table = engine_.galleryTable();
    const int page = firstPage_ + tab;
    if (picturesOf(table, page, slot) < 1) return -1;
    int16_t first = table.pages[static_cast<size_t>(page)].slots[static_cast<size_t>(slot)];
    if (first < 0) first = table.sets[static_cast<size_t>(~first)].front();
    const std::vector<int>& special = pageRules_.thumb.specialPictures;
    const auto found = std::find(special.begin(), special.end(), first);
    return found == special.end() ? -1 : static_cast<int>(found - special.begin());
}

// 0x140075ab0, LUNARiA.exe 0x140074bb0, AIR.exe 0x140075fe0, CARTAGRA.exe 0x1400cc310, HarmoniaFHD.exe 0x140073970,
// planetarian_SnowGlobe.exe 0x1400798c0, KOUSAI_TOSHI.exe 0x1400aa6c0.
void CGGallery::drawThumb(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const CGGalleryPageRules::Thumb& look = pageRules_.thumb;
    const int x = static_cast<int>(item.x), y = static_cast<int>(item.y);
    const int tab = item.choice.value, slot = item.choice.value2;
    const bool cuts = look.sheet != 0;
    const auto drawAt = [](Image* image, int left, int top) {
        if (!image) return;
        image->setPlace(left, top);
        image->drawRect();
    };
    drawAt(cuts ? thumbBack_.get() : titles_.get(), x + look.shift, y + look.shift);
    drawAt(wholeBack_.get(), x + look.wholeBack.x, y + look.wholeBack.y);
    // (Then a second picture at 90 of 255, +0x97f0, LUNARiA.exe +0x98e0. No exe opens one.)
    const bool there = !item.hidden && item.usable;
    if (!there && tab >= 0 && static_cast<size_t>(tab) < closed_.size()) drawAt(closed_[static_cast<size_t>(tab)].get(), x + look.shift, y + look.shift);
    if (there && item.normal) {
        if (look.width != 0) item.normal->setSize(look.width, look.height);
        item.normal->draw(255);
        if (!look.specialPictures.empty() && specialOfSlot(tab, slot) != -1) {
            drawAt(thumbSpecial_.get(), x, y);
            drawAt(wholeSpecial_.get(), x, y);
        }
    }
    if (item.index == cursor.item) {
        if (cuts) drawAt(thumbOver_.get(), x + look.shift, y + look.shift);
        const int glow = list_.glow(cursor);
        const auto fill = [&](bool under) {
            for (const CGGalleryPageRules::Thumb::Fill& one : look.fills) {
                if (one.underGlow != under) continue;
                engine_.canvas->fillRectAtTask(static_cast<float>(x), static_cast<float>(y), static_cast<float>(look.width), static_cast<float>(look.height),
                                               static_cast<uint32_t>(std::clamp(glow * one.strength / 255, 0, 255)) << 24 | one.colour, one.mode);
            }
        };
        fill(true);
        if (wholeGlow_) {
            wholeGlow_->setPlace(x + look.wholeGlow.x, y + look.wholeGlow.y);
            wholeGlow_->drawPlain(glow);
        }
        if (Image* over = cuts ? thumbGlow_.get() : numbers_.get()) {
            over->setPlace(x + look.shift, y + look.shift);
            over->drawPlain(glow);
        }
        fill(false);
    }
    if (!there) return;
    drawSeenOfSlot(x + look.digitsX, y + look.digitsY, tab, slot);
    if (!look.marks) return;
    const int ways = waysOfSlot(tab, slot);
    const auto grown = [&](int n) { return look.marksGrow ? width * n / 1280 : n; };
    if ((ways & 1) != 0) {
        drawAt(markSideways_.get(), x + grown((ways & 2) != 0 ? look.sidewaysWithBothX : look.sidewaysX), y + grown(look.sidewaysY));
    }
    if ((ways & 2) != 0) drawAt(markUpDown_.get(), x + look.upDownX, y + look.upDownY);
}

// "Seen / all" on the thumbnail of a slot with more than one picture, once one of them has been seen. In 0x140075ab0, from
// 0x140075bf0 to 0x140076220.
void CGGallery::drawSeenOfSlot(int x, int y, int tab, int slot) {
    const CGGalleryPageRules::Thumb& look = pageRules_.thumb;
    Image* const digits = look.digitSheet != 0 ? thumbDigits_.get() : framePieces_[2].get();
    if (!digits) return;
    digits->prepare();
    engine_.canvas->beginBatch(digits->params, digits->params.texture, 5);
    const CgGallery& table = engine_.galleryTable();
    const int page = firstPage_ + tab;
    const int all = picturesOf(table, page, slot);
    int known = 0;  // (all of them with a switch of the developers', 0x140583b04)
    for (int i = 0; i < all; ++i) {
        const int picture = galleryPicture(table, page, slot, i, [this](int which) { return seen(which); });
        if (picture >= 0 && seen(picture)) ++known;
    }
    if (all > 1 && known > 0) {
        const int w = static_cast<int>(digits->width), h = static_cast<int>(digits->height);
        const int u = static_cast<int>(digits->sourceX), v = static_cast<int>(digits->sourceY);
        const auto put = [&](int at, int from, int wide) {
            engine_.canvas->batchRect(digits->params, 0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff, digits->drawX() + static_cast<float>(at),
                                      digits->drawY() + static_cast<float>(y), static_cast<float>(wide), static_cast<float>(h),
                                      static_cast<float>(from), static_cast<float>(v), static_cast<float>(wide), static_cast<float>(h));
        };
        const int step = look.digitStep != 0 ? look.digitStep : w;
        const auto cell = [&](int at, int digit) { put(at, digit * step + u, w); };
        const auto stroke = [&](int at) { look.stroke != 0 ? put(at, u - look.stroke, look.stroke) : cell(at, 10); };
        if (all < 10) {
            cell(x, known);
            x += look.step;
            stroke(x);
            cell(x + look.stepAfterStroke, all);
        } else {
            x -= 2 * look.step;
            if (known / 10 != 0) cell(x, known / 10);
            x += look.step;
            cell(x, known % 10);
            x += look.step;
            stroke(x);
            x += look.stepAfterStroke;
            if (all / 10 != 0) cell(x, all / 10);
            cell(x + look.step, all % 10);
        }
    }
    engine_.canvas->endBatch(digits->params);
}

// 0x1400787c0 (0x140078720), LUNARiA.exe 0x1400779f0, AIR.exe 0x140078c60, CARTAGRA.exe 0x1400cee50: a place can be chosen once
// one of its pictures has been seen. (All of them with a switch of the developers', 0x140583b04.)
void CGGallery::thumbFrame(ItemSelect::Item& item) {
    const CgGallery& table = engine_.galleryTable();
    const int page = firstPage_ + item.choice.value, slot = item.choice.value2;
    item.usable = false;
    if (page < 0 || page >= static_cast<int>(table.pages.size())) return;
    if (slot < 0 || slot >= static_cast<int>(table.pages[static_cast<size_t>(page)].slots.size())) return;
    const int picture = galleryPicture(table, page, slot, -1, [this](int which) { return seen(which); });
    if (picture >= 0) item.usable = seen(picture);
}

// ---- small slots --------------------------------------------------------------------------------------------------------

// 0x1400762e0.
void CGGallery::resetFields() { ready_ = false; }

// 0x1400762f0: the chosen music, two bytes. (The exe has no slot that reads it back.)
void CGGallery::writeConfig(Bytes& out) {
    const uint16_t music = static_cast<uint16_t>(music_);
    out.push_back(static_cast<uint8_t>(music & 0xff));
    out.push_back(static_cast<uint8_t>(music >> 8));
}

// 0x140076470, CARTAGRA.exe 0x1400ccdd0, AIR.exe 0x140076a50.
int CGGallery::total(int group) {
    if (group >= 0) return totals_.at(static_cast<size_t>(firstPage_ + group));
    return std::accumulate(totals_.begin(), totals_.begin() + countedPages(), 0);
}

// 0x140076520, CARTAGRA.exe 0x1400cce80, LUNARiA.exe 0x140075790, AIR.exe 0x140076ae0.
int CGGallery::unseen(int group) {
    if (group >= 0) return unseens_.at(static_cast<size_t>(firstPage_ + group));
    return std::accumulate(unseens_.begin(), unseens_.begin() + countedPages(), 0);
}

int CGGallery::countedPages(bool byTabs, int tabs, int counted) { return std::clamp(byTabs ? tabs : counted, 0, kMaxPages); }

int CGGallery::countedPages() const { return countedPages(galleryRules_.threeTabs, pages_, engine_.galleryTable().countedPages); }

// 0x140076310, LUNARiA.exe 0x1400755e0, AIR.exe 0x140076890, CARTAGRA.exe 0x1400ccb70: called again and again, until what should
// sound does. (All music counts as heard with a switch of the developers'.)
void CGGallery::keepMusic() {
    constexpr int kFirstMusic = 100000;  // the first id of the kind, 0x140f5b3c4
    ScriptSounds& script = engine_.scriptSounds();
    SoundChannel& music = engine_.sound->music();
    if (music_ == 0 && music.busy() && !music.allFadingOut()) script.stopMusic(60, false);
    if (music_ > 0) {
        if (!engine_.systemData().musicHeard(music_ - kFirstMusic)) {
            music_ = -1;
        } else if (!music.busy() || (!music.starting() && music.id() != music_)) {
            script.stopMusic(8, true);
            script.playMusic(music_, 2, 1.0f);
            SoundChannel& preview = engine_.sound->effect(0);
            if (preview.busy()) preview.fadeOut(60);
        }
    }
    if (music_ >= 0) return;
    // The title's.
    int wanted = pageRules_.music;
    if (wanted == -2) {  // HarmoniaFHD.exe 0x14006baf0, written out in MAIN
        wanted = stage && stage->variable(12013) != 0 ? 100002 : 100006;
    } else if (wanted < 0) {
        const auto set = [this](int variable) { return stage && stage->variable(variable) != 0; };
        wanted = set(12004) && set(12005) ? 100037 : set(12003) ? 100026 : 100017;
    }
    if ((music.busy() ? music.id() : 0) == wanted) return;
    script.stopMusic(8, true);
    engine_.titleMenu().playMusic();
}

}  // namespace nyan::luca

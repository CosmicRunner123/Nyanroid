// Kanon.exe's title: the game's name is swept in from above and the entries appear after it; two pages of them, "extras" being the
// second one. Every address here is Kanon.exe's.

#include <array>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

// Pictures.
constexpr int kArrows = 60031;      // to the other page and back
constexpr int kGround = 60032;
constexpr int kBand = 60033;        // under the entries
constexpr int kName = 60034;        // one for each language
constexpr int kEntries = 60035;     // the sheet
constexpr int kUnderEntries = 60038, kOverEntries = 60039;
constexpr int kMusic = 100012;

constexpr int kNameX = 240, kNameY = 90;
constexpr int kEntriesY = 534;
constexpr int kEntryHeight = 86;    // and on the sheet: plain, under the cursor, pressed below each other
constexpr int kEntryCount = 7;      // five, and the two extras

// By language: Japanese, English, Chinese. 0x140573320 (places), 0x1405733d0, 0x140573480, 0x140573530 (cuts).
struct EntryPlace {
    int x, cutX, width;
};
constexpr std::array<std::array<EntryPlace, kEntryCount>, 3> kPlaces = {{
    {{{158, 0, 212}, {370, 212, 212}, {582, 424, 214}, {796, 638, 182}, {978, 820, 144}, {434, 964, 198}, {632, 1162, 214}}},
    {{{164, 0, 184}, {348, 184, 166}, {514, 350, 230}, {744, 580, 226}, {970, 806, 152}, {430, 958, 234}, {664, 1192, 188}}},
    {{{164, 0, 184}, {348, 184, 166}, {514, 350, 230}, {744, 580, 226}, {970, 806, 152}, {430, 958, 234}, {664, 1192, 188}}},
}};

constexpr float kEntriesRise = 60.0f;  // units: 0x1404a5788
constexpr float kArrowsRise = 30.0f;   // 0x1404a5738

class KanonTitleLook final : public TitleLook {
public:
    using TitleLook::TitleLook;

    // In 0x14031d6a0.
    void listFiles(FileList& files) override {
        files.add(FileKind::Music, kMusic);
        for (const int id : {kBand, kEntries, kGround, kName, kUnderEntries, kOverEntries, kArrows}) files.add(FileKind::Images, id);
    }

    // In 0x14031fac0.
    void reset() override {
        entriesRise_ = arrowsRise_ = false;
        entriesTime_ = arrowsTime_ = 0.0f;
    }

    // In 0x14031fcb0. First the entries, then the arrows.
    void beforeFibers() override {
        const double units = engine_.clock->units();
        if (entriesRise_) {
            entriesTime_ = static_cast<float>(static_cast<double>(entriesTime_) + units);
            if (entriesTime_ > kEntriesRise) {
                entriesTime_ = 0.0f;
                entriesRise_ = false;
                arrowsRise_ = true;
            }
        }
        if (arrowsRise_) {
            arrowsTime_ = static_cast<float>(static_cast<double>(arrowsTime_) + units);
            if (arrowsTime_ > kArrowsRise) {
                arrowsTime_ = 0.0f;
                arrowsRise_ = false;
            }
        }
    }

    // In 0x1403223b0.
    void draw() override {
        applyLanguage();
        title_.back.draw();
        if (title_.itemsShown) {
            if (band_) band_->draw(255);
            if (underEntries_) underEntries_->draw(255);
            if (!title_.list.pages.empty()) title_.list.draw(255);
        }
        title_.front.draw();  // nothing is ever put into it
        // (Two more fades follow, white and black, +0x5c30 and +0x5cc0, which nothing ever starts.)
    }

    // 0x14031ee30.
    void applyLanguage() override {
        const auto& places = kPlaces[static_cast<size_t>(engine_.language)];
        for (size_t i = 0; i < entries_.size(); ++i) {
            ItemSelect::Item& item = *entries_[i];
            const EntryPlace& at = places[i];
            item.placeX.put(static_cast<float>(at.x));
            item.placeY.put(static_cast<float>(kEntriesY));
            item.x = static_cast<float>(at.x);
            item.y = static_cast<float>(kEntriesY);
            item.width = static_cast<float>(at.width);
            item.height = static_cast<float>(kEntryHeight);
            float cutY = 0.0f;
            for (Image* look : {item.normal, item.over, item.pressed}) {
                if (look) look->setSource(static_cast<float>(at.cutX), cutY, static_cast<float>(at.width), static_cast<float>(kEntryHeight));
                cutY += static_cast<float>(kEntryHeight);
            }
        }
    }

    int music() override { return kMusic; }

    // Until MAIN's "rising" is over nothing else happens. In 0x14031fdc0.
    void opened() override {
        if (!title_.firstTime) {
            TitleLook::opened();
            return;
        }
        title_.shown = true;
        while (title_.startEffect().startedWithParents()) yield();
        title_.itemsShown = true;
        entriesRise_ = true;
        do yield();
        while (entriesRise_);
    }

    void layOut() override;  // 0x14031d770, with the list of the entries from 0x14031c270
    void appear(StartEffect& effect) override;

    // In 0x14031fdc0.
    void leaveForScenario() override {
        Fader<int>& white = engine_.app().whiteOver();
        white.put(255);
        white.rise(60);
        engine_.sound->music().stop(58);
        for (;;) {
            white.look(engine_.motion, engine_.motionRules);
            if (!white.busy()) break;
            yield();
        }
    }
    int startColour() const override { return kWhite; }

private:
    void addArrows();
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawArrow(ItemSelect::Item& button);

    std::vector<ItemSelect::Item*> entries_;  // +0x5d80
    PicturePointer<Image> band_;              // +0x5b08
    PicturePointer<Image> underEntries_;      // +0x5b40
    PicturePointer<Image> overEntries_;       // +0x5b78
    float entriesTime_ = 0.0f;                // +0x112e0
    bool entriesRise_ = false;                // +0x112e4
    float arrowsTime_ = 0.0f;                 // +0x112e8
    bool arrowsRise_ = false;                 // +0x112ec
};

void KanonTitleLook::layOut() {
    ItemSelect& list = title_.list;
    Image* ground = title_.back.open(kGround);
    if (ground) {
        title_.ground = title_.back.track(*ground);
        ground->show();
    }
    for (int8_t language = 0; language < 3; ++language) {
        Image* name = title_.back.open(kName);
        if (!name) continue;
        name->setPlace(kNameX, kNameY);
        name->onlyLanguage = language;
        name->show();
    }
    const auto open = [this](int id, int x, int y) {
        PicturePointer<Image> pointer;
        if (Image* picture = title_.menuPictures.open(id)) {
            picture->setPlace(x, y);
            picture->show(title_.firstTime ? 60 : 0);
            pointer = title_.menuPictures.track(*picture);
        }
        return pointer;
    };
    band_ = open(kBand, 240, 660);
    underEntries_ = open(kUnderEntries, 0, kEntriesY);
    const Image* sheet = title_.menuPictures.open(kEntries);
    overEntries_ = open(kOverEntries, 0, kEntriesY);

    entries_.clear();
    const auto entry = [&](ItemSelect::Page& page, Task* task, int value, std::u16string text = {}) {
        const EntryPlace& at = kPlaces[0][entries_.size()];
        const auto cut = [&at](int row) {
            return ItemCut{static_cast<int16_t>(at.cutX), static_cast<int16_t>(row * kEntryHeight), static_cast<int16_t>(at.width), kEntryHeight};
        };
        entries_.push_back(&add(page, sheet, {task, value, std::move(text), at.x, kEntriesY, cut(0), cut(1), cut(2)}));
    };
    ItemSelect::Page& first = list.addPage();
    entry(first, &engine_.script(), 0, firstScript());
    entry(first, &engine_.saveLoad(), 1);
    entry(first, &engine_.optionsMenu(), 0);
    entry(first, &engine_.manual(), 1);
    entry(first, &engine_.exit(), 0);
    ItemSelect::Page& extras = list.addPage();
    entry(extras, &engine_.cgGallery(), 0);
    entry(extras, &engine_.music(), 0);

    list.cursorTurnsPages = true;
    for (const auto& page : list.pages) page->layout.wrapX = 0;
    list.pageWidth = title_.width;
    addArrows();
    list.hoverOnly = 1;

    const bool row = list.pages.front()->runsAcross();
    for (ItemSelect::Item* item : entries_) {
        if (!row) {
            // 0x140324260. (The entries do stand in a row, so this never happens.)
            item->onPrepareDraw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) {
                if (!entriesRise_ || !(entriesTime_ <= kEntriesRise)) return;
                const int alpha = static_cast<int>(entriesTime_ * 255.0f / kEntriesRise);
                one.alpha.put(alpha);
                one.greyAlpha.put(alpha / 2);
            };
        }
        item->draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
    }
    // 0x1403240b0: the glow begins anew on the page that has come.
    list.onTurned = [&list](ItemSelect::Page&, ItemSelect::Page&) {
        for (const auto& page : list.pages) page->cursor.fresh = true;
    };
    list.afterDraw = [this](ItemSelect&) {  // 0x140324070
        if (overEntries_) overEntries_->draw(255);
    };
    applyLanguage();
    list.goTo(title_.place);
    list.enter();
}

void KanonTitleLook::addArrows() {
    ItemSelect& list = title_.list;
    const Image* arrows = title_.back.open(kArrows);
    std::vector<ItemSelect::ItemSource> sources(2);
    for (size_t i = 0; i < sources.size(); ++i) {
        ItemSelect::ItemSource& source = sources[i];
        const int16_t cutX = i == 0 ? 0 : 100;
        source.used = true;
        source.x = i == 0 ? 334 : 1122;
        source.y = kEntriesY;
        source.normal = arrows;
        source.normalCut = {cutX, 0, 100, 86};
        source.overCut = {cutX, 86, 100, 86};
        source.value = source.value2 = kUnset;
    }
    list.setTurnButtons(sources);
    for (ItemSelect::Item& button : list.turnButtons) {
        button.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) { drawArrow(one); };
        button.circle = {};
        // Whole numbers, whatever the button is.
        button.touchX = static_cast<float>(static_cast<int>(button.x));
        button.touchY = static_cast<float>(static_cast<int>(button.y));
        button.touchW = static_cast<float>(static_cast<int>(button.width));
        button.touchH = static_cast<float>(static_cast<int>(button.height));
    }
}

// 0x140324110.
void KanonTitleLook::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const auto strength = [&] { return (item.usable ? item.alpha : item.greyAlpha).now(engine_) * item.page->drawnAlpha / 255; };
    if (item.index != cursor.item) {
        if (item.normal) item.normal->drawPlain(strength());
        return;
    }
    const int alpha = strength();
    const int glow = title_.list.glow(cursor);
    if (item.pressed) item.pressed->drawPlain(glow * alpha / 255);
    if (item.over) item.over->drawPlain(strength());
}

// 0x140324320.
void KanonTitleLook::drawArrow(ItemSelect::Item& button) {
    int alpha = 255;
    if (arrowsRise_ && arrowsTime_ <= kArrowsRise) alpha = static_cast<int>(arrowsTime_ * 255.0f / kArrowsRise);
    if (title_.list.pagesSlide() || entriesRise_) return;
    Image* look = button.touched || underFinger(button) ? button.over : button.normal;
    if (look) look->draw(alpha);
}

// 0x14031f200.
void KanonTitleLook::appear(StartEffect& effect) {
    ImageList& pictures = effect.pictures;
    if (title_.firstTime) {
        if (Image* ground = pictures.open(kGround)) ground->show();
    }
    // Under it the title is made ready.
    Image* cover = pictures.open(engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack);
    if (cover) cover->show();
    colourFadesOff();
    if (title_.firstTime) {
        Image* white = pictures.open(kWhite);
        if (white) white->show(90);
        while (fading(white)) yield();
        std::swap(cover, white);
        if (white && white->visible) {
            if (white->leavesAtEnd) {
                white->drop();
            } else {
                white->hide();
            }
        }
    }
    effect.stage = 1;
    do yield();
    while (effect.stage == 1);
    if (title_.firstTime) {
        Image* first = nullptr;
        for (int8_t language = 0; language < 3; ++language) {
            Image* name = pictures.open(kName);
            if (language == 0) first = name;
            if (!name) continue;
            name->setPlace(kNameX, kNameY);
            name->onlyLanguage = language;
            name->show(90, 11);
        }
        while (fading(first)) yield();
    }
    if (cover) cover->fadeOut(90);
    while (fading(cover)) yield();
    pictures.unlink();
    effect.done = true;
}

}  // namespace

std::unique_ptr<TitleLook> kanonTitleLook(TitleMenu& title) { return std::make_unique<KanonTitleLook>(title); }

}  // namespace nyan::luca

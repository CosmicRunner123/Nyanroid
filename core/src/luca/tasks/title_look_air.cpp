// AIR.exe's title: its picture goes with the story, and the first time a part has been reached the old one gives way to the new.
// Instead of music there is a sound without an end. Two pages of entries. Every address here is AIR.exe's.

#include <algorithm>
#include <array>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/scenario_select.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

constexpr int kArrows = 60046;
constexpr int kEntries = 60047;                                  // the sheet
constexpr std::array<int, 4> kGrounds{60048, 60049, 60050, 60051};  // by the progress: 0x14049d980
constexpr int kSound = 200014;  // it goes on and on, in the second channel of the effects

// The script's marks of what has been reached, and how many of the title's changes the player has seen.
constexpr std::array<int32_t, 3> kFirstPart{12073, 12074, 12075};
constexpr int32_t kSecondPart = 12076, kThirdPart = 12077, kChangesSeen = 14001;

constexpr int kEntryCount = 7;  // five, and the two extras
constexpr int kEntryY = 540, kEntryHeight = 70;
constexpr int kFirstOfExtras = 5;
// By the progress, the last two alike: 0x14056d000 (places), 0x14056d0b0, 0x14056d160, 0x14056d210 (cuts: plain, the
// glow, under the cursor, below each other). Only the first entry has another text on it.
constexpr std::array<std::array<int, kEntryCount>, 3> kEntryX = {{
    {{152, 412, 574, 798, 1016, 446, 680}},
    {{110, 450, 612, 836, 1054, 446, 680}},
    {{138, 424, 586, 810, 1028, 446, 680}},
}};
struct Cut {
    int x, width;
};
constexpr std::array<Cut, 3> kFirstEntry = {{{0, 240}, {240, 320}, {560, 255}}};
constexpr std::array<Cut, kEntryCount> kOtherEntries = {{{0, 0}, {826, 142}, {968, 204}, {1172, 198}, {1370, 114}, {1484, 214}, {1698, 156}}};
constexpr std::array<int, 3> kRightArrowX{1148, 1186, 1160};
constexpr int kLeftArrowX = 362;
constexpr int16_t kArrowWidth = 66, kArrowHeight = 70;

constexpr float kEntriesRise = 60.0f;   // units: 0x14049d0cc
constexpr float kArrowsRise = 30.0f;    // 0x14049d080
constexpr float kLeastOpening = 30.0f;  // before that no input ends it

class AirTitleLook : public TitleLook {
public:
    using TitleLook::TitleLook;

    // In 0x14031e3f0.
    void listFiles(FileList& files) override {
        for (int id = kArrows; id <= kGrounds.back(); ++id) files.add(FileKind::Images, id);
        files.add(FileKind::Effects, kSound);
    }

    // In 0x14031ff00.
    void reset() override {
        entriesRise_ = arrowsRise_ = entriesThere_ = false;
        entriesTime_ = arrowsTime_ = 0.0f;
    }

    // In 0x1403200f0.
    void beforeFibers() override {
        const double units = engine_.clock->units();
        if (entriesRise_) {
            entriesTime_ = static_cast<float>(static_cast<double>(entriesTime_) + units);
            if (entriesTime_ > kEntriesRise) {
                entriesTime_ = 0.0f;
                entriesRise_ = false;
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

    // In 0x140322840.
    void draw() override {
        title_.back.draw();
        if (title_.itemsShown && !title_.list.pages.empty()) title_.list.draw(255);
        title_.front.draw();  // nothing is ever put into it
    }

    int music() override { return kSound; }
    int musicAfterPages() override { return 0; }  // 0x1403237e0
    bool playsItself(int track) override;

    void beginning() override { changes_ = changesNow(); }
    void layOut() override;  // 0x14031e4b0
    void laidOut() override {
        if (!changes_) entriesThere_ = true;  // 0x14031f630 with 0
    }
    void opened() override {
        TitleLook::opened();
        if (changes_) showEntries();
    }
    void appear(StartEffect& effect) override;

    void pageOpened(const Task& page) override {
        if (&page == &engine_.cgGallery() || &page == &engine_.music() || &page == &engine_.scenarioSelect()) engine_.sound->effect(1).stop(58);
    }
    // In 0x140320200. (Its first entry leads to ScenarioSelect: the title itself starts no script.)
    void leaveForScenario() override {
        Fader<int>& black = engine_.app().blackOver();
        black.put(255);
        black.rise(60);
        engine_.sound->effect(1).stop(58);
        engine_.sound->music().stop(58);
        for (;;) {
            black.look(engine_.motion, engine_.motionRules);
            if (!black.busy()) break;
            yield();
        }
    }

protected:
    // 0x140323250: 0 to 3.
    virtual int progress() const;
    // 0x140323310: the player hasn't seen the title change to what it is now.
    virtual bool changesNow() const;

private:
    void showEntries();
    void addArrows(int state);
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawArrow(ItemSelect::Item& button);

    bool changes_ = false;
    float entriesTime_ = 0.0f;   // +0x10a04
    bool entriesRise_ = false;   // +0x10a08
    float arrowsTime_ = 0.0f;    // +0x10a0c
    bool arrowsRise_ = false;    // +0x10a10
    bool entriesThere_ = false;  // +0x10a11
};

int AirTitleLook::progress() const {
    if (variable(kThirdPart) != 0) return 3;
    if (variable(kSecondPart) != 0) return 2;
    return std::ranges::all_of(kFirstPart, [this](int32_t number) { return variable(number) != 0; }) ? 1 : 0;
}

bool AirTitleLook::changesNow() const {
    const int32_t seen = variable(kChangesSeen);
    if (std::ranges::all_of(kFirstPart, [this](int32_t number) { return variable(number) != 0; }) && seen < 1) return true;
    if (variable(kSecondPart) != 0 && seen < 2) return true;
    return variable(kThirdPart) != 0 && seen < 3;
}

// The part of 0x1403238a0 behind the look into the table of tracks. The record of the music gets the number, too.
bool AirTitleLook::playsItself(int track) {
    if (track == 0 || (track >= 100000 && track < 101000)) return false;
    SoundPlayer& sound = *engine_.sound;
    engine_.scriptSounds().playMusic(track, 2, 1.0f);
    if (sound.effect(0).busy()) sound.effect(0).fadeOut(8);
    if (sound.music().busy()) sound.music().fadeOut(8);
    sound.effect(1).play({.id = track, .mode = 2, .volume = 1.0f});
    return true;
}

void AirTitleLook::layOut() {
    ItemSelect& list = title_.list;
    if (Image* ground = title_.back.open(kGrounds[static_cast<size_t>(progress())])) {
        title_.ground = title_.back.track(*ground);
        ground->show();
    }
    const Image* sheet = title_.menuPictures.open(kEntries);
    const int state = std::min(progress(), 2);
    int number = 0;
    const auto entry = [&](ItemSelect::Page& page, Task* task, int value) {
        const Cut cut = number == 0 ? kFirstEntry[static_cast<size_t>(state)] : kOtherEntries[static_cast<size_t>(number)];
        const auto look = [&cut](int row) {
            return ItemCut{static_cast<int16_t>(cut.x), static_cast<int16_t>(row * kEntryHeight), static_cast<int16_t>(cut.width), kEntryHeight};
        };
        add(page, sheet, {task, value, {}, kEntryX[static_cast<size_t>(state)][static_cast<size_t>(number)], kEntryY, look(0), look(1), look(2)});
        ++number;
    };
    ItemSelect::Page& first = list.addPage();
    entry(first, &engine_.scenarioSelect(), 0);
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
    addArrows(state);
    list.hoverOnly = 1;
    for (const auto& page : list.pages) page->glowPeriod = 0.0f;  // it doesn't come and go

    const bool row = list.pages.front()->runsAcross();
    for (const auto& page : list.pages) {
        for (ItemSelect::Item& item : page->items) {
            if (!row) {
                // 0x140325d40. (The entries do stand in a row, so this never happens.)
                item.onPrepareDraw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) {
                    int alpha = 255;
                    if (entriesRise_ && entriesTime_ <= kEntriesRise) alpha = static_cast<int>(entriesTime_ * 255.0f / kEntriesRise);
                    one.alpha.put(alpha);
                    one.greyAlpha.put(alpha / 2);
                };
            }
            item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
        }
    }
    // 0x140325be0: the glow begins anew on the page that has come.
    list.onTurned = [&list](ItemSelect::Page&, ItemSelect::Page&) {
        for (const auto& page : list.pages) page->cursor.fresh = true;
    };
    list.goTo(title_.place);
    list.enter();
}

void AirTitleLook::addArrows(int state) {
    ItemSelect& list = title_.list;
    const Image* arrows = title_.back.open(kArrows);
    std::vector<ItemSelect::ItemSource> sources(2);
    for (size_t i = 0; i < sources.size(); ++i) {
        ItemSelect::ItemSource& source = sources[i];
        const int16_t cutX = i == 0 ? 0 : kArrowWidth;
        source.used = true;
        source.x = i == 0 ? kLeftArrowX : kRightArrowX[static_cast<size_t>(state)];
        source.y = kEntryY;
        source.normal = arrows;
        source.normalCut = {cutX, 0, kArrowWidth, kArrowHeight};
        source.overCut = {cutX, kArrowHeight, kArrowWidth, kArrowHeight};
        source.value = source.value2 = kUnset;
    }
    list.setTurnButtons(sources);
    for (ItemSelect::Item& button : list.turnButtons) {
        button.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor&) { drawArrow(one); };
        button.circle = {};
        button.touchX = static_cast<float>(static_cast<int>(button.x));
        button.touchY = static_cast<float>(static_cast<int>(button.y));
        button.touchW = static_cast<float>(static_cast<int>(button.width));
        button.touchH = static_cast<float>(static_cast<int>(button.height));
    }
}

// 0x140325c40.
void AirTitleLook::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    if (!entriesThere_) return;
    const auto strength = [&] { return (item.usable ? item.alpha : item.greyAlpha).now(engine_) * item.page->drawnAlpha / 255; };
    if (item.index != cursor.item) {
        if (item.normal) item.normal->drawPlain(strength());
        return;
    }
    if (item.pressed) item.pressed->drawPlain(strength());
    const int glow = title_.list.glow(cursor);
    if (item.over) item.over->drawPlain(glow * strength() / 255);
}

// 0x140325e00.
void AirTitleLook::drawArrow(ItemSelect::Item& button) {
    int alpha = 255;
    if (arrowsRise_ && arrowsTime_ <= kArrowsRise) alpha = static_cast<int>(arrowsTime_ * 255.0f / kArrowsRise);
    if (title_.list.pagesSlide() || entriesRise_ || !entriesThere_) return;
    Image* look = button.touched || underFinger(button) ? button.over : button.normal;
    if (look) look->draw(alpha);
}

// 0x14031f630 with anything above 0: the entries wait until the picture has changed.
void AirTitleLook::showEntries() {
    while (title_.startEffect().startedWithParents()) yield();
    entriesThere_ = true;
    if (title_.step != 0) return;
    entriesRise_ = true;
    do yield();
    while (entriesRise_);
    arrowsRise_ = true;
    do yield();
    while (arrowsRise_);
}

// 0x14031f880.
void AirTitleLook::appear(StartEffect& effect) {
    ImageList& pictures = effect.pictures;
    Image* old = nullptr;
    const bool changes = changesNow();
    if (changes) {
        engine_.script().setVariable(kChangesSeen, variable(kChangesSeen) + 1);
        old = pictures.open(kGrounds[static_cast<size_t>(std::max(progress() - 1, 0))]);
        if (old) {
            old->show();
            old->alpha.delay = 60.0f;
            old->fadeOut(120, 10);
        }
    }
    Image* cover = pictures.open(engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack);
    if (cover) cover->show();
    colourFadesOff();
    effect.stage = 1;
    do yield();
    while (effect.stage == 1);

    if (cover) cover->fadeOut(60);
    Input& input = *engine_.input;
    float time = 0.0f;
    while (fading(cover)) {
        time = static_cast<float>(static_cast<double>(time) + engine_.clock->units());
        if (time > kLeastOpening && (input.keys.isPressed(bit(Key::Decide) | bit(Key::Cancel) | bit(Key::X)) || input.pointers.tapped())) {
            input.keys.use(input.keys.held);
            input.pointers.use();
            break;
        }
        yield();
    }
    if (changes) {
        while (fading(old)) yield();
        engine_.saveDataMan().writeSystemData(false);
    }
    pictures.unlink();
    effect.done = true;
}

}  // namespace

std::unique_ptr<TitleLook> airTitleLook(TitleMenu& title) { return std::make_unique<AirTitleLook>(title); }

}  // namespace nyan::luca

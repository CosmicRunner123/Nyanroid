// KOUSAI_TOSHI.exe's title: a film with the game's name over it, and a strip at the bottom with two lists of entries, one below the
// other, which the last entry of each moves through the strip. Every address here is KOUSAI_TOSHI.exe's.

#include <algorithm>
#include <array>
#include <memory>

#include "../siglus_parts.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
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

constexpr int kFilm = 713;  // moving
constexpr int kStrip = 60264, kName = 60258;
constexpr int kCursor = 60257;  // the sheet of the marks at both ends of an entry: two rows, left and right
constexpr int kMask = 60282;    // of the entries: the strip's edges
constexpr int kMusic = 100020;
constexpr int32_t kChaptersOpen = 12004;  // the script's variable

// The strip: 0x140372300.
constexpr int kStripY = 870, kStripHeight = 94;
constexpr int kEntriesY = 888;
constexpr int kSecondBelow = 114;  // the second list stands so much lower, and both move by it
constexpr double kMoveLasts = 16.0;  // units: 0x140514a9c

// The entries in the order of their numbers, which are also what their pages are started with. 0x140372300.
struct Place {
    int x, plain, over;
};
constexpr int kFirstCount = 7;
constexpr std::array<Place, 10> kEntries = {{{88, 60289, 60291},
                                             {320, 60276, 60278},
                                             {528, 60265, 60267},
                                             {840, 60286, 60288},
                                             {1136, 60279, 60281},
                                             {1432, 60270, 60272},
                                             {1704, 60268, 60269},
                                             {520, 60273, 60275},
                                             {912, 60283, 60285},
                                             {1216, 60261, 60263}}};
constexpr int kToSecond = 5, kBack = 9;
// The marks: 0x140374460.
constexpr std::array<int, 10> kLeftMark = {72, 305, 513, 827, 1126, 1417, 1692, 506, 902, 1206};
constexpr std::array<int, 10> kRightMark = {269, 477, 789, 1091, 1382, 1657, 1839, 788, 1101, 1390};
constexpr int kMarkFrames = 13;
constexpr double kMarkSpeed = 33.0;  // in a second: 0x1405147e8

constexpr int kAlpha = 255, kGreyAlpha = 80;
constexpr int kSoundBack = 2, kSoundDecide = 4, kSoundBegin = 14;  // as the other exes number them; the last is its own
constexpr int kLeastOpening = 30;  // turns before an input ends it
constexpr int kSlideWait = 120;    // frames at the most

class KousaiTitleLook final : public TitleLook {
public:
    explicit KousaiTitleLook(TitleMenu& title) : TitleLook(title) { title.second = std::make_unique<ItemSelect>(title.engine()); }

    // 0x140372120. (It doesn't ask for two of the pictures it opens, and for the marks an entry of an older title had.)
    void listFiles(FileList& files) override {
        files.add(FileKind::Music, kMusic);
        for (const int id : {kFilm, kStrip, kName, kCursor, kMask}) files.add(FileKind::Images, id);
        for (const Place& entry : kEntries) {
            files.add(FileKind::Images, entry.plain);
            files.add(FileKind::Images, entry.over);
        }
    }

    int music() override { return kMusic; }

    // In 0x1403751e0.
    void beforeFibers() override { moveLists(); }

    // 0x1403787f0. (Two more fades follow, +0x6ca0 and +0x6d28, which nothing ever starts.)
    void draw() override {
        title_.back.draw();
        if (title_.itemsShown && listsShow()) {
            if (!title_.list.pages.empty()) title_.list.draw(255);
            if (!title_.second->pages.empty()) title_.second->draw(255);
        }
        title_.front.draw();  // nothing is ever put into it
    }

    void keepPlace() override { title_.used().saveWhere(places_[static_cast<size_t>(title_.listNumber)]); }
    // 0x140378f90.
    void forgetPlace() override {
        title_.firstTime = true;
        for (std::vector<ItemSelect::Where>& list : places_) {
            for (ItemSelect::Where& place : list) place.page = place.item = 0;
        }
    }
    // 0x140379000, 0x140379360: of both lists. (The number of the used one isn't saved.)
    void writePlace(SaveWriter& out) override {
        for (ItemSelect* list : {&title_.list, title_.second.get()}) {
            out.u8(static_cast<uint32_t>(list->page));
            out.u8(static_cast<uint32_t>(list->pages.empty() ? -1 : list->cursorItem()));
        }
    }
    void readPlace(SaveReader& in) override {
        for (std::vector<ItemSelect::Where>& list : places_) {
            const int page = in.i8();
            const int item = in.i8();
            if (page < 0) continue;  // (the exe writes in front of its list)
            if (static_cast<size_t>(page) >= list.size()) list.resize(static_cast<size_t>(page) + 1);
            list[static_cast<size_t>(page)].page = page;
            list[static_cast<size_t>(page)].item = item;
        }
    }

    void opened() override {
        TitleLook::opened();
        markOf_ = title_.used().choice().value;
        markSince_ = engine_.clock->now();
    }
    void layOut() override;
    void appear(StartEffect& effect) override;

    void effectRuns() override {
        for (ItemSelect* list : {&title_.list, title_.second.get()}) {
            list->begins = true;
            if (ItemSelect::Page* page = list->pageAt(list->page)) page->cursor.since = engine_.clock->counter() - static_cast<double>(-list->glowLead);
        }
    }

    bool leavesFor(const ItemSelect::Choice& choice) override {
        keepPlace();
        return choice.task != nullptr;
    }
    void makeRoom(const ItemSelect::Choice& choice) override {
        if (choice.task == &engine_.script()) whiten();
        title_.standAside();
    }
    void leaveForScenario() override {}  // done in makeRoom(): the title is still seen behind it
    void pageSlidesIn(FiberTask& page) override;

private:
    bool listsShow() const;
    void moveLists();
    void whiten();
    void addEntry(ItemSelect::Page& page, int number, Task* task);
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawMasked(Image& image) const;

    std::array<std::vector<ItemSelect::Where>, 2> places_;  // +0x3a60
    int moves_ = -1;         // +0xe88: 1 to the second list, 0 back, -1 not
    float moved_ = 0.0f;     // +0xe8c: units
    PicturePointer<Image> mask_, cursor_;  // +0x4700, +0x4738
    int markOf_ = 0;         // +0x4770: the entry with the marks
    double markSince_ = 0.0;  // +0x4778: FrameClock::now()
};

// As CARTAGRA.exe's.
bool KousaiTitleLook::listsShow() const {
    if (title_.startedWithParents()) {
        if (title_.usesPhases && title_.phase() == Task::Phase::Open) return true;
        if (!title_.usesPhases || title_.phase() == Task::Phase::Run) return true;
    }
    return title_.drawingRender();
}

void KousaiTitleLook::moveLists() {
    if (moves_ < 0) return;
    ItemSelect& first = title_.list;
    ItemSelect& second = *title_.second;
    const bool mouse = engine_.input->device == Device::Mouse;
    const auto cursorTo = [](ItemSelect& list, int item) {
        if (ItemSelect::Page* page = list.pageAt(list.page); page && (item < 0 || page->count > 0)) {
            page->cursor.item = item;
            list.last.item = -1;
        }
    };
    const int y = static_cast<int>(moves_ == 0 ? moved_ * 114.0f * 0.0625f - 114.0f : moved_ * -114.0f * 0.0625f);
    first.x = second.x = 0;
    first.y = second.y = y;
    if (moved_ == 0.0f) {
        if (mouse) cursorTo(moves_ == 0 ? first : second, -1);
        else if (moves_ != 0) cursorTo(second, 0);
    }
    if (moved_ >= static_cast<float>(kMoveLasts)) {
        ItemSelect& from = moves_ == 0 ? second : first;
        ItemSelect& to = moves_ == 0 ? first : second;
        title_.listNumber = moves_;
        moved_ = 0.0f;
        moves_ = -1;
        from.stop();
        to.start();
        return;
    }
    moved_ = std::min(static_cast<float>(moved_ + engine_.motion.step), static_cast<float>(kMoveLasts));
}

// In 0x140372300, with 0x1403707e0.
void KousaiTitleLook::addEntry(ItemSelect::Page& page, int number, Task* task) {
    const Place& at = kEntries[static_cast<size_t>(number)];
    Image* const plain = title_.menuPictures.open(at.plain);
    Image* const over = title_.menuPictures.open(at.over);
    // They stand on a canvas as big as the screen; the list puts them by their own corner.
    if (plain) plain->textures[0].dropMargins(true);
    if (over) over->textures[0].dropMargins(false);
    const auto whole = [](const Image* image) {
        return image ? ItemCut{0, 0, static_cast<int16_t>(image->canvasWidth()), static_cast<int16_t>(image->canvasHeight())} : ItemCut{};
    };
    ItemSelect::Item& item = page.add(at.x, kEntriesY, plain, whole(plain), over, whole(over), cursor_.get());
    item.choice.task = task;
    item.choice.value = number;
    item.choice.value2 = kUnset;
    item.choice.text[0] = number == 0 ? firstScript() : std::u16string();
    item.choice.text[1].clear();
    item.sound = item.soundAfter = 0;
    item.touchX = 0.0f, item.touchY = -10.0f;
    item.touchW = static_cast<float>(static_cast<int>(item.width));
    item.touchH = static_cast<float>(static_cast<int>(item.height) + 16);
    item.circle = {};
    item.draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
}

void KousaiTitleLook::layOut() {
    ItemSelect& first = title_.list;
    ItemSelect& second = *title_.second;
    if (Image* film = title_.back.open(kFilm)) {
        title_.ground = title_.back.track(*film);
        film->show();
    }
    if (Image* strip = title_.back.open(kStrip)) strip->show();
    if (Image* cursor = title_.menuPictures.open(kCursor)) cursor_ = title_.menuPictures.track(*cursor);
    if (Image* mask = title_.menuPictures.open(kMask)) mask_ = title_.menuPictures.track(*mask);
    if (Image* name = title_.back.open(kName)) name->show();

    const ItemSelect::Box strip{0, kStripY, title_.width, kStripHeight};
    const auto fade = [](ItemSelect::Item& item, bool usable) {
        item.usable = usable;
        item.alpha.put(kAlpha);
        item.greyAlpha.put(kGreyAlpha);
    };
    {
        ItemSelect::Page& page = first.addPage();
        const std::array<Task*, kFirstCount> tasks = {&engine_.script(), &engine_.saveLoad(), &engine_.chapterSelect(), &engine_.optionsMenu(),
                                                      &engine_.manual(), nullptr, &engine_.exit()};
        for (int i = 0; i < kFirstCount; ++i) addEntry(page, i, tasks[static_cast<size_t>(i)]);
        page.items[kToSecond].onDecided = [this](ItemSelect::Item&) { moves_ = 1; };  // 0x14037ca20
        // 0x14037c9d0.
        page.playSound = [this](ItemSelect::Item& item, int sound) {
            engine_.sound->playSystem(item.index == 0 && sound == kSoundDecide ? kSoundBegin : sound);
        };
        first.cut = strip;
        fade(page.items[2], variable(kChaptersOpen) != 0);
    }
    {
        ItemSelect::Page& page = second.addPage();
        addEntry(page, 7, &engine_.cgGallery());
        addEntry(page, 8, &engine_.music());
        addEntry(page, kBack, nullptr);
        ItemSelect::Item& back = page.items.back();
        back.mayDecide = [this](ItemSelect::Item&) {  // 0x14037c940
            engine_.sound->playSystem(kSoundBack);
            return true;
        };
        back.onDecided = [this](ItemSelect::Item&) { moves_ = 0; };  // 0x14037c900
        page.takesOver = [this, &second](ItemSelect::Page&) {        // 0x14037c840
            if (!engine_.input->keys.isPressed(bit(Key::Cancel)) && !engine_.input->mouse.right.clicked()) return false;
            engine_.sound->playSystem(kSoundBack);
            moves_ = 0;
            second.stop();
            return true;
        };
        page.layout.x = 0;
        page.layout.y = kSecondBelow;
        page.place(false);
        second.cut = strip;
        // The gallery opens with the first picture that has been seen (0x140022940).
        const CgGallery& table = engine_.galleryTable();
        const CGGallery& gallery = engine_.cgGallery();
        int all = 0, unseen = 0;
        for (int i = 0; i < static_cast<int>(table.pages.size()); ++i) {
            all += CGGallery::picturesOfPage(table, i);
            unseen += gallery.unseenOfPage(i);
        }
        fade(page.items[0], unseen != all);
    }
    for (size_t i = 0; i < places_.size(); ++i) {
        ItemSelect& list = i == 0 ? first : second;
        list.flags = ItemSelect::kNoTurning;
        std::vector<ItemSelect::Where> places = places_[i];
        list.restoreWhere(places);
        for (const std::unique_ptr<ItemSelect::Page>& page : list.pages) page->glowPeriod = 0.0f;
        list.enter();
    }
}

void KousaiTitleLook::drawMasked(Image& image) const {
    image.mask = mask_.get();
    image.maskIndex = 0;
    image.maskKind = static_cast<int16_t>(MaskKind::Below);
    image.maskIsTask = false;
    image.draw(255);
}

// 0x140374460.
void KousaiTitleLook::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    const auto strength = [&] {  // 0x140095a50
        const int own = (item.usable ? item.alpha : item.greyAlpha).now(engine_);
        return item.page ? own * item.page->drawnAlpha / 0xff * item.page->strength.now(engine_) / 0xff : own;
    };
    if (item.normal) {
        item.normal->setColor(std::min(strength(), 0xff), 255, 255, 255);
        drawMasked(*item.normal);
    }
    if (item.index == cursor.item) {
        if (item.over && strength() == 0xff) {
            item.over->setColor(std::min(title_.used().glow(cursor), 0xff), 255, 255, 255);
            drawMasked(*item.over);
        }
        const double now = engine_.clock->now();
        if (const int chosen = title_.used().choice().value; markOf_ != chosen) {
            markOf_ = chosen;
            markSince_ = now;
        }
        const auto number = static_cast<size_t>(std::clamp(item.choice.value, 0, static_cast<int>(kEntries.size()) - 1));
        const int frame = std::min(static_cast<int>((now - markSince_) * kMarkSpeed / 1000.0), kMarkFrames - 1);
        if (Image* mark = item.pressed) {
            siglus::showCell(*mark, frame, kMarkFrames, 2);
            mark->setPlace(kLeftMark[number], static_cast<int>(item.y) - 10);
            drawMasked(*mark);
            siglus::showCell(*mark, frame + kMarkFrames, kMarkFrames, 2);
            mark->setPlace(kRightMark[number] - 8, static_cast<int>(item.y) - 10);
            drawMasked(*mark);
        }
    }
    item.alpha.put(kAlpha);
    item.greyAlpha.put(kGreyAlpha);
}

// In 0x140375450 (0x1403775df to 0x1403777f0): white comes over the title, the screen takes it over, and it stays a moment.
void KousaiTitleLook::whiten() {
    Fader<int>& white = engine_.app().whiteOver();
    white.put(255);
    white.rise(120);
    engine_.sound->music().stop(118);
    for (;;) {
        white.look(engine_.motion, engine_.motionRules);
        if (!white.busy()) break;
        yield();
    }
    engine_.screen().showPicture(kWhite, 30);
    Fader<int> waits;
    waits.put(255);
    waits.rise(60);
    for (;;) {
        waits.look(engine_.motion, engine_.motionRules);
        if (!waits.busy()) break;
        yield();
    }
}

// In 0x140375450 (0x140377d0d): as soon as the page has come to rest over the title, its picture is made again. The exe does this
// for the pages with a slide screen of their own.
void KousaiTitleLook::pageSlidesIn(FiberTask& page) {
    const Task* const task = dynamic_cast<const Task*>(&page);
    if (task != &engine_.chapterSelect() && task != &engine_.optionsMenu() && task != &engine_.manual() && task != &engine_.cgGallery() &&
        task != &engine_.music())
        return;
    const auto slides = [&page] {
        for (const ObjectLink* part = page.parts.first; part; part = part->next()) {
            if (const auto* screen = dynamic_cast<const SlideScreen*>(part)) return screen->state != SlideScreen::Resting;
        }
        return false;
    };
    int left = kSlideWait;
    for (; !slides() && left > 0; --left) yield();
    for (; slides() && left > 0; --left) yield();
    title_.retakePicture(false);
}

// 0x140374a60.
void KousaiTitleLook::appear(StartEffect& effect) {
    ImageList& pictures = effect.pictures;
    const int colour = engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack;
    Image* veil = pictures.open(colour);
    if (veil) {
        veil->show();
        veil->fadeOut(60);
    }
    Image* cover = pictures.open(colour);
    if (cover) cover->show();
    colourFadesOff();
    effect.stage = 1;
    do yield();
    while (effect.stage == 1);
    if (cover) cover->fadeOut(60);
    Input& input = *engine_.input;
    for (int turns = 1; fading(veil); ++turns) {
        if (turns > kLeastOpening &&
            (input.keys.isPressed(bit(Key::Decide)) || input.keys.isPressed(Action::NextWholeMessage) || input.pointers.tapped())) {
            input.keys.use(input.keys.held);
            input.pointers.use();
            break;
        }
        yield();
    }
    pictures.unlink();
    effect.done = true;
}

}  // namespace

std::unique_ptr<TitleLook> kousaiTitleLook(TitleMenu& title) { return std::make_unique<KousaiTitleLook>(title); }

}  // namespace nyan::luca

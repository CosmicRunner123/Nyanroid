// CARTAGRA.exe's title: three looks by how far the story has been read, two pages of entries that fade into each other (the
// last entry of each page leads to the other one), a text before the first title, and drifting specks over the background.
// Every address here is CARTAGRA.exe's.
//
// cStartEffect's own parts (CARTAGRA.exe's is far larger than the others') are members here, with their offsets in it.
//
// NOT PORTED, each named again where it belongs, for nothing in the game reaches them:
//  - 0x140392120, an entry's fade while the pages slide: only for entries that stand below each other. 0x140385a20 puts them at
//    fixed places, each page's in one row.
//  - the half of 0x140387b70 for an entry with a text on it: 0x140385a20 gives them pictures only.

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/ending_list.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/movies.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/tasks/title_specks.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

namespace {

// The script's marks of what has been read: 0x14038e2b0.
constexpr int32_t kFirstRead = 12003, kSecondRead = 12004, kThirdRead = 12005;

// Pictures, by the state (0 to 2) where there are three.
constexpr int kIntro1 = 60001, kIntro2 = 60002;  // StartEffect's
constexpr int kArrows = 60031;                   // opened, never shown
constexpr std::array<int, 3> kGrounds{60032, 60035, 60037};
constexpr std::array<int, 2> kGroundParts{60033, 60034};  // only in state 0, with the ground
constexpr std::array<int, 3> kShades{60038, 60039, 60040};
constexpr int kName = 60042, kNameOthers = 60043;    // state 0: the game's name, Japanese and the other languages
constexpr int kName2 = 60044, kName2Others = 60045;  // state 2
constexpr std::array<int, 3> kSheets{60046, 60048, 60049};
constexpr int kState1Picture = 164;  // listed in state 1 in place of the intro's
constexpr int kSpeck = 63888;
constexpr std::array<int, 3> kMusic{100017, 100026, 100037};
constexpr std::array<int, 3> kMusicDelay{900, 500, 700};  // ms, when the title opens again: in 0x14038aaa0

constexpr int kNameX = 360, kNameY = 130, kNameOthersX = 321, kNameOthersY = 292;

// The entries: 0x140385a20. On the sheet the three looks of one stand side by side.
constexpr int kEntriesY = 843;
constexpr int16_t kCutHeight = 82;
constexpr int16_t kOverCutX = 380, kPressedCutX = 760;
constexpr int kEntryHeight = 96, kEntryHeightSmall = 70;  // the latter on a screen 1280 wide
constexpr int kTouchInset = 20;                           // what reacts is so much lower at the top and at the bottom
struct EntryPlace {
    int x;
    int16_t cutY, width;
};
constexpr std::array<EntryPlace, 6> kFirstPage = {{{227, 0, 205}, {454, 82, 190}, {668, 164, 280}, {971, 246, 270}, {1268, 738, 239}, {1532, 902, 164}}};
constexpr std::array<EntryPlace, 5> kExtras = {{{296, 328, 274}, {606, 410, 211}, {853, 492, 240}, {1128, 574, 280}, {1443, 820, 180}}};
constexpr size_t kToExtras = 4;         // of the first page
constexpr int kMoviesRow = 6, kMoviesRowOthers = 8;  // rows of the sheet: Japanese, the other languages

constexpr int kTurnOut = 20, kTurnIn = 60;  // frames a page fades out and the other one in
constexpr int kWaitAfter = 0x20;
constexpr int kSpecksFall = 34;             // frames
constexpr int kSoundBack = 2, kSoundDecide = 4, kSoundDecideHere = 12;

// 0x140387b70.
constexpr double kPressedRise = 15.0;   // 0x140518200: units from the cursor's arrival
constexpr double kDecidedFall = 30.0;   // 0x140518238
constexpr double kDecidedGrow = 35.0;   // 0x140518248

// The script a new game begins with: only the exe has its name.
constexpr uint64_t kFirstScript = 0x14050e850;

// StartEffect: 0x140388a40.
// The notice before the first title, in the three languages (UTF-8): only the exe has it. Named in 0x140388730.
constexpr std::array<uint64_t, kMostLanguages> kNotice{0x140508630, 0x14050e760, 0x14050e860};
constexpr int kNoticeLines = 16;
constexpr int kNoticeSpacing = 40;                        // between its lines
constexpr int kNoticeSize = 44, kNoticeSizeEnglish = 40;  // of its letters, and the system font of that size
constexpr std::array<int, 3> kMusicDelayFirst{1900, 1500, 1700};  // ms, by the state
constexpr int kCoverFalls = 120;       // frames
constexpr float kGroundStays = 120.0f; // frames the ground's copy stays before it goes, in as many
constexpr int kGroundFalls = 120;
constexpr float kNoticeWaits = 120.0f; // frames before the notice rises, in as many
constexpr int kNoticeRises = 120;
constexpr double kNoticeStays = 720.0;   // 0x140518368: units; Decide, Cancel or a tap end it
constexpr int kNoticeFalls = 60, kNoticeFallsSkipped = 30;
constexpr float kIntroStays = 60.0f;     // frames after the notice before the picture under it goes
constexpr int kIntroFalls = 120;
constexpr double kUsableAfter = 190.0;        // 0x1405182d8: units from the cover's fall until the title can be used
constexpr double kUsableAfterIntro = 60.0;    // 0x140518278: the same behind the notice
constexpr double kEntriesAfterIntro = 90.0;   // 0x1405182a0: and until its entries are there

void setScale(Image& image, float s, float centreX, float centreY) {
    // What 0x14017edd0 writes, without its look at what is drawn of it (0x1401dca60): the exe has this written out.
    Zoom& scale = image.scale;
    scale.breath = scale.swingX = scale.swingY = 0.0f;
    scale.x0 = scale.y0 = scale.x1 = scale.y1 = 0.0f;
    scale.time = scale.limit = 0.0f;
    scale.from = scale.to = scale.now = {s, s, centreX, centreY};
    scale.elapsed = scale.frames = 0.0f;
    scale.used = true;
    scale.thereAndBack = false;
    scale.keep = 0;
}

class CartagraTitleLook final : public TitleLook {
public:
    explicit CartagraTitleLook(TitleMenu& title)
        : TitleLook(title),
          middle_(title.engine()),
          speckPicture_(title.engine()),
          random_(static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count())),
          speckRandom_(random_.next()),
          under_(title.engine()),
          intro_(title.engine()),
          introOver_(title.engine()),
          introRender_(title.engine()),
          noticeRender_(title.engine()),
          notice_(title.engine()) {
        speckPicture_.noAutoLink = true;
    }

    // 0x140385850. (Two voices may follow, as in the others.)
    void listFiles(FileList& files) override {
        const int now = state();
        const auto pictures = [&files](std::initializer_list<int> ids) {
            for (const int id : ids) files.add(FileKind::Images, id);
        };
        if (now == 0) {
            pictures({kIntro1, kIntro2, kArrows, kGrounds[0], kName, kNameOthers, kGroundParts[0], kGroundParts[1], kSheets[0], kShades[0]});
        } else if (now == 1) {
            pictures({kState1Picture, kArrows, kGrounds[1], kName2, kName2Others, kSheets[1], kShades[1]});
        } else {
            pictures({kArrows, kGrounds[2], kName2, kName2Others, kSheets[2], kShades[2]});
        }
        files.add(FileKind::Music, kMusic[static_cast<size_t>(now)]);
    }

    // In 0x14038aaa0: the specks are made here, none of them in use, and slot 26 (0x14038de10) lets go of them.
    void mainBegins() override { specks_ = std::make_unique<TitleSpecks>(); }
    void ended() override { specks_.reset(); }

    // In 0x14038d680.
    void draw() override {
        title_.back.draw();
        if (state() != 1 && !title_.startEffect().startedWithParents() && !title_.drawingRender()) {
            drawSpecks();
        }
        middle_.draw();
        if (title_.itemsShown && listShows() && !title_.list.pages.empty()) title_.list.draw(255);
        title_.front.draw();  // nothing is ever put into it
        // (Two more fades follow, +0x6730 and +0x67b8, which nothing ever starts.)
    }

    // In 0x14038d5b0.
    void prepareDraw() override {
        if (!specks_) return;
        // fitted: the exe asks for the picture only when it lays the title out (0x140385a20), and nothing was found that takes
        // it if its file comes later; the specks would be missing until a page has been opened.
        if (!speckPicture_.hasPicture() && speckPicture_.picture != 0) speckPicture_.open(kSpeck);
        specks_->step(speckFrame());
    }

    int music() override { return kMusic[static_cast<size_t>(state())]; }  // also 0x14038e6e0
    // In 0x14038aaa0. The first time StartEffect starts it.
    void startMusic() override {
        if (!title_.firstTime) title_.playTrack(music(), kMusicDelay[static_cast<size_t>(state())]);
    }

    // The places of both pages: +0x3408.
    void keepPlace() override { title_.list.saveWhere(places_); }
    // 0x14038dee0.
    void forgetPlace() override {
        for (ItemSelect::Where& place : places_) place.page = place.item = 0;
    }
    // In 0x14038dfe0. (The exe writes into the list as it is; a save can only name a page that has been kept.)
    void setPlace(int page, int item) override {
        if (page < 0) return;
        if (static_cast<size_t>(page) >= places_.size()) places_.resize(static_cast<size_t>(page) + 1);
        places_[static_cast<size_t>(page)].page = page;
        places_[static_cast<size_t>(page)].item = item;
    }

    void layOut() override;  // 0x140385a20

    // StartEffect lets the title be used by itself, after a time (see appear()): MAIN (0x14038aaa0) doesn't tell it, as the
    // others do, that the title has been laid out.
    void coverReady() override {}
    void effectStarts(StartEffect&) override { introHasSpecks_ = title_.firstTime; }  // in 0x1403889c0
    void appear(StartEffect& effect) override;         // 0x140388a40
    void prepareEffect(StartEffect& effect) override;  // 0x14038a3c0
    void drawEffect(StartEffect& effect) override;     // 0x14038a6c0
    void effectEnds(StartEffect& effect) override { effectDown(effect); }

    // In 0x14038aaa0: while StartEffect is past the covered screen the list is held by its second word of flags, before that
    // it begins anew in every frame.
    void effectRuns() override {
        StartEffect& effect = title_.startEffect();
        if (effect.startedWithParents() && effect.stage > 1) {
            title_.list.flags2 = 1;
        } else {
            title_.list.flags2 = 0;
            title_.list.begins = true;
        }
    }
    void effectIsOver() override { title_.list.flags2 = 0; }

    // In 0x14038aaa0 (0x14038b06a to 0x14038b230): the specks go before the picture of the title is taken, unless a new game
    // begins, the other page is asked for or the program ends.
    void deciding() override {
        if (specks_ && pageHidesSpecks(title_.list)) specks_->fadeOut(kSpecksFall, engine_.motion, engine_.motionRules);
    }

    // In 0x14038aaa0. For the scenario nothing is kept: the music goes in 120 frames, and black comes over everything in
    // 150. (The exe also hides the mouse's cursor here.) Else the picture is kept one frame after it was drawn.
    void makeRoom(const ItemSelect::Choice& choice) override {
        if (choice.task != &engine_.script()) {
            title_.standAside(true);
            return;
        }
        engine_.sound->music().stop(120);
        Fader<int>& black = engine_.app().blackOver();
        black.put(255);
        black.rise(150);
        for (;;) {
            black.look(engine_.motion, engine_.motionRules);
            if (!black.busy()) break;
            yield();
        }
    }
    // The rest is done in makeRoom(). What the movies have left of the white falls once more, as long as the last time.
    void leaveForScenario() override { engine_.app().whiteUnderMenus().fall(-1, engine_.motionRules); }
    int startColour() const override { return kBlack; }

private:
    // 0x14038e2b0.
    int state() const {
        if (variable(kSecondRead) != 0 && variable(kThirdRead) != 0) return 2;
        return variable(kFirstRead) != 0 ? 1 : 0;
    }
    bool listShows() const;
    static bool pageHidesSpecks(const ItemSelect& list);
    void playSystem(int id);
    int strength(ItemSelect::Item& item);
    void drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor);
    void drawSpecks();
    TitleSpeck::Frame speckFrame() {
        return {engine_.clock->now(), engine_.clock->units(), engine_.width, engine_.height, &speckRandom_};
    }
    static PicturePointer<Image> openIn(ImageList& in, int id) {
        Image* picture = in.open(id);
        return picture ? in.track(*picture) : PicturePointer<Image>{};
    }
    void drawNotice(const StartEffect& effect);
    bool goOn() const;
    void effectDown(StartEffect& effect);

    ImageList middle_;                          // +0x3680: between the background and the entries
    std::array<PicturePointer<Image>, 3> name_;  // +0x4188: by language
    PicturePointer<Image> arrows_;               // +0x40a8
    PicturePointer<Image> sheet_;                // +0x40e0
    PicturePointer<Image> shade_;                // +0x17000
    std::array<PicturePointer<Image>, 2> groundParts_;  // +0x6650, +0x6688 (+0x6618 is the ground once more)
    std::vector<ItemSelect::Where> places_;      // +0x3408
    Fader<int> rowsFade_;                        // +0x6978: of the entries that leave the title, while the pages change
    Fader<int> fade6868_;                        // +0x6868: 255 when the title is laid out; nothing was found that reads it

    std::unique_ptr<TitleSpecks> specks_;  // +0x197c8
    Image speckPicture_;                   // +0x176d0
    RandomGenerator random_;               // +0x15f8c
    RandomGenerator speckRandom_;          // 0x1418993e0, which the exe's snow (cSnow) uses, too

    // ---- StartEffect's: offsets in it. Its list +0xf60 is StartEffect::pictures, over everything.
    ImageList under_;                   // +0xd08
    ImageList intro_, introOver_;       // +0x11b8, +0x1410: state 1 only: the picture behind the notice and the notice
    RenderPicture introRender_;         // +0x1898: the two and the specks between them, which go as one
    Fader<int> introFade_;              // +0x3b68: how strong that is; 0 = it isn't used
    RenderPicture noticeRender_;        // +0x4440: the notice's letters, white on black: the mask of noticePicture_
    Text notice_;                       // +0x3c78
    Language noticeLanguage_{};         // +0x4438: the one it was drawn in
    std::array<std::u16string, kMostLanguages> noticeTexts_;  // +0x3bf0
    bool introHasSpecks_ = false;       // +0x3b65
    PicturePointer<Image> groundCopy_, introPicture_, noticePicture_;  // +0x1710, +0x1748, +0x1780
};

// The entries are drawn while the title opens or runs, and into the picture that stands in for it. (Above 99 a task's +0xd50
// would hide them. Everything that writes it for a task that isn't a message window or a choice writes 0: the constructor
// 0x1401bae20, START 0x1401bb180, slot 29 0x1401bb310 and the title's own START 0x14038a830. So it hides nothing.)
bool CartagraTitleLook::listShows() const {
    if (title_.startedWithParents()) {
        if (title_.usesPhases && title_.phase() == Task::Phase::Open) return true;
        if (!title_.usesPhases || title_.phase() == Task::Phase::Run) return true;
    }
    return title_.drawingRender();
}

// Loading, the options and the manual, and everything on the second page.
bool CartagraTitleLook::pageHidesSpecks(const ItemSelect& list) {
    if (list.page >= 0 && static_cast<size_t>(list.page) < list.pages.size()) {
        const ItemSelect::Page& page = *list.pages[static_cast<size_t>(list.page)];
        if (page.cursor.item >= 1 && page.cursor.item <= 3 && page.cursor.item < page.count) return true;
    }
    return list.page > 0;
}

// 0x1400f4ec0.
void CartagraTitleLook::playSystem(int id) { engine_.sound->playSystem(id); }

// 0x1400b4b90.
int CartagraTitleLook::strength(ItemSelect::Item& item) {
    const int own = (item.usable ? item.alpha : item.greyAlpha).now(engine_);
    if (!item.page) return own;
    const int inPage = own * item.page->drawnAlpha / 0xff;
    return item.page->strength.now(engine_) * inPage / 0xff;
}

void CartagraTitleLook::layOut() {
    ItemSelect& list = title_.list;
    const size_t now = static_cast<size_t>(state());
    const auto open = openIn;

    title_.ground = open(title_.back, kGrounds[now]);
    if (title_.ground) title_.ground->show();
    if (now != 1) {
        // The game's name: its own picture in Japanese, one for the two other languages.
        const int first = now == 0 ? kName : kName2, others = now == 0 ? kNameOthers : kName2Others;
        for (int8_t language = 0; language < 3; ++language) {
            PicturePointer<Image>& name = name_[static_cast<size_t>(language)];
            name = open(middle_, language == 0 ? first : others);
            if (!name) continue;
            name->show();
            name->onlyLanguage = language;
        }
    }
    shade_ = open(middle_, kShades[now]);
    sheet_ = open(title_.menuPictures, kSheets[now]);
    arrows_ = open(title_.menuPictures, kArrows);
    if (name_[0]) name_[0]->setPlace(kNameX, kNameY);
    for (size_t language = 1; language < 3; ++language) {
        if (name_[language]) name_[language]->setPlace(kNameOthersX, kNameOthersY);
    }
    // (A picture at +0x4268 is put at 560, 985 and shown; nothing ever opens one there.)

    rowsFade_.put(255);
    const int height = title_.width == 1280 ? kEntryHeightSmall : kEntryHeight;
    const LucaExe exe = identifyExe(*engine_.exe);
    if (!exe.knownBuild || exe.game != LucaGame::Cartagra) fail("Luca System: the title's first script isn't known in this build of the exe");

    std::vector<ItemSelect::Item*> entries;
    const Image* sheet = sheet_.get();
    const auto entry = [&](ItemSelect::Page& page, const EntryPlace& at, Task* task, int value, int voice = 0, std::u16string text = {}) {
        const auto cut = [&at](int16_t x) { return ItemCut{x, at.cutY, at.width, kCutHeight}; };
        ItemSelect::Item& item = add(page, sheet, {task, value, std::move(text), at.x, kEntriesY, cut(0), cut(kOverCutX), cut(kPressedCutX)});
        item.soundAfter = voice;  // a menu voice says what has been chosen
        item.circle = {};
        item.touchX = static_cast<float>(static_cast<int>(item.x));
        item.touchY = static_cast<float>(static_cast<int>(item.y) + kTouchInset);
        item.touchW = static_cast<float>(static_cast<int>(item.width));
        item.touchH = static_cast<float>(static_cast<int>(item.height) - 2 * kTouchInset);
        item.height = static_cast<float>(height);
        entries.push_back(&item);
        return &item;
    };
    // 0x1403926c0.
    const auto pageSound = [this](ItemSelect::Item&, int sound) {
        engine_.sound->system().play({.id = sound == kSoundDecide ? kSoundDecideHere : sound, .mode = -1, .volume = 1.0f});
    };

    ItemSelect::Page& first = list.addPage();
    entry(first, kFirstPage[0], &engine_.script(), 0, 3, utf8ToUtf16(engine_.exe->string(kFirstScript)));
    entry(first, kFirstPage[1], &engine_.saveLoad(), 1, 11);
    entry(first, kFirstPage[2], &engine_.optionsMenu(), 0, 7);
    entry(first, kFirstPage[3], &engine_.manual(), 1);
    ItemSelect::Item* toExtras = entry(first, kFirstPage[kToExtras], &engine_.manual(), 1);
    entry(first, kFirstPage[5], &engine_.exit(), 0);
    first.playSound = pageSound;
    ItemSelect::Page& extras = list.addPage();
    entry(extras, kExtras[0], &engine_.cgGallery(), 0);
    entry(extras, kExtras[1], &engine_.music(), 0);
    entry(extras, kExtras[2], &engine_.movies(), 0);
    entry(extras, kExtras[3], &engine_.endingList(), 0);
    ItemSelect::Item* back = entry(extras, kExtras[4], &engine_.endingList(), 0);
    extras.playSound = pageSound;

    // The entries that leave the title fade with rowsFade_ (item +0x52c).
    for (ItemSelect::Item& item : first.items) {
        if (&item != toExtras) item.choice.more[1] = 1;
    }
    // To the extras: 0x140392600, 0x1403925a0. What the entry stands for is never started, for the list begins anew.
    toExtras->mayDecide = [this](ItemSelect::Item&) {
        playSystem(kSoundDecide);
        rowsFade_.glide(0, kTurnOut);
        return true;
    };
    toExtras->onDecided = [&list](ItemSelect::Item&) {
        list.turnByNumber(1, false);
        list.start();
    };
    // And back: 0x140392510, 0x1403924b0; with the key to cancel or the right button of the mouse 0x1403922a0.
    back->mayDecide = [this](ItemSelect::Item&) {
        playSystem(kSoundBack);
        return true;
    };
    back->waitAfter = back->waitAfterTouch = 0;
    back->onDecided = [&list](ItemSelect::Item&) {
        list.turnByNumber(-1, false);
        list.start();
    };
    // 0x1403923b0.
    list.onTurn = [this](ItemSelect::Page&, ItemSelect::Page& to) {
        if (to.index == 0) rowsFade_.put(255);
        for (ItemSelect::Item& item : to.items) {
            if (item.over) item.over->color.fill(0xffffffff);
        }
    };
    // 0x140392340.
    list.onTurned = [&list](ItemSelect::Page& from, ItemSelect::Page&) {
        if (from.index != 1 || list.pages.size() < 2 || list.pages[1]->count <= 0) return;
        list.pages[1]->cursor.item = 0;
        list.last.item = -1;
    };
    extras.takesOver = [this, &list](ItemSelect::Page&) {
        if (!engine_.input->keys.isPressed(bit(Key::Cancel)) && !engine_.input->mouse.right.clicked()) return false;
        playSystem(kSoundBack);
        list.turnByNumber(-1, false);
        return true;
    };

    list.flags = ItemSelect::kNoTurning;
    list.pageWidth = title_.width;
    list.turnStyle = 2;
    list.turnFrames = kTurnOut;
    list.turnInFrames = kTurnIn;
    list.hoverOnly = 1;
    for (ItemSelect::Item* item : entries) {
        item->draw = [this](ItemSelect::Item& one, ItemSelect::Cursor& cursor) { drawEntry(one, cursor); };
    }
    std::vector<ItemSelect::Where> places = places_;
    list.restoreWhere(places);
    list.waitAfter = list.waitAfterTouch = kWaitAfter;
    list.enter();

    if (now == 0) {
        // (The exe opens the ground a second time first, +0x6618.)
        for (size_t i = 0; i < groundParts_.size(); ++i) groundParts_[i] = open(title_.back, kGroundParts[i]);
    }
    speckPicture_.open(kSpeck);
    if (specks_) specks_->place(speckFrame(), random_);
    fade6868_.put(255);
}

// 0x140387b70, without the half for an entry with a text (see the head of the file).
void CartagraTitleLook::drawEntry(ItemSelect::Item& item, ItemSelect::Cursor& cursor) {
    ItemSelect& list = title_.list;
    Image* const normal = item.normal;
    Image* const over = item.over;
    Image* const pressed = item.pressed;
    if (!normal || !over || !pressed) return;  // (the exe has all three)
    const auto white = [](Image& image, int alpha) { image.setColor(alpha, 255, 255, 255); };
    const auto clear = [](Image& image) { image.color.fill(0x00ffffff); };

    if (item.choice.task == &engine_.movies()) {
        // Its row of the sheet is the language's.
        const float y = static_cast<float>(kCutHeight * (static_cast<int>(engine_.language) == 0 ? kMoviesRow : kMoviesRowOthers));
        pressed->sourceY = over->sourceY = normal->sourceY = y;
    }
    int rows = 255;
    if (item.choice.more[1] != 0) {
        rowsFade_.look(engine_.motion, engine_.motionRules);
        rows = rowsFade_.value();
    }
    const bool under = item.index == cursor.item;
    const bool waits = list.running || list.inCallback;
    const double sinceMoved = engine_.clock->counter() - cursor.moved;
    if (waits && sinceMoved < kPressedRise) {
        // The cursor has just come: its light rises.
        white(*pressed, static_cast<int>(static_cast<double>(strength(item)) * sinceMoved / kPressedRise));
        white(*normal, rows);
    } else if (list.decided == ItemSelect::kNothing) {
        white(*normal, rows);
        setScale(*normal, 1.0f, 0.0f, 0.0f);
        if (!list.pagesSlide()) {
            if (waits && under) {
                pressed->color.fill(0xffffffff);
                setScale(*pressed, 1.0f, 0.0f, 0.0f);
            } else {
                clear(*pressed);
            }
        }
    } else {
        white(*normal, rows);
        if (!under) {
            setScale(*over, 1.0f, 0.0f, 0.0f);
            white(*over, strength(item));
        } else {
            // The one that was decided grows and goes.
            const double since = engine_.clock->counter() - cursor.decidedAt;
            const double left = 255.0 - (static_cast<double>(strength(item)) * ((since * 255.0) / kDecidedFall)) / 255.0;
            if (0.0 < left) {
                white(*over, static_cast<int>(left));
                white(*pressed, static_cast<int>(left));
                const float size = static_cast<float>(since / kDecidedGrow + 1.0);
                const float middleY = static_cast<float>(static_cast<int>(pressed->height) / 2);
                const float middleX = static_cast<float>(static_cast<int>(pressed->width) / 2);
                setScale(*over, size, middleX, middleY);
            } else {
                setScale(*over, 1.0f, 0.0f, 0.0f);
                clear(*over);
                clear(*pressed);
            }
        }
    }

    normal->draw(strength(item));
    if (title_.startedWithParents() && under) {
        over->draw(strength(item));
        pressed->draw(list.decided == ItemSelect::kNothing ? list.glow(cursor) * strength(item) / 0xff : strength(item));
    }
}

void CartagraTitleLook::drawSpecks() {
    if (!specks_) return;
    speckPicture_.prepare();
    specks_->draw(*engine_.canvas, speckPicture_.params, engine_.clock->now(), engine_.motion, engine_.motionRules);
}

// ---- StartEffect

// Decide and what else leads to the next message, or a tap.
bool CartagraTitleLook::goOn() const {
    const Input& input = *engine_.input;
    return input.keys.isPressed(Action::GoOn) || input.keys.isPressed(Action::NextWholeMessage) || input.pointers.tapped();
}

// In 0x140388a40, and again in 0x14038a3c0 when the language has changed: the notice in the middle of a black picture.
void CartagraTitleLook::drawNotice(const StartEffect& effect) {
    const int language = static_cast<int>(engine_.language);
    const bool english = language == 1;
    noticeRender_.begin();
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(effect.width), static_cast<float>(effect.height), 0xff000000, kModeNormal);
    notice_.create(effect.width, kNoticeLines, 0);
    notice_.lineSpacing = kNoticeSpacing;
    notice_.size = notice_.baseSize = english ? kNoticeSizeEnglish : kNoticeSize;
    const FontStore& fonts = *engine_.fonts;
    const TextFont* font = language == 2 ? fonts.systemFont(kNoticeSize, true) : nullptr;
    notice_.font = font ? font : fonts.systemFont(english ? kNoticeSizeEnglish : kNoticeSize);
    notice_.centred = true;
    notice_.setRawText(noticeTexts_[static_cast<size_t>(languageWithText(noticeTexts_, language))], -1);
    notice_.x = 0;
    notice_.y = (effect.height - notice_.textHeight()) / 2;
    notice_.draw(255);
    noticeRender_.end();
    noticeLanguage_ = engine_.language;
}

// The first time the notice stands over a picture (state 1: both with specks between them) before the title is seen; else only
// the colour that covers the screen goes, and the title's ground slower than that. The exe's number for the developers at the
// end (0x14038e980) is left out.
void CartagraTitleLook::appear(StartEffect& effect) {
    const int now = state();
    const bool first = title_.firstTime;
    FrameClock& clock = *engine_.clock;
    PicturePointer<Image> cover = openIn(effect.pictures, engine_.screen().coveringPicture() == kWhite ? kWhite : kBlack);
    if (cover) cover->show();
    introFade_.put(0);
    if (noticeTexts_[0].empty()) {  // 0x140388730
        for (size_t i = 0; i < kNotice.size(); ++i) noticeTexts_[i] = utf8ToUtf16(engine_.exe->string(kNotice[i]));
    }
    drawNotice(effect);

    groundCopy_.reset(), introPicture_.reset(), noticePicture_.reset();
    const bool alone = now == 1 && first;  // the notice and its picture are drawn into introRender_, over the ground's copy
    groundCopy_ = openIn(under_, now == 0 ? kGrounds[0] : now == 1 ? kState1Picture : kGrounds[2]);
    if (first) {
        introPicture_ = openIn(alone ? intro_ : under_, kIntro1);
        noticePicture_ = openIn(alone ? introOver_ : effect.pictures, kIntro2);
        if (noticePicture_) {
            noticePicture_->maskRender = &noticeRender_;
            noticePicture_->maskIndex = 0;
            noticePicture_->maskKind = static_cast<int16_t>(MaskKind::Fixed);
            noticePicture_->maskIsTask = false;
        }
        if (alone) introFade_.put(255);
    } else if (groundCopy_) {
        groundCopy_->show();
        groundCopy_->alpha.delay = kGroundStays;
        groundCopy_->fadeOut(kGroundFalls);
    }
    clock.countNextAsOne();
    colourFadesOff();
    effect.stage = 1;
    if (cover) cover->fadeOut(kCoverFalls);

    if (first) {
        if (groundCopy_) groundCopy_->show();
        if (introPicture_) introPicture_->show();
        if (noticePicture_) {
            noticePicture_->alpha.delay = kNoticeWaits;
            noticePicture_->show(kNoticeRises);
        }
        // The first key makes the notice stand there at once, the next one ends it.
        bool skipped = false;
        for (const double from = clock.counter(); clock.counter() - from < kNoticeStays; yield()) {
            if (!goOn()) continue;
            if (!fading(noticePicture_.get())) {
                skipped = true;
                break;
            }
            noticePicture_->alpha.look(engine_.motion, engine_.motionRules);
            noticePicture_->alpha.finish();
        }
        title_.playTrack(music(), kMusicDelayFirst[static_cast<size_t>(state())]);
        if (noticePicture_) noticePicture_->fadeOut(skipped ? kNoticeFallsSkipped : kNoticeFalls);
        introFade_.look(engine_.motion, engine_.motionRules);
        if (introFade_.value() != 0) {
            introFade_.delay = kIntroStays;
            introFade_.fall(kIntroFalls, engine_.motionRules);
            for (;; yield()) {
                introFade_.look(engine_.motion, engine_.motionRules);
                if (!introFade_.busy()) break;
            }
            if (specks_) specks_->fall(1, engine_.motionRules);
        } else {
            if (introPicture_) {
                introPicture_->alpha.delay = kIntroStays;
                introPicture_->fadeOut(kIntroFalls);
            }
            while (fading(introPicture_.get())) yield();
        }
        if (groundCopy_) groundCopy_->fadeOut(kGroundFalls);
    }

    if (engine_.options && engine_.options->snapPointer == 2 && !title_.list.pages.empty()) title_.list.pages[0]->putMouseOnCursor(false);
    const double from = clock.counter();
    while (fading(groundCopy_.get()) || fading(cover.get())) {
        // Usable before all of it is gone; a key then ends the rest.
        const double since = clock.counter() - from;
        if (since > (first ? kUsableAfterIntro : kUsableAfter)) {
            effect.done = true;
            if (effect.stage == 1 && (!first || since >= kEntriesAfterIntro)) effect.stage = 2;
            if (goOn()) {
                engine_.input->keys.use(engine_.input->keys.held);
                engine_.input->pointers.use();
                break;
            }
        }
        yield();
    }
    effect.done = true;
    effectDown(effect);
}

// Slot 3.
void CartagraTitleLook::prepareEffect(StartEffect& effect) {
    // (Again also when the device has lost its pictures.)
    if (engine_.language != noticeLanguage_ || (noticePicture_ && !noticeRender_.filled())) drawNotice(effect);
    introFade_.look(engine_.motion, engine_.motionRules);
    if (introFade_.value() != 0) {
        introRender_.begin();
        intro_.draw();
        if (introHasSpecks_) drawSpecks();
        introOver_.draw();
        introRender_.end();
    }
    introFade_.stepOwn(engine_.motion, engine_.motionRules);
}

// Slot 18.
void CartagraTitleLook::drawEffect(StartEffect& effect) {
    under_.draw();
    introFade_.look(engine_.motion, engine_.motionRules);
    if (const int strong = introFade_.value(); strong != 0) {
        introRender_.drawPlain(strong);
    } else if (state() != 1) {
        drawSpecks();
    }
    effect.pictures.draw();
}

// 0x14038a7b0: at the end of MAIN and as its slot 25.
void CartagraTitleLook::effectDown(StartEffect& effect) {
    under_.unlink();
    effect.pictures.unlink();
    intro_.unlink();
    introOver_.unlink();
    introRender_.release();
    noticeRender_.release();
    notice_.unlink();
}

}  // namespace

std::unique_ptr<TitleLook> cartagraTitleLook(TitleMenu& title) { return std::make_unique<CartagraTitleLook>(title); }

}  // namespace nyan::luca

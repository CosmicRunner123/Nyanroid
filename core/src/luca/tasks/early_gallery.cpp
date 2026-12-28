#include "nyan/luca/tasks/early_gallery.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/early_bgm_select.hpp"

namespace nyan::luca {

namespace {

constexpr int kThumbs = 63000;                 // [0x7693fc]: the first tab's first thumbnail
constexpr uint64_t kSelectMusic = 0x79c73c, kSelectMusicEnglish = 0x79c730;
constexpr uint64_t kClosed = 0x795570, kBack = 0x79c748;
constexpr int kNumberHeight = 0x28;
constexpr uint32_t kInk = 0xffff5a28;
constexpr int kFirstMusic = 100000;
constexpr uint64_t kMusicKeys = bits(Key::PadX, Key::W);

float real(int value) { return static_cast<float>(value); }

}  // namespace

EarlyGallery::EarlyGallery(Engine& engine) : EarlyExtra(engine), lastView_(engine), base_(engine), thumbList_(engine), scroll_(engine) {
    columns_ = kColumns;
    rows_ = kRows;
    staysOnPage_ = true;
}

void EarlyGallery::init() {
    tasks().registerTask(scroll_, "EvScroll");
    if (Task* const select = engine_.findTask("task::BGMSelect")) tasks().add(*select, "task::BGMSelect");
}

void EarlyGallery::listFiles(FileList& files) {
    for (const int picture : {0xea61, 0xea63, 0xea66, 0xea62, 0xea67, 0xea68, 60000}) files.add(FileKind::Images, picture);
    for (int i = 0; i < count(); ++i) files.add(FileKind::Images, kThumbs + i);
}

void EarlyGallery::onStart() {
    takesInput = true;
    tasks().findActive();
    below_ = height;
}

// ---- the table

int EarlyGallery::sizeOf(const CgGallery& table, int tab, int place) {
    if (tab < 0 || static_cast<size_t>(tab) >= table.pages.size()) return 0;
    const std::vector<int16_t>& places = table.pages[static_cast<size_t>(tab)].slots;
    if (place < 0 || static_cast<size_t>(place) >= places.size()) return 0;
    const int value = places[static_cast<size_t>(place)];
    if (value >= 0) return 1;
    const size_t set = static_cast<size_t>(~value);
    return set < table.sets.size() ? static_cast<int>(table.sets[set].size()) : 0;
}

int EarlyGallery::seenOf(const CgGallery& table, int tab, int place, const Seen& seen) {
    int found = 0;
    for (int i = 0, size = sizeOf(table, tab, place); i < size; ++i) {
        const int picture = galleryPicture(table, tab, place, i, seen);
        if (picture >= 0 && seen(picture)) ++found;
    }
    return found;
}

int EarlyGallery::totalOf(const CgGallery& table, int tab) {
    int sum = 0;
    for (int t = 0; t < static_cast<int>(table.pages.size()); ++t) {
        if (tab >= 0 && t != tab) continue;
        for (int i = 0; i < static_cast<int>(table.pages[static_cast<size_t>(t)].slots.size()); ++i) sum += sizeOf(table, t, i);
    }
    return sum;
}

int EarlyGallery::unseenOf(const CgGallery& table, int tab, const Seen& seen) {
    int sum = 0;
    for (int t = 0; t < static_cast<int>(table.pages.size()); ++t) {
        if (tab >= 0 && t != tab) continue;
        for (int i = 0; i < static_cast<int>(table.pages[static_cast<size_t>(t)].slots.size()); ++i) {
            sum += sizeOf(table, t, i) - seenOf(table, t, i, seen);
        }
    }
    return sum;
}

bool EarlyGallery::seen(int picture) const {
    return engine_.systemData().pictureSeen(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture)));
}

int EarlyGallery::count() const {
    const CgGallery& table = engine_.galleryTable();
    return static_cast<size_t>(tab_) < table.pages.size() ? static_cast<int>(table.pages[static_cast<size_t>(tab_)].slots.size()) : 0;
}

int EarlyGallery::placeUnderCursor() const {
    const size_t p = static_cast<size_t>(page_);
    return (row_[p] + page_ * kRows) * kColumns + column_[p];
}

int EarlyGallery::picture(int place, int number) const {
    return galleryPicture(engine_.galleryTable(), tab_, place, number, [this](int one) { return seen(one); });
}

int EarlyGallery::nextSeen(int place, int from, int step) const {
    const int size = sizeOf(engine_.galleryTable(), tab_, place);
    for (int i = from; i >= 0 && i < size; i += step) {
        const int one = picture(place, i);
        if (one >= 0 && seen(one)) return i;
    }
    return -1;
}

bool EarlyGallery::hasItem(int page, int column, int row) {
    return column >= 0 && row >= 0 && (row + page * kRows) * kColumns + column < count();
}
int EarlyGallery::total() { return totalOf(engine_.galleryTable(), -1); }
int EarlyGallery::unseen() {
    return unseenOf(engine_.galleryTable(), -1, [this](int one) { return seen(one); });
}

void EarlyGallery::writeConfig(Bytes& out) {
    out.push_back(static_cast<uint8_t>(music_ & 0xff));
    out.push_back(static_cast<uint8_t>(music_ >> 8 & 0xff));
}
void EarlyGallery::readConfig(ByteReader& in) { music_ = in.remaining() >= 2 ? static_cast<int16_t>(in.u16()) : 0; }

// ---- the page

void EarlyGallery::openPictures() {
    const auto open = [this](int id) {
        Image* image = base_.open(id);
        return image ? base_.track(*image) : PicturePointer<Image>();
    };
    for (const int id : {0xea61, 0xea63}) {
        if (Image* image = base_.open(id)) image->show(0);
    }
    leftArrow_ = open(60000);
    rightArrow_ = open(60000);
    percent_ = open(0xea67);
    openBase(base_);
    numberDigits_ = open(0xea66);
    if (numberDigits_) {
        numberDigits_->setSource(0.0f, 0.0f, 56.0f, real(kNumberHeight));
        numberDigits_->setSize(56, kNumberHeight);
    }
    seenDigits_ = open(0xea68);
    plate_ = open(0xea62);
    // (+0x160c, a cut of picture 64036, is made and never drawn.)
    viewed_ = base_.track(base_.add());
    setArrows(leftArrow_.get(), rightArrow_.get());
    for (int i = 0; i < kCells; ++i) {
        cells_.add(i, {real(i % kColumns * kStepX + 0x2c), real(i / kColumns * kStepY + 0x74), 238.0f, 138.0f});
    }
    const std::u16string music[2] = {utf8ToUtf16(engine_.exe->string(kSelectMusic)), utf8ToUtf16(engine_.exe->string(kSelectMusicEnglish))};
    for (const size_t row : {1u, 3u}) {
        GuideButtons& hints = hints_[row];
        hints.setColours(kInk, kInk);
        hints.setTextColours({0xffffffff, 0xffffffff, 0}, {0x50ff5a28, 0x50ff5a28}, {0x50ffffff, 0x50ffffff, 0});
        hints.add(0, bit(Key::PadX), {music[0], music[1], {}}, kDecideSound, -1);
        hints.add(1, bit(Key::Cancel), utf8ToUtf16(engine_.exe->string(row == 1 ? kClosed : kBack)));
    }
}

void EarlyGallery::openThumbs() {
    thumbs_.clear();
    for (int i = 0; i < count(); ++i) {
        const int id = kThumbs + i;
        for (;;) {
            Image::askForFiles(engine_, id);
            if (Image::filesReady(engine_, id)) break;
            Fiber::yield();
        }
        Image* const image = thumbList_.open(id);
        thumbs_.push_back(image ? thumbList_.track(*image) : PicturePointer<Image>());
    }
}

void EarlyGallery::cursorToThumb() {
    const size_t place = static_cast<size_t>(placeUnderCursor());
    if (place >= thumbs_.size() || !thumbs_[place]) return;
    Image& thumb = *thumbs_[place];
    engine_.input->moveCursor({static_cast<float>(static_cast<int>(thumb.placeX(true) + real(static_cast<int>(thumb.width) / 2))),
                               static_cast<float>(static_cast<int>(thumb.placeY(true) + real(static_cast<int>(thumb.height) / 2)))});
}

void EarlyGallery::keepMusic() {
    ScriptSounds& script = engine_.scriptSounds();
    SoundChannel& music = engine_.sound->music();
    if (music_ == 0 && music.busy() && !music.allFadingOut()) script.stopMusic(60, false);
    if (music_ > 0 && !engine_.systemData().musicHeard(music_ - kFirstMusic)) music_ = -1;
    if (music_ == 0) return;
    const int wanted = music_ > 0 ? music_ : EarlyBgmSelect::kTitleMusic;
    if ((music.busy() ? music.id() : 0) != wanted) script.playMusic(wanted, 2, 1.0f);
}

bool EarlyGallery::closeAsked() {
    const Input& input = *engine_.input;
    return input.keys.isPressed(kClose) || input.pointers.flicksDown() ||
           hints_[0].pressed(1) || hints_[1].pressed(1) || input.mouse.right.clicked();
}

void EarlyGallery::chooseMusic() {
    const Input& input = *engine_.input;
    if (input.keys.isPressed(bit(Key::PadX))) sound(kCloseSound);  // 0x526c33: not for the keyboard's key
    if (input.pointers.flicksUp()) sound(kCloseSound);
    auto* const select = dynamic_cast<EarlyBgmSelect*>(engine_.findTask("task::BGMSelect"));
    if (!select) return;
    select->open(music_);
    while (select->startedWithParents()) {
        lightSince_ = engine_.clock->counter() - 30.0;
        Fiber::yield();
    }
}

void EarlyGallery::main() {
    openPictures();
    engine_.clock->countNextAsOne();
    shown_ = true;
    slide_.slideIn(60);
    mover_.fader.put(real(width * page_));
    openThumbs();
    pages_ = std::max(1, (count() + kCells - 1) / kCells);
    addMarks();

    for (bool first = true, yields = false;; yields = true) {
        if (yields) Fiber::yield();
        if (slide_.step(true)) {
            if (slide_.state == SlideScreen::SlidingOut) break;
            continue;
        }
        if (first && engine_.options->snapPointer == 2) cursorToThumb();
        first = false;
        keepMusic();
        hints_[0].update(true);
        hints_[1].update(true);
        if (GuideButtons::anyBusy(engine_)) continue;
        if (closeAsked()) {
            slide_.slideOut();
            break;
        }
        if (dragStrip(true)) continue;
        const int under = hover(cells_, true, false);
        if (moveCell()) continue;
        const Input& input = *engine_.input;
        const int turned = turnAsked();
        if (turned != 0) {
            if (input.keys.isHeld(bit(turned > 0 ? Key::PageDown : Key::PageUp))) engine_.input->hideCursor();
            sound(kPageSound);
            if (turned > 0) nextPage(0, false);
            else previousPage(0, false);
        } else if (input.keys.isPressed(kMusicKeys) || hints_[0].pressed(0) || hints_[1].pressed(0) || input.pointers.flicksUp()) {
            chooseMusic();
        } else if (input.keys.isPressed(kDecide) || (under >= 0 && under < kCells && input.pointers.tapped())) {
            if (input.keys.isPressed(kDecide)) engine_.input->hideCursor();
            if (!view()) continue;
            while (slide_.step(true)) Fiber::yield();
            if (engine_.options->snapPointer == 2) cursorToThumb();
        }
    }
    sound(kCloseSound);
    while (slide_.step(true)) Fiber::yield();
}

void EarlyGallery::resetFields() {
    shown_ = false;
    lastViewFollows_ = false;
}

// ---- the viewer

bool EarlyGallery::viewMoves() {
    if (!viewed_ || !viewed_->visible) return false;
    bool moves = false;
    for (Fader<float>* const fader : {&viewed_->place[4].x, &viewed_->place[4].y}) {
        fader->look(engine_.motion, engine_.motionRules);
        moves = moves || fader->busy();
    }
    return moves;
}

void EarlyGallery::stopView() {
    if (!viewMoves()) return;
    viewed_->place[4].x.finish();
    viewed_->place[4].y.finish();
}

void EarlyGallery::captureView() {
    lastViewFollows_ = false;
    lastViewX_ = 0;
    if (engine_.images->effects) engine_.images->effects->forgetNextRender();
    lastView_.begin();
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, real(width), real(height), 0xff000000, 1);
    if (viewed_) viewed_->draw(0xff);
    lastView_.end();
    lastView_.show(0);
}

void EarlyGallery::showPicture(int picture) {
    for (;;) {
        Image::askForFiles(engine_, picture);  // with what lies below it (0x43df30(1, ..))
        if (Image::filesReady(engine_, picture)) break;
        Fiber::yield();
    }
    scroll_.end();
    scroll_.reset();
    Image& view = *viewed_;
    view.open(picture);
    const int w = static_cast<int>(view.width), h = static_cast<int>(view.height);
    view.setPlace(0, 0);
    view.setPlace2(0, below_);
    view.centreX.fill(real(w < width ? -((width - w) / 2) : 0));
    view.centreY.fill(real(h < height ? -((height - h) / 2) : 0));
    engine_.systemData().seePicture(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture)));
    scroll_.setWide(false, &view);
    scroll_.open(0);
    if (sizeOf(engine_.galleryTable(), tab_, placeUnderCursor()) > 1) {
        const bool waits = numberSign_.state == Fader<int>::Rising && numberSign_.delay != 0.0f;
        if (!waits && numberSign_.state != Fader<int>::Off) numberSign_.switchOff();
        numberSign_.put(0xff);  // (a rise of 30 frames follows that never comes: the value is set, so the fader holds it)
    }
}

void EarlyGallery::turnTo(int picture, int side) {
    sound(kPageSound);
    captureView();
    showPicture(picture);
    viewed_->show(0);
    Place& fifth = viewed_->place[4];
    fifth.put(real(side * width), 0.0f);
    fifth.x.glide(0.0f, 16);
    fifth.y.glide(0.0f, 16);
    lastViewFollows_ = true;
    lastViewX_ = -side * width;
}

bool EarlyGallery::view() {
    const int place = placeUnderCursor(), size = sizeOf(engine_.galleryTable(), tab_, place);
    number_ = 0;
    const int first = nextSeen(place, 0, 1);
    if (first >= 0) number_ = first;
    if (first < 0 || picture(place, first) < 1) {
        sound(kNoSound);
        return false;
    }
    sound(kDecideSound);
    for (int i = 0; i < size; ++i) Image::askForFiles(engine_, picture(place, i));
    for (blink_ = 0x13; blink_ > 0; --blink_) Fiber::yield();
    for (int i = 0; i < size; ++i) {
        while (!Image::filesReady(engine_, picture(place, i))) {
            Image::askForFiles(engine_, picture(place, i));
            Fiber::yield();
        }
    }
    blink_ = 4;
    showPicture(picture(place, first));
    engine_.clock->countNextAsOne();
    Fiber::yield();
    viewed_->show(0);
    captureView();
    slide_.slideDeeper(0);
    Input& input = *engine_.input;
    Pointers& pointers = input.pointers;
    while (slide_.step(true)) {
        Fiber::yield();
        pointers.use(0);
    }

    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        viewed_->prepareDraw();
        lightCursor();
        scroll_.zoomByStick = true;
        scroll_.waits = false;
        if (slide_.step(true)) {
            scroll_.waits = true;
            stopView();
            captureView();
            if (slide_.state == SlideScreen::SlidingBack) break;
            continue;
        }
        const bool moves = viewMoves();
        if (!moves && (input.keys.isPressed(kDecide) || pointers.tapped())) {
            number_ = number_ + 1;
            const int next = nextSeen(place, number_, 1);
            if (next >= 0) number_ = next;
            if (next < 0 || picture(place, next) < 1) {
                const bool waits = numberSign_.state == Fader<int>::Rising && numberSign_.delay != 0.0f;
                if (!waits && numberSign_.state != Fader<int>::Off) numberSign_.switchOff();
                slide_.slideBack();
                break;
            }
            sound(kMoveSound);
            captureView();
            showPicture(picture(place, next));
            if (lastView_.visible()) lastView_.fadeOut(20);
            viewed_->show(0);
        } else if (!moves) {
            // The keys here are only one of each pair, and nobody asks for the arrows.
            const int by = input.keys.isHeld(bits(Key::PadR1, Key::C)) || pointers.flicksLeft()    ? 1
                           : input.keys.isHeld(bits(Key::PadL1, Key::Z)) || pointers.flicksRight() ? -1
                                                                                                   : 0;
            if (by != 0) {
                pointers.useFlick();
                const int next = nextSeen(place, number_ + by, by);
                if (next >= 0) {
                    number_ = next;
                    if (picture(place, next) > 0) turnTo(picture(place, next), by);
                }
            }
        }
        const bool flicked = scroll_.y() == 0.0f && pointers.flicksDown();
        if (!input.keys.isPressed(kClose) && !flicked && !input.mouse.right.clicked()) continue;
        stopView();
        slide_.slideBack();
        break;
    }

    sound(kCloseSound);
    captureView();
    Fiber::yield();
    viewed_->drop();
    scroll_.end();
    blink_ = 0;
    pointers.use(0);
    FileLoader& loader = tasks().host().files();
    for (int i = 0; i < size; ++i) {
        const int one = picture(place, i);
        if (loader.loaded(FileKind::Images, one)) loader.release(FileKind::Images, one);
    }
    return true;
}

// ---- drawing

void EarlyGallery::prepareDraw() {
    // The number stays for a second and goes in half a one.
    if (numberSign_.state == Fader<int>::Off || (numberSign_.state == Fader<int>::Rising && numberSign_.delay != 0.0f)) return;
    numberSign_.look(engine_.motion, engine_.motionRules);
    if (numberSign_.busy()) return;
    numberSign_.fall(30);
    numberSign_.delay = 60.0f;
}

void EarlyGallery::draw(DrawStep step) {
    if (step != DrawStep::Menu || !shown_) return;
    base_.draw();
    const int by = static_cast<int>(scrolled());
    for (int page = -1; page <= pages_; ++page) drawPage(page * width + 0x32 - by, page);
    drawPercent(percent_.get());
    if (pages_ > 1) drawGlowingArrows(0x176);
    drawStrip(height, kInk);
    drawHints();
    for (const size_t row : {2u, 3u}) hints_[row].draw(0xff);
    drawViewer();
    drawNumber();
}

void EarlyGallery::drawSeen(int x, int y, int seen, int size) {
    Image* const digits = seenDigits_.get();
    if (!digits) return;
    const auto put = [&](int digit) {
        digits->setPart(real(x), real(y), 0.0f, real(digit * 22), 16, 22);
        digits->drawPlain(0xff);
        x += 16;
    };
    const bool two = size >= 10;
    if (two) x -= 32;
    if (two && seen / 10 == 0) x += 16;
    if (two && seen / 10 != 0) put(seen / 10);
    put(two ? seen % 10 : seen);
    put(10);
    if (two) put(size / 10);
    put(two ? size % 10 : size);
}

void EarlyGallery::drawPage(int x, int page) {
    if (page == -1) page = pages_ - 1;
    if (page == pages_) page = 0;
    if (x + width <= 0 || x >= width) return;
    Image* const plate = plate_.get();
    const CgGallery& table = engine_.galleryTable();
    const auto isSeen = [this](int one) { return seen(one); };
    for (int i = 0; i < kCells; ++i) {
        const int place = page * kCells + i;
        if (static_cast<size_t>(place) >= thumbs_.size()) break;
        const int left = i % kColumns * kStepX + x, top = i / kColumns * kStepY + 0x7a;
        if (plate) {
            plate->setPlace(left, top);
            plate->drawPlain(0xff);
        }
        Image* const thumb = thumbs_[static_cast<size_t>(place)].get();
        if (thumb) thumb->setPlace(left, top);
        const int found = seenOf(table, tab_, place, isSeen);
        if (found == 0) continue;
        if (thumb) thumb->drawPlain(0xff);
        const int size = sizeOf(table, tab_, place);
        if (size > 1) drawSeen(left + 0xae, top + 0x68, found, size);
    }
    const size_t p = static_cast<size_t>(page);
    if (page != page_ || column_[p] < 0 || row_[p] < 0) return;
    const int left = column_[p] * kStepX + x, top = row_[p] * kStepY + 0x7a;
    for (int i = 0; i < 3; ++i) engine_.parts->outline(real(left - i), real(top - i), real(0xe4 + 2 * i), real(0x80 + 2 * i), 0xffffdcb4);
    const uint32_t light = static_cast<uint32_t>(std::min(cursorLight() * 0x96 / 0xff, 0xff));
    engine_.canvas->fillRectAtTask(real(left - 2), real(top - 2), 232.0f, 132.0f, light << 24 | 0xea8c8c, kModeAdd);
}

void EarlyGallery::drawViewer() {
    if (!viewed_) return;
    const auto drawLast = [this] {
        float x = real(lastViewX_), y = real(below_);
        if (lastViewFollows_) x += viewed_->place[4].x.value(), y += viewed_->place[4].y.value();
        lastView_.setPlace(x, y);
        lastView_.draw(0xff);
    };
    if (slide_.level == 2 && slide_.state != SlideScreen::Resting) return drawLast();
    if (!viewed_->visible || (viewed_->alpha.state == Fader<int>::Rising && viewed_->alpha.delay != 0.0f)) return;
    Canvas& canvas = *engine_.canvas;
    canvas.fillRectAtTask(0.0f, real(below_), real(width), real(height), 0xff000000, 1);
    canvas.clipRect(0, below_, width, height);
    viewed_->draw(0xff);
    canvas.clipRect(0, 0, 0, 0);
    if (viewMoves() || lastView_.fading()) drawLast();
}

void EarlyGallery::drawNumber() {
    if (numberSign_.stepOwn(engine_.motion, engine_.motionRules) == 0) return;
    Image* const digits = numberDigits_.get();
    if (!digits) return;
    const int y = height + below_ - 0x30;
    digits->setColor(std::clamp(numberSign_.value(), 0, 255), 255, 255, 255);
    const int number = number_ + 1;
    if (number < 10) {
        drawDigit(digits, width - 0x68, y, kNumberHeight, 0);
        drawDigit(digits, width - 0x30, y, kNumberHeight, number + 1);
        return;
    }
    drawDigit(digits, width - 0x88, y, kNumberHeight, 0);
    drawDigit(digits, width - 0x50, y, kNumberHeight, number / 10 + 1);
    drawDigit(digits, width - 0x30, y, kNumberHeight, number % 10 + 1);
}

}  // namespace nyan::luca

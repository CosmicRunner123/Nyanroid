// KOUSAI_TOSHI.exe's viewer: a picture that moves fades in over the thumbnails instead of sliding, and fades out again; pictures on a
// half black ground stay beside the next one for a moment. Every address here is that exe's.
#include "nyan/luca/tasks/cg_gallery.hpp"

#include <algorithm>
#include <array>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/system_data.hpp"

namespace nyan::luca {
namespace {

constexpr int kClose = 2;
constexpr uint64_t kOn = 0x200002000, kNext = 0x8002000000800, kPrevious = 0x2001000000400, kBack = 0x4000800004000;

bool isThere(const PicturePointer<Image>& picture) { return picture && picture->stateNow() != -1; }

}  // namespace

bool CGGallery::onBlack(int picture) const {
    return std::find(pageRules_.onBlack.begin(), pageRules_.onBlack.end(), picture) != pageRules_.onBlack.end();
}

void CGGallery::copyViewed() {
    if (isThere(viewed_) && copy_) copy_->copyFrom(*viewed_);
    const auto take = [this](PicturePointer<Image>& copy, const PicturePointer<Image>& from) {
        if (!isThere(from) || !copy) return;
        copy->copyFrom(*from);
        copy->parent = copy_.get();
        copy->linkedSlot = 0;
    };
    for (size_t i = 0; i < copyA_.size(); ++i) {
        take(copyA_[i], viewerA_[i]);
        take(copyB_[i], viewerB_[i]);
    }
}

void CGGallery::fadeCopy() {
    const auto fade = [](const PicturePointer<Image>& copy) {
        if (!isThere(copy)) return;
        if (copy->visible) copy->fadeOut(1);
        copy->alpha.delay = 17.0f;
    };
    fade(copy_);
    for (size_t i = 0; i < copyA_.size(); ++i) fade(copyA_[i]), fade(copyB_[i]);
}

void CGGallery::drawCopy() {
    for (const auto& picture : copyA_) {
        if (picture) picture->draw(255);
    }
    copy_->draw(255);
    for (const auto& picture : copyB_) {
        if (picture) picture->draw(255);
    }
}

// Both places of the task that the slide screen moves are where they go to. 0x1400ab440, twice.
void CGGallery::finishSlide() {
    if (!slide_.mover) return;
    for (size_t i = 0; i < 2; ++i) {
        for (TaskOffsets::Fade* const fade : {&slide_.mover->x[i], &slide_.mover->y[i]}) {
            if (fade->busy()) fade->fader.finish();
        }
    }
}

// `captured`: into lastView_.
void CGGallery::drawPage(bool captured) {
    const auto drawAll = [this] {
        basePictures_.draw();
        pictures_.draw();
        tabs_.draw(255);
        list_.draw(255);
        drawSeen(pageRules_.seenX, 0, pageRules_.seenGroup);
        for (const auto row : {ExtraLook::kLeft, ExtraLook::kRight, ExtraLook::kLeftBelow, ExtraLook::kRightBelow}) look_.hints[row].draw(255);
    };
    TaskOffsets& own = TaskOffsets::of(*this, services_);
    FiberTask* const above = dynamic_cast<FiberTask*>(parent());
    if (captured) {
        // 0x1400a88d0: as the page stands on the screen.
        std::array<float, TaskOffsets::kPairs> before{};
        for (size_t i = 0; i < before.size(); ++i) {
            before[i] = own.y[i].value();
            own.y[i].fader.put(0.0f);
        }
        if (above) {
            const float drawn = above->drawnY ? above->drawnY->value() : 0.0f;
            own.y[0].fader.put(-(drawn + above->y()) - TaskOffsets::of(*above, services_).y[1].value());
        }
        drawAll();
        for (size_t i = 0; i < before.size(); ++i) own.y[i].fader.put(before[i]);
        return;
    }
    if (fades_ == 0) return drawAll();
    // 0x1400a9310: it stays where it is while the viewer comes.
    float sum = 0.0f;
    for (size_t i = 0; i < 5; ++i) sum += own.y[i].value();
    if (above) sum += own.y[6].value() + above->y();
    own.y[5].fader.put(-sum);
    drawAll();
    own.y[5].fader.put(0.0f);
}

void CGGallery::drawFading() {
    drawPage(false);
    if (!viewed_) return;
    const bool copied = isThere(copy_);
    const auto drawLast = [this] {
        float x = static_cast<float>(lastViewX_), y = static_cast<float>(twoScreens_);
        if (lastViewFollows_) x += viewed_->place[4].x.value(), y += viewed_->place[4].y.value();
        lastView_.setPlace(x, y);
        lastView_.draw(255);
    };
    const bool shown = isThere(viewed_) && viewed_->visible && (viewed_->alpha.state != Fader<int>::Rising || viewed_->alpha.delay == 0.0f);
    if (slide_.level == pageRules_.viewerLevel && slide_.state != SlideScreen::Resting) {
        drawLast();
    } else if (shown && !(fadesFirst_ && lastView_.fading())) {
        if (fades_ == 0) {
            engine_.canvas->fillRectAtTask(0.0f, static_cast<float>(twoScreens_), static_cast<float>(width), static_cast<float>(height), 0xff000000, 1);
        }
        engine_.canvas->clipRect(0, twoScreens_, width, height);
        if (!viewGone_) drawViewer();
        engine_.canvas->setDepth(1);
        Place& fifth = viewed_->place[4];
        fifth.x.look(engine_.motion, engine_.motionRules);
        fifth.y.look(engine_.motion, engine_.motionRules);
        if (!copied && (fifth.x.busy() || fifth.y.busy() || lastView_.fading())) drawLast();
    } else if (!copied && lastView_.fading()) {
        drawLast();
    }
    if (copied) drawCopy();
    if (viewed_->gliding()) return;
    drawViewerNumber();
    drawScrollSheets();
}

void CGGallery::drawScrollSheets() {
    const auto sign = [this](Fader<int>& fader, int way, size_t first) {
        if (fader.stepOwn(engine_.motion, engine_.motionRules) == 0) return;
        const ItemSelect::Choice& at = list_.choice();
        if ((waysOfSlot(at.value, at.value2) & way) == 0) return;
        for (size_t i = first; i < first + 2; ++i) {
            if (!sheets_[i]) continue;
            sheets_[i]->setPlace(0, twoScreens_);
            sheets_[i]->drawPlain(fader.value());
        }
    };
    sign(sidewaysSign_, 1, 2);
    sign(upDownSign_, 2, 0);
}

// 0x1400a57ed and 0x1400a5c60 on.
void CGGallery::turnFading(int picture, int side) {
    play(6);
    if (onBlack(picture)) copyViewed();
    else if (side < 0) captureView();  // on the way forward that has been done
    showPicture(picture, Arrival::AtOnce, true);
    for (Image* const one : viewerPictures()) {
        if (one->stateNow() != -1 || one == viewed_.get()) one->show(0);
    }
    Place& fifth = viewed_->place[4];
    fifth.put(static_cast<float>(side * width), 0.0f);
    fifth.x.glide(0.0f, 16);
    fifth.y.glide(0.0f, 16);
    const bool copied = isThere(copy_);
    if (copied) {
        copy_->linked = viewed_.get();
        copy_->linkedSlot = 4;
        copy_->linkedShakes = false;
        if (side > 0) copy_->setPlace2(-width, twoScreens_);
        else copy_->setPlace(width, 0);
        fadeCopy();
    }
    if (copied && side > 0) return;
    lastViewFollows_ = true;
    lastViewX_ = -side * width;
}

bool CGGallery::viewFading(int tab, int slot) {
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
    const auto dropAll = [this] {
        for (Image* const one : viewerPictures()) one->drop();
    };

    fades_ = 0;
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
        if (fades_ != 0) finishSlide();
    }
    if (fades_ == 0) {
        while (slide_.step(!scroll_.dragging())) {
            Fiber::yield();
            pointers.use(0);
        }
    }

    bool faded = false;
    for (bool yields = false;; yields = true) {
        if (yields) Fiber::yield();
        viewed_->prepareDraw();
        scroll_.zoomByStick = true;
        scroll_.waits = false;
        if (slide_.step(true)) {
            scroll_.waits = true;
            stopFifthPlace();
            captureView();
            if (slide_.state == SlideScreen::SlidingBack) {
                fades_ = 2;
                break;
            }
            continue;
        }
        // Nothing is taken while the picture before fades, nor in the frame after that.
        if (lastView_.fading()) {
            faded = true;
            continue;
        }
        if (faded) {
            faded = false;
            continue;
        }

        Place& fifth = viewed_->place[4];
        fifth.x.look(engine_.motion, engine_.motionRules);
        fifth.y.look(engine_.motion, engine_.motionRules);
        if (!fifth.x.busy() && !fifth.y.busy()) {
            const bool wide = static_cast<int>(viewed_->width) > width;
            const Keys& keys = engine_.input->keys;
            const uint64_t held = keys.held & ~keys.used;
            const int wheel = engine_.input->mouse.sideWheel;
            if (keys.isPressed(kOn) || (!scroll_.dragging() && pointers.tapped())) {
                ++viewedNumber_;
                const int next = nextSeen(tab, slot, viewedNumber_, 1);
                if (next >= 0) viewedNumber_ = next;
                captureView();
                if (next < 0 || pictureOf(next) < 1) {
                    numberSign_.switchOff();
                    if (fades_ == 0) slide_.slideBack();
                    break;
                }
                play(3);
                captureView();
                showPicture(pictureOf(next), Arrival::OverOld, true);
                showAll();
                if (lastView_.visible()) lastView_.fadeOut(20);
            } else if ((held & kNext) != 0 || (wide ? pointers.flickedLeft() : pointers.flicksLeft()) || wheel < 0) {
                pointers.useFlick();
                const int next = nextSeen(tab, slot, viewedNumber_ + 1, 1);
                if (next >= 0) viewedNumber_ = next;
                captureView();
                if (next >= 0 && pictureOf(next) > 0) turnFading(pictureOf(next), 1);
            } else if ((held & kPrevious) != 0 || (wide ? pointers.flickedRight() : pointers.flicksRight()) || wheel > 0) {
                pointers.useFlick();
                const int previous = nextSeen(tab, slot, viewedNumber_ - 1, -1);
                if (previous >= 0) {
                    viewedNumber_ = previous;
                    if (pictureOf(previous) > 0) turnFading(pictureOf(previous), -1);
                }
            }
        }

        // 0x1400a5ea8.
        const bool mayFlickAway = (scroll_.scrolls() & 2) == 0 || (scroll_.y() == 0.0f && !scroll_.dragging());
        if (!(engine_.input->keys.isPressed(kBack) && !isThere(copy_)) && !(mayFlickAway && pointers.flicksDown()) &&
            !engine_.input->mouse.right.clicked()) {
            continue;
        }
        stopFifthPlace();
        if (engine_.input->device == Device::Mouse) {
            if (ItemSelect::Page* const page = list_.pageAt(list_.page)) {
                page->cursor.item = -1;
                list_.last.item = -1;
            }
        }
        if (pointers.flicksDown()) {
            fades_ = 2;
            slide_.slideBack();
        } else if (fades_ == 0) {
            slide_.slideBack();
        }
        break;
    }

    // 0x1400a629d.
    play(kClose);
    viewGone_ = true;
    captureView();
    if (fades_ != 1) {
        Fiber::yield();
    } else {
        if (lastView_.visible()) lastView_.fadeOut(20);
        for (Fader<int>* const sign : {&sidewaysSign_, &upDownSign_}) {
            if (sign->state == Fader<int>::Off || (sign->state == Fader<int>::Rising && sign->delay != 0.0f)) continue;
            sign->look(engine_.motion, engine_.motionRules);
            sign->put(sign->value());
            sign->fall(20, engine_.motionRules);
        }
    }
    if (fades_ != 2) dropAll();
    scroll_.end();
    pointers.use(0);
    // As in view().
    FileList all;
    for (int i = 0; i < count; ++i) forViewFiles(pictureOf(i), [&](int file) { all.add(FileKind::Images, file); });
    const auto there = [&] {
        return std::ranges::all_of(all.entries(), [&](const FileList::Entry& file) { return loader.loaded(file.kind, file.id); });
    };
    const auto stepSlide = [this] {
        slide_.step(true);
        if (fades_ == 2) captureView();
    };
    while (!there() && !engine_.loader->idle()) {
        Fiber::yield();
        stepSlide();
    }
    lastViewFollows_ = false;
    lastViewX_ = 0;
    pointers.use(0);
    while (slide_.state != SlideScreen::Resting) {
        stepSlide();
        Fiber::yield();
    }
    if (fades_ != 0) {
        while (lastView_.fading()) Fiber::yield();
        if (fades_ == 1) {
            slide_.slideBack();
            finishSlide();
        }
    }
    dropAll();
    pointers.use(0);
    for (const FileList::Entry& file : all.entries()) loader.release(file.kind, file.id);
    slide_.strip = 60;
    wantsFingers_ = false;
    fades_ = 0;
    return true;
}

}  // namespace nyan::luca

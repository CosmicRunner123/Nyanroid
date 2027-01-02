// What planetarian_SnowGlobe.exe's gallery does with some of its pictures alone: parts that lie over them, slow moves, and snow.
// Every address here is that exe's.
#include "nyan/luca/tasks/cg_gallery.hpp"

#include <array>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/tasks/planet_effects.hpp"

namespace nyan::luca {

// In INIT, 0x14006ff40: the two are tasks of the page as well.
void CGGallery::findSnow() {
    for (Task* const task : engine_.tasks->gameTasks()) {
        if (auto* const turning = dynamic_cast<PlanetSnow1*>(task)) snow1_ = turning;
        if (auto* const nearing = dynamic_cast<PlanetSnow2*>(task)) snow2_ = nearing;
    }
    if (!snow1_ || !snow2_) fail("Luca System: the gallery's snow is missing");
    tasks().add(*snow1_, "task::Snow1");
    tasks().add(*snow2_, "task::Snow2");
}

void CGGallery::endSnow() {
    if (snow1_ && snow1_->startedWithParents()) snow1_->end();
    if (snow2_ && snow2_->startedWithParents()) snow2_->end();
}

// In 0x1400786e0 and 0x140078160.
void CGGallery::drawSnow(float y, bool clips) {
    const int top = static_cast<int>(y);
    if (snow1_ && snow1_->startedWithParents()) snow1_->drawAt(0.0f, static_cast<float>(top));
    if (!snow2_ || !snow2_->startedWithParents()) return;
    if (clips) engine_.canvas->clipRect(0, top, width, height);
    engine_.canvas->setDepth(2);
    snow2_->drawAt(0.0f, static_cast<float>(top));
}

bool CGGallery::liesDeeper() const { return deeper_ && slide_.state == SlideScreen::Resting; }

// In 0x140075330, behind the place that every picture gets.
void CGGallery::placePlanetPicture(int picture, bool first) {
    Image& view = *viewed_;
    const int w = view.canvasWidth(), h = view.canvasHeight();
    const int x = w < width ? (width - w) / 2 : 0;
    const int y = static_cast<int>(view.place[0].y.value());
    const auto zoomBack = [this](Image& image, float cx, float cy, int frames) {
        image.scale.set(engine_.motion, engine_.motionRules, 1.0f, 1.0f, cx, cy, frames, 0, 2, false, 0);
    };
    Image* const over = viewerB_[0].get();
    Image* const over2 = viewerB_[1].get();
    Image* const over3 = viewerB_[2].get();
    if (!over || !over2 || !over3) return;

    if (picture == 21) {
        over->open(22);
        over->setPlace(0, (height - over->canvasHeight()) / 2);
        over->setColor(0xd0, 255, 255, 255);
        over->params.mode = kModeAdd;
        over2->open(25045);
    } else if (picture == 24 || picture == 25) {
        view.setPlace((width - w) / 2, -256);
    } else if (picture == 1001 && first) {
        over->open(65000);
        over->setPlace(0, -y);
        over->params.mode = kModeAdd;
        over->setSize(w, h);
        over->setColor(0xc8, 255, 255, 255);
        over->show(0);
        over->fadeOut(180);
        over->alpha.delay = 30.0f;

        over2->open(25041);
        over2->setPlace(0, -y);
        over2->params.mode = kModeAdd;
        over2->setScale(2.0f, 0, 0);
        zoomBack(*over2, 0.0f, 0.0f, 180);
        over2->show(0);
        over2->fadeOut(180);

        over3->open(25040);
        over3->setPlace(0, 674 - y);
        over3->moveTo(375, 674 - y, 300, 0);
        over3->move[0].kind = 3;
        over3->params.mode = kModeAdd;
        over3->setScale(2.0f, 640, 440);
        over3->show(0);
        over3->fadeOut(300);
        deeper_ = true;
    } else if (picture == 11 && first) {
        view.moveTo(width - w, y, 2100, 0);
    } else if (picture == 12 && first) {
        snow1_->start();
    } else if (picture == 16 && first) {
        view.setPlace(0, -80);
        view.setScale(1.5f, 640, 440);
        zoomBack(view, 640.0f, 440.0f, 1800);
        over->open(25042);
        over->show(0);
    } else if (picture == 1009) {
        view.setPlace(x, -239);
    }

    // (The exe also tidies what a picture of the scenario has left of the task; nothing of that is there when the gallery is open.)
    if (picture == 18) {
        snow2_->startFading();
    } else if (snow2_->startedWithParents()) {
        snow2_->end();
    }
}

void CGGallery::linkPlanetPicture(int picture, bool first) {
    const auto free = [this](size_t i, int y, bool follows) {
        Image* const one = viewerB_[i].get();
        if (!one) return;
        one->parent = nullptr;
        one->linkedSlot = -1;
        one->setPlace2(0, y);
        if (!follows) return;
        one->linked = viewed_.get();
        one->linkedSlot = 1;
        one->linkedShakes = false;
        one->quakeOwner = nullptr;
    };
    if (picture == 1001) {
        free(0, height - 33, false);
        free(1, height - 33, true);
        free(2, height - 33, true);
    } else if (picture == 16 && first) {
        free(0, height, true);
    }
}

}  // namespace nyan::luca

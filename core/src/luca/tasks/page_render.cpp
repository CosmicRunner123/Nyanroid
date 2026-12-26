#include "nyan/luca/tasks/page_render.hpp"

namespace nyan::luca {

namespace {

// Slot 3 of the parts in a list; one may leave during the call.
void prepareParts(const ObjectLink::List& list) {
    for (ObjectLink* part = list.first; part;) {
        ObjectLink* const next = part->next();
        part->prepareDraw();
        part = next;
    }
}

}  // namespace

PageRender::PageRender(Services& services) : services_(services), picture_(services) {
    alpha.putAlpha(255, services.motionRules);
    alpha.stepsWhenRead = false;  // only its frame steps it
}

// Kanon.exe 0x1400c5f30, CARTAGRA.exe 0x14011fba0, LUNARiA.exe and AIR.exe 0x1400c58b0: what TaskList::prepareDraw() does for
// every task.
void PageRender::prepare(FiberTask& page) {
    if (page.state() != FiberTask::State::Started || !page.ready() || page.paused() || !(page.visible || page.wasVisible)) return;
    TaskList& tasks = page.tasks();
    FiberTask* const before = tasks.current();
    tasks.setCurrent(&page);
    prepareParts(page.lastingParts);
    prepareParts(page.parts);
    for (const auto& call : page.prepareDrawCalls) call();
    page.prepareDraw();
    tasks.setCurrent(before);
}

// The part of an extras page's MAIN between 0x140287f10 and 0x1402715f0; AIR.exe 0x140288700 (0x140271a60), 0x1400c58b0,
// slot 19, 0x140271ed0.
void PageRender::take(FiberTask& page, bool fresh, bool prepares) {
    there_ = true;  // the exe's 0x140287c10 makes it here
    picture_.begin(fresh);
    page.tasks().host().resetDrawState();
    if (prepares) prepare(page);
    page.drawForCapture(DrawStep::Scene);
    picture_.end(false);
}

// AIR.exe 0x140118c40: as Image::show().
void PageRender::show(int frames) {
    if (frames == 0) alpha.look(services_.motion, services_.motionRules);
    if (frames != 0 || !alpha.busy()) alpha.rise(frames, services_.motionRules);
    visible_ = true;
    leaving_ = false;
}

// AIR.exe 0x140118cf0: as Image::fadeOut().
void PageRender::fadeOut(int frames) {
    if (!visible_) return;
    if (frames == 0) {
        hide();
        return;
    }
    if (there_) {
        alpha.look(services_.motion, services_.motionRules);
        if (alpha.keep == 0 && alpha.state == Fader<int>::Falling) return;  // it does already
    }
    alpha.fall(frames, services_.motionRules);
    leaving_ = true;
    alpha.keep = 0;
}

// AIR.exe 0x140118a80.
void PageRender::hide() {
    alpha.putAlpha(255, services_.motionRules);
    visible_ = leaving_ = false;
}

void PageRender::drop() {
    hide();
    there_ = false;
    picture_.release();
}

// AIR.exe 0x140119150; its step is that of Image::update().
void PageRender::draw(int base) {
    if (!there_ || !visible_) return;
    const MotionFrame& frame = services_.motion;
    if (steppedAt_ != frame.time) {
        if (alpha.state == Fader<int>::Rising && alpha.edgeElapsed == 0.0f) alpha.stepOwn(frame, services_.motionRules, 0);
        steppedAt_ = frame.time;
        alpha.stepOwn(frame, services_.motionRules, 0);
        if (alpha.state == Fader<int>::Off && alpha.delay == 0.0f) {  // it has faded out
            hide();
            alpha.switchOff();
        }
    }
    if (!visible_) return;
    picture_.draw(alpha.value() * base / 0xff);
}

}  // namespace nyan::luca

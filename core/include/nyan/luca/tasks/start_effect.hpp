#pragma once

// How the title appears (class task::cTitleMenu::cStartEffect, Kanon.exe vtable 0x14049e6b0, the title's +0x5e10): a fiber of
// the title that covers it until it is laid out and then lets it be seen, with more effort the first time after the program was
// started. What it does is each game's own (TitleLook::appear()).

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class TitleMenu;

class StartEffect : public FiberTask {
public:
    explicit StartEffect(TitleMenu& title);

    ImageList pictures;  // +0xd98: over the title
    // 0 it is being made ready, 1 the screen is covered, so that the title can be laid out, 2 the title has said that it is
    // (+0x1220).
    int stage = 0;
    // The title can be used (+0x1224).
    bool done = false;

    // Kanon.exe 0x14031f200, CARTAGRA.exe 0x140388a40, LUNARiA.exe 0x14031e3f0, AIR.exe 0x14031f880.
    void main() override;
    // Kanon.exe 0x14031f130, CARTAGRA.exe 0x1403889c0, LUNARiA.exe 0x14031e320, AIR.exe 0x14031f7b0.
    void onStart() override;
    void beforeFibers() override;       // only LUNARiA.exe 0x14031ea60
    void prepareDraw() override;        // only CARTAGRA.exe 0x14038a3c0
    void draw(DrawStep step) override;  // Kanon.exe 0x14031fa90, CARTAGRA.exe 0x14038a6c0
    void onEnd() override;              // Kanon.exe 0x14031fab0, CARTAGRA.exe 0x14038a820

private:
    TitleMenu& title_;
};

}  // namespace nyan::luca

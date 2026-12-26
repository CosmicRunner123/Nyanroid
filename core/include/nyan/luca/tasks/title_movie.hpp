#pragma once

// The game's movie from the title, when nobody has touched anything for a while (class task::cTitleMenu::cTitleMovie, Kanon.exe
// vtable 0x14049e410, the title's +0x104e0). Only a demonstration does this, see TitleMenu::demo.

#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class TitleMenu;

class TitleMovie : public Task {
public:
    TitleMovie(Engine& engine, TitleMenu& title);

    // Kanon.exe 0x140322df0, CARTAGRA.exe 0x14038e320, LUNARiA.exe 0x140321f20, AIR.exe 0x140323440.
    void main() override;

private:
    Engine& engine_;
    TitleMenu& title_;
};

}  // namespace nyan::luca

#pragma once

// The notice that the gallery has a new wallpaper (class cWallPaperPopup, Kanon.exe vtable slots from 0x1402115d0; CARTAGRA.exe
// 0x1402767f0, LUNARiA.exe 0x14020de80, AIR.exe 0x140216470). The wallpapers are the gallery's page behind the ones that
// count (_cggallery, params.hpp). The script's TASK command for it looks whether one of them has been seen since the task
// looked last; if so a box with one button says it, and the script goes on when the player has closed it. Steam has no
// part in it, and nothing is done to the desktop.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

struct WallPaperPopupRules {
    // Where the exe has the notice: Japanese alone in all four. 0 = not known: the box comes empty-handed, see main().
    uint64_t notice = 0;
};
WallPaperPopupRules wallPaperPopupRulesFor(LucaGame game);

class WallPaperPopup : public Task {
public:
    explicit WallPaperPopup(Engine& engine);

    // ---- slots
    void init() override;  // 11: Kanon.exe 0x1402115d0, CARTAGRA.exe 0x1402767f0, LUNARiA.exe 0x14020de80, AIR.exe 0x140216470
    // 38: no operands. Kanon.exe 0x1402115e0, CARTAGRA.exe 0x140276800, LUNARiA.exe 0x14020de90, AIR.exe 0x140216480
    void startFromScript(ScriptVm& script) override;
    // 8: starts only if there is a new one. Kanon.exe 0x140211610, CARTAGRA.exe 0x140276830, LUNARiA.exe 0x14020dec0,
    // AIR.exe 0x1402164b0
    void start() override;
    void main() override;  // 12: Kanon.exe 0x140211740, CARTAGRA.exe 0x140276960, LUNARiA.exe 0x14020dff0, AIR.exe 0x1402165d0
    // 18: Kanon.exe 0x140211900, CARTAGRA.exe 0x140276b40, LUNARiA.exe 0x14020e1b0, AIR.exe 0x1402167b0
    void draw(DrawStep step) override;
    // 26: Kanon.exe 0x1402118d0, CARTAGRA.exe 0x140276b10, LUNARiA.exe 0x14020e180, AIR.exe 0x140216780
    void resetFields() override;
    // 53: it ends when a state is put back; the scenario starts it again if it is to be there. Kanon.exe 0x1401b2410, CARTAGRA.exe
    // 0x140213530, LUNARiA.exe 0x1401af870, AIR.exe 0x1401b69f0.
    bool rebuild() override {
        end();
        return false;
    }

    // Which of the page's slots show a picture the player has seen. In 0x140211610 and 0x140211920.
    std::vector<bool> seenNow();

private:
    friend struct WallPaperPopupProbe;  // tests

    // Remembers them. Kanon.exe 0x140211920, CARTAGRA.exe 0x140276b60, LUNARiA.exe 0x14020e1d0, AIR.exe 0x1402167d0.
    void look();

    Engine& engine_;
    WallPaperPopupRules rules_;
    ImageList list_;           // +0xdf8: drawn, and never given a picture
    bool fromScript_ = false;  // +0x1060: the script waits for it
    std::vector<bool> seen_;   // +0x1061, a byte for each slot: what look() has found
};

}  // namespace nyan::luca

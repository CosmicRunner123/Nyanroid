// TODO: the titles of LOOPERS.exe and SummerPocketsRB.exe. Their code can't be read, so each has to be put together from its
// data: which title pictures its archives hold, their sizes, and the nearest readable exe (LUNARiA.exe for LOOPERS.exe, which has
// a StartEffect; Kanon.exe or CARTAGRA.exe for SummerPocketsRB.exe, which has none and a task TitleShowAnime of its own). Nothing
// of that is done: this look lets the engine be made and says so when the title opens.

#include "nyan/luca/engine.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

class MissingTitleLook final : public TitleLook {
public:
    MissingTitleLook(TitleMenu& title, const char* exe) : TitleLook(title), exe_(exe) {}

    void listFiles(FileList&) override {}
    void draw() override {}
    int music() override { return 0; }
    void layOut() override { missing(); }
    void appear(StartEffect&) override { missing(); }
    void leaveForScenario() override { missing(); }

private:
    [[noreturn]] void missing() const { fail(std::string("Luca System: the title of ") + exe_ + " is not built yet"); }

    const char* exe_;
};

}  // namespace

std::unique_ptr<TitleLook> loopersTitleLook(TitleMenu& title) { return std::make_unique<MissingTitleLook>(title, "LOOPERS.exe"); }

std::unique_ptr<TitleLook> summerPocketsTitleLook(TitleMenu& title) {
    return std::make_unique<MissingTitleLook>(title, "SummerPocketsRB.exe");
}

}  // namespace nyan::luca

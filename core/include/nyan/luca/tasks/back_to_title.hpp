#pragma once

// The way out of the scenario (class task::cBackToTitle, Kanon.exe vtable 0x14048e288, object 0x1410ed1f0): asks, and after
// a yes everything goes dark, the scenario ends, and the title is there, or the page the scene was started from.

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/scene_stage.hpp"

namespace nyan::luca {

struct BackToTitleRules {
    // A script variable that says the scenario was started from a page, 0 = there is none; it goes before all others and
    // only chooses the question (CARTAGRA.exe 0x14021cdd0).
    EngineVar pageVariable;
    bool endsFades = true;          // what fades out already ends with the music; false: not before the picture is black
    bool savesSystemData = true;    // at its end, if something has changed
};
BackToTitleRules backToTitleRulesFor(LucaGame game);

class BackToTitle : public Task {
public:
    explicit BackToTitle(Services& services);

    // Kanon.exe 0x1401bb570, CARTAGRA.exe 0x14021cdd0, LUNARiA.exe 0x1401b8530, AIR.exe 0x1401c01c0.
    void main() override;

    // Set by the engine before the first frame.
    SceneStage* stage = nullptr;

private:
    void ask();
    void leaveScenario();
    void showTitle();
    void backToPage();
    bool dialogOpen() const { return stage->dialog().startedWithParents(); }
    void waitForLoader();

    Services& services_;
    BackToTitleRules rules_;
};

}  // namespace nyan::luca

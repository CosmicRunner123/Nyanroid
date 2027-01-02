#pragma once

// A task that is one of the scenario's pictures (class task::cImageLinkedTask, in all readable exes; it has no table of its
// own): the script's TASK command names a place, group and index, and the task is drawn there by its layer, group and order. The
// picture's record gets an empty picture (65005), so that the place is taken, and the task lives as long as that record: when the
// script empties the place or puts another picture there, the task goes with the next change of the scene. A state keeps the
// place, not the task's own numbers.
//
// The bases of Kanon.exe's Snow, CARTAGRA.exe's DateWin, LineNoise, Snow and text tasks, LUNARiA.exe's Fragment, ArchiveDate,
// EFFNoise and Particle.

#include <cstdint>
#include <memory>

#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Context;
class Engine;
class Image;
class ImageList;
class TaskValue;  // context.hpp

struct ImageLinkedRules {
    // Groups the TASK command takes: LUNARiA.exe has 9, the others 8.
    int groups = 8;
    // CARTAGRA.exe 0x140275f00 differs in more than one place while a jump runs through the script: a TASK command without a
    // place only forgets a closed task's saved place; another task that stood at the new place goes; and a place given as a
    // negative number leaves the task out of the state.
    bool jumpClearsPlace = false;
    bool jumpEmptiesTaken = false;
    bool passingStaysOut = false;
    // A place given as a negative number has its record filled, too. All but Kanon.exe.
    bool passingFillsPlace = true;
    // rebuild() of a task that isn't in the state leaves it to the next picture to end it (Screen::snow), instead of ending it
    // at once. CARTAGRA.exe 0x140276430 alone.
    bool pictureEndsIt = false;
    // onLayersSwapped() in a jump ends a task that is open. All but Kanon.exe.
    bool swapEndsOpen = true;
    // scriptCommand() reads the place and does nothing more: no files are queued. CARTAGRA.exe 0x140275eb0 alone.
    bool onlyReadsPlace = false;
    // KOUSAI_TOSHI.exe 0x14024d880 to 0x14024e290: in a jump a task counts as open once the script has started it, a task whose place another
    // one takes stays until the next picture, and what the state says (startedInState) decides whether rebuild() goes on with it.
    bool newest = false;
};
ImageLinkedRules imageLinkedRulesFor(LucaGame game);

class ImageLinkedTask : public Task {
public:
    explicit ImageLinkedTask(Engine& engine);

    // The TASK command's place: i8 group, i8 index, i16 order (left out or -1: the record's). Without a group the task is to go.
    // A negative index is a place, too, but one the state doesn't keep. False: it goes, so no operands of its own follow.
    // Kanon.exe 0x140210d70, CARTAGRA.exe 0x140275f00, LUNARiA.exe 0x14020d6c0.
    bool readPlace(ScriptVm& script);

    // ---- slots
    // 10: Kanon.exe 0x1402114f0, CARTAGRA.exe 0x140276710, LUNARiA.exe 0x14020dda0
    void end() override;
    // 29: Kanon.exe 0x140211230, CARTAGRA.exe 0x140276390, LUNARiA.exe 0x14020da80
    void resetBase() override;
    // 38: readPlace() alone; a class with operands of its own reads them behind it. Kanon.exe 0x140210d60.
    void startFromScript(ScriptVm& script) override;
    // 53: Kanon.exe 0x140211290, CARTAGRA.exe 0x140276430, LUNARiA.exe 0x14020db20
    bool rebuild() override;
    // 59: Kanon.exe 0x1402113b0, CARTAGRA.exe 0x1402765b0, LUNARiA.exe 0x14020dc40
    void onStateRestored() override;
    // 76 (77 in the others): the record at group, index is emptied or gets another picture. Kanon.exe 0x140211400,
    // CARTAGRA.exe 0x140276600, LUNARiA.exe 0x14020dc90.
    void onLayersSwapped(int group, int index) override;
    // 48: KOUSAI_TOSHI.exe 0x14024e1d0
    void onWipeDone() override;
    // 80: CARTAGRA.exe 0x140275eb0; the others have Task's
    void scriptCommand(ScriptVm& script) override;

protected:
    // What readPlace() does with a place; for a task that chooses its own.
    bool putAt(Context& context, int group, int index, int order);

    // For INIT: a value the task keeps with the script. Scripts know it by the task's name, a dot and the text at `name` in the exe.
    // CARTAGRA.exe 0x1403cc9d0, LUNARiA.exe 0x14035c0c0.
    std::unique_ptr<TaskValue> keepValue(uint64_t name);

    // Another picture in the task's own list that lies in the first of the scenario's layers and moves with it. In LUNARiA.exe's
    // MAINs (0x14035ad70, 0x140355400, 0x140356ca0, 0x140368830).
    Image& addPicture(ImageList& list);

    Engine& engine_;

private:
    // Where the task is drawn: the layer of the record, the group's place, and `order` (kNumberUnset: the record's).
    // Kanon.exe 0x14015e490, CARTAGRA.exe 0x1401bb5c0, LUNARiA.exe 0x1401599f0.
    void takePlace(int group, int index, int order);
    void forgetSavedPlace();
    // KOUSAI_TOSHI.exe 0x14024e290.
    bool isOpen();
    void openHidden();

    ImageLinkedRules placeRules_;
    bool placeTaken_ = false;  // KOUSAI_TOSHI.exe +0xd7d: it goes with the next picture
};

}  // namespace nyan::luca

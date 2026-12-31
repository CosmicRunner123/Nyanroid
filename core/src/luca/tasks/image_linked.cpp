#include "nyan/luca/tasks/image_linked.hpp"

#include "nyan/common/error.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kEmptyPicture = 65005;  // takes a place and shows nothing
}  // namespace

ImageLinkedRules imageLinkedRulesFor(LucaGame game) {
    ImageLinkedRules rules;
    switch (game) {
        case LucaGame::Harmonia:  // 0x140209a80, 0x14020a110
        case LucaGame::Kanon:  // 0x140210d70, 0x140211400
            rules.passingFillsPlace = false;
            rules.swapEndsOpen = false;
            break;
        case LucaGame::KousaiToshi:  // it has no such task
        case LucaGame::SnowGlobe:    // 0x14021dbf0, 0x14021e120
        case LucaGame::Cartagra:  // 0x140275f00, 0x140276430
        case LucaGame::SummerPocketsRB:  // guess: as in CARTAGRA.exe, not checked in SummerPocketsRB.exe
            rules.jumpClearsPlace = rules.jumpEmptiesTaken = rules.passingStaysOut = rules.pictureEndsIt = true;
            rules.onlyReadsPlace = true;
            break;
        case LucaGame::Lunaria:  // 0x14020d6c0
            rules.groups = 9;
            break;
        default: break;  // AIR.exe has no such task; whether LOOPERS.exe has one is not known
    }
    return rules;
}

// The exe counts these tasks while they are open (Kanon.exe 0x140b9f69c, CARTAGRA.exe 0x140be28bc, LUNARiA.exe 0x140ba4ce8), only to
// leave out the round of onLayersSwapped() when there is none. Here every round is made.
ImageLinkedTask::ImageLinkedTask(Engine& engine)
    : Task(*engine.tasks), engine_(engine), placeRules_(imageLinkedRulesFor(engine.game)) {
    // The constructors: Kanon.exe 0x14001e1b0, CARTAGRA.exe 0x140022080, LUNARiA.exe 0x140020230 and its neighbours.
    rule(TaskRule::OldPictureMoves) = true;
    hasNumbers = true;
    visible = false;
    pictureGroup = static_cast<uint8_t>(placeRules_.groups);
    numbers = savedNumbers = {kNumberUnset, kNumberUnset};
    thirdNumber = savedThirdNumber = kNumberUnset;
    numbersSet = savedNumbersSet = true;
}

void ImageLinkedTask::takePlace(int group, int index, int order) {
    const PictureRecord& record = engine_.script().context().records.picture(group, index);
    if (order == kNumberUnset) order = record.order;
    pictureLayer = static_cast<uint8_t>(record.layer);
    pictureGroup = engine_.screen().picture(group, 0).above;
    pictureOrder = static_cast<int16_t>(order);
    if (startedWithParents() && !hasPictureDrawer) {  // LUNARiA.exe 0x140159890
        tasks().host().makePictureDrawer(*this);
        hasPictureDrawer = true;
    }
}

void ImageLinkedTask::scriptCommand(ScriptVm& script) {
    if (!placeRules_.onlyReadsPlace) return Task::scriptCommand(script);
    OperandReader& operands = script.asContext()->operands();
    const int group = operands.s8(kNumberUnset);
    if (group < 0 || group >= 8) return;
    operands.s8(kNumberUnset);
    operands.i16(kNumberUnset);
}

void ImageLinkedTask::forgetSavedPlace() {
    savedNumbers = {kNumberUnset, kNumberUnset};
    savedThirdNumber = kNumberUnset;
    savedNumbersSet = true;
}

// It shows itself with the next picture.
void ImageLinkedTask::openHidden() {
    visible = wasVisible = false;
    leaveWithPicture = 1;
}

bool ImageLinkedTask::readPlace(ScriptVm& script) {
    Context& context = *script.asContext();
    ScriptCommands& commands = engine_.script().commands();
    const bool quietly = engine_.script().runsQuietly();

    const int group = context.operands().s8(kNumberUnset);
    if (group == kNumberUnset) {
        if (!quietly) {
            if (startedWithParents()) {
                wasVisible = false;
                if (afterWipe == 0) afterWipe = 2;
            }
        } else if (!placeRules_.jumpClearsPlace || startedWithParents()) {
            end();
        } else {
            forgetSavedPlace();
        }
        return false;
    }
    if (group < 0 || group >= placeRules_.groups) return true;

    int index = context.operands().s8(kNumberUnset);
    int order = context.operands().i16(kNumberUnset);
    if (order == -1) order = kNumberUnset;
    const auto fillPlace = [&] {
        if (context.records.picture(group, index).picture == 0) {
            commands.loadPicture(context, group, index, kEmptyPicture, 0, 0, 0.0f, 0.0f, 0, false);
        }
    };

    if (index < 0) {
        if (quietly) return true;
        index = -index;
        numbers = {group, index};
        if (placeRules_.passingFillsPlace) fillPlace();
        thirdNumber = order;
        numbersSet = false;
        if (index >= 0) takePlace(group, index, order);
        if (!startedWithParents()) {
            openHidden();
            Task::start();
            if (placeRules_.passingStaysOut) startedInScript = false;
        }
        return true;
    }

    if (quietly) {
        if (placeRules_.jumpEmptiesTaken) {
            for (Task* other : tasks().gameTasks()) {
                if (other->hasNumbers && other->startedInScript && other != this && other->savedNumbers == std::array<int, 2>{group, index}) {
                    commands.initPictures(context, group, index);
                }
            }
        }
        savedNumbers = {group, index};
        savedThirdNumber = order;
        savedNumbersSet = true;
        fillPlace();
        startedInScript = true;
        return true;
    }

    numbers = savedNumbers = {group, index};
    numbersSet = savedNumbersSet = true;
    fillPlace();
    thirdNumber = savedThirdNumber = order;
    if (!startedWithParents()) openHidden();
    // Filling the place may have ended the task that stood there: this one, and its numbers are gone then.
    if (numbers[0] >= 0 && numbers[1] >= 0) takePlace(numbers[0], numbers[1], order);
    if (!startedWithParents()) Task::start();
    return true;
}

std::unique_ptr<TaskValue> ImageLinkedTask::keepValue(uint64_t name) {
    if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) {
        fail("Luca System: another build of this exe, the name of a task's value can't be found");
    }
    Script& script = engine_.script();
    const size_t place = script.newTaskValue();
    auto value = std::make_unique<TaskValue>(place);
    tasks().link(*value, savedParts);
    script.taskValueNames.emplace_back(this->name() + "." + engine_.exe->string(name), place);
    return value;
}

Image& ImageLinkedTask::addPicture(ImageList& list) {
    Image& picture = list.add();
    picture.layers = &engine_.screen().layer(0);
    picture.layerIndex = 0;
    if (picture.stateNow() == -1) picture.homeLayer = 0;
    picture.layerCount = 0;
    return picture;
}

void ImageLinkedTask::end() {
    if (startedWithParents()) {
        Task::end();
        return;
    }
    if (!startedInScript) return;
    resetFields();
    startedInScript = false;
    numbers = {kNumberUnset, kNumberUnset};
    thirdNumber = kNumberUnset;
    numbersSet = true;
}

void ImageLinkedTask::resetBase() {
    Task::resetBase();
    numbers = {kNumberUnset, kNumberUnset};
    thirdNumber = kNumberUnset;
    visible = wasVisible = false;
    // LUNARiA.exe and CARTAGRA.exe drop an object at +0xe18 / +0xd90 here, which nothing in them ever makes.
}

void ImageLinkedTask::startFromScript(ScriptVm& script) { readPlace(script); }

bool ImageLinkedTask::rebuild() {
    if (!startedInScript) {
        if (startedWithParents()) {
            if (placeRules_.pictureEndsIt) {
                engine_.screen().snow.push_back(this);
            } else {
                Task::end();
            }
        }
        return false;
    }
    if (numbers[0] >= 0 && numbers[1] >= 0) takePlace(numbers[0], numbers[1], thirdNumber);
    if (startedWithParents()) {
        if (!visible) {
            leaveWithPicture = 1;
            wasVisible = true;
        }
        return false;
    }
    Task::start();
    return true;
}

void ImageLinkedTask::onStateRestored() {
    if (startedInScript) {
        numbers = savedNumbers;
        thirdNumber = savedThirdNumber;
        numbersSet = savedNumbersSet;
    }
    rebuild();
}

void ImageLinkedTask::onLayersSwapped(int group, int index) {
    const Script& script = engine_.script();
    const std::array<int, 2> place = {group, index};
    if (startedWithParents() && numbers == place && !script.restoring && !script.fromSave && !script.jumpedBack && leaveWithPicture == 0 &&
        !script.jumping()) {
        visible = false;
        afterWipe = 2;
    }
    if (script.jumpState == 1 && savedNumbers == place && startedInScript && !startedInState) {
        startedInScript = false;
        forgetSavedPlace();
        if (placeRules_.swapEndsOpen && startedWithParents()) end();
    }
}

}  // namespace nyan::luca

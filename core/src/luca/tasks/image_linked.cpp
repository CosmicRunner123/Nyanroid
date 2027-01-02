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
        case LucaGame::KousaiToshi:  // 0x14024d880, 0x14024df70, 0x14024d7f0
            rules.newest = true;
            [[fallthrough]];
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
    const bool quietly = engine_.script().runsQuietly();

    const int group = context.operands().s8(kNumberUnset);
    if (group == kNumberUnset) {
        if (!quietly) {
            if (startedWithParents()) {
                wasVisible = false;
                if (afterWipe == 0) afterWipe = 2;
            }
        } else if (!placeRules_.jumpClearsPlace || isOpen()) {
            end();
        } else {
            forgetSavedPlace();
        }
        return false;
    }
    if (group < 0 || group >= placeRules_.groups) return true;

    const int index = context.operands().s8(kNumberUnset);
    return putAt(context, group, index, context.operands().i16(kNumberUnset));
}

bool ImageLinkedTask::putAt(Context& context, int group, int index, int order) {
    ScriptCommands& commands = engine_.script().commands();
    const bool quietly = engine_.script().runsQuietly();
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
        if (!isOpen()) {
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
        if (placeRules_.newest) {
            // (The exe ends the task that stood at this place here; ours has gone with the swap, see onLayersSwapped().)
            numbers = savedNumbers;
            thirdNumber = order;
            if (!startedInScript) startedInState = true;
        }
        fillPlace();
        startedInScript = true;
        return true;
    }

    if (placeRules_.newest && !engine_.script().restoring && !engine_.script().fromSave) {
        for (Task* task : tasks().gameTasks()) {
            auto* const other = dynamic_cast<ImageLinkedTask*>(task);
            if (!other || other == this || !other->startedWithParents() || other->numbers != std::array<int, 2>{group, index}) continue;
            other->numbersSet = other->savedNumbersSet = other->startedInScript = false;
            if (other->visible) other->placeTaken_ = true;
        }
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

bool ImageLinkedTask::isOpen() {
    return startedWithParents() || (placeRules_.newest && engine_.script().jumpState == 1 && startedInScript);
}

// The new picture is there: the one whose place another task has taken stays with the old picture.
void ImageLinkedTask::onWipeDone() {
    if (!placeTaken_) return;
    visible = placeTaken_ = false;
    wasVisible = true;
}

void ImageLinkedTask::end() {
    if (placeRules_.newest) {
        if (isOpen()) {
            Task::end();
            if (!startedInState) return;
            startedInState = false;
            resetFields();
        } else if (startedInScript) {
            resetFields();
            startedInScript = false;
            numbers = {kNumberUnset, kNumberUnset};
            thirdNumber = kNumberUnset;
            numbersSet = false;
        }
        return;
    }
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
    visible = wasVisible = placeTaken_ = false;
    // LUNARiA.exe and CARTAGRA.exe drop an object at +0xe18 / +0xd90 here, which nothing in them ever makes.
}

void ImageLinkedTask::startFromScript(ScriptVm& script) { readPlace(script); }

bool ImageLinkedTask::rebuild() {
    if (placeRules_.newest ? !startedInState : !startedInScript) {
        if (isOpen()) {
            if (placeRules_.pictureEndsIt) {
                engine_.screen().snow.push_back(this);
            } else {
                Task::end();
            }
        }
        return false;
    }
    if (numbers[0] >= 0 && numbers[1] >= 0) takePlace(numbers[0], numbers[1], thirdNumber);
    if (isOpen()) {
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
    if (placeRules_.newest) return;
    rebuild();
}

void ImageLinkedTask::onLayersSwapped(int group, int index) {
    const Script& script = engine_.script();
    const std::array<int, 2> place = {group, index};
    if (placeRules_.newest) {  // KOUSAI_TOSHI.exe 0x14024e0b0
        if (isOpen() && numbers == place && !script.restoring && !script.fromSave && !script.jumpedBack && !script.jumping()) {
            if (leaveWithPicture == 0) {
                visible = false;
                afterWipe = 2;
            } else if (!visible && wasVisible) {
                end();
            }
        }
        // In a jump the exe notes the task (0x14019c3b0) and calls this at the next DRAW, or when another task takes the place.
        if (script.jumpState == 1 && savedNumbers == place && startedInScript) {
            startedInScript = startedInState = false;
            forgetSavedPlace();
            savedNumbersSet = false;
            if (isOpen()) end();
            else resetFields();
        }
        return;
    }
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

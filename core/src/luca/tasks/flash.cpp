#include "nyan/luca/tasks/flash.hpp"

#include <algorithm>
#include <string_view>

#include "nyan/common/error.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; }
bool same(char a, char b) { return lower(a) == lower(b); }

// Without regard to ASCII case, as the exe's strings compare. Written out in 0x140362d10; 0x1400be680.
bool equal(std::string_view a, std::string_view b) { return std::equal(a.begin(), a.end(), b.begin(), b.end(), same); }
bool contains(std::string_view text, std::string_view part) {
    return !part.empty() && std::search(text.begin(), text.end(), part.begin(), part.end(), same) != text.end();
}

constexpr int kGroup = 2;       // the pictures' group the scene's characters are in
constexpr int kMiddle = 0x3d;   // the place for which two of the characters are moved

}  // namespace

// Once, before anything is compared.
void Flash::readNames() {
    if (!names_.red.empty()) return;
    if (!identifyExe(*engine_.exe).knownBuild) fail("Luca System: the flash's names can't be read from this build of the exe");
    const ExeImage& exe = *engine_.exe;
    names_ = {exe.string(0x140499970), exe.string(0x14049997c), exe.string(0x140499974), exe.string(0x14049998c),
              exe.string(0x140499984)};
}

Flash::Flash(Engine& engine, Which which) : Task(*engine.tasks), engine_(engine), which_(which) { fader_.skips = true; }

int Flash::placeOffset(int place, int screenWidth) {
    int offset = 0;
    switch (place) {
        case 0x3e: offset = -180; break;
        case 0x3f: offset = 180; break;
        case 0x42: offset = -216; break;
        case 0x43: offset = 228; break;
        case 0x44: offset = -36; break;
        case 0x45: offset = 84; break;
        case 0x46: offset = 24; break;
        default: break;
    }
    return offset * screenWidth / 960;
}

// Slot 38, AIR.exe 0x140362230.
void Flash::startFromScript(ScriptVm& vm) {
    readNames();
    Context& context = *vm.asContext();
    colour_ = utf16ToUtf8(context.expandedText());
    kind_ = context.operands().i16();
    if (which_ == Which::Character) {
        changesScene_ = true;
        pictureName_ = utf16ToUtf8(context.expandedText());
        picture_ = engine_.files->find(FileKind::Images, pictureName_).value_or(-1);
        place_ = context.operands().i16();
        down_ = aside_ = 0;
        if (contains(pictureName_, names_.lower)) {
            down_ = 12;
        } else if (contains(pictureName_, names_.left) && place_ == kMiddle) {
            aside_ = -24;
        } else if (contains(pictureName_, names_.right) && place_ == kMiddle) {
            aside_ = 25;
        }
    } else {
        changesScene_ = context.operands().s8() != 0;
    }
    goesOn_ = context.operands().s8() != 0;
    if (engine_.motion.replay >= 1 || engine_.motion.quiet) {
        changeScene(true);
        end();
        return;
    }
    if (!goesOn_) engine_.script().context().notAtEnd = false;
    start();
    canBeCut_ = false;
    goes_ = false;
}

void Flash::drawScene() {
    Script& script = engine_.script();
    script.commands().draw(script.context(), 0, 0, -1, -1, -1, -1, false);
}

// Written out in slots 1, 12 and 38. The scenario's own commands INIT, IMAGELOAD and DRAW, on the main context. In MAIN the picture is
// put a screen's height below the upper edge, everywhere else as much above it (exe).
void Flash::changeScene(bool atOnce) {
    if (changesScene_) {
        Script& script = engine_.script();
        ScriptCommands& commands = script.commands();
        Context& context = script.context();
        commands.initPictures(context, kGroup, -1);
        if (which_ == Which::Character) {
            const int y = down_ + height;
            const int x = width / 2 + placeOffset(place_, width) + aside_;
            commands.loadPicture(context, kGroup, 0, picture_, 0, 0, static_cast<float>(x), static_cast<float>(atOnce ? -y : y), 0,
                                 false);
        }
    }
    if (changesScene_ || !atOnce) drawScene();
}

// Slot 1, AIR.exe 0x140362ab0.
void Flash::beforeFibers() {
    if (canBeCut_ && engine_.input->keys.isPressed(Action::NextWholeMessage)) {
        changeScene(true);
        end();
    }
    if (engine_.script().marks.skipKeyHeld) {
        changeScene(true);
        end();
    }
}

// Slot 12, MAIN, AIR.exe 0x1403627e0.
void Flash::main() {
    constexpr int kComes = 6;
    const auto wait = [this] {
        for (;;) {
            fader_.look(engine_.motion, engine_.motionRules);
            if (!fader_.busy()) return;
            Fiber::yield();
        }
    };
    fader_.reset();
    const uint32_t ms = kind_ == 99 ? 100 : kind_ == 98 ? 500 : 0;
    fader_.rise(kComes);
    wait();
    changeScene(false);
    goes_ = true;
    fader_.rise(static_cast<int>(ms * 60 / 1000));
    wait();
}

// Slot 18, AIR.exe 0x140362d10.
void Flash::draw(DrawStep step) {
    if (step != DrawStep::Scene) return;
    const float length = fader_.edgeLength;
    alpha_ = length == 0.0f
                 ? 255
                 : static_cast<int>(static_cast<float>(static_cast<int>(fader_.edgeElapsed) % static_cast<int>(length) * 255) / length);
    if (goes_) alpha_ = 255 - alpha_;
    uint32_t colour;
    if (equal(colour_, names_.red)) {
        colour = 0xff;
    } else if (equal(colour_, names_.white)) {
        colour = 0xffffff;
    } else {
        return;
    }
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
                                   static_cast<uint32_t>(std::min(alpha_, 255)) << 24 | colour, kModeNormal);
}

// Slot 26.
void Flash::resetFields() {
    if (!goesOn_) engine_.script().context().notAtEnd = true;
}

// Slot 53: a state that was saved while it ran goes on without it.
bool Flash::rebuild() {
    end();
    return false;
}

void Flash::onScriptInit() { end(); }

}  // namespace nyan::luca

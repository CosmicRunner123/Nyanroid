#pragma once

// AIR.exe's end roll task::cEndRoll995 (0x14179eac0, vtable 0x140499030): a still picture, a white scene, one tall picture that
// glides through with a second one behind it, and a last picture.

#include "nyan/luca/tasks/air_timed_roll.hpp"

namespace nyan::luca {

class EndRoll995 : public AirTimedRoll {
public:
    explicit EndRoll995(Engine& engine);

    void beforeFibers() override;                     // 1: 0x14035f020
    void main() override;                             // 12: 0x14035f270
    void listFiles(FileList& files) override;         // 31: 0x14035efd0
    void startFromScript(ScriptVm& script) override;  // 38: 0x14035ef30

private:
    void runStep();
};

}  // namespace nyan::luca

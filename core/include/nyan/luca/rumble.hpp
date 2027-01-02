#pragma once

// The pad's vibration: one record of 0x38 bytes (Kanon.exe 0x141074300, CARTAGRA.exe 0x141179058, the first controller's; the
// exes have a second one that nothing starts). VIB_PLAY, the shakes of pictures and layers that have a vibration, and the
// options page start it. The motors are the host's (EngineHost::vibrate): what the exe tells Steam about each kind of
// controller (0x140058bf0, CARTAGRA.exe 0x1400a9b90) is left out.
//
// The strength a script gives has no part in how strong it is: the start sets it to 1 times the player's setting
// (0x140286de0 behind the start). Only a list of shakes changes it while it runs.

#include <functional>

#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {

struct RumbleRules {
    // CARTAGRA.exe: one without a length goes on until it is stopped, and one can start later. The others end it in the same
    // frame: 0 has passed at once (main loop, Kanon.exe 0x1402bb000 on).
    bool endless = false;
    // Kanon.exe 0x140286000 counts whole frames until the motors stop, the others the frame's units (LUNARiA.exe, AIR.exe,
    // CARTAGRA.exe 0x1402e8fb0).
    bool countsFrames = false;
    // One can start later: CARTAGRA.exe 0x1402e9db0, planetarian_SnowGlobe.exe 0x140290160.
    bool startsLater = false;
    // A shake begins anew whatever runs, always without a length, and goes on under the system menu; so does any other, even one
    // with as many loops. CARTAGRA.exe 0x1401b0e40, 0x1401b13d0, planetarian_SnowGlobe.exe 0x14015cf10, 0x14015d480 (where such
    // a shake is felt for one frame, as it is not endless).
    bool shakesBeginAnew = false;

    static RumbleRules kanon() { return {false, true}; }
    static RumbleRules lunaria() { return {false, false}; }
    static RumbleRules air() { return {false, false}; }
    static RumbleRules cartagra() { return {true, false, true, true}; }
    static RumbleRules snowGlobe() { return {false, false, true, true}; }
};
RumbleRules rumbleRulesFor(LucaGame game);

class PadRumble {
public:
    // motors: takes the strength, 0 to 1, whenever the exe hands one to the controller and it is another one than before.
    PadRumble(RumbleRules rules, std::function<void(float)> motors) : rules_(rules), motors_(std::move(motors)) {}

    // ---- what it looks at; the engine sets it in every frame
    int setting = 2;  // Options::rumble (0x140514d80): 0 off, 1 weak (0.4), 2 medium (0.7), 3 full
    // The system menu runs, and the save and load screen or the log: nothing is felt then. In 0x140286de0.
    std::function<bool()> systemMenuOpen, pageOpen;
    // The text runs on quickly or a finger skips: a shake that begins now has no vibration (0x140095210, 0x1402a5cd0; in
    // 0x140154070).
    bool noShakes = false;
    // The same for a list of shakes: AIR.exe asks something else there, see ScriptRules::shakeListNotWhenSkipping.
    bool noShakeLists = false;

    // Kanon.exe 0x140286cb0, CARTAGRA.exe 0x1402e9db0, LUNARiA.exe 0x140276820, AIR.exe 0x140287550. delay: only
    // CARTAGRA.exe. keepSame: one that runs with as many loops goes on (not CARTAGRA.exe).
    void start(int frames, int loops, int pause, int delay, bool underMenu, bool keepSame);
    void stop();                      // 0x140286dc0, CARTAGRA.exe 0x1402e9ea0
    void setStrength(float strength);  // 0x140286de0, CARTAGRA.exe 0x1402e9ee0, LUNARiA.exe 0x140276950, AIR.exe 0x140287680

    // ---- for the shakes of image_motion.hpp
    // Shake::set and Shake::setQuake (0x140154070, 0x140154630): one that others started without loops goes on, counted.
    // frames 0 = without a length.
    void startShake(int frames);
    // A list of shakes or a layer whose size quakes begins (0x140152530, 0x14017cfb0): always anew.
    void startList(int frames);
    // One of those who started it is done (0x140153840, 0x1401545a0).
    void release();
    // The scenario jumps: one with a length ends (Kanon.exe 0x140204e60).
    void jump();

    // Once a frame where the controllers are read (0x140286000, CARTAGRA.exe 0x1402e8fb0), and behind the picture (main loop,
    // 0x1402bab80 on). units, counter: the frame clock's.
    void readFrame(double units);
    void endFrame(double units, double counter);

    bool running() const { return state_ == 1; }

private:
    void begin(int frames, int loops, int pause, int delay, bool endless, bool underMenu);
    void motors(float strength);  // 0x140058bf0

    RumbleRules rules_;
    std::function<void(float)> motors_;
    int state_ = 0;           // +0x04
    bool endless_ = false;    // +0x08
    bool underMenu_ = false;  // +0x09
    float time_ = 0.0f;       // +0x10
    float length_ = 0.0f;     // +0x14
    int loops_ = 0;           // +0x18
    int pause_ = 0;           // +0x1c
    int users_ = 0;           // +0x20, CARTAGRA.exe +0x24
    float delay_ = 0.0f;      // CARTAGRA.exe +0x20
    double lastLoop_ = 0.0;   // +0x28, CARTAGRA.exe +0x28
    float strength_ = 0.0f;   // +0x30
    double left_ = 0.0;       // 0x140bfb524, CARTAGRA.exe 0x140c45908: until the motors stop by themselves
    bool leftEndless_ = false;  // CARTAGRA.exe 0x140c45910
    float sent_ = 0.0f;       // what the host has
};

}  // namespace nyan::luca

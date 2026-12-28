#pragma once

// Effects of LITBUS_WIN32.exe that live in states the script asks for one after another: a beam, a room that turns, a lift, a machine
// gun, a sword. What they have in common: tasks/litbus_effect.hpp, LitbusStateEffect.

#include <array>
#include <cstdint>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class Image;
class ImageRef;

// Two pictures in the middle that swell into a beam; then a fall through another one. class cLaser.
class LitbusLaser final : public LitbusStateEffect {
public:
    explicit LitbusLaser(Engine& engine);
    void onScriptInit() override { end(); }  // 49, 0x49d240
    void startWithMode(int state) override;   // 0x5d4fd0
    void listFiles(FileList& list) override;  // 0x5d4e10
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x5d4f20
    void main() override;                     // 0x5d5100
    void draw(DrawStep step) override;        // 0x5d6170

private:
    void put(int frames);  // both where they belong, as large as they are
    void swell(int64_t passed);

    ImageList list_;
    Image* fall_ = nullptr;                 // +0xb08
    Image* core_ = nullptr;                 // +0xb0c
    Image* shine_ = nullptr;                // +0xb10
    int64_t since_ = 0;                     // +0xb90
};

// The scene stands in a room that turns over and shakes. class cRotationRoom.
class LitbusRotationRoom final : public LitbusStateEffect {
public:
    explicit LitbusRotationRoom(Engine& engine);
    void startWithMode(int state) override;       // 0x5fee30
    void listFiles(FileList& list) override;      // 0x5fecd0
    void onStart() override;                      // 0x5ff170
    void main() override;                         // 0x5ff190
    void beforeFibers() override { wholeKey(); }  // 0x54a140
    void prepareDraw() override;                  // 0x601ac0
    void draw(DrawStep step) override;            // 0x601bb0
    void onEnd() override;                        // 0x601c20
    bool rebuild() override;                      // 0x601cd0

private:
    bool step1();  // false: the task is done. One frame of `state_`; 0x5ff4eb
    void showRoom(int frames);
    void zoomScene(float s, int frames);
    void zoomRoom(float sx, float sy, float y, int frames, int startDelay);
    void sceneAt(float s);
    void roomAt(float sx, float sy, float y);
    void shiftScene(int y);
    void stopRumble();
    void finish();

    ImageList list_;
    PicturePointer<Image> scene_, room_;  // +0xb08, +0xb0c
    float angle_ = 0.0f;                  // +0xb10
    Fader<int> black_;                    // +0xb14
    int done_ = 0;                        // +0xb80: this state has begun
    int64_t since_ = 0;                   // +0xc98
};

// A gun fires bursts: flashes and smoke for each picture the script draws. class cM134.
class LitbusM134 final : public LitbusEffect {
public:
    explicit LitbusM134(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x5e35f0
    void listFiles(FileList& list) override;          // 0x5e3560
    void onStart() override;                          // 0x5e3690
    void main() override;                             // 0x5e36c0
    void draw(DrawStep step) override;                // 0x5e3d80
    void onPictureShown() override;                   // 0x5e3e10
    bool rebuild() override;                          // 0x5e3e80

private:
    void fire();

    ImageList list_;
    PicturePointer<Image> smoke_;  // +0xb08
    Fader<int> flash_;             // +0xb0c
    int phaseNow_ = 0, flashes_ = 0;  // +0xb74, +0xb78: what the script gave
    int flashed_ = 0;              // +0xb7c
    int pictures_ = 0;             // +0xb80
    int seen_ = 0;                 // +0xb84
    int shots_ = 0, channel_ = 0;  // +0xb88
    int64_t next_ = 0;             // +0xb90
};

// A lift goes down: its floors pass, first slowly, then fast, and slowly again. class cElevatorLoop.
class LitbusElevatorLoop final : public LitbusStateEffect {
public:
    explicit LitbusElevatorLoop(Engine& engine);
    void startWithMode(int state) override;   // 0x5d0e90
    void listFiles(FileList& list) override;  // 0x5d0db0
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x5d0d60
    void onStart() override;                  // 0x5d0f30
    void main() override;                     // 0x5d0fa0
    void prepareDraw() override;              // 0x5d1430, 0x5d1600
    void draw(DrawStep step) override;        // 0x5d1450
    void onEnd() override;                    // 0x5d1530
    void writeState(Bytes& out) override;     // in 0x5d1550
    bool rebuild() override;                  // 0x5d15d0

private:
    ImageList list_;
    std::array<Image*, 4> floors_{};  // +0xb84
    Image* shaft_ = nullptr;          // +0xb80
    Image* cabin_ = nullptr;          // +0xb78
    Fader<int> black_, white_;        // +0xbb4, +0xc1c
    bool drawn_ = false;              // +0xba0
    int floor_ = 0, moving_ = 0;      // +0xc88, +0xc8c: 0 the next one comes, 1 it goes by, 2 it has stopped
    int round_ = 0;                   // +0xc98
    int64_t since_ = 0, floorSince_ = 0;  // +0xb98, +0xc90
};

// Somebody comes near in a duel: a picture from below, and smoke. class cTokikazeKinsetu.
class LitbusTokikazeKinsetu final : public LitbusStateEffect {
public:
    explicit LitbusTokikazeKinsetu(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x606990
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x5d4f20
    void listFiles(FileList& list) override;          // 0x606900
    void onStart() override;                          // 0x6069e0
    void main() override;                             // 0x606a20
    void draw(DrawStep step) override;                // 0x607390
    void onEnd() override { leaves_ = false; }        // 0x607400
    void writeState(Bytes& out) override;             // 0x607460
    bool rebuild() override;                          // 0x607500

private:
    void wait();
    void nextScene(int frames);  // 0x607410

    ImageList list_;
    Image* person_ = nullptr;  // +0xb78
    Image* smoke_ = nullptr;   // +0xb7c
    bool drawn_ = false, leaves_ = false;  // +0xb80, +0xc08
};

// A sword is drawn into its frame, and goes. class cSword.
class LitbusSword final : public LitbusStateEffect {
public:
    explicit LitbusSword(Engine& engine);
    void startWithMode(int state) override;   // 0x605110
    void listFiles(FileList& list) override;  // 0x604fd0
    void onStart() override;                  // 0x605190
    void main() override;                     // 0x6051f0
    void draw(DrawStep step) override;        // 0x6064f0
    void onPictureShown() override;           // 0x606580
    bool rebuild() override;                  // 0x606640

private:
    void showFrame(int frames);
    void showSheathed(int picture);
    void swing(float degrees, int y);

    ImageList list_;
    Image* frame_ = nullptr;  // +0xb78
    Image* sword_ = nullptr;  // +0xb7c
    int x_ = 0, y_ = 0;       // 0x1061b78, 0x1061b7c: the frame's place
};

}  // namespace nyan::luca

#pragma once

// The larger scenes of LITBUS_WIN32.exe that take the whole screen: a world of light that breaks up, a blow that shakes the
// picture, rings on water, a fight that runs past, the wires over a road. What they have in common: tasks/litbus_effect.hpp.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class Image;
class ImageRef;

// Specks of light that rise, more and more of them, until the picture is white. class cWorldAnihilation.
class LitbusWorldAnihilation final : public LitbusStateEffect {
public:
    explicit LitbusWorldAnihilation(Engine& engine);
    void prepareDraw() override;                      // 0x55e260
    void startWithMode(int level) override;           // 0x55ceb0
    void main() override;                             // 0x55e040
    void onStart() override;                          // 0x55dfb0
    void draw(DrawStep step) override;                // 0x55e580
    void onEnd() override;                            // 0x55e730
    void listFiles(FileList& list) override;
    void startFromScript(ScriptVm& script) override;  // 0x55ce40
    void onPictureShown() override;                   // 0x55e980
    void writeState(Bytes& out) override;             // 0x55e840
    bool rebuild() override;                          // 0x55e8e0
    void onStateRestored() override;                  // 0x55e9a0

private:
    struct Speck {
        Fader<int> shows;              // the speck itself: 60 frames to come up, 0x55ecaa
        bool used = false;             // +0x78
        int64_t since = 0;             // +0x68
        int64_t cellSince = 0;         // +0x70
        float x = 0, y = 0;            // +0x7c
        float dx = 0, dy = 0;          // +0x84
        float angle = 0;               // +0x98
        int cell = 0, cells = 0, cellTime = 0;  // +0x9c, +0xa4, +0xac
        float least = 0, most = 0, size = 0;    // +0xb0, +0xb4, +0xb8
    };
    struct Kind {
        std::vector<Speck> specks;  // +0x15c8, +0x15cc: 256
        int count = 0;              // +0x1550, +0x1554
        Image* picture = nullptr;   // +0xb08, +0xb0c
        int cells = 0, cellsTime = 0;
    };
    void fill(Kind& kind, int from, int to, int slowness, int least, int most, int delayStep);
    void set(Speck& speck, const Kind& kind, int slowness, int least, int most, int delay);  // 0x55ea10
    void move(Speck& speck, const Kind& kind);                                               // 0x55ecf0
    void drawKind(Kind& kind);                                                               // 0x55ef80
    void forget();
    float sizeBetween(float least, float most);

    ImageList list_;
    RandomGenerator random_;           // 0xf93ea4
    std::array<Kind, 2> kinds_;
    Fader<int> white_, there_;         // +0xb10, +0x1560
    bool shown_ = false;               // +0xb80
    bool kept_ = false;                // +0x155c: a save has it
};

// A blow: the ground shakes, the picture flies up, turns and is gone; a fall past a tall wall. class cSekizou.
class LitbusSekizou final : public LitbusStateEffect {
public:
    explicit LitbusSekizou(Engine& engine);
    void startWithMode(int state) override;           // 0x603ca0
    void listFiles(FileList& list) override;          // 0x6038a0
    void main() override;                             // 0x603d90
    void onStart() override;                          // 0x603d50
    void draw(DrawStep step) override;                // 0x604ca0
    void onEnd() override { kept_ = false; }          // 0x604e80
    void startFromScript(ScriptVm& script) override;  // 0x603a20
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x603b70
    void onPictureShown() override;                   // 0x604d70
    void writeState(Bytes& out) override;             // 0x604da0
    void onStateRestored() override;                  // 0x604e90

private:
    void sway(Image& image, float period, bool centred);
    void openWall();
    void keepOld();
    void scene(int picture, int frames);

    ImageList list_;
    Image* burst_ = nullptr;    // +0xb78
    Image* ground_ = nullptr;   // +0xb7c
    Image* below_ = nullptr;    // +0xb80
    Fader<int> black_, white_;  // +0xb88, +0xbf0
    int64_t since_ = 0;         // +0xc68
    float fallen_ = 0;          // +0xc70
    bool kept_ = false;         // +0xc74
    int keptState_ = 0;         // +0xc78
};

// Small lights that fly along a curve towards the player: 0x54c4f0, 0x54c870; cSayaLtB has the same.
class LitbusFlight {
public:
    explicit LitbusFlight(uint32_t seed) : random_(seed) {}
    void begin(Services& services, int width, int height, int64_t now);
    void draw(Engine& engine, Image& picture, int64_t now);

    struct Point {
        float x = 0, y = 0, z = 0;
    };
    // One light on its way between four points, 0 to 1. How near it is: 0 to 600.
    static int show(Engine& engine, Image& picture, const std::array<Point, 4>& way, float t, int brightness);

private:
    static constexpr int kGroups = 8, kPoints = 10;
    std::array<std::array<Point, kPoints>, kGroups> points_{};
    std::array<int, kGroups> at_{}, period_{};
    std::array<int64_t, kGroups> since_{};
    RandomGenerator random_;
};

// Rings that spread on dark water. class cHamon.
class LitbusHamon final : public LitbusEffect {
public:
    explicit LitbusHamon(Engine& engine);
    void startFromScript(ScriptVm& script) override;     // 0x54b170
    void filesAhead(OperandReader& in, FileList& list) override { listWith(which_, int{in.i16()}, list); }  // 0x54b200
    void listFiles(FileList& list) override;             // 0x54b080
    void beforeFibers() override { wholeKeyFocused(); }  // 0x54b500
    void main() override;                                // 0x54b560
    void onStart() override;                             // 0x54b330
    void draw(DrawStep step) override;                   // 0x54c280

    struct Ring {  // in parts of the scene's length, 10000 = all of it
        int radius, x, y, begins, grown, fades, gone;
    };

private:
    struct Shown {
        bool used = false;
        int radius = 0, x = 0, y = 0;
        int64_t since = 0;
        int growsFor = 0, fadesAt = 0, fadesFor = 0;
        Fader<int> alpha;
    };
    void addRing(const Ring& ring);              // 0x54ac40

    ImageList list_;
    Image* light_ = nullptr;  // +0x10fc
    Fader<int> black_, white_;  // +0xb0c, +0xb74
    std::vector<Shown> rings_;  // +0x1100
    LitbusFlight flight_;       // +0xbfc
    int which_ = 0;             // +0xbdc
    int length_ = 0;            // +0x1678
    bool drawn_ = false;        // +0xbe8
};

// Two fighters run past again and again. class cMuscleCarnival.
class LitbusMuscleCarnival final : public LitbusEffect {
public:
    explicit LitbusMuscleCarnival(Engine& engine);
    void prepareDraw() override;                      // 0x557db0
    void main() override;                             // 0x5578f0
    void onStart() override;                          // 0x5578d0
    void draw(DrawStep step) override;                // 0x558100
    void listFiles(FileList& list) override;
    void startFromScript(ScriptVm& script) override;  // 0x5577e0
    bool rebuild() override;                          // 0x5581a0

private:
    ImageList list_;
    std::array<ImageRef*, 4> shown_{};  // +0xb08: ground, fighter, ground, fighter
    std::array<Image*, 4> sheets_{};    // +0xb18: the ground twice, the fighters coming and going
    Fader<int> black_;                  // +0xb28
    bool atOnce_ = false, restored_ = false;  // +0xb90, +0xb91
    int64_t since_ = 0;                 // +0xb98
    bool drawn_ = false, over_ = false;  // +0xba0, +0xba8
};

// class cFinalKinniku.
class LitbusFinalKinniku final : public LitbusEffect {
public:
    explicit LitbusFinalKinniku(Engine& engine);
    void beforeFibers() override { wholeKey(); }      // 0x54a140
    void main() override;                             // 0x54a190
    void onStart() override { drawn_ = false; }       // 0x54a130
    void draw(DrawStep step) override;                // 0x54ab00
    void listFiles(FileList& list) override;
    void startFromScript(ScriptVm& script) override;  // 0x549ff0

private:
    void leavePicture();

    ImageList list_;
    std::array<Image*, 6> pictures_{};  // +0xb08
    bool drawn_ = false;                // +0xb20
    Fader<int> black_, white_, dark_;   // +0xb30, +0xb98, +0xc00
};

// Three pictures that jump up one after the other, with a flash. class cDensen.
class LitbusDensen final : public LitbusEffect {
public:
    explicit LitbusDensen(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x5cfac0
    void filesAhead(OperandReader& in, FileList& list) override { listWith(first_, int{in.i16()}, list); }  // 0x5cfb30
    void listFiles(FileList& list) override;
    void onStart() override;                          // 0x5cfc60
    void prepareDraw() override;                      // 0x5d0830
    void main() override;                             // 0x5cfc90
    void draw(DrawStep step) override;                // 0x5d0a60

private:
    ImageList list_;
    std::array<Image*, 3> pictures_{};  // +0xb78
    std::array<Zoom, 3> zooms_;         // +0xba8: stepped here and not with the pictures, which stand still until they rise
    int first_ = 0;                     // +0xb88
    int64_t since_ = 0;                 // +0xd38
    int flash_ = 0;                     // +0xd40
    Fader<int> white_;                  // +0x2660
};

// One light that flies over a picture as over the game's title. class cSayaLtB.
class LitbusSaya final : public LitbusEffect {
public:
    explicit LitbusSaya(Engine& engine);
    void onScriptInit() override;  // 49, 0x602770
    void main() override;                             // 0x602040
    void onStart() override;                          // 0x601fc0
    void draw(DrawStep step) override;                // 0x602630, 0x602ea0
    void listFiles(FileList& list) override;          // 0x601ef0
    void startFromScript(ScriptVm& script) override;  // 0x567a40

private:
    static constexpr int kDarkens = 60;  // +0xd48
    struct Ring {
        bool shown = false;
        int frame = 0;     // +0x1950
        int x = 0, y = 0;  // +0x1a50, +0x1ad0
    };

    ImageList list_;             // +0xa58
    Image* speck_ = nullptr;     // +0x194c
    Fader<int> speckAlpha_;      // +0xb74
    bool drawn_ = false;         // +0xb08
    size_t at_ = 0;              // +0xbf0
    int64_t since_ = 0;          // +0xc98
    int period_ = 1250;          // +0xc78: ms
    Ring ring_;
    int dark_ = 0;               // +0xd44
};

}  // namespace nyan::luca

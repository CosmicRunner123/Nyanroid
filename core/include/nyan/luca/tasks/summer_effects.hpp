#pragma once

// SummerPocketsRB.exe's small effects over the scene. Its code can't be read: what is known is what the scripts give each of them and the
// pictures and films they are named after; everything about time and movement is a guess unless said otherwise.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

// task::SCFlash: the scene flashes in white, or in a colour, and the script goes on at once.
//   Data: 100 ms (10 to 300), how often (1 to 7), 0, 1500 ms, and mostly 255 for each of three colours; the picture behind it changes some
//         frames after its start, and the sounds beside it have as many shots as it has times, about 200 ms apart.
//   guess: that it rises in the first time, falls in it between two flashes, and in the last one at the end, the most of it at once.
class SceneFlash : public Task {
public:
    explicit SceneFlash(Engine& engine);
    void startFromScript(ScriptVm& script) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { end(); }

    // 0 to 1; below 0: it is over.
    static double strengthAt(double ms, int up, int times, int away);

private:
    Engine& engine_;
    int up_ = 100, times_ = 1, away_ = 1500;
    uint32_t colour_ = 0xffffff;
    double since_ = 0.0, strength_ = 0.0;
};

// The butterflies of light: task::EfButterfly and its kin, one film each with the animals side by side, sharp and, beside or below, out of
// focus, some with the dust they lose. Each task shows them over the scene until the script or their time ends it.
//   Data: the films and where the animals are in them; for the single ones which way they fly (the scene behind them moves the other way),
//         whether they are near, where they are from the middle of the screen and how long; for the ten that rise from the sea each one's
//         place, size and time; how many are set free; the light's line is one film as large as the screen.
//   guess: how they sway, where those of a group are, and that the unsharp one is the light around the sharp one.
class Butterflies : public Task {
public:
    struct Body {
        int16_t x = 0, y = 0, width = 0, height = 0;
    };
    struct Film {
        int picture = 0;
        std::vector<Body> bodies;
        int glowX = 0, glowY = 0;  // from a body to its unsharp one; 0, 0: there is none
        Body dust{};
        enum class Alpha { None, Left, Top } alpha = Alpha::Top;
    };
    enum class Way {
        One,     // on, direction, how near, x, y, time, and for the last of them how fast it comes and goes
        Placed,  // number, x, y, size in thousandths, time: one more each time; a size of 0 ends it
        Group,   // how many; 0 ends it
        Line,    // which, strength, 0, on; below 0 ends it
    };
    struct Rules {
        Way way = Way::Group;
        std::vector<Film> films;  // One: far to the left, far to the right, near to the left, near to the right
        bool byCount = false;     // Group: the number is how many
    };
    Butterflies(Engine& engine, Rules rules);

    static Rules single();    // task::EfButterfly
    static Rules sideways();  // task::EfButterfly2, 3
    static Rules threes();    // task::EfButterflyCmb3
    static Rules fours();     // task::EfButterflyCmb4
    static Rules tens();      // task::EfButterflyCmb10
    static Rules setFree();   // task::EfButterflyRel
    static Rules rising();    // task::EfButterflySR0821_10
    static Rules onDay(int day);  // task::EfButterflyKM0817, KM0819, SR0821, UM0803
    static Rules line();      // task::EfButterflyLine01

    void startFromScript(ScriptVm& script) override;
    void listFiles(FileList& files) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { leaveAtOnce(); }
    bool rebuild() override {
        leaveAtOnce();
        return false;
    }

    struct Place {
        float x = 0, y = 0;
    };
    // Where one of a group is, from the middle of the screen: no two together, the first ones nearest.
    static Place spread(int number, int count);
    static Place swayAt(int number, double ms);

private:
    struct Animal {
        PicturePointer<Image> sharp, glow, dust;
        Place place;
        float size = 1.0f;
        int number = 0;
        double since = 0.0, fade = 0.0;
    };
    void add(const Film& film, size_t body, Place place, float size, double fade);
    void leave(double ms);
    void leaveAtOnce();
    void drop();
    void step();

    Engine& engine_;
    Rules rules_;
    ImageList list_;
    std::vector<Animal> animals_;
    double until_ = -1.0;     // below 0: until the script says so
    double leavingAt_ = -1.0, leavingFor_ = 0.0;
    double strength_ = 1.0;
};

}  // namespace nyan::luca

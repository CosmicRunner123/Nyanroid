#pragma once

// SummerPocketsRB.exe's small effects over the scene. Its code can't be read: what is known is what the scripts give each of them and the
// pictures and films they are named after; everything about time and movement is a guess unless said otherwise.

#include <array>
#include <cstdint>
#include <string>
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

// task::BGPanLoop, BGPanLoop2 and BGPanLoopEX: a view that is larger than the screen goes past behind everything else, and while it
// reaches its end the next round has already begun to appear.
//   Data: the picture, from which place to which, how long, and for how many frames two rounds are seen together.
//   fitted: half as large again, as the scripts show the same pictures when they move them themselves; the widest of these ways is then
//           exactly from one edge to the other.
//   guess: that it moves evenly; that 99 stops it where it is.
class PanLoop : public Task {
public:
    explicit PanLoop(Engine& engine);
    void startFromScript(ScriptVm& script) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { end(); }

    struct Round {
        double way = 0.0;     // 0 to 1
        double alpha = 0.0;   // 0 to 1
        bool seen = false;
    };
    // The round that ends and the one over it, `ms` after the beginning.
    static std::array<Round, 2> roundsAt(double ms, double length, double together);

private:
    Engine& engine_;
    ImageList list_;
    int picture_ = 0;
    std::array<float, 2> from_{}, to_{};
    double length_ = 1.0, together_ = 0.0, since_ = 0.0;
    double heldAt_ = -1.0;
};

// task::FontEffect, AOFontEffect and AOEndFontEffect: what somebody thinks or says appears somewhere on the screen and goes again. All
// lines of a scene are in one picture, one below the other; there is one for each language.
//   Data: the pictures, which line, how far from the middle, how long; for the last scene when it comes and when it goes.
//   guess: how long it takes to appear and to go. The other numbers the scripts give (a kind of look?) are not used.
class SheetLines : public Task {
public:
    enum class Kind { Thoughts, Love, Voice };
    SheetLines(Engine& engine, Kind kind);
    void startFromScript(ScriptVm& script) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { end(); }

    static constexpr int kLineHeight = 72;

private:
    void add(int sheet, int line, float x, float y, double ms);  // ms below 0: until the script says so

    struct Line {
        PicturePointer<Image> picture;
        double since = 0.0, until = -1.0;
    };
    Engine& engine_;
    Kind kind_;
    ImageList list_;
    std::vector<Line> lines_;
};

// task::EFJimaku: what is written on a page that is shown, in the reader's language; the page itself is in Japanese.
//   Data: that the script writes the page's words into the log right after it; when they go.
//   guess: that these are the words it shows, that a Japanese reader gets none, and where and how they stand.
class PageCaption : public Task {
public:
    explicit PageCaption(Engine& engine);
    void startFromScript(ScriptVm& script) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { end(); }

    // The lines of a text, split where the scripts say so.
    static std::vector<std::u16string> linesOf(std::u16string_view text);

private:
    Engine& engine_;
    std::array<std::vector<std::u16string>, 3> texts_;
    double since_ = 0.0, until_ = -1.0;
    int alpha_ = 0;
};

// task::EfLightBall, EfLightBall2: the ball of light of the first scene, over another one.
//   Data: how far from the middle, how long (-1: until the script says so).
//   guess: that it breathes and changes its colours by the first scene's tables; the two tasks look alike here.
class LightBall : public Task {
public:
    explicit LightBall(Engine& engine);
    void startFromScript(ScriptVm& script) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { end(); }

private:
    Engine& engine_;
    ImageList list_;
    float x_ = 0.0f, y_ = 0.0f;
    double since_ = 0.0, until_ = -1.0;
};

}  // namespace nyan::luca

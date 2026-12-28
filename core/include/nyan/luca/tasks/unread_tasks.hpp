#pragma once

// Tasks of LOOPERS.exe's and SummerPocketsRB.exe's scripts. The code of both is encrypted on disk and was not read: what is here is
// made from the scripts that start the tasks and from the pictures, and is a guess where nothing else is said. Not checked in
// LOOPERS.exe, not checked in SummerPocketsRB.exe.

#include <optional>
#include <array>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

class Engine;

// A task nothing is known about but its name: the story goes on as if it had nothing to show. It says so in the log once, with what
// the script gave it.
class UnreadTask : public Task {
public:
    UnreadTask(Engine& engine, std::string name);
    // The variable its script looks at next, and the value with which the story goes on.
    struct Answer {
        int variable = 0;
        int32_t value = 0;
    };
    static std::optional<Answer> answerOf(std::string_view name);
    void startFromScript(ScriptVm& script) override;
    // Reading ahead comes past: it gets the answer too, or it goes round for ever in a script that asks until it has one.
    void scriptCommand(ScriptVm& walker) override;

private:
    Engine& engine_;
    std::string name_;
    bool logged_ = false;
};

// The end credits: pictures one below the other go up over a black screen while a song plays. Cancel ends them, and so does
// Decide or a tap when everything may be skipped.
class RollingCredits : public Task {
public:
    struct Rules {
        std::array<std::vector<int>, 3> pictures;  // from the top, by language
        int music = 0;                             // 0: what plays goes on
        double pixelsPerSecond = 80;
        int gap = 0;  // between one picture and the next
    };
    RollingCredits(Engine& engine, Rules rules);

    void startFromScript(ScriptVm& script) override;
    void onStart() override;
    void main() override;
    void draw(DrawStep step) override;
    void listFiles(FileList& files) override;
    void onSleep() override { slept_ = true; }

    // Where the first picture's upper edge is, so long after the start; below -`all` everything is gone.
    static float top(double ms, double pixelsPerSecond, int screenHeight) {
        return static_cast<float>(screenHeight - ms * pixelsPerSecond / 1000.0);
    }

private:
    bool endAsked();
    const std::vector<int>& files() const;

    Engine& engine_;
    Rules rules_;
    std::unique_ptr<ImageList> list_;
    std::vector<PicturePointer<Image>> pages_;
    int all_ = 0;  // the pictures' height together
    int alpha_ = 0;
    bool shown_ = false, slept_ = false;
};

// SummerPocketsRB.exe's map (task::MapSelectRB): where to go today. The script counts and calls by the number of the place; here
// the places are a plain choice, by the name of who is met there.
class PlaceChoice : public Task {
public:
    explicit PlaceChoice(Engine& engine);
    void startFromScript(ScriptVm& script) override;

    static constexpr int kDays = 27;
    // The places the script knows on one of its days, without the two that lead to games of their own.
    static std::span<const int8_t> placesOf(int day);
    // The choice's text: one piece for every number, empty for those there are not.
    static std::u16string pieces(std::span<const int8_t> places, const std::vector<std::u16string>& names);

private:
    Engine& engine_;
};

}  // namespace nyan::luca

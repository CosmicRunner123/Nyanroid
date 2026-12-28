#pragma once

// What SummerPocketsRB.exe says when something is won. Its code can't be read.
//   Data: the pictures; the texts, which stand in the exe in the order of their numbers; what the scripts give each task and do behind
//         it (they put their music down before a title, and up again behind it: that task is waited for, a record is not).
//   guess: places, times and movements.

#include <array>
#include <deque>
#include <string>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/summer_names.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

// task::GetRecord: a bar with the record's name comes in at the top, once for each record, one after the other.
class RecordWon : public Task {
public:
    explicit RecordWon(Engine& engine);

    void startFromScript(ScriptVm& script) override;
    void scriptCommand(ScriptVm&) override {}
    void listFiles(FileList& files) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { waiting_.clear(); }
    bool rebuild() override {
        waiting_.clear();
        end();
        return false;
    }

    // Kept in the data all saves share, among the choices that were made there, behind all the numbers the scripts' choices have. The exe's
    // own place is not known.
    static bool won(Engine& engine, int record);
    static void win(Engine& engine, int record);
    const SummerNames& names() const { return names_; }

private:
    Engine& engine_;
    SummerNames names_;
    ImageList list_;
    std::deque<int> waiting_;
    int shown_ = -1;
    float y_ = 0.0f;
};

// task::TitleShowAnime: a title, a bait or anything else that is won, on a ribbon before turning rays of light.
class TitleWon : public Task {
public:
    TitleWon(Engine& engine, const SummerNames* names);  // the task's above

    void startFromScript(ScriptVm& script) override;
    void listFiles(FileList& files) override;
    void onStart() override;
    void main() override;
    void draw(DrawStep step) override;
    bool rebuild() override {
        end();
        return false;
    }

    // What the script gives: a text of its own, or a number and what it is the number of.
    struct Asked {
        SummerNames::Texts texts;
        int number = 0;
        int kind = 0;  // 0, 2 a title; from 20 on a bait; 30 how many baits; below 0, 10, 40 only a text
    };
    static Asked askedBy(ByteSpan operands);
    static SummerNames::Texts textsOf(const Asked& asked, const SummerNames& names);

private:
    bool tapped();

    Engine& engine_;
    const SummerNames& names_;
    ImageList list_;
    Asked asked_;
    Fader<int> alpha_;
    bool shown_ = false;
};

}  // namespace nyan::luca

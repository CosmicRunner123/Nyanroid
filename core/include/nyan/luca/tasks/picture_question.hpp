#pragma once

// A question whose words are a picture as large as the screen, with a row of answers that are pictures, too. SummerPocketsRB.exe has
// two before its first day (task::PrologueDialog, task::UmiDialog); their code can't be read.
//   Data: the pictures; the variable and what its values do, from the script behind each question.
//   fitted: the answers' places, in the room their picture leaves free.
//   Not known, and left out: how it appears and goes. It has to be here, for the script goes on with the answer.

#include <array>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class PictureQuestion : public Task {
public:
    // Its cell in a picture; the glowing one is below it.
    struct Answer {
        int picture = 0;
        int cellX = 0, width = 0, height = 0;
        int x = 0, y = 0;
        int value = 0;
    };
    struct Rules {
        int question = 0;
        std::array<std::vector<Answer>, kMostLanguages> answers;  // by language; an empty one is the first
        int variable = 0;
        int unasked = 0;  // what somebody who reads ahead goes on with
    };
    static Rules prologue();
    static Rules umi();

    PictureQuestion(Engine& engine, Rules rules);

    void startFromScript(ScriptVm& script) override;
    void scriptCommand(ScriptVm& walker) override;
    void listFiles(FileList& files) override;
    void onStart() override;
    void main() override;
    void draw(DrawStep step) override;
    bool rebuild() override {
        end();
        return false;
    }

private:
    const std::vector<Answer>& answers() const;

    Engine& engine_;
    Rules rules_;
    ImageList list_, cells_;
    ItemSelect items_;
};

}  // namespace nyan::luca

#pragma once

// What CARTAGRA.exe's six tasks for writing in the scene have in common (task::cMojiPrologue, cMojiOp1, cMojiOp2, cMojiA1,
// cMoji0206, cMojiA2): one of a few texts that the exe itself holds, in all three languages, stands in the place of one of the
// scenario's pictures. The script's TASK command names the place and the number of the text; a value kept with the script holds
// the number, so that a save and an expression in the script know it.
//
// The exe has the class only as a template's traces: slots 0, 10, 11, 12, 26, 29, 53, 59, 77 and 80 are the same functions in all
// six tables. Slot 38 and slot 16 (which writes out the first one's inner function) differ in the numbers of Look, slot 18 in
// where the text stands.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/luca/context.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/tasks/image_linked.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class MojiText : public ImageLinkedTask {
public:
    // ---- slots
    // 11: gives the number its place with the script. 0x1403cbb10
    void init() override;
    // 12: stays until somebody ends it; with no text it goes at once. 0x1403cbef0
    void main() override;
    // 16: the number has changed behind the task's back (a load, the script's own value): that text is laid out.
    void renderTextures() override;
    // 26: 0x1403cc0d0
    void resetFields() override;
    // 38: the place, then i16 the text's number.
    void startFromScript(ScriptVm& script) override;
    // 53: as ImageLinkedTask's, but nothing has to wait for it: one call is enough. 0x1403cc0c0
    bool rebuild() override {
        ImageLinkedTask::rebuild();
        return false;
    }

protected:
    // A text's three strings in the exe, by language; 0 = there is none.
    using Strings = std::array<uint64_t, kMostLanguages>;
    struct Look {
        int numbers = 1;                              // the TASK command takes 0 to numbers - 1; others mean no text
        int lines = 1;
        int lineSpacing = 0, lineSpacingEnglish = 0;  // 0: as every text begins
        int size = 0, sizeEnglish = 0;                // 0: the font's
        int fontEnglish = 42;                         // the font for English; the others have 44
        int spacingJapanese = 2;                      // between two characters; the others: the message window's
        bool shadow = false;                          // black, as strong as it gets
        bool centred = false;
        bool smallRubyFont = false;                   // the Japanese ruby comes from the font of 20 pixels
        // The task doesn't note which text it has laid out (a slip of the exe): it does so again in every frame.
        bool alwaysAgain = false;
    };

    // Number 0 is an empty text; `strings` begins with number 1.
    MojiText(Engine& engine, const Look& look, std::vector<Strings> strings);

    int32_t& number();  // the value with the script, +0xdcc its place
    int shown() const { return shown_; }
    Text& text(int language) { return *texts_[static_cast<size_t>(language)]; }
    int language() const;
    void show(int number);

    // The six classes' slot 18 for a text in the middle of the screen's width.
    void drawInMiddle(int language, int y);

private:
    friend struct MojiProbe;  // tests

    std::u16string stringOf(int number, int language);

    Look look_;
    std::vector<Strings> strings_;
    std::unique_ptr<TaskValue> value_;            // +0xd98
    int shown_ = 0;                               // +0xe30
    std::array<std::unique_ptr<Text>, kMostLanguages> texts_;  // +0x1098, by language
};

}  // namespace nyan::luca

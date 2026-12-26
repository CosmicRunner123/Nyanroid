#pragma once

// The box for a line of text in the player's own words (class cEditBox, CARTAGRA.exe alone: vtable 0x1404fec40, code
// 0x1400b1190 to 0x1400b2ae2). The page of the saves has one, named "MemoEdit", for the note on a save (0x140227ca0).
//
// The exe draws the field itself, with a library for developers' windows (Dear ImGui) and a font of Windows, and lets Windows' input
// method write into it. Here that part belongs to the platform: `field`, which a phone answers with its own keyboard. What stays is
// the task around it: when the box opens, what closes it, and what everybody else may do meanwhile. Without a field it never opens,
// as the exe never does on a Steam Deck, where nothing could be typed.

#include <cstdint>
#include <string>

#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class EditBox : public FiberTask {
public:
    struct Box {
        int x = 0, y = 0, width = 0, height = 0;
    };

    // What the platform does for it.
    class Field {
    public:
        virtual ~Field() = default;
        // Opens with this text at this place of the screen's design; at most `maxBytes` bytes of UTF-8 come back.
        virtual void open(const std::string& text, const Box& place, size_t maxBytes) = 0;
        // Once a frame: `text` as it is now. False when the player is done, or has gone away from it.
        virtual bool edit(std::string& text) = 0;
        // Goes away, whoever ended it.
        virtual void close() = 0;
    };

    explicit EditBox(Engine& engine);  // in 0x140227610

    // ---- slots
    void startWithMode(int mode) override;  // 7: 0x1400b1190; it takes nothing for so many units
    void main() override;                   // 12: 0x1400b1200
    void resetFields() override;            // 26: 0x1400b2a80

    // ---- for the page
    // 0x140378d20: another text, unless one is being written. The box may be opened then.
    void setText(const std::string& text);
    // 0x140375dc0 (0x140376e3a): nothing to write to; false while it is open.
    bool clear();
    const std::string& text() const { return text_; }
    // The player has closed it since the last call (+0x1194; 0x140375950 asks and then stores the note).
    bool takeChanged();
    bool writing() const { return state_ != State::Idle; }
    // Opens by itself in the next frame.
    void openNow() { openNow_ = true; }

    Field* field = nullptr;
    Box place;             // +0xd0c: of the text
    Box touchArea;         // +0xd1c: a press here opens it, one elsewhere closes it
    size_t maxBytes = 0;   // +0x1188: with the 0 at the end
    int keyCode = 0;       // +0x1198: opens it, too; Windows' virtual key code
    bool waits = false;    // +0xd08: not in this frame. The page sets it anew in every frame

private:
    enum class State { Idle = 0, Opening = 1, Open = 2, Writing = 3 };  // +0xd2c

    static constexpr int kShade = 0x8c;
    static constexpr int kShadeFrames = 16;

    bool over(const Box& box) const;  // 0x1400b2f10
    bool playerLeaves() const;
    bool asked() const;
    void begin();
    void finish();

    Engine& engine_;
    std::string text_;     // +0xd58
    State state_ = State::Idle;
    bool fieldOpen_ = false;
    bool active_ = false;  // the field had the keyboard in its last frame
    bool changed_ = false;
    bool enabled_ = false;  // +0x119c
    bool openNow_ = false;  // +0x119e
    double from_ = 0.0;     // +0x11a8
};

}  // namespace nyan::luca

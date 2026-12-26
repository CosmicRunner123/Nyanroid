#pragma once

// A line of text the player writes himself. CARTAGRA.exe has one (EditBox) and draws it itself; here the platform answers
// it with its own: EngineHost::textField().

#include <cstddef>
#include <string>

namespace nyan::luca {

class TextField {
public:
    struct Box {
        int x = 0, y = 0, width = 0, height = 0;
    };

    virtual ~TextField() = default;
    // Opens with this text at this place of the screen's design; at most `maxBytes` bytes of UTF-8 are kept, the 0 at the
    // end counted.
    virtual void open(const std::string& text, const Box& place, size_t maxBytes) = 0;
    // Once a frame: `text` as it is now. False when the player is done, or has gone away from it. One that says so before
    // it has answered true twice is not heard: the box counts on the field having had the keyboard.
    virtual bool edit(std::string& text) = 0;
    // Goes away, whoever ended it.
    virtual void close() = 0;
};

}  // namespace nyan::luca

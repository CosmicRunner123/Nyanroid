#pragma once

// A made-up game for the tests that need a whole Engine: a folder in memory with an exe image, archives, a font, sounds, a
// film, tables and scripts, and somebody who plays it. Nothing in it comes from a real game but what tells the exes apart
// (exe_image.cpp has the same product names and times); every picture is the same small one, every text is made up.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/sound_player.hpp"

namespace luca_tests {

using nyan::ByteSpan;
using nyan::Bytes;
namespace luca = nyan::luca;

// ---- writing files -----------------------------------------------------------------------------------------------------

// Little-endian output.
class Out {
public:
    Bytes data;

    Out& u8(int64_t v) { return number(v, 1); }
    Out& i16(int64_t v) { return number(v, 2); }
    Out& i32(int64_t v) { return number(v, 4); }
    Out& i64(int64_t v) { return number(v, 8); }
    Out& f32(float v);
    Out& bytes(ByteSpan more);
    Out& nul(std::string_view text);        // and a 0
    Out& wideNul(std::u16string_view text);
    // A script's text: UTF-8 with its length in front; `plain` (LITBUS_WIN32.exe): UTF-16 to a 0. And the name of a script.
    Out& text(std::string_view text);
    Out& name(std::string_view text);
    bool plain = false;
    // The place in the script that Assembler::mark() names, before or later.
    Out& to(std::string place);

    std::vector<std::pair<size_t, std::string>> labels;

private:
    Out& number(int64_t v, int bytes);
};

// Writes a script of one game. The commands are given by their names; their numbers are the game's.
class Assembler {
public:
    // Begins with what the games' first script does: the size of the screen its places are for, 1280 x 720.
    explicit Assembler(const luca::ScriptDialect& dialect) : dialect_(dialect) { set(30001, 1280), set(30002, 720); }

    const luca::ScriptDialect& dialect() const { return dialect_; }
    int32_t here() const { return static_cast<int32_t>(data_.size()); }
    void mark(const std::string& place) { places_[place] = here(); }
    int32_t place(const std::string& name) const { return places_.at(name); }
    // A command; one the game doesn't have is left out. `text`: its text number. Returns where it stands.
    int32_t add(luca::Op op, const Out& operands = {}, int text = -1);
    int32_t raw(int command, const Out& operands = {}, int text = -1);

    // The commands most tests use.
    enum Marks { kUndo = 1, kWait = 2, kCont = 4, kFinish = 8 };  // a message's: an undo step, wait, one with the next, the block's end
    int32_t message(std::string_view text, int voice = 0, int marks = kUndo | kWait | kFinish);  // counts the text numbers itself
    int32_t set(int variable, int value);
    int32_t picture(int group, int index, int id);
    int32_t draw(int frames, int kind = -1);
    int32_t wait(int count);  // WAIT_COUNT
    int32_t choose(int variable, std::string_view items);
    int32_t jump(std::string_view script);
    int32_t end() { return add(luca::Op::END); }
    Out out() const;  // for operands with texts

    Bytes bytes() const;

private:
    luca::ScriptDialect dialect_;
    Bytes data_;
    int texts_ = 0;
    int line_ = 0;  // of the source; every command has its own
    std::map<std::string, int32_t> places_;
    std::vector<std::pair<size_t, std::string>> labels_;
};

using MadeFile = std::pair<std::string, Bytes>;
// An archive; a file without data is an id without a file. `prefix`: what the names are looked up with in front.
Bytes madeArchive(uint32_t firstId, const std::vector<MadeFile>& files, const std::string& prefix = {});
// `count` files that are all the same one; the first ones may have names.
Bytes madeRow(uint32_t firstId, uint32_t count, const Bytes& file, const std::vector<std::string>& names = {}, const std::string& prefix = {});
Bytes madePicture(int width, int height);            // grey, 8 bits
Bytes madeFont(int size, bool early = false);                            // the table of a font
Bytes madeSound(int milliseconds);                   // headers only: MadeSounds goes by them
Bytes madeFilm(int pictures);                        // WebM, 32 x 18
// An exe: the resources every one has, the strings where they are asked for and zeros everywhere else.
Bytes madeExe(luca::LucaGame game, const std::map<uint64_t, Bytes>& at);

// ---- the game ----------------------------------------------------------------------------------------------------------

struct MadeGame {
    explicit MadeGame(luca::LucaGame which);

    luca::LucaGame game;
    luca::ScriptDialect dialect;
    // By name, in their order; numbers count from 1. The first one is what a new game begins with.
    std::vector<MadeFile> scripts;
    std::map<std::string, Bytes> tables;   // of PARAM.PAK
    std::map<uint64_t, Bytes> exe;         // what stands at an address
    std::map<std::string, Bytes> files;    // everything else, by path
    int width = 1280;

    void script(const std::string& name, const Assembler& code);
    void text(uint64_t address, std::string_view text);  // in the exe
    int number(std::string_view script) const;
    std::shared_ptr<const nyan::GameFolder> folder() const;
};

// ---- the player --------------------------------------------------------------------------------------------------------

class MadeSaves final : public luca::SaveStorage {
public:
    std::map<std::string, Bytes> files;
    std::vector<std::string> written;  // in their order

    Bytes read(const std::string& name) const override;
    bool write(const std::string& name, ByteSpan data) override;
    bool exists(const std::string& name) const override { return files.count(name) != 0; }
    bool remove(const std::string& name) override { return files.erase(name) != 0; }
};

// Sounds that last as long as their headers say, by the engine's clock.
class MadeSounds final : public luca::SoundOutput {
public:
    explicit MadeSounds(luca::TimeSource& time) : time_(time) {}

    struct One {
        int id = 0;
        bool loop = false;
        double began = 0.0, length = 0.0;
        float gain = 0.0f;
    };
    std::map<int, One> now;       // by handle
    std::vector<int> started;     // all ids, in their order
    luca::GameFiles* files = nullptr;

    bool sounding(int id) const;
    int start(const luca::SoundFile& file, int id, bool loop) override;
    bool running(int handle) override { return now.count(handle) != 0; }
    bool ended(int handle) override;
    luca::OggTags tags(int handle) override;
    void setLevel(int handle, float gain, float pan) override;
    void stop(int handle) override { now.erase(handle); }

private:
    luca::TimeSource& time_;
    int next_ = 1;
};

// The program around the engine. It takes note of what is alive and of anything that can't be right.
class MadeHost final : public luca::EngineHost {
public:
    MadeHost();
    ~MadeHost() override;

    struct Time final : luca::TimeSource {
        double now = 1000.0;
        double milliseconds() override { return now += 0.001; }  // what does as much as fits into a time comes to an end
        void sleep(int milliseconds) override;
    };
    Time time;
    MadeSounds sounds{time};
    std::map<uint32_t, std::pair<int, int>> pictures;  // with those of the targets
    std::map<uint32_t, luca::RenderTarget> targets;
    std::set<uint32_t> empty;  // had something in them when they were lost, and nothing since
    std::vector<std::string> lines;
    std::vector<luca::DrawPass> passes;  // of the last frame
    std::vector<std::string> faults;
    std::vector<std::string> screenshots;
    float vibration = 0.0f;
    bool over = false;
    int width = 0, height = 0;  // the screen's

    void lose();  // the device's pictures are gone; TextureStore::restore() makes them again

    void createPicture(uint32_t id, int width, int height, int8_t format, const uint8_t* pixels) override;
    void updatePicture(uint32_t id, int x, int y, int width, int height, const uint8_t* pixels, int pitch) override;
    void updateMoviePicture(uint32_t id, const MoviePlanes& planes) override;
    void destroyPicture(uint32_t id) override;
    void createTarget(const luca::RenderTarget& target) override;
    void destroyTarget(const luca::RenderTarget& target) override;
    void run(const std::vector<luca::DrawPass>& more) override;
    std::vector<uint8_t> readTarget(uint32_t target) override;
    luca::SoundOutput& soundOutput() override { return sounds; }
    void log(const std::string& line) override { lines.push_back(line); }
    int64_t wallClock() override { return 1735689600; }
    void present() override { time.now += 1000.0 / 60.0; }
    void quit() override { over = true; }
    void vibrate(float strength) override { vibration = strength; }
    void setWindowTitle(const std::string&) override {}
    void screenshot(const std::string& name, const std::vector<uint8_t>&) override { screenshots.push_back(name); }

private:
    void fill(uint32_t id) { blank_.erase(id), empty.erase(id); }
    std::set<uint32_t> blank_;  // made without pixels, and nothing drawn into them yet
};

// Plays a made-up game: the engine and its frames, keys, mouse and fingers.
class MadePlay {
public:
    explicit MadePlay(const MadeGame& game, std::shared_ptr<MadeSaves> saves = nullptr, size_t room = 0);  // EngineSetup::room
    ~MadePlay();

    std::shared_ptr<MadeSaves> saves;
    MadeHost host;
    std::unique_ptr<luca::Engine> engine;
    std::function<void()> eachFrame;  // before each one
    int losesEvery = 0;               // so many frames, the device's pictures are gone; 0: never

    luca::Engine* operator->() { return engine.get(); }
    void frames(int count);
    // Goes on until it is true; false if that takes more frames than `most`.
    bool until(const std::function<bool()>& what, int most = 2000);
    void hold(luca::Key key, bool down);
    void press(luca::Key key, int frames = 3);  // and as many frames after it
    void click(float x, float y, luca::Mouse::Button button = luca::Mouse::Left);
    void tap(float x, float y, int id = 1);     // with a finger
    void swipe(float x, float y, float toX, float toY, int frames = 6);  // and lets go
    bool open(const luca::Task& task);          // it is started, and what it hangs on, too
    bool toTitle();                             // from the start, or out of the story
    bool newGame();                             // the title's first entry, until its script stands at a message
    // From the title: this script from its start.
    bool play(int script, int place = 0);
    bool inScript(int32_t place);               // waits until the script stands there
    bool messageShown();
    bool messageStands();  // now                        // waits until the next message is typed to its end and wants to be read
    bool goOn();                                // that, then Enter, and the script goes on
    bool playToEnd();                           // Enter now and then until the scenario is over, then to the title
    // The quick save from where the story stands, and the load of it from there or from the title.
    bool quickSave();
    bool quickLoad();
    // The question that is asked, or comes within a second, is answered and gone.
    bool answer(bool yes);
    std::string state() { return engine->whatRuns(); }
    // True if the host has noted no fault since the last time; else they are printed.
    bool noFaults(const std::string& where);

private:
    void frame();
    void sayYes(int turn);
    int turns_ = 0;
};

// The games the tests play: all there are rules for, or those main.cpp was asked for.
extern std::vector<luca::LucaGame> madeGames;
std::string nameOf(luca::LucaGame game);

}  // namespace luca_tests

#include "nyan/render/luca_session.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <ctime>
#include <deque>
#include <exception>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "luca/renderer.hpp"
#include "nyan/audio/mixer.hpp"
#include "nyan/common/error.hpp"
#include "nyan/luca/display_time.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader_sounds.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_output.hpp"
#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::render {

namespace {

// ---- the game's folder -----------------------------------------------------------------------------------------------

// Opens files for whoever asks, on a stack the platform knows. On Android a folder is asked for its files through Java, and
// Java can't be called from the engine's tasks: they run on stacks of their own (fibers), which it takes for an overflow. A
// thread that has called it once must not end without saying so either, so one thread does this for as long as the program
// runs.
class FolderThread {
public:
    static FolderThread& get() {
        static auto* one = new FolderThread;  // never destroyed: its thread never ends
        return *one;
    }

    void run(const std::function<void()>& job) {
        std::unique_lock guard(lock_);
        Job entry{&job, {}, false};
        jobs_.push_back(&entry);
        wake_.notify_all();
        done_.wait(guard, [&] { return entry.done; });
        guard.unlock();
        if (entry.error) std::rethrow_exception(entry.error);
    }

private:
    struct Job {
        const std::function<void()>* work;
        std::exception_ptr error;
        bool done;
    };

    FolderThread() {
        std::thread([this] {
            std::unique_lock guard(lock_);
            while (true) {
                wake_.wait(guard, [&] { return !jobs_.empty(); });
                Job& job = *jobs_.front();
                jobs_.pop_front();
                guard.unlock();
                try {
                    (*job.work)();
                } catch (...) {
                    job.error = std::current_exception();
                }
                guard.lock();
                job.done = true;
                done_.notify_all();
            }
        }).detach();
    }

    std::mutex lock_;
    std::condition_variable wake_, done_;
    std::deque<Job*> jobs_;
};

class AnyStackFolder final : public GameFolder {
public:
    explicit AnyStackFolder(std::unique_ptr<GameFolder> folder) : folder_(std::move(folder)), owner_(std::this_thread::get_id()) {}

    std::vector<std::string> list() const override {
        return ask<std::vector<std::string>>([&] { return folder_->list(); });
    }
    std::vector<std::string> listDir(const std::string& name) const override {
        return ask<std::vector<std::string>>([&] { return folder_->listDir(name); });
    }
    std::unique_ptr<RandomAccessFile> open(const std::string& name) const override {
        return ask<std::unique_ptr<RandomAccessFile>>([&] { return folder_->open(name); });
    }
    std::string displayName() const override { return folder_->displayName(); }

private:
    template <typename Result, typename Ask>
    Result ask(const Ask& question) const {
        if (!luca::Fiber::onOwnStack() && std::this_thread::get_id() == owner_) return question();
        Result result;
        FolderThread::get().run([&] { result = question(); });
        return result;
    }

    std::unique_ptr<GameFolder> folder_;
    std::thread::id owner_;
};

// Saves of a run that keeps none.
class MemorySaves final : public luca::SaveStorage {
public:
    Bytes read(const std::string& name) const override {
        const auto it = files_.find(name);
        return it == files_.end() ? Bytes{} : it->second;
    }
    bool write(const std::string& name, ByteSpan data) override {
        files_[name].assign(data.begin(), data.end());
        return true;
    }
    bool exists(const std::string& name) const override { return files_.count(name) != 0; }
    bool remove(const std::string& name) override { return files_.erase(name) != 0; }

private:
    std::map<std::string, Bytes> files_;
};

// ---- keys ------------------------------------------------------------------------------------------------------------

// What a key of Windows stands for (Kanon.exe 0x140286000, CARTAGRA.exe 0x1402e8fb0); 0 = nothing.
uint64_t keyBits(int vk) {
    using luca::Key;
    constexpr std::array<Key, 10> kDigits = {Key::Digit0, Key::Digit1, Key::Digit2, Key::Digit3, Key::Digit4,
                                             Key::Digit5, Key::Digit6, Key::Digit7, Key::Digit8, Key::Digit9};
    if ('0' <= vk && vk <= '9') return bit(kDigits[static_cast<size_t>(vk - '0')]);
    if (0x70 <= vk && vk <= 0x77) return bit(static_cast<Key>(static_cast<int>(Key::F1) + (vk - 0x70)));
    switch (vk) {
    case 0x26: case 0x68: return bit(Key::Up);
    case 0x27: case 0x66: return bit(Key::Right);
    case 0x28: case 0x62: return bit(Key::Down);
    case 0x25: case 0x64: return bit(Key::Left);
    case 0x0d: return bit(Key::Decide);
    case 0x11: case 0xa2: case 0xa3: return bit(Key::Ctrl);
    case 0x20: return bit(Key::Space);
    case 0x09: return bit(Key::Tab);
    case 0x1b: return bit(Key::Escape);
    case 0x21: case 0x69: return bit(Key::PageUp);
    case 0x22: case 0x63: return bit(Key::PageDown);
    case 0x2e: return bit(Key::Delete);
    case 'V': return bit(Key::V);
    case 'H': return bit(Key::H);
    case 'L': return bit(Key::L);
    case 'Q': return bit(Key::Q);
    case 'W': return bit(Key::W);
    case 'E': return bit(Key::E);
    case 'A': return bit(Key::A);
    case 'S': return bit(Key::S);
    case 'D': return bit(Key::D);
    case 'Z': return bit(Key::Z);
    case 'X': return bit(Key::X);
    case 'C': return bit(Key::C);
    case 'M': return bit(Key::M);
    default: return 0;
    }
}
// Alt, the Windows keys and the menu key: no other key counts while one of them is held.
bool isSystemKey(int vk) { return vk == 0x12 || vk == 0xa4 || vk == 0xa5 || vk == 0x5b || vk == 0x5c || vk == 0x5d; }

constexpr int kForcedSkip = 0x10000;  // a key of its own for setForceSkip()

// Windows' own values for a double click; the exe's window takes its messages.
constexpr double kDoubleClickMs = 500.0;
constexpr float kDoubleClickPixels = 2.0f;

// The line of text the platform asks for, as one of Session's dialogs.
class LineDialog final : public luca::TextField {
public:
    void open(const std::string& text, const Box&, size_t maxBytes) override {
        dialog_ = Session::Dialog{};
        dialog_.serial = ++serial_;
        dialog_.input = true;
        dialog_.value = text;
        // The limit is in bytes, a dialog's in characters: none is shorter than a byte, and EditBox cuts what is too long.
        dialog_.maxChars = maxBytes > 0 ? static_cast<int32_t>(maxBytes - 1) : 0;
        open_ = true;
        answered_ = false;
        asked_ = 0;
    }
    bool edit(std::string& text) override {
        if (!answered_ || asked_ < 2) {
            ++asked_;
            return true;
        }
        text = dialog_.value;
        return false;
    }
    void close() override { open_ = false; }

    std::optional<Session::Dialog> dialog() const {
        if (!open_ || answered_) return std::nullopt;
        return dialog_;
    }
    // Cancelled, the text stays as it was, as with the exe's Escape.
    void answer(bool ok, const std::string& text) {
        if (!open_ || answered_) return;
        answered_ = true;
        if (!ok) return;
        dialog_.value.clear();
        for (const char c : text) {
            if (c != '\r' && c != '\n') dialog_.value += c;
        }
    }

private:
    Session::Dialog dialog_;
    uint32_t serial_ = 0;
    bool open_ = false, answered_ = false;
    int asked_ = 0;
};

// ---- the session -----------------------------------------------------------------------------------------------------

class LucaSession final : public Session, private luca::EngineHost {
public:
    LucaSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer, Options options)
        : sound_(mixer ? mixer->outputRate() : 48000), time_(systemTime_) {
#ifdef __ANDROID__
        pointer_ = LucaPointer::Finger;
#endif
        const auto shared = std::make_shared<AnyStackFolder>(std::move(folder));
        const std::string exeName = luca::findLucaExe(*shared);
        if (exeName.empty()) fail("No Luca System game in this folder");
        const luca::ExeImage exe(shared->open(exeName), exeName);
        title_ = exe.version().text("ProductName");
        if (title_.empty()) title_ = shared->displayName();
        shaders_ = luca::drawRulesFor(luca::identifyExe(exe).game).shaders;
        renderer_ = std::make_unique<luca::Renderer>(shaders_);

        luca::EngineSetup setup;
        setup.folder = shared;
        if (options.saveDirectory.empty()) setup.saves = std::make_shared<MemorySaves>();
        else setup.saves = std::make_shared<luca::FolderSaveStorage>(options.saveDirectory);
        if (!options.saveDirectory.empty()) screenshots_ = std::filesystem::path(options.saveDirectory) / "screenshot";
        setup.host = this;
        setup.time = &time_;
        time_.onMadeUpSleep = [this](int milliseconds) {
            std::this_thread::sleep_for(std::chrono::microseconds(200));  // a film's pictures are decoded meanwhile
            sound_.passSilently(milliseconds);
        };
        engine_ = std::make_unique<luca::Engine>(std::move(setup));
        renderer_->setBackBuffer(engine_->width, engine_->height);
        engine_->clock->setRefreshRate(static_cast<int>(std::lround(time_.refreshRate())));
        if (pointer_ == LucaPointer::Finger) engine_->input->device = luca::Device::Touch;
        sound_.setData(luca::LoaderSounds::data(*engine_->loader));
        if (mixer) sound_.attach(*mixer);

        // The engine's main loop, on a stack of its own: present() leaves it where the exe waits for the display, so that what
        // comes after Present (the clock) runs when the display has taken the picture. The exe's main thread has 1 MiB, too.
        loop_.standForThread();
        startLoop();
    }

    ~LucaSession() override {
        sound_.onSound = nullptr;
        sound_.detach();
        // First the loop's stack, which stands in the middle of a frame, then the engine.
        loop_.destroy();
        engine_.reset();
    }

    luca::Engine& game() { return *engine_; }
    LucaFrameTime frameTime() const { return frameTime_; }
    void setPaced(bool on) { alwaysPaced_ = on; }
    void onSound(std::function<void(const std::string&)> told) { sound_.onSound = std::move(told); }

    // ---- Session

    Engine engine() const override { return Engine::Luca; }
    std::string title() const override { return title_; }
    int screenWidth() const override { return engine_->width; }
    int screenHeight() const override { return engine_->height; }
    void setLog(std::function<void(const std::string&)> log) override {
        std::lock_guard guard(logLock_);
        log_ = std::move(log);
    }

    // The exe draws a frame for every picture of the display, whatever its rate. Here that is the player's choice, for a
    // display of 90 Hz and more: it takes a device's battery.
    bool supportsSmoothMotion() const override { return true; }
    void setSmoothMotion(bool on) override {
        smooth_ = on;
        applyRate();
    }
    bool smoothMotion() const override { return smooth_; }

    void frame(int width, int height, GLuint target) override {
        // The app's menu stops the pictures and the sound without a suspend(), some frames after releaseHeld().
        const double now = systemTime_.milliseconds();
        if (held_ && now - lastFrame_ > 100.0) time_.dropGap();
        if (held_ && now - *held_ > 1000.0) held_.reset();
        time_.setMadeUp(false);
        paced_ = true;
        time_.frameBegins();
        turn();
        renderFrame(width, height, target);
        time_.frameLeaves();
    }

    void step() override {
        // Nobody waits for the display here: the loader gets the time it would have had.
        for (int i = 0; i < 5000 && !engine_->loader->settled(); ++i) std::this_thread::sleep_for(std::chrono::microseconds(200));
        time_.setMadeUp(true);
        paced_ = alwaysPaced_;
        time_.frameBegins();
        turn();
        time_.frameLeaves();
        sound_.passSilently(1000.0 / time_.refreshRate());
    }

    void renderFrame(int width, int height, GLuint target) override {
        width_ = width;
        height_ = height;
        renderer_->present(target, width, height);
    }

    uint64_t frameNumber() const override { return frames_; }

    void pointerMove(float x, float y) override {
        const luca::Point at = place(x, y);
        if (pointer_ == LucaPointer::Mouse) {
            engine_->input->mouse.moveTo(at.x, at.y);
        } else if (finger_) {
            engine_->input->pointers.touchMove(kFinger, at.x, at.y);
        } else {
            // A finger that hovers (a gesture of the app) points like a mouse. But the app also moves here right before a
            // press, which is a finger's: turn() decides.
            hover_ = at;
        }
    }

    void mouseButton(int button, bool down, float x, float y) override {
        if (down) engine_->loader->expectPage();
        const luca::Point at = place(x, y);
        auto& input = *engine_->input;
        if (button == 1 && pointer_ == LucaPointer::Finger) {
            hover_.reset();
            if (down) input.pointers.touchDown(kFinger, at.x, at.y);
            else if (finger_) {
                input.pointers.touchMove(kFinger, at.x, at.y);
                input.pointers.touchUp(kFinger);
            }
            finger_ = down;
            return;
        }
        const luca::Mouse::Button which = button == 1   ? luca::Mouse::Left
                                          : button == 3 ? luca::Mouse::Right
                                          : button == 2 ? luca::Mouse::Middle
                                          : button == 4 ? luca::Mouse::Back
                                                        : luca::Mouse::Forward;
        hover_.reset();
        input.mouse.moveTo(at.x, at.y);
        input.mouse.setButton(which, down);
        buttons_[which] = down;
        if (!down) return;
        const double now = systemTime_.milliseconds();
        const bool again = which == lastButton_ && now - lastPress_ <= kDoubleClickMs &&
                           std::fabs(x - lastX_) <= kDoubleClickPixels && std::fabs(y - lastY_) <= kDoubleClickPixels;
        if (again) input.mouse.doubleClick(which);
        lastButton_ = which;
        lastPress_ = again ? 0.0 : now;  // a third one begins anew
        lastX_ = x;
        lastY_ = y;
    }

    void wheel(int steps) override {
        // The engine counts towards the user.
        if (steps != 0) engine_->input->mouse.turnWheel(-steps);
    }

    void key(int vk, bool down) override {
        if (down) engine_->loader->expectPage();
        if (isSystemKey(vk)) engine_->input->keys.setSystemKey(down);
        else if (const uint64_t bits = engine_->game == luca::LucaGame::LittleBusters ? luca::earlyKeyBits(vk) : keyBits(vk)) engine_->input->keys.setKey(vk, bits, down);
        // The exe reads the whole keyboard besides (Kanon.exe 0x140286000), for the few keys that are asked for by themselves.
        engine_->input->keys.setCode(vk, down);
    }

    void cancelPress() override {
        if (finger_) {
            engine_->input->pointers.cancelTouches();
            finger_ = false;
        } else {
            // A mouse button that goes up beside everything clicks on nothing.
            if (!buttons_[luca::Mouse::Left]) return;
            engine_->input->mouse.moveTo(-1.0f, -1.0f);
            engine_->input->mouse.setButton(luca::Mouse::Left, false);
            buttons_[luca::Mouse::Left] = false;
        }
    }

    // The engine draws its dialogs itself. Only the line the player writes to a save (CARTAGRA.exe) is the platform's.
    std::optional<Dialog> dialog() override { return line_.dialog(); }
    void answerDialog(bool ok, const std::string& text) override { line_.answer(ok, text); }

    void setSkip(bool on) override { engine_->setSkip(on); }
    void setAuto(bool on) override { engine_->setAuto(on); }
    // Ctrl, which skips what hasn't been read, too.
    void setForceSkip(bool on) override { engine_->input->keys.setKey(kForcedSkip, bit(luca::Key::Ctrl), on); }

    bool inStory() const override { return engine_->inStory(); }
    bool returnToTitle() override { return engine_->returnToTitle(); }
    bool openSettings() override { return engine_->openOptions(); }

    void suspend() override {
        releaseHeld();
        engine_->suspend();
        // Until the next frame(). Nothing happens meanwhile, so for the engine no time passes.
        time_.pause();
    }

    void releaseHeld() override {
        held_ = systemTime_.milliseconds();
        engine_->input->keys.releaseAll();
        if (finger_) engine_->input->pointers.cancelTouches();
        finger_ = false;
        auto& mouse = engine_->input->mouse;
        if (buttons_[luca::Mouse::Left]) mouse.setButton(luca::Mouse::Left, false);
        if (buttons_[luca::Mouse::Right]) mouse.setButton(luca::Mouse::Right, false);
        if (buttons_[luca::Mouse::Middle]) mouse.setButton(luca::Mouse::Middle, false);
        buttons_ = {};
    }

    void windowActive(bool active) override {
        // Windows' keys belong to the window in front.
        if (!active) engine_->input->keys.releaseAll();
    }

    bool quitRequested() const override { return quit_; }

    std::vector<std::string> languages() const override {
        std::vector<std::string> names;
        for (const luca::Language language : engine_->languages()) {
            names.push_back(language == luca::Language::Japanese  ? "日本語"
                            : language == luca::Language::English ? "English"
                                                                  : "中文");
        }
        if (names.size() < 2) names.clear();
        return names;
    }
    int language() const override {
        const std::vector<luca::Language> all = engine_->languages();
        const auto it = std::find(all.begin(), all.end(), engine_->language);
        return it == all.end() ? 0 : static_cast<int>(it - all.begin());
    }
    void setLanguage(int index) override {
        const std::vector<luca::Language> all = engine_->languages();
        if (index >= 0 && static_cast<size_t>(index) < all.size()) engine_->setLanguage(all[static_cast<size_t>(index)]);
    }

    // ---- beyond Session

    void setRefreshRate(double hertz) {
        display_ = hertz >= 1.0 ? hertz : 60.0;
        applyRate();
    }
    void setPointer(LucaPointer pointer) {
        if (pointer == pointer_) return;
        releaseHeld();
        hover_.reset();
        pointer_ = pointer;
    }
    float vibration() const { return vibration_; }
    std::optional<std::pair<int, int>> takePointerWarp() {
        const std::optional<luca::Point> wish = engine_->input->takeCursorWish();
        if (!wish || width_ <= 0 || height_ <= 0) return std::nullopt;
        const luca::Letterbox box = luca::letterbox(width_, height_, engine_->width, engine_->height);
        // The middle of the picture's pixel, so that place() leads back to it.
        const float x = box.x + (wish->x + 0.5f) * static_cast<float>(box.w) / static_cast<float>(engine_->width);
        const float y = box.y + (wish->y + 0.5f) * static_cast<float>(box.h) / static_cast<float>(engine_->height);
        return std::pair{static_cast<int>(x), static_cast<int>(y)};
    }
    bool cursorHidden() const { return engine_->input->mouse.cursorHidden(); }
    bool startScript(const std::string& name, int place) {
        luca::ScriptLibrary& scripts = engine_->scriptMachine().scripts();
        const int number = scripts.numberOf(name);
        if (number >= 0) wanted_ = {number, place};
        return number >= 0;
    }
    void setAtStart(int variable, int value) { variables_.emplace_back(variable, value); }

private:
    static constexpr int64_t kFinger = 1;

    static double threadTime() {
        std::timespec t{};
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
        return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) / 1e6;
    }

    // Android can take the GL context away while nothing is drawn, and the app gets a new, empty one: the engine makes all
    // of its pictures again, as the exe does for a lost device.
    void checkContext() {
        const double now = systemTime_.milliseconds();
        const bool gap = now - lastFrame_ > 100.0;  // it doesn't happen between one frame and the next
        lastFrame_ = now;
        if (!gap) return;
        if (renderer_->alive()) return engine_->textures->dropKept();
        renderer_->forget();
        renderer_ = std::make_unique<luca::Renderer>(shaders_);
        renderer_->setBackBuffer(engine_->width, engine_->height);
        engine_->textures->restore();
        log("Luca System: a new GL context, the pictures were made again");
    }

    void applyRate() {
        time_.setRefreshRate(smooth_ || display_ < 76.0 ? display_ : 60.0);
        engine_->clock->setRefreshRate(static_cast<int>(std::lround(time_.refreshRate())));
    }

    // One turn of the engine's main loop, from where it waits for the display to the next time it does.
    void turn() {
        checkContext();
        if (hover_) engine_->input->mouse.moveTo(hover_->x, hover_->y);
        hover_.reset();
        presented_ = false;
        ++frames_;
        // Something in the engine that gives its frame away outside of the tasks does nothing in the exe.
        try {
            const double began = systemTime_.milliseconds(), worked = threadTime(), decoded = engine_->textures->decodingTime();
            sending_ = 0.0;
            while (!presented_ && loop_.canRun()) loop_.run();
            if (paced_) renderer_->compileNext();
            frameTime_ = {systemTime_.milliseconds() - began, threadTime() - worked, engine_->textures->decodingTime() - decoded, sending_};
        } catch (...) {
            // The caller is told. Should it go on all the same (the app does), the next frame begins the loop anew instead of
            // showing the same picture for ever.
            if (!quit_) startLoop();
            throw;
        }
    }

    void startLoop() {
        loop_.create(0x100000, [this] {
            while (!quit_) {
                if (wanted_ && engine_->playScript(wanted_->first, wanted_->second)) {
                    for (const auto& [number, value] : variables_) engine_->script().setVariable(number, value);
                    wanted_.reset();
                }
                engine_->frame();
            }
        });
    }

    luca::Point place(float x, float y) const {
        if (width_ <= 0 || height_ <= 0) return {-1.0f, -1.0f};  // nothing to point at before the first picture
        const luca::PicturePoint p = luca::windowToPicture(x, y, width_, height_, engine_->width, engine_->height);
        return {p.x, p.y};
    }

    // ---- EngineHost

    void createPicture(uint32_t id, int width, int height, int8_t format, const uint8_t* pixels) override {
        const double began = systemTime_.milliseconds();
        renderer_->createPicture(id, width, height, format, pixels);
        sending_ += systemTime_.milliseconds() - began;
    }
    void updatePicture(uint32_t id, int x, int y, int width, int height, const uint8_t* pixels, int pitch) override {
        const double began = systemTime_.milliseconds();
        renderer_->updatePicture(id, x, y, width, height, pixels, pitch);
        sending_ += systemTime_.milliseconds() - began;
    }
    void updateMoviePicture(uint32_t id, const MoviePlanes& p) override {
        renderer_->updateYuv(id, luca::YuvPicture{p.width, p.height, p.y, p.u, p.v, p.yPitch, p.uPitch, p.vPitch});
    }
    void destroyPicture(uint32_t id) override { renderer_->destroyPicture(id); }
    void createTarget(const luca::RenderTarget& target) override { renderer_->createTarget(target); }
    void destroyTarget(const luca::RenderTarget& target) override { renderer_->destroyTarget(target); }
    void run(const std::vector<luca::DrawPass>& passes) override {
        if (engine_) engine_->textures->prepare(passes);
        renderer_->run(passes);
    }
    bool preparesPictures() const override { return true; }
    // A screen's worth. Runs that don't go by real time make their pictures in the frame that opens them.
    size_t pictureBytesAFrame() const override {
        return paced_ && engine_ ? static_cast<size_t>(engine_->width) * static_cast<size_t>(engine_->height) * 4 : 0;
    }
    std::vector<uint8_t> readTarget(uint32_t id) override { return renderer_->read(id); }

    luca::SoundOutput& soundOutput() override { return sound_; }

    void log(const std::string& line) override {
        std::lock_guard guard(logLock_);
        if (log_) log_(line);
    }
    // The exe has the folder beside itself; the game's own folder is only read here.
    void screenshot(const std::string& name, const std::vector<uint8_t>& png) override {
        if (screenshots_.empty() || !luca::FolderSaveStorage(screenshots_).write(name, png)) log("no screenshot kept: " + name);
    }
    int64_t wallClock() override {
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_r(&now, &local);
        return static_cast<int64_t>(now) + local.tm_gmtoff;
    }
    void present() override {
        presented_ = true;
        luca::Fiber::leaveThread();
    }
    void quit() override { quit_ = true; }
    void vibrate(float strength) override { vibration_ = strength; }
    void setWindowTitle(const std::string& title) override { title_ = title; }
    luca::TextField* textField() override { return &line_; }

    luca::SystemTime systemTime_;
    luca::DrawRules::Shaders shaders_{};
    std::unique_ptr<luca::Renderer> renderer_;
    double display_ = 60.0;  // its rate
    bool smooth_ = false;
    std::optional<double> held_;  // when releaseHeld() was called
    double lastFrame_ = 0.0;  // when a turn began last
    luca::SoundMixer sound_;
    luca::DisplayTime time_;
    LineDialog line_;
    std::unique_ptr<luca::Engine> engine_;
    luca::Fiber loop_;

    std::string title_;
    std::filesystem::path screenshots_;  // empty: none are kept
    std::mutex logLock_;
    std::function<void(const std::string&)> log_;
    bool presented_ = false;
    std::vector<std::pair<int, int>> variables_;  // set when that script begins
    std::optional<std::pair<int, int>> wanted_;  // a script to play and the place in it, once the title is open
    bool quit_ = false;
    uint64_t frames_ = 0;
    LucaFrameTime frameTime_;  // of the last turn's work
    double sending_ = 0.0;     // of its pictures, in milliseconds
    bool paced_ = false, alwaysPaced_ = false;
    int width_ = 0, height_ = 0;  // of the last picture
    float vibration_ = 0.0f;

    LucaPointer pointer_ = LucaPointer::Mouse;
    bool finger_ = false;                // the left button is a finger on the screen
    std::optional<luca::Point> hover_;   // where the pointer has been moved without a press, until the next frame
    std::array<bool, 5> buttons_{};      // of the mouse, as reported
    luca::Mouse::Button lastButton_ = luca::Mouse::Middle;
    double lastPress_ = 0.0;
    float lastX_ = 0.0f, lastY_ = 0.0f;
};

LucaSession& sessionOf(Session& session) {
    if (session.engine() != Engine::Luca) fail("Not a Luca System session");
    return static_cast<LucaSession&>(session);
}

}  // namespace

std::unique_ptr<Session> createLucaSession(std::unique_ptr<GameFolder> folder, audio::Mixer* mixer, Session::Options options) {
    return std::make_unique<LucaSession>(std::move(folder), mixer, std::move(options));
}

luca::Engine& lucaEngine(Session& session) { return sessionOf(session).game(); }
void lucaSetRefreshRate(Session& session, double hertz) { sessionOf(session).setRefreshRate(hertz); }
void lucaSetPointer(Session& session, LucaPointer pointer) { sessionOf(session).setPointer(pointer); }
float lucaVibration(Session& session) { return sessionOf(session).vibration(); }
std::optional<std::pair<int, int>> lucaTakePointerWarp(Session& session) { return sessionOf(session).takePointerWarp(); }
bool lucaStartScript(Session& session, const std::string& name, int place) { return sessionOf(session).startScript(name, place); }
void lucaSetVariable(Session& session, int variable, int value) { sessionOf(session).setAtStart(variable, value); }
std::string lucaMemory(Session& session) {
    luca::Engine& engine = sessionOf(session).game();
    return engine.textures->list() + engine.loader->list();
}
LucaFrameTime lucaFrameTime(Session& session) { return sessionOf(session).frameTime(); }
void lucaPacePictures(Session& session, bool on) { sessionOf(session).setPaced(on); }
void lucaOnSound(Session& session, std::function<void(const std::string&)> told) { sessionOf(session).onSound(std::move(told)); }
bool lucaCursorHidden(Session& session) { return sessionOf(session).cursorHidden(); }

}  // namespace nyan::render

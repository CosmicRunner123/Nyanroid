#pragma once

// The Luca System engine without a window, for nyan-cli's `run` and `playall`.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "nyan/luca/display_time.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/sound_output.hpp"

namespace nyan::cli {

using namespace nyan::luca;

// The mixer without being known as one: a film then plays without its sound, for which it would wait in real time.
class MixerBehind final : public SoundOutput {
public:
    explicit MixerBehind(SoundMixer& mixer) : mixer_(mixer) {}
    int start(const SoundFile& file, int id, bool loop) override {
        const int handle = mixer_.start(file, id, loop);
        if (onSound) {
            static constexpr const char* kArchives[] = {"music", "effect", "voice", "system"};
            onSound(std::string(kArchives[static_cast<int>(file.archive)]) + " " + std::to_string(id) + (loop ? " loops" : "") +
                    (handle == 0 ? ": can't be played" : ""));
            loudest_[handle] = {id, 0.0f};
        }
        return handle;
    }
    bool running(int handle) override { return mixer_.running(handle); }
    bool ended(int handle) override { return mixer_.ended(handle); }
    OggTags tags(int handle) override { return mixer_.tags(handle); }
    void setLevel(int handle, float gain, float pan) override {
        if (onSound) loudest_[handle].second = std::max(loudest_[handle].second, gain);
        mixer_.setLevel(handle, gain, pan);
    }
    void stop(int handle) override {
        if (onSound) onSound("  end of " + std::to_string(loudest_[handle].first) + ", at most " + std::to_string(loudest_[handle].second));
        mixer_.stop(handle);
    }
    std::function<void(const std::string&)> onSound;

private:
    std::map<int, std::pair<int, float>> loudest_;
    SoundMixer& mixer_;
};

class HeadlessHost final : public EngineHost {
public:
    explicit HeadlessHost(DisplayTime& time) : engineTime{*this}, time_(time) {}

    // The engine's clock: what sleeps in the middle of a frame until a sound runs or a picture is decoded gets there.
    struct Time final : TimeSource {
        explicit Time(HeadlessHost& of) : host(of) {}
        // Each look at the clock takes a microsecond: what does as much as fits into 1.5 ms (reading ahead, in a script that
        // goes round in a circle) comes to an end.
        double milliseconds() override { return last = std::max(last + 0.001, host.time_.milliseconds()); }
        void sleep(int milliseconds) override {
            host.time_.sleep(milliseconds);
            host.sound.passSilently(milliseconds);
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        HeadlessHost& host;
        double last = 0.0;
    };
    Time engineTime;

    void createPicture(uint32_t, int, int, int8_t, const uint8_t*) override {}
    void updatePicture(uint32_t, int, int, int, int, const uint8_t*, int) override {}
    void updateMoviePicture(uint32_t, const MoviePlanes&) override {}
    void destroyPicture(uint32_t) override {}
    void createTarget(const RenderTarget& target) override { targets_[target.id] = size_t(target.width) * size_t(target.height) * 4; }
    void destroyTarget(const RenderTarget& target) override { targets_.erase(target.id); }
    void run(const std::vector<DrawPass>& passes) override {
        passes_ += passes.size();
        if (!showPasses) return;
        for (const DrawPass& p : passes) {
            std::printf("  pass to %u %dx%d:", p.target, p.width, p.height);
            for (const DrawCommand& c : p.commands) {
                if (c.kind == DrawCommand::Kind::Clear) std::printf(" clear");
                else if (c.kind == DrawCommand::Kind::Scissor) std::printf(" scissor(%d %d %d %d)", c.scissor[0], c.scissor[1], c.scissor[2], c.scissor[3]);
                else std::printf(" draw(%u of %u, blend %d, program %d)", c.count, c.texture[0], static_cast<int>(c.blend), c.pair);
            }
            std::printf("\n");
        }
    }
    std::vector<uint8_t> readTarget(uint32_t target) override { return std::vector<uint8_t>(targets_[target]); }
    SoundOutput& soundOutput() override { return silentFilms ? static_cast<SoundOutput&>(behind) : sound; }
    void log(const std::string& line) override {
        if (onLog) onLog(line);
        else std::printf("%s\n", line.c_str());
    }
    int64_t wallClock() override { return 1735689600; }  // always the same day, so runs are alike
    void present() override {
        time_.frameLeaves();
        time_.frameBegins();
        sound.passSilently(1000.0 / time_.refreshRate());
    }
    void quit() override { over = true; }
    void vibrate(float) override {}
    void setWindowTitle(const std::string& title) override {
        if (!onLog) std::printf("window title: %s\n", title.c_str());
    }

    std::function<void(const std::string&)> onLog;  // instead of printing
    SoundMixer sound{48000};
    MixerBehind behind{sound};
    bool over = false;
    bool showPasses = false;
    bool silentFilms = false;
    size_t passes() const { return passes_; }

private:
    DisplayTime& time_;
    std::map<uint32_t, size_t> targets_;
    size_t passes_ = 0;
};

class MemorySaves final : public SaveStorage {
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

// `playall <game-dir> ...`; nothing if the arguments are wrong (luca_playall.cpp).
std::optional<int> playAll(const std::vector<std::string>& args);

}  // namespace nyan::cli

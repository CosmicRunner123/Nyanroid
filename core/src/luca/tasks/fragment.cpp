#include "nyan/luca/tasks/fragment.hpp"

#include <span>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kLargeSheet = 0x634f, kLightSheet = 0x6393;  // 2 x 6 cells; one picture
constexpr int kLightMode = 20;                             // DrawParams::mode
constexpr uint64_t kModeName = 0x14049e938;
}  // namespace

// The last three groups move the same picture (exe slip): what is seen of them is the last one.
const std::array<Fragment::Group, 11> Fragment::kFallingGroups = {{
    {0, 2, 2, 15100, 1000},
    {2, 3, 5, 15200, 1000},
    {5, 2, 9, 15300, 1000},
    {7, 3, 10, 15400, 1000},
    {10, 1, 1, 12000, 500},
    {11, 1, 3, 12700, 500},
    {12, 1, 4, 12700, 500},
    {13, 1, 6, 12500, 500},
    {14, 1, 0, 8000, 250},
    {14, 1, 8, 8500, 200},
    {14, 1, 12, 9000, 200},
}};
const std::array<Fragment::Group, 5> Fragment::kRisingGroups = {{
    {0, 64, 0, -20000, 100},
    {64, 32, 0, -15000, 200},
    {96, 16, 0, -10000, 400},
    {112, 8, 0, -5000, 600},
    {120, 8, 0, -3000, 800},
}};

Fragment::Fragment(Engine& engine) : ImageLinkedTask(engine), list_(engine) {}

void Fragment::init() { mode_ = keepValue(kModeName); }

void Fragment::listFiles(FileList& files) {
    files.add(FileKind::Images, kLargeSheet);
    files.add(FileKind::Images, kLightSheet);
}

void Fragment::startFromScript(ScriptVm& script) {
    readPlace(script);
    mode_->in(engine_.script().context()) = script.operands().s8(0);
}

void Fragment::main() {
    for (Image*& picture : pictures_) picture = &addPicture(list_);
    groups_.clear();
    while (groups_.size() < kFallingGroups.size()) groups_.emplace_back(engine_);

    const int mode = mode_->in(engine_.script().context());
    if (mode != kFalling && mode != kRising) return;
    const bool falling = mode == kFalling;
    const std::span<const Group> groups = falling ? std::span<const Group>(kFallingGroups) : std::span<const Group>(kRisingGroups);
    for (size_t i = 0; i < groups.size(); ++i) {
        const Group& group = groups[i];
        SiglusWeather& weather = groups_[i];
        weather.attach(std::span<Image* const>(pictures_).subspan(static_cast<size_t>(group.first), static_cast<size_t>(group.count)));
        weather.picture = falling ? kLargeSheet : kLightSheet;
        if (falling) weather.columns = 2, weather.rows = 6;
        weather.begin(group.count, group.cell, group.periodY, group.scale, group.scale);
        if (!falling)
            for (Image* picture : weather.pictures()) picture->params.mode = kLightMode;
    }
    for (;;) {
        for (size_t i = 0; i < groups.size(); ++i) groups_[i].step();
        Fiber::yield();
    }
}

void Fragment::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

}  // namespace nyan::luca

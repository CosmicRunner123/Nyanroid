#include "nyan/luca/tasks/archive_date.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/script_vm.hpp"

namespace nyan::luca {

namespace {
constexpr int kCells = 11;
}  // namespace

const ArchiveDate::Row ArchiveDate::kDate = {0, 10, 0x61dd, 388, 62, 460.0f};
const ArchiveDate::Row ArchiveDate::kTime = {10, 8, 0x61de, 1090, 52, 464.0f};

ArchiveDate::ArchiveDate(Engine& engine) : ImageLinkedTask(engine), list_(engine) {}

void ArchiveDate::listFiles(FileList& files) {
    files.add(FileKind::Images, kDate.sheet);
    files.add(FileKind::Images, kTime.sheet);
}

void ArchiveDate::startFromScript(ScriptVm& script) {
    readPlace(script);
    date_ = utf16ToUtf8(script.expandedText());
    time_ = utf16ToUtf8(script.expandedText());
}

void ArchiveDate::lay(const Row& row, std::string_view text) {
    for (int i = 0; i < row.count; ++i) {
        const char c = static_cast<size_t>(i) < text.size() ? text[static_cast<size_t>(i)] : '\0';
        if (c == '\0') return;
        Image& picture = *pictures_[static_cast<size_t>(row.first + i)];
        while (!picture.open(row.sheet)) Fiber::yield();
        const int cell = c >= '0' && c <= '9' ? c - '0' : kCells - 1;
        const int width = picture.canvasWidth(), height = picture.canvasHeight();
        picture.setSource(static_cast<float>(width * cell / kCells), 0.0f, static_cast<float>(width / kCells), static_cast<float>(height));
        picture.place[1].put(static_cast<float>(row.x + i * row.step), row.y);
        picture.show();
    }
}

void ArchiveDate::main() {
    for (Image*& picture : pictures_) picture = &addPicture(list_);
    lay(kDate, date_);
    lay(kTime, time_);
    for (;;) Fiber::yield();
}

void ArchiveDate::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

}  // namespace nyan::luca

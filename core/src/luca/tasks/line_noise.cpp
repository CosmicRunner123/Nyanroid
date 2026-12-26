#include "nyan/luca/tasks/line_noise.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

// Every address here is CARTAGRA.exe's.

// 0x140020050. The exe seeds from the performance counter (0x1402ea8d0).
LineNoise::LineNoise(Engine& engine)
    : ImageLinkedTask(engine), random_(static_cast<uint32_t>(static_cast<int64_t>(engine.clock->time().milliseconds() * 10000.0))) {}

void LineNoise::startFromScript(ScriptVm& script) {
    readPlace(script);  // the two that follow are read whatever it says (exe)
    Context& context = *script.asContext();
    width_ = context.operands().i16(200);
    frames_ = context.operands().i16(500) * 60 / 1000;
}

void LineNoise::main() {
    // Whatever place the script has given: it always is this one's lines.
    numbers = {0, 1};
    began_ = engine_.motion.time;
    while (engine_.motion.time - began_ < static_cast<double>(frames_)) Fiber::yield();
}

float LineNoise::shift(int width, int frames, double passed, int random) {
    const int by = width == 0 ? 0 : random % width;
    const double length = static_cast<double>(frames);
    return static_cast<float>((length - passed) * static_cast<double>(by - width / 2) / length);
}

void LineNoise::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    Image& image = engine_.screen().picture(numbers[0], numbers[1]);
    Canvas& canvas = *engine_.canvas;
    const int lines = static_cast<int>(image.height);
    image.prepare();
    canvas.beginBatch(image.params, image.params.texture, lines);
    const float wide = static_cast<float>(image.canvasWidth());
    const int high = image.canvasHeight();
    for (int i = 0; i < high; ++i) {
        const float by = shift(width_, frames_, engine_.motion.time - began_, width_ == 0 ? 0 : random_.next());
        const uint32_t color = image.color[0];
        const float line = static_cast<float>(i);
        const float y = image.drawY() + line;
        canvas.batchRect(image.params, color, color, color, color, image.drawX() + by, y, wide, 1.0f, 0.0f, line, wide, 1.0f);
    }
    canvas.endBatch(image.params);
}

}  // namespace nyan::luca

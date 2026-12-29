// The battle page of Little Busters!, drawn: 0x5750c0. Addresses are LITBUS_WIN32.exe's.

#include <cstdio>
#include <algorithm>
#include <cmath>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/tasks/litbus_battle.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

void LitbusBattle::draw(DrawStep step) {
    // Under a page that covers it nothing is drawn: [0xee00e2], 0x5750dd, 0x5753e0.
    if (engine_.images->lookingAtCg || engine_.images->framesStandStill || !shows_) return;
    if (step == DrawStep::Scene) {
        drawBars();
        lettersRun();
        scene_.draw();
        drawDescriptions();
        return;
    }
    if (step != DrawStep::Message) return;
    drawSaid();
    if (script_->read(0x1887) == 1 && drumsTurn_)
        for (int side = 0; side < 2; ++side) drawDrum(side);
    drawNumbers();
    front_.draw();
    drawStocks();
    for (int side = 0; side < 2; ++side) nameText(side, english() ? 1 : 0).draw(255);
    if (const int black = valueOf(black_); black != 0) plate(0, std::min(black, 255));
    if (const int white = valueOf(white_); white != 0) plate(0xffffff, std::min(white, 255));
}

// How much either has left, and which turn it is. The left one's runs out to the right, the right one's to the left.
void LitbusBattle::drawBars() {
    if (const int whole = variable(0x1ffe); bars_[0] && whole != 0) {
        Image& bar = *bars_[0];
        const float gone = static_cast<float>(battleBarGone(variable(0x1ffc), whole));
        bar.visible = gone < 450.0f;
        if (bar.visible) {
            bar.setSource(bar.sourceX, bar.sourceY, static_cast<float>(static_cast<int>(450.0f - gone)), static_cast<float>(static_cast<int>(bar.height)));
            bar.place[2].x.put(gone);
        }
    }
    if (const int whole = variable(0x1fff); bars_[1] && whole != 0) {
        Image& bar = *bars_[1];
        const float gone = static_cast<float>(battleBarGone(variable(0x1ffd), whole));
        if (gone < 450.0f) {
            bar.setSource(gone + 499.0f, bar.sourceY, static_cast<float>(static_cast<int>(454.0f - gone)), static_cast<float>(static_cast<int>(bar.height)));
            bar.place[2].x.put(2.0f);
        } else {
            bar.visible = false;
        }
    }
    if (turn_) {
        const int turn = variable(0x1817);
        turn_->setSource(0, static_cast<float>((turn >= 0 && turn <= 15 ? turn : 20) * 25), 44, 25);
    }
}

void LitbusBattle::drawDescriptions() {
    for (int side = 0; side < 2; ++side) {
        const Image& box = *descriptionBoxes_[static_cast<size_t>(side)];
        if (!isThere(box)) continue;
        descriptionText(side, english() ? 1 : 0).draw(box.alphaNow(255));
    }
}

void LitbusBattle::drawSaid() {
    if (!groundFrame_) return;
    const int x = static_cast<int>(groundFrame_->place[2].x.value() + 269.0f + 18.0f);
    const int y = static_cast<int>(groundFrame_->place[2].y.value() + 556.0f + 16.0f);
    Text& text = said();
    text.clip = {static_cast<int16_t>(x), static_cast<int16_t>(y), 884, 94};
    text.x = x;
    text.y = y - scrolled_;
    text.draw(255);
    const RunMarks& marks = script().marks;
    const bool hidden = marks.skipping || (marks.autoMode == 1 && engine_.logVoice().readingTime() != 0);
    mark_->color = {hidden ? 0x00ffffffu : 0xffffffffu, hidden ? 0x00ffffffu : 0xffffffffu, hidden ? 0x00ffffffu : 0xffffffffu,
                    hidden ? 0x00ffffffu : 0xffffffffu};
    mark_->setPlace(0x47e, 0x27c);
}

void LitbusBattle::drawDrum(int side) {
    const size_t s = static_cast<size_t>(side);
    const int count = variable(0x186e + side);
    if (count == 0) return;
    const float place = drumPlace_[s];
    const int first = battle_drum::thingAt(place);
    const float gone = std::fmod(place, static_cast<float>(battle_drum::kThing));
    int second = gone == 0.0f ? -1 : first + 1;
    if (second >= count) second = 0;
    const Image& ground = *drumGrounds_[s];
    const int x = static_cast<int>(ground.place[0].x.value()) + 0x42, y = static_cast<int>(ground.place[0].y.value()) + 6;
    const auto strips = [&](int which, bool next) {
        if (which < 0 || which >= battle_drum::kPlaces) return;
        Image* const thing = hands_[s][static_cast<size_t>(which)];
        if (!thing) return;
        thing->prepare();
        for (const battle_drum::Line& line : battle_drum::lines(gone, next))
            thing->drawStrip(255, thing->drawX() + static_cast<float>(x + line.x), thing->drawY() + static_cast<float>(y + line.y), line.u, line.v,
                             std::max(line.width, 1), 1);  // a line of no width is one point (0x467cb5)
    };
    if (first >= battle_drum::kPlaces) return;
    strips(first, false);
    strips(second, true);
}

// The seven numbers on each plate.
void LitbusBattle::drawNumbers() {
    if (!digits_) return;
    digits_->prepare();
    for (int row = 0; row < 7; ++row) {
        drawNumber(variable(0x2000 + 2 * row), 210, 385 + 22 * row);
        drawNumber(variable(0x2001 + 2 * row), 1027, 385 + 22 * row);
    }
}

void LitbusBattle::drawNumber(int value, int x, int y) {
    char text[16];
    std::snprintf(text, sizeof text, "%3d", value);  // 0x79f74c
    for (const char* at = text; *at != 0; ++at, x += 14)
        if (*at >= '0' && *at <= '9')
            digits_->drawStrip(255, static_cast<float>(x), static_cast<float>(y), 960, static_cast<float>(112 + 20 * (*at - '0')), 12, 20);
}

// How often a thing can be used still.
void LitbusBattle::drawStocks() {
    if (variable(0x14a) == 0) return;
    for (int side = 0; side < 2; ++side) drawStock(side);
}

void LitbusBattle::drawStock(int side) {
    if (variable(0x1881 + side) <= 0 || variable(0x1fe2 + side) == -1) return;
    const int kind = variable(0x155 + side);
    const int width = stockPlate_->canvasWidth(), height = stockPlate_->canvasHeight() / 2;
    const Image& ground = *drumGrounds_[static_cast<size_t>(side)];
    const float down = ground.place[0].y.value() + 66.0f + 24.0f;
    stockPlate_->setSource(0, static_cast<float>(kind * height), static_cast<float>(width), static_cast<float>(height));
    stockPlate_->setPlace(ground.place[0].x.value() + 66.0f - static_cast<float>(width / 2) + 2.0f - 5.0f, down);
    stockPlate_->drawPlain(255);
    const int across = stockDigits_->canvasWidth(), row = stockDigits_->canvasHeight() / 40;
    const auto digit = [&](int value, float right) {
        stockDigits_->setSource(0, static_cast<float>((value + kind * 20) * row), static_cast<float>(across), static_cast<float>(row));
        stockDigits_->setPlace(stockPlate_->place[0].x.value() + right, stockPlate_->place[0].y.value() + 10.0f);
        stockDigits_->drawPlain(255);
    };
    digit(variable(0x187f + side), 8.0f);
    digit(variable(0x1881 + side), 36.0f);
}

}  // namespace nyan::luca

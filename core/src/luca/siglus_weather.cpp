#include "nyan/luca/siglus_weather.hpp"

#include <cmath>

#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/siglus_draw.hpp"
#include "nyan/luca/siglus_particle.hpp"
#include "siglus_parts.hpp"

namespace nyan::luca {

using namespace siglus;

namespace {
constexpr float kMsPerFrame = 16.667f;                       // [0x1404a2a44]
constexpr float kFade = 1000.0f;                             // [0x1404a2c0c]: 1/1000 s to come up and to go
constexpr float kGoes = 40000.0f, kGone = 41000.0f;          // [0x1404a2c50], [0x1404a2c54]
}  // namespace

// LUNARiA.exe 0x14035aa70.
void SiglusWeather::attach(std::span<Image* const> pictures) {
    pictures_.assign(pictures.begin(), pictures.end());
    pieces_.assign(pictures.size(), Piece{});
    rows = columns = 1;
    frames_ = 0.0;
}

void SiglusWeather::place(int number) {
    Piece& piece = pieces_[static_cast<size_t>(number)];
    piece.x = static_cast<float>(siglusRand(services_, 0, services_.width));
    piece.y = static_cast<float>(siglusRand(services_, 0, services_.height));
    pictures_[static_cast<size_t>(number)]->place[1].put(piece.x, piece.y);
    setStrength(*pictures_[static_cast<size_t>(number)], 0);
}

// LUNARiA.exe 0x140363ab0.
void SiglusWeather::begin(int count, int cell, int periodY, int scaleX, int scaleY) {
    periodY_ = periodY;
    scaleX_ = scaleX, scaleY_ = scaleY;
    count_ = count;
    cell_ = cell;
    for (Image* image : pictures_) image->drop();
    for (int i = 0; i < count_; ++i) {
        Image& image = *pictures_[static_cast<size_t>(i)];
        image.init();
        image.asked.init = false;
        while (!image.open(picture)) Fiber::yield();
        Piece& piece = pieces_[static_cast<size_t>(i)];
        // The exe can choose the cell by lot, too (+0x24 == 2), but has just written that it does not.
        piece.cell = cell_;
        if (columns > 0 && rows > 0) {
            showCell(image, piece.cell, columns, rows);
            image.setCentre(static_cast<float>(whole(image.width) / 2), static_cast<float>(whole(image.height) / 2));
        }
        SiglusDraw::scaleX(image, scaleX_, 0, 0);
        SiglusDraw::scaleY(image, scaleY_, 0, 0);
        // Not 16.667 here (exe, [0x1404a2a40]).
        piece.age = static_cast<float>(whole(static_cast<float>(siglusRand(services_) % 39001) / 16.666f));
        place(i);
        image.show(0);
    }
    // Half its size beyond the edges. The exe divides by columns and rows even where it is no sheet.
    const Image& first = *pictures_.at(0);
    left_ = (first.canvasWidth() / columns * scaleX_) / -2000;
    right_ = services_.width - left_;
    top_ = (first.canvasHeight() / rows * scaleY_) / -2000;
    bottom_ = services_.height - top_;
}

// LUNARiA.exe 0x140364200.
void SiglusWeather::step() {
    for (int i = 0; i < count_; ++i) {
        Image& image = *pictures_[static_cast<size_t>(i)];
        Piece& piece = pieces_[static_cast<size_t>(i)];
        // The exe first gives it the strength of the first second since begin(); the piece's own one below replaces it always.
        // Likewise it has a way sideways, whose period begin() makes 0: left out.
        const float x = piece.x;
        float y = piece.y;
        if (periodY_ != 0) {
            const float top = static_cast<float>(top_), bottom = static_cast<float>(bottom_), high = static_cast<float>(bottom_ - top_);
            y += piece.age * kMsPerFrame * (1000.0f / static_cast<float>(periodY_));
            if (bottom < y) y = std::fmod(y - top, high) + top;
            if (y < top) y = std::fmod(y - top, high) + bottom;
        }
        image.place[1].put(x, y);

        const float age = piece.age * kMsPerFrame;
        if (age > kFade) {
            setStrength(image, 0xff);
        } else {
            float strength = 255.0f;
            if (age < kFade) {
                if (age <= 0.0f) {
                    strength = 0.0f;
                } else {
                    const float back = (age - 0.0f) - kFade;
                    strength = 255.0f - back * 255.0f * back / kFade / kFade;
                }
            }
            setStrength(image, whole(strength));
        }
        if (age >= kGoes) {
            const float gone = age - kGoes;
            float strength = 0.0f;
            if (gone < kFade) {
                strength = 255.0f;
                if (gone > 0.0f) {
                    const float back = (gone - 0.0f) - kFade;
                    strength = back * 255.0f * back / kFade / kFade + 0.0f;
                }
            }
            setStrength(image, whole(strength));
        }
        if (age >= kGone) {
            place(i);
            piece.age = 0.0f;
        }
        piece.age = static_cast<float>(static_cast<double>(piece.age) + services_.motion.step);
    }
    frames_ += services_.motion.step;
}

}  // namespace nyan::luca

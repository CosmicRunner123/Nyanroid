// How a text appears in LITBUS_WIN32.exe: TextReveal's functions with the arithmetic of 0x4d3680, 0x4d3a80, 0x4d4030 and
// 0x4d3f60. The object is the one of the later games (0x5c bytes, all times in whole frames); what differs: the speed of the
// setting is halved for English but a given one is not, characters go on from skipGlyphs whatever they are, spaces get no
// alpha of their own, and only the last character that has begun is ever half there.

#include <algorithm>
#include <cmath>

#include "nyan/luca/text_layout.hpp"

namespace nyan::luca {

namespace {
bool takesNoTime(char16_t c) { return c == u' ' || c == 0x3000 || c == 0xff3f; }
}  // namespace

// 0x4d3680
void TextReveal::startEarly(int firstLine, int speed) {
    given_ = speed;
    speed_ = speed;
    if (speed < 0) speed_ = language == kTextEnglish ? setting * 8 / 2 : setting * 8;
    if (skipLines != 0) {
        for (int i = firstLine; i < skipLines; ++i) {
            const TextLine& l = line(first_ + i);
            for (int k = 0; k < l.glyphs; ++k) light(l, k);
        }
        line_ = startLine_ = skipLines;
    }
    if (const TextLine& l = line(first_ + startLine_); skipGlyphs == l.glyphs) {
        for (int k = 0; k < l.glyphs; ++k) light(l, k);
        ++skipLines;
        skipGlyphs = 0;
        line_ = startLine_ = skipLines;
    }
    skipGlyphs += extraGlyphs;
    if (skipGlyphs != 0) {
        const TextLine& l = line(first_ + startLine_);
        for (int k = 0; k < skipGlyphs; ++k) light(l, k);
        time_ = static_cast<float>(speed_ * skipGlyphs / 16);
    }
    if (speed_ != 0) lineTime_ = visible(line(first_ + line_)) * speed_ / 16;
    for (int i = skipLines; i < lineCount_; ++i) setAlpha(line(first_ + i), speed_ == 0 ? 0xff : 0);
}

// 0x4d3a80. (Its time is whole; here it need not be.)
void TextReveal::stepEarly(double frames) {
    TextLine& l = line(first_ + line_);
    const TextGlyph* glyphs = l.placed ? &text_->pool_[l.first] : nullptr;
    if (glyphs != nullptr && l.glyphs != 0) {
        const float now = time_ * 16.0f, speed = static_cast<float>(speed_);
        int above = -1;   // base characters passed since the waiting ruby began
        int k = 0;        // characters that have begun
        int partly = 0;   // the last of them
        for (int i = 0; i < l.glyphs; ++i) {
            const TextGlyph& g = glyphs[i];
            if (takesNoTime(g.ch)) continue;
            const float begins = static_cast<float>(speed_ * k);
            if (now < begins) break;
            if (g.ruby == 0) {
                if (begins < now && nextRuby_.at >= 0 && nextRuby_.at + nextRuby_.glyph <= k && nextRuby_.bases < ++above) {
                    nextRuby_.at = -1;
                    above = -1;
                }
                light(l, i);
                ++k;
                partly = i;
                continue;
            }
            if (nextRuby_.at >= 0 && above == nextRuby_.bases) {
                nextRuby_.at = -1;
                above = -1;
            }
            const bool begin = g.colour >> 24 == 0 && nextRuby_.at == -1 && (ruby_.at == -1 || ruby_.at != k);
            if (begin) {
                nextRuby_.at = k;
                nextRuby_.time = 0.0f;
                nextRuby_.glyph = i;
                nextRuby_.bases = g.ruby;
                above = 0;
            }
            for (int j = i; j < l.glyphs; ++j)
                if (glyphs[j].ruby == 0) {
                    if (begin) nextRuby_.count = j - i;
                    i = j - 1;
                    break;
                }
        }
        if (ruby_.at == -1 && nextRuby_.at >= 0) {
            ruby_ = nextRuby_;
            nextRuby_.at = -1;
        }
        if (ruby_.at >= 0 && ruby_.glyph < l.glyphs && glyphs[ruby_.glyph].ruby != 0) {
            ruby_.time = static_cast<float>(static_cast<double>(ruby_.time) + frames);
            const float count = static_cast<float>(ruby_.count), from = static_cast<float>(ruby_.glyph);
            const float there = ((ruby_.time * 16.0f) / speed) / static_cast<float>(ruby_.bases) * count;
            float whole = 0;
            const float part = std::modf(there, &whole);
            if (there < count) {
                for (int i = ruby_.glyph; static_cast<float>(i) < from + there; ++i) light(l, i);
                if (part != 0.0f) light(l, static_cast<int>(from + there), static_cast<int>(part * 255.0f));
            } else {
                ruby_.at = -1;
                for (int i = ruby_.glyph; i < ruby_.glyph + ruby_.count; ++i) light(l, i);
            }
        }
        light(l, partly, std::min(static_cast<int>((std::fmod(now, speed) + 1.0f) * 255.0f / speed), 0xff));
    }
    time_ = static_cast<float>(static_cast<double>(time_) + frames);
    if (time_ < static_cast<float>(lineTime_)) return;
    for (int i = 0; i < l.glyphs; ++i) light(l, i);
    time_ = 0.0f;
    if (pauseAt_ >= 0 && pauseAt_ < lineCount_ && line_ - startLine_ == pauseAt_ - 1) {
        waiting_ = true;
        return;
    }
    ++line_;
    ruby_.at = -1;
    nextRuby_.at = -1;
    if (line_ < lineCount_) lineTime_ = visible(line(first_ + line_)) * speed_ / 16;
    else speed_ = 0;
}

// 0x4d3f60: everything at once, the pause is over too.
bool TextReveal::finishEarly() {
    if (text_ != nullptr)
        for (int i = 0; i < lineCount_; ++i) setAlpha(line(first_ + i), 0xff);
    if (speed_ == 0) return false;
    speed_ = 0;
    time_ = 0.0f;
    lineTime_ = 0;
    line_ = 0;
    waiting_ = false;
    return true;
}

}  // namespace nyan::luca

#include "nyan/luca/rumble.hpp"

#include <algorithm>

namespace nyan::luca {

RumbleRules rumbleRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi:  // UNREAD
        case LucaGame::Cartagra: return RumbleRules::cartagra();
        case LucaGame::Lunaria: return RumbleRules::lunaria();
        case LucaGame::SnowGlobe:  // UNREAD
        case LucaGame::Air: return RumbleRules::air();
        case LucaGame::Loopers: return RumbleRules::lunaria();        // not checked in LOOPERS.exe
        case LucaGame::SummerPocketsRB: return RumbleRules::air();
            // guess: as AIR.exe and LUNARiA.exe, not checked in SummerPocketsRB.exe. Data: what begins a shake (0x1401960f0, 0x1401966b0) is as long as theirs,
            // not as CARTAGRA.exe's; Kanon.exe alone counts frames.
        default: return RumbleRules::kanon();
    }
}

// Kanon.exe 0x140058bf0: every strength goes to the controller again in every frame there; the host hears of changes.
// Nothing left of it also ends the count (0x140bfb524 = 0).
void PadRumble::motors(float strength) {
    if (strength == 0.0f) {
        left_ = 0.0;
        leftEndless_ = false;
    }
    if (strength == sent_) return;
    sent_ = strength;
    if (motors_) motors_(strength);
}

void PadRumble::setStrength(float strength) {
    // minss, maxss: NaN gives 0.
    float s = 0.0f <= strength ? strength : 0.0f;
    if (!(s <= 1.0f)) s = 1.0f;
    if (state_ <= 0) return;
    if (setting == 2) s *= 0.7f;
    else if (setting == 1) s *= 0.4f;
    else if (setting == 0) s = 0.0f;
    if ((!underMenu_ && systemMenuOpen && systemMenuOpen()) || (pageOpen && pageOpen())) s = 0.0f;
    strength_ = s;
}

void PadRumble::begin(int frames, int loops, int pause, int delay, bool endless, bool underMenu) {
    time_ = 0.0f;
    state_ = 1;
    underMenu_ = underMenu;
    length_ = static_cast<float>(frames);
    setStrength(1.0f);
    endless_ = endless;
    loops_ = loops;
    pause_ = pause;
    delay_ = rules_.endless ? static_cast<float>(delay) : 0.0f;
    left_ = static_cast<double>(static_cast<int>(length_));
    leftEndless_ = rules_.endless && endless;
    ++users_;
}

void PadRumble::start(int frames, int loops, int pause, int delay, bool underMenu, bool keepSame) {
    if (setting == 0) return;
    if (state_ != 0) {
        if (keepSame && !rules_.endless && loops_ == loops) {
            ++users_;
            return;
        }
        stop();
    }
    begin(frames, loops, std::max(frames, pause), delay, frames == 0, underMenu);
}

void PadRumble::stop() {
    if (state_ == 1) {
        loops_ = 0;
        pause_ = 0;
        state_ = 0;
    }
    users_ = 0;
    motors(0.0f);
}

void PadRumble::startShake(int frames) {
    if (setting == 0) return;
    // CARTAGRA.exe 0x1401b0e40, 0x1401b13d0 begin anew whatever runs, always without a length, and go on under the system
    // menu (+0x09 = 1).
    if (rules_.endless) frames = 0;
    if (state_ != 0) {
        if (!rules_.endless && loops_ == 0) {
            ++users_;
            return;
        }
        stop();
    }
    begin(frames, 0, std::max(frames, 0), 0, frames == 0, rules_.endless);
}

void PadRumble::startList(int frames) {
    if (setting == 0) return;
    if (state_ != 0) stop();
    begin(frames, 0, std::max(frames, 0), 0, frames == 0, false);
}

void PadRumble::release() {
    if (--users_ < 1) stop();
}

void PadRumble::jump() {
    if (state_ == 1 && !endless_) stop();
}

void PadRumble::readFrame(double units) {
    if (leftEndless_) return;
    left_ -= rules_.countsFrames ? 1.0 : units;
    if (left_ < 1.0 && (rules_.countsFrames || left_ <= 0.0)) motors(0.0f);
}

void PadRumble::endFrame(double units, double counter) {
    if (state_ != 1) return;
    if (0.0f < delay_) {
        delay_ = static_cast<float>(static_cast<double>(delay_) - units);
        if (0.0f < delay_) return;
        delay_ = 0.0f;
    }
    motors(strength_);
    if (rules_.endless && endless_) return;
    time_ = static_cast<float>(static_cast<double>(time_) + units);
    if (time_ < length_) return;
    if (loops_ < 1) {
        state_ = 0;
        users_ = 0;
    } else if (static_cast<double>(pause_) <= counter - lastLoop_) {
        --loops_;
        lastLoop_ = counter;
    }
    time_ = 0.0f;
}

}  // namespace nyan::luca

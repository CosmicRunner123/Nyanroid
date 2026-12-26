#include "nyan/luca/skipping.hpp"

namespace nyan::luca {

GoOnAnswer asksToGoOn(const GoOnMoment& m) {
    if (m.forbidden && !m.finishNow) return {};
    const bool scriptIsIt = m.scriptStarted && m.scriptShows && m.scriptHasFocus;
    GoOnAnswer answer;
    if (!m.windowHidden && scriptIsIt && m.scriptWaits && !m.windowWaits) {
        answer.decided = m.nextWholeMessage || (!m.countRuns && (m.goOn || m.tapped));
    }
    if (!answer.decided) answer.decided = m.lineMaySkip && m.swipe != 0 && m.skipAmount >= 1.0f;
    answer.goesOn = answer.decided;
    if (m.windowHidden) return answer;
    // Ctrl also counts when there is no script at all, but not when it is started and something else has the input.
    if (scriptIsIt || !m.scriptStarted) {
        if (!m.ctrlIsOff && !m.windowWaits && m.ctrlPressed) answer.goesOn = true;
    }
    return answer;
}

void fadeWaitingSign(Fader<int>& sign, const MotionRules& rules) {
    if (sign.state == Fader<int>::Off) return;
    if (sign.state == Fader<int>::Rising && sign.delay != 0.0f) return;
    const int easing = sign.easing;  // stays as it was
    sign.put(255);
    sign.rise(4);
    sign.state = Fader<int>::Falling;
    sign.easing = easing;
    sign.delay = 4.0f;
    if (rules.newFadesDropKeep) sign.forgetFall();  // as every put() of CARTAGRA.exe
}

}  // namespace nyan::luca

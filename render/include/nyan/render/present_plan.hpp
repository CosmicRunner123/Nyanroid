#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <optional>

namespace nyan::render {

// Which refresh of the display each picture is meant for, where the system tells when the refreshes are (Android).
//
// A picture is drawn some refreshes before it is seen. What it should show is the moment it is seen at, not the moment
// it was begun at: the host asks begin() when to start the next one, waits until then, asks next() for its refresh, gives
// that time to Session::showAt and to the system (so that it is shown neither sooner nor later), and reports what became
// of it. Pictures are one refresh apart; where one cannot be ready in time (the graphics chip needs longer than a
// refresh, a slow load), it is meant for the refresh it can make, and the motion moves by as much as the display does.
//
// How early a picture is begun (the lead) is what pictures take, by the reports, and what the system needs to put a
// finished one on the display, and a little to spare. It rises when they take longer and comes down slowly. It is time
// between a touch and its picture, so it is no more than that: a queue kept full costs more. Constants without a source
// are fitted (tests/pacing_tests.cpp).
class PresentPlan {
public:
    using Time = std::chrono::steady_clock::time_point;

    struct Picture {
        Time shown;     // the refresh it is meant for
        double period;  // the display's, in seconds
    };
    struct Report {
        Time begun, meant;
        std::optional<Time> buffer;  // when it had a buffer to draw into (waiting for one is not the picture's work)
        std::optional<Time> done;    // drawn to the end
        std::optional<Time> shown;   // on the display
    };

    // A refresh of the display (a moment a picture appears at), the time between two, and how long before a refresh its
    // picture must be finished. Told again from time to time.
    void display(Time refresh, double period, double compose) {
        if (!(period > 0.001 && period < 0.2)) return;
        if (std::abs(period - period_) > 0.01 * period) changed_ = seconds(refresh), fix_ = 0;
        phase_ = seconds(refresh);
        period_ = period;
        base_ = std::clamp(compose, 0.0, 3 * period);
    }
    void forget() { *this = PresentPlan{}; }
    // Whether the refreshes are known (told, and not too long ago to be counted on from).
    bool known(Time now) const { return period_ > 0 && seconds(now) - phase_ < 3.0; }

    // When to begin the next picture: long ago for the first one.
    Time begin() const {
        if (!planned_) return Time{};
        return time(refreshAt(after(last_)) - lead());
    }
    // The refresh of a picture begun now.
    Picture next(Time now) {
        const double soonest = std::ceil((std::max(seconds(now) + need(), bufferReady()) - origin()) / period_ + 0.03);
        double k = soonest;
        if (planned_) {
            const double following = after(last_);
            k = std::max(following + owed_, soonest);
            // What was reported late before a refresh was left out says nothing about the pictures after it.
            if (k > following) skipped_ = refreshAt(k), lateRun_ = 0;
        }
        owed_ = 0;
        planned_ = true;
        last_ = refreshAt(k);
        pictures_[count_++ % pictures_.size()] = {last_, 0};
        return {time(last_), period_};
    }

    void report(const Report& r) {
        const double meant = seconds(r.meant);
        if (r.done) {
            const double from = std::max(seconds(r.begun), r.buffer ? seconds(*r.buffer) : 0.0);
            // (A picture this slow loaded something: no measure of the next.)
            if (const double took = seconds(*r.done) - from; took >= 0 && took < kLongest) addWork(took);
        }
        noteBuffer(r);
        if (hold_ > 0) --hold_;
        else extra_ = std::max(0.0, extra_ - 0.002 * period_);
        if (sinceSlow_ < kWindow * 2) ++sinceSlow_;
        if (!r.shown) return;
        const double shown = seconds(*r.shown), before = lastShown_;
        lastShown_ = shown;
        if (shown < changed_) return;  // at the rate before this one
        // Where the refreshes really are.
        const double off = std::remainder(shown - origin(), period_);
        fix_ = std::remainder(fix_ + 0.1 * off, period_);
        const double late = std::round((shown - meant) / period_);
        if (late < 1) {
            lateRun_ = 0;
            return;
        }
        // Finished, nothing before it in the way, and still not shown a refresh sooner: the system needs longer. Once is
        // an accident.
        if (r.done && before > 0 && shown - before > 1.5 * period_ && shown - before < 0.25) {
            const double least = shown - period_ - seconds(*r.done);
            if (least > compose()) {
                if (sinceSlow_ < kWindow * 2) {
                    extra_ = std::min(least + 0.25 * period_, 0.05) - base_;
                    hold_ = holdFor_;  // (Coming down brought it back: it waits longer each time.)
                    holdFor_ = std::min(holdFor_ * 2, 36000);
                }
                sinceSlow_ = 0;
            }
        }
        // A late picture keeps those after it waiting, each for the one before, until a refresh is left out for them.
        if (meant < skipped_) return;
        lateBy_ = lateRun_ == 0 ? late : std::min(lateBy_, late);
        if (++lateRun_ >= 3) owed_ = lateBy_, lateRun_ = 0;
    }

    // Seconds from a picture's begin to its refresh: as planned, and the least it can do with.
    double lead() const { return need() + std::max(0.5 * period_, 0.005); }
    double need() const { return std::min(work() + compose(), kLongest); }

private:
    static constexpr size_t kWindow = 32;
    static constexpr double kLongest = 0.1;

    static double seconds(Time t) { return std::chrono::duration<double>(t.time_since_epoch()).count(); }
    static Time time(double s) { return Time{} + std::chrono::duration_cast<Time::duration>(std::chrono::duration<double>(s)); }

    double origin() const { return phase_ + fix_; }
    double refreshAt(double k) const { return origin() + k * period_; }
    double after(double t) const { return std::round((t - origin()) / period_) + 1; }
    double compose() const { return base_ + extra_; }
    double work() const { return works_ < 8 ? std::max(work_, 1.5 * period_) : work_; }

    // Where pictures wait for a buffer: each has the one that an earlier picture frees as it is shown. When the next
    // picture gets its own follows from when that one is shown. Beginning sooner does not help there, so it is no part of
    // the lead.
    void noteBuffer(const Report& r) {
        const size_t held = std::min(count_, pictures_.size());
        const double meant = seconds(r.meant);
        for (size_t back = 1; back <= held; ++back) {
            Planned& own = pictures_[(count_ - back) % pictures_.size()];
            if (std::abs(own.meant - meant) > 1e-6) continue;
            if (r.shown) own.shown = seconds(*r.shown);
            // One that had its buffer before that earlier picture was shown: there are more buffers than was thought. (A
            // picture the system left out frees its own together with another's, which looks like fewer.)
            if (buffers_ > 0 && r.buffer && back + buffers_ <= held &&
                pictures_[(count_ - back - buffers_) % pictures_.size()].shown > seconds(std::max(*r.buffer, r.begun)) + 0.0005) {
                buffers_ = 0;
            }
            if (!r.buffer || *r.buffer <= r.begun) return;
            const double free = seconds(*r.buffer);
            if (r.done) filling_ = std::clamp(seconds(*r.done) - free, std::max(0.0, filling_ - 0.01 * period_), kLongest);
            for (size_t n = 1; back + n <= held; ++n) {
                const Planned& before = pictures_[(count_ - back - n) % pictures_.size()];
                if (before.shown == 0 || before.shown > free + 0.0005) continue;
                if (free - before.shown < period_) buffers_ = n, freeAfter_ = std::max(0.0, free - before.shown);
                return;
            }
            return;
        }
    }
    // When a picture begun now could be ready to be shown for all its buffer lets it.
    double bufferReady() const {
        if (buffers_ == 0 || count_ < buffers_) return 0;
        // Those not reported yet are taken as meant, or later: behind a late one, or waiting for a buffer themselves.
        std::array<double, 16> shown{};
        const size_t held = std::min(count_, pictures_.size());
        const auto ready = [&](size_t i) { return i < buffers_ ? 0.0 : shown[i - buffers_] + freeAfter_ + filling_ + compose(); };
        for (size_t i = 0; i < held; ++i) {
            const Planned& p = pictures_[(count_ - held + i) % pictures_.size()];
            if (p.shown > 0) {
                shown[i] = p.shown;
                continue;
            }
            const double behind = i > 0 ? shown[i - 1] + period_ : 0.0;
            shown[i] = std::max({p.meant, behind, refreshAt(std::ceil((ready(i) - origin()) / period_ - 0.02))});
        }
        return ready(held);
    }

    void addWork(double took) {
        recent_[works_ % kWindow] = took;
        ++works_;
        // The longest of the last ones but one: a single slow picture changes nothing.
        double first = 0, second = 0;
        for (size_t i = 0; i < std::min(works_, kWindow); ++i) {
            if (recent_[i] > first) second = first, first = recent_[i];
            else second = std::max(second, recent_[i]);
        }
        work_ = std::max(second, work_ - 0.01 * period_);
    }

    double phase_ = 0, period_ = 0, base_ = 0;
    double fix_ = 0;      // the refreshes less where they were told, by the pictures' own times on the display
    double changed_ = 0;  // since when the period is this one
    bool planned_ = false;
    double last_ = 0;     // the last picture's refresh
    double owed_ = 0;     // refreshes to leave out
    struct Planned { double meant = 0, shown = 0; };
    std::array<Planned, 16> pictures_{};  // the last ones
    size_t count_ = 0;
    size_t buffers_ = 0;     // how many pictures back the one is that frees a picture's buffer by being shown (0: unseen)
    double freeAfter_ = 0;   // and how long after that
    double filling_ = 0;     // from there to the picture drawn
    double skipped_ = 0;  // the picture after the last refresh left out
    double lastShown_ = 0;
    int lateRun_ = 0;
    double lateBy_ = 0;
    std::array<double, kWindow> recent_{};
    size_t works_ = 0;
    double work_ = 0;
    double extra_ = 0;  // what the system needs over what it says
    size_t sinceSlow_ = kWindow * 2;
    int hold_ = 0, holdFor_ = 1800;
};

// The display's period from the times of its refreshes, looked at in short runs of consecutive ones: from their own
// distances, so that a display that changes its rate is followed. One may be missing (the thread was busy).
class RefreshBeat {
public:
    using Time = std::chrono::steady_clock::time_point;

    // `spacing`: the time to the refresh after this one where the system says it, else 0.
    void add(Time refresh, double spacing = 0) {
        const double d = std::chrono::duration<double>(refresh - last_).count();
        if (d < 0.001) return;
        last_ = refresh;
        if (spacing > 0.001 && spacing < 0.2) {
            period_ = spacing;
            return;
        }
        if (d > 0.1) {  // a new run
            // Over the time since the last one the period shows more exactly.
            across_ = d < 2 && period_ > 0 ? (refresh - first_) : Time::duration{};
            first_ = refresh;
            before_ = 0;
            return;
        }
        if (before_ > 0 && std::abs(d - before_) < 0.03 * before_) settle(0.5 * (d + before_));
        before_ = d;
    }
    double period() const { return period_; }
    Time last() const { return last_; }

private:
    void settle(double p) {
        const double times = period_ > 0 ? std::round(p / period_) : 1;
        // Twice the period or more may be refreshes missed in a row: believed the third time.
        if (times >= 2 && std::abs(p - times * period_) < 0.03 * p && ++doubts_ < 3) return;
        doubts_ = 0;
        if (const double run = std::chrono::duration<double>(across_).count(); run > 0) {
            const double exact = run / std::max(1.0, std::round(run / p));
            if (std::abs(exact - p) < 0.005 * p) p = exact;
        }
        period_ = p;
    }

    Time last_{}, first_{};
    Time::duration across_{};
    double before_ = 0, period_ = 0;
    int doubts_ = 0;
};

}  // namespace nyan::render

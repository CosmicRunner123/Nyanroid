// The announcements of the batting practice (+4934): how it begins and ends, what is explained before the first throw, and the two
// accidents. LITBUS_WIN32.exe 0x5a8ca0 and the functions it calls; and the step that is done even while one of them stands, 0x5a73b0.

#include "nyan/luca/litbus_practice_field.hpp"

namespace nyan::luca::practice {

namespace {

constexpr int kNothing = -1, kEnough = 999;
constexpr int kGuides = 0x7919;  // the first of the pictures that explain something

}  // namespace

// The camera goes to one of them within two seconds. In 0x5a7c40.
void Field::lookAt(int figure) {
    cameraFrom = camera;
    target = figure + 10;
    ownCamera = false;
    cameraTo = figures[static_cast<size_t>(figure)].at;
    cameraCount = 0;
    cameraLength = 120;
}

// 0x5a88e0
void Field::endNotice() {
    notice = kNothing;
    noticeCount = 0;
    noticePage = 0;
}

// 0x5a8900, 0x5a89b0: one picture or two, each until the player goes on.
void Field::explain(std::initializer_list<int> pictures, bool go) {
    if (host.pageAbove()) return;
    const int which = noticePage / 2;
    if (noticePage < 0 || which >= static_cast<int>(pictures.size())) return;
    if (noticePage % 2 == 0) {
        host.showGuide(which, pictures.begin()[which] - kGuides);
        ++noticePage;
        if (pictures.size() == 1) return;  // 0x5a8900 waits for the next frame, 0x5a89b0 does not
    }
    if (!go) return;
    host.hideGuide(which);
    noticePage = which + 1 == static_cast<int>(pictures.size()) ? kEnough : noticePage + 1;
}

// 0x5a7c40: the camera goes from one to the other, somebody welcomes the player, and the practice begins.
void Field::beginning(bool go) {
    if (noticeCount == 0) {
        noticeSub = noticeEnd = noticeStep = 0;
        waits = true;
        if (resumed || (day == 17 && part == 21)) noticeStep = 1;
    }
    ++noticeCount;
    if (noticeCount < noticeEnd) return;
    switch (noticeStep) {
        case 0:
            for (;; ++noticeSub) {
                if (noticeSub > 12) {
                    noticeStep = 1;
                    return;
                }
                if (noticeSub == 6 || noticeSub == 9) continue;
                const Figure& who = figures[static_cast<size_t>(noticeSub)];
                if (who.post != -1 && ((noticeSub != 3 && noticeSub != 5) || who.role != 7) && who.role != 3) break;
            }
            lookAt(noticeSub);
            ++noticeSub;
            noticeEnd += 120;
            return;
        case 1:
            lookAt(9);
            noticeEnd += 120;
            noticeStep = 2;
            players[9]->setState(2, 0);
            return;
        case 2:
            if (noticePage == 0) {
                waits = false;
                if (0 < throwsLeft) {
                    int kind = 7;
                    if (!resumed && !(day == 17 && part == 21)) kind = day == 25 && part == 0 ? 6 : random.between(0, 4);
                    if (21 < day && kind == 4) kind = 5;
                    static constexpr Said kWelcomes[] = {{0x95cc, 0x28}, {0x95cd, 0x28}, {0x95ce, 0x28}, {0x95cf, 0x26},
                                                         {0x95d1, 0x26}, {0x95d0, 0x26}, {0x95d3, 0x26}, {0x95d2, 0x27}};
                    host.showEvent({{kWelcomes[kind].voice, kFaces + kWelcomes[kind].face}});
                    ++noticePage;
                    return;
                }
            } else if (noticePage == 1 && host.pageAbove()) {
                return;
            }
            noticeStep = 3;
            return;
        case 3:
            lookAt(0);
            noticeEnd += 120;
            noticeStep = 4;
            flag9b = true;
            noticePage = 0;
            return;
        case 4:
            if (!resumed && noticePage != kEnough) {
                if (day == 15 && part == 0) return explain({0x791a, 0x791b}, go);
                if (day == 16 && part == 0) return explain({0x791c, 0x791d}, go);
                if (day == 17 && part == 20) return explain({0x791e}, go);
                if (day == 18 && part == 0) return explain({0x791f, 0x7920}, go);
                if (day == 19 && part == 0) return explain({0x7921, 0x7922}, go);
                noticePage = kEnough;
                return;
            }
            phase = 1;
            endNotice();
            return;
        default: return;
    }
}

// 0x5a8210: it is over. On the last of a day's two or more practices other words are chosen from.
void Field::ending122() {
    const bool last = day == 15 || (day == 17 && part == 21) || (day == 25 && part == 2) ||
                      (part == 1 && (day == 16 || day == 18 || day == 19 || (21 <= day && day <= 24)));
    if (noticePage > 1 || noticePage < 0) {
        over = true;
        return;
    }
    if (noticePage == 0) {
        static constexpr int kPlain[] = {0x95db, 0x95dc}, kLast[] = {0x95d7, 0x95d8, 0x95da, 0x95d9};
        const int voice = last ? kLast[random.between(0, day < 18 ? 2 : 3)] : kPlain[random.next() % 2];
        host.showEvent({{voice, 0x7925}});
        ++noticePage;
    }
    if (host.pageAbove()) return;
    endNotice();
    over = true;
}

// 0x5a8410: the pitcher asks the one who waits to change places with somebody.
void Field::asksForChange() {
    if (++noticeCount == 1) {
        Figure& pitcher = figures[9];
        pitcher.state = pitcher.busy = pitcher.sees = pitcher.index = pitcher.count = 0;
        ballState = 0;
        if (!ownCamera) lookAt(9);
    }
    if (noticePage == 0) {
        host.showEvent({{0x95d4 + random.next() % 3, 0x7928}});
        ++noticePage;
        return;
    }
    if (noticePage == 1) {
        if (host.pageAbove()) return;
        endNotice();
    }
    notice = 125;
}

// 0x5a85d0: they do.
void Field::changesPlaces() {
    ++noticeCount;
    Figure& pitcher = figures[9];
    if (noticeCount == 1) {
        for (int i = 0; i < kFigures; ++i) {
            Figure& who = figures[static_cast<size_t>(i)];
            if (who.post != freePlace) continue;
            who.post = pitcher.post;
            sendHome(i);
            noticeSub = i;
            break;
        }
        pitcher.post = freePlace;
        sendHome(9);
    }
    if (noticeCount == 60) request = 7;
    if (noticeCount == 90) {
        pitcher.at = pitcher.home;
        Figure& who = figures[static_cast<size_t>(noticeSub)];
        who.at = who.home;
    }
    if (noticeCount == 180) watch(10, 50, false);
    if (noticeCount == 240) {
        freePlace = -1;
        endNotice();
        phase = 3;
    }
}

// 0x5a8810: two of them say something about how the seventh looks, one after the other.
void Field::remarks() {
    if (noticePage == 0) {
        host.tell({0x95f8, 0x7965});
        ++noticePage;
        noticeTime = 0;
    }
    if (noticePage == 1) {
        if (++noticeTime < 180 || host.speaking()) return;
        host.tell({0x95f9, 0x795e});
        ++noticePage;
    }
    if (noticePage == 2 && host.speaking()) return;
    endNotice();
}

// 0x5a8ca0
void Field::stepNotice(bool go) {
    switch (notice) {
        case 10:  // the first figure is hit
        case 30:  // the third is
            if (noticePage == 0) {
                // Between the two sentences of the story each of them says something with a voice.
                if (notice == 10) {
                    host.showEvent({{0, 0x7924, {0x7a9ec4, 0x7a9e88}}, {0x9473, 0x7924, {0x7a9f38, 0x7a9ef0}}, {0, 0x7924, {0x7a9fb0, 0x7a9f60}}});
                } else {
                    host.showEvent({{0, 0x7923, {0x7aa008, 0x7a9fd0}}, {0x94c4, 0x7923, {0x7aa0ac, 0x7aa030}}, {0, 0x7923, {0x7aa180, 0x7aa0e8}}});
                }
                ++noticePage;
            } else if (noticePage != 1) {
                return;
            }
            if (!host.pageAbove()) endNotice();
            return;
        case 120: return beginning(go);
        case 121:  // 0x5a81d0
            if (++noticeCount < 120) return;
            endNotice();
            phase = 1;
            return;
        case 122: return ending122();
        case 123:
            if (++noticeCount >= 60) over = true;
            return;
        case 124: return asksForChange();
        case 125: return changesPlaces();
        case 126:  // 0x5a8720
            if (++noticeCount == 1) lookAt(0);
            if (noticeCount < 180) return;
            if (day == 15 && part == 10 && noticePage != kEnough) return explain({0x7919}, go);
            endNotice();
            phase = 1;
            return;
        case 127: return remarks();
        default: return;
    }
}

// 0x59c2f0: a story interrupts the practice; what the rest of it needs is kept in variables.
void Field::interrupt() {
    host.setVariable(0x400, 1);
    host.setVariable(0x197f, throwsLeft);
    host.setVariable(0x1980, freePlace);
    for (int i = 0; i < kTeam; ++i) {
        host.setVariable(0x1fe7 + i, figures[static_cast<size_t>(i)].post);
        host.setVariable(0x1ff1 + i, figures[static_cast<size_t>(i)].role);
    }
}

// 0x5a73b0
void Field::stepWords(bool go) {
    if (0 < lineWait) --lineWait;
    if (line == kNothing && !queue.empty() && !host.speaking()) {
        line = queue.front();
        lineWait = 150;
        queue.erase(queue.begin());
    }
    if (host.variable(0x400) != 0) {
        ++breakCount;
        if (breakCount == 300) {
            request = 4;
        } else if (breakCount == 330) {
            host.setVariable(0x3ff, 1);
            host.setVariable(0x197e, specialBall);
            interrupt();
            over = true;
        }
    }
    if (line != kNothing) {
        if (const Speech speech = choose()) host.tell(speech);
    }
    if (notice != kNothing) stepNotice(go);
}

}  // namespace nyan::luca::practice

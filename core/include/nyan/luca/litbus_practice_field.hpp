#pragma once

// The field of the batting practice of LITBUS_WIN32.exe (class cPt, object 0x102d390): the ball, the bat, the ten players, the visitors
// and the cats, moved 60 times a second by its step (0x59c390), without pictures, sounds and texts. What it wants to be seen or heard it leaves in fields
// (request, line, notice ...), which the page (tasks/litbus_practice.hpp) carries out as the exe's page does after each step.
//
// Places are floats: x to the right, y up, z away from the batter; ten of them are one dot of the screen. The numbers behind the members
// are their places in cPt; addresses are LITBUS_WIN32.exe's.

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <vector>

#include "nyan/luca/random.hpp"

namespace nyan::luca::practice {

struct Vec {
    float x = 0, y = 0, z = 0;
};

// What the player does in this frame, as the step reads it.
struct Input {
    uint32_t held = 0;       // ~0xf2ae68 & 0xf2ae00: 0x10 away from him, 0x20 right, 0x40 to him, 0x80 left, 0x2000 decide
    bool run = false;        // 0x400 or what stands for it: faster
    bool swing = false;      // decide pressed, a click, a tap
    bool pressed = false;    // any key pressed
    bool stickX = false, stickY = false;  // that axis of the stick is free (0xf2ae70, 0xf2ae78)
    float axisX = 0, axisY = 0;           // 0xf2af00, 0xf2af04 less 128
    int zone = -1;           // +1288: what the finger holds: 0 or 0xcb the field, 0xc9 the picture of the camera
    bool dragging = false;   // 0x4fdc90(0)
    float dragX = 0, dragY = 0;    // 0x4fe410, 0x4fe440: how far it went
    float flingX = 0, flingY = 0;  // 0x4fe550, 0x4fe5c0
    bool go = false;         // decide, a click, a tap, or the wheel turned back (0x434370): no waiting
};

// The ball as it is thrown (+0x49a0).
struct ThrownBall {
    bool seen = false;    // +00
    int alpha = 255;      // +04
    bool flag = false;    // +08: 1 with the throw
    Vec from;             // +0c
    Vec at, before;       // +18, +24
    Vec way;              // +30: 1000 long
    int speed = 0;        // +3c
    Vec whole;            // +40: hundreds of `at`
    Vec sum;              // +4c
    float base = 0;       // +58
    int climb = 0;        // +5c
    int time = 0;         // +60
    int spare = 0;        // +64
    int film = 0;         // +68: which film of the ball's runs, see Scene

    void rest(Vec place);  // lies there, unseen
};

// The ball as it was hit, or thrown by a player to another (+0x4a0c).
struct HitBall {
    bool seen = false;       // +00
    int alpha = 255;         // +04
    bool flying = false;     // +08: a player may catch it
    Vec from;                // +0c: where it last changed its way
    Vec at, before;          // +18, +24
    Vec way;                 // +30
    int speed = 0;           // +3c
    Vec sum;                 // +40: ten thousands of x and z
    float base = 0;          // +4c
    int climb = 0;           // +50
    int time = 0;            // +54
    float ground = 0;        // +58
    Vec landing;             // +5c: where it will come down
    int landingTime = 0;     // +68
    int slope = 0;           // +6c: degrees
    int film = 0;            // +70
    bool rolled = false;     // +74
    bool stopped = false;    // +75
    bool resting = false;    // +76: it does not fall
};

// The round thing and the post in the field the ball bounces off (+0x4af4).
struct Obstacle {
    Vec at;
    bool locked = false, postLocked = false;  // +0c, +0d: just hit
    int lock = 0, postLock = 0;               // +10, +14
};

struct Contact {
    bool bounced = false, sloped = false, behind = false, round = false, post = false;
};

// What the page knows of a player, a visitor or a cat (0x88 bytes each at +0x4da4).
struct Figure {
    bool present = false;      // +00
    bool shown = false;        // +01
    int post = -1;             // +04: where it stands
    int role = -1;             // +08: what it does there
    int state = 0;             // +0c
    int busy = 0;              // +10
    int sees = 0;              // +14: 1 the ball, 2 it has to do with it
    Vec home, at;              // +18, +24
    int direction = 4;         // +30: 0 to 7
    Vec start;                 // +34
    Vec goal;                  // +40
    int still = 0;             // +4c: a picture ...
    int stillScale = 100;      // +50: ... negative: mirrored
    bool stillSet = false;     // +54
    int row = 0;               // +58: ... or an animation
    int rowScale = 100;        // +5c
    int rowFrom = 0;           // +60
    bool rowSet = false;       // +64
    int index = 0;             // +68
    int count = 0;             // +6c
    int spare = 0;             // +70
    int until = 0;             // +74
    int clock = 0;             // +78
    int mark = 0;              // +7c: the sign over its head
    bool markSet = false;      // +80
    int glove = 0;             // +84
};

constexpr int kFigures = 22, kTeam = 10, kPath = 100;
constexpr int kMarked = 11, kCats = 13;  // figures 10 to 12 are visitors, 13 to 21 the cats

// What somebody says: the number of the voice, the picture of the face. `which`: the exe has other words for the same voice, too.
struct Speech {
    int voice = 0, face = 0, which = 0;
    int words = 0;  // the voice beside which the words stand, when it is another
    explicit operator bool() const { return voice != 0; }
};
struct Said {
    int voice, face;  // the face from kFaces on
};
constexpr int kFaces = 0x7900;
struct Sound {
    int id = 0, volume = 0;
    int slot = -1;  // of +5ad0, or none
    explicit operator bool() const { return id != 0; }
};
// A black picture over the field.
struct Curtain {
    bool shown = false;
    int alpha = 255;
};
// A page of what cPtEvent shows: a picture and a text. `words`: where the Japanese and the English stand, when no voice tells.
struct EventPage {
    int voice = 0, picture = 0;
    std::array<uint32_t, 2> words{};
};

class Field;

// How one of them behaves (CPTFLDER, vtable 0x7aaed8, 0x4e4 bytes and more).
class Player {
public:
    Player(Field& field, int number) : f(field), number(number) {}
    virtual ~Player() = default;

    virtual void reset();                  // slot 2, 0x5ae040
    void step();                           // slot 3, 0x5ae710
    virtual void idle();                   // slot 4, 0x5ae9c0
    void setState(int state, int count);   // slot 5, 0x5aea20
    virtual void look();                   // slot 6, 0x5ae840
    virtual void think() {}                // slot 7
    virtual void act() {}                  // slot 8

    Figure& me();

    Field& f;
    int number;
    int nextState = 0, nextWait = 0, nextCount = 0;     // +14, +18, +1c
    bool ending = false;                                // +20: the ball is taken; the next throw after a while
    int endWait = 0, endCount = 0;                      // +24, +28
    std::array<Vec, kPath> trail{};                     // +2c: where it was
    int scene = 0;                                      // +4dc

protected:
    // Pictures one after the other: how long each stays, and which. The exe sums the times up once.
    struct Frames {
        std::span<const int> lasts, pictures;
        int end(size_t index) const;
        int length() const { return end(lasts.size() - 1); }
    };
    void picture(int still, int scale = 100);
    void play(const Frames& frames, int scale = 100);    // the index anew from the count
    void playOn(const Frames& frames);                   // the index goes on by one
    void playView(const Frames& frames);                 // five views, three of them mirrored, by the direction
    void face(int row, int from, bool always = false);   // 0x5aea60: the same with an animation
    void faceAll(int row, int from, bool always = false);  // 0x5aebb0: eight views
    void walk(float speed);                              // towards the goal
    void runHome(bool eight, int from, bool aims = true);  // 0x5b35c0; 0x5b6970 keeps the goal it was given
    void mark(int kind);
    void finish();                                       // the next throw in half a second (+20, +24, +28, the request 7)
    void hold(bool stopped);                             // the ball is in somebody's hands
    void watchMe(int frames, bool force = false);
    bool atHome();
    bool atGoal();
    float distance(int step);                            // of the ball's way with the three steps before `step` (0x5a9b10)
    bool foretold();                                     // there is a prediction
    void aimAtBall();                                    // the goal is where the ball comes nearest or down
    void playScene(std::span<const Frames, 7> scenes);   // 0x5b2500, 0x5b5460, 0x5b8fb0: their game, by `scene`
    bool runToCatch(int low, int high);                  // 0x5b1260, 0x5b4a20: the ball can be reached; the state by its height
    bool ballComesBy(int state, int whose);              // 0x5b1180, 0x5b4ea0: it hits what they play with
    void pace(int from);                                 // 0x5b1710, 0x5b5020: to and fro before home
    void catchRunning(int from, int waiting, int caught, int line, int next, bool stopped);  // 0x5b2e40, 0x5b63b0
    void throwHome(Vec from, int speed, int climb);      // to the plate
    void hitHome(int speed, int climb);                  // 0x5bc250: from where the ball is
    void bounceBack();                                   // the ball loses all but a tenth of its speed, and turns
    void leapAcross(bool ball);                          // 0x5c0740, 0x5c1150: over the ground to a ball high above
    void kickOn();                                       // the ball flies on with three tenths of its speed
};

// 0x5a9980: the eighth of the circle a way points to; -1 when it is none.
int viewDirection(float x, float z);
// cvttss2si, cvttsd2si: toward 0; of what is no number or does not fit, the smallest int, on every processor. A leap that has come to
// its goal and has no speed left ends at no number (0x5b1ee7, 0x5b62d0: 0 / 0).
inline int toInt(double v) { return v > -2147483649.0 && v < 2147483648.0 ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
// 0x5a9b10: how near (px, pz) comes to the line from (x1, z1) to (x2, z2).
struct Nearest {
    float x = 0, z = 0, dx = 0, dz = 0, distance = 0;
};
Nearest nearest(float x1, float z1, float x2, float z2, float px, float pz);

// 0x5a9dc0 and what follows it everywhere: where two lines cross between their ends.
struct Crossing {
    bool found = false;
    float x = 0, z = 0;
};
Crossing crossing(const Vec& from, const Vec& to, float x1, float z1, float x2, float z2);
// Where who runs around the field is at a time (0x5b2210, 0x5bac20).
Vec roundTheField(int clock);

// What the step asks of the program around it.
class Host {
public:
    virtual ~Host() = default;
    virtual bool pageAbove() { return false; }          // 0x4388f0 of cPtEvent: one stands above, the ball game waits
    virtual bool looping(int /*slot*/) { return false; }  // 0x594c20: one of the sounds of +5ad0 is heard
    virtual void stopLoop(int /*slot*/) {}               // 0x594c50
    virtual bool speaking() { return false; }            // 0xa6bed0, 0xa64e28, 0xa64e2c: a voice is heard or waits
    virtual void playAtOnce(int /*sound*/) {}            // 0x46b4a0 in 0x5b2780, past the requests
    virtual void cutVoice() {}                           // +fe4: the notice's voice need not end
    virtual void tell(const Speech& /*speech*/) {}       // 0x5a74f0: a voice, a face and two texts
    virtual void showEvent(std::vector<EventPage> /*pages*/) {}  // 0x5a79e0, 0x5c5660, 0x594cb0: cPtEvent opens
    virtual void showGuide(int /*slot*/, int /*cell*/) {}  // 0x5a8af0
    virtual void hideWords() {}                          // 0x5a79e0, and nothing holds them any more (+12f0 = 0)
    virtual void hideGuide(int /*slot*/) {}              // 0x5a8c30
    virtual int32_t variable(int /*number*/) { return 0; }
    virtual void setVariable(int /*number*/, int32_t /*value*/) {}
};

class Field {
public:
    Field(Host& host, RandomGenerator& random, uint32_t& crtSeed);
    ~Field();

    // --- the ball (litbus_practice_ball.cpp)
    float groundAt(int x, int z, bool* sloped = nullptr, bool* behind = nullptr);  // 0x5ad1a0; it keeps the height
    void flyThrown(ThrownBall& ball, bool* bounced);                                // 0x5abfc0
    void flyHit(HitBall& ball, Obstacle& thing, Contact& contact);                  // 0x5abbf0
    void bounceOffRound(HitBall& ball, Obstacle& thing, Contact& contact, int& ground);  // 0x5ab6a0
    void bounceOffPost(HitBall& ball, Obstacle& thing, Contact& contact);           // 0x5ab990
    void predict(HitBall& ball, const Obstacle& thing);                             // 0x5abdc0
    void stepBall();                                                                // 0x5ac270
    void hitTest();                                                                 // 0x5ac5e0
    void launch(Vec at, Vec way, int speed, int climb);                             // 0x5ab550
    void clearBalls();                                                              // 0x5ab2d0
    void throwBall(const Vec& from, float wayX, float wayZ, int speed, int climb);   // 0x5affc0

    // --- the batter (litbus_practice_batter.cpp)
    void resetBatter();                 // 0x59f770
    void stepBatter(const Input& in);   // 0x59fb20
    void stepCount(const Input& in);    // 0x5a2a60
    void moveBatter(const Input& in);   // the parts of 0x59fb20
    void stepBat(const Input& in);
    void hitHim();
    void stepStruck();

    // --- the field (litbus_practice_field.cpp)
    void setUp();                       // 0x59c810
    void placeEverybody();              // 0x5a4380
    void choosePosts();                 // 0x5a6490
    void drawPosts();                   // 0x5a5ea0
    int freePost();                     // 0x5a6370
    void sendHome(int figure);          // 0x5ae080
    void stepPhase();                   // 0x59d750
    void stepCamera();                  // 0x59e890, without its pictures
    void watch(int target, int frames, bool force);  // 0x5ace60
    void watchAnybody();                // 0x5acf80
    void stepScene();                   // 0x5ad350
    void clearScene();                  // 0x5ad2e0
    void stepPair();                    // 0x5adb10
    void clearPair();                   // 0x5ada50
    void clearDisc();                   // 0x5adc20
    void launchDisc(Vec at, Vec way, int speed);  // 0x5adee0
    void stepDisc();                    // 0x5add20
    void stepLoops();                   // 0x5a1760
    void leaveMarks(const Figure& figure);  // 0x5aece0
    // --- the abilities (litbus_practice_field.cpp); the page calls them when it opens and closes
    void readAbilities();               // 0x59ce20
    void writeAbilities();              // 0x59cee0
    void spendPoints();                 // 0x59d090
    int drawAbility(const std::array<int, 6>& weights);  // 0x59cff0

    // --- the lines (litbus_practice_lines.cpp)
    Speech choose();                    // 0x5c99c0 for the line that waits; it is taken
    Speech chat();                      // its line 200
    Speech tale();                      // 0x5c88f0
    Speech countOfPitcher();            // 0x5c9270
    Speech countOfOther();              // 0x5c97d0
    bool greatThrow(Speech& speech);
    Speech one(std::initializer_list<Said> of);
    int anybody();                      // 0x5a7bd0
    void newBall();                     // 0x5a7af0

    // --- the announcements (litbus_practice_notices.cpp)
    void stepWords(bool go);            // 0x5a73b0; `go`: the player goes on
    void stepNotice(bool go);           // 0x5a8ca0
    void beginning(bool go);            // 0x5a7c40
    void ending122();                   // 0x5a8210
    void asksForChange();               // 0x5a8410
    void changesPlaces();               // 0x5a85d0
    void remarks();                     // 0x5a8810
    void explain(std::initializer_list<int> pictures, bool go);  // 0x5a8900, 0x5a89b0
    void endNotice();                   // 0x5a88e0
    void lookAt(int figure);
    void interrupt();                   // 0x59c2f0

    // --- for the page (litbus_practice_page.cpp)
    Sound takeSound();                  // 0x5a8ec0
    void stepCurtain(int frames);       // 0x5a6af0

    // One step but for what the page does itself (0x59c390).
    void step(const Input& in);

    void say(int line);                 // +4950 = line, +4954 = 150, and the queue is emptied
    void sayLater(int line);            // 0x5adfb0
    void sound(int number, int volume); // 0x5adf80
    void score(int figure, int points); // 0x5a7ab0
    int rand();                         // the C runtime's (0x72a50e)

    Host& host;
    RandomGenerator& random;            // +1ae0
    uint32_t& crtSeed;

    std::array<Figure, kFigures> figures;                    // +4da4
    std::array<std::unique_ptr<Player>, kFigures> players;   // +2968

    // the phases
    int phase = 0, phaseCount = 0, phaseSub = 0;     // +4920, +4924, +4928: 1, 2 the next throw, 3, 4 after it, 5 throws
    int request = 0, requestCount = 0;               // +492c, +4930: see stepCurtain()
    Curtain curtain, blink;                          // +fe4, +fe8
    int notice = 0, noticeCount = 0;                 // +4934, +4938
    int noticeSub = 0, noticeEnd = 0, noticeStep = 0;  // +493c, +4940, +4944
    int noticePage = 0;                              // +5a9c: while it is not 0 the field stands still
    int noticeTime = 0;                              // 0x1065320
    int breakCount = 0;                              // +494c
    int line = 0, lineWait = 0;                      // +4950, +4954
    int soundRequest = 0, soundVolume = 0;           // +4958, +495c
    int throwsLeft = 20, throwsEnd = 0;              // +4964, +4968
    int day = 0, part = 0, light = 0;                // +496c, +4970, +4974
    int freePlace = -1;                              // +4978
    int lesson = 0;                                  // +497c: 1 to 7, one throw that shows something
    bool frozen = false;                             // +4980: the batter does not listen
    bool wide = false, noScore = false;              // +4981, +4982
    bool shown = false;                              // +4983: the batter only stands there
    bool flag84 = false, noCats = false, noPoints = false, resumed = false;  // +4984 to +4987
    bool noTalk = false, flag89 = false;             // +4988, +4989
    int ending = 0;                                  // +498c
    bool flag90 = false, flag91 = false, flag92 = false;  // +4990 to +4992
    bool special = false;                            // +4993: the new ball `specialBall`
    int specialBall = 0;                             // +4994
    bool stop = false, held = false, skipOpening = false, flag9b = false;  // +4998 to +499b
    bool over = false;                               // +491d

    // the balls
    int ballState = 0;                               // +499c: 1 thrown, 2 hit
    ThrownBall thrown;                               // +49a0
    HitBall hit;                                     // +4a0c
    std::array<Vec, kPath> path{};                   // +24ac: where the hit ball will be
    float groundHeight = 0;                          // +4abc
    Obstacle obstacle;                               // +4af4
    int obstacleAlpha = 0;                           // +4b0c
    bool restWait = false;                           // +295c
    int restLength = 0, restCount = 0;               // +2960, +2964
    std::array<Vec, 4> marks{};                      // +4b10
    bool marksSet = false;                           // +4b40
    int ballKind = 0, shownSpeed = 0;                // +4b44, +4b48
    int learned = 0;                                 // +4b4c
    std::array<bool, 9> knownBalls{};                // +4b50

    // the batter
    int batterState = 0;                             // +4b5c: 1 comes, 2 waits, 3 bats, 4 was hit
    Vec batter;                                      // +4b60
    int batterPicture = 0;                           // +4b6c
    bool batterSet = false;                          // +4b70
    int batterStill = 0;                             // +4b74
    bool batterStillSet = false;                     // +4b78
    Vec pivot;                                       // +4b7c
    bool swinging = false;                           // +4b88
    int swing = 0;                                   // +4b8c: 1/10 degree
    bool struck = false;                             // +4b90
    int aim = 0;                                     // +4b94: 1 high, 2 flat
    int batterCount = 0;                             // +4b98
    float dragX = 0, dragY = 0;                      // +12e0, +12e4
    float dragFromX = 0, dragFromY = 0;              // +12e8, +12ec

    // the count of balls and strikes, the plates
    bool speedOn = true, speedA = false, speedB = false, speedC = false, speedD = false;  // +4ba0 to +4ba4
    int speedCount = 0;                              // +4ba8
    bool countOn = false, countB = false;            // +4bac, +4bad
    int strikes = 0, balls = 0, outs = 0, result = 0;  // +4bb0 to +4bbc
    bool judge = false;                              // +4bc0
    int strikesEnd = 3, ballsEnd = 4, outsEnd = 3;   // +4bc4 to +4bcc
    bool strikeSet = false, ballSet = false, outSet = false, comboA = false, comboB = false;  // +4bd0 to +4bd4
    int combo = 0, comboCount = 0;                   // +4bd8, +4bdc
    bool comboOn = false, resultOn = false;          // +4be0, +4be1
    int resultState = 0, resultKind = 0, resultCount = 0;  // +4be4 to +4bec
    bool resultSet = false;                          // +4bf0
    int resultPicture = 0;                           // +4bf4
    bool resultFlag = false, leftOn = false;         // +4bf8, +4bf9
    int clock = 0;                                   // +4bfc
    bool plates = false, skippable = false, waits = false;  // +4c00 to +4c02
    int catsHit = 0, batterHit = 0;                  // +4c04, +4c08
    int counter0c = 0, counter10 = 0, counter14 = 0; // +4c0c to +4c14
    int thrownBalls = 0, hardBalls = 0, hits = 0, caught = 0, special28 = 0;  // +4c18, +4c1c, +4c20, +4c24, +4c28
    std::array<int, 9> order{};                      // +4c2c
    int counter54 = 0, counter58 = 0, counter5c = 0, meowWait = 0;  // +4c54, +4c58, +4c5c, +4c60
    std::array<std::array<int, 7>, 10> ability{};    // +4c64
    std::array<int, 10> points{};                    // +4d7c

    // the camera
    float steerX = 0, steerZ = 0;                    // +1264, +1268
    bool steering = false;                           // less than a second since the player moved it
    int target = 0;                                  // +4ac0
    bool ownCamera = false;                          // +4ac4: the player's menu holds it
    Vec camera, cameraFrom, cameraTo;                // +4ac8, +4ad4, +4ae0
    int cameraCount = 0, cameraLength = 0;           // +4aec, +4af0
    std::array<int, 12> window{};                    // +4a84: eleven numbers of the window the field is seen through; [8] and [9]
                                                     // its size
    float screenX = 0, screenY = 0;                  // +4ab4, +4ab8: where the picture of the field stands

    // the little scenes
    bool pairOn = false, pairFlying = false;         // +59a4, +59a5
    Vec pairFrom, pairAt;                            // +59a8, +59b4
    int pairTime = 0;                                // +59c0
    Vec pairWay;                                     // +59c4
    int pairFree = 0;                                // +29cc
    bool discOn = false, discShown = false;          // +59d0, +59d1
    Vec discAt, discFrom, discWay;                   // +59d4, +59e0, +59ec
    int discSpeed = 0, discClimb = 0, discTime = 0;  // +59f8, +59fc, +5a00
    bool discBounced = false;                        // +5a04
    int discFilm = 0;                                // +5a08
    bool stageOn = false;                            // +5954
    Vec stageAt;                                     // +5958
    int stagePicture = 0;                            // +5964
    struct Flyer {
        bool on = false;
        Vec at;
        int picture = 0;
    };
    std::array<Flyer, 3> flyers{};                   // +5968, +597c, +5990: what leaves the three then
    int stageCaught = 0, stageClock = 0, stageCount = 0;  // +29c0, +29c4, +29c8
    int idleOn = 0, idleCount = 0;                   // +29d0, +29d4

    std::array<int, 2000> used{};                    // +29dc: the posts that are taken

    int judgement = 0;                               // +5a28: what the last lesson came to: 1 three strikes, 2 four balls
    int loopA = 255, loopB = 255;                      // 0x805c14, 0x805c18: how loud the two loops are; 255 in the exe and again at 0x597ee6
    std::vector<int> queue;                          // +5ee4: lines to come

    std::array<int, 24> spare{};
};

// 0x5c8620: what was won in an ability (0 to 6, -1 all) goes to it, and there is nothing to win any more. `who`: -1 everybody. On
// the day 20 (variable 6003) only those who are there. A number below 0 is not booked, but it goes, too.
using ReadVariable = std::function<int32_t(int)>;
using WriteVariable = std::function<void(int, int32_t)>;
void bookGains(const ReadVariable& read, const WriteVariable& write, const std::function<bool(int)>& present, int ability, int who);

}  // namespace nyan::luca::practice

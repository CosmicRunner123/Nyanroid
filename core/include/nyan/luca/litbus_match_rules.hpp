#pragma once

// The rules of the baseball match of Little Busters! English Edition: the script's command GMFUNC. The script plays the match and
// shows it (tasks/litbus_match.hpp); here every throw, stroke and catch is decided, from the players' values and random numbers,
// and written into the script's variables. Addresses are LITBUS_WIN32.exe's.

#include <cstdint>
#include <vector>

namespace nyan::luca {

class RandomGenerator;

class MatchRules {
public:
    struct Variables {
        virtual ~Variables() = default;
        virtual int32_t read(int number) const = 0;
        virtual void write(int number, int32_t value) = 0;
    };
    // What only the exe holds: where each of the 53 strokes goes (0x79b288, signed bytes), how much a throw of each kind confuses
    // the batter (0x79b2c0).
    struct Tables {
        std::vector<int32_t> directions, throws;
    };

    MatchRules(Variables& variables, RandomGenerator& random, const Tables& tables) : v_(variables), random_(random), tables_(tables) {}

    // GMFUNC's function 1 to 30; another does nothing (0x515190).
    void run(int function);
    // GMFUNC 100: which place in the order and in the field the player of a slot has, in the team `side`. 0x523080
    void findPlayer(int side, int slot);

private:
    int32_t v(int number) const { return v_.read(number); }
    void set(int number, int32_t value) { v_.write(number, value); }
    int32_t ability(int which, int slot) const;  // 0 to 6

    // 0x51b6c0, 0x51b740: how one value stands against the other, 0 to 100 and -50 to 50; small ones differ less.
    static int32_t against(int32_t mine, int32_t other);
    static int32_t lead(int32_t mine, int32_t other);
    static int32_t scale(int32_t sum);
    bool chance(int32_t percent);           // 0x51b7c0
    bool rareChance(int32_t perThousand);   // 0x51b860
    int32_t near(int32_t value);            // 0x51b810 with 4
    int32_t upTo(int32_t value);            // from 0 to the value, which may be negative
    int32_t some(int32_t slot);             // up to a quarter of a slot's last ability

    void tire(int slot);                    // 0x51d810
    void takePlayer(int slot, int player);
    void takeFielder(int slot, int position);  // 0x51dad0
    void takeRunner(int slot, int base);       // 0x51dc80
    void takeBatter(int slot);                 // 0x51de40
    void catcherAgainstBatter();               // the fielder who has the ball in slot 0, the batter in slot 1
    void bothTire() { tire(0), tire(1); }
    int32_t strokeBonus() const;               // 0x51e010

    void passedBall();      // 1: 0x51e070
    void running();         // 2: 0x51e1d0
    void throwKind();       // 3: 0x51e580
    void stroke();          // 4: 0x51e7c0
    int32_t strokeForm();   // what is written to 0x1848
    void strokeHard();
    void strokeBunt();
    void strokeWay();
    void baseRunners();     // 25: 0x521960
    void runnersArrive();   // 26: 0x521bb0
    void runnersReturn();   // 27: 0x5222e0
    void forced();          // 28: 0x522780
    void homeAndThird();    // 29: 0x522b90
    void secondThrow();     // 30: 0x522e90
    void caught(int function);
    void maybeStar();       // the catch gets its picture
    void outOf(int32_t value, int safe, int close);

    Variables& v_;
    RandomGenerator& random_;
    const Tables& tables_;
};

}  // namespace nyan::luca

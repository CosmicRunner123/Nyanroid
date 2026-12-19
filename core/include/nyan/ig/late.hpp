#pragma once

// Late<T>: a member of the interpreter object that only code after the constructor and the reset stores; Stamp: a
// timeGetTime field of it (interp_bytes.hpp).

#include <array>
#include <cstdint>

namespace nyan::ig {

// A member of I that only code after the constructor and the reset stores (the interpreter is a `new` with no memset,
// so until its first store it holds the heap's bytes): its value and whether a store has reached it. Never reset: I's
// bytes outlive the interpreter reset, which does not store these. Every assignment is one of the DLL's stores (or an
// overrun's, through the byte view): it counts (stores(): the byte view tells by it that the code stored over a stray
// layer's pointer, ops_scene.cpp spriteCgLayer).
template <class T>
class Late {
public:
    Late() = default;
    // A member the code has stored from the start (a constructor-zeroed element of an array of late members).
    Late(T v, bool stored) : value_(v), stored_(stored) {}
    Late& operator=(T v) {
        value_ = v;
        mark();
        return *this;
    }
    Late& operator+=(T v) { return *this = static_cast<T>(value_ + v); }
    Late& operator-=(T v) { return *this = static_cast<T>(value_ - v); }
    Late& operator++() { return *this = static_cast<T>(value_ + 1); }
    operator T() const { return value_; }
    T get() const { return value_; }
    bool stored() const { return stored_; }
    uint32_t stores() const { return stores_; }
    // The member's storage, for a callee that stores through a pointer (AppendTextA's GetTextPos out-parameters): call
    // markStored() with it.
    T& raw() { return value_; }
    void markStored() { mark(); }

private:
    void mark() {
        stored_ = true;
        ++stores_;
    }
    T value_{};
    bool stored_ = false;
    uint32_t stores_ = 0;
};

// A timeGetTime field of I (interp_bytes.cpp): what the PC holds there, as far as Nyanroid can tell it. Its readers
// subtract it from timeGetTime; Nyanroid's clock (Game::now) stands for the PC's, so a reader is modelled while the
// field holds one of the code's own stamps (Nyanroid's value: the elapsed time is the same on both clocks) and not
// when it holds anything else: the heap's bytes before the first store, the constructor's or the reset's (or a
// button's) zero, or bytes an overrun stored there (the byte view: an overrun's store is kept here, exact, and read
// back through the view; the code's next store replaces it). Such a read is B (interp_bytes.hpp stampTime: the
// difference is the PC's absolute timeGetTime, which the binaries do not settle).
class Stamp {
public:
    enum class Kind : uint8_t {
        Heap,  // no store yet (the interpreter's `new`, no memset)
        Zero,  // the constructor's, the reset's or the code's zero
        Time,  // the code's timeGetTime: value() on Nyanroid's clock
    };
    Stamp() = default;
    explicit Stamp(Kind k) : kind_(k) {}
    // The code's store of timeGetTime (Nyanroid's g.now()).
    Stamp& operator=(uint32_t now) {
        value_ = now;
        set(Kind::Time);
        return *this;
    }
    // The code's (or the constructor's, the reset's) store of 0.
    void zero() {
        value_ = 0;
        set(Kind::Zero);
    }
    Kind kind() const { return kind_; }
    // A stamp of the code's, whole: its readers are modelled with value().
    bool timed() const { return kind_ == Kind::Time && mask_ == 0; }
    // Nyanroid's clock at the code's last stamp (meaningful while timed()).
    uint32_t value() const { return value_; }
    uint32_t stores() const { return stores_; }
    // The byte view's: byte k as an overrun stored it (bit k of mask), kept until the code's next store.
    uint8_t overrunMask() const { return mask_; }
    uint8_t overrunByte(int k) const { return bytes_[static_cast<size_t>(k)]; }
    void storeOverrun(int k, uint8_t v) {
        bytes_[static_cast<size_t>(k)] = v;
        mask_ = static_cast<uint8_t>(mask_ | (1u << k));
    }

private:
    void set(Kind k) {
        kind_ = k;
        mask_ = 0;
        ++stores_;
    }
    uint32_t value_ = 0;
    Kind kind_ = Kind::Heap;
    uint8_t mask_ = 0;
    std::array<uint8_t, 4> bytes_{};
    uint32_t stores_ = 0;
};

}  // namespace nyan::ig

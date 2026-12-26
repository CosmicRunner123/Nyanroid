#pragma once

#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>

namespace nyan::luca {

// A function with a stack of its own (the engine's class ex::fiber, on Windows' fibers). It runs until it gives the
// frame back with Fiber::yield() and goes on from there when it is run again. Every task of the engine is one, and
// tasks run fibers of their own inside theirs.
//
// What is the same as in the exe: who gets control at a yield, what create, remake and destroy leave behind, and that a
// fiber whose function has returned can only be used again after create().
// What is different, on purpose:
// - DeleteFiber throws an unfinished stack away; the objects on it are never destroyed. Here the stack is unwound
//   first: the yield the fiber is waiting in throws, so destructors run (they must not touch the engine's state,
//   because in the exe they did not run). A `catch (...)` around a yield has to pass the exception on.
// - An exception that leaves the function comes out of run() in whoever ran the fiber. The exe would have ended there.
// - The size asked for (0x20000 bytes for a task) is only what Windows sets aside at once: the exe's stacks may grow
//   to the 1 MiB its header reserves (SizeOfStackReserve, the same in all three exes). Here a stack may grow to twice
//   that.
//
// A fiber belongs to the thread that runs it: all fibers that run each other must stay on one thread.
class Fiber {
public:
    Fiber() = default;
    ~Fiber();
    Fiber(const Fiber&) = delete;
    Fiber& operator=(const Fiber&) = delete;

    // Makes the stack; the function starts at the first run(). `stackSize` is the exe's number of bytes.
    // Kanon.exe 0x14024b530, CARTAGRA.exe 0x1402ae8b0.
    void create(size_t stackSize, std::function<void()> body);

    // Drops whatever the function was doing: the next run() starts it from the top. Does nothing before create(). A
    // fiber whose function has returned stays unusable. Kanon.exe 0x14024b690, CARTAGRA.exe 0x1402aea10.
    void remake();

    // Gives the stack back. Kanon.exe 0x14024b610, CARTAGRA.exe 0x1402ae990.
    void destroy();

    // Runs the function until it yields or returns. Does nothing when there is no stack or the function has returned.
    // Kanon.exe 0x14024b590, CARTAGRA.exe 0x1402ae910.
    void run();

    bool created() const { return stack_ != nullptr; }
    // True until the function returns (the exe's byte +0x68).
    bool canRun() const { return canRun_; }
    // Counts the fibers made with create(), from 1 on.
    int64_t serial() const { return serial_; }

    // Gives control back to whoever called run() of the running fiber; outside of any fiber it does nothing. While a
    // fiber is being unwound it doesn't wait. Kanon.exe 0x14024b790, CARTAGRA.exe 0x1402aeb10.
    static void yield();

    // This fiber stands for the program's own thread, whose loop the session runs on a stack of its own: for the engine
    // nothing runs then, as in the exe. running() is nullptr in it and yield() does nothing.
    void standForThread() { isThread_ = true; }
    // The end of a frame in the loop of such a fiber: back to whoever called its run().
    static void leaveThread();
    // The running code has a stack made here, small as it is, whether it is a fiber's or that of the loop.
    static bool onOwnStack();

    // The fiber that is running now, nullptr outside of any.
    static Fiber* running();

private:
    static void entry(Fiber* self);
    void prepare();
    void unwind();
    void switchIn();
    void switchOut();

    std::function<void()> body_;
    uint8_t* memory_ = nullptr;  // the mapping; its lowest page can't be touched
    size_t mapped_ = 0;
    uint8_t* stack_ = nullptr;  // the lowest usable byte
    size_t usable_ = 0;
    void* sp_ = nullptr;         // where the function waits
    void* resumerSp_ = nullptr;  // where run() waits
    Fiber* resumer_ = nullptr;   // the fiber that called run(); nullptr for the thread itself
    int64_t serial_ = 0;
    bool canRun_ = false;
    bool active_ = false;   // running, or waiting for a fiber it runs itself
    bool started_ = false;  // the function has begun and not returned
    bool unwinding_ = false;
    bool isThread_ = false;
    std::exception_ptr error_;  // on its way to run()'s caller
    // The C++ runtime keeps the exceptions being handled per thread, but they belong to a stack.
    void* caught_ = nullptr;
    unsigned uncaught_ = 0;
    // AddressSanitizer has to be told about stacks (used in such builds only).
    [[maybe_unused]] void* fakeStack_ = nullptr;
    [[maybe_unused]] const void* resumerStack_ = nullptr;
    [[maybe_unused]] size_t resumerSize_ = 0;
    // And so has ThreadSanitizer.
    [[maybe_unused]] void* tsanFiber_ = nullptr;
    [[maybe_unused]] void* tsanResumer_ = nullptr;
};

}  // namespace nyan::luca

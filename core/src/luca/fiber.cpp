#include "nyan/luca/fiber.hpp"

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "nyan/common/error.hpp"

#if defined(__SANITIZE_ADDRESS__)
#define NYAN_LUCA_ASAN 1
#elif defined(__SANITIZE_THREAD__)
#define NYAN_LUCA_TSAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NYAN_LUCA_ASAN 1
#elif __has_feature(thread_sanitizer)
#define NYAN_LUCA_TSAN 1
#endif
#endif

#if defined(NYAN_LUCA_ASAN)
#include <sanitizer/common_interface_defs.h>
#endif
#if defined(NYAN_LUCA_TSAN)
#include <sanitizer/tsan_interface.h>
#endif

// The switch itself. Android has no ucontext, so it is written here: nyan_luca_fiber_switch(from, to) keeps the
// registers a called function has to preserve on the running stack, stores that stack's pointer in *from, and takes the
// registers off the stack `to`. Its return address goes with them, so it returns to where that stack was left.
// The floating point control registers belong to them (Windows' fibers keep them apart as well).
extern "C" {
void nyan_luca_fiber_switch(void** from, void* to);
void nyan_luca_fiber_start();
}

#if defined(__x86_64__)
// System V: rbx, rbp, r12-r15, and the control words of SSE and x87.
asm(R"(
    .text
    .p2align 4
    .globl nyan_luca_fiber_switch
    .hidden nyan_luca_fiber_switch
    .type nyan_luca_fiber_switch, @function
nyan_luca_fiber_switch:
    .cfi_startproc
    endbr64
    pushq %rbp
    .cfi_adjust_cfa_offset 8
    pushq %rbx
    .cfi_adjust_cfa_offset 8
    pushq %r12
    .cfi_adjust_cfa_offset 8
    pushq %r13
    .cfi_adjust_cfa_offset 8
    pushq %r14
    .cfi_adjust_cfa_offset 8
    pushq %r15
    .cfi_adjust_cfa_offset 8
    subq $8, %rsp
    .cfi_adjust_cfa_offset 8
    stmxcsr (%rsp)
    fnstcw 4(%rsp)
    movq %rsp, (%rdi)
    movq %rsi, %rsp
    ldmxcsr (%rsp)
    fldcw 4(%rsp)
    addq $8, %rsp
    .cfi_adjust_cfa_offset -8
    popq %r15
    .cfi_adjust_cfa_offset -8
    popq %r14
    .cfi_adjust_cfa_offset -8
    popq %r13
    .cfi_adjust_cfa_offset -8
    popq %r12
    .cfi_adjust_cfa_offset -8
    popq %rbx
    .cfi_adjust_cfa_offset -8
    popq %rbp
    .cfi_adjust_cfa_offset -8
    ret
    .cfi_endproc
    .size nyan_luca_fiber_switch, . - nyan_luca_fiber_switch

    # The bottom of a new stack: calls r12(rbx). Nothing is above it, so a backtrace ends here.
    .p2align 4
    .globl nyan_luca_fiber_start
    .hidden nyan_luca_fiber_start
    .type nyan_luca_fiber_start, @function
nyan_luca_fiber_start:
    .cfi_startproc
    .cfi_undefined rip
    movq %rbx, %rdi
    call *%r12
    ud2
    .cfi_endproc
    .size nyan_luca_fiber_start, . - nyan_luca_fiber_start
)");
#elif defined(__aarch64__)
// AAPCS64: x19-x30, d8-d15 and FPCR. x18 is the platform's own (Android's shadow call stack pointer) and stays with the
// thread.
asm(R"(
    .text
    .p2align 4
    .globl nyan_luca_fiber_switch
    .hidden nyan_luca_fiber_switch
    .type nyan_luca_fiber_switch, %function
nyan_luca_fiber_switch:
    .cfi_startproc
    hint #34
    sub sp, sp, #176
    .cfi_adjust_cfa_offset 176
    stp x19, x20, [sp, #0]
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]
    stp d8, d9, [sp, #96]
    stp d10, d11, [sp, #112]
    stp d12, d13, [sp, #128]
    stp d14, d15, [sp, #144]
    mrs x9, fpcr
    str x9, [sp, #160]
    mov x9, sp
    str x9, [x0]
    mov sp, x1
    ldr x9, [sp, #160]
    msr fpcr, x9
    ldp x19, x20, [sp, #0]
    ldp x21, x22, [sp, #16]
    ldp x23, x24, [sp, #32]
    ldp x25, x26, [sp, #48]
    ldp x27, x28, [sp, #64]
    ldp x29, x30, [sp, #80]
    ldp d8, d9, [sp, #96]
    ldp d10, d11, [sp, #112]
    ldp d12, d13, [sp, #128]
    ldp d14, d15, [sp, #144]
    add sp, sp, #176
    .cfi_adjust_cfa_offset -176
    ret
    .cfi_endproc
    .size nyan_luca_fiber_switch, . - nyan_luca_fiber_switch

    // The bottom of a new stack: calls x20(x19). Nothing is above it, so a backtrace ends here.
    .p2align 4
    .globl nyan_luca_fiber_start
    .hidden nyan_luca_fiber_start
    .type nyan_luca_fiber_start, %function
nyan_luca_fiber_start:
    .cfi_startproc
    .cfi_undefined x30
    mov x0, x19
    blr x20
    brk #1
    .cfi_endproc
    .size nyan_luca_fiber_start, . - nyan_luca_fiber_start
)");
#else
#error "Luca System's fibers need a context switch for this processor (x86-64 and AArch64 are written)"
#endif

// The Itanium C++ ABI's per-thread state (both libstdc++ and libc++abi have it): the exceptions being handled, and how
// many are on their way.
namespace __cxxabiv1 {
struct __cxa_eh_globals;
extern "C" __cxa_eh_globals* __cxa_get_globals() noexcept;
}  // namespace __cxxabiv1

namespace nyan::luca {

namespace {

struct EhGlobals {
    void* caught;
    unsigned uncaught;
};

EhGlobals& ehGlobals() { return *reinterpret_cast<EhGlobals*>(__cxxabiv1::__cxa_get_globals()); }

// Thrown out of the yield() of a fiber whose stack is being given up. Not a std::exception, so that code which handles
// errors lets it pass.
struct Unwound {};

// Kanon.exe's globals 0x140b9f6a8 (the running fiber) and, through Fiber::resumer_, 0x140b9f6b8 (who runs it).
thread_local Fiber* tRunning = nullptr;

// Kanon.exe 0x14170c760: goes back to 1 instead of below 0.
int64_t nextSerial() {
    static int64_t last = 0;
    last = last == INT64_MAX ? 1 : last + 1;
    return last;
}

// What a stack may grow to: twice the exe's 1 MiB, because our own code may need more room than the exe's. Pages that
// are never touched cost nothing.
constexpr size_t kStackRoom = 0x200000;

size_t roundUp(size_t n, size_t to) { return (n + to - 1) / to * to; }

}  // namespace

Fiber::~Fiber() { destroy(); }

Fiber* Fiber::running() { return tRunning && !tRunning->isThread_ ? tRunning : nullptr; }
bool Fiber::onOwnStack() { return tRunning != nullptr; }

void Fiber::create(size_t stackSize, std::function<void()> body) {
    destroy();
    const long pageSize = sysconf(_SC_PAGESIZE);
    const size_t page = pageSize > 0 ? static_cast<size_t>(pageSize) : 0x1000;
    usable_ = roundUp(std::max(stackSize * 2, kStackRoom), page);
    mapped_ = usable_ + page;
    void* memory = mmap(nullptr, mapped_, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
    if (memory == MAP_FAILED) {
        mapped_ = usable_ = 0;
        fail("No memory for a fiber's stack");
    }
    memory_ = static_cast<uint8_t*>(memory);
    // Running out of stack must stop the program instead of writing over something else.
    mprotect(memory_, page, PROT_NONE);
    stack_ = memory_ + page;
    body_ = std::move(body);
    serial_ = nextSerial();
    canRun_ = true;
    prepare();
}

void Fiber::prepare() {
    // What nyan_luca_fiber_switch takes off the stack the first time.
    auto top = reinterpret_cast<uintptr_t>(stack_ + usable_) & ~static_cast<uintptr_t>(15);
    const auto start = reinterpret_cast<uintptr_t>(&nyan_luca_fiber_start);
    const auto self = reinterpret_cast<uintptr_t>(this);
    const auto function = reinterpret_cast<uintptr_t>(&Fiber::entry);
#if defined(__x86_64__)
    uint32_t sse = 0;
    uint16_t x87 = 0;
    asm volatile("stmxcsr %0\n\tfnstcw %1" : "=m"(sse), "=m"(x87));
    // Control words, r15, r14, r13, r12, rbx, rbp, return address, then 16 bytes of nothing: the start function is
    // entered with an aligned stack.
    uintptr_t frame[10] = {sse | static_cast<uintptr_t>(x87) << 32, 0, 0, 0, function, self, 0, start, 0, 0};
#else
    uint64_t fpcr = 0;
    asm volatile("mrs %0, fpcr" : "=r"(fpcr));
    // x19 ... x30, d8 ... d15, FPCR and 8 bytes of nothing.
    uintptr_t frame[22] = {};
    frame[0] = self;
    frame[1] = function;
    frame[11] = start;
    frame[20] = fpcr;
#endif
    top -= sizeof(frame);
    std::memcpy(reinterpret_cast<void*>(top), frame, sizeof(frame));
    sp_ = reinterpret_cast<void*>(top);
    started_ = false;
    unwinding_ = false;
    error_ = nullptr;
    caught_ = nullptr;
    uncaught_ = 0;
    fakeStack_ = nullptr;
}

void Fiber::remake() {
    if (!created()) return;
    if (active_) fail("A fiber can't be started over while it runs");
    if (started_) unwind();
    prepare();
}

void Fiber::destroy() {
    if (!created()) return;
    if (active_) fail("A fiber can't be destroyed while it runs");
    if (started_) unwind();
#if defined(NYAN_LUCA_TSAN)
    if (tsanFiber_) __tsan_destroy_fiber(tsanFiber_);
    tsanFiber_ = nullptr;
#endif
    munmap(memory_, mapped_);
    memory_ = stack_ = nullptr;
    mapped_ = usable_ = 0;
    sp_ = nullptr;
    canRun_ = false;
    error_ = nullptr;
    body_ = nullptr;
}

void Fiber::unwind() {
    unwinding_ = true;
    // The yield the function waits in throws. A function that catches everything and goes on gets it again at its next.
    switchIn();
    unwinding_ = false;
    error_ = nullptr;
}

void Fiber::run() {
    if (!created() || !canRun_) return;
    if (active_) fail("A fiber can't be run while it runs");
    switchIn();
    if (error_) std::rethrow_exception(std::exchange(error_, nullptr));
}

void Fiber::switchIn() {
    active_ = true;
    resumer_ = tRunning;
    tRunning = this;
    EhGlobals& eh = ehGlobals();
    const EhGlobals mine = eh;
    eh = {caught_, uncaught_};
#if defined(NYAN_LUCA_ASAN)
    void* fake = nullptr;
    __sanitizer_start_switch_fiber(&fake, stack_, usable_);
#endif
#if defined(NYAN_LUCA_TSAN)
    if (!tsanFiber_) tsanFiber_ = __tsan_create_fiber(0);
    tsanResumer_ = __tsan_get_current_fiber();
    __tsan_switch_to_fiber(tsanFiber_, 0);
#endif
    nyan_luca_fiber_switch(&resumerSp_, sp_);
#if defined(NYAN_LUCA_ASAN)
    __sanitizer_finish_switch_fiber(fake, nullptr, nullptr);
#endif
    caught_ = eh.caught;
    uncaught_ = eh.uncaught;
    eh = mine;
    tRunning = resumer_;
    resumer_ = nullptr;
    active_ = false;
}

void Fiber::switchOut() {
#if defined(NYAN_LUCA_ASAN)
    __sanitizer_start_switch_fiber(started_ ? &fakeStack_ : nullptr, resumerStack_, resumerSize_);
#endif
#if defined(NYAN_LUCA_TSAN)
    __tsan_switch_to_fiber(tsanResumer_, 0);
#endif
    nyan_luca_fiber_switch(&sp_, resumerSp_);
#if defined(NYAN_LUCA_ASAN)
    __sanitizer_finish_switch_fiber(fakeStack_, &resumerStack_, &resumerSize_);
#endif
}

// Kanon.exe 0x14024b700, CARTAGRA.exe 0x1402aea80.
void Fiber::entry(Fiber* self) {
#if defined(NYAN_LUCA_ASAN)
    __sanitizer_finish_switch_fiber(nullptr, &self->resumerStack_, &self->resumerSize_);
#endif
    self->started_ = true;
    try {
        if (self->body_) self->body_();
    } catch (const Unwound&) {
    } catch (...) {
        self->error_ = std::current_exception();
    }
    if (!self->unwinding_) self->canRun_ = false;
    self->started_ = false;
    self->switchOut();
    std::abort();  // nobody runs a finished stack
}

void Fiber::yield() {
    if (running()) leaveThread();
}

void Fiber::leaveThread() {
    Fiber* self = tRunning;
    if (!self) return;
    if (!self->unwinding_) self->switchOut();
    // A destructor that wants to wait while the stack goes away doesn't get to.
    if (self->unwinding_ && std::uncaught_exceptions() == 0) throw Unwound{};
}

}  // namespace nyan::luca

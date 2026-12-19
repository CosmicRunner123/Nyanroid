#include "nyan/ig/globals.hpp"

#include <algorithm>
#include <cstdio>
#include <span>
#include <type_traits>

#include "nyan/common/error.hpp"
#include "nyan/ig/fault.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/screens.hpp"

namespace nyan::ig {

namespace {

// Each Script.dll's header copies in its block, by address: {op, global, bytes}, read in every handler and
// dispatcher case (a C struct copy from the instruction at pc: dword MOVs; op 81's REP MOVSD of 7 dwords, Hiver
// FUN_10020680 0x1002068e; op 60's of 21, 0x1002311e; op 51's dword and byte, FUN_10021970 0x10021973 /
// 0x1002197c). Ops 06..0b's handlers (Hiver FUN_1001e520, FUN_1001e580, ..) share one 16-byte global. Hiver's ops
// 01, 81, 84, 78 and b9 copy below the search mask's buffer, right after the live save blob (op 01 0x10a49f8c,
// 1001f7d9; op 81's REP MOVSD to 0x10a49f90, 10020689; op 84 0x10a49fac, 1002248b; op 78 0x10a49fb0, 1001e03e; op
// b9 0x10a49fb4, 1001eadb): read by their own handlers only and below op 60's reach, kept in DllGlobals' low image
// for the reads and stores that reach them past the blob. Its op 00 copied to 0x10b2b464
// (FUN_1001efd0 0x1001efdf) until the fan patch replaced the handler (d3d9 0x1001d900, which copies nothing), so as
// installed no op writes 0x10b2b464..0x10b2b467.
constexpr HeaderCopy kHiver[] = {
    {0x3f, 0x10b2afb8, 4}, {0x1b, 0x10b2afbc, 4}, {0x68, 0x10b2afc0, 4}, {0x22, 0x10b2afc4, 8}, {0x13, 0x10b2afcc, 8},
    {0xbb, 0x10b2afd4, 8}, {0x7b, 0x10b2afdc, 4}, {0xb5, 0x10b2b040, 4}, {0x83, 0x10b2b044, 8}, {0xae, 0x10b2b04c, 4},
    {0x64, 0x10b2b050, 8}, {0x74, 0x10b2b058, 4}, {0xb8, 0x10b2b05c, 4}, {0x63, 0x10b2b060, 4}, {0x35, 0x10b2b064, 4},
    {0x0c, 0x10b2b068, 8}, {0x57, 0x10b2b070, 4}, {0xbc, 0x10b2b074, 8}, {0xb7, 0x10b2b07c, 4}, {0xb1, 0x10b2b0e0, 20},
    {0x23, 0x10b2b0f4, 4}, {0x28, 0x10b2b0f8, 8}, {0x1c, 0x10b2b100, 4}, {0x0e, 0x10b2b104, 8}, {0xb0, 0x10b2b10c, 4},
    {0x73, 0x10b2b110, 20}, {0x2d, 0x10b2b124, 12}, {0xbf, 0x10b2b130, 16}, {0x6a, 0x10b2b140, 4},
    {0x69, 0x10b2b144, 4}, {0x36, 0x10b2b148, 4}, {0x29, 0x10b2b14c, 4}, {0x60, 0x10b2b150, 84}, {0x4d, 0x10b2b1a4, 8},
    {0x62, 0x10b2b1ac, 4}, {0x5b, 0x10b2b1b0, 4}, {0x6b, 0x10b2b1b4, 4}, {0x9c, 0x10b2b218, 4}, {0x0d, 0x10b2b21c, 8},
    {0x27, 0x10b2b224, 8}, {0xaf, 0x10b2b290, 4}, {0x54, 0x10b2b294, 4}, {0x72, 0x10b2b298, 20}, {0x7c, 0x10b2b2ac, 4},
    {0xb6, 0x10b2b2b0, 4}, {0x6e, 0x10b2b2b4, 4}, {0x05, 0x10b2b2b8, 8}, {0x3a, 0x10b2b2c0, 4}, {0x24, 0x10b2b2c4, 8},
    {0xc0, 0x10b2b2cc, 16}, {0x51, 0x10b2b2dc, 5}, {0x11, 0x10b2b2e4, 8}, {0x21, 0x10b2b2ec, 4}, {0x10, 0x10b2b350, 4},
    {0x25, 0x10b2b354, 12}, {0x2a, 0x10b2b360, 4}, {0x06, 0x10b2b364, 16}, {0x07, 0x10b2b364, 16},
    {0x08, 0x10b2b364, 16}, {0x09, 0x10b2b364, 16}, {0x0a, 0x10b2b364, 16}, {0x0b, 0x10b2b364, 16},
    {0xb2, 0x10b2b374, 8}, {0x66, 0x10b2b37c, 4}, {0x5a, 0x10b2b380, 4}, {0x12, 0x10b2b384, 4}, {0x50, 0x10b2b388, 12},
    {0x59, 0x10b2b394, 4}, {0xb4, 0x10b2b398, 4}, {0x48, 0x10b2b39c, 4}, {0x79, 0x10b2b3a0, 4}, {0x0f, 0x10b2b3a4, 4},
    {0xbd, 0x10b2b3a8, 8}, {0x61, 0x10b2b3b0, 4}, {0x3b, 0x10b2b3b4, 8}, {0x67, 0x10b2b3bc, 4}, {0x4c, 0x10b2b3c0, 4},
    {0x7d, 0x10b2b3c4, 4}, {0x40, 0x10b2b3c8, 4}, {0x8b, 0x10b2b3cc, 4}, {0xba, 0x10b2b3d0, 4}, {0xbe, 0x10b2b3d4, 8},
    {0x5d, 0x10b2b3dc, 4}, {0x5e, 0x10b2b3e0, 4}, {0x1e, 0x10b2b3e4, 4}, {0x14, 0x10b2b3e8, 8}, {0xb3, 0x10b2b3f0, 4},
    {0x75, 0x10b2b3f4, 4}, {0x1d, 0x10b2b458, 8}, {0x33, 0x10b2b460, 4}, {0x2c, 0x10b2b468, 8}, {0xc1, 0x10b2b470, 4},
    {0x02, 0x10b2b474, 4}, {0x5f, 0x10b2b478, 8}, {0x16, 0x10b2b480, 8}, {0x04, 0x10b2b488, 8},
    {0x01, 0x10a49f8c, 4}, {0x81, 0x10a49f90, 28}, {0x84, 0x10a49fac, 4}, {0x78, 0x10a49fb0, 4}, {0xb9, 0x10a49fb4, 4},
};
constexpr HeaderCopy kAutomne[] = {
    {0x01, 0x10a43194, 4}, {0x81, 0x10a43198, 28}, {0x84, 0x10a431b4, 4}, {0x78, 0x10a431b8, 4}, {0xb9, 0x10a431bc, 4},
    {0x3f, 0x10a431c0, 4}, {0x1b, 0x10a431c4, 4}, {0x68, 0x10a431c8, 4}, {0x22, 0x10a431cc, 8}, {0x13, 0x10a431d4, 8},
    {0xbb, 0x10a431dc, 8}, {0x7b, 0x10a431e4, 4}, {0xb5, 0x10a43248, 4}, {0x83, 0x10a4324c, 8}, {0xae, 0x10a43254, 4},
    {0x64, 0x10a43258, 8}, {0x74, 0x10a43260, 4}, {0xb8, 0x10a43264, 4}, {0x63, 0x10a43268, 4}, {0x35, 0x10a4326c, 4},
    {0x0c, 0x10a43270, 8}, {0x57, 0x10a43278, 4}, {0xbc, 0x10a4327c, 8}, {0xb7, 0x10a43284, 4}, {0xb1, 0x10a432e8, 20},
    {0x23, 0x10a432fc, 4}, {0x28, 0x10a43300, 8}, {0x1c, 0x10a43308, 4}, {0x0e, 0x10a4330c, 8}, {0xb0, 0x10a43314, 4},
    {0x73, 0x10a43318, 20}, {0x2d, 0x10a4332c, 12}, {0xbf, 0x10a43338, 16}, {0x6a, 0x10a43348, 4},
    {0x69, 0x10a4334c, 4}, {0x36, 0x10a43350, 4}, {0x29, 0x10a43354, 4}, {0x60, 0x10a43358, 84}, {0x4d, 0x10a433ac, 8},
    {0x62, 0x10a433b4, 4}, {0x5b, 0x10a433b8, 4}, {0x6b, 0x10a433bc, 4}, {0x9c, 0x10a43420, 4}, {0x0d, 0x10a43424, 8},
    {0x27, 0x10a4342c, 8}, {0xaf, 0x10a43498, 4}, {0x54, 0x10a4349c, 4}, {0x72, 0x10a434a0, 20}, {0x7c, 0x10a434b4, 4},
    {0xb6, 0x10a434b8, 4}, {0x6e, 0x10a434bc, 4}, {0x05, 0x10a434c0, 8}, {0x3a, 0x10a434c8, 4}, {0x24, 0x10a434cc, 8},
    {0xc0, 0x10a434d4, 16}, {0x51, 0x10a434e4, 5}, {0x11, 0x10a434ec, 8}, {0x21, 0x10a434f4, 4}, {0x10, 0x10a43558, 4},
    {0x25, 0x10a4355c, 12}, {0x2a, 0x10a43568, 4}, {0x06, 0x10a4356c, 16}, {0x07, 0x10a4356c, 16},
    {0x08, 0x10a4356c, 16}, {0x09, 0x10a4356c, 16}, {0x0a, 0x10a4356c, 16}, {0x0b, 0x10a4356c, 16},
    {0xb2, 0x10a4357c, 8}, {0x66, 0x10a43584, 4}, {0x5a, 0x10a43588, 4}, {0x12, 0x10a4358c, 4}, {0x50, 0x10a43590, 12},
    {0x59, 0x10a4359c, 4}, {0xb4, 0x10a435a0, 4}, {0x48, 0x10a435a4, 4}, {0x79, 0x10a435a8, 4}, {0x0f, 0x10a435ac, 4},
    {0xbd, 0x10a435b0, 8}, {0x61, 0x10a435b8, 4}, {0x3b, 0x10a435bc, 8}, {0x67, 0x10a435c4, 4}, {0x4c, 0x10a435c8, 4},
    {0x7d, 0x10a435cc, 4}, {0x40, 0x10a435d0, 4}, {0x8b, 0x10a435d4, 4}, {0xba, 0x10a435d8, 4}, {0xbe, 0x10a435dc, 8},
    {0x5d, 0x10a435e4, 4}, {0x5e, 0x10a435e8, 4}, {0x1e, 0x10a435ec, 4}, {0x14, 0x10a435f0, 8}, {0xb3, 0x10a435f8, 4},
    {0x75, 0x10a435fc, 4}, {0x1d, 0x10a43660, 8}, {0x33, 0x10a43668, 4}, {0x00, 0x10a4366c, 4}, {0x2c, 0x10a43670, 8},
    {0xc1, 0x10a43678, 4}, {0x02, 0x10a4367c, 4}, {0x5f, 0x10a43680, 8}, {0x16, 0x10a43688, 8}, {0x04, 0x10a43690, 8},
};
constexpr HeaderCopy kEte[] = {
    {0x01, 0x10a42114, 4}, {0x81, 0x10a42118, 28}, {0x84, 0x10a42134, 4}, {0x78, 0x10a42138, 4}, {0xb9, 0x10a4213c, 4},
    {0x3f, 0x10a42140, 4}, {0x1b, 0x10a42144, 4}, {0x68, 0x10a42148, 4}, {0x22, 0x10a4214c, 8}, {0x13, 0x10a42154, 8},
    {0xbb, 0x10a4215c, 8}, {0x7b, 0x10a42164, 4}, {0xb5, 0x10a421c8, 4}, {0x83, 0x10a421cc, 8}, {0xae, 0x10a421d4, 4},
    {0x64, 0x10a421d8, 8}, {0x74, 0x10a421e0, 4}, {0xb8, 0x10a421e4, 4}, {0x63, 0x10a421e8, 4}, {0x35, 0x10a421ec, 4},
    {0x0c, 0x10a421f0, 8}, {0x57, 0x10a421f8, 4}, {0xbc, 0x10a421fc, 8}, {0xb7, 0x10a42204, 4}, {0xb1, 0x10a42268, 20},
    {0x23, 0x10a4227c, 4}, {0x28, 0x10a42280, 8}, {0x1c, 0x10a42288, 4}, {0x0e, 0x10a4228c, 8}, {0xb0, 0x10a42294, 4},
    {0x73, 0x10a42298, 20}, {0x2d, 0x10a422ac, 12}, {0x6a, 0x10a422b8, 4}, {0x69, 0x10a422bc, 4}, {0x36, 0x10a422c0, 4},
    {0x29, 0x10a422c4, 4}, {0x60, 0x10a422c8, 84}, {0x4d, 0x10a4231c, 8}, {0x62, 0x10a42324, 4}, {0x5b, 0x10a42328, 4},
    {0x6b, 0x10a4232c, 4}, {0x9c, 0x10a42390, 4}, {0x0d, 0x10a42394, 8}, {0x27, 0x10a4239c, 8}, {0xaf, 0x10a42408, 4},
    {0x54, 0x10a4240c, 4}, {0x72, 0x10a42410, 20}, {0x7c, 0x10a42424, 4}, {0xb6, 0x10a42428, 4}, {0x6e, 0x10a4242c, 4},
    {0x05, 0x10a42430, 8}, {0x3a, 0x10a42438, 4}, {0x24, 0x10a4243c, 8}, {0x51, 0x10a42444, 5}, {0x11, 0x10a4244c, 8},
    {0x21, 0x10a42454, 4}, {0x10, 0x10a424b8, 4}, {0x25, 0x10a424bc, 12}, {0x2a, 0x10a424c8, 4},
    {0x06, 0x10a424cc, 16}, {0x07, 0x10a424cc, 16}, {0x08, 0x10a424cc, 16}, {0x09, 0x10a424cc, 16},
    {0x0a, 0x10a424cc, 16}, {0x0b, 0x10a424cc, 16}, {0xb2, 0x10a424dc, 8}, {0x66, 0x10a424e4, 4}, {0x5a, 0x10a424e8, 4},
    {0x12, 0x10a424ec, 4}, {0x50, 0x10a424f0, 12}, {0x59, 0x10a424fc, 4}, {0xb4, 0x10a42500, 4}, {0x48, 0x10a42504, 4},
    {0x79, 0x10a42508, 4}, {0x0f, 0x10a4250c, 4}, {0xbd, 0x10a42510, 8}, {0x61, 0x10a42518, 4}, {0x3b, 0x10a4251c, 8},
    {0x67, 0x10a42524, 4}, {0x4c, 0x10a42528, 4}, {0x7d, 0x10a4252c, 4}, {0x40, 0x10a42530, 4}, {0x8b, 0x10a42534, 4},
    {0xba, 0x10a42538, 4}, {0xbe, 0x10a4253c, 8}, {0x5d, 0x10a42544, 4}, {0x5e, 0x10a42548, 4}, {0x1e, 0x10a4254c, 4},
    {0x14, 0x10a42550, 8}, {0xb3, 0x10a42558, 4}, {0x75, 0x10a4255c, 4}, {0x1d, 0x10a425c0, 8}, {0x33, 0x10a425c8, 4},
    {0x00, 0x10a425cc, 4}, {0x2c, 0x10a425d0, 8}, {0x02, 0x10a425d8, 4}, {0x5f, 0x10a425dc, 8}, {0x16, 0x10a425e4, 8},
    {0x04, 0x10a425ec, 8},
};
constexpr HeaderCopy kPrintemps[] = {
    {0x01, 0x104a6c88, 4}, {0x81, 0x104a6c8c, 28}, {0x84, 0x104a6ca8, 4}, {0x78, 0x104a6cac, 4}, {0xb9, 0x104a6cb0, 4},
    {0x3f, 0x104a6cb4, 4}, {0x1b, 0x104a6cb8, 4}, {0x68, 0x104a6cbc, 4}, {0x22, 0x104a6cc0, 8}, {0x13, 0x104a6cc8, 8},
    {0x7b, 0x104a6cd0, 4}, {0xb5, 0x104a6cd4, 4}, {0x83, 0x104a6d38, 8}, {0xae, 0x104a6d40, 4}, {0x64, 0x104a6d44, 8},
    {0x74, 0x104a6d4c, 4}, {0xb8, 0x104a6d50, 4}, {0x63, 0x104a6d54, 4}, {0x35, 0x104a6d58, 4}, {0x0c, 0x104a6d5c, 8},
    {0x57, 0x104a6d64, 4}, {0xb7, 0x104a6dc8, 4}, {0xb1, 0x104a6dcc, 20}, {0x23, 0x104a6de0, 4}, {0x28, 0x104a6de4, 8},
    {0x1c, 0x104a6dec, 4}, {0x0e, 0x104a6df0, 8}, {0xb0, 0x104a6df8, 4}, {0x73, 0x104a6dfc, 20}, {0x2d, 0x104a6e10, 12},
    {0x6a, 0x104a6e1c, 4}, {0x69, 0x104a6e20, 4}, {0x36, 0x104a6e24, 4}, {0x60, 0x104a6e28, 84}, {0x29, 0x104a6e7c, 4},
    {0x4d, 0x104a6e80, 8}, {0x62, 0x104a6e88, 4}, {0x5b, 0x104a6e8c, 4}, {0x6b, 0x104a6ef0, 4}, {0x9c, 0x104a6ef4, 4},
    {0x0d, 0x104a6ef8, 8}, {0x27, 0x104a6f00, 8}, {0xaf, 0x104a6f0c, 4}, {0x54, 0x104a6f70, 4}, {0x72, 0x104a6f74, 20},
    {0x7c, 0x104a6f88, 4}, {0xb6, 0x104a6f8c, 4}, {0x6e, 0x104a6f90, 4}, {0x05, 0x104a6f94, 8}, {0x3a, 0x104a6f9c, 4},
    {0x24, 0x104a6fa0, 8}, {0x51, 0x104a6fa8, 5}, {0x11, 0x104a6fb0, 8}, {0x21, 0x104a7018, 4}, {0x10, 0x104a701c, 4},
    {0x25, 0x104a7020, 12}, {0x2a, 0x104a702c, 4}, {0x06, 0x104a7030, 16}, {0x07, 0x104a7030, 16},
    {0x08, 0x104a7030, 16}, {0x09, 0x104a7030, 16}, {0x0a, 0x104a7030, 16}, {0x0b, 0x104a7030, 16},
    {0xb2, 0x104a7040, 8}, {0x66, 0x104a7048, 4}, {0x5a, 0x104a704c, 4}, {0x12, 0x104a7050, 4}, {0x50, 0x104a7054, 12},
    {0x59, 0x104a7060, 4}, {0xb4, 0x104a7064, 4}, {0x48, 0x104a7068, 4}, {0x79, 0x104a706c, 4}, {0x0f, 0x104a7070, 4},
    {0x61, 0x104a7074, 4}, {0x3b, 0x104a7078, 8}, {0x67, 0x104a7080, 4}, {0x4c, 0x104a7084, 4}, {0x7d, 0x104a7088, 4},
    {0x40, 0x104a708c, 4}, {0x8b, 0x104a7090, 4}, {0xba, 0x104a7094, 4}, {0x5d, 0x104a7098, 4}, {0x5e, 0x104a709c, 4},
    {0x1e, 0x104a70a0, 4}, {0x14, 0x104a70a4, 8}, {0xb3, 0x104a70ac, 4}, {0x75, 0x104a70b0, 4}, {0x33, 0x104a70b4, 4},
    {0x1d, 0x104a7118, 8}, {0x00, 0x104a7120, 4}, {0x2c, 0x104a7124, 8}, {0x02, 0x104a712c, 4}, {0x5f, 0x104a7130, 8},
    {0x16, 0x104a7138, 8}, {0x04, 0x104a7140, 8},
};

// The choice particles' six arrays (48 words each) and their clock, between the copies: the choice's step
// (Hiver 0x100282ac..; Printemps 0x1002340c..) and the scene draw (Printemps 0x1002059a..) name each.
constexpr DllGlobals::ParticleArrays kHiverParticles{0x10b2afe0, 0x10b2b080, 0x10b2b1b8, 0x10b2b22c,
                                                     0x10b2b230, 0x10b2b2f0, 0x10b2b3f8};
constexpr DllGlobals::ParticleArrays kAutomneParticles{0x10a431e8, 0x10a43288, 0x10a433c0, 0x10a43434,
                                                       0x10a43438, 0x10a434f8, 0x10a43600};
constexpr DllGlobals::ParticleArrays kEteParticles{0x10a42168, 0x10a42208, 0x10a42330, 0x10a423a4,
                                                   0x10a423a8, 0x10a42458, 0x10a42560};
constexpr DllGlobals::ParticleArrays kPrintempsParticles{0x104a6cd8, 0x104a6d68, 0x104a6e90, 0x104a6f08,
                                                         0x104a6f10, 0x104a6fb8, 0x104a70b8};

// The block: from the first copy to the engine's globals (Hiver: from the mask buffer's end); Hiver's low copies.
struct Block {
    uint32_t begin, end;
    uint32_t lowBegin, lowEnd;
    std::span<const HeaderCopy> copies;
    DllGlobals::ParticleArrays particles;
};
Block blockOf(Volume v) {
    switch (v) {
    case Volume::Hiver: return {0x10b2afb8, 0x10b2b490, 0x10a49f8c, 0x10a49fb8, kHiver, kHiverParticles};
    case Volume::Automne: return {0x10a43194, 0x10a43698, 0, 0, kAutomne, kAutomneParticles};
    case Volume::Ete: return {0x10a42114, 0x10a425f4, 0, 0, kEte, kEteParticles};
    case Volume::Printemps: break;
    }
    return {0x104a6c88, 0x104a7148, 0, 0, kPrintemps, kPrintempsParticles};
}

// The engine's globals after the block, up to op 60's entry 255 (its copy + 4 + 0x3fc), one dword each, with
// every reference in the four DLLs read (their writers named here in Hiver's terms; the others' the same code):
enum class Tail : uint8_t {
    Screen,       // a state's screen object (enter pass FUN_1000b4f0 / exit pass FUN_1000b990): 0 while none
    Sound,        // SoundState::objects[arg]: 0 while none
    Heap,         // a heap address (`what`), set before any script runs
    Typed,        // only ever zeroed, by the typing's end (clearTypedGlobals), and read by nothing
    Unreferenced, // no reference in the DLL: zero (bss) until a store
    Freed,        // Printemps 0x104a7154 / 0x104a7158: only FUN_1000b540 reads them, to free them (printempsFreeObjects)
    Libm,         // the static CRT's ___libm_error_support flag and pointer: 0, read only by its math error path
    Flags,        // 4 bytes: the run flag, the exit request, the quit dialog's sub-state, a byte only zeroed (Typed)
    QuitAlpha,    // the quit dialog's alpha (UpdateFrame 1000c3e1.. / 1000c60e)
    QuitStart,    // its start time (1000c480, 1000c545)
    CursorStamp,  // TextState::cursorStamp (the interpreter reset's timeGetTime, 10029473)
    RawButtons,   // the exports' MK_ word (OnMouseDown / Up 0x1000c930.., the Enter / Space keys)
    RawX, RawY,   // the exports' position
    RawWheel,     // OnMouseWheel's delta
    Buttons,      // 4 bytes: the latch's L, R, M, Shift (FUN_10011870: 0 or 1)
    Ctrl,         // the latch's Ctrl byte (0 or 1); the 3 bytes after it are never referenced
    X, Y, Wheel,  // the latch's copies
    Sse2,         // the static CRT's SSE2 flag
};
struct TailField {
    uint32_t va;
    Tail kind;
    uint8_t arg;  // the screen state, the sound object's index
    const char* what = nullptr;
};

constexpr const char* kStateBlock = "the state object's pointer (FUN_1000a370's operator new)";
constexpr const char* kFrameLayer = "the frame layer FLOWERS.exe passes to Initialize";
constexpr const char* kQuitLayer = "a quit dialog layer (Initialize's CreateLayer)";
constexpr const char* kInterpreter = "the interpreter object's pointer";
constexpr const char* kFacet =
    "the C++ library's cached codecvt facet (use_facet's operator new, Hiver FUN_10004e70 0x10004f68; set by the "
    "script loader's string conversion FUN_10004070)";
constexpr const char* kPiob = "the CRT's stream table (__initstdio's calloc)";

// Hiver 0x10b2b490..0x10b2b553 (the last entry 0x10b2b550). 0x10b2b4f8..0x10b2b507: zeroed by the typing's end
// (10029455..10029464), as is the flags' fourth byte 0x10b2b4a3 (10029469; sp 0x104a7163 10024512, se 0x10a42607
// 100249b1, sa 0x10a436ab 10025169). The latch's Ctrl byte's three after it: no reference.
constexpr TailField kHiverTail[] = {
    {0x10b2b490, Tail::Screen, 0x0e}, {0x10b2b494, Tail::Screen, 0x0c}, {0x10b2b498, Tail::Screen, 0x0d},
    {0x10b2b49c, Tail::Heap, 0, kStateBlock}, {0x10b2b4a0, Tail::Flags, 0}, {0x10b2b4a4, Tail::Heap, 0, kFrameLayer},
    {0x10b2b4a8, Tail::Heap, 0, kQuitLayer}, {0x10b2b4ac, Tail::Heap, 0, kQuitLayer}, {0x10b2b4b0, Tail::QuitAlpha, 0},
    {0x10b2b4b4, Tail::QuitStart, 0}, {0x10b2b4b8, Tail::Screen, 0x0b}, {0x10b2b4bc, Tail::Screen, 0x00},
    {0x10b2b4c0, Tail::Screen, 0x2c}, {0x10b2b4c4, Tail::Screen, 0x2d}, {0x10b2b4c8, Tail::Screen, 0x1a},
    {0x10b2b4cc, Tail::Screen, 0x09}, {0x10b2b4d0, Tail::Sound, 0}, {0x10b2b4d4, Tail::Sound, 1},
    {0x10b2b4d8, Tail::Sound, 2}, {0x10b2b4dc, Tail::Sound, 3}, {0x10b2b4e0, Tail::Sound, 4},
    {0x10b2b4e4, Tail::Sound, 5}, {0x10b2b4e8, Tail::Screen, 0x28}, {0x10b2b4ec, Tail::Screen, 0x2a},
    {0x10b2b4f0, Tail::Screen, 0x0a}, {0x10b2b4f4, Tail::Heap, 0, kInterpreter}, {0x10b2b4f8, Tail::Typed, 0},
    {0x10b2b4fc, Tail::Typed, 0}, {0x10b2b500, Tail::Typed, 0}, {0x10b2b504, Tail::Typed, 0},
    {0x10b2b508, Tail::CursorStamp, 0}, {0x10b2b50c, Tail::Screen, 0x01}, {0x10b2b510, Tail::Screen, 0x1f},
    {0x10b2b514, Tail::Screen, 0x23}, {0x10b2b518, Tail::Screen, 0x1e}, {0x10b2b51c, Tail::Screen, 0x22},
    {0x10b2b520, Tail::Screen, 0x20}, {0x10b2b524, Tail::Screen, 0x21}, {0x10b2b528, Tail::Screen, 0x24},
    {0x10b2b52c, Tail::RawButtons, 0}, {0x10b2b530, Tail::RawX, 0}, {0x10b2b534, Tail::RawY, 0},
    {0x10b2b538, Tail::RawWheel, 0}, {0x10b2b53c, Tail::Buttons, 0}, {0x10b2b540, Tail::Ctrl, 0},
    {0x10b2b544, Tail::X, 0}, {0x10b2b548, Tail::Y, 0}, {0x10b2b54c, Tail::Wheel, 0},
    {0x10b2b550, Tail::Heap, 0, kFacet},
    // Past op 60's last entry, the static CRT's as in the older three (whose tails hold them): ___libm_error_support's
    // flag and pointer (read only, 10067519 / 10067521), the SSE2 flag (10066450.., set at 100667b9 / 100667c5),
    // __piob (10061024.., read at 100642ca..).
    {0x10b2b554, Tail::Libm, 0}, {0x10b2b558, Tail::Libm, 0}, {0x10b2b55c, Tail::Sse2, 0},
    {0x10b2b560, Tail::Heap, 0, kPiob},
};
// Automne 0x10a43698..0x10a4375b (entry 255: 0x10a43758). 0x10a436fc..0x10a4370b: zeroed by the typing's end
// (10025155..10025164). 0x10a43754 / 0x10a43758: the static CRT's ___libm_error_support pointers (0x10061819 /
// 0x10061821), only read: 0.
constexpr TailField kAutomneTail[] = {
    {0x10a43698, Tail::Screen, 0x0e}, {0x10a4369c, Tail::Screen, 0x0c}, {0x10a436a0, Tail::Screen, 0x0d},
    {0x10a436a4, Tail::Heap, 0, kStateBlock}, {0x10a436a8, Tail::Flags, 0}, {0x10a436ac, Tail::Heap, 0, kFrameLayer},
    {0x10a436b0, Tail::Heap, 0, kQuitLayer}, {0x10a436b4, Tail::Heap, 0, kQuitLayer}, {0x10a436b8, Tail::QuitAlpha, 0},
    {0x10a436bc, Tail::QuitStart, 0}, {0x10a436c0, Tail::Screen, 0x0b}, {0x10a436c4, Tail::Screen, 0x00},
    {0x10a436c8, Tail::Screen, 0x2b}, {0x10a436cc, Tail::Screen, 0x1a}, {0x10a436d0, Tail::Screen, 0x09},
    {0x10a436d4, Tail::Sound, 0}, {0x10a436d8, Tail::Sound, 1}, {0x10a436dc, Tail::Sound, 2},
    {0x10a436e0, Tail::Sound, 3}, {0x10a436e4, Tail::Sound, 4}, {0x10a436e8, Tail::Sound, 5},
    {0x10a436ec, Tail::Screen, 0x27}, {0x10a436f0, Tail::Screen, 0x29}, {0x10a436f4, Tail::Screen, 0x0a},
    {0x10a436f8, Tail::Heap, 0, kInterpreter}, {0x10a436fc, Tail::Typed, 0}, {0x10a43700, Tail::Typed, 0},
    {0x10a43704, Tail::Typed, 0}, {0x10a43708, Tail::Typed, 0}, {0x10a4370c, Tail::CursorStamp, 0},
    {0x10a43710, Tail::Screen, 0x01}, {0x10a43714, Tail::Screen, 0x1f}, {0x10a43718, Tail::Screen, 0x23},
    {0x10a4371c, Tail::Screen, 0x1e}, {0x10a43720, Tail::Screen, 0x22}, {0x10a43724, Tail::Screen, 0x20},
    {0x10a43728, Tail::Screen, 0x21}, {0x10a4372c, Tail::RawButtons, 0}, {0x10a43730, Tail::RawX, 0},
    {0x10a43734, Tail::RawY, 0}, {0x10a43738, Tail::RawWheel, 0}, {0x10a4373c, Tail::Buttons, 0},
    {0x10a43740, Tail::Ctrl, 0}, {0x10a43744, Tail::X, 0}, {0x10a43748, Tail::Y, 0}, {0x10a4374c, Tail::Wheel, 0},
    {0x10a43750, Tail::Heap, 0, kFacet}, {0x10a43754, Tail::Libm, 0}, {0x10a43758, Tail::Libm, 0},
};
// Ete 0x10a425f4..0x10a426cb (entry 255: 0x10a426c8). 0x10a42658..0x10a42667: zeroed by the typing's end
// (1002499d..100249ac). 0x10a426b0 / 0x10a426b4: ___libm_error_support's, only
// read: 0. 0x10a426b8: the CRT's SSE2 flag (FUN_1005f7a8, from the initializer table 0x100641b0). 0x10a426bc:
// __piob. 0x10a426c0..0x10a426cb: no reference: 0.
constexpr TailField kEteTail[] = {
    {0x10a425f4, Tail::Screen, 0x0e}, {0x10a425f8, Tail::Screen, 0x0c}, {0x10a425fc, Tail::Screen, 0x0d},
    {0x10a42600, Tail::Heap, 0, kStateBlock}, {0x10a42604, Tail::Flags, 0}, {0x10a42608, Tail::Heap, 0, kFrameLayer},
    {0x10a4260c, Tail::Heap, 0, kQuitLayer}, {0x10a42610, Tail::Heap, 0, kQuitLayer}, {0x10a42614, Tail::QuitAlpha, 0},
    {0x10a42618, Tail::QuitStart, 0}, {0x10a4261c, Tail::Screen, 0x0b}, {0x10a42620, Tail::Screen, 0x00},
    {0x10a42624, Tail::Screen, 0x2b}, {0x10a42628, Tail::Screen, 0x1a}, {0x10a4262c, Tail::Screen, 0x09},
    {0x10a42630, Tail::Sound, 0}, {0x10a42634, Tail::Sound, 1}, {0x10a42638, Tail::Sound, 2},
    {0x10a4263c, Tail::Sound, 3}, {0x10a42640, Tail::Sound, 4}, {0x10a42644, Tail::Sound, 5},
    {0x10a42648, Tail::Screen, 0x27}, {0x10a4264c, Tail::Screen, 0x29}, {0x10a42650, Tail::Screen, 0x0a},
    {0x10a42654, Tail::Heap, 0, kInterpreter}, {0x10a42658, Tail::Typed, 0}, {0x10a4265c, Tail::Typed, 0},
    {0x10a42660, Tail::Typed, 0}, {0x10a42664, Tail::Typed, 0}, {0x10a42668, Tail::CursorStamp, 0},
    {0x10a4266c, Tail::Screen, 0x01}, {0x10a42670, Tail::Screen, 0x1f}, {0x10a42674, Tail::Screen, 0x23},
    {0x10a42678, Tail::Screen, 0x1e}, {0x10a4267c, Tail::Screen, 0x22}, {0x10a42680, Tail::Screen, 0x20},
    {0x10a42684, Tail::Screen, 0x21}, {0x10a42688, Tail::RawButtons, 0}, {0x10a4268c, Tail::RawX, 0},
    {0x10a42690, Tail::RawY, 0}, {0x10a42694, Tail::RawWheel, 0}, {0x10a42698, Tail::Buttons, 0},
    {0x10a4269c, Tail::Ctrl, 0}, {0x10a426a0, Tail::X, 0}, {0x10a426a4, Tail::Y, 0}, {0x10a426a8, Tail::Wheel, 0},
    {0x10a426ac, Tail::Heap, 0, kFacet}, {0x10a426b0, Tail::Libm, 0}, {0x10a426b4, Tail::Libm, 0},
    {0x10a426b8, Tail::Sse2, 0}, {0x10a426bc, Tail::Heap, 0, kPiob}, {0x10a426c0, Tail::Unreferenced, 0},
    {0x10a426c4, Tail::Unreferenced, 0}, {0x10a426c8, Tail::Unreferenced, 0},
};
// Printemps 0x104a7148..0x104a722b (entry 255: 0x104a7228). 0x104a7154 / 0x104a7158: freed and zeroed by
// FUN_1000b540 only. 0x104a71b4..0x104a71c3: zeroed by the typing's end (100244fe..1002450d).
// 0x104a720c / 0x104a7210: ___libm_error_support's: 0. 0x104a7214: the SSE2 flag (FUN_1005bfd8, initializer table
// 0x100601b0). 0x104a7218: __piob. 0x104a721c..0x104a722b: no reference: 0.
constexpr TailField kPrintempsTail[] = {
    {0x104a7148, Tail::Screen, 0x0e}, {0x104a714c, Tail::Screen, 0x0c}, {0x104a7150, Tail::Screen, 0x0d},
    {0x104a7154, Tail::Freed, 0}, {0x104a7158, Tail::Freed, 0}, {0x104a715c, Tail::Heap, 0, kStateBlock},
    {0x104a7160, Tail::Flags, 0}, {0x104a7164, Tail::Heap, 0, kFrameLayer}, {0x104a7168, Tail::Heap, 0, kQuitLayer},
    {0x104a716c, Tail::Heap, 0, kQuitLayer}, {0x104a7170, Tail::QuitAlpha, 0}, {0x104a7174, Tail::QuitStart, 0},
    {0x104a7178, Tail::Screen, 0x0b}, {0x104a717c, Tail::Screen, 0x00}, {0x104a7180, Tail::Screen, 0x2b},
    {0x104a7184, Tail::Screen, 0x1a}, {0x104a7188, Tail::Screen, 0x09}, {0x104a718c, Tail::Sound, 0},
    {0x104a7190, Tail::Sound, 1}, {0x104a7194, Tail::Sound, 2}, {0x104a7198, Tail::Sound, 3},
    {0x104a719c, Tail::Sound, 4}, {0x104a71a0, Tail::Sound, 5}, {0x104a71a4, Tail::Screen, 0x27},
    {0x104a71a8, Tail::Screen, 0x29}, {0x104a71ac, Tail::Screen, 0x0a}, {0x104a71b0, Tail::Heap, 0, kInterpreter},
    {0x104a71b4, Tail::Typed, 0}, {0x104a71b8, Tail::Typed, 0}, {0x104a71bc, Tail::Typed, 0}, {0x104a71c0, Tail::Typed, 0},
    {0x104a71c4, Tail::CursorStamp, 0}, {0x104a71c8, Tail::Screen, 0x01}, {0x104a71cc, Tail::Screen, 0x1f},
    {0x104a71d0, Tail::Screen, 0x23}, {0x104a71d4, Tail::Screen, 0x1e}, {0x104a71d8, Tail::Screen, 0x22},
    {0x104a71dc, Tail::Screen, 0x20}, {0x104a71e0, Tail::Screen, 0x21}, {0x104a71e4, Tail::RawButtons, 0},
    {0x104a71e8, Tail::RawX, 0}, {0x104a71ec, Tail::RawY, 0}, {0x104a71f0, Tail::RawWheel, 0},
    {0x104a71f4, Tail::Buttons, 0}, {0x104a71f8, Tail::Ctrl, 0}, {0x104a71fc, Tail::X, 0}, {0x104a7200, Tail::Y, 0},
    {0x104a7204, Tail::Wheel, 0}, {0x104a7208, Tail::Heap, 0, kFacet}, {0x104a720c, Tail::Libm, 0},
    {0x104a7210, Tail::Libm, 0}, {0x104a7214, Tail::Sse2, 0}, {0x104a7218, Tail::Heap, 0, kPiob},
    {0x104a721c, Tail::Unreferenced, 0}, {0x104a7220, Tail::Unreferenced, 0}, {0x104a7224, Tail::Unreferenced, 0}, {0x104a7228, Tail::Unreferenced, 0},
};

std::span<const TailField> tailOf(Volume v) {
    switch (v) {
    case Volume::Hiver: return kHiverTail;
    case Volume::Automne: return kAutomneTail;
    case Volume::Ete: return kEteTail;
    case Volume::Printemps: break;
    }
    return kPrintempsTail;
}

// The first read through a screen object's pointer at each of its uses, for a pointer a store of the script's made
// non-null while its object does not exist (wildScreen): the exit pass's destructor (`state != v && pointer != 0`;
// Hiver FUN_1000b990, sp FUN_1000b090, se FUN_1000b390, sa FUN_1000b560: each case's call, read to its first access
// through the object), or the exit pass's own free of it (operator delete: the CRT heap's); the frame draw's case
// for the state (Hiver FUN_1000b170's switch 1000b2f3, its byte table 0x1000b4c0 and jump table 0x1000b47c; sp
// 1000aa1d, se 1000ad23, sa 1000af23: `pointer != 0` then the object's draw), else the state switch's case (its
// frame function) when the state is v; and the teardown (Terminate) the same destructors.
struct ScreenUse {
    uint8_t state;
    int32_t dtor;       // the destructor's first read [p + dtor] (a dword); -1: the exit pass frees p itself
    int8_t preClear;    // the destructor's FUN_1000bcc0(slot) before that read (ESI = slot); -1 none
    int32_t draw;       // the frame draw's first read; -1: the draw has no case for the state
    uint8_t drawSize;   // its width (1: a byte, 4: a dword)
    int32_t frame;      // the frame function's first read (the states the draw has no case for); -1 none
};
// Hiver: 1000ab30 [ESI+0x194], 1000ab80 [ESI+0x8b4], 100012a0 (FUN_1000bcc0(10), then [EBX+0x254]), 10011f60
// [EBP+0x11cc], 10017ed0 [ESI+0x244], 1000cc70 [EBX+0x254], 10008b20 (FUN_1000bcc0(12), then [EDI+0x94]), 1000abd0
// [ESI+0xc], 1000ac00 [ESI+0xf8], 10034fe0 [ESI+0x318], 0x20 inline [p+0x2e4] (1000bb88), 1003bc00 [ESI+0x14c],
// 10039760 [ESI+0x10c], 0x23 inline [p+0x160] (1000bc18), 1000ac50 [ESI+0x700], 10016040 [ESI+0x54], 1000aca0
// [ESI+0x18]; states 0, 0x2c, 0x2d: free (1000b9ab, 1000b9cc, 1000b9ed). Draws: 10033790 byte [ESI+0x114],
// 10012070 byte [ESI+0x58], 10018050 [ESI+0x244], 1000ce80 [EDI+0x254], 10005bf0 byte [ESI], 100013a0 [ESI+0x254],
// 1000b392 [EAX+0xc], 100384e0 [ESI+0xf8], 10035130 byte [ESI+0x26], 1003aaa0 [ESI+0x2e4], 1003bd00 [ESI+0x14c],
// 100398d0 [ESI+0x10c], 10036ee0 [ESI+0x160], 1003c9f0 [ESI+0x700], 10016120 byte [ESI+4], 100174e0 [ESI+0x18].
// Frame functions of the states without a draw case: 1000f2d0 byte [ESI], 10008b90 byte [ESI], 1000f970 /
// 10010b30 byte [EDI] (a store of 5 or the read).
constexpr ScreenUse kHiverScreens[] = {
    {0x00, -1, -1, -1, 0, 0},         {0x2c, -1, -1, -1, 0, 0},        {0x2d, -1, -1, -1, 0, 0},
    {0x01, 0x194, -1, 0x114, 1, -1},  {0x0c, 0x8b4, -1, 0, 1, -1},     {0x0e, 0x254, 10, 0x254, 4, -1},
    {0x09, 0x11cc, -1, 0x58, 1, -1},  {0x0a, 0x244, -1, 0x244, 4, -1}, {0x0b, 0x254, -1, 0x254, 4, -1},
    {0x0d, 0x94, 12, -1, 0, 0},       {0x1a, 0xc, -1, 0xc, 4, -1},     {0x1e, 0xf8, -1, 0xf8, 4, -1},
    {0x1f, 0x318, -1, 0x26, 1, -1},   {0x20, 0x2e4, -1, 0x2e4, 4, -1}, {0x21, 0x14c, -1, 0x14c, 4, -1},
    {0x22, 0x10c, -1, 0x10c, 4, -1},  {0x23, 0x160, -1, 0x160, 4, -1}, {0x24, 0x700, -1, 0x700, 4, -1},
    {0x28, 0x54, -1, 4, 1, -1},       {0x2a, 0x18, -1, 0x18, 4, -1},
};
// Automne: 1000a7a0 [ESI+0x194], 1000a7f0 [ESI+0x8ac], 10001240 [EBX+0x25c], 1000fe00 [EBP+0x11cc], 10014f10
// [ESI+0x244], 1000c6e0 [ESI+0x250], 10008850 (FUN_1000b820(12), then [EDI+0x94]), 1000a840 [ESI+0xc], 1000a870
// [ESI+0xe0], 100302d0 [ESI+0x318], inline [p+0x2e4], 100377e0 [ESI+0x13c], 1000a8c0 [ESI+0x400], inline [p+0x160],
// 1000a910 [ESI+0x18] (0x27 and 0x29); 0, 0x2b free. Draws: 1002e6d0 byte +0x114, 1000ff10 byte +0x58, 10015080
// +0x244, 1000c8c0 +0x250, 10005ae0 byte +0, 10001330 +0x25c, +0xc, 100336a0 +0xe0, 10030420 byte +0x26, 100367c0
// +0x2e4, 10037900 +0x13c, 10034bf0 +0x400, 10031e20 +0x160, 10013f10 +0x18, 100146e0 +0x18. Frames: 1000ea90,
// 100088c0, 1000f070 byte +0.
constexpr ScreenUse kAutomneScreens[] = {
    {0x00, -1, -1, -1, 0, 0},         {0x2b, -1, -1, -1, 0, 0},        {0x01, 0x194, -1, 0x114, 1, -1},
    {0x0c, 0x8ac, -1, 0, 1, -1},      {0x0e, 0x25c, -1, 0x25c, 4, -1}, {0x09, 0x11cc, -1, 0x58, 1, -1},
    {0x0a, 0x244, -1, 0x244, 4, -1},  {0x0b, 0x250, -1, 0x250, 4, -1}, {0x0d, 0x94, 12, -1, 0, 0},
    {0x1a, 0xc, -1, 0xc, 4, -1},      {0x1e, 0xe0, -1, 0xe0, 4, -1},   {0x1f, 0x318, -1, 0x26, 1, -1},
    {0x20, 0x2e4, -1, 0x2e4, 4, -1},  {0x21, 0x13c, -1, 0x13c, 4, -1}, {0x22, 0x400, -1, 0x400, 4, -1},
    {0x23, 0x160, -1, 0x160, 4, -1},  {0x27, 0x18, -1, 0x18, 4, -1},   {0x29, 0x18, -1, 0x18, 4, -1},
};
// Ete: 1000a5c0 [ESI+0x17c], 1000a610 [ESI+0x8ac], 10001210 [EBX+0x25c], 1000fbc0 [EBP+0x11cc], 10014b20 [ESI+0x244],
// 1000c4b0 [ESI+0x250], 10008670 (FUN_1000b650(12), then [EDI+0x94]), 1000a660 [ESI+0xc], 1000a690 [ESI+0xe0],
// 1002fef0 [ESI+0x318], inline +0x2e4, 10036110 [ESI+0x13c], 1000a6e0 [ESI+0xe8], inline +0x160, 1000a730 [ESI+0x18]
// (0x27 and 0x29); 0, 0x2b free. Draws: 1002e530 byte +0xfc, 1000fcd0 byte +0x58, 10014c90 +0x244, 1000c690 +0x250,
// 10005ab0 byte +0, 10001300 +0x25c, +0xc, 10033190 +0xe0, 10030040 byte +0x26, 10035240 +0x2e4, 10036230 +0x13c,
// 10034560 +0xe8, 10031a30 +0x160, 10013c50 +0x18, 10014270 +0x18. Frames: 1000e860, 100086e0, 1000ee60 byte +0.
constexpr ScreenUse kEteScreens[] = {
    {0x00, -1, -1, -1, 0, 0},         {0x2b, -1, -1, -1, 0, 0},        {0x01, 0x17c, -1, 0xfc, 1, -1},
    {0x0c, 0x8ac, -1, 0, 1, -1},      {0x0e, 0x25c, -1, 0x25c, 4, -1}, {0x09, 0x11cc, -1, 0x58, 1, -1},
    {0x0a, 0x244, -1, 0x244, 4, -1},  {0x0b, 0x250, -1, 0x250, 4, -1}, {0x0d, 0x94, 12, -1, 0, 0},
    {0x1a, 0xc, -1, 0xc, 4, -1},      {0x1e, 0xe0, -1, 0xe0, 4, -1},   {0x1f, 0x318, -1, 0x26, 1, -1},
    {0x20, 0x2e4, -1, 0x2e4, 4, -1},  {0x21, 0x13c, -1, 0x13c, 4, -1}, {0x22, 0xe8, -1, 0xe8, 4, -1},
    {0x23, 0x160, -1, 0x160, 4, -1},  {0x27, 0x18, -1, 0x18, 4, -1},   {0x29, 0x18, -1, 0x18, 4, -1},
};
// Printemps: 1002bc10 [EBX+0x1c4], 1000a320 [ESI+0x8ac], 10001210 [EBX+0x25c], 1000fb80 [EBP+0x11cc], 10015420
// [ESI+0x244], 1000c1a0 [ESI+0x250], 100087a0 [ESI+0x94] (no slot clear), 1000a370 [ESI+0xc], 1000a3a0 [ESI+0xe0],
// 1002d560 [ESI+0x318], inline +0x4c4, 10032eb0 [ESI+0x13c], 1000a3f0 [ESI+0xe8], inline +0x160, 1000a440 [ESI+0x18],
// 100143d0 [ESI+0x40]; 0, 0x2b free. Draws: 1002bd70 byte +0xdc, 1000fc90 byte +0x58, 10015590 +0x244, 1000c380
// +0x250, 10005ae0 byte +0, 10001300 +0x25c, +0xc, 1002f930 +0xe0, 1002d6b0 byte +0x26, 10031f40 +0x4c4, 10032fd0
// +0x13c, 10030cf0 +0xe8, 1002f040 +0x160, 10013c70 +0x18, 10014470 +0x20. Frames: 1000e4b0, 10008800, 1000ebc0 byte +0.
constexpr ScreenUse kPrintempsScreens[] = {
    {0x00, -1, -1, -1, 0, 0},         {0x2b, -1, -1, -1, 0, 0},        {0x01, 0x1c4, -1, 0xdc, 1, -1},
    {0x0c, 0x8ac, -1, 0, 1, -1},      {0x0e, 0x25c, -1, 0x25c, 4, -1}, {0x09, 0x11cc, -1, 0x58, 1, -1},
    {0x0a, 0x244, -1, 0x244, 4, -1},  {0x0b, 0x250, -1, 0x250, 4, -1}, {0x0d, 0x94, -1, -1, 0, 0},
    {0x1a, 0xc, -1, 0xc, 4, -1},      {0x1e, 0xe0, -1, 0xe0, 4, -1},   {0x1f, 0x318, -1, 0x26, 1, -1},
    {0x20, 0x4c4, -1, 0x4c4, 4, -1},  {0x21, 0x13c, -1, 0x13c, 4, -1}, {0x22, 0xe8, -1, 0xe8, 4, -1},
    {0x23, 0x160, -1, 0x160, 4, -1},  {0x27, 0x18, -1, 0x18, 4, -1},   {0x29, 0x40, -1, 0x20, 4, -1},
};
const ScreenUse* screenUse(Volume v, uint8_t state) {
    std::span<const ScreenUse> t = v == Volume::Hiver     ? std::span<const ScreenUse>(kHiverScreens)
                                   : v == Volume::Automne ? std::span<const ScreenUse>(kAutomneScreens)
                                   : v == Volume::Ete     ? std::span<const ScreenUse>(kEteScreens)
                                                          : std::span<const ScreenUse>(kPrintempsScreens);
    for (const ScreenUse& u : t)
        if (u.state == state) return &u;
    return nullptr;
}
const TailField* screenField(Volume v, uint8_t state) {
    for (const TailField& f : tailOf(v))
        if (f.kind == Tail::Screen && f.arg == state) return &f;
    return nullptr;
}

// Where a byte of the particles' arrays or their clock lies: `field` 0..5 the arrays (kind, x, y, size, phase,
// step) with the particle's index, 6 the clock; -1 outside them. `k` the byte within the word.
struct ParticleSlot {
    int field = -1;
    size_t index = 0;
    uint32_t k = 0;
};
ParticleSlot particleSlot(const DllGlobals::ParticleArrays& p, uint32_t va) {
    if (va >= p.clock && va < p.clock + 4) return {6, 0, va - p.clock};
    const uint32_t bases[6] = {p.kind, p.x, p.y, p.size, p.phase, p.step};
    for (int f = 0; f < 6; ++f)
        if (va >= bases[f] && va < bases[f] + 2 * 48) return {f, (va - bases[f]) / 2, (va - bases[f]) % 2};
    return {};
}
template <class P>
auto& particleWord(P& q, int field) {
    using W = std::conditional_t<std::is_const_v<P>, const uint16_t, uint16_t>;
    switch (field) {
    case 1: return reinterpret_cast<W&>(q.x);
    case 2: return reinterpret_cast<W&>(q.y);
    case 3: return reinterpret_cast<W&>(q.size);
    case 4: return reinterpret_cast<W&>(q.phase);
    case 5: return reinterpret_cast<W&>(q.step);
    default: return reinterpret_cast<W&>(q.kind);
    }
}


// The .data after the config block, the same in all four DLLs (the layout at the top of globals.hpp), and the regions
// before the block and after op 60's last entry.
struct DataLayout {
    uint32_t config, configEnd;  // the config block (0x10ad4 bytes)
    uint32_t loadCache, saveCache, liveBlob, blobSize;
    uint32_t mask, maskEnd;  // Hiver's search mask buffer (0 in the others)
    uint32_t tailEnd;        // after op 60's entry 255
    uint32_t crtEnd;         // after the CRT globals the tail table holds (Hiver's four past op 60's last entry)
};
const DataLayout& dataLayout(Volume v) {
    // The slot caches: the load screen's reader from 0x1008bdf8 (sh 1000e3f6), memset(cache, 0, 0x76c44) (1000e418..
    // 1000e426) and the stream's Read of 0x76c44 bytes (1000e554..1000e55b), the next slot + 0x76c44 up to 0x1052f8a0
    // (1000e62c / 1000e634); the save screen's from 0x1052f8a0 (100194bb; its text at cache + 0x685, 10019732); the
    // live blob (save_data.cpp liveBlob); the blob sizes (save-format.md 3.2).
    static const DataLayout sh{0x1007afb8, 0x1008ba8c, 0x1008bdf8, 0x1052f8a0, 0x109d3348, 0x76c44,
                               0x10a49fb8, 0x10b2afb8, 0x10b2b554, 0x10b2b564};
    static const DataLayout sa{0x10074e38, 0x1008590c, 0x10085c78, 0x10529130, 0x109cc5e8, 0x76bac,
                               0, 0, 0x10a4375c, 0x10a4375c};
    static const DataLayout se{0x10073db8, 0x1008488c, 0x10084bf8, 0x105280b0, 0x109cb568, 0x76bac,
                               0, 0, 0x10a426cc, 0x10a426cc};
    static const DataLayout sp{0x1006fd58, 0x1008082c, 0x10080b98, 0x1027a778, 0x10474358, 0x32930,
                               0, 0, 0x104a722c, 0x104a722c};
    switch (v) {
    case Volume::Printemps: return sp;
    case Volume::Ete: return se;
    case Volume::Automne: return sa;
    case Volume::Hiver: break;
    }
    return sh;
}

constexpr uint32_t kOverlays = 0x104;    // E + 0x104: the 16 overlay slots' layer pointers
// E + 0x144: SHGetSpecialFolderPathW's WCHAR[260] (0x208 bytes) in all four (Initialize: memset of its first 0x104
// bytes, then the call: sh 1000bf55..1000bf73 at 0x1008bbd0, sp 1000b5c5..1000b5e3 at 0x10080970, se 1000b875..1000b893
// at 0x100849d0, sa 1000baa5..1000bac3 at 0x10085a50; nothing reads it).
constexpr uint32_t kPathBuffer = 0x144;
constexpr uint32_t kQuitRects = 0x34c;   // E + 0x34c: the quit dialog's two RECTs
constexpr uint32_t kMaskSize = 0xe1000;

// Byte k of a 32-bit field as the DLL holds it (little endian), and the field with byte k replaced.
uint8_t byteOf(uint32_t v, uint32_t k) { return static_cast<uint8_t>(v >> (8 * k)); }
uint32_t withByte(uint32_t v, uint32_t k, uint8_t b) {
    return (v & ~(0xffu << (8 * k))) | (uint32_t{b} << (8 * k));
}
template <class T>
void storeByte(T& field, uint32_t k, uint8_t b) {
    field = static_cast<T>(withByte(static_cast<uint32_t>(field), k, b));
}

std::string hexva(uint32_t va) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%08x", va);
    return b;
}
std::string hexoff(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}

// A byte the DLL keeps as a bool: its own stores are 0 and 1 (the latch's AND 1, Hiver 10011870..100118bb; the
// run flag's 1000bfbd / 1000c63e / 10034ceb; the exit request's 1000c657 / 1000ca00; the consumers' MOV [byte],BL
// with EBX 0), and every reader tests it against 0: the run flag by UpdateFrame's MOVZX EAX (1000c920), which
// Himorogi tests with TEST EAX,EAX (10009689..1000968d); the exit request by CMP [byte],0 (1000c1c4, 1000c78c,
// 1000c7a6); the latch's L, R and Ctrl bytes by CMP [byte],0 or against a register XORed to 0, or MOV CL,[byte]
// then TEST CL,CL / CMP CL,BL (every reader in the four DLLs: sp/se/sa the same code); M and Shift have no reader.
// So a store of any value lands: Nyanroid's bool is the byte != 0, exactly as each reader takes it, and the byte
// itself, when it is not 0 or 1, is kept beside it (a shadow) for a read of the byte as a byte (readDataByte), until
// the DLL's own next store there (boolBytesStored).
DataStore storeBool(DllGlobals& d, uint32_t va, bool& field, uint8_t value) {
    field = value != 0;
    if (value > 1) d.setShadow(va, value);
    else d.clearShadow(va, 1);
    DataStore r;
    r.done = true;
    return r;
}
// The byte a bool-backed global holds: 0, or the raw byte a store left (1 when none).
uint8_t boolByte(const DllGlobals& d, uint32_t va, bool field) { return field ? d.shadow(va).value_or(1) : 0; }

}  // namespace

DllGlobals::DllGlobals(Volume volume) {
    const Block b = blockOf(volume);
    main_.begin = b.begin;
    main_.bytes.assign(b.end - b.begin, 0);  // .bss: zero at load
    main_.unknown.assign(main_.bytes.size(), 0);
    low_.begin = b.lowBegin;
    low_.bytes.assign(b.lowEnd - b.lowBegin, 0);
    low_.unknown.assign(low_.bytes.size(), 0);
    for (const HeaderCopy& c : b.copies) copies_[c.op] = c;
    particles_ = b.particles;
}

void DllGlobals::copyHeader(uint8_t op, ByteSpan script, size_t pc) {
    const HeaderCopy& c = copies_[op];
    if (c.bytes == 0) return;
    Image& im = main_.holds(c.va) ? main_ : low_;
    const size_t at = c.va - im.begin;
    for (size_t i = 0; i < c.bytes; ++i) {
        const bool inBuffer = pc + i < script.size();
        im.bytes[at + i] = inBuffer ? script[pc + i] : 0;
        im.unknown[at + i] = inBuffer ? 0 : 1;
    }
}

std::optional<uint8_t> DllGlobals::byte(uint32_t va) const {
    for (const Image* im : {&main_, &low_}) {
        if (!im->holds(va)) continue;
        if (im->unknown[va - im->begin]) return std::nullopt;
        return im->bytes[va - im->begin];
    }
    return std::nullopt;
}

void DllGlobals::setByte(uint32_t va, uint8_t value) {
    for (Image* im : {&main_, &low_}) {
        if (!im->holds(va)) continue;
        im->bytes[va - im->begin] = value;
        im->unknown[va - im->begin] = 0;
    }
}

std::optional<uint8_t> DllGlobals::shadow(uint32_t va) const {
    const auto it = shadow_.find(va);
    if (it == shadow_.end()) return std::nullopt;
    return it->second;
}

void DllGlobals::clearShadow(uint32_t va, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i) shadow_.erase(va + i);
}

void DllGlobals::loadAdd(const GameFiles& files, Volume volume) {
    // The loader maps .add's raw bytes (SizeOfRawData 0x1000 = its VirtualSize in all three); nothing writes them
    // before Initialize. Hiver's Script.dll has no .add.
    add_.clear();
    addRva_ = 0;
    if (volume == Volume::Hiver) return;
    const std::optional<PeImage>& dll = files.scriptDll();
    if (!dll) return;
    const PeImage::Section* s = dll->section(".add");
    if (!s) return;
    addRva_ = s->virtualAddress;
    add_.assign(s->virtualSize, 0);
    const Bytes& f = dll->bytes();
    for (uint32_t i = 0; i < s->virtualSize && i < s->fileSize && s->fileOffset + i < f.size(); ++i)
        add_[i] = f[s->fileOffset + i];
}

// Game's friend: the engine globals the core keeps private (the run flag, the exit request, the exports' raw
// input, the screen objects, the config block).
struct GlobalsAccess {
    static std::optional<uint8_t> byte(const Game& g, uint32_t va, std::string& what);
    static DataStore store(Game& g, uint32_t va, uint8_t value);
    static const Bytes& config(const Game& g) { return g.config_; }
};

namespace {

const TailField* tailField(Volume v, uint32_t va) {
    for (const TailField& f : tailOf(v))
        if (va >= f.va && va < f.va + 4) return &f;
    return nullptr;
}

std::string screenName(uint8_t state) {
    char name[48];
    std::snprintf(name, sizeof name, "state 0x%02x's screen object pointer", state);
    return name;
}

// The objects' sizes (their operator new): the state block (Hiver 1000bfd2 PUSH 0xc87bb4, sp 1000b642 0x42960, se
// 1000b8f2 0xc87aec, sa 1000bb22 0xc87b34) and the interpreter (sh 1000a81d 0x28a8, sp 1000a040 0x2a00, se 1000a2e4
// 0x2880, sa 1000a4c4 0x28a0): the bound of the first field read through their pointers.
uint32_t stateBlockSize(Volume v) {
    return v == Volume::Hiver ? 0xc87bb4 : v == Volume::Printemps ? 0x42960 : v == Volume::Ete ? 0xc87aec : 0xc87b34;
}
uint32_t interpreterSize(Volume v) {
    return v == Volume::Hiver ? 0x28a8 : v == Volume::Printemps ? 0x2a00 : v == Volume::Ete ? 0x2880 : 0x28a0;
}

// A heap pointer's dword as stores of the script's left it: the stored bytes (shadow), the others the heap's
// ("??"), e.g. "0x80??????".
std::string knownBytes(const DllGlobals& d, uint32_t va) {
    std::string out = "0x";
    for (int k = 3; k >= 0; --k) {
        char b[4];
        if (const std::optional<uint8_t> v = d.shadow(va + static_cast<uint32_t>(k))) std::snprintf(b, sizeof b, "%02x", *v);
        else std::snprintf(b, sizeof b, "??");
        out += b;
    }
    return out;
}

// The first read through a heap pointer some of whose bytes stores of the script's set (the others the heap's, any
// value), at an offset below `span`: an access violation for every value it can hold and every such offset (every
// address it can reach no-access for every placement: below 0x10000, or from 0x7fff0000 up, a sum past 2^32 wrapping
// into the first 64 KiB) ends the game (A: Game::crash); else the reason, B (what lies there is not settled).
std::string heapRead(const Game& g, uint32_t va, uint64_t span, const std::string& what) {
    const DllGlobals& d = g.globals;
    uint64_t lo = 0, hi = 0;
    for (uint32_t k = 0; k < 4; ++k) {
        const std::optional<uint8_t> b = d.shadow(va + k);
        lo |= uint64_t{b.value_or(0)} << (8 * k);
        hi |= uint64_t{b.value_or(0xff)} << (8 * k);
    }
    const bool high = lo >= kUserEnd && hi + span <= (uint64_t{1} << 32) + kUserLow;
    const bool low = hi + span <= kUserLow;
    if (high || low) g.crash(what + ": every address that read can reach is no-access wherever it lies: an access "
                                    "violation, the game ends");
    return what + " (B: the pointer's other bytes are the heap's, and what lies where it points is not settled)";
}

}  // namespace

// A byte of the globals: the particles' and the clock's from ChoiceState, the rest of the block from the image,
// the engine's from their owners. nullopt with `what` set when the DLL holds a heap value there.
std::optional<uint8_t> GlobalsAccess::byte(const Game& g, uint32_t va, std::string& what) {
    const DllGlobals& d = g.globals;
    if (const ParticleSlot p = particleSlot(d.particles(), va); p.field >= 0) {
        const uint32_t word = p.field == 6 ? g.choice.particleTime : particleWord(g.choice.particles[p.index], p.field);
        return static_cast<uint8_t>(word >> (8 * p.k));
    }
    if (d.inImage(va)) {
        if (std::optional<uint8_t> b = d.byte(va)) return b;
        what = "a header copy's bytes from past the script buffer's end (the heap after it)";
        return std::nullopt;
    }
    const TailField* f = tailField(g.volume(), va);
    if (!f) {
        what = "an address past op 60's last entry";
        return std::nullopt;
    }
    const uint32_t k4 = va - f->va;
    uint32_t value = 0;
    auto pointer = [&](bool exists, const std::string& name) -> std::optional<uint8_t> {
        if (!exists) return uint8_t{0};
        what = name + " (a heap address)";
        return std::nullopt;
    };
    switch (f->kind) {
    case Tail::Screen:
        // No object (or a state Nyanroid has no object for, whose case is a stop: Game::updateFrame): 0 as the
        // passes leave it, or what a store of the script's left there (wildScreen).
        if (!g.screenObjectExists(f->arg)) return byteOf(d.wild(f->va), k4);
        return pointer(true, screenName(f->arg));
    case Tail::Sound: return pointer(g.sound.objects[f->arg].exists, "a sound object's pointer");
    case Tail::Heap:
        // A byte a store of the script's set (the frame layer's, a quit layer's: the store lands); else the heap's.
        if (const std::optional<uint8_t> b = d.shadow(va)) return b;
        what = std::string(f->what) + " (a heap address)";
        return std::nullopt;
    case Tail::Typed:
    case Tail::Unreferenced:
    case Tail::Freed: return d.shadow(va).value_or(0);
    case Tail::Libm: return d.shadow(va).value_or(0);
    case Tail::Flags:
        switch (k4) {
        case 0: return boolByte(d, va, g.running_);
        case 1: return boolByte(d, va, g.exitRequested_);
        case 2: return g.boot.quit.sub;
        default: return d.shadow(va).value_or(0);
        }
    case Tail::QuitAlpha: value = static_cast<uint32_t>(g.boot.quit.alpha); break;
    case Tail::QuitStart: value = g.boot.quit.start; break;
    case Tail::CursorStamp: value = g.text.cursorStamp; break;
    case Tail::RawButtons: value = g.rawButtons_; break;
    case Tail::RawX: value = static_cast<uint32_t>(g.rawX_); break;
    case Tail::RawY: value = static_cast<uint32_t>(g.rawY_); break;
    case Tail::RawWheel: value = static_cast<uint32_t>(g.rawWheel_); break;
    case Tail::Buttons: {
        const Input& in = g.input();
        const bool bits[4] = {in.left, in.right, in.middle, in.shift};
        return boolByte(d, va, bits[k4]);
    }
    case Tail::Ctrl: return k4 == 0 ? boolByte(d, va, g.input().ctrl) : d.shadow(va).value_or(0);
    case Tail::X: value = static_cast<uint32_t>(g.input().x); break;
    case Tail::Y: value = static_cast<uint32_t>(g.input().y); break;
    case Tail::Wheel: value = static_cast<uint32_t>(g.input().wheel); break;
    // Guess: 1. The CRT's start-up sets it from CPUID's SSE2 bit (and the OS's support), which every CPU
    // Windows 8 and later runs on has.
    case Tail::Sse2: return d.shadow(va).value_or(byteOf(1, k4));
    }
    return byteOf(value, k4);
}

// A store onto the block or the engine globals after it (from the block's start to op 60's last entry).
DataStore GlobalsAccess::store(Game& g, uint32_t va, uint8_t value) {
    DllGlobals& d = g.globals;
    DataStore r;
    r.done = true;
    if (const ParticleSlot p = particleSlot(d.particles(), va); p.field >= 0) {
        if (p.field == 6) {
            storeByte(g.choice.particleTime, p.k, value);
        } else {
            uint16_t& w = particleWord(g.choice.particles[p.index], p.field);
            w = static_cast<uint16_t>(withByte(w, p.k, value));
        }
        return r;
    }
    if (d.inImage(va)) {
        d.setByte(va, value);
        return r;
    }
    const TailField* f = tailField(g.volume(), va);
    if (!f) {
        // Not reached: the tail tables cover the block's end to crtEnd without a gap (writeDataByte's caller).
        r.done = false;
        r.cls = 'C';
        r.why = hexva(va) + " has no field in Nyanroid's tail table (C: Nyanroid's check)";
        return r;
    }
    const uint32_t k = va - f->va;
    const std::string at = hexva(va);
    // An object pointer: the frame then uses or destroys the object through it (the exit pass FUN_1000b990
    // `state != v && pointer != 0`, the sound updates, the state's frame function, every frame's use of the state
    // block and the interpreter): a heap address changed, or a null pointer made non-null, goes to a destructor's
    // reads and the CRT heap's free with a block the binaries do not settle (B).
    auto pointer = [&](const std::string& name) {
        // The byte the pointer already holds (a null pointer's 0): nothing changes.
        std::string unused;
        if (const std::optional<uint8_t> b = byte(g, va, unused); b && *b == value) return r;
        r.done = false;
        r.cls = 'B';
        r.why = at + " is " + name + ", a heap address: the frame then uses or destroys its object through the "
                                     "changed pointer, whose other bytes are the heap's (B: the reads through it and "
                                     "the heap's handling of it are not settled)";
        return r;
    };
    switch (f->kind) {
    case Tail::Screen:
        // No object: the store lands (the pointer is the stored bytes, the rest 0); its first use reads through it
        // (wildScreenUse: the exit pass, the frame draw or the frame function, the teardown).
        if (!g.screenObjectExists(f->arg)) {
            d.setWild(f->va, withByte(d.wild(f->va), k, value));
            return r;
        }
        // A heap address whose byte 3 the store makes 0x80 or more: no-access for every value (the objects' fields
        // lie below 0x10000, so a sum past 2^32 wraps into the first 64 KiB). With the state elsewhere the exit pass
        // reads through it at this frame's end (A, now); with the state on it the next frame's draw or frame function
        // does, after this frame is presented (C: that frame Nyanroid does not run past the store).
        if (k == 3 && value >= 0x80) {
            // (States 0, 0x2c, 0x2d and the older 0x2b: the exit pass frees the pointer itself: the heap's, B.)
            const ScreenUse* u = screenUse(g.volume(), f->arg);
            if (g.state() != f->arg && !(u && u->dtor >= 0)) return pointer(screenName(f->arg));
            if (g.state() != f->arg)
                g.crash(at + " makes " + screenName(f->arg) + " (a heap address) 0x" + hexoff(value) +
                        "??????: the exit pass's destructor reads through it, an access violation: the game ends");
            r.done = false;
            r.cls = 'C';
            r.why = at + " makes " + screenName(f->arg) + " (the current state's) no-access: the next frame's draw "
                         "or frame function reads through it, which ends the process (A) after this frame is "
                         "presented (C: Nyanroid's own stop, a frame early)";
            return r;
        }
        return pointer(screenName(f->arg));
    case Tail::Sound: {
        // The BGM object and the two SE slots are read through by every frame's sound tail (Hiver 1000c881..1000c8e4:
        // `pointer != 0` then FUN_10015b30 / FUN_10015db0, whose first read is `CMP byte [p+0x14],0`; sp 1000be8f..,
        // se 1000c139.., sa 1000c369..), at this frame's end at the latest; an op's or a screen's call may read it
        // first, at another offset of the 0x1c-byte object. The others (the system SE, slot 4, the voice) wait for
        // their next op or screen call.
        const bool perFrame = f->arg == SoundState::kBgm || f->arg == SoundState::kSe0 || f->arg == SoundState::kSe0 + 1;
        const std::string name = "sound object " + std::to_string(f->arg) + "'s pointer";
        if (!g.sound.objects[f->arg].exists) {
            // A null pointer: the stored byte, the others 0 (an earlier store to it stopped).
            if (value == 0) return r;  // the byte already there: nothing changes
            const uint32_t p = withByte(0, k, value);
            if (perFrame) {
                // Every offset of the object no-access (A), or every one in the user space (B: what lies there).
                if (uint64_t{p} + 0x1c <= kUserLow || p >= kUserEnd)
                    g.crash(at + " makes " + name + " " + hexva(p) + ": the frame's sound tail (or an earlier sound "
                                                                       "call) reads through it, an access violation: "
                                                                       "the game ends");
                if (p >= kUserLow && uint64_t{p} + 0x1c <= kUserEnd) {
                    r.done = false;
                    r.cls = 'B';
                    r.why = at + " makes " + name + " " + hexva(p) + ", which the frame's sound tail reads through (B: "
                                                                     "what lies there is not settled)";
                    return r;
                }
            }
            r.done = false;
            r.cls = 'C';
            r.why = at + " makes " + name + " " + hexva(p) + " (null before): the DLL then takes the object as there and "
                         "reads through the pointer at its first use, " +
                    (perFrame ? std::string("at an offset of the object that decides A or B here")
                              : std::string("an op's or a screen's sound call")) +
                    " (C: Nyanroid's own stop; its sound object holds no address, and that use is not placed)";
            return r;
        }
        if (k == 3 && value >= 0x80) {
            if (perFrame)
                g.crash(at + " makes " + name + " (a heap address) 0x" + hexoff(value) +
                        "??????: the frame's sound tail reads through it, an access violation: the game ends");
            r.done = false;
            r.cls = 'C';
            r.why = at + " makes " + name + " (a heap address) no-access: its next op's or screen's sound call ends "
                         "the process (A), a call Nyanroid does not place (C: Nyanroid's own stop)";
            return r;
        }
        return pointer(name);
    }
    case Tail::Heap: {
        // The store lands: the stored bytes are the pointer's, its others stay the heap's (shadow). Where it is read
        // through next (heapUse):
        if (f->what == kFrameLayer || f->what == kQuitLayer) {
            d.setShadow(va, value);
            return r;  // read through at the next draw or at Terminate (layerPointerUse)
        }
        if (f->what == kStateBlock || f->what == kInterpreter) {
            // Read through soon, its first read at an offset up to the object's size (S: the ops that take the
            // state block from the global, at the latest the switch's exit pass [S + state] this frame; I: the
            // screens' reads of the global, Hiver's sound tail [I + 0x1cc] at 1000c88e this frame, the older three's
            // next state function; the interpreter loop itself keeps I in ESI, sh 1001d8c0..1001d8e6, and passes it
            // to the handlers): A or B, decided now. (An older game's I may first be read in the next frame, after
            // this one is presented: Nyanroid ends the game at the store, a frame early.)
            // (Neither lands: the byte is held only for heapRead, and dropped whichever way it ends.)
            d.setShadow(va, value);
            struct Drop {
                DllGlobals& d;
                uint32_t va;
                ~Drop() { d.clearShadow(va, 1); }
            } drop{d, va};
            const bool state = f->what == kStateBlock;
            const std::string why = heapRead(g, f->va, state ? stateBlockSize(g.volume()) : interpreterSize(g.volume()),
                                             at + " is " + f->what + ": the store makes it " + knownBytes(d, f->va) +
                                                 ", read through before the frame ends");
            r.done = false;
            r.cls = 'B';
            r.why = why;
            return r;
        }
        r.done = false;
        r.cls = 'B';
        r.why = at + " is " + f->what +
                (f->what == kFacet ? ": the script loader's conversion reads through it only when the locale's own "
                                     "facet table lacks the facet (FUN_10004e70 10004f26), and that table is the C++ "
                                     "library's heap objects (B: not settled by the binaries)"
                                   : ": the static CRT's stream code reads it (fopen's _getstream, and _flsall at the "
                                     "CRT's exit: Hiver 100642ca..), at the process's exit as the OS ends it (B: its "
                                     "other bytes are the heap's, and the exit's order is the OS's)");
        return r;
    }
    case Tail::Typed:
    case Tail::Unreferenced:
    case Tail::Freed: d.setShadow(va, value); return r;
    case Tail::Libm:
        // Lands: only ___libm_error_support reads them (libmErrorSupport).
        d.setShadow(va, value);
        return r;
    case Tail::Sse2: {
        // _CIsin / _CIcos / _CIlog10 test the dword against 0 (se 1005f4d0 / 1005f600 / 1005f750, sp 1005bd00 /
        // 1005be30 / 1005bf80): a store that leaves it non-zero changes nothing they do, and lands.
        uint32_t now = 0;
        for (uint32_t i = 0; i < 4; ++i) {
            const uint32_t at4 = f->va + i;
            now |= uint32_t{at4 == va ? value : d.shadow(at4).value_or(i == 0 ? 1 : 0)} << (8 * i);
        }
        if (now != 0) {
            d.setShadow(va, value);
            return r;
        }
        r.done = false;
        r.cls = 'C';
        r.why = at + " zeroes the static CRT's SSE2 flag: its sine, cosine and log10 then take the x87 path (FSIN, "
                     "FCOS, FYL2X; se 1005f4d7 / 1005f607 / 1005f757) (C: Nyanroid's own stop; its math stands in "
                     "for the SSE2 routines only, and the x87 instructions' results, which differ between CPU "
                     "makers, are not modelled)";
        return r;
    }
    case Tail::Flags:
        switch (k) {
        case 0: return storeBool(d, va, g.running_, value);
        case 1: return storeBool(d, va, g.exitRequested_, value);
        case 2: g.boot.quit.sub = value; return r;
        default: d.setShadow(va, value); return r;
        }
    case Tail::QuitAlpha: storeByte(g.boot.quit.alpha, k, value); return r;
    case Tail::QuitStart: storeByte(g.boot.quit.start, k, value); return r;
    case Tail::CursorStamp: storeByte(g.text.cursorStamp, k, value); return r;
    case Tail::RawButtons: storeByte(g.rawButtons_, k, value); return r;
    case Tail::RawX: storeByte(g.rawX_, k, value); return r;
    case Tail::RawY: storeByte(g.rawY_, k, value); return r;
    case Tail::RawWheel: storeByte(g.rawWheel_, k, value); return r;
    case Tail::Buttons: {
        bool* fields[4] = {&g.input_.left, &g.input_.right, &g.input_.middle, &g.input_.shift};
        return storeBool(d, va, *fields[k], value);
    }
    case Tail::Ctrl:
        if (k == 0) return storeBool(d, va, g.input_.ctrl, value);
        d.setShadow(va, value);
        return r;
    case Tail::X: storeByte(g.input_.x, k, value); return r;
    case Tail::Y: storeByte(g.input_.y, k, value); return r;
    case Tail::Wheel: storeByte(g.input_.wheel, k, value); return r;
    }
    return r;
}

GlobalDword readGlobalDword(const Game& game, uint32_t va) {
    GlobalDword r;
    for (uint32_t k = 0; k < 4; ++k) {
        std::string what;
        const std::optional<uint8_t> b = GlobalsAccess::byte(game, va + k, what);
        if (!b) {
            r.what = what;
            return r;
        }
        r.value |= static_cast<uint32_t>(*b) << (8 * k);
    }
    r.known = true;
    return r;
}

std::optional<uint8_t> readGlobalByte(const Game& game, uint32_t va) {
    std::string what;
    return GlobalsAccess::byte(game, va, what);
}

bool writeGlobalByte(Game& game, uint32_t va, uint8_t value) {
    const DllGlobals& d = game.globals;
    if (va < d.begin() || va >= dataLayout(game.volume()).tailEnd) return false;
    return GlobalsAccess::store(game, va, value).done;
}

namespace {

// .data before the config block and after op 60's last entry: the static runtime's data (the CRT's and the C++
// library's), the module's constant tables, the delay-load import slots. Each byte's kind, from every reference the
// DLL makes into those spans: each instruction's absolute operand in the disassembly (build/ig-dumps
// script_{sh,sa,se,sp}.asm) and each relocated dword of the file whose value lies there (.text relocations at no
// decoded instruction count as the runtime's stores; relocations from the other sections as its pointers). A
// referenced address owns the bytes up to the next referenced address when any use of it is indexed or takes its
// address, else the widest access's bytes. Code from the delay-load thunks on (sh 0x1003e297, sa 0x100385a7, se
// 0x10037327, sp 0x10033b47) is the runtime's; the game's before it. Bytes in no range: no reference.
//   W  the runtime's state: some use stores to it (the stack cookie: sh 0x10077c68; the delay-load IAT: sh
//      0x1007a148..; the C++ library's facet counters, inlined in the game's code: sh 0x1007a1dc / 0x1007a1ec), or the
//      runtime holds a pointer to it.
//   L  read only, by the runtime's code: the file's bytes.
//   G  read only, by the game's code: its constant tables (sh 0x10078ca4.., 0x10078cf4..0x10079ce8), which
//      Nyanroid reads from the file (screen_boot, screen_config, screen_extras, screen_views, ops_text, ops_misc).
enum class Outer : uint8_t { None, Runtime, RuntimeConst, GameTable };
constexpr Outer W = Outer::Runtime, L = Outer::RuntimeConst, G = Outer::GameTable;
struct OuterRange {
    uint32_t begin, end;
    Outer kind;
};
constexpr OuterRange kHiverOuter[] = {
    {0x10077004, 0x100771a8, W}, {0x10077208, 0x10077aa8, W}, {0x10077aa8, 0x10077c10, L},
    {0x10077c10, 0x10077c20, W}, {0x10077c20, 0x10077c21, L}, {0x10077c24, 0x10077c28, L},
    {0x10077c28, 0x10077c30, W}, {0x10077c30, 0x10077c54, L}, {0x10077c5c, 0x10077c60, W},
    {0x10077c68, 0x10077c74, W}, {0x10077c80, 0x10077d3c, W}, {0x10077d40, 0x1007816c, W},
    {0x1007816c, 0x10078174, L}, {0x10078174, 0x10078260, W}, {0x10078260, 0x10078264, L},
    {0x10078268, 0x10078338, W}, {0x10078338, 0x1007833c, L}, {0x10078348, 0x10078360, W},
    {0x10078370, 0x10078374, W}, {0x10078378, 0x100783bc, W}, {0x100783bc, 0x100783c4, L},
    {0x100783c8, 0x100783cc, L}, {0x100783d0, 0x100783d4, L}, {0x100783d4, 0x1007848c, W},
    {0x1007848c, 0x100785a8, L}, {0x100785a8, 0x100785d4, W}, {0x100785e0, 0x10078608, W},
    {0x10078608, 0x10078610, L}, {0x10078610, 0x100786ac, W}, {0x100786b4, 0x100786b8, W},
    {0x100786c0, 0x100786c8, L}, {0x100786c8, 0x100789c8, W}, {0x100789c8, 0x100789f8, L},
    {0x100789f8, 0x100789fc, W}, {0x10078a00, 0x10078ca4, W}, {0x10078ca4, 0x10078cbc, G},
    {0x10078cbc, 0x10078cc4, W}, {0x10078cc4, 0x10078ccc, L}, {0x10078cd0, 0x10078cd8, L},
    {0x10078cdc, 0x10078cf4, W}, {0x10078cf4, 0x10079ce8, G}, {0x10079ce8, 0x1007a118, W},
    {0x1007a118, 0x1007a11c, L}, {0x1007a120, 0x1007a138, L}, {0x1007a140, 0x1007a148, L},
    {0x1007a148, 0x1007a1c8, W}, {0x1007a1c8, 0x1007a1d0, L}, {0x1007a1d0, 0x1007a1f9, W},
    {0x1007a1fc, 0x1007a3bc, W}, {0x1007a3bc, 0x1007a3c0, L}, {0x1007a3c0, 0x1007a500, W},
    {0x1007a504, 0x1007a508, W}, {0x1007a508, 0x1007a50c, L}, {0x1007a50c, 0x1007a518, W},
    {0x1007a518, 0x1007a520, L}, {0x1007a520, 0x1007a52c, W}, {0x1007a530, 0x1007a538, W},
    {0x1007a53c, 0x1007a540, W}, {0x1007a580, 0x1007a584, W}, {0x1007a588, 0x1007a616, W},
    {0x1007a618, 0x1007a61a, W}, {0x1007a61c, 0x1007a61e, W}, {0x1007a620, 0x1007a622, W},
    {0x1007a624, 0x1007a646, W}, {0x1007a648, 0x1007a64c, L}, {0x1007a64c, 0x1007a652, W},
    {0x1007a854, 0x1007a8b8, W}, {0x1007a8b8, 0x1007a8bc, L}, {0x1007a8c0, 0x1007a8c8, W},
    {0x1007a8cc, 0x1007a8d0, W}, {0x1007a8d0, 0x1007a8d4, L}, {0x1007a8d4, 0x1007a8d8, W},
    {0x1007a8dc, 0x1007a8e0, W}, {0x1007a8e4, 0x1007a9f5, W}, {0x1007a9f8, 0x1007ab36, W},
    {0x1007ad2c, 0x1007aece, W}, {0x1007aece, 0x1007aed0, L}, {0x1007aedc, 0x1007aee0, L},
    {0x1007aee0, 0x1007af22, W}, {0x1007af22, 0x1007af24, L}, {0x1007af30, 0x1007af34, L},
    {0x1007af34, 0x1007af40, W}, {0x1007af40, 0x1007af44, L}, {0x1007af44, 0x1007af48, W},
    {0x1007af84, 0x1007af90, W}, {0x1007af90, 0x1007af94, L}, {0x1007af94, 0x1007afa8, W},
    {0x1007afa8, 0x1007afa9, L}, {0x10b2b554, 0x10b2b55c, L}, {0x10b2b55c, 0x10b2c594, W},
    {0x10b2c594, 0x10b2c598, L}, {0x10b2c598, 0x10b2c5ac, W}, {0x10b2c5c0, 0x10b2c6d8, W},
};
constexpr OuterRange kAutomneOuter[] = {
    {0x10071004, 0x100711a8, W}, {0x10071208, 0x10071aa8, W}, {0x10071aa8, 0x10071c10, L},
    {0x10071c10, 0x10071c20, W}, {0x10071c20, 0x10071c21, L}, {0x10071c24, 0x10071c28, L},
    {0x10071c28, 0x10071c30, W}, {0x10071c30, 0x10071c54, L}, {0x10071c5c, 0x10071c60, W},
    {0x10071c68, 0x10071c74, W}, {0x10071c80, 0x10071d3c, W}, {0x10071d40, 0x1007216c, W},
    {0x1007216c, 0x10072174, L}, {0x10072174, 0x10072260, W}, {0x10072260, 0x10072264, L},
    {0x10072268, 0x10072338, W}, {0x10072338, 0x1007233c, L}, {0x10072348, 0x10072360, W},
    {0x10072370, 0x10072374, W}, {0x10072378, 0x100723bc, W}, {0x100723bc, 0x100723c4, L},
    {0x100723c8, 0x100723cc, L}, {0x100723d0, 0x100723d4, L}, {0x100723d4, 0x1007248c, W},
    {0x1007248c, 0x100725a8, L}, {0x100725a8, 0x100725d4, W}, {0x100725e0, 0x10072608, W},
    {0x10072608, 0x10072610, L}, {0x10072610, 0x100726ac, W}, {0x100726b4, 0x100726b8, W},
    {0x100726c0, 0x100726c8, L}, {0x100726c8, 0x100729c8, W}, {0x100729c8, 0x100729f8, L},
    {0x100729f8, 0x100729fc, W}, {0x10072a00, 0x10072cc4, W}, {0x10072cc4, 0x10072ccc, L},
    {0x10072cd0, 0x10072cd8, L}, {0x10072cdc, 0x10072cf4, W}, {0x10072cf4, 0x10073b58, G},
    {0x10073b58, 0x10073f88, W}, {0x10073f88, 0x10073f8c, L}, {0x10073f90, 0x10073fa8, L},
    {0x10073fb0, 0x10073fb8, L}, {0x10073fb8, 0x10074048, W}, {0x10074048, 0x10074050, L},
    {0x10074050, 0x10074079, W}, {0x1007407c, 0x1007423c, W}, {0x1007423c, 0x10074240, L},
    {0x10074240, 0x10074380, W}, {0x10074384, 0x10074388, W}, {0x10074388, 0x1007438c, L},
    {0x1007438c, 0x10074398, W}, {0x10074398, 0x100743a0, L}, {0x100743a0, 0x100743ac, W},
    {0x100743b0, 0x100743b8, W}, {0x100743bc, 0x100743c0, W}, {0x10074400, 0x10074404, W},
    {0x10074408, 0x10074496, W}, {0x10074498, 0x1007449a, W}, {0x1007449c, 0x1007449e, W},
    {0x100744a0, 0x100744a2, W}, {0x100744a4, 0x100744c6, W}, {0x100744c8, 0x100744cc, L},
    {0x100744cc, 0x100744d2, W}, {0x100746d4, 0x10074738, W}, {0x10074738, 0x1007473c, L},
    {0x10074740, 0x10074748, W}, {0x1007474c, 0x10074750, W}, {0x10074750, 0x10074754, L},
    {0x10074754, 0x10074758, W}, {0x1007475c, 0x10074760, W}, {0x10074764, 0x10074875, W},
    {0x10074878, 0x100749b6, W}, {0x10074bac, 0x10074d4e, W}, {0x10074d4e, 0x10074d50, L},
    {0x10074d5c, 0x10074d60, L}, {0x10074d60, 0x10074da2, W}, {0x10074da2, 0x10074da4, L},
    {0x10074db0, 0x10074db4, L}, {0x10074db4, 0x10074dc0, W}, {0x10074dc0, 0x10074dc4, L},
    {0x10074dc4, 0x10074dc8, W}, {0x10074e04, 0x10074e10, W}, {0x10074e10, 0x10074e14, L},
    {0x10074e14, 0x10074e28, W}, {0x10074e28, 0x10074e29, L}, {0x10a4375c, 0x10a44794, W},
    {0x10a44794, 0x10a44798, L}, {0x10a44798, 0x10a447ac, W}, {0x10a447c0, 0x10a448d8, W},
};
constexpr OuterRange kEteOuter[] = {
    {0x10070004, 0x100701a8, W}, {0x10070208, 0x10070aa8, W}, {0x10070aa8, 0x10070c10, L},
    {0x10070c10, 0x10070c20, W}, {0x10070c20, 0x10070c21, L}, {0x10070c24, 0x10070c28, L},
    {0x10070c28, 0x10070c30, W}, {0x10070c30, 0x10070c54, L}, {0x10070c5c, 0x10070c60, W},
    {0x10070c68, 0x10070c74, W}, {0x10070c80, 0x10070d3c, W}, {0x10070d40, 0x1007116c, W},
    {0x1007116c, 0x10071174, L}, {0x10071174, 0x10071260, W}, {0x10071260, 0x10071264, L},
    {0x10071268, 0x10071338, W}, {0x10071338, 0x1007133c, L}, {0x10071348, 0x10071360, W},
    {0x10071370, 0x10071374, W}, {0x10071378, 0x100713bc, W}, {0x100713bc, 0x100713c4, L},
    {0x100713c8, 0x100713cc, L}, {0x100713d0, 0x100713d4, L}, {0x100713d4, 0x1007148c, W},
    {0x1007148c, 0x100715a8, L}, {0x100715a8, 0x100715d4, W}, {0x100715e0, 0x10071608, W},
    {0x10071608, 0x10071610, L}, {0x10071610, 0x100716ac, W}, {0x100716b4, 0x100716b8, W},
    {0x100716c0, 0x100716c8, L}, {0x100716c8, 0x100719c8, W}, {0x100719c8, 0x100719f8, L},
    {0x100719f8, 0x100719fc, W}, {0x10071a00, 0x10071cc4, W}, {0x10071cc4, 0x10071ccc, L},
    {0x10071cd0, 0x10071cd8, L}, {0x10071cdc, 0x10071cf4, W}, {0x10071cf4, 0x10072ad4, G},
    {0x10072ad4, 0x10072f08, W}, {0x10072f08, 0x10072f0c, L}, {0x10072f10, 0x10072f28, L},
    {0x10072f30, 0x10072f38, L}, {0x10072f38, 0x10072fc8, W}, {0x10072fc8, 0x10072fd0, L},
    {0x10072fd0, 0x10072ff9, W}, {0x10072ffc, 0x100731bc, W}, {0x100731bc, 0x100731c0, L},
    {0x100731c0, 0x10073300, W}, {0x10073304, 0x10073308, W}, {0x10073308, 0x1007330c, L},
    {0x1007330c, 0x10073318, W}, {0x10073318, 0x10073320, L}, {0x10073320, 0x1007332c, W},
    {0x10073330, 0x10073338, W}, {0x1007333c, 0x10073340, W}, {0x10073380, 0x10073384, W},
    {0x10073388, 0x10073416, W}, {0x10073418, 0x1007341a, W}, {0x1007341c, 0x1007341e, W},
    {0x10073420, 0x10073422, W}, {0x10073424, 0x10073446, W}, {0x10073448, 0x1007344c, L},
    {0x1007344c, 0x10073452, W}, {0x10073654, 0x100736b8, W}, {0x100736b8, 0x100736bc, L},
    {0x100736c0, 0x100736c8, W}, {0x100736cc, 0x100736d0, W}, {0x100736d0, 0x100736d4, L},
    {0x100736d4, 0x100736d8, W}, {0x100736dc, 0x100736e0, W}, {0x100736e4, 0x100737f5, W},
    {0x100737f8, 0x10073936, W}, {0x10073b2c, 0x10073cce, W}, {0x10073cce, 0x10073cd0, L},
    {0x10073cdc, 0x10073ce0, L}, {0x10073ce0, 0x10073d22, W}, {0x10073d22, 0x10073d24, L},
    {0x10073d30, 0x10073d34, L}, {0x10073d34, 0x10073d40, W}, {0x10073d40, 0x10073d44, L},
    {0x10073d44, 0x10073d48, W}, {0x10073d84, 0x10073d90, W}, {0x10073d90, 0x10073d94, L},
    {0x10073d94, 0x10073da8, W}, {0x10073da8, 0x10073da9, L}, {0x10a436c0, 0x10a436d4, W},
    {0x10a436d4, 0x10a436d8, L}, {0x10a436d8, 0x10a436ec, W}, {0x10a43700, 0x10a43818, W},
};
constexpr OuterRange kPrintempsOuter[] = {
    {0x1006c004, 0x1006c1a8, W}, {0x1006c208, 0x1006caa8, W}, {0x1006caa8, 0x1006cc10, L},
    {0x1006cc10, 0x1006cc20, W}, {0x1006cc20, 0x1006cc21, L}, {0x1006cc24, 0x1006cc28, L},
    {0x1006cc28, 0x1006cc30, W}, {0x1006cc30, 0x1006cc54, L}, {0x1006cc5c, 0x1006cc60, W},
    {0x1006cc68, 0x1006cc74, W}, {0x1006cc80, 0x1006cd3c, W}, {0x1006cd40, 0x1006d16c, W},
    {0x1006d16c, 0x1006d174, L}, {0x1006d174, 0x1006d260, W}, {0x1006d260, 0x1006d264, L},
    {0x1006d268, 0x1006d338, W}, {0x1006d338, 0x1006d33c, L}, {0x1006d348, 0x1006d360, W},
    {0x1006d370, 0x1006d374, W}, {0x1006d378, 0x1006d3bc, W}, {0x1006d3bc, 0x1006d3c4, L},
    {0x1006d3c8, 0x1006d3cc, L}, {0x1006d3d0, 0x1006d3d4, L}, {0x1006d3d4, 0x1006d48c, W},
    {0x1006d48c, 0x1006d5a8, L}, {0x1006d5a8, 0x1006d5d4, W}, {0x1006d5e0, 0x1006d608, W},
    {0x1006d608, 0x1006d610, L}, {0x1006d610, 0x1006d6ac, W}, {0x1006d6b4, 0x1006d6b8, W},
    {0x1006d6c0, 0x1006d6c8, L}, {0x1006d6c8, 0x1006d9c8, W}, {0x1006d9c8, 0x1006d9f8, L},
    {0x1006d9f8, 0x1006d9fc, W}, {0x1006da00, 0x1006dcc4, W}, {0x1006dcc4, 0x1006dccc, L},
    {0x1006dcd0, 0x1006dcd8, L}, {0x1006dcdc, 0x1006dcf4, W}, {0x1006dcf4, 0x1006e14c, G},
    {0x1006e150, 0x1006e154, G}, {0x1006e160, 0x1006ea78, G}, {0x1006ea78, 0x1006eea8, W},
    {0x1006eea8, 0x1006eeac, L}, {0x1006eeb0, 0x1006eec8, L}, {0x1006eed0, 0x1006eed8, L},
    {0x1006eed8, 0x1006ef68, W}, {0x1006ef68, 0x1006ef70, L}, {0x1006ef70, 0x1006ef99, W},
    {0x1006ef9c, 0x1006f15c, W}, {0x1006f15c, 0x1006f160, L}, {0x1006f160, 0x1006f2a0, W},
    {0x1006f2a4, 0x1006f2a8, W}, {0x1006f2a8, 0x1006f2ac, L}, {0x1006f2ac, 0x1006f2b8, W},
    {0x1006f2b8, 0x1006f2c0, L}, {0x1006f2c0, 0x1006f2cc, W}, {0x1006f2d0, 0x1006f2d8, W},
    {0x1006f2dc, 0x1006f2e0, W}, {0x1006f320, 0x1006f324, W}, {0x1006f328, 0x1006f3b6, W},
    {0x1006f3b8, 0x1006f3ba, W}, {0x1006f3bc, 0x1006f3be, W}, {0x1006f3c0, 0x1006f3c2, W},
    {0x1006f3c4, 0x1006f3e6, W}, {0x1006f3e8, 0x1006f3ec, L}, {0x1006f3ec, 0x1006f3f2, W},
    {0x1006f5f4, 0x1006f658, W}, {0x1006f658, 0x1006f65c, L}, {0x1006f660, 0x1006f668, W},
    {0x1006f66c, 0x1006f670, W}, {0x1006f670, 0x1006f674, L}, {0x1006f674, 0x1006f678, W},
    {0x1006f67c, 0x1006f680, W}, {0x1006f684, 0x1006f795, W}, {0x1006f798, 0x1006f8d6, W},
    {0x1006facc, 0x1006fc6e, W}, {0x1006fc6e, 0x1006fc70, L}, {0x1006fc7c, 0x1006fc80, L},
    {0x1006fc80, 0x1006fcc2, W}, {0x1006fcc2, 0x1006fcc4, L}, {0x1006fcd0, 0x1006fcd4, L},
    {0x1006fcd4, 0x1006fce0, W}, {0x1006fce0, 0x1006fce4, L}, {0x1006fce4, 0x1006fce8, W},
    {0x1006fd24, 0x1006fd30, W}, {0x1006fd30, 0x1006fd34, L}, {0x1006fd34, 0x1006fd48, W},
    {0x1006fd48, 0x1006fd49, L}, {0x104a8220, 0x104a8234, W}, {0x104a8234, 0x104a8238, L},
    {0x104a8238, 0x104a824c, W}, {0x104a8260, 0x104a8378, W},
};

struct DelayImports {
    uint32_t iat, count, module;
};
DelayImports delayImports(Volume v) {
    switch (v) {
    case Volume::Hiver: return {0x1007a148, 27, 0x1007a1c0};
    case Volume::Automne: return {0x10073fb8, 26, 0x10074040};
    case Volume::Ete: return {0x10072f38, 26, 0x10072fc0};
    case Volume::Printemps: break;
    }
    return {0x1006eed8, 26, 0x1006ef60};
}

uint32_t cookieVa(Volume v) {
    return v == Volume::Hiver ? 0x10077c68 : v == Volume::Printemps ? 0x1006cc68 : v == Volume::Ete ? 0x10070c68 : 0x10071c68;
}

Outer outerKind(Volume v, uint32_t va) {
    const std::span<const OuterRange> t = v == Volume::Hiver     ? std::span<const OuterRange>(kHiverOuter)
                                          : v == Volume::Automne ? std::span<const OuterRange>(kAutomneOuter)
                                          : v == Volume::Ete     ? std::span<const OuterRange>(kEteOuter)
                                                                 : std::span<const OuterRange>(kPrintempsOuter);
    const auto it = std::upper_bound(t.begin(), t.end(), va, [](uint32_t a, const OuterRange& r) { return a < r.end; });
    return it != t.end() && va >= it->begin ? it->kind : Outer::None;
}

}  // namespace

DataRead readDataByte(const Game& game, uint32_t va) {
    const Game& g = game;
    const DataLayout& L = dataLayout(g.volume());
    const DllGlobals& d = g.globals;
    DataRead r;
    const std::string at = hexva(va);
    auto unsettled = [&](const std::string& why) {
        r.cls = 'B';
        r.why = at + " is " + why + " (B: a value the binaries do not settle)";
        return r;
    };
    if (va >= L.config && va < L.configEnd) {
        r.value = GlobalsAccess::config(g)[va - L.config];
        return r;
    }
    if (va >= L.configEnd && va < L.loadCache) {
        const uint32_t o = va - L.configEnd;
        const QuitDialog& q = g.boot.quit;
        if (o == 0) r.value = q.previous;
        else if (o == 1) r.value = q.chosen;
        else if (o < kOverlays) r.value = d.shadow(va).value_or(0);
        else if (o < kPathBuffer) {
            const size_t slot = (o - kOverlays) / 4;
            const Overlay& ov = g.overlays[slot];
            if (ov.present) return unsettled("overlay slot " + std::to_string(slot) + "'s layer pointer (a heap address)");
            r.value = byteOf(ov.wild, (o - kOverlays) % 4);
        } else if (o < kQuitRects) {
            // The shell's answer (the player's Documents folder: the OS's) until a store of the script's.
            if (const std::optional<uint8_t> b = d.shadow(va)) r.value = b;
            else return unsettled("in the folder path Initialize asks of the shell (SHGetSpecialFolderPathW(0, " +
                                  hexva(L.configEnd + kPathBuffer) + ", CSIDL_PERSONAL, 0)): the player's Documents folder");
        } else {
            const BootRect& rect = q.rects[(o - kQuitRects) / 16];
            const int32_t fields[4] = {rect.left, rect.top, rect.right, rect.bottom};
            r.value = byteOf(static_cast<uint32_t>(fields[(o - kQuitRects) % 16 / 4]), (o - kQuitRects) % 4);
        }
        return r;
    }
    if (va >= L.loadCache && va < L.liveBlob) {
        const bool load = va < L.saveCache;
        const uint32_t o = va - (load ? L.loadCache : L.saveCache);
        const Bytes& c = d.slotCache(load)[o / L.blobSize];
        const uint32_t j = o % L.blobSize;
        r.value = j < c.size() ? c[j] : 0;
        return r;
    }
    if (va >= L.liveBlob && va < L.liveBlob + L.blobSize) {
        const Bytes& b = g.saveData.liveBlob;
        const uint32_t j = va - L.liveBlob;
        r.value = j < b.size() ? b[j] : 0;
        return r;
    }
    if (d.inLowCopies(va)) {
        if (const std::optional<uint8_t> b = d.byte(va)) r.value = b;
        else return unsettled("a header copy's byte from past the script buffer's end (the heap after it)");
        return r;
    }
    if (L.mask && va >= L.mask && va < L.maskEnd) {
        const std::vector<uint8_t>& m = g.misc.search.mask;
        const uint32_t j = va - L.mask;
        r.value = j < m.size() ? m[j] : 0;
        return r;
    }
    if (va >= d.begin() && va < L.crtEnd) {
        std::string what;
        if (const std::optional<uint8_t> b = GlobalsAccess::byte(g, va, what)) r.value = b;
        else return unsettled(what);
        return r;
    }
    // Before the config block or past op 60's last entry (globals.cpp's outer ranges).
    const std::string region = va < L.config ? "before the config block" : "past op 60's last entry";
    const Outer kind = outerKind(g.volume(), va);
    if (kind == Outer::Runtime)
        return unsettled(region + ", in the static runtime's state (the CRT's or the C++ library's: its code stores "
                                  "there, or holds a pointer to it)");
    if (const std::optional<uint8_t> b = d.shadow(va)) {  // a store of the script's (no reference: it landed)
        r.value = b;
        return r;
    }
    // No code of the DLL stores there: the byte the loader left.
    const ImagePlace place = placeInData(g.files(), g.volume(), va - 0x10000000u, g.fanPatch().image);
    if (!place.value)
        return unsettled(region + ", on " +
                         (place.unsettled.empty() ? std::string("no section of Script.dll's file") : place.unsettled));
    r.value = place.value;
    return r;
}

DataStore writeDataByte(Game& game, uint32_t va, uint8_t value) {
    Game& g = game;
    const DataLayout& L = dataLayout(g.volume());
    DllGlobals& d = g.globals;
    DataStore r;
    r.done = true;
    const std::string at = hexva(va);
    if (va >= L.config && va < L.configEnd) {
        g.setConfigByte(va - L.config, value);
        return r;
    }
    if (va >= L.configEnd && va < L.loadCache) {
        const uint32_t o = va - L.configEnd;
        QuitDialog& q = g.boot.quit;
        if (o == 0) {
            q.previous = value;  // read at sub-state 1's start (1000c29b) into the chosen byte
        } else if (o == 1) {
            q.chosen = value;  // the draw's MOVSX (1000c7d2 / 1000c820), sub-state 2's quit test (1000c635)
        } else if (o < kOverlays || (o >= kPathBuffer && o < kQuitRects)) {
            d.setShadow(va, value);  // no reader in the DLL
        } else if (o < kPathBuffer) {
            const size_t slot = (o - kOverlays) / 4;
            Overlay& ov = g.overlays[slot];
            if (ov.present) {
                r.done = false;
                r.cls = 'B';
                r.why = at + " is overlay slot " + std::to_string(slot) +
                        "'s layer pointer: the next draw or clear goes through the changed heap address (B: what lies "
                        "there is not settled)";
                return r;
            }
            // A null pointer made non-null: its first use (the draw, a clear) reads through it (Game::drawFrame,
            // Game::clearOverlay).
            storeByte(ov.wild, (o - kOverlays) % 4, value);
        } else {
            BootRect& rect = q.rects[(o - kQuitRects) / 16];
            int32_t* fields[4] = {&rect.left, &rect.top, &rect.right, &rect.bottom};
            storeByte(*fields[(o - kQuitRects) % 16 / 4], (o - kQuitRects) % 4, value);
        }
        return r;
    }
    if (va >= L.loadCache && va < L.liveBlob) {
        const bool load = va < L.saveCache;
        const uint32_t o = va - (load ? L.loadCache : L.saveCache);
        Bytes& c = d.slotCache(load)[o / L.blobSize];
        if (c.empty()) c.assign(L.blobSize, 0);
        c[o % L.blobSize] = value;
        slotCacheChanged(g, load, o / L.blobSize);
        return r;
    }
    if (va >= L.liveBlob && va < L.liveBlob + L.blobSize) {
        Bytes& b = g.saveData.liveBlob;
        if (b.size() < L.blobSize) b.resize(L.blobSize, 0);
        b[va - L.liveBlob] = value;
        return r;
    }
    if (d.inLowCopies(va)) {
        d.setByte(va, value);
        return r;
    }
    if (L.mask && va >= L.mask && va < L.maskEnd) {
        std::vector<uint8_t>& m = g.misc.search.mask;
        if (m.size() < kMaskSize) m.resize(kMaskSize, 0);
        m[va - L.mask] = value;
        return r;
    }
    if (va >= d.begin() && va < L.crtEnd) return GlobalsAccess::store(g, va, value);
    // Before the config block or past op 60's last entry (the outer ranges): a byte no code of the DLL references
    // takes the store, and the game runs on (exact). Elsewhere the store changes what the DLL's code then reads.
    const Outer kind = outerKind(g.volume(), va);
    if (kind == Outer::None) {
        d.setShadow(va, value);
        return r;
    }
    // The game's constant tables: only its own code reads them, through Nyanroid's readers of them (liveImageByte,
    // liveImageDword, liveTablePointer), which take the stored byte from here on.
    if (kind == Outer::GameTable) {
        d.setShadow(va, value);
        return r;
    }
    // The stack cookie (__security_cookie: sh 0x10077c68, sp 0x1006cc68, se 0x10070c68, sa 0x10071c68), which every
    // /GS function XORs with ESP at its entry and checks at its return (__security_check_cookie). The store comes from
    // an op's handler, below the dispatcher (sh 1001d8f0: its cookie taken at 1001d8f6, checked at 1001e21b..
    // 1001e22a): a byte that differs from the cookie's ends the process at that return (__report_gsfailure), one
    // equal to it changes nothing.
    if (va - cookieVa(g.volume()) < 4) {
        r.done = false;
        r.cls = 'B';
        r.why = at + " is a byte of the stack cookie, which __security_init_cookie draws from the system time, the "
                     "process's and thread's ids, the tick count and the performance counter: whether the store "
                     "changes it, and so whether the dispatcher's return ends the process (__report_gsfailure), is "
                     "not settled (B: the OS's values)";
        return r;
    }
    // The delay-load import slots of Himorogi.dll (the delay import descriptor's IAT: sh 0x1007a148, 27 slots; sa
    // 0x10073fb8, se 0x10072f38, sp 0x1006eed8, 26) and its module handle (sh 0x1007a1c0, sa 0x10074040, se
    // 0x10072fc0, sp 0x1006ef60). A slot holds the delay-load thunk's address until its first call (relocated: the
    // load address) and Himorogi's function after it (where the OS loaded Himorogi.dll); the handle is the OS's.
    if (const DelayImports di = delayImports(g.volume()); (va >= di.iat && va < di.iat + 4 * di.count) ||
                                                          va - di.module < 4) {
        r.done = false;
        if (va - di.module >= 4 && (va - di.iat) % 4 == 3 && value >= 0x80) {
            r.cls = 'C';
            r.why = at + " is byte 3 of a delay-load import slot (Himorogi.dll's): the next call through it jumps from "
                         "0x80000000 up, no-access wherever it lies, which ends the process at that call (A), a call "
                         "Nyanroid does not place (C: Nyanroid's own stop; its calls into Himorogi are its own "
                         "functions)";
            return r;
        }
        r.cls = 'B';
        r.why = at + (va - di.module < 4 ? " is Himorogi.dll's module handle, which the delay-load helper passes to "
                                           "GetProcAddress (B: the OS's)"
                                         : " is a delay-load import slot: the next call through it goes to an address "
                                           "that follows where Script.dll or Himorogi.dll was loaded (B: not settled "
                                           "by the binaries)");
        return r;
    }
    r.done = false;
    r.cls = 'C';
    r.why = at + (va < L.config ? " is before the config block, " : " is past op 60's last entry, ") +
            (kind == Outer::Runtime ? "in the static runtime's state (the CRT's or the C++ library's: the heap's, "
                                      "the locale's, stdio's, the exit tables, the facet counters)"
                                    : "in a constant the static runtime reads") +
            " (C: Nyanroid's own stop: the store lands on the PC and that code reads the changed byte at its next "
            "use; Nyanroid runs none of Script.dll's static runtime, so what that code then does is not modelled)";
    return r;
}

namespace {

bool inData(Volume v, uint32_t va) {
    const DllLayout& dl = dllLayout(v);
    const uint32_t rva = va - 0x10000000u;
    return rva >= dl.dataBegin && rva < dl.dataEnd;
}
// Before the config block or past the tail's CRT globals: the outer ranges.
bool inOuter(Volume v, uint32_t va) {
    const DataLayout& L = dataLayout(v);
    return inData(v, va) && (va < L.config || va >= L.crtEnd);
}
// A byte of .data the loader relocates (its dword a pointer into the image; placeInData's `unsettled`).
bool relocated(const Game& g, uint32_t va) {
    return !placeInData(g.files(), g.volume(), va - 0x10000000u, g.fanPatch().image).unsettled.empty();
}

}  // namespace

std::optional<uint8_t> liveImageByte(const Game& game, uint32_t va) {
    const Game& g = game;
    const uint32_t rva = va - 0x10000000u;
    if (inOuter(g.volume(), va) && outerKind(g.volume(), va) != Outer::Runtime) {
        // The game's tables, the runtime's constants, the unreferenced bytes: a stored byte, else the loader's (a
        // relocated byte the file's: image-relative).
        if (const std::optional<uint8_t> b = g.globals.shadow(va)) return b;
        const std::optional<PeImage>& dll = g.files().scriptDll();
        return dll ? dll->read8(va) : std::nullopt;
    }
    if (inData(g.volume(), va)) {
        const DataRead r = readDataByte(g, va);
        if (!r.value) fail(g.where() + ": Script.dll's .data at " + r.why);
        return r.value;
    }
    if (g.globals.inAdd(rva)) return g.globals.addByte(rva);
    const std::optional<PeImage>& dll = g.files().scriptDll();
    return dll ? dll->read8(va) : std::nullopt;
}

std::optional<uint32_t> liveImageDword(const Game& game, uint32_t va) {
    bool stored = false, moved = false;
    for (uint32_t k = 0; k < 4; ++k) stored = stored || (inOuter(game.volume(), va + k) && game.globals.shadow(va + k));
    for (uint32_t k = 0; stored && k < 4; ++k) moved = moved || (inOuter(game.volume(), va + k) && relocated(game, va + k));
    if (stored && moved)
        fail(game.where() + ": " + hexva(va) + " is a pointer the loader relocated, which a store of the script's "
                                               "changed: its value follows where Script.dll was loaded (B: not "
                                               "settled by the binaries)");
    uint32_t v = 0;
    for (uint32_t k = 0; k < 4; ++k) {
        const std::optional<uint8_t> b = liveImageByte(game, va + k);
        if (!b) return std::nullopt;
        v |= uint32_t{*b} << (8 * k);
    }
    return v;
}

std::optional<uint32_t> liveTablePointer(const Game& game, uint32_t va) {
    const std::optional<uint32_t> p = liveImageDword(game, va);
    if (!p) return p;
    bool stored = false;
    for (uint32_t k = 0; k < 4; ++k) stored = stored || (inOuter(game.volume(), va + k) && game.globals.shadow(va + k));
    if (stored && *p >= 0x10000)
        fail(game.where() + ": the table entry at " + hexva(va) + " is " + hexva(*p) +
             " since a store of the script's: what lies there follows where Script.dll and the other modules are "
             "loaded (B: not settled by the binaries)");
    return p;
}

std::string liveTableString(const Game& game, uint32_t va, const std::string& use) {
    const uint32_t p = liveTablePointer(game, va).value_or(0);
    if (p == 0) return {};
    if (p < 0x10000)
        game.crash("the table entry at " + hexva(va) + " is " + hexva(p) + " since a store of the script's: " + use +
                   " reads the string there, an access violation: the game ends");
    return game.dllString(p);
}

void clearTypedGlobals(Game& game) {
    for (const TailField& f : tailOf(game.volume())) {
        if (f.kind == Tail::Typed) game.globals.clearShadow(f.va, 4);
        if (f.kind == Tail::Flags) game.globals.clearShadow(f.va + 3, 1);
    }
}

uint32_t wildScreen(const Game& game, uint8_t state) {
    const TailField* f = screenField(game.volume(), state);
    return f ? game.globals.wild(f->va) : 0;
}

bool screenDrawCase(Volume v, uint8_t state) {
    const ScreenUse* u = screenUse(v, state);
    return u && u->draw >= 0;
}

void wildScreenUse(Game& game, uint8_t state, ScreenPointerUse use) {
    const uint32_t p = wildScreen(game, state);
    const ScreenUse* u = screenUse(game.volume(), state);
    const TailField* f = screenField(game.volume(), state);
    if (p == 0 || !u || !f) return;
    const char* site = use == ScreenPointerUse::Draw    ? "the frame draw's case for the state"
                       : use == ScreenPointerUse::Frame ? "the state's frame function"
                       : use == ScreenPointerUse::Exit  ? "the exit pass's destructor"
                                                        : "the teardown's destructor (Terminate)";
    const std::string what = screenName(state) + " " + hexva(f->va) + " = " + hexva(p) +
                             " since a store of the script's (globals.cpp wildScreen), read through by " + site;
    int32_t off = 0;
    uint32_t size = 4;
    if (use == ScreenPointerUse::Draw) {
        off = u->draw;
        size = u->drawSize;
    } else if (use == ScreenPointerUse::Frame) {
        off = u->frame;
        size = 1;
    } else {
        if (u->dtor < 0)
            fail(game.where() + ": " + what + ": the pass frees it (operator delete: the static CRT's free, then "
                                              "HeapFree of a block the heap never gave out) (B: the heap's handling "
                                              "of it is the OS's, not settled by the binaries)");
        if (u->preClear >= 0) game.clearOverlay(static_cast<size_t>(u->preClear));  // the destructor's FUN_1000bcc0
        off = u->dtor;
    }
    if (off < 0) return;
    // A: some byte of the access is no-access for every placement (the first 64 KiB, or from 0x7fff0000 up: fault.hpp).
    const uint64_t at = uint64_t{p} + static_cast<uint32_t>(off);
    if (at < kUserLow || at + size > kUserEnd)
        game.crash(what + " at +" + hexoff(static_cast<uint32_t>(off)) + ": an access violation: the game ends");
    fail(game.where() + ": " + what + " at +" + hexoff(static_cast<uint32_t>(off)) + " (B: what lies at " +
         hexva(static_cast<uint32_t>(at)) + " is not settled)");
}

void layerPointerUse(Game& game, LayerPointerUse use) {
    // The frame layer, then the two quit layers (the tail's first three Heap fields after the state block's).
    std::vector<const TailField*> layers;
    for (const TailField& f : tailOf(game.volume()))
        if (f.kind == Tail::Heap && (f.what == kFrameLayer || f.what == kQuitLayer)) layers.push_back(&f);
    if (layers.size() != 3) return;
    const QuitDialog& q = game.boot.quit;
    // Which pointers the use passes, and the first read through each (d3d9layer's DrawLayerXYWHAlpha reads [p + 0x40]
    // first, H:0x10005cf2; DestroyLayer [p + 4], H:0x100085b6).
    struct Read {
        const TailField* f;
        uint32_t span;
        const char* site;
    };
    std::vector<Read> reads;
    switch (use) {
    case LayerPointerUse::Visible:
        // Every frame after the quit dialog's logic, or in its place: `if (layer != 0) layer->[+0x3c](layer, 1 or
        // 0)` on the dialog's layer (Hiver 1000c761..1000c782, after the latch 1000c1bd). A pointer the stores left
        // 0 in all four bytes is skipped.
        {
            bool zero = true;
            for (uint32_t k = 0; k < 4; ++k) zero = zero && game.globals.shadow(layers[1]->va + k) == uint8_t{0};
            if (!zero) reads.push_back({layers[1], 0x40, "UpdateFrame's SetVisible call through it (Hiver 1000c761..)"});
        }
        break;
    case LayerPointerUse::FrameDraw:
        reads.push_back({layers[0], 0x44, "the frame draw's DrawLayer (FUN_1000b170)"});
        break;
    case LayerPointerUse::QuitDraw:
        // The dialog's layer over the frame (Hiver 1000c7b3..1000c7c0), then, in sub-states 1 and 2 with a button
        // chosen (1 or 2), the button layer (1000c86a).
        reads.push_back({layers[0], 0x44, "the quit dialog's draw (Hiver 1000c7b3..1000c7c0)"});
        reads.push_back({layers[1], 0x44, "the quit dialog's draw (Hiver 1000c7b3..1000c7c0)"});
        if ((q.sub == 1 || q.sub == 2) && (q.chosen == 1 || q.chosen == 2))
            reads.push_back({layers[2], 0x44, "the quit dialog's button draw (Hiver 1000c86a)"});
        break;
    case LayerPointerUse::Teardown:
        reads.push_back({layers[1], 8, "Terminate's DestroyLayer (Hiver 1000c160..)"});
        reads.push_back({layers[2], 8, "Terminate's DestroyLayer (Hiver 1000c160..)"});
        break;
    }
    for (const Read& rd : reads) {
        bool stored = false;
        for (uint32_t k = 0; k < 4; ++k) stored = stored || game.globals.shadow(rd.f->va + k).has_value();
        if (!stored) continue;
        fail(game.where() + ": " +
             heapRead(game, rd.f->va, rd.span,
                      std::string(rd.f->what) + " " + hexva(rd.f->va) + " = " + knownBytes(game.globals, rd.f->va) +
                          " since a store of the script's, read through by " + rd.site));
    }
}

void libmErrorSupport(Game& game, const std::string& site) {
    // The first of the pair is the flag, the second the encoded pointer (se 10060599..100605a7, sp 1005cdc9..1005cdd1,
    // sa 10061819..10061821): a flag of 0 takes the default handler (se 0x10061c69), which leaves the result as it
    // is; another calls DecodePointer on the second (se 0x1005162f) and goes through what comes out.
    for (const TailField& f : tailOf(game.volume())) {
        if (f.kind != Tail::Libm) continue;
        uint32_t flag = 0;
        for (uint32_t k = 0; k < 4; ++k) flag |= uint32_t{game.globals.shadow(f.va + k).value_or(0)} << (8 * k);
        if (flag != 0)
            fail(game.where() + ": " + site + ": a math error goes to ___libm_error_support, whose flag " +
                 hexva(f.va) + " a store of the script's made " + hexva(flag) + ": it calls through DecodePointer(" +
                 hexva(f.va + 4) + ") (B: the pointer is decoded with the process's secret, not settled by the "
                 "binaries)");
        return;  // the first is the flag
    }
}

void boolBytesStored(Game& game, BoolBytes which) {
    for (const TailField& f : tailOf(game.volume())) {
        if (which == BoolBytes::Run && f.kind == Tail::Flags) game.globals.clearShadow(f.va, 1);
        if (which == BoolBytes::Exit && f.kind == Tail::Flags) game.globals.clearShadow(f.va + 1, 1);
        if (which == BoolBytes::Latch && f.kind == Tail::Buttons) game.globals.clearShadow(f.va, 4);
        if (which == BoolBytes::Latch && f.kind == Tail::Ctrl) game.globals.clearShadow(f.va, 1);
    }
}

void printempsFreeObjects(Game& game) {
    if (game.volume() != Volume::Printemps) return;
    // sp 1000b543: config + 0x155 (0x1006fead) zero skips the frees and the stores.
    if (game.configByte(0x155) == 0) return;
    for (const uint32_t va : {0x104a7154u, 0x104a7158u}) {
        uint32_t p = 0;
        for (uint32_t k = 0; k < 4; ++k) p |= uint32_t{game.globals.shadow(va + k).value_or(0)} << (8 * k);
        if (p != 0)
            fail(game.where() + ": FUN_1000b540 frees " + hexva(va) + " = " + hexva(p) +
                 ", which a store of the script made non-zero: the CRT heap is handed a block it never gave out (B: "
                 "its handling is not settled by the binaries)");
        game.globals.clearShadow(va, 4);
    }
}

}  // namespace nyan::ig

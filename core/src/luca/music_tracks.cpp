#include "nyan/luca/music_tracks.hpp"

#include <cstdint>
#include <iterator>
#include <span>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/text_object.hpp"
#include "nyan/luca/title_text.hpp"

namespace nyan::luca {

namespace {

// Where the exe's start-up code takes a record's titles from: addresses less 0x140000000, 0 = none.
struct Record {
    int number;
    float volume;
    uint32_t titles[kMostLanguages];
};

constexpr Record kKanon[] = {
    {0, 0.0f, {0x4993d0, 0x4993e8, 0x4993d8}}, {100001, 0.0f, {0x499418, 0x499418, 0x499418}},
    {100002, 0.0f, {0x4993f0, 0x499450, 0x499428}}, {100003, 0.0f, {0x499490, 0x499478, 0x4994c8}},
    {100004, 0.0f, {0x4994a8, 0x4994f0, 0x4994e0}}, {100005, 0.0f, {0x499520, 0x499520, 0x499520}},
    {100006, 0.0f, {0x499508, 0x499550, 0x499538}}, {100007, 0.0f, {0x499570, 0x499560, 0x499590}},
    {100008, 0.0f, {0x499580, 0x4995b0, 0x4995a0}}, {100009, 0.0f, {0x4995c8, 0x4995c0, 0x4995dc}},
    {100010, 0.0f, {0x4995d0, 0x4995d0, 0x4995d0}}, {100011, 0.0f, {0x4995f4, 0x4995e8, 0x499604}},
    {100012, 0.0f, {0x4995fc, 0x499620, 0x4995fc}}, {100013, 0.0f, {0x499610, 0x499640, 0x499630}},
    {100014, 0.0f, {0x499668, 0x499658, 0x499688}}, {100015, 0.0f, {0x499680, 0x4996a8, 0x499680}},
    {100016, 0.0f, {0x499698, 0x4996c8, 0x4996b8}}, {100017, 0.0f, {0x4996f0, 0x4996d8, 0x499718}},
    {100018, 0.0f, {0x499700, 0x499740, 0x499728}}, {100019, 0.0f, {0x499764, 0x499758, 0x499780}},
    {100020, 3.0f, {0x499770, 0x499770, 0x499770}}, {100021, -3.5f, {0x4997a0, 0x499788, 0x4997d8}},
    {100022, -1.0f, {0x4997c0, 0x4997c0, 0x4997c0}},
};
constexpr Record kCartagra[] = {
    {0, 1.0f, {0x508d38, 0x508d64, 0x0}}, {100001, 0.0f, {0x508d40, 0x508d70, 0x0}},
    {100002, 0.0f, {0x508d68, 0x508d90, 0x0}}, {100003, 0.0f, {0x508d84, 0x508db0, 0x0}},
    {100004, 0.0f, {0x508da0, 0x508dd0, 0x0}}, {100005, 0.0f, {0x508dc0, 0x508df0, 0x0}},
    {100006, 0.0f, {0x508de0, 0x508e10, 0x0}}, {100007, 0.0f, {0x508e00, 0x508e28, 0x0}},
    {100008, 0.0f, {0x508e20, 0x508e40, 0x0}}, {100009, 0.0f, {0x508e34, 0x508e58, 0x0}},
    {100010, 0.0f, {0x508e4c, 0x508e80, 0x0}}, {100011, 0.0f, {0x508e70, 0x508e98, 0x0}},
    {100012, 0.0f, {0x508e8c, 0x508eb0, 0x0}}, {100013, 0.0f, {0x508ea8, 0x508ec0, 0x0}},
    {100014, 0.0f, {0x508eb8, 0x508ed8, 0x0}}, {100015, 0.0f, {0x508ecc, 0x508ef4, 0x0}},
    {100016, 0.0f, {0x508ee8, 0x508f08, 0x0}}, {100017, 0.0f, {0x508efc, 0x508f28, 0x0}},
    {100018, 0.0f, {0x508f1c, 0x508f48, 0x0}}, {100019, 0.0f, {0x508f38, 0x508f60, 0x0}},
    {100020, 0.0f, {0x508f50, 0x508f80, 0x0}}, {100021, 0.0f, {0x508f70, 0x508fa0, 0x0}},
    {100022, 0.0f, {0x508f90, 0x508fb0, 0x0}}, {100023, 0.0f, {0x508fa8, 0x508fc8, 0x0}},
    {100024, 0.0f, {0x508fbc, 0x508fe0, 0x0}}, {100025, 0.0f, {0x508fd0, 0x509000, 0x0}},
    {100026, 0.0f, {0x508ff0, 0x509020, 0x0}}, {100027, 3.0f, {0x509010, 0x509038, 0x0}},
    {100028, 0.0f, {0x50902c, 0x509050, 0x0}}, {100029, 0.0f, {0x509044, 0x509068, 0x0}},
    {100030, 0.0f, {0x50905c, 0x50907c, 0x0}}, {100031, 0.0f, {0x509070, 0x50908c, 0x0}},
    {100032, 0.0f, {0x509084, 0x5090a8, 0x0}}, {100033, 0.0f, {0x509098, 0x509098, 0x0}},
    {100034, 0.0f, {0x5090bc, 0x5090b4, 0x0}}, {100035, 0.0f, {0x5090d8, 0x5090d8, 0x0}},
    {100036, 0.0f, {0x5090c8, 0x5090c8, 0x0}}, {100037, 0.0f, {0x4f60a0, 0x4f60b0, 0x0}},
    {100038, 2.5f, {0x5090f8, 0x5090e8, 0x0}}, {100039, 3.0f, {0x4f60e8, 0x4f60f8, 0x0}},
    {100040, 0.0f, {0x509118, 0x509108, 0x0}}, {100041, 0.0f, {0x509138, 0x509128, 0x0}},
    {100042, 0.0f, {0x509160, 0x509148, 0x0}}, {100044, 0.0f, {0x509190, 0x509178, 0x0}},
};
constexpr Record kLunaria[] = {
    {0, 1.0f, {0x496610, 0x496628, 0x496618}}, {100001, 0.0f, {0x496658, 0x496630, 0x496630}},
    {100002, 0.0f, {0x4966a8, 0x496680, 0x496680}}, {100003, 0.0f, {0x4966e0, 0x4966e0, 0x4966e0}},
    {100004, 0.0f, {0x4966d0, 0x4966d0, 0x4966d0}}, {100005, 0.0f, {0x4966fc, 0x4966fc, 0x4966fc}},
    {100006, 0.0f, {0x4966f0, 0x4966f0, 0x4966f0}}, {100007, 0.0f, {0x496718, 0x496718, 0x496718}},
    {100008, 0.0f, {0x496708, 0x496708, 0x496708}}, {100009, 0.0f, {0x496740, 0x496740, 0x496740}},
    {100010, 0.0f, {0x496728, 0x496728, 0x496728}}, {100011, 0.0f, {0x496760, 0x496760, 0x496760}},
    {100012, 0.0f, {0x496750, 0x496750, 0x496750}}, {100013, 0.0f, {0x496780, 0x496780, 0x496780}},
    {100014, 0.0f, {0x496770, 0x496770, 0x496770}}, {100015, 1.0f, {0x496790, 0x49678c, 0x49678c}},
    {100016, 1.0f, {0x49679c, 0x496798, 0x496798}}, {100017, 1.0f, {0x4967c8, 0x4967c8, 0x4967c8}},
    {100018, 1.5f, {0x4967a8, 0x4967a8, 0x4967a8}}, {100019, 1.5f, {0x4967e8, 0x4967e8, 0x4967e8}},
    {100020, 1.0f, {0x4967d8, 0x4967d8, 0x4967d8}}, {100021, 0.0f, {0x496818, 0x496818, 0x496818}},
    {100022, 1.5f, {0x496808, 0x496808, 0x496808}}, {100023, 1.0f, {0x496840, 0x496840, 0x496840}},
    {100024, 0.0f, {0x496830, 0x496830, 0x496830}}, {100026, 0.5f, {0x496870, 0x496870, 0x496870}},
    {100030, 0.5f, {0x496850, 0x496850, 0x496850}}, {100025, 0.5f, {0x4968c0, 0x496890, 0x496920}},
    {100029, 0.5f, {0x4968f0, 0x496970, 0x496948}}, {100028, 1.5f, {0x4969c0, 0x496998, 0x496998}},
    {100027, 5.0f, {0x4969f8, 0x4969e8, 0x4969e8}},
};
constexpr Record kAir[] = {
    {0, 1.0f, {0x4917a8, 0x4917c0, 0x4917b0}}, {100001, 1.0f, {0x4917d8, 0x4917c8, 0x4917d8}},
    {100002, 1.0f, {0x491800, 0x4917f0, 0x491830}}, {100003, 1.0f, {0x491818, 0x491858, 0x491848}},
    {100004, 1.0f, {0x491868, 0x491860, 0x491890}}, {100005, 1.0f, {0x491880, 0x4918b8, 0x491880}},
    {100006, 1.0f, {0x4918a0, 0x4918e0, 0x4918a0}}, {100007, 1.0f, {0x4918c0, 0x491908, 0x4918f0}},
    {100008, 1.0f, {0x491920, 0x491914, 0x491950}}, {100009, 1.0f, {0x491938, 0x491970, 0x491938}},
    {100010, 1.0f, {0x491960, 0x491998, 0x491960}}, {100011, 1.0f, {0x491980, 0x4919b8, 0x491980}},
    {100012, 1.0f, {0x4919a0, 0x4919e0, 0x4919c8}}, {100013, 1.0f, {0x4919f8, 0x4919e8, 0x4919f8}},
    {100014, 1.0f, {0x491a28, 0x491a18, 0x491a50}}, {100015, 1.0f, {0x491a40, 0x491a80, 0x491a40}},
    {100016, 1.0f, {0x491a68, 0x491a98, 0x491a68}}, {100017, 1.0f, {0x491a88, 0x491ab8, 0x491aa8}},
    {100018, 1.0f, {0x491ad0, 0x491ac0, 0x491ad0}}, {100019, 1.0f, {0x491af0, 0x491ae4, 0x491b18}},
    {100028, 1.0f, {0x491b00, 0x491b40, 0x491b28}}, {100020, 1.0f, {0x491b68, 0x491b58, 0x491ba0}},
    {100021, 1.0f, {0x491b80, 0x491bd8, 0x491bb8}}, {100022, 1.33299994f, {0x491bf8, 0x491be8, 0x491c10}},
    {100023, 1.0f, {0x491c04, 0x491c40, 0x491c04}}, {100025, 0.75f, {0x491c20, 0x491c20, 0x491c20}},
    {100026, 1.3125f, {0x491c58, 0x491c58, 0x491c58}}, {100027, 1.0f, {0x491c48, 0x491c78, 0x491c68}},
};

// LUNARiA.exe 0x14001d3e0: the two lines of credits of each record above, in the same order.
constexpr uint32_t kLunariaCredits[][2][kMostLanguages] = {
    {{0x0, 0x0, 0x0}, {0x0, 0x0, 0x0}}, {{0x496a38, 0x496a08, 0x496a70}, {0x0, 0x0, 0x0}},
    {{0x496a38, 0x496a08, 0x496a70}, {0x0, 0x0, 0x0}}, {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}},
    {{0x496b08, 0x496ae0, 0x496b48}, {0x0, 0x0, 0x0}}, {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}},
    {{0x496b08, 0x496ae0, 0x496b48}, {0x0, 0x0, 0x0}}, {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}},
    {{0x496b28, 0x496b80, 0x496b60}, {0x0, 0x0, 0x0}}, {{0x496b08, 0x496ae0, 0x496b48}, {0x0, 0x0, 0x0}},
    {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}}, {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}},
    {{0x496b08, 0x496ae0, 0x496b48}, {0x0, 0x0, 0x0}}, {{0x496bd8, 0x496ba8, 0x496c28}, {0x0, 0x0, 0x0}},
    {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}}, {{0x496a38, 0x496a08, 0x496a70}, {0x0, 0x0, 0x0}},
    {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}}, {{0x496a38, 0x496a08, 0x496a70}, {0x0, 0x0, 0x0}},
    {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}}, {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}},
    {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}}, {{0x496a50, 0x496ab0, 0x496a90}, {0x0, 0x0, 0x0}},
    {{0x496a38, 0x496a08, 0x496a70}, {0x0, 0x0, 0x0}}, {{0x496bf8, 0x496c78, 0x496c48}, {0x0, 0x0, 0x0}},
    {{0x496a38, 0x496a08, 0x496a70}, {0x0, 0x0, 0x0}}, {{0x496cd8, 0x496cb0, 0x496d38}, {0x496cf0, 0x496d98, 0x496d50}},
    {{0x496cd8, 0x496cb0, 0x496d38}, {0x496cf0, 0x496d98, 0x496d50}}, {{0x496cd8, 0x496cb0, 0x496d38}, {0x496e10, 0x496dd0, 0x496ea0}},
    {{0x496cd8, 0x496cb0, 0x496d38}, {0x496e10, 0x496dd0, 0x496ea0}}, {{0x496e68, 0x496f18, 0x496ef0}, {0x0, 0x0, 0x0}},
    {{0x496cd8, 0x496cb0, 0x496d38}, {0x496f90, 0x496f18, 0x496f50}},
};
static_assert(std::size(kLunariaCredits) == std::size(kLunaria));

// The two exes whose code can't be read. Data: the titles, and which files there are. fitted: which title belongs to which file, from
// the order of both, from which scripts play them and, in SummerPocketsRB.exe, from the painted lists, whose order this is. guess:
// the loudness. Not checked in SummerPocketsRB.exe and LOOPERS.exe.
constexpr Record kSummerPockets[] = {
    {0, 1.0f, {0x6f772c, 0x6f7728, 0x6f7748}}, {100001, 1.0f, {0x6f7738, 0x6f7738, 0x6f7738}},
    {100002, 1.0f, {0x6f7768, 0x6f7768, 0x6f7768}}, {100005, 1.0f, {0x6f7758, 0x6f7758, 0x6f7758}},
    {100006, 1.0f, {0x6f7788, 0x6f7788, 0x6f7788}}, {100007, 1.0f, {0x6f7778, 0x6f7778, 0x6f7778}},
    {100008, 1.0f, {0x6f77b8, 0x6f77b8, 0x6f77b8}}, {100009, 1.0f, {0x6f77a0, 0x6f77a0, 0x6f77a0}},
    {100010, 1.0f, {0x6f77d8, 0x6f77d8, 0x6f77d8}}, {100011, 1.0f, {0x6f77c8, 0x6f77c8, 0x6f77c8}},
    {100012, 1.0f, {0x6f7808, 0x6f77e8, 0x6f7840}}, {100013, 1.0f, {0x6f7820, 0x6f7868, 0x6f7850}},
    {100014, 1.0f, {0x6f78b0, 0x6f7890, 0x6f78d8}}, {100017, 1.0f, {0x6f78c8, 0x6f7908, 0x6f78f0}},
    {100018, 1.0f, {0x6f7930, 0x6f7918, 0x6f7970}}, {100019, 1.0f, {0x6f7950, 0x6f79a0, 0x6f7980}},
    {100020, 1.0f, {0x6f79e8, 0x6f79c8, 0x6f7a10}}, {100021, 1.0f, {0x6f7a00, 0x6f7a38, 0x6f7a28}},
    {100022, 1.0f, {0x6f7a68, 0x6f7a48, 0x6f7a98}}, {100023, 1.0f, {0x6f7a78, 0x6f7ac8, 0x6f7ab0}},
    {100024, 1.0f, {0x6f7b00, 0x6f7af0, 0x6f7b38}}, {100025, 1.0f, {0x6f7b18, 0x6f7b68, 0x6f7b48}},
    {100026, 1.0f, {0x6f7bc0, 0x6f7b90, 0x6f7c10}}, {100027, 1.0f, {0x6f7be8, 0x6f7c48, 0x6f7c28}},
    {100028, 1.0f, {0x6f7c90, 0x6f7c78, 0x6f7cd0}}, {100029, 1.0f, {0x6f7ca0, 0x6f7cf8, 0x6f7ca0}},
    {100030, 1.0f, {0x6f7ce0, 0x6f7d20, 0x6f7d10}}, {100031, 1.0f, {0x6f7d48, 0x6f7d30, 0x6f7d70}},
    {100032, 1.0f, {0x6f7d58, 0x6f7d98, 0x6f7d80}}, {100033, 1.0f, {0x6f7dd0, 0x6f7dc0, 0x6f7e00}},
    {100034, 1.0f, {0x6f7de0, 0x6f7e30, 0x6f7e10}}, {100036, 1.0f, {0x6f7e78, 0x6f7ea8, 0x6f7e98}},
    {100038, 1.0f, {0x6f7ed8, 0x6f7ed8, 0x6f7ed8}}, {100039, 1.0f, {0x6f7ec8, 0x6f7ec8, 0x6f7ec8}},
    {100040, 1.0f, {0x6f7f20, 0x6f7f20, 0x6f7f20}}, {100041, 1.0f, {0x6f7ef0, 0x6f7f58, 0x6f7ef0}},
    {100042, 1.0f, {0x6f7f30, 0x6f7fa0, 0x6f7f80}}, {100043, 1.0f, {0x6f7fd8, 0x6f7fc8, 0x6f8018}},
    {100044, 1.0f, {0x6f7ff8, 0x6f8048, 0x6f8028}}, {100045, 1.0f, {0x6f8070, 0x6f8070, 0x6f8070}},
    {100051, 1.0f, {0x6f8268, 0x6f8258, 0x6f8268}}, {100046, 1.0f, {0x6f8290, 0x6f8290, 0x6f8290}},
    {100048, 1.0f, {0x6f8280, 0x6f82b8, 0x6f8280}}, {100047, 1.0f, {0x6f82a0, 0x6f82e8, 0x6f82d8}},
    {100052, 1.0f, {0x6f8310, 0x6f82f8, 0x6f8338}}, {100050, 1.0f, {0x6f83b8, 0x6f8438, 0x6f8408}},
    {100035, 1.0f, {0x6f7e68, 0x6f7e50, 0x6f7e88}}, {100055, 1.0f, {0x6f8060, 0x6f8060, 0x6f8060}},
    {100056, 1.0f, {0x6f8090, 0x6f8090, 0x6f8090}}, {100057, 1.0f, {0x6f8080, 0x6f8080, 0x6f8080}},
    {100058, 1.0f, {0x6f80b0, 0x6f80b0, 0x6f80b0}}, {100060, 1.0f, {0x6f80a0, 0x6f80d0, 0x6f80c0}},
    {100061, 1.0f, {0x6f80f8, 0x6f80e0, 0x6f8130}}, {100063, 1.0f, {0x6f8108, 0x6f8170, 0x6f8108}},
    {100066, 1.0f, {0x6f8140, 0x6f81b0, 0x6f8140}}, {100067, 1.0f, {0x6f8198, 0x6f8198, 0x6f8198}},
    {100068, 1.0f, {0x6f8200, 0x6f81d8, 0x6f8238}}, {100069, 1.0f, {0x6f8228, 0x6f8228, 0x6f8228}},
    {100072, 1.0f, {0x6f8328, 0x6f8360, 0x6f8328}}, {100073, 1.0f, {0x6f8350, 0x6f8380, 0x6f8370}},
    {100074, 1.0f, {0x6f83a8, 0x6f8398, 0x6f83f8}},
};

constexpr Record kLoopers[] = {
    {0, 1.0f, {0x43dfe4, 0x43dfe0, 0x43e000}}, {100001, 1.0f, {0x43dff0, 0x43dff0, 0x43dff0}},
    {100002, 1.0f, {0x43e020, 0x43e010, 0x0}}, {100003, 1.0f, {0x43e058, 0x43e048, 0x0}},
    {100004, 1.0f, {0x43e088, 0x43e068, 0x0}}, {100005, 1.0f, {0x43e0a0, 0x43e0a0, 0x43e0a0}},
    {100006, 1.0f, {0x43e0b0, 0x43e0b0, 0x43e0b0}}, {100007, 1.0f, {0x43e0c0, 0x43e0c0, 0x43e0c0}},
    {100008, 1.0f, {0x43e0d0, 0x43e0d0, 0x43e0d0}}, {100009, 1.0f, {0x43e0ec, 0x43e0e0, 0x0}},
    {100010, 1.0f, {0x43e108, 0x43e108, 0x43e108}}, {100011, 1.0f, {0x43e0f8, 0x43e130, 0x0}},
    {100012, 1.0f, {0x43e118, 0x43e158, 0x0}}, {100013, 1.0f, {0x43e148, 0x43e180, 0x0}},
    {100014, 1.0f, {0x43e190, 0x43e190, 0x43e190}}, {100015, 1.0f, {0x43e170, 0x43e1a0, 0x0}},
    {100016, 1.0f, {0x43e1b8, 0x43e1b8, 0x43e1b8}}, {100017, 1.0f, {0x43e1ac, 0x43e1d0, 0x0}},
    {100018, 1.0f, {0x43e1c4, 0x43e1f0, 0x0}}, {100019, 1.0f, {0x43e1e0, 0x43e228, 0x0}},
    {100020, 1.0f, {0x43e238, 0x43e2a8, 0x0}}, {100021, 1.0f, {0x43e3a0, 0x43e418, 0x0}},
    {100022, 1.0f, {0x43e3f0, 0x43e468, 0x0}}, {100023, 1.0f, {0x43e440, 0x43e4b8, 0x0}},
    {100025, 1.0f, {0x43e200, 0x43e260, 0x0}}, {100026, 1.0f, {0x43e280, 0x43e2f0, 0x0}},
    {100027, 1.0f, {0x43e358, 0x43e3c8, 0x0}}, {100028, 1.0f, {0x43e4e0, 0x43e548, 0x0}},
    {100029, 1.0f, {0x43e490, 0x43e500, 0x0}}, {100030, 1.0f, {0x43e2d0, 0x43e330, 0x0}},
    {100031, 1.0f, {0x43e310, 0x43e378, 0x0}},
};

std::span<const Record> recordsOf(LucaGame game) {
    switch (game) {
        case LucaGame::Harmonia:  // UNREAD
        case LucaGame::Kanon: return kKanon;
        case LucaGame::KousaiToshi:  // UNREAD
        case LucaGame::Cartagra: return kCartagra;
        case LucaGame::Lunaria: return kLunaria;
        case LucaGame::SnowGlobe:  // UNREAD
        case LucaGame::Air: return kAir;
        case LucaGame::Loopers: return kLoopers;
        case LucaGame::SummerPocketsRB: return kSummerPockets;
        case LucaGame::LittleBusters:  // its table is in the exe as it stands: readEarlyTracks()
        case LucaGame::Unknown: break;
    }
    return {};
}

// LITBUS_WIN32.exe: 57 records of a number and a title in Japanese and in English, one for no music first (0x801cb0), and for all but
// that one two lines about the piece in both languages (0x769440). No loudness.
std::vector<MusicTrack> readEarlyTracks(const ExeImage& exe) {
    constexpr uint64_t kTable = 0x801cb0, kNotes = 0x769440;
    constexpr size_t kCount = 57;
    std::vector<MusicTrack> tracks(kCount);
    const auto text = [&](uint64_t pointer) {
        const uint32_t at = exe.u32(pointer);
        return at ? utf8ToUtf16(exe.wideString(at)) : std::u16string();
    };
    for (size_t i = 0; i < kCount; ++i) {
        tracks[i].number = static_cast<int>(exe.u32(kTable + 12 * i));
        for (size_t language = 0; language < 2; ++language) {
            tracks[i].title[language] = text(kTable + 12 * i + 4 + 4 * language);
            if (i > 0) tracks[i].credits[0][language] = text(kNotes + 8 * (i - 1) + 4 * language);
        }
    }
    return tracks;
}

}  // namespace

std::vector<MusicTrack> readMusicTracks(const Services& services) {
    const LucaExe exe = services.exe ? identifyExe(*services.exe) : LucaExe{};
    const std::span<const Record> records = exe.knownBuild ? recordsOf(exe.game) : std::span<const Record>();
    if (exe.knownBuild && exe.game == LucaGame::LittleBusters) return readEarlyTracks(*services.exe);
    if (records.empty()) fail("Luca System: the titles of the music can't be read from this build of the exe");
    const auto text = [&](uint32_t at) {
        return at ? utf8ToUtf16(services.exe->string(services.exe->base() + uint64_t{at})) : std::u16string();
    };
    std::vector<MusicTrack> tracks;
    tracks.reserve(records.size());
    for (const Record& record : records) {
        MusicTrack& track = tracks.emplace_back();
        track.number = record.number;
        track.volume = record.volume;
        for (size_t i = 0; i < track.title.size(); ++i) track.title[i] = text(record.titles[i]);
        if (exe.game != LucaGame::Lunaria) continue;
        const auto& credits = kLunariaCredits[tracks.size() - 1];
        for (size_t line = 0; line < track.credits.size(); ++line) {
            for (size_t i = 0; i < track.title.size(); ++i) track.credits[line][i] = text(credits[line][i]);
        }
    }
    return tracks;
}

std::vector<MusicTrack> listedMusicTracks(const Services& services) {
    std::vector<MusicTrack> tracks = readMusicTracks(services);
    tracks.erase(tracks.begin());
    return tracks;
}

std::array<std::u16string, kMostLanguages> shownTitles(const MusicTrack& track, int use) {
    std::array<std::u16string, kMostLanguages> titles;
    // (The exe takes the text of each language from 0x14017d190: where one is missing, the one that stands for it.)
    for (size_t i = 0; i < titles.size(); ++i) {
        titles[i] = shownTitle(track.title[static_cast<size_t>(languageWithText(track.title, static_cast<int>(i)))], use);
    }
    return titles;
}

}  // namespace nyan::luca

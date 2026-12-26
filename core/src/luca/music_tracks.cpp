#include "nyan/luca/music_tracks.hpp"

#include <cstdint>
#include <span>

#include "nyan/common/error.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/title_text.hpp"

namespace nyan::luca {

namespace {

// Where the exe's start-up code takes a record's titles from: addresses less 0x140000000, 0 = none.
struct Record {
    int number;
    float volume;
    uint32_t titles[3];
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

std::span<const Record> recordsOf(LucaGame game) {
    switch (game) {
        case LucaGame::Kanon: return kKanon;
        case LucaGame::Cartagra: return kCartagra;
        case LucaGame::Lunaria: return kLunaria;
        case LucaGame::Air: return kAir;
        // Where these two keep theirs isn't known: not checked in LOOPERS.exe and SummerPocketsRB.exe.
        case LucaGame::Loopers:
        case LucaGame::SummerPocketsRB:
        case LucaGame::Unknown: break;
    }
    return {};
}

}  // namespace

std::vector<MusicTrack> readMusicTracks(const Services& services) {
    const LucaExe exe = services.exe ? identifyExe(*services.exe) : LucaExe{};
    const std::span<const Record> records = exe.knownBuild ? recordsOf(exe.game) : std::span<const Record>();
    if (records.empty()) fail("Luca System: the titles of the music can't be read from this build of the exe");
    std::vector<MusicTrack> tracks;
    tracks.reserve(records.size());
    for (const Record& record : records) {
        MusicTrack& track = tracks.emplace_back();
        track.number = record.number;
        track.volume = record.volume;
        for (size_t i = 0; i < track.title.size(); ++i) {
            if (record.titles[i]) track.title[i] = utf8ToUtf16(services.exe->string(0x140000000u + uint64_t{record.titles[i]}));
        }
    }
    return tracks;
}

std::vector<MusicTrack> listedMusicTracks(const Services& services) {
    std::vector<MusicTrack> tracks = readMusicTracks(services);
    tracks.erase(tracks.begin());
    return tracks;
}

std::array<std::u16string, 3> shownTitles(const MusicTrack& track, int use) {
    std::array<std::u16string, 3> titles;
    for (size_t i = 0; i < titles.size(); ++i) titles[i] = shownTitle(track.title[i], use);
    return titles;
}

}  // namespace nyan::luca

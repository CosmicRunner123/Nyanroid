#pragma once

#include <cstdint>
#include <set>
#include <string>

#include "nyan/diesel/exe_info.hpp"

namespace nyan::diesel {

// A native as the exes register it, with its implementation's address in each exe (0: not
// registered by that exe).
struct NativeName {
    const char* name;  // "" ends a list
    uint32_t muramasa;
    uint32_t totono;
    uint64_t phantom;
    uint32_t mojika;
    uint32_t saya;
    uint32_t slowdamage;  // slow_damage_en.exe
    uint32_t sweetpool;   // sweetpool.exe
    uint32_t tokyonecro;  // TokyoNecro_en.exe
    uint32_t togainu;     // togainunochi.exe
    // "ret(arg, ...)" with int, float, string, object, instance, ? (not read); "" if unknown.
    const char* signature;
};

struct NativeClass {
    const char* name;  // "" ends the list
    const NativeName* methods;
    bool registered;   // false: an exe has it but Nyanroid does not register it yet
};

extern const NativeName kGlobals[];
extern const NativeClass kNativeClasses[];

// The table's exes, by the file name (any case) and bitness of the running one; Unknown for any other.
enum class NativeExe { Muramasa, Totono, Phantom, Mojika, Saya, SlowDamage, SweetPool, TokyoNecro, Togainu, Unknown };
NativeExe nativeExe(const std::string& fileName, bool is64);
// The native's address in that exe (0: not registered by it; Unknown: none).
uint64_t nativeAddress(const NativeName& n, NativeExe exe);

// The column that describes a running exe. A trial or another edition can have a table exe's name and
// be built from another state of the engine (mojika_Trial.exe, 2018-04-09, registers sweetpool.exe's
// emitter natives and lacks 55 names of mojika_en.exe), or have a name the table does not know
// (slowdamage_trial.exe). An exe holds every name it registers as a string, so the file name's column
// counts only if the exe holds all its names; otherwise it is the column with the fewest names the
// exe lacks, then the fewest it holds beyond the column
// (Unknown if it lacks too many of every column).
struct NativeColumn {
    NativeExe exe = NativeExe::Unknown;
    bool exact = false;          // the column is the exe's own
    std::set<std::string> held;  // the table's names the exe holds
    // Whether the exe registers this native: the column has it, or, where the column is only the
    // nearest one, the exe holds the name. Every native of an Unknown exe.
    bool registers(const NativeName& n) const;
};
NativeColumn nativeColumn(const ExeInfo& exe);

}  // namespace nyan::diesel

// TpiBins.h: the TPI Worlds and Rides mod's litter bins that fill, get dirty and are emptied (TPW_MOD_HOOK tpi_worlds).
// Theme Park Inc's bins keep what visitors put in them: a use adds to the bin's CONTENTS, from LitterBin.Dirty uses on
// the bin draws flies and puts off the visitors near it, and a handyman empties it. Theme Park World's bins keep
// nothing and its handymen sweep litter and clean toilets only, so converter 33 gave the mod's bins Theme Park World's
// script (no flies, nothing ever full). Converter 34 gives them Theme Park Inc's script cut down
// (assets/tpi_convert.cpp LitterBinScript): CONTENTS grows by each use, the first use at DIRTY or over starts one flies
// emitter (the bin's own, from its Theme Park Inc script; once, FLIES set), and EMPTY sets CONTENTS to 0 and kills the
// flies (FLIES 0). No fire and no pranks. The converter writes Theme Park Inc's LitterBin lines from its
// levels/Standard.sam into each of the mod's worlds as TpiBins.sam (TpiBinsSam), which CWorld::SetupNewLevel reads into
// gTpiBins, and CObject::CreateRideScript sets the bin's CAPACITY, DIRTY and FIRERISK from it.
// In the mod's worlds a handyman with no litter near and no toilet to clean looks for the nearest dirty bin in his
// detection range (CONTENTS at DIRTY or over, nobody else on it), walks to it, sweeps for his work duration as at a
// toilet and sets EMPTY; the bin keeps Theme Park World's dirty toilet effect (regional effector 6) on its cell while it
// is dirty (CObject::UpdateTurn, the bin's DIRTYFX). The handyman's bin is kept in mToiletToClean and his two states are
// 20 and 21 (kTpiStateWalkingToBin, kTpiStateEmptyingBin), so a save holds the job with nothing added to the file; the
// bin's variables, FLIES and DIRTYFX with them, are saved in its script (RSSE_Save) and the effector in the map's cells.
// Parks saved with an older converter keep the bins' old scripts (RSSE_Load reads them back whole); on loading, a bin
// whose script is not converter 34's is given it again (TpiBinNeedsNewScript), keeping its contents up to its capacity.
// Header only and pure, so the host test sees what the game does.
#pragma once


#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace tpw {

// The file the converter writes into each of the mod's worlds (data/levels/<world>/TpiBins.sam).
inline constexpr char kTpiBinsFile[] = "TpiBins.sam";

// A converted bin script's variables: Theme Park Inc's fourteen (littbin.RSE's names: USE, EMPTY, BOMB, CAPACITY,
// CONTENTS, ONFIRE, RIDECLOSED, BROKEN, WORN, RUNNING, PRANKED, DIRTY, FIRERISK, TIMER) and two of converter 34's own:
// FLIES (the script's: its flies are out) and DIRTYFX (the engine's: the dirty effector is on the bin's cell). Neither
// is a variable Theme Park World's engine writes or reads on any object, and sixteen tells converter 34's script.
inline constexpr int32_t kTpiBinVars = 16;
inline constexpr int32_t kTpiBinVarUse = 0;
inline constexpr int32_t kTpiBinVarEmpty = 1;
inline constexpr int32_t kTpiBinVarCapacity = 3;
inline constexpr int32_t kTpiBinVarContents = 4;
inline constexpr int32_t kTpiBinVarDirty = 11;
inline constexpr int32_t kTpiBinVarFireRisk = 12;
inline constexpr int32_t kTpiBinVarFlies = 14;
inline constexpr int32_t kTpiBinVarDirtyFx = 15;
// The variables of the bin scripts before converter 33 (Theme Park Inc's own): CONTENTS among them, kept on loading.
inline constexpr int32_t kTpiOldBinVars = 14;

// The handyman's states for a bin (CHandyman::SetState; staff states are one numbering for every kind of staff, and 12
// and 13 are the mechanic's, 13 kept from being picked up).
inline constexpr int32_t kTpiStateWalkingToBin = 20;
inline constexpr int32_t kTpiStateEmptyingBin = 21;

// The regional effector a dirty bin puts on its cell: Theme Park World's dirty toilet's (6), whose values are Theme Park
// Inc's Dirty Bin's.
inline constexpr int32_t kTpiDirtyBinEffector = 6;

// Theme Park Inc's LitterBin values (its levels/Standard.sam: Capacity 20, Dirty 15, FireRisk 5).
struct TpiBinTable {
    bool loaded = false;   // LitterBin.Dirty given, above 0 (TpiParseBins)
    int32_t capacity = 20;
    int32_t dirty = 15;
    int32_t fireRisk = 5;
};

// TPW_PORT_FIX mods gTpiBins | Mac: none | Port: TPW_MOD_HOOK tpi_worlds (gModTpiWorlds, include/TpiWorlds.h): the litter bin values of the world being played, read by CWorld::SetupNewLevel from the world's TpiBins.sam in one of the mod's worlds and cleared in any other | Why: tpw-mods tpi-worlds bins | Off: not loaded, unread
inline TpiBinTable gTpiBins;

// Reads `length` bytes of a TpiBins.sam into `t`, from nothing: "LitterBin.Capacity", "LitterBin.Dirty" and
// "LitterBin.FireRisk" lines as Theme Park Inc's .sam has them (the name, tabs or spaces, a whole number, then anything:
// its "//" remarks); other lines and values below 1 or over 10000 are passed over. True, and loaded, when Dirty is given.
inline bool TpiParseBins(const char* text, size_t length, TpiBinTable& t) {
    t = TpiBinTable{};
    struct Field {
        const char* name;
        int32_t* value;
    };
    const Field fields[] = {{"LitterBin.Capacity", &t.capacity}, {"LitterBin.Dirty", &t.dirty}, {"LitterBin.FireRisk", &t.fireRisk}};
    bool dirty = false;
    const char* p = text;
    const char* const end = text + length;
    while (text != nullptr && p < end) {
        const char* line = p;
        while (p < end && *p != '\n') ++p;
        const char* const lineEnd = p;
        if (p < end) ++p;
        while (line < lineEnd && (*line == ' ' || *line == '\t')) ++line;
        for (const Field& f : fields) {
            const size_t n = std::strlen(f.name);
            if (static_cast<size_t>(lineEnd - line) <= n || std::memcmp(line, f.name, n) != 0) continue;
            const char* v = line + n;
            if (*v != ' ' && *v != '\t') continue;
            while (v < lineEnd && (*v == ' ' || *v == '\t')) ++v;
            int32_t value = 0;
            int32_t digits = 0;
            while (v < lineEnd && *v >= '0' && *v <= '9' && digits < 6) {
                value = value * 10 + (*v - '0');
                ++v;
                ++digits;
            }
            if (digits == 0 || digits == 6 || value < 1 || value > 10000) continue;
            *f.value = value;
            if (f.value == &t.dirty) dirty = true;
        }
    }
    t.loaded = dirty;
    return t.loaded;
}

// A bin's script is converter 34's.
inline bool TpiBinScript(int32_t varCount) { return varCount == kTpiBinVars; }

// A bin's script is not converter 34's and is given it on loading (converter 33's one variable, Theme Park Inc's own
// fourteen, or anything else).
inline bool TpiBinNeedsNewScript(int32_t varCount) { return !TpiBinScript(varCount); }

// The contents a bin given converter 34's script on loading keeps: Theme Park Inc's own script's (fourteen variables,
// which never emptied), held to 0 to the capacity; converter 33's kept nothing.
inline int32_t TpiBinKeptContents(int32_t oldVarCount, int32_t oldContents, int32_t capacity) {
    if (oldVarCount < kTpiOldBinVars) return 0;
    if (oldContents < 0) return 0;
    return oldContents > capacity ? capacity : oldContents;
}

// A bin is dirty: DIRTY given and its contents at DIRTY or over (the script's own test, CMPVAR CONTENTS DIRTY).
inline bool TpiBinDirty(int32_t contents, int32_t dirty) { return dirty > 0 && contents >= dirty; }

// What CObject::UpdateTurn does to a bin's cell: 1 adds the dirty effector, -1 takes it off, 0 nothing.
inline int32_t TpiBinEffectorStep(bool dirty, int32_t effectorOn) {
    if (dirty && effectorOn == 0) return 1;
    if (!dirty && effectorOn != 0) return -1;
    return 0;
}

// A handyman `me` takes a bin for his job: dirty, not being emptied (EMPTY 0, the script has not read it yet), nobody
// or he himself assigned to it (0 is nobody), and nearer than his detection range `range` (in cells: dx * dx + dy * dy
// below range * range, as FindNearestDirtyToilet measures a dirty toilet).
inline bool TpiBinWanted(int32_t contents, int32_t dirty, int32_t empty, uint16_t assigned, uint16_t me, int32_t dx, int32_t dy,
                         int32_t range) {
    if (!TpiBinDirty(contents, dirty) || empty != 0) return false;
    if (assigned != 0 && assigned != me) return false;
    if (range <= 0) return false;
    const uint32_t ax = static_cast<uint32_t>(std::abs(dx));
    const uint32_t ay = static_cast<uint32_t>(std::abs(dy));
    const uint32_t r = static_cast<uint32_t>(range);
    return ax * ax + ay * ay < r * r;
}

// The bins a handyman looks at, nearest first: sorts the first `count` candidates (at most kTpiMaxBinCandidates) by
// distance (dx * dx + dy * dy), ties kept in the world's object order, and answers how many there are.
inline constexpr int32_t kTpiMaxBinCandidates = 64;
struct TpiBinCandidate {
    uint16_t thing = 0;
    uint32_t distance = 0;
};
inline int32_t TpiOrderBins(TpiBinCandidate* candidates, int32_t count) {
    if (count > kTpiMaxBinCandidates) count = kTpiMaxBinCandidates;
    for (int32_t i = 1; i < count; ++i) {
        const TpiBinCandidate c = candidates[i];
        int32_t j = i - 1;
        while (j >= 0 && candidates[j].distance > c.distance) {
            candidates[j + 1] = candidates[j];
            --j;
        }
        candidates[j + 1] = c;
    }
    return count;
}

// What a handyman walking to his bin does when his walk ends: `walk` is CPeep::PeepWalks' answer (0 arrived, 2 blocked,
// anything else still walking), `binThere` the bin is still in the park, `atBin` he stands on its use cell (mF32) and
// `mine` it is assigned to him. 1 starts emptying, -1 drops the job, 0 walks on.
inline int32_t TpiBinWalkStep(int32_t walk, bool binThere, bool atBin, bool mine) {
    if (walk == 2) return -1;
    if (walk != 0) return 0;
    return binThere && atBin && mine ? 1 : -1;
}

// A handyman emptying a bin is done: more than his work duration since he started (the toilet's test, unsigned).
inline bool TpiBinEmptied(uint32_t started, uint32_t duration, uint32_t turn) { return started + duration < turn; }

}  // namespace tpw


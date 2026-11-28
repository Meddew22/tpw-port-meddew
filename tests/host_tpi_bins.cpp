// host_tpi_bins.cpp: the TPI Worlds and Rides mod's litter bins that fill, get dirty and are emptied (include/TpiBins.h,
// TPW_MOD_HOOK tpi_worlds in CWorld::SetupNewLevel, CObject::CreateRideScript and UpdateTurn, CHandyman and
// PostLoadOperations) on the host, without game data: TpiBins.sam read as Theme Park Inc's Standard.sam writes it, which
// bins a handyman takes (dirty, not being emptied, free or his, in range, nearest first), his walk and his sweep, the
// dirty effector on and off, the contents an older script keeps on loading, and a small park of bins and handymen played
// with the game's steps (a deleted bin among them) that plays the same when it is saved and loaded mid-job. Exits
// nonzero on the first failed check's count.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "TpiBins.h"

static int gFailures = 0;

static void Check(bool ok, const std::string& what) {
    if (!ok) {
        ++gFailures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

namespace {

using namespace tpw;

bool Parse(const std::string& text, TpiBinTable& t) { return TpiParseBins(text.data(), text.size(), t); }

// A park of bins and handymen, plain data so that a save is its bytes. A bin's script steps as converter 34's does
// (assets/tpi_convert.cpp LitterBinScript; host_tpi_convert runs the converted words): a use adds to CONTENTS and the
// first at DIRTY or over starts the flies once, EMPTY clears CONTENTS and the flies.
struct Bin {
    int32_t vars[kTpiBinVars];
    uint16_t assigned;   // CObject mF5A: the handyman, 0 nobody
    int32_t x, y;
    int32_t alive;       // 0 once deleted
    int32_t emitters;    // the flies objects of group 2
    int32_t effector;    // regional effector 6 on its cell
};
struct Handyman {
    uint16_t id;
    int32_t state;       // 0 idle, 20 walking to his bin, 21 emptying it
    uint16_t bin;        // mToiletToClean: index + 1, 0 none
    uint32_t started;    // mTimeStartedCleaning
    int32_t walkLeft;    // turns of walk left (CPeep::PeepWalks answers 1 until 0)
    int32_t x, y;
};
constexpr int kBins = 3;
constexpr int kHandymen = 2;
struct Park {
    Bin bins[kBins];
    Handyman staff[kHandymen];
    uint32_t turn;
    int32_t empties;
    int32_t maxEmitters;
};

constexpr int32_t kRange = 6;      // his detection range (cells)
constexpr uint32_t kWork = 20;     // his work duration (turns)

void ScriptStep(Bin& b) {
    int32_t* v = b.vars;
    if (v[kTpiBinVarUse] != 0) {
        v[kTpiBinVarContents] += v[kTpiBinVarUse];
        v[kTpiBinVarUse] = 0;
        if (v[kTpiBinVarContents] - v[kTpiBinVarDirty] >= 0 && v[kTpiBinVarFlies] == 0) {
            v[kTpiBinVarFlies] = 1;
            b.emitters++;
        }
    } else if (v[kTpiBinVarEmpty] != 0) {
        v[kTpiBinVarEmpty] = 0;
        v[kTpiBinVarContents] = 0;
        b.emitters = 0;
        v[kTpiBinVarFlies] = 0;
    }
}

// CObject::UpdateTurn's poll.
void EffectorStep(Bin& b) {
    const int32_t step = TpiBinEffectorStep(TpiBinDirty(b.vars[kTpiBinVarContents], b.vars[kTpiBinVarDirty]), b.vars[kTpiBinVarDirtyFx]);
    if (step > 0) {
        b.effector++;
        b.vars[kTpiBinVarDirtyFx] = 1;
    } else if (step < 0) {
        b.effector--;
        b.vars[kTpiBinVarDirtyFx] = 0;
    }
}

int32_t Abs(int32_t v) { return v < 0 ? -v : v; }

// FindNearestDirtyBin: the candidates, nearest first, the first he can walk to (all can here), assigned to him.
uint16_t FindBin(Park& p, Handyman& h) {
    TpiBinCandidate c[kTpiMaxBinCandidates];
    int32_t n = 0;
    for (int i = 0; i < kBins; i++) {
        const Bin& b = p.bins[i];
        if (!b.alive) continue;
        const int32_t dx = b.x - h.x;
        const int32_t dy = b.y - h.y;
        if (TpiBinWanted(b.vars[kTpiBinVarContents], b.vars[kTpiBinVarDirty], b.vars[kTpiBinVarEmpty], b.assigned, h.id, dx, dy, kRange)) {
            c[n].thing = static_cast<uint16_t>(i + 1);
            c[n].distance = static_cast<uint32_t>(dx * dx + dy * dy);
            n++;
        }
    }
    n = TpiOrderBins(c, n);
    if (n == 0) return 0;
    Bin& b = p.bins[c[0].thing - 1];
    b.assigned = h.id;
    h.walkLeft = Abs(b.x - h.x) + Abs(b.y - h.y);
    return c[0].thing;
}

void Drop(Park& p, Handyman& h) {
    if (h.bin != 0) {
        Bin& b = p.bins[h.bin - 1];
        if (b.assigned == h.id) b.assigned = 0;
        h.bin = 0;
    }
    h.state = 0;
}

// CHandyman::ReceiveMessage on a deleted ride.
void Deleted(Park& p, int index) {
    p.bins[index].alive = 0;
    p.bins[index].effector -= p.bins[index].vars[kTpiBinVarDirtyFx];   // CObject::FinalDestroy
    p.bins[index].vars[kTpiBinVarDirtyFx] = 0;
    for (Handyman& h : p.staff) {
        if (h.bin == index + 1) {
            h.bin = 0;
            h.state = 0;
        }
    }
}

void HandymanStep(Park& p, Handyman& h) {
    if (h.state == 0) {
        h.bin = FindBin(p, h);
        if (h.bin != 0) h.state = kTpiStateWalkingToBin;
        return;
    }
    if (h.state == kTpiStateWalkingToBin) {
        int32_t walks = 1;
        if (h.walkLeft > 0) h.walkLeft--;
        if (h.walkLeft == 0) walks = 0;
        bool there = false, at = false, mine = false;
        if (walks == 0 && h.bin != 0) {
            Bin& b = p.bins[h.bin - 1];
            there = b.alive != 0;
            h.x = b.x;
            h.y = b.y;
            at = true;
            mine = b.assigned == h.id;
        }
        const int32_t step = TpiBinWalkStep(walks, there, at, mine);
        if (step > 0) {
            h.state = kTpiStateEmptyingBin;
            h.started = p.turn;
        } else if (step < 0) {
            Drop(p, h);
        }
        return;
    }
    if (h.state == kTpiStateEmptyingBin && TpiBinEmptied(h.started, kWork, p.turn)) {
        if (h.bin != 0 && p.bins[h.bin - 1].alive) {
            p.bins[h.bin - 1].vars[kTpiBinVarEmpty] = 1;
            p.empties++;
        }
        Drop(p, h);
    }
}

Park NewPark() {
    Park p;
    std::memset(&p, 0, sizeof(p));
    const int32_t at[kBins][2] = {{2, 2}, {5, 3}, {30, 30}};   // the third is out of everyone's range
    for (int i = 0; i < kBins; i++) {
        p.bins[i].vars[kTpiBinVarCapacity] = 20;
        p.bins[i].vars[kTpiBinVarDirty] = 15;
        p.bins[i].vars[kTpiBinVarFireRisk] = 5;
        p.bins[i].x = at[i][0];
        p.bins[i].y = at[i][1];
        p.bins[i].alive = 1;
    }
    p.staff[0] = Handyman{101, 0, 0, 0, 0, 0, 0};
    p.staff[1] = Handyman{102, 0, 0, 0, 0, 8, 8};
    return p;
}

// One turn: every live bin is used every third turn (the first two) or fifth (the third), its script and its effector
// step, then the handymen.
void Turn(Park& p) {
    for (int i = 0; i < kBins; i++) {
        Bin& b = p.bins[i];
        if (!b.alive) continue;
        if (p.turn % (i == 2 ? 5u : 3u) == 0 && b.vars[kTpiBinVarUse] == 0) b.vars[kTpiBinVarUse] = 1;
        ScriptStep(b);
        EffectorStep(b);
        if (b.emitters > p.maxEmitters) p.maxEmitters = b.emitters;
    }
    for (Handyman& h : p.staff) HandymanStep(p, h);
    p.turn++;
}

std::vector<uint8_t> Save(const Park& p) {
    std::vector<uint8_t> bytes(sizeof(Park));
    std::memcpy(bytes.data(), &p, sizeof(Park));
    return bytes;
}
Park Load(const std::vector<uint8_t>& bytes) {
    Park p;
    std::memcpy(&p, bytes.data(), sizeof(Park));
    return p;
}

}  // namespace

int main() {
    // The numbers: the variables as littbin.RSE names them, converter 34's two after them, sixteen in all; the states
    // after every staff state the game has (the guard's last is 19).
    const char* names[] = {"USE", "EMPTY", "BOMB", "CAPACITY", "CONTENTS", "ONFIRE", "RIDECLOSED", "BROKEN", "WORN", "RUNNING", "PRANKED", "DIRTY", "FIRERISK", "TIMER", "FLIES", "DIRTYFX"};
    Check(sizeof(names) / sizeof(names[0]) == static_cast<size_t>(kTpiBinVars), "sixteen variables");
    Check(std::strcmp(names[kTpiBinVarUse], "USE") == 0 && std::strcmp(names[kTpiBinVarEmpty], "EMPTY") == 0, "USE and EMPTY");
    Check(std::strcmp(names[kTpiBinVarCapacity], "CAPACITY") == 0 && std::strcmp(names[kTpiBinVarContents], "CONTENTS") == 0, "CAPACITY and CONTENTS");
    Check(std::strcmp(names[kTpiBinVarDirty], "DIRTY") == 0 && std::strcmp(names[kTpiBinVarFireRisk], "FIRERISK") == 0, "DIRTY and FIRERISK");
    Check(std::strcmp(names[kTpiBinVarFlies], "FLIES") == 0 && std::strcmp(names[kTpiBinVarDirtyFx], "DIRTYFX") == 0, "FLIES and DIRTYFX");
    Check(kTpiOldBinVars == 14, "Theme Park Inc's own script has fourteen");
    Check(kTpiStateWalkingToBin == 20 && kTpiStateEmptyingBin == 21, "states 20 and 21");
    Check(kTpiDirtyBinEffector == 6, "the dirty toilet's effector");
    Check(std::strcmp(kTpiBinsFile, "TpiBins.sam") == 0, "the file's name");

    // TpiBins.sam as the converter writes it (Theme Park Inc's Standard.sam lines, tabs, remarks and CRLF).
    TpiBinTable t;
    Check(Parse("LitterBin.Capacity\t\t\t20\t\t// How much can it hold\r\nLitterBin.Dirty\t\t\t\t15\r\n\tLitterBin.FireRisk\t\t\t5\t\t// burns from here\r\n", t) &&
              t.loaded && t.capacity == 20 && t.dirty == 15 && t.fireRisk == 5,
          "Standard.sam's lines");
    Check(Parse("LitterBin.Capacity 40\nLitterBin.Dirty 30\nLitterBin.FireRisk 9", t) && t.capacity == 40 && t.dirty == 30 && t.fireRisk == 9, "other values, no newline at the end");
    Check(!Parse("LitterBin.Capacity 40\n", t) && !t.loaded && t.capacity == 40 && t.dirty == 15, "no Dirty: not loaded");
    Check(!Parse("", t) && !t.loaded && t.capacity == 20 && t.dirty == 15 && t.fireRisk == 5, "empty: the defaults");
    Check(!TpiParseBins(nullptr, 0, t) && !t.loaded, "no text");
    Check(!Parse("LitterBin.Dirty 0\nLitterBin.Dirty -3\nLitterBin.Dirty 10001\nLitterBin.Dirty x\nLitterBin.DirtyX 4\nLitterBins 3\n// LitterBin.Dirty 7\n", t) && t.dirty == 15,
          "values out of range, other names and remarks passed over");
    Check(!Parse("LitterBin.Dirty 1234567\n", t) && t.dirty == 15, "too many digits");
    Check(Parse("LitterBin.Dirty 10000\n", t) && t.dirty == 10000, "10000 is kept");

    // Which script is converter 34's.
    Check(TpiBinScript(16) && !TpiBinNeedsNewScript(16), "sixteen: converter 34's");
    for (int32_t count : {-1, 0, 1, 14, 15, 17}) Check(!TpiBinScript(count) && TpiBinNeedsNewScript(count), "variables " + std::to_string(count) + ": given it again");

    // The contents kept on loading: Theme Park Inc's own script's, up to the capacity; converter 33's nothing.
    Check(TpiBinKeptContents(14, 7, 20) == 7, "fourteen: kept");
    Check(TpiBinKeptContents(14, 33, 20) == 20, "fourteen: held to the capacity");
    Check(TpiBinKeptContents(14, -2, 20) == 0, "fourteen: never below 0");
    Check(TpiBinKeptContents(1, 9, 20) == 0 && TpiBinKeptContents(0, 9, 20) == 0, "converter 33: nothing");

    // Dirty and the effector.
    Check(!TpiBinDirty(14, 15) && TpiBinDirty(15, 15) && TpiBinDirty(20, 15), "dirty from DIRTY on");
    Check(!TpiBinDirty(50, 0), "DIRTY 0 is never dirty");
    Check(TpiBinEffectorStep(true, 0) == 1 && TpiBinEffectorStep(true, 1) == 0, "on once");
    Check(TpiBinEffectorStep(false, 1) == -1 && TpiBinEffectorStep(false, 0) == 0, "off once");

    // Which bins a handyman takes.
    Check(TpiBinWanted(15, 15, 0, 0, 7, 3, 4, 6), "dirty, free, 5 cells off in range 6");
    Check(TpiBinWanted(15, 15, 0, 7, 7, 3, 4, 6), "waiting for him");
    Check(!TpiBinWanted(15, 15, 0, 8, 7, 0, 0, 6), "waiting for someone else");
    Check(!TpiBinWanted(14, 15, 0, 0, 7, 0, 0, 6), "not dirty yet");
    Check(!TpiBinWanted(15, 15, 1, 0, 7, 0, 0, 6), "being emptied");
    Check(!TpiBinWanted(15, 15, 0, 0, 7, 6, 0, 6) && !TpiBinWanted(15, 15, 0, 0, 7, 0, -6, 6), "at the range: out");
    Check(TpiBinWanted(15, 15, 0, 0, 7, -5, 0, 6), "the other way");
    Check(!TpiBinWanted(15, 15, 0, 0, 7, 0, 0, 0), "no range");
    TpiBinCandidate c[5] = {{1, 9}, {2, 4}, {3, 9}, {4, 0}, {5, 4}};
    Check(TpiOrderBins(c, 5) == 5 && c[0].thing == 4 && c[1].thing == 2 && c[2].thing == 5 && c[3].thing == 1 && c[4].thing == 3, "nearest first, ties in order");
    TpiBinCandidate many[kTpiMaxBinCandidates + 4];
    for (int i = 0; i < kTpiMaxBinCandidates + 4; i++) many[i] = {static_cast<uint16_t>(i + 1), static_cast<uint32_t>(100 - i)};
    Check(TpiOrderBins(many, kTpiMaxBinCandidates + 4) == kTpiMaxBinCandidates, "at most 64");

    // His walk and his sweep.
    Check(TpiBinWalkStep(1, false, false, false) == 0, "still walking");
    Check(TpiBinWalkStep(2, true, true, true) == -1, "blocked");
    Check(TpiBinWalkStep(0, true, true, true) == 1, "arrived");
    Check(TpiBinWalkStep(0, false, true, true) == -1, "the bin has gone");
    Check(TpiBinWalkStep(0, true, false, true) == -1, "not at the bin");
    Check(TpiBinWalkStep(0, true, true, false) == -1, "not his");
    Check(!TpiBinEmptied(100, 20, 120) && TpiBinEmptied(100, 20, 121), "after his work duration");
    Check(TpiBinEmptied(0xfffffff0u, 0x20u, 0x11u), "unsigned, as the toilet's");

    // A park played for 600 turns: both near bins are emptied again and again, never more than one flies emitter on a bin,
    // the effector only while dirty, the far bin is never emptied and stays dirty.
    Park p = NewPark();
    for (int i = 0; i < 600; i++) Turn(p);
    Check(p.empties >= 10, "bins emptied (" + std::to_string(p.empties) + ")");
    Check(p.maxEmitters == 1, "at most one flies emitter on a bin");
    for (int i = 0; i < kBins; i++) {
        const Bin& b = p.bins[i];
        Check(b.effector == b.vars[kTpiBinVarDirtyFx] && (b.effector == 0 || b.effector == 1), "bin " + std::to_string(i) + ": the effector matches DIRTYFX");
        Check((b.vars[kTpiBinVarDirtyFx] != 0) == TpiBinDirty(b.vars[kTpiBinVarContents], b.vars[kTpiBinVarDirty]), "bin " + std::to_string(i) + ": DIRTYFX while dirty");
    }
    Check(p.bins[2].vars[kTpiBinVarContents] >= 15 && p.bins[2].emitters == 1 && p.bins[2].assigned == 0, "the far bin: dirty, one emitter, nobody on it");

    // Saved and loaded mid-job (a handyman walking to or emptying a dirty bin): the loaded park plays on the same as the
    // park that was not saved, turn by turn.
    Park a = NewPark();
    int saved = 0;
    for (int i = 0; i < 1200; i++) {
        Turn(a);
        bool midJob = false;
        for (const Handyman& h : a.staff) midJob = midJob || h.state == kTpiStateWalkingToBin || h.state == kTpiStateEmptyingBin;
        if (!midJob || i % 37 != 0) continue;
        Park b = Load(Save(a));
        Park ref = a;
        for (int k = 0; k < 200; k++) {
            Turn(b);
            Turn(ref);
        }
        Check(std::memcmp(&b, &ref, sizeof(Park)) == 0, "turn " + std::to_string(i) + ": the loaded park plays the same");
        saved++;
    }
    Check(saved >= 5, "saved mid-job (" + std::to_string(saved) + " times)");

    // A bin deleted while a handyman walks to it, and while he empties it: he drops the job and finds another; nothing
    // waits for him and the effector leaves with the bin.
    for (int32_t when : {kTpiStateWalkingToBin, kTpiStateEmptyingBin}) {
        Park d = NewPark();
        int i = 0;
        while (i < 600 && d.staff[0].state != when) {
            Turn(d);
            i++;
        }
        Check(d.staff[0].state == when && d.staff[0].bin != 0, "state " + std::to_string(when) + " reached");
        const int bin = d.staff[0].bin - 1;
        const int32_t emptiesBefore = d.empties;
        Deleted(d, bin);
        Check(d.staff[0].state == 0 && d.staff[0].bin == 0, "state " + std::to_string(when) + ": the job dropped");
        Check(d.bins[bin].effector == 0, "state " + std::to_string(when) + ": the effector left with the bin");
        for (int k = 0; k < 300; k++) Turn(d);
        Check(d.staff[0].bin == 0 || d.staff[0].bin - 1 != bin, "state " + std::to_string(when) + ": never back to the deleted bin");
        Check(d.empties > emptiesBefore, "state " + std::to_string(when) + ": the other bin still emptied");
    }

    if (gFailures == 0) std::printf("tpi_bins: all checks passed\n");
    return gFailures;
}

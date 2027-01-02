// Fights of the realm's bots without the client or the realm, on a flat field with a wall in it.
//
//     PlayerbotFightTest <folder with the .dbc files> [fights] [a side] [seconds] [-v]
//
// Every class and tree has to act: cast, hurt or heal, and none may stand about. Fails (1) if one does not.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include "WoW/Source/Playerbot/PlayerbotFight.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")

// Where it fell over.
LONG WINAPI Crash(EXCEPTION_POINTERS* info) {
    HANDLE process = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES);
    SymInitialize(process, nullptr, TRUE);
    CONTEXT context = *info->ContextRecord;
    STACKFRAME64 frame = {};
    frame.AddrPC = {context.Rip, 0, AddrModeFlat};
    frame.AddrFrame = {context.Rbp, 0, AddrModeFlat};
    frame.AddrStack = {context.Rsp, 0, AddrModeFlat};
    fflush(stdout);
    printf("crash %08lx\n", info->ExceptionRecord->ExceptionCode);
    for (int i = 0; i < 24 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr); i++) {
        char room[sizeof(SYMBOL_INFO) + 200] = {};
        SYMBOL_INFO* symbol = reinterpret_cast<SYMBOL_INFO*>(room);
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen = 200;
        DWORD64 off = 0;
        DWORD column = 0;
        IMAGEHLP_LINE64 line = {sizeof(line)};
        SymFromAddr(process, frame.AddrPC.Offset, &off, symbol);
        SymGetLineFromAddr64(process, frame.AddrPC.Offset - (i ? 1 : 0), &column, &line);
        printf("  %s %s:%lu\n", symbol->Name, line.FileName ? strrchr(line.FileName, '\\') + 1 : "", line.LineNumber);
    }
    fflush(stdout);
    ExitProcess(3);
}

struct Table {
    std::vector<char> data;
    int rows = 0, columns = 0, size = 0;
    std::unordered_map<int, int> at;

    void Load(std::string const& path) {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) {
            printf("no %s\n", path.c_str());
            exit(2);
        }
        fseek(f, 0, SEEK_END);
        data.resize(ftell(f));
        fseek(f, 0, SEEK_SET);
        if (fread(data.data(), 1, data.size(), f) != data.size()) {
            exit(2);
        }
        fclose(f);
        memcpy(&rows, &data[4], 4);
        memcpy(&columns, &data[8], 4);
        memcpy(&size, &data[12], 4);
        for (int i = 0; i < rows; i++) {
            at[Row(i)[0]] = i;
        }
    }
    const int* Row(int i) const { return reinterpret_cast<const int*>(&data[20 + size_t(i) * size]); }
    const int* Find(int id) const { auto i = at.find(id); return i == at.end() ? nullptr : Row(i->second); }
    const char* Text(int offset) const { return &data[20 + size_t(rows) * size + offset]; }
};

float F(int v) { float f; memcpy(&f, &v, 4); return f; }

struct Files : PlayerbotData::Source {
    Table spells, times, durations, ranges, radii, talents, forms, classes;

    explicit Files(std::string const& folder) {
        spells.Load(folder + "/Spell.dbc");
        times.Load(folder + "/SpellCastTimes.dbc");
        durations.Load(folder + "/SpellDuration.dbc");
        ranges.Load(folder + "/SpellRange.dbc");
        radii.Load(folder + "/SpellRadius.dbc");
        talents.Load(folder + "/Talent.dbc");
        forms.Load(folder + "/SpellShapeshiftForm.dbc");
        classes.Load(folder + "/ChrClasses.dbc");
    }

    bool GetSpell(int32_t id, PlayerbotData::Spell& s) override {
        const int* r = spells.Find(id);
        if (!r) {
            return false;
        }
        s.id = id; s.category = r[1]; s.dispel = r[2]; s.mechanic = r[3];
        for (int i = 0; i < 8; i++) { s.attributes[i] = r[4 + i]; s.reagent[i] = r[52 + i]; s.reagentCount[i] = r[60 + i]; }
        s.stances = r[12]; s.stancesNot = r[14]; s.targets = r[16]; s.targetCreatureType = r[17];
        s.facing = r[19]; s.casterAuraState = r[20]; s.targetAuraState = r[21]; s.casterAuraStateNot = r[22]; s.targetAuraStateNot = r[23];
        s.casterAuraSpell = r[24]; s.targetAuraSpell = r[25]; s.excludeCasterAuraSpell = r[26]; s.excludeTargetAuraSpell = r[27];
        const int* t = times.Find(r[28]); s.castTime = t ? t[1] : 0;
        s.recovery = r[29]; s.categoryRecovery = r[30]; s.interruptFlags = r[31]; s.auraInterruptFlags = r[32]; s.channelInterruptFlags = r[33];
        s.procFlags = r[34]; s.procChance = r[35]; s.procCharges = r[36]; s.maxLevel = r[37]; s.baseLevel = r[38]; s.spellLevel = r[39];
        const int* d = durations.Find(r[40]); s.duration = d ? d[1] : 0; s.durationMost = d ? d[3] : 0;
        s.powerType = r[41]; s.powerCost = r[42]; s.powerCostPercent = r[204];
        if (const int* g = ranges.Find(r[46])) {
            s.rangeMin[0] = F(g[1]); s.rangeMin[1] = F(g[2]); s.rangeMax[0] = F(g[3]); s.rangeMax[1] = F(g[4]); s.rangeFlags = g[5];
        }
        s.speed = F(r[47]); s.stacks = r[49]; s.itemClass = r[68]; s.itemSubclasses = r[69]; s.itemPlaces = r[70];
        for (int i = 0; i < 3; i++) {
            auto& e = s.effects[i];
            e.effect = r[71 + i]; e.dieSides = r[74 + i]; e.perLevel = F(r[77 + i]); e.basePoints = r[80 + i]; e.mechanic = r[83 + i];
            e.targetA = r[86 + i]; e.targetB = r[89 + i]; const int* a = radii.Find(r[92 + i]); e.radius = a ? F(a[1]) : 0.0f;
            e.aura = r[95 + i]; e.period = r[98 + i]; e.amplitude = F(r[101 + i]); e.chain = r[104 + i]; e.itemType = r[107 + i];
            e.misc = r[110 + i]; e.miscB = r[113 + i]; e.trigger = r[116 + i]; e.perCombo = F(r[119 + i]);
            for (int k = 0; k < 3; k++) { e.mask[k] = r[122 + i * 3 + k]; }
        }
        s.icon = r[133]; s.name = spells.Text(r[136]); s.rank = spells.Text(r[153]);
        s.startRecoveryCategory = r[205]; s.startRecovery = r[206]; s.family = r[208];
        for (int k = 0; k < 3; k++) { s.familyFlags[k] = r[209 + k]; }
        s.defense = r[213]; s.prevention = r[214]; s.totemCategory[0] = r[222]; s.totemCategory[1] = r[223]; s.school = r[225];
        return true;
    }
    void GetTalents(std::vector<PlayerbotData::Talent>& all) override {
        for (int i = 0; i < talents.rows; i++) {
            const int* r = talents.Row(i);
            all.push_back({r[0], r[1], {r[4], r[5], r[6], r[7], r[8]}});
        }
    }
    bool GetForm(int32_t id, PlayerbotData::Form& form) override {
        const int* r = forms.Find(id);
        if (r) { form.flags = r[19]; form.roundTime = r[22]; }
        return r != nullptr;
    }
    int32_t GetClassFamily(int32_t id) override { const int* r = classes.Find(id); return r ? r[56] : 0; }

    // A wall from (-3, -12) to (3, 12).
    static bool Inside(float x, float y) { return std::fabs(x) < 3.0f && std::fabs(y) < 12.0f; }
    bool Sees(const float (&a)[3], const float (&b)[3]) override {
        for (int i = 1; i < 24; i++) {
            if (Inside(a[0] + (b[0] - a[0]) * i / 24.0f, a[1] + (b[1] - a[1]) * i / 24.0f)) { return false; }
        }
        return true;
    }
    void Leap(const float (&from)[3], float facing, float distance, float (&to)[3]) override {
        to[2] = from[2];
        for (float d = 0.0f; d <= distance; d += 0.5f) {
            const float x = from[0] + std::cos(facing) * d, y = from[1] + std::sin(facing) * d;
            if (Inside(x, y)) { break; }
            to[0] = x; to[1] = y;
        }
    }
};

struct Body { float x, y, facing; bool runs; float stray; float travel = 0.0f, jump = 0.0f; };

float Turned(float from, float to, float most) { const float by = std::remainder(to - from, 6.2831853f); return from + std::max(-most, std::min(most, by)); }
struct Record { int fights = 0, casts = 0, swings = 0, shots = 0, falls = 0, kicks = 0; double hurt = 0, heal = 0, alive = 0, idle = 0, runs = 0, mana = 0; std::map<std::string, int> spells; std::map<std::string, int> refused; };

#include "WoW/Source/Playerbot/Data/PlayerbotBuilds.inl"

// The talents of a build, to come in with as a player's character does.
std::vector<int32_t> TalentsOf(int classID, int tree) {
    for (int const* at = BUILDS; at[0]; at += 4 + at[2] + at[3]) {
        if (at[0] == classID && at[1] == tree) {
            return std::vector<int32_t>(at + 4, at + 4 + at[2]);
        }
    }
    return {};
}

int main(int argc, char** argv) {
    if (argc < 2) { return 2; }
    SetUnhandledExceptionFilter(Crash);
    const int fights = argc > 2 ? atoi(argv[2]) : 40, side = argc > 3 ? atoi(argv[3]) : 5, most = argc > 4 ? atoi(argv[4]) : 90;
    const bool verbose = argc > 5;
    using namespace PlayerbotFight;
    Files files(argv[1]);
    std::map<std::string, Record> records;
    static const int CLASSES[9] = {1, 2, 3, 4, 5, 7, 8, 9, 11};
    static const char* const NAMES[12] = {"", "Warrior", "Paladin", "Hunter", "Rogue", "Priest", "", "Shaman", "Mage", "Warlock", "", "Druid"};
    int next = 0, finished = 0, wrong = 0, fallen = 0;
    int bowShots = 0, tooNear = 0, bowSwings = 0;           // of hunters: what leaves the bow, and from nearer than one can shoot
    float nearest = 999.0f;
    int backwards = 0, jumps = 0, hunterJumps = 0;          // what goes off at somebody behind the caster's back
    double hunterTime = 0, hunterWay = 0, hunterStands = 0;
    std::map<std::string, int> back;
    float lowest = 1.0f;
    const bool own = getenv("OWN_TALENTS") != nullptr;      // everybody plays given talents, with another tree said on purpose, and all rogues have daggers
    const bool endless = getenv("ENDLESS") != nullptr;      // nobody dies or runs dry
    std::vector<int32_t> rogue;                             // ROGUE_TALENTS="13788 ...": every rogue has these and two daggers
    for (const char* at = getenv("ROGUE_TALENTS"); at && *at;) { char* end; const long id = strtol(at, &end, 10); if (end == at) { break; } rogue.push_back(id); at = end; }
    double length = 0;

    for (int fight = 0; fight < fights; fight++) {
        Begin(&files, 1000 + fight, endless);
        srand(fight);
        std::vector<Body> bodies(side * 2);
        std::vector<std::string> who(side * 2);
        std::vector<bool> manaUser(side * 2);
        for (int i = 0; i < side * 2; i++) {
            const int which = next++ * 7 % 27, classID = CLASSES[which / 3], tree = which % 3;
            const Arms arms = classID == 4 || (classID == 1 && tree == 1) || (classID == 7 && tree == 1) ? ARMS_PAIR : classID == 1 && tree == 2 || (classID == 2 && tree < 2) || (classID == 7 && tree != 1) ? ARMS_SHIELD : classID == 1 || classID == 2 || classID == 3 ? ARMS_TWO : ARMS_STAFF;
            Join(i, i % 2, classID, classID == 11 ? (i % 2 ? 6 : 4) : i % 2 ? 2 : 1, tree, arms, classID == 3 ? SHOT_BOW : classID == 5 || classID == 8 || classID == 9 ? SHOT_WAND : SHOT_NONE, 0.8f);
            if (own) {
                const std::string meant = TreeOf(i);
                Join(i, i % 2, classID, classID == 11 ? (i % 2 ? 6 : 4) : i % 2 ? 2 : 1, (tree + 1) % 3, arms, classID == 3 ? SHOT_BOW : classID == 5 || classID == 8 || classID == 9 ? SHOT_WAND : SHOT_NONE, 0.8f, TalentsOf(classID, tree), classID == 4 ? BLADE_DAGGER : BLADE_GUESS);
                if (meant != TreeOf(i)) { printf("WRONG TREE class %d: %s, not %s\n", classID, TreeOf(i), meant.c_str()); wrong++; }
            }
            if (classID == 4 && !rogue.empty()) { Join(i, i % 2, 4, i % 2 ? 2 : 1, 1, ARMS_PAIR, SHOT_NONE, 0.8f, rogue, BLADE_DAGGER); }
            bodies[i] = {i % 2 ? 32.0f : -32.0f, (i / 2 - side / 2) * 4.0f, i % 2 ? 3.14f : 0.0f, false, 0.0f};
            who[i] = std::string(NAMES[classID]) + " " + TreeOf(i);
            records[who[i]].fights++;
            manaUser[i] = classID != 1 && classID != 4 && classID != 11;
            Place(i, bodies[i].x, bodies[i].y, 0.0f, bodies[i].facing, false);
        }
        Prepare();
        std::vector<double> last(side * 2, 0.0);

        for (double time = 0; time < most; time += 0.05) {
            for (Event const& e : Step(50)) {
                Record& r = records[who[e.who]];
                PlayerbotData::Spell s = {};
                const char* name = e.spell && files.GetSpell(e.spell, s) ? s.name : "";
                if (verbose && e.kind != KIND_AURA_END) {
                    static const char* const kinds[] = {"cast", "stop", "go", "throw", "land", "swing", "miss", "shoot", "hurt", "heal", "fall", "aura", "aura end", "leap", "jump"};
                    printf("%6.2f %d %-22s %-8s %-22s %s %.0f %.1f\n", time, e.who, who[e.who].c_str(), kinds[e.kind], e.other >= 0 ? who[e.other].c_str() : "", name, e.amount, e.seconds);
                }
                if (e.other >= 0 && e.other % 2 != e.who % 2 && (e.kind == KIND_SHOOT || e.kind == KIND_SWING || (e.kind == KIND_GO && (s.facing & 1)))) {
                    const Body& b = bodies[e.who], & o = bodies[e.other];
                    if (std::fabs(std::remainder(std::atan2(o.y - b.y, o.x - b.x) - b.facing, 6.2831853f)) > 1.5708f + 0.1f) {
                        backwards++;
                        back[who[e.who] + ": " + (e.kind == KIND_SWING ? "blow" : e.kind == KIND_SHOOT ? "shot" : name)]++;
                    }
                }
                jumps += e.kind == KIND_JUMP;
                hunterJumps += e.kind == KIND_JUMP && who[e.who].compare(0, 6, "Hunter") == 0;
                if (who[e.who].compare(0, 6, "Hunter") == 0 && e.other >= 0 && e.other != e.who) {
                    const float way = std::hypot(bodies[e.other].x - bodies[e.who].x, bodies[e.other].y - bodies[e.who].y);
                    bowSwings += e.kind == KIND_SWING;
                    if (e.kind == KIND_SHOOT || ((e.kind == KIND_GO || e.kind == KIND_THROW) && (s.rangeFlags & 2))) {
                        bowShots++;
                        tooNear += way < s.rangeMin[0] + 5.0f - 0.4f;       // what one walks in a step of this test
                        nearest = std::min(nearest, way);
                    }
                }
                switch (e.kind) {
                    case KIND_GO: r.casts++; r.spells[name]++; last[e.who] = time; break;
                    case KIND_CAST: last[e.who] = time + e.seconds; break;
                    case KIND_SWING: r.swings++; last[e.who] = time; break;
                    case KIND_SHOOT: r.shots++; last[e.who] = time; break;
                    case KIND_HURT: if (e.other >= 0) { records[who[e.other]].hurt += e.amount; } break;
                    case KIND_HEAL: if (e.other >= 0) { records[who[e.other]].heal += e.amount; } break;
                    case KIND_FALL: r.falls++; fallen++; break;
                    case KIND_STOP: r.kicks += e.amount == 0.0f; break;
                    case KIND_LEAP: bodies[e.who].x = e.to[0]; bodies[e.who].y = e.to[1]; bodies[e.who].jump = 0.0f; break;
                    case KIND_JUMP: bodies[e.who].jump = e.seconds; break;
                    default: break;
                }
            }
            int left[2] = {};
            for (int i = 0; i < side * 2; i++) {
                Body& b = bodies[i];
                const State state = Look(i);
                if (state.health <= 0.0f) { continue; }
                left[i % 2]++;
                const Order order = Wants(i);
                Record& r = records[who[i]];
                r.alive += 0.05;
                r.idle += time - last[i] > 4.0 && !state.helpless && !state.afraid ? 0.05 : 0.0;
                r.mana += 0.05 * state.power;
                lowest = std::min(lowest, manaUser[i] ? state.power : 1.0f);
                const std::string thought = Thought(i);
                const size_t no = thought.find("refused: ");
                if (no != std::string::npos) { r.refused[thought]++; }
                float angle = b.facing;
                bool go = false;
                // Straight there, or by the nearer end of the wall.
                auto towards = [&](float x, float y) {
                    if (!files.Sees({b.x, b.y, 2.0f}, {x, y, 2.0f})) {
                        const float end = std::fabs(b.y - 13.0f) + std::fabs(y - 13.0f) < std::fabs(b.y + 13.0f) + std::fabs(y + 13.0f) ? 13.0f : -13.0f;
                        const float side0 = b.x < 0.0f ? -4.0f : 4.0f;
                        x = files.Sees({b.x, b.y, 2.0f}, {-side0, end, 2.0f}) ? -side0 : side0;
                        y = end;
                    }
                    return std::atan2(y - b.y, x - b.x);
                };
                float ahead = 12.0f;
                if (order.who >= 0) {
                    const Body& o = bodies[order.who];
                    const float to = std::atan2(o.y - b.y, o.x - b.x), way = std::hypot(o.y - b.y, o.x - b.x);
                    const bool sees = files.Sees({b.x, b.y, 2.0f}, {o.x, o.y, 2.0f});
                    if (order.wish == WISH_REACH && (way > order.range + 1.0f || !sees)) { go = true; angle = towards(o.x, o.y); ahead = sees ? way - order.range : 4.0f; }
                    if (order.wish == WISH_FLEE && way < order.range + 3.0f) { go = true; angle = to + 3.14159f; }
                    if (order.wish == WISH_BEHIND) { go = true; angle = std::atan2(o.y - std::sin(o.facing) * 2.0f - b.y, o.x - std::cos(o.facing) * 2.0f - b.x); }
                }
                if (order.wish == WISH_STRAY) {
                    b.stray -= 0.05f;
                    if (b.stray <= 0.0f) { b.stray = 1.0f; b.facing = rand() / float(RAND_MAX) * 6.28f; }
                    go = true; angle = b.facing;
                }
                // In the air it goes on as it was.
                if (b.jump > 0.0f) {
                    b.jump -= 0.05f;
                    go = !state.stands && !state.helpless;
                    angle = b.travel;
                }
                if (go) {
                    const float step = 7.0f * state.speed * 0.05f;
                    b.travel = angle;
                    for (float turn : {0.0f, 0.6f, -0.6f, 1.2f, -1.2f, 1.6f, -1.6f}) {
                        const float x = b.x + std::cos(angle + turn) * step, y = b.y + std::sin(angle + turn) * step;
                        if (!Files::Inside(x, y) && std::fabs(x) < 45.0f && std::fabs(y) < 45.0f) { b.x = x; b.y = y; b.travel = angle + turn; break; }
                    }
                    b.facing = state.aim >= 0 && state.turns ? Turned(b.facing, std::atan2(bodies[state.aim].y - b.y, bodies[state.aim].x - b.x), 1.2f) : Turned(b.facing, b.travel, b.jump > 0.0f ? 1.2f : 0.6f);
                    r.runs += 0.05;
                } else if ((state.aim >= 0 || state.enemy >= 0) && !state.helpless) {
                    const Body& o = bodies[state.aim >= 0 ? state.aim : state.enemy];
                    b.facing = Turned(b.facing, std::atan2(o.y - b.y, o.x - b.x), state.aim >= 0 ? 0.8f : 0.45f);
                }
                float room = 0.0f;
                while (go && room < ahead && !Files::Inside(b.x + std::cos(b.travel) * room, b.y + std::sin(b.travel) * room) && std::fabs(b.x + std::cos(b.travel) * room) < 45.0f && std::fabs(b.y + std::sin(b.travel) * room) < 45.0f) { room += 0.5f; }
                if (who[i].compare(0, 6, "Hunter") == 0 && state.enemy >= 0 && !state.helpless) {
                    hunterTime += 0.05;
                    hunterStands += go ? 0.0 : 0.05;
                    hunterWay += 0.05 * std::hypot(bodies[state.enemy].x - b.x, bodies[state.enemy].y - b.y);
                }
                Place(i, b.x, b.y, 0.0f, b.facing, go, room);
            }
            length += 0.05;
            if (!left[0] || !left[1]) { finished++; break; }
        }
    }

    End();
    printf("%d fights, %d decided, %.0f s each\n%-24s %3s %6s %6s %5s %5s %6s %6s %5s %5s %5s %5s\n", fights, finished, length / fights, "", "n", "dps", "hps", "cast", "blows", "runs%", "idle%", "pow%", "stop", "fall", "live");
    printf("hunters: %d shots, %d of them from too near, the nearest from %.1f yd; %d blows by hand\n", bowShots, tooNear, nearest, bowSwings);
    printf("backwards: %d (%d jumps to turn round, %d of hunters); hunters stand %.1f yd off on average and still for %.0f%% of the time\n", backwards, jumps, hunterJumps, hunterWay / std::max(1.0, hunterTime), 100 * hunterStands / std::max(1.0, hunterTime));
    for (auto const& [what, times] : back) { printf("     %s %d\n", what.c_str(), times); }
    const int stabs = records["Rogue Combat"].spells["Backstab"];
    printf("a combat rogue with %s: %d times Backstab\n", own ? "daggers" : "swords", stabs);
    bool good = !wrong && !backwards && hunterJumps && (stabs > 0) == own && !tooNear && !(endless && (fallen || lowest < 0.5f));
    printf("%s: %d fell, least mana %.0f%%\n", endless ? "endless" : "mortal", fallen, lowest * 100);
    for (auto const& [name, r] : records) {
        const double minutes = r.alive / 60;
        const bool bad = r.idle > r.alive * 0.35 || r.hurt + r.heal < r.alive * 30 || (r.casts < minutes * 6);
        good = good && !bad;
        printf("%-24s %3d %6.0f %6.0f %5.1f %5.1f %6.0f %6.0f %5.0f %5.1f %5.2f %5.0f %s\n", name.c_str(), r.fights, r.hurt / r.alive, r.heal / r.alive, r.casts / minutes, (r.swings + r.shots) / minutes, r.runs / r.alive * 100, r.idle / r.alive * 100, r.mana / r.alive * 100, r.kicks / minutes, r.falls / double(r.fights), r.alive / r.fights, bad ? "<-- BAD" : "");
        std::vector<std::pair<int, std::string>> top;
        for (auto const& s : r.spells) { top.push_back({s.second, s.first}); }
        std::sort(top.rbegin(), top.rend());
        printf("     ");
        for (size_t i = 0; i < top.size() && i < 14; i++) { printf("%s %d, ", top[i].second.c_str(), top[i].first); }
        top.clear();
        for (auto const& s : r.refused) { top.push_back({s.second, s.first}); }
        std::sort(top.rbegin(), top.rend());
        printf("\n     not: ");
        for (size_t i = 0; i < top.size() && i < 3; i++) { printf("%s x%d | ", top[i].second.c_str(), top[i].first); }
        printf("\n");
    }
    return good ? 0 : 1;
}

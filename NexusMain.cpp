#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <vector>
#include <unordered_map>
#include <algorithm>

#include "imgui.h"
#include "imgui_internal.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_opengl2.h"
#include "wc3_mem.h"
#include "patch.h"
#include "camera.h"
#include "game_patches.h"
#include "minhook/include/MinHook.h"
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static const char* MENU_TITLE = "Nexus";
static const int   MENU_KEY   = VK_HOME;
static bool g_showWatermark = true;
static bool g_camZoomOn    = false;
static const char* TAB1_NAME = "Main";
static const char* TAB2_NAME = "Extra";
static const char* TAB3_NAME = "Config";

static bool NexusDocsRoot(char* out, size_t outSz)
{
    typedef HRESULT (WINAPI* PFN_SHGFPA)(HWND, int, HANDLE, DWORD, LPSTR);
    static PFN_SHGFPA fn = reinterpret_cast<PFN_SHGFPA>(
        GetProcAddress(LoadLibraryA("shell32.dll"), "SHGetFolderPathA"));
    char docs[MAX_PATH] = {};
    bool gotDocs = false;
    if (fn) {
        if (SUCCEEDED(fn(nullptr, 0x05 | 0x8000, nullptr, 0, docs)) && docs[0]) gotDocs = true;
    }
    if (!gotDocs) {
        char home[MAX_PATH] = {};
        if (!GetEnvironmentVariableA("USERPROFILE", home, MAX_PATH)) return false;
        std::snprintf(docs, sizeof(docs), "%s\\Documents", home);
    }
    std::snprintf(out, outSz, "%s\\NexusWC3", docs);
    CreateDirectoryA(out, nullptr);
    return GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES;
}

static bool NexusSubdir(const char* leaf, char* out, size_t outSz)
{
    char base[MAX_PATH];
    if (!NexusDocsRoot(base, sizeof(base))) return false;
    std::snprintf(out, outSz, "%s\\%s", base, leaf);
    CreateDirectoryA(out, nullptr);
    return GetFileAttributesA(out) != INVALID_FILE_ATTRIBUTES;
}

static char g_logPath[MAX_PATH] = "";

void Log(const char* fmt, ...)
{
    if (!g_logPath[0]) return;
    FILE* f = std::fopen(g_logPath, "a");
    if (!f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(f, "[%02d:%02d:%02d] ", t.wHour, t.wMinute, t.wSecond);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(f, fmt, args);
    va_end(args);
    std::fputc('\n', f);
    std::fclose(f);
}

uint32_t g_gameBase = 0;

bool ReadMem(uint32_t addr, void* out, SIZE_T size)
{
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(addr)),
                             out, size, &got) && got == size;
}

static const uint32_t GAME_WORLD_GLOBAL   = 0xAB65F4;
uint32_t  g_matchId        = 0;
static ULONGLONG g_worldUpSince   = 0;

static bool GameMenuVisible()
{
    uint32_t ui = 0, controller = 0, frame = 0, vtable = 0;
    uint8_t flags = 0;
    return g_gameBase && ReadMem(g_gameBase + 0xAB4F80, &ui, sizeof(ui)) && ui &&
           ReadMem(ui + 0x228, &controller, sizeof(controller)) && controller &&
           ReadMem(controller, &vtable, sizeof(vtable)) && vtable == g_gameBase + 0x93D854 &&
           ReadMem(controller + 0x10, &frame, sizeof(frame)) && frame &&
           ReadMem(frame, &vtable, sizeof(vtable)) && vtable == g_gameBase + 0x96DEB4 &&
           ReadMem(frame + 0xB0, &flags, sizeof(flags)) && (flags & 3) == 0;
}

static void UpdateMatchState()
{
    uint32_t world = 0;
    ReadMem(g_gameBase + GAME_WORLD_GLOBAL, &world, sizeof(world));
    if (world != g_matchId) {
        Log(world ? "match started (world %08X)" : "match ended (world %08X)", world ? world : g_matchId);
        g_worldUpSince = world ? GetTickCount64() : 0;
        if (world) EnableFeature(g_featBypassAH);
    }
    g_matchId = world;
}

static bool MatchReady()
{
    return g_matchId && GetTickCount64() - g_worldUpSince >= 2000;
}

enum EspCategory { ESP_HERO = 0, ESP_UNIT, ESP_BUILDING, ESP_CREEP, ESP_ALLY, ESP_CAT_COUNT };


static bool  g_espOn        = false;
static bool  g_espBoxes     = false;
static bool  g_espMineWorkers = false;
static bool  g_espShow[ESP_CAT_COUNT] = { true, true, true, false, false };
static bool  g_espNames       = false;
static bool  g_heroArrows     = false;
static bool  g_playerColors   = false;
static float g_espTextSize    = 20.0f;
enum HpBarOrient { HPBAR_VERTICAL = 0, HPBAR_HORIZONTAL };
static bool  g_hpBarsOn      = false;
static bool  g_hpBarsUserWant = false;
static bool  g_manaBars = false;
static int   g_hpBarOrient   = HPBAR_HORIZONTAL;
static int   g_hpBarSide     = 0;
static const int MAX_PLAYERS = 12;
static bool  g_espInView   = false;
struct EspBoxTuning { float x, y, height; };
enum { BOX_GROUND, BOX_CREEP_GROUND, BOX_CREEP_AIR, BOX_HERO, BOX_BUILDING, BOX_AIR, BOX_TUNE_COUNT };
static const EspBoxTuning ESP_BOX_PRESETS[BOX_TUNE_COUNT] = {
    {-0.30f, -0.30f, 1.80f},
    { 0.00f,  0.00f, 2.50f},
    { 0.00f,  0.00f, 2.50f},
    { 0.00f,  0.20f, 2.50f},
    { 0.00f, -0.10f, 1.50f},
    { 0.00f,  0.00f, 1.00f},
};
static EspBoxTuning g_boxTuning[BOX_TUNE_COUNT] = {
    ESP_BOX_PRESETS[0], ESP_BOX_PRESETS[1], ESP_BOX_PRESETS[2],
    ESP_BOX_PRESETS[3], ESP_BOX_PRESETS[4], ESP_BOX_PRESETS[5]
};
static float g_espGlobalX = 0.0f, g_espGlobalY = 0.0f;
static ImFont* g_fontSmall = nullptr;
static const char* const ESP_CAT_NAMES[ESP_CAT_COUNT] = { "Enemy heroes", "Enemy units", "Enemy buildings", "Creeps", "Allies" };
static const char* g_espNote  = nullptr;   

static bool EspShowCat(int c) { return g_espShow[c]; }

struct EspFilterStats { int walked, dead, mine, noHp, toggledOff, allies; };
static EspFilterStats g_espFilter = {};

struct EnemyUnit {
    uint32_t handle;
    uint32_t hpObject;
    uint32_t typeId;
    int      owner;
    int      category;
    int      kind;
    float    scale;
    float    x, y, z;
    float    prevX, prevY, prevZ;
    double   lastMoveMs;
    float    moveIntervalMs;
    bool     flying;
    bool     visible;
    bool     miningGold;
    bool     insideMine;
    bool     live;
    float    hp, maxHp, mana, maxMana;
    uint32_t construction;
    int      buildPct;
    char     name[64];
    char     playerName[64];
    int      playerColor;
};

static constexpr uint32_t RC(const char (&s)[5])
{
    return (static_cast<uint32_t>(static_cast<uint8_t>(s[0])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 8)  |
            static_cast<uint32_t>(static_cast<uint8_t>(s[3]));
}




static bool ReadGameUnitName(uint32_t rawcode, char* out, int outSize)
{
    if (!g_gameBase || !g_matchId || outSize <= 0) return false;
    const uint32_t fnAddr = g_gameBase + 0x32dbe0;
    if (!w3mem::Readable(fnAddr, 1)) return false;

    typedef const char* (__fastcall *GetObjectNameFn)(uint32_t id, uint32_t index);
    auto fn = reinterpret_cast<GetObjectNameFn>(fnAddr);
    const char* name = fn(rawcode, 0);
    if (!name) return false;
    const uint32_t nameAddr = reinterpret_cast<uint32_t>(name);
    if (!w3mem::Readable(nameAddr, 1) || *name == '\0') return false;
    if (std::strcmp(name, "Default string") == 0) return false;
    auto isHex = [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    };
    int i = 0, o = 0;
    for (; o < outSize - 1; ++i) {
        if ((nameAddr + i) % 0x1000 == 0 && !w3mem::Readable(nameAddr + i, 1)) break;
        const char c = name[i];
        if (c == '\0') break;
        if (c == '|' && w3mem::Readable(nameAddr + i + 1, 1)) {
            const char tag = name[i + 1];
            if ((tag == 'c' || tag == 'C')
                && w3mem::Readable(nameAddr + i + 9, 1)
                && isHex(name[i+2]) && isHex(name[i+3]) && isHex(name[i+4]) && isHex(name[i+5])
                && isHex(name[i+6]) && isHex(name[i+7]) && isHex(name[i+8]) && isHex(name[i+9])) {
                i += 9;
                continue;
            }
            if (tag == 'r' || tag == 'R') { i += 1; continue; }
            if (tag == 'n' || tag == 'N') { out[o++] = ' '; i += 1; continue; }
        }
        out[o++] = c;
    }
    out[o] = '\0';
    return o > 0;
}

static uint32_t ConstructionComponent(uint32_t unit)
{
    if (!g_gameBase || !unit || !w3mem::Readable(unit, 4)) return 0;
    const uint32_t fnAddr = g_gameBase + 0x787d0;
    if (!w3mem::Readable(fnAddr, 1)) return 0;

    typedef void* (__fastcall *ComponentLookupFn)(
        void* thisPtr, int,
        uint32_t tag, int withHierarchy, int useCached, int flagA, int flagB);
    auto fn = reinterpret_cast<ComponentLookupFn>(fnAddr);
    void* comp = fn(reinterpret_cast<void*>(unit), 0,
                    0x41426e50, 0, 0, 1, 1);
    return reinterpret_cast<uint32_t>(comp);
}

static int ConstructionProgressPct(uint32_t component)
{
    uint32_t vtable = 0;
    if (!component || !ReadMem(component, &vtable, sizeof(vtable)) ||
        vtable != g_gameBase + 0x87A4DC) return -1;

    using ProgressFn = float* (__thiscall *)(void*, float*);
    auto getProgress = reinterpret_cast<ProgressFn>(g_gameBase + 0x23930);
    float fraction = 0.0f;
    getProgress(reinterpret_cast<void*>(component), &fraction);
    if (!std::isfinite(fraction)) return -1;
    return static_cast<int>(std::clamp(fraction, 0.0f, 1.0f) * 100.0f);
}

static void DescribeUnitType(uint32_t typeId, char (&name)[64], float& scale)
{
    scale = 1.0f;
    if (ReadGameUnitName(typeId, name, sizeof(name))) return;

    for (int i = 0; i < 4; ++i) {
        const char c = static_cast<char>((typeId >> (24 - 8 * i)) & 0xFF);
        name[i] = (c >= 0x20 && c < 0x7F) ? c : '?';
    }
    name[4] = '\0';
}

static float g_espColors[ESP_CAT_COUNT][4] = {
    { 1.00f, 0.80f, 0.15f, 0.95f },
    { 1.00f, 0.24f, 0.24f, 0.90f },
    { 1.00f, 0.55f, 0.10f, 0.90f },
    { 0.55f, 0.90f, 0.30f, 0.90f },
    { 0.25f, 0.75f, 1.00f, 0.95f },
};
static const float ESP_BOX_LINE     = 2.2f;
static const float ESP_OUTLINE      = 2.2f;
static const ImU32 ESP_OUTLINE_COL  = IM_COL32(0, 0, 0, 220);
static ImFont* g_fontEsp = nullptr;

static const float ESP_UNIT_HEIGHT     = 120.0f;
static const float ESP_BUILDING_SCALE  = 2.0f;
static const float ESP_HERO_SCALE      = 1.20f;
static const uint32_t ESP_SMALL_BUILDINGS[] = {
    RC("hhou"), RC("otrb"), RC("uzig"), RC("uzg1"), RC("uzg2"), RC("emow"),
};
static bool IsSmallBuilding(uint32_t typeId)
{
    for (uint32_t id : ESP_SMALL_BUILDINGS)
        if (id == typeId) return true;
    return false;
}

struct EspCamera {
    float view[16];
    bool  ok;
};
static EspCamera g_cam = {};

struct GoldMine {
    uint32_t handle;
    float x, y, z;
    int workers;
};
static std::vector<GoldMine> g_goldMines;
static std::vector<EnemyUnit> g_enemies;
static bool HasEspTargets()
{
    return !g_enemies.empty() || (g_espMineWorkers && !g_goldMines.empty());
}

static double g_espFrameMs = 0.0;
static double EspNowMs()
{
    static LARGE_INTEGER frequency = {};
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    LARGE_INTEGER counter = {};
    QueryPerformanceCounter(&counter);
    return frequency.QuadPart ? 1000.0 * static_cast<double>(counter.QuadPart) /
                                static_cast<double>(frequency.QuadPart) : 0.0;
}
static ULONGLONG g_nextEspRefresh = 0;
static ULONGLONG g_nextEspHpRefresh = 0;
static const ULONGLONG ESP_HP_INTERVAL_MS = 33;



static uint32_t g_espStoppedMatch = 0;
static int      g_espLastCount    = 0;

static void ClearEsp()
{
    g_enemies.clear();
    g_goldMines.clear();
    g_cam.ok = false;
    g_espLastCount = 0;
    g_nextEspHpRefresh = 0;
}

static bool IsBuildingCode(uint32_t id)
{
    static const uint32_t BUILDINGS[] = {
        RC("htow"), RC("hkee"), RC("hcas"), RC("hhou"), RC("halt"), RC("hbar"),
        RC("hbla"), RC("hlum"), RC("harm"), RC("hars"), RC("hgra"), RC("hvlt"),
        RC("hwtw"), RC("hgtw"), RC("hctw"), RC("hatw"),
        RC("ogre"), RC("ostr"), RC("ofrt"), RC("otrb"), RC("oalt"), RC("obar"),
        RC("ofor"), RC("owtw"), RC("osld"), RC("obea"), RC("otto"), RC("ovln"),
        RC("unpl"), RC("unp1"), RC("unp2"), RC("uzig"), RC("uzg1"), RC("uzg2"),
        RC("ugol"), RC("uaod"), RC("usep"), RC("ugrv"), RC("utod"), RC("uslh"),
        RC("utom"), RC("ubon"), RC("usap"),
        RC("etol"), RC("etoa"), RC("etoe"), RC("eate"), RC("emow"), RC("eaom"),
        RC("eaoe"), RC("eaow"), RC("edob"), RC("etrp"), RC("eden"), RC("egol"),
        RC("edos"),
    };
    for (uint32_t b : BUILDINGS) if (b == id) return true;
    return false;
}

static int CategoriseUnit(uint32_t typeId, int ownerSlot)
{
    if (ownerSlot >= 12 && ownerSlot <= 15) return ESP_CREEP;
    const char c0 = static_cast<char>((typeId >> 24) & 0xFF);
    if (c0 >= 'A' && c0 <= 'Z') return ESP_HERO;
    if (IsBuildingCode(typeId)) return ESP_BUILDING;
    return ESP_UNIT;
}


static bool ReadFlyingUnit(uint32_t unit, bool& flying)
{
    uint32_t typeFlags = 0;
    if (!unit || !ReadMem(unit + 0x1FC, &typeFlags, sizeof(typeFlags))) return false;
    flying = (typeFlags & 0x2u) != 0;
    return true;
}

static void StopEspForMatch(const char* why)
{
    if (g_espStoppedMatch != g_matchId) {
        g_espStoppedMatch = g_matchId;
        Log("ESP: %s - stopped until the next match", why);
    }
    ClearEsp();
}

static bool IsWorkerCode(uint32_t id)
{
    return id == RC("hpea") || id == RC("opeo") || id == RC("ewsp") || id == RC("uaco");
}

static bool IsGoldMineCode(uint32_t id)
{
    return id == RC("ngol") || id == RC("egol") || id == RC("ugol");
}

static void CollectGoldMiners(const std::vector<w3mem::UnitRef>& refs, int me, uint32_t allyMask,
                             std::unordered_map<uint32_t, uint32_t>& assignments)
{
    std::vector<uint32_t> cargo;
    for (const auto& r : refs) {
        if (r.dead || !IsGoldMineCode(r.typeId) || (r.maxHp > 0 && r.hp <= 0)) continue;
        g_goldMines.push_back({r.unit, r.x, r.y, r.z, 0});
        if (r.typeId == RC("egol")) {
            w3mem::ReadEntangledWorkers(r.unit, cargo);
            for (uint32_t worker : cargo) assignments[worker] = r.unit;
        }
    }
    if (g_goldMines.empty()) return;

    for (const auto& r : refs) {
        if (r.dead || r.hp <= 0 || !IsWorkerCode(r.typeId) || r.owner < 0 || r.owner >= MAX_PLAYERS) continue;
        if (!g_espMineWorkers) {
            const bool ally = (allyMask & (1u << r.owner)) != 0;
            if (r.owner == me || !EspShowCat(ally ? ESP_ALLY : ESP_UNIT)) continue;
        }
        const auto loaded = assignments.find(r.unit);
        const uint32_t target = loaded != assignments.end() ? loaded->second : w3mem::GoldHarvestTarget(r.unit);
        if (!target) continue;
        for (auto& mine : g_goldMines) {
            if (mine.handle != target) continue;
            assignments[r.unit] = target;
            ++mine.workers;
            break;
        }
    }
    g_goldMines.erase(std::remove_if(g_goldMines.begin(), g_goldMines.end(),
        [](const GoldMine& m) { return !m.workers; }), g_goldMines.end());
}

static void RefreshEnemyList()
{
    g_goldMines.clear();
    const int me = w3mem::LocalSlot();
    if (me < 0) { g_enemies.clear(); return; }

    std::vector<w3mem::UnitRef> refs;
    if (!w3mem::EnumerateUnits(refs)) { g_enemies.clear(); return; }

    uint32_t allyMask = 0;
    w3mem::AllianceMask(me, 0, allyMask);
    std::unordered_map<uint32_t, uint32_t> assignments;
    if (g_espMineWorkers || (g_espBoxes && (EspShowCat(ESP_UNIT) || EspShowCat(ESP_ALLY))))
        CollectGoldMiners(refs, me, allyMask, assignments);
    w3mem::Vision vision{};
    const bool fogOk = w3mem::ReadVision(me, vision);

    std::vector<EnemyUnit> found;
    found.reserve(refs.size());
    struct PlayerInfo { bool read; int color; char name[64]; };
    PlayerInfo players[16] = {};
    struct TypeInfo { uint32_t typeId; char name[64]; float scale; };
    std::vector<TypeInfo> types;
    int playerUnits = 0;
    int nDead = 0, nMine = 0, nNoHp = 0, nHiddenCat = 0, nAllies = 0;
    for (const auto& r : refs) {
        if (r.dead) { ++nDead; continue; }
        if (r.owner == me) { ++nMine; continue; }
        if (r.hp <= 0.0f) { ++nNoHp; continue; }
        if (r.hpObject == 0 && r.maxHp == 0) { ++nNoHp; continue; }

        EnemyUnit e{};
        e.handle   = r.unit;
        e.hpObject = r.hpObject;
        e.typeId   = r.typeId;
        e.owner    = r.owner;
        e.kind     = CategoriseUnit(r.typeId, r.owner);
        if (r.typeId == RC("ngol")) continue;
        const bool ally = r.owner < MAX_PLAYERS && ((allyMask >> r.owner) & 1u);
        e.category = ally ? ESP_ALLY : e.kind;
        if (r.owner < MAX_PLAYERS) ++playerUnits;  
        if (ally) ++nAllies;
        if (!EspShowCat(e.category)) { ++nHiddenCat; continue; }

        e.miningGold = IsWorkerCode(e.typeId) && assignments.count(r.unit) != 0;
        e.x = r.x; e.y = r.y; e.z = r.z;
        e.prevX = e.x; e.prevY = e.y; e.prevZ = e.z;
        e.moveIntervalMs = 16.7f;
        for (const auto& old : g_enemies) {
            if (old.handle != e.handle) continue;
            e.prevX = old.prevX; e.prevY = old.prevY; e.prevZ = old.prevZ;
            e.lastMoveMs = old.lastMoveMs;
            e.moveIntervalMs = old.moveIntervalMs;
            e.mana = old.mana; e.maxMana = old.maxMana;
            break;
        }
        if (!ReadFlyingUnit(e.handle, e.flying)) continue;
        e.visible = w3mem::UnitVisible(vision, r.unit, r.x, r.y);
        e.live    = true;
        e.hp      = r.hp;
        e.maxHp   = r.maxHp;
        e.construction = 0;
        e.buildPct = -1;
        e.playerColor = -1;
        if (g_playerColors && e.owner >= 0 && e.owner < 16) {
            PlayerInfo& info = players[e.owner];
            if (!info.read) {
                info.read = true;
                info.color = -1;
                const uint32_t player = w3mem::PlayerObject(e.owner);
                uint32_t color = 0, nameObject = 0, namePtr = 0;
                if (player && ReadMem(player + 0x264, &color, 4) && color < 12) info.color = static_cast<int>(color);
                if (player && ReadMem(player + 0x2c, &nameObject, 4) && nameObject &&
                    ReadMem(nameObject + 0x1c, &namePtr, 4) && namePtr) {
                    for (size_t j = 0; j + 1 < sizeof(info.name); ++j) {
                        if (!ReadMem(namePtr + static_cast<uint32_t>(j), &info.name[j], 1) || !info.name[j]) break;
                    }
                }
                if (!info.name[0] && e.owner < MAX_PLAYERS) std::snprintf(info.name, sizeof(info.name), "Player %d", e.owner + 1);
            }
            e.playerColor = info.color;
            std::memcpy(e.playerName, info.name, sizeof(e.playerName));
        }
        e.scale = 1.0f;
        if (g_espNames) {
            size_t i = 0;
            while (i < types.size() && types[i].typeId != e.typeId) ++i;
            if (i == types.size()) {
                TypeInfo info{};
                info.typeId = e.typeId;
                DescribeUnitType(e.typeId, info.name, info.scale);
                types.push_back(info);
            }
            std::memcpy(e.name, types[i].name, sizeof(e.name));
            e.scale = types[i].scale;
        }
        if (e.kind == ESP_BUILDING) {
            e.construction = ConstructionComponent(e.handle);
            e.buildPct = ConstructionProgressPct(e.construction);
        }
        found.push_back(e);
    }
    g_espFilter = { static_cast<int>(refs.size()), nDead, nMine, nNoHp, nHiddenCat, nAllies };

    static uint32_t walkLogged = 0;
    if (walkLogged != g_matchId) {
        walkLogged = g_matchId;
        const w3mem::WalkStats& w = w3mem::LastWalk();
        Log("ESP walk: M=%08X counts %u/%u (skipped %d), in use %d, '+w3u' %d, unit vtable %d, HP %d -> %d units (%d drawn)",
            w.manager, w.normCount, w.hiCount, w.skippedTables, w.inUse, w.w3u, w.unitVt, w.withHp,
            static_cast<int>(refs.size()), static_cast<int>(found.size()));
        Log("ESP vision: ally mask %04X, fog grid %s", allyMask, fogOk ? "ok" : "NOT readable");
    }

    if (g_espLastCount >= 3 && playerUnits == 0 && (!g_espMineWorkers || g_goldMines.empty())) {
        StopEspForMatch("all enemy units vanished");
        return;
    }
    g_espLastCount = playerUnits;
    g_enemies.swap(found);
}

static void TrackEnemyPositions(bool updateHp, double nowMs)
{
    int valid = 0;
    for (auto& e : g_enemies) {
        e.live = false;
        if (!e.handle || !w3mem::Readable(e.handle, 0x290)) continue;
        const uint8_t* unit = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(e.handle));
        uint32_t vtable = 0, flags = 0, rawOwner = 0;
        float x = 0.0f, y = 0.0f, z = 0.0f;
        std::memcpy(&vtable, unit, sizeof(vtable));
        if (vtable != g_gameBase + 0x931934) continue;
        std::memcpy(&rawOwner, unit + 0x24, sizeof(rawOwner));
        std::memcpy(&flags, unit + 0x5c, sizeof(flags));
        std::memcpy(&x, unit + 0x284, sizeof(x));
        std::memcpy(&y, unit + 0x288, sizeof(y));
        std::memcpy(&z, unit + 0x28C, sizeof(z));
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
            (x == 0.0f && y == 0.0f)) continue;
        if (x != e.x || y != e.y || z != e.z) {
            e.prevX = e.x; e.prevY = e.y; e.prevZ = e.z;
            if (e.lastMoveMs > 0.0 && nowMs > e.lastMoveMs) {
                const float dt = static_cast<float>(nowMs - e.lastMoveMs);
                if (dt >= 8.0f && dt <= 40.0f) e.moveIntervalMs = dt;
            }
            e.lastMoveMs = nowMs;
        }
        e.x = x; e.y = y; e.z = z;
        uint32_t typeFlags = 0;
        std::memcpy(&typeFlags, unit + 0x1FC, sizeof(typeFlags));
        e.flying = (typeFlags & 0x2u) != 0;
        e.insideMine = e.miningGold && (unit[0x20] & 1u);
        ++valid;
        if ((flags & 0x100u) || (rawOwner & 0x80000000u)) continue;
        if (updateHp && g_hpBarsOn && e.hpObject && w3mem::Readable(e.hpObject + 0x78, 16)) {
            float hp = 0.0f, maxHp = 0.0f;
            uint8_t hpState[16] = {};
            if (!ReadMem(e.hpObject + 0x78, hpState, sizeof(hpState))) continue;
            std::memcpy(&hp, hpState, sizeof(hp));
            std::memcpy(&maxHp, hpState + 12, sizeof(maxHp));
            if (!std::isfinite(hp) || hp <= 0.0f) continue;
            e.hp = hp;
            if (maxHp > 0.0f) e.maxHp = maxHp;
        } else if (updateHp && g_hpBarsOn) continue;
        if (updateHp && g_manaBars && g_espOn) {
            typedef float* (__fastcall *UnitStateFn)(void*, int, float*, int);
            const uint32_t fnAddr = g_gameBase + 0x27AE90;
            if (w3mem::Readable(fnAddr, 1)) {
                auto fn = reinterpret_cast<UnitStateFn>(fnAddr);
                float current = 0.0f, maximum = 0.0f;
                fn(reinterpret_cast<void*>(e.handle), 0, &maximum, 3);
                if (std::isfinite(maximum) && maximum > 0.0f) {
                    fn(reinterpret_cast<void*>(e.handle), 0, &current, 2);
                    if (std::isfinite(current)) { e.mana = current; e.maxMana = maximum; }
                    else e.maxMana = 0.0f;
                } else e.maxMana = 0.0f;
            } else e.maxMana = 0.0f;
        }
        e.live = true;
    }
    if (g_enemies.size() >= 3 && valid == 0) StopEspForMatch("all tracked units vanished");
}


struct GameProjection {
    float m[16]; GLint vp[4]; int draws;
    float viewPre[16], viewPost[16];
    bool  hasPre, hasPost, postSeen;
};
struct ViewVote { GLint vp[4]; int n; };
static GameProjection g_projCands[8];
static ViewVote       g_projVotes[8][4];
static int            g_projCandCount   = 0;
static int            g_projCur         = -1;
static GLenum         g_glMatrixMode    = 0x1700; 
static GLint          g_glViewport[4]   = {};
static bool           g_glViewportKnown = false;
static GameProjection g_proj            = {};
static uint32_t       g_projMatch       = 0;
static GameProjection g_projPending     = {};
static int            g_projPendingRun  = 0;
static int            g_espWinW = 0, g_espWinH = 0;

static const GLenum GL_PROJECTION_MODE = 0x1701;
static const GLenum GL_MODELVIEW_MODE  = 0x1700;
static float          g_lastMv[16]     = {};
static bool           g_lastMvOk       = false;
static bool           g_mvIdentity     = false;

static bool IsRigid(const float* m)
{
    if (std::fabs(m[3]) > 1e-4f || std::fabs(m[7]) > 1e-4f || std::fabs(m[11]) > 1e-4f) return false;
    if (std::fabs(m[15] - 1.0f) > 1e-4f) return false;
    for (int a = 0; a < 3; ++a)
        for (int b = a; b < 3; ++b) {
            const float d = m[a * 4] * m[b * 4] + m[a * 4 + 1] * m[b * 4 + 1] + m[a * 4 + 2] * m[b * 4 + 2];
            if (std::fabs(d - (a == b ? 1.0f : 0.0f)) > 0.02f) return false;
        }
    return true;
}

static float ProjFar(const float* m)
{
    const float d = m[10] + 1.0f;
    return std::fabs(d) < 1e-6f ? 1e9f : std::fabs(m[14] / d);
}

static bool SameLens(const float* a, const float* b)
{
    static const int IDX[4] = { 0, 5, 8, 9 };
    for (int i : IDX) {
        const float tol = 1e-3f + 5e-3f * std::fabs(b[i]);
        if (std::fabs(a[i] - b[i]) > tol) return false;
    }
    return true;
}

static bool SameView(const GameProjection& a, const GameProjection& b)
{
    return SameLens(a.m, b.m) && a.vp[0] == b.vp[0] && a.vp[1] == b.vp[1] && a.vp[2] == b.vp[2] && a.vp[3] == b.vp[3];
}

static float ViewArea(const GameProjection& p) { return static_cast<float>(p.vp[2]) * static_cast<float>(p.vp[3]); }

static void KnowViewport()
{
    if (!g_glViewportKnown) { glGetIntegerv(GL_VIEWPORT, g_glViewport); g_glViewportKnown = true; }
}

static void OfferProjection(const float* m)
{
    const bool persp = std::fabs(m[15]) < 1e-5f && std::fabs(std::fabs(m[11]) - 1.0f) < 1e-3f &&
                       std::fabs(m[0]) > 1e-3f && std::fabs(m[5]) > 1e-3f;
    if (!persp) {
        if (g_glMatrixMode == GL_PROJECTION_MODE) g_projCur = -1;
        return;
    }
    if (g_projCandCount >= 8) { g_projCur = -1; return; }
    const int i = g_projCandCount++;
    GameProjection& c = g_projCands[i];
    std::memcpy(c.m, m, sizeof(c.m));
    KnowViewport();
    std::memcpy(c.vp, g_glViewport, sizeof(c.vp));
    c.draws = 0;
    c.hasPre = g_lastMvOk;
    if (c.hasPre) std::memcpy(c.viewPre, g_lastMv, sizeof(c.viewPre));
    c.hasPost = c.postSeen = false;
    for (ViewVote& v : g_projVotes[i]) v.n = 0;
    g_projCur = i;
}

static void NoteModelview(const float* m)
{
    g_lastMvOk = IsRigid(m);
    if (g_lastMvOk) std::memcpy(g_lastMv, m, sizeof(g_lastMv));
    if (g_projCur < 0) return;
    GameProjection& c = g_projCands[g_projCur];
    if (c.postSeen) return;
    c.postSeen = true;
    c.hasPost  = g_lastMvOk;
    if (c.hasPost) std::memcpy(c.viewPost, m, sizeof(c.viewPost));
}

static void NoteDraw()
{
    if (g_projCur < 0) return;
    KnowViewport();
    ++g_projCands[g_projCur].draws;
    ViewVote* votes = g_projVotes[g_projCur];
    for (int k = 0; k < 4; ++k) {
        if (votes[k].n && std::memcmp(votes[k].vp, g_glViewport, sizeof(g_glViewport)) == 0) { ++votes[k].n; return; }
        if (!votes[k].n) { std::memcpy(votes[k].vp, g_glViewport, sizeof(g_glViewport)); votes[k].n = 1; return; }
    }
}

typedef void (APIENTRY* GLMatFFn)(const GLfloat*);
typedef void (APIENTRY* GLMatDFn)(const GLdouble*);
typedef void (APIENTRY* GLFrustumFn)(GLdouble, GLdouble, GLdouble, GLdouble, GLdouble, GLdouble);
typedef void (APIENTRY* GLEnumFn)(GLenum);
typedef void (APIENTRY* GLVoidFn)();
typedef void (APIENTRY* GLViewportFn)(GLint, GLint, GLsizei, GLsizei);
typedef void (APIENTRY* GLDrawElementsFn)(GLenum, GLsizei, GLenum, const void*);
typedef void (APIENTRY* GLDrawRangeElementsFn)(GLenum, GLuint, GLuint, GLsizei, GLenum, const void*);
typedef void (APIENTRY* GLDrawArraysFn)(GLenum, GLint, GLsizei);
typedef void (APIENTRY* GLCallListFn)(GLuint);
static GLMatFFn              g_origLoadMatrixf       = nullptr;
static GLMatFFn              g_origMultMatrixf       = nullptr;
static GLMatDFn              g_origLoadMatrixd       = nullptr;
static GLMatDFn              g_origMultMatrixd       = nullptr;
static GLFrustumFn           g_origFrustum           = nullptr;
static GLFrustumFn           g_origOrtho             = nullptr;
static GLEnumFn              g_origMatrixMode        = nullptr;
static GLVoidFn              g_origLoadIdentity      = nullptr;
static GLViewportFn          g_origViewport          = nullptr;
static GLDrawElementsFn      g_origDrawElements      = nullptr;
static GLDrawRangeElementsFn g_origDrawRangeElements = nullptr;
static GLDrawArraysFn        g_origDrawArrays        = nullptr;
static GLEnumFn              g_origBegin             = nullptr;
static GLCallListFn          g_origCallList          = nullptr;

static void OfferProjectionD(const GLdouble* m)
{
    float f[16];
    for (int i = 0; i < 16; ++i) f[i] = static_cast<float>(m[i]);
    OfferProjection(f);
}
static void NoteModelviewD(const GLdouble* m)
{
    float f[16];
    for (int i = 0; i < 16; ++i) f[i] = static_cast<float>(m[i]);
    NoteModelview(f);
}
static void APIENTRY HookLoadMatrixf(const GLfloat* m)
{
    if (m) {
        OfferProjection(m);
        if (g_glMatrixMode == GL_MODELVIEW_MODE) NoteModelview(m);
    }
    if (g_glMatrixMode == GL_MODELVIEW_MODE) g_mvIdentity = false;
    g_origLoadMatrixf(m);
}
static void APIENTRY HookMultMatrixf(const GLfloat* m)
{
    if (m) {
        OfferProjection(m);
        if (g_glMatrixMode == GL_MODELVIEW_MODE && g_mvIdentity) NoteModelview(m);
    }
    if (g_glMatrixMode == GL_MODELVIEW_MODE) g_mvIdentity = false;
    g_origMultMatrixf(m);
}
static void APIENTRY HookLoadMatrixd(const GLdouble* m)
{
    if (m) {
        OfferProjectionD(m);
        if (g_glMatrixMode == GL_MODELVIEW_MODE) NoteModelviewD(m);
    }
    if (g_glMatrixMode == GL_MODELVIEW_MODE) g_mvIdentity = false;
    g_origLoadMatrixd(m);
}
static void APIENTRY HookMultMatrixd(const GLdouble* m)
{
    if (m) {
        OfferProjectionD(m);
        if (g_glMatrixMode == GL_MODELVIEW_MODE && g_mvIdentity) NoteModelviewD(m);
    }
    if (g_glMatrixMode == GL_MODELVIEW_MODE) g_mvIdentity = false;
    g_origMultMatrixd(m);
}
static void APIENTRY HookFrustum(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    if (r != l && t != b && f != n) {
        float m[16] = {};
        m[0]  = static_cast<float>(2.0 * n / (r - l));
        m[5]  = static_cast<float>(2.0 * n / (t - b));
        m[8]  = static_cast<float>((r + l) / (r - l));
        m[9]  = static_cast<float>((t + b) / (t - b));
        m[10] = static_cast<float>(-(f + n) / (f - n));
        m[11] = -1.0f;
        m[14] = static_cast<float>(-2.0 * f * n / (f - n));
        OfferProjection(m);
    }
    g_origFrustum(l, r, b, t, n, f);
}
static void APIENTRY HookOrtho(GLdouble l, GLdouble r, GLdouble b, GLdouble t, GLdouble n, GLdouble f)
{
    if (g_glMatrixMode == GL_PROJECTION_MODE) g_projCur = -1;
    g_origOrtho(l, r, b, t, n, f);
}
static void APIENTRY HookMatrixMode(GLenum mode) { g_glMatrixMode = mode; g_origMatrixMode(mode); }
static void APIENTRY HookLoadIdentity()
{
    if (g_glMatrixMode == GL_PROJECTION_MODE) g_projCur = -1;
    if (g_glMatrixMode == GL_MODELVIEW_MODE)  g_mvIdentity = true;
    g_origLoadIdentity();
}
static void APIENTRY HookViewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    g_glViewport[0] = x; g_glViewport[1] = y; g_glViewport[2] = w; g_glViewport[3] = h;
    g_glViewportKnown = true;
    g_origViewport(x, y, w, h);
}
static void APIENTRY HookDrawElements(GLenum mode, GLsizei count, GLenum type, const void* idx)
{
    NoteDraw();
    g_origDrawElements(mode, count, type, idx);
}
static void APIENTRY HookDrawRangeElements(GLenum mode, GLuint s, GLuint e, GLsizei count, GLenum type, const void* idx)
{
    NoteDraw();
    g_origDrawRangeElements(mode, s, e, count, type, idx);
}
static void APIENTRY HookDrawArrays(GLenum mode, GLint first, GLsizei count) { NoteDraw(); g_origDrawArrays(mode, first, count); }
static void APIENTRY HookBegin(GLenum mode)     { NoteDraw(); g_origBegin(mode); }
static void APIENTRY HookCallList(GLuint list)  { NoteDraw(); g_origCallList(list); }

static void CommitProjectionFrame()
{
    const int n = g_projCandCount;
    g_projCandCount = 0;
    g_projCur = -1;
    if (!n || !g_matchId) return;

    for (int i = 0; i < n; ++i) {
        const ViewVote* votes = g_projVotes[i];
        int bestVote = -1;
        for (int k = 0; k < 4; ++k)
            if (votes[k].n && (bestVote < 0 || votes[k].n > votes[bestVote].n)) bestVote = k;
        if (bestVote >= 0) std::memcpy(g_projCands[i].vp, votes[bestVote].vp, sizeof(g_projCands[i].vp));
    }

    const float minArea = (g_espWinW > 0 && g_espWinH > 0)
                              ? 0.3f * static_cast<float>(g_espWinW) * static_cast<float>(g_espWinH) : 0.0f;
    bool anyFar = false, anyDraws = false;
    for (int i = 0; i < n; ++i) {
        if (ViewArea(g_projCands[i]) < minArea) continue;
        anyFar   = anyFar   || ProjFar(g_projCands[i].m) >= 1500.0f;
        anyDraws = anyDraws || g_projCands[i].draws > 0;
    }
    int best = -1;
    for (int i = 0; i < n; ++i) {
        const GameProjection& c = g_projCands[i];
        if (ViewArea(c) < minArea) continue;
        if (anyFar && ProjFar(c.m) < 1500.0f) continue;
        if (best < 0) { best = i; continue; }
        const GameProjection& b = g_projCands[best];
        if (anyDraws) { if (c.draws > b.draws) best = i; continue; }
        if (std::fabs(c.m[5]) < std::fabs(b.m[5])) best = i;
    }
    if (best < 0) return;
    const GameProjection& pick = g_projCands[best];

    if (g_projMatch == g_matchId) {
        if (SameView(pick, g_proj)) { g_proj = pick; g_projPendingRun = 0; return; }
        if (SameView(pick, g_projPending)) ++g_projPendingRun;
        else { g_projPending = pick; g_projPendingRun = 1; }
        if (g_projPendingRun < 15) return;
        g_projPendingRun = 0;
    }
    g_proj      = pick;
    g_projMatch = g_matchId;
    static uint32_t projLogged = 0;
    if (projLogged != g_matchId) {
        projLogged = g_matchId;
        const float* m = g_proj.m;
        Log("ESP: game projection captured: viewport %d,%d %dx%d (window %dx%d), far %.0f, %d draws",
            g_proj.vp[0], g_proj.vp[1], g_proj.vp[2], g_proj.vp[3], g_espWinW, g_espWinH,
            ProjFar(m), g_proj.draws);
    }
}

static bool EspAutoAlign() { return g_matchId && g_projMatch == g_matchId; }

static float Dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static void CaptureCamera()
{
    g_cam.ok = false;
    w3mem::CameraState cs{};
    if (!w3mem::ReadCamera(cs)) return;

    float f[3] = { cs.target[0] - cs.eye[0], cs.target[1] - cs.eye[1], cs.target[2] - cs.eye[2] };
    const float fl = std::sqrt(Dot3(f, f));
    if (!(fl > 1.0f)) return;
    for (float& v : f) v /= fl;

    float r[3] = { f[1], -f[0], 0.0f };
    const float rl = std::sqrt(Dot3(r, r));
    if (rl < 1e-4f) { r[0] = 1.0f; r[1] = 0.0f; }
    else            { r[0] /= rl; r[1] /= rl; }
    const float u[3] = { r[1]*f[2] - r[2]*f[1], r[2]*f[0] - r[0]*f[2], r[0]*f[1] - r[1]*f[0] };

    if (!EspAutoAlign()) return;
    g_cam.ok = true;

    float* vm = g_cam.view;
    vm[0] =  r[0]; vm[4] =  r[1]; vm[8]  =  r[2]; vm[12] = -Dot3(r, cs.eye);
    vm[1] =  u[0]; vm[5] =  u[1]; vm[9]  =  u[2]; vm[13] = -Dot3(u, cs.eye);
    vm[2] = -f[0]; vm[6] = -f[1]; vm[10] = -f[2]; vm[14] =  Dot3(f, cs.eye);
    vm[3] =  0.0f; vm[7] =  0.0f; vm[11] =  0.0f; vm[15] =  1.0f;

    const float* views[2] = { g_proj.hasPre ? g_proj.viewPre : nullptr,
                              g_proj.hasPost ? g_proj.viewPost : nullptr };
    float bestCos = 0.95f;
    int   bestIdx = -1;
    for (int k = 0; k < 2; ++k) {
        const float* m = views[k];
        if (!m) continue;
        const float vf[3] = { -m[2], -m[6], -m[10] };
        const float cosA  = Dot3(vf, f);
        const float eyeX = m[0]*cs.eye[0] + m[4]*cs.eye[1] + m[8]*cs.eye[2] + m[12];
        const float eyeY = m[1]*cs.eye[0] + m[5]*cs.eye[1] + m[9]*cs.eye[2] + m[13];
        const float eyeZ = m[2]*cs.eye[0] + m[6]*cs.eye[1] + m[10]*cs.eye[2] + m[14];
        const float eyeError2 = eyeX*eyeX + eyeY*eyeY + eyeZ*eyeZ;
        const float eyeTolerance = std::max(10.0f, cs.distance * 0.01f);
        if (!std::isfinite(eyeError2) || eyeError2 > eyeTolerance * eyeTolerance) continue;
        if (cosA > bestCos) { bestCos = cosA; bestIdx = k; }
    }
    if (bestIdx >= 0) std::memcpy(g_cam.view, views[bestIdx], sizeof(g_cam.view));

    static uint32_t loggedFor = 0;
    if (loggedFor != g_matchId) {
        loggedFor = g_matchId;
        Log("ESP: projection uses the %s view matrix",
            bestIdx >= 0 ? "game's captured" : "camera-struct");
    }
}

static void NudgeCameraDistance(float dist)
{
    if (!g_matchId) return;
    w3mem::CameraState cs{};
    if (!w3mem::ReadCamera(cs) || !cs.structAddr || cs.distance <= 10.0f) return;
    int written = 0;
    for (uint32_t off = 0x20; off <= 0x200; off += 4) {
        float val = 0.0f;
        if (ReadMem(cs.structAddr + off, &val, sizeof(val))
            && std::fabs(val - cs.distance) < 0.5f) {
            if (WriteGameFloat(cs.structAddr + off, dist)) ++written;
        }
    }
    if (written) Log("camera: pushed %.0f into %d distance field(s)", dist, written);
}

static bool WorldToScreen(float wx, float wy, float wz, float& sx, float& sy, bool allowOffscreen = false)
{
    if (!g_cam.ok) return false;
    const ImVec2 ds0 = ImGui::GetIO().DisplaySize;

    {
        
        const float* v = g_cam.view;
        const float xe = v[0] * wx + v[4] * wy + v[8]  * wz + v[12];
        const float ye = v[1] * wx + v[5] * wy + v[9]  * wz + v[13];
        const float ze = v[2] * wx + v[6] * wy + v[10] * wz + v[14];
        const float* m = g_proj.m;
        const float cx = m[0] * xe + m[4] * ye + m[8]  * ze + m[12];
        const float cy = m[1] * xe + m[5] * ye + m[9]  * ze + m[13];
        const float cw = m[3] * xe + m[7] * ye + m[11] * ze + m[15];
        if (cw < 10.0f) return false; 
        const float ndcX = cx / cw, ndcY = cy / cw;
        if (!allowOffscreen && (ndcX < -1.5f || ndcX > 1.5f || ndcY < -1.5f || ndcY > 1.5f)) return false;
        const GLint* vp = g_proj.vp;
        sx = static_cast<float>(vp[0]) + (ndcX + 1.0f) * 0.5f * static_cast<float>(vp[2]);
        sy = ds0.y - (static_cast<float>(vp[1]) + (ndcY + 1.0f) * 0.5f * static_cast<float>(vp[3]));
        return true;
    }

}


struct UiRect { float x0, y0, x1, y1; };
static const UiRect GAME_UI_RECTS[] = {
    { 0.000f, 0.000f, 0.800f, 0.130f },
    { 0.000f, 0.000f, 0.215f, 0.155f },
    { 0.590f, 0.000f, 0.800f, 0.165f },
    { 0.000f, 0.152f, 0.045f, 0.200f },
    { 0.000f, 0.330f, 0.045f, 0.575f },
    { 0.000f, 0.575f, 0.800f, 0.600f },
    { 0.330f, 0.545f, 0.470f, 0.600f },
};
struct ScreenRect { float x0, y0, x1, y1; };
static ScreenRect g_espMenuRect  = {};
static bool       g_espMenuShown = false;


static ScreenRect UiToScreen(const UiRect& r, float w, float h)
{
    return { r.x0 / 0.8f * w, (0.6f - r.y1) / 0.6f * h, r.x1 / 0.8f * w, (0.6f - r.y0) / 0.6f * h };
}

static int BuildEspClipRects(ScreenRect* out, int maxOut)
{
    const ImVec2 ds = ImGui::GetIO().DisplaySize;
    ScreenRect view = { 0.0f, 0.0f, ds.x, ds.y };
    if (!EspAutoAlign()) return 0;
    const GLint* vp = g_proj.vp;
    view = { static_cast<float>(vp[0]), ds.y - static_cast<float>(vp[1] + vp[3]),
             static_cast<float>(vp[0] + vp[2]), ds.y - static_cast<float>(vp[1]) };
    if (view.x0 < 0.0f) view.x0 = 0.0f;
    if (view.y0 < 0.0f) view.y0 = 0.0f;
    if (view.x1 > ds.x) view.x1 = ds.x;
    if (view.y1 > ds.y) view.y1 = ds.y;

    const int nUi = static_cast<int>(sizeof(GAME_UI_RECTS) / sizeof(GAME_UI_RECTS[0]));
    ScreenRect mask[sizeof(GAME_UI_RECTS) / sizeof(GAME_UI_RECTS[0]) + 1];
    float xs[2 + 2 * (sizeof(GAME_UI_RECTS) / sizeof(GAME_UI_RECTS[0]) + 1)];
    float ys[2 + 2 * (sizeof(GAME_UI_RECTS) / sizeof(GAME_UI_RECTS[0]) + 1)];
    int nMask = 0;
    for (int i = 0; i < nUi; ++i) mask[nMask++] = UiToScreen(GAME_UI_RECTS[i], ds.x, ds.y);
    if (g_espMenuShown) mask[nMask++] = g_espMenuRect;
    int nx = 0, ny = 0;
    xs[nx++] = view.x0; xs[nx++] = view.x1;
    ys[ny++] = view.y0; ys[ny++] = view.y1;
    for (int i = 0; i < nMask; ++i) {
        mask[i].x0 = std::min(std::max(mask[i].x0, view.x0), view.x1);
        mask[i].x1 = std::min(std::max(mask[i].x1, view.x0), view.x1);
        mask[i].y0 = std::min(std::max(mask[i].y0, view.y0), view.y1);
        mask[i].y1 = std::min(std::max(mask[i].y1, view.y0), view.y1);
        xs[nx++] = mask[i].x0; xs[nx++] = mask[i].x1;
        ys[ny++] = mask[i].y0; ys[ny++] = mask[i].y1;
    }
    std::sort(xs, xs + nx);
    std::sort(ys, ys + ny);

    {
        int w = 0;
        for (int i = 0; i < ny; ++i) {
            if (w == 0 || ys[i] - ys[w - 1] > 1.0f) ys[w++] = ys[i];
        }
        ny = w;
    }
    {
        int w = 0;
        for (int i = 0; i < nx; ++i) {
            if (w == 0 || xs[i] - xs[w - 1] > 1.0f) xs[w++] = xs[i];
        }
        nx = w;
    }

    int count = 0;
    for (int j = 0; j + 1 < ny; ++j) {
        const float y0 = ys[j], y1 = ys[j + 1];
        if (y0 < view.y0 || y1 > view.y1) continue;
        if (count >= maxOut) break;
        int runStart = -1;
        for (int i = 0; i < nx; ++i) {
            bool free = false;
            if (i + 1 < nx) {
                const float x0 = xs[i], x1 = xs[i + 1];
                const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
                free = x0 >= view.x0 && x1 <= view.x1;
                for (int k = 0; free && k < nMask; ++k)
                    if (cx > mask[k].x0 && cx < mask[k].x1 && cy > mask[k].y0 && cy < mask[k].y1) free = false;
            }
            if (free && runStart < 0) runStart = i;
            if (!free && runStart >= 0) {
                if (count < maxOut) {
                    ScreenRect r = { xs[runStart] - 1.0f, y0 - 1.0f, xs[i] + 1.0f, y1 + 1.0f };
                    if (r.x0 < view.x0) r.x0 = view.x0;
                    if (r.y0 < view.y0) r.y0 = view.y0;
                    if (r.x1 > view.x1) r.x1 = view.x1;
                    if (r.y1 > view.y1) r.y1 = view.y1;
                    out[count++] = r;
                }
                runStart = -1;
            }
        }
    }
    return count;
}

static void TickHpBarGating()
{
    g_hpBarsOn = g_espOn && g_hpBarsUserWant;
}


static void UpdateEnemyUnits()
{
    const bool needData = g_espOn;
    if (!needData || !g_matchId)        { ClearEsp(); g_espNote = nullptr; return; }
    if (g_espStoppedMatch == g_matchId) { g_espNote = "Match is closing"; return; }
    if (!MatchReady())                  { ClearEsp(); g_espNote = "Waiting for the match to start..."; return; }
    g_espNote = nullptr;

    const ULONGLONG now = GetTickCount64();
    g_espFrameMs = EspNowMs();
    if (now >= g_nextEspRefresh) {
        g_nextEspRefresh = now + 250;
        RefreshEnemyList();
    }
    if (!g_enemies.empty()) {
        const bool updateHp = now >= g_nextEspHpRefresh;
        TrackEnemyPositions(updateHp, g_espFrameMs);
        if (updateHp) g_nextEspHpRefresh = now + ESP_HP_INTERVAL_MS;
    }
    if (HasEspTargets()) CaptureCamera();
}

static void DrawOutlinedText(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 col, const char* text)
{
    const ImU32 edge = IM_COL32(0, 0, 0, 235);
    const float o    = 1.8f;
    const float d    = o * 0.72f;
    dl->AddText(font, size, ImVec2(at.x - o, at.y),     edge, text);
    dl->AddText(font, size, ImVec2(at.x + o, at.y),     edge, text);
    dl->AddText(font, size, ImVec2(at.x,     at.y - o), edge, text);
    dl->AddText(font, size, ImVec2(at.x,     at.y + o), edge, text);
    dl->AddText(font, size, ImVec2(at.x - d, at.y - d), edge, text);
    dl->AddText(font, size, ImVec2(at.x + d, at.y - d), edge, text);
    dl->AddText(font, size, ImVec2(at.x - d, at.y + d), edge, text);
    dl->AddText(font, size, ImVec2(at.x + d, at.y + d), edge, text);
    dl->AddText(font, size, at, col, text);
}

static bool WorkerInsideStructure(const EnemyUnit& w)
{
    if (!IsWorkerCode(w.typeId) || w.typeId == RC("hpea") || w.visible) return false;
    const float THRESH2 = 100.0f * 100.0f;  
    for (const auto& b : g_enemies) {
        if (b.handle == w.handle) continue;
        if (b.kind != ESP_BUILDING || IsGoldMineCode(b.typeId)) continue;
        const float dx = b.x - w.x, dy = b.y - w.y;
        if (dx * dx + dy * dy <= THRESH2) return true;
    }
    return false;
}

static ImU32 PlayerEspColor(int color, ImU32 fallback)
{
    static const ImU32 palette[] = { IM_COL32(255,3,3,255), IM_COL32(0,66,255,255), IM_COL32(28,230,185,255), IM_COL32(84,0,129,255), IM_COL32(255,252,1,255), IM_COL32(254,138,14,255), IM_COL32(32,192,0,255), IM_COL32(229,91,176,255), IM_COL32(149,150,151,255), IM_COL32(126,191,241,255), IM_COL32(16,98,70,255), IM_COL32(78,42,4,255) };
    return g_playerColors && color >= 0 && color < 12 ? palette[color] : fallback;
}

static void DrawEnemyEsp()
{
    const bool needDraw = g_espOn;
    if (!needDraw || !g_matchId || !HasEspTargets() || !g_cam.ok) return;
    ScreenRect clips[256];
    const int nClips = BuildEspClipRects(clips, 256);
    if (nClips <= 0) return;

    ImDrawList* fg  = ImGui::GetBackgroundDrawList();
    ImFont*    font = g_fontEsp ? g_fontEsp : ImGui::GetFont();

    for (const auto& u : g_enemies) {
        if (!u.live) continue;
        if (!EspShowCat(u.category)) continue;
        if (u.x == 0.0f && u.y == 0.0f) continue;
        if (WorkerInsideStructure(u)) continue;

        float ux = u.x, uy = u.y, uz = u.z;
        if (!u.visible && u.lastMoveMs > 0.0) {
            const float elapsed = static_cast<float>(g_espFrameMs - u.lastMoveMs);
            const float t = std::clamp(elapsed / std::max(8.0f, u.moveIntervalMs), 0.0f, 1.0f);
            ux = u.prevX + (u.x - u.prevX) * t;
            uy = u.prevY + (u.y - u.prevY) * t;
            uz = u.prevZ + (u.z - u.prevZ) * t;
        }

        const bool bigBuilding = u.kind == ESP_BUILDING && !IsSmallBuilding(u.typeId);
        const float scale  = u.kind == ESP_HERO ? std::max(u.scale, 1.0f) : u.scale;
        const float kind   = bigBuilding ? ESP_BUILDING_SCALE : (u.kind == ESP_HERO ? ESP_HERO_SCALE : 1.0f);
        const float worldH = ESP_UNIT_HEIGHT * scale * kind;
        const float* c = g_espColors[u.category];
        ImU32 col = ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], c[3]));
        col = PlayerEspColor(u.playerColor, col);
        float bx, by, tx, ty;
        if (g_espOn && g_heroArrows && u.kind == ESP_HERO) {
            float px = 0, py = 0;
            if (WorldToScreen(ux, uy, uz, px, py, true) && std::isfinite(px) && std::isfinite(py)) {
                const ImVec2 ds = ImGui::GetIO().DisplaySize;
                const float left = ds.x * 0.06f, right = ds.x * 0.94f;
                const float upper = ds.y * 0.07f, lower = ds.y * 0.76f;
                if (px < left || px > right || py < upper || py > lower) {
                    const float mx = (left + right) * 0.5f, my = (upper + lower) * 0.5f;
                    const float dx = px - mx, dy = py - my;
                    const float length = std::sqrt(dx * dx + dy * dy);
                    if (length > 0.01f && std::isfinite(length)) {
                        const float nx = dx / length, ny = dy / length;
                        const float rx = std::fabs(nx) > 0.0001f ? (right - mx) / std::fabs(nx) : 1e30f;
                        const float ry = std::fabs(ny) > 0.0001f ? (lower - my) / std::fabs(ny) : 1e30f;
                        const float t = std::min(rx, ry) - 10.0f;
                        const ImVec2 tip(mx + nx * t, my + ny * t);
                        const ImVec2 a(tip.x - nx * 21.6f - ny * 9.6f, tip.y - ny * 21.6f + nx * 9.6f);
                        const ImVec2 b(tip.x - nx * 21.6f + ny * 9.6f, tip.y - ny * 21.6f - nx * 9.6f);
                        fg->AddTriangleFilled(tip, a, b, IM_COL32(0, 0, 0, 220));
                        fg->AddTriangle(tip, a, b, col, 2.5f);
                    }
                }
            }
        }
        const float boxBaseZ = u.flying ? uz - worldH * 0.5f : uz;
        const float boxTopZ  = u.flying ? uz + worldH * 0.5f : uz + worldH;
        if (!WorldToScreen(ux, uy, boxBaseZ, bx, by)) continue;
        if (!WorldToScreen(ux, uy, boxTopZ, tx, ty)) continue;

        float top = ty < by ? ty : by;
        float bot = ty < by ? by : ty;
        const float projectedH = bot - top;
        if (projectedH < 3.0f) continue;
        const int tuneKind = u.kind == ESP_BUILDING ? BOX_BUILDING :
                             u.kind == ESP_HERO ? BOX_HERO :
                             u.kind == ESP_CREEP ? (u.flying ? BOX_CREEP_AIR : BOX_CREEP_GROUND) :
                             u.flying ? BOX_AIR : BOX_GROUND;
        const EspBoxTuning& tune = g_boxTuning[tuneKind];
        const bool edgeAdjusted = u.kind == ESP_CREEP || u.kind == ESP_HERO;
        const float screenX = g_proj.vp[2] > 0 ? (bx - static_cast<float>(g_proj.vp[0])) / static_cast<float>(g_proj.vp[2]) : 0.5f;
        const float edgeOffset = edgeAdjusted ? 0.4f * std::clamp(2.0f * screenX - 1.0f, -1.0f, 1.0f) : 0.0f;
        const float h = projectedH * tune.height * (IsWorkerCode(u.typeId) ? 0.5f : 1.0f);
        const float halfW = h * (u.kind == ESP_BUILDING ? 0.5f : 0.35f);
        float cx = bx;
        if (u.flying) {
            float originX = 0.0f, originY = 0.0f;
            if (!WorldToScreen(ux, uy, uz, originX, originY)) continue;
            cx = originX + projectedH * (tune.x + edgeOffset);
            const float centerY = (top + bot) * 0.5f - projectedH * tune.y;
            top = centerY - h * 0.5f;
            bot = centerY + h * 0.5f;
        } else {
            float chestX = 0.0f, chestY = 0.0f;
            if (!WorldToScreen(ux, uy, uz + worldH * 0.5f, chestX, chestY)) continue;
            cx = chestX + projectedH * (tune.x + edgeOffset);
            const float correctedChestY = chestY - projectedH * tune.y;
            top = correctedChestY - h * 0.5f;
            bot = correctedChestY + h * 0.5f;
        }
        cx += projectedH * g_espGlobalX;
        top -= projectedH * g_espGlobalY;
        bot -= projectedH * g_espGlobalY;
        const ImVec2 b0(cx - halfW, top), b1(cx + halfW, bot);

        const bool inView = u.visible || g_fogMode == FOG_NONE ||
                            (g_fogMode == FOG_SHARED && u.owner >= 0 && u.owner < MAX_PLAYERS);
        const bool showDetails = g_espInView || !inView;
        const bool drawBox = showDetails && g_espBoxes && !u.insideMine;
        const uint32_t construction = u.construction;
        const int buildPct = u.buildPct;
        const bool hpBar = showDetails && g_hpBarsOn && u.maxHp > 0.0f && !construction;
        const bool manaBar = g_manaBars && u.maxMana > 0.0f && !construction;

        const float pct   = hpBar ? std::min(std::max(u.hp / u.maxHp, 0.0f), 1.0f) : 0.0f;
        const ImU32 hpCol = IM_COL32(static_cast<int>(255.0f * std::min(1.0f, 2.0f * (1.0f - pct))),
                                     static_cast<int>(255.0f * std::min(1.0f, 2.0f * pct)), 40, 235);

        ImVec2 barA(0.0f, 0.0f), barB(0.0f, 0.0f), fillA(0.0f, 0.0f), fillB(0.0f, 0.0f);
        if (hpBar || manaBar) {
            const float gap = ESP_BOX_LINE + 2.0f * ESP_OUTLINE + 5.0f;
            const bool big   = (u.kind == ESP_BUILDING);
            const bool hero  = (u.kind == ESP_HERO);
            const float thickScale = big ? 0.14f : 0.08f;
            const float thickMin   = big ? 9.0f  : 5.0f;
            const float thickMax   = big ? 22.0f : 12.0f;
            const float thick  = std::max(thickMin, std::min(thickMax, h * thickScale));
            const float boxPrimary = (g_hpBarOrient == HPBAR_HORIZONTAL)
                                         ? (b1.x - b0.x) : (bot - top);
            const float minLen = big ? 70.0f : (hero ? 36.0f : 18.0f);
            const float extend = big ? 24.0f : (hero ? boxPrimary * 0.3f : 0.0f);
            if (g_hpBarOrient == HPBAR_VERTICAL) {
                float y0 = top - extend, y1 = bot + extend;
                if (y1 - y0 < minLen) {
                    const float mid = (y0 + y1) * 0.5f;
                    y0 = mid - minLen * 0.5f;
                    y1 = mid + minLen * 0.5f;
                }
                const float x0 = (g_hpBarSide == 0) ? b0.x - gap - thick : b1.x + gap;
                barA  = ImVec2(x0, y0);
                barB  = ImVec2(x0 + thick, y1);
                fillA = ImVec2(x0, y1 - (y1 - y0) * pct);
                fillB = barB;
            } else {
                float x0 = b0.x - extend, x1 = b1.x + extend;
                if (x1 - x0 < minLen) {
                    const float mid = (x0 + x1) * 0.5f;
                    x0 = mid - minLen * 0.5f;
                    x1 = mid + minLen * 0.5f;
                }
                const float y0 = (g_hpBarSide == 0)
                    ? top - gap - thick - (hpBar && manaBar ? thick + 5.0f : 0.0f) : bot + gap;
                barA  = ImVec2(x0, y0);
                barB  = ImVec2(x1, y0 + thick);
                fillA = barA;
                fillB = ImVec2(x0 + (x1 - x0) * pct, y0 + thick);
            }
        }

        const float manaPct = manaBar ? std::clamp(u.mana / u.maxMana, 0.0f, 1.0f) : 0.0f;
        const float manaOffset = hpBar ? barB.y - barA.y + 5.0f : 0.0f;
        const ImVec2 manaA(barA.x, barA.y + manaOffset), manaB(barB.x, barB.y + manaOffset);

        ImVec2 textAt(0.0f, 0.0f), textSize(0.0f, 0.0f);
        char label[140];
        if (g_espNames && g_playerColors && u.playerName[0]) std::snprintf(label, sizeof(label), "%s - %s", u.name, u.playerName);
        else std::snprintf(label, sizeof(label), "%s", g_espNames ? u.name : u.playerName);
        const bool showLabel = showDetails && (g_espNames || (g_playerColors && u.playerName[0]));
        if (showLabel) {
            textSize = font->CalcTextSizeA(g_espTextSize, 10000.0f, 0.0f, label);
            const bool barAbove = hpBar && g_hpBarOrient == HPBAR_HORIZONTAL && g_hpBarSide == 0;
            const float base = barAbove ? barA.y - 2.0f : top;
            textAt = ImVec2(cx - textSize.x * 0.5f, base - textSize.y - 3.0f);
        }

        char buildTxt[32] = "";
        ImVec2 buildAt(0.0f, 0.0f), buildSize(0.0f, 0.0f);
        if (buildPct >= 0) {
            std::snprintf(buildTxt, sizeof(buildTxt), "Building %d%%", buildPct);
            buildSize = font->CalcTextSizeA(g_espTextSize, 10000.0f, 0.0f, buildTxt);
            buildAt   = ImVec2(cx - buildSize.x * 0.5f, manaBar ? manaB.y + 5.0f : bot + 3.0f);
        }

        float ex0 = b0.x, ex1 = b1.x, ey0 = b0.y, ey1 = bot;
        if (showLabel) { ex0 = std::min(ex0, textAt.x); ex1 = std::max(ex1, textAt.x + textSize.x); ey0 = textAt.y; }
        if (hpBar) {
            ex0 = std::min(ex0, barA.x - 1.0f); ex1 = std::max(ex1, barB.x + 1.0f);
            ey0 = std::min(ey0, barA.y - 1.0f); ey1 = std::max(ey1, barB.y + 1.0f);
        }
        if (manaBar) {
            ex0 = std::min(ex0, manaA.x - 2.0f); ex1 = std::max(ex1, manaB.x + 2.0f);
            ey0 = std::min(ey0, manaA.y - 2.0f);
            ey1 = std::max(ey1, manaB.y + 2.0f);
        }
        if (buildPct >= 0) {
            ex0 = std::min(ex0, buildAt.x); ex1 = std::max(ex1, buildAt.x + buildSize.x);
            ey1 = std::max(ey1, buildAt.y + buildSize.y);
        }

        for (int k = 0; k < nClips; ++k) {
            const ScreenRect& r = clips[k];
            if (ex1 + 2.0f < r.x0 || ex0 - 2.0f > r.x1 || ey1 + 2.0f < r.y0 || ey0 - 2.0f > r.y1) continue;
            fg->PushClipRect(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), false);
            if (drawBox) {
                fg->AddRect(b0, b1, ESP_OUTLINE_COL, 0.0f, 0, ESP_BOX_LINE + 2.0f * ESP_OUTLINE);
                fg->AddRect(b0, b1, col, 0.0f, 0, ESP_BOX_LINE);
                if (u.kind == ESP_HERO) {
                    fg->AddRect(ImVec2(b0.x - 4, b0.y - 4), ImVec2(b1.x + 4, b1.y + 4), col, 4.0f, 0, 1.5f);
                }
            }
            if (hpBar) {
                fg->AddRectFilled(ImVec2(barA.x - 2.0f, barA.y - 2.0f),
                                  ImVec2(barB.x + 2.0f, barB.y + 2.0f), IM_COL32(0, 0, 0, 235));
                fg->AddRectFilled(fillA, fillB, hpCol);
                if (u.kind == ESP_HERO)
                    fg->AddRect(ImVec2(barA.x - 2.0f, barA.y - 2.0f), ImVec2(barB.x + 2.0f, barB.y + 2.0f), col, 2.0f, 0, 1.5f);
            }
            if (manaBar) {
                fg->AddRectFilled(ImVec2(manaA.x - 2.0f, manaA.y - 2.0f),
                                  ImVec2(manaB.x + 2.0f, manaB.y + 2.0f), IM_COL32(0, 0, 0, 235));
                const ImVec2 manaFillA = g_hpBarOrient == HPBAR_VERTICAL
                    ? ImVec2(manaA.x, manaB.y - (manaB.y - manaA.y) * manaPct) : manaA;
                const ImVec2 manaFillB = g_hpBarOrient == HPBAR_VERTICAL
                    ? manaB : ImVec2(manaA.x + (manaB.x - manaA.x) * manaPct, manaB.y);
                fg->AddRectFilled(manaFillA, manaFillB, IM_COL32(45, 130, 255, 235));
                if (u.kind == ESP_HERO)
                    fg->AddRect(ImVec2(manaA.x - 2.0f, manaA.y - 2.0f), ImVec2(manaB.x + 2.0f, manaB.y + 2.0f),
                                IM_COL32(95, 175, 255, 235), 2.0f, 0, 1.5f);
            }
            if (showLabel) DrawOutlinedText(fg, font, g_espTextSize, textAt, col, label);
            if (buildPct >= 0)
                DrawOutlinedText(fg, font, g_espTextSize, buildAt,
                                 IM_COL32(255, 210, 60, 255), buildTxt);
            fg->PopClipRect();
        }
    }

    if (!g_espMineWorkers) return;
    for (const auto& mine : g_goldMines) {
        float x, y;
        if (!WorldToScreen(mine.x, mine.y, mine.z + ESP_UNIT_HEIGHT, x, y) ||
            !std::isfinite(x) || !std::isfinite(y)) continue;
        char label[32];
        std::snprintf(label, sizeof(label), "%d worker%s", mine.workers, mine.workers == 1 ? "" : "s");
        const ImVec2 size = font->CalcTextSizeA(g_espTextSize, 10000.0f, 0.0f, label);
        const ImVec2 at(x - size.x * 0.5f, y - size.y * 0.5f);
        for (int k = 0; k < nClips; ++k) {
            const auto& r = clips[k];
            if (at.x + size.x + 2 < r.x0 || at.x - 2 > r.x1 ||
                at.y + size.y + 2 < r.y0 || at.y - 2 > r.y1) continue;
            fg->PushClipRect(ImVec2(r.x0, r.y0), ImVec2(r.x1, r.y1), false);
            DrawOutlinedText(fg, font, g_espTextSize, at, IM_COL32(255, 210, 60, 255), label);
            fg->PopClipRect();
        }
    }
}


static bool g_open = false;
static unsigned int g_menuMouseDown = 0;
static unsigned int g_menuMouseBlocked = 0;
typedef BOOL (WINAPI* SetCursorPosFn)(int, int);
typedef BOOL (WINAPI* ClipCursorFn)(const RECT*);
static SetCursorPosFn g_origSetCursorPos = nullptr;
static ClipCursorFn g_origClipCursor = nullptr;
static RECT g_menuPreviousClip = {};
static bool g_menuHadPreviousClip = false;
static int  g_page = 0;

static ImFont* g_fontBody  = nullptr;
static ImFont* g_fontBold  = nullptr;
static ImFont* g_fontTitle = nullptr;
enum { HK_ESP, HK_COUNT };
static const char* const HK_NAMES[HK_COUNT]    = { "Enemy ESP" };
static const char* const HK_INI_KEYS[HK_COUNT] = { "esp" };
static int       g_hkKey[HK_COUNT] = {};
static int       g_hkCapture = -1;
static ULONGLONG g_hkCaptureEnd = 0;
static char      g_hkToast[64] = "";
static ULONGLONG g_hkToastUntil = 0;

static bool* HotkeyTarget(int i)
{
    switch (i) {
        case HK_ESP:         return &g_espOn;
    }
    return nullptr;
}

static void KeyName(int vk, char* out, int outSize)
{
    if (!vk) { std::snprintf(out, outSize, "set key"); return; }
    if (vk >= VK_F1 && vk <= VK_F24) { std::snprintf(out, outSize, "F%d", vk - VK_F1 + 1); return; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { std::snprintf(out, outSize, "Num %d", vk - VK_NUMPAD0); return; }
    UINT scan = MapVirtualKeyA(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
    switch (vk) {
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_RCONTROL: case VK_RMENU:
            scan |= 0x100;
    }
    char name[48] = "";
    if (!GetKeyNameTextA(static_cast<LONG>(scan << 16), name, sizeof(name)) || !name[0])
        std::snprintf(name, sizeof(name), "key %d", vk);
    std::snprintf(out, outSize, "%s", name);
}

static void SettingsIniPath(char* out)
{
    char dir[MAX_PATH];
    if (NexusSubdir("settings", dir, sizeof(dir))) {
        std::snprintf(out, MAX_PATH, "%s\\Nexus.ini", dir);
        return;
    }
    std::snprintf(out, MAX_PATH, "%s", g_logPath);
    char* dot = std::strrchr(out, '.');
    if (dot) std::strcpy(dot, ".ini");
}

static bool HotkeyCaptureKey(int vk)
{
    if (g_hkCapture < 0) return false;
    if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return true;
    if (vk == VK_ESCAPE || vk == VK_BACK || vk == VK_DELETE) {
        g_hkKey[g_hkCapture] = 0;
    } else if (vk != MENU_KEY) {
        for (int i = 0; i < HK_COUNT; ++i) if (g_hkKey[i] == vk) g_hkKey[i] = 0;
        g_hkKey[g_hkCapture] = vk;
    }
    g_hkCapture    = -1;
    g_hkCaptureEnd = GetTickCount64();
    return true;
}

static void PollHotkeys(bool gameInFront)
{
    static bool wasDown[HK_COUNT] = {};
    const bool typing = ImGui::GetCurrentContext() && ImGui::GetIO().WantTextInput;
    for (int i = 0; i < HK_COUNT; ++i) {
        const bool down = g_hkKey[i] && (GetAsyncKeyState(g_hkKey[i]) & 0x8000) != 0;
        if (down && !wasDown[i] && gameInFront && g_hkCapture < 0 && !typing) {
            bool* t = HotkeyTarget(i);
            if (t) {
                *t = !*t;
                std::snprintf(g_hkToast, sizeof(g_hkToast), "%s: %s", HK_NAMES[i], *t ? "ON" : "OFF");
                g_hkToastUntil = GetTickCount64() + 1500;
            }
        }
        wasDown[i] = down;
    }
}

static bool g_darkMode = true;

static const int CFG_MAX      = 64;
static const int CFG_NAME_LEN = 64;

static char g_cfgDir[MAX_PATH] = {};
static char g_cfgList[CFG_MAX][CFG_NAME_LEN] = {};
static int  g_cfgCount    = 0;
static char g_cfgNewName[CFG_NAME_LEN]  = {};
static char g_cfgRenameBuf[CFG_NAME_LEN] = {};
static char g_cfgLoaded[CFG_NAME_LEN]   = {};
static char g_cfgStatus[160] = {};
static int  g_cfgRenaming   = -1;
static int  g_cfgDeleting   = -1;

static bool EnsureConfigDir()
{
    if (!g_cfgDir[0]) {
        if (!NexusDocsRoot(g_cfgDir, sizeof(g_cfgDir))) return false;
    }
    return GetFileAttributesA(g_cfgDir) != INVALID_FILE_ATTRIBUTES;
}

static void ConfigPath(const char* name, char* out)
{
    std::snprintf(out, MAX_PATH, "%s\\%s.ini", g_cfgDir, name);
}

static void SanitizeName(char* s)
{
    for (char* p = s; *p; ++p)
        if (std::strchr("\\/:*?\"<>|", *p) || *p < 32) *p = '_';
}

static void RefreshConfigList()
{
    g_cfgCount = 0;
    if (!EnsureConfigDir()) return;
    char pat[MAX_PATH];
    std::snprintf(pat, sizeof(pat), "%s\\*.ini", g_cfgDir);
    WIN32_FIND_DATAA fd{};
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (g_cfgCount >= CFG_MAX) break;
        std::snprintf(g_cfgList[g_cfgCount], CFG_NAME_LEN, "%s", fd.cFileName);
        char* dot = std::strrchr(g_cfgList[g_cfgCount], '.');
        if (dot) *dot = 0;
        if (g_cfgList[g_cfgCount][0]) ++g_cfgCount;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static void CfgWriteInt(const char* path, const char* key, int v)
{
    char b[32];
    std::snprintf(b, sizeof(b), "%d", v);
    WritePrivateProfileStringA("nexus", key, b, path);
}

static void CfgWriteFloat(const char* path, const char* key, float v)
{
    char b[32];
    std::snprintf(b, sizeof(b), "%.3f", v);
    WritePrivateProfileStringA("nexus", key, b, path);
}

static int CfgReadInt(const char* path, const char* key, int def)
{
    return static_cast<int>(GetPrivateProfileIntA("nexus", key, def, path));
}

static float CfgReadFloat(const char* path, const char* key, float def)
{
    char b[32] = {}, d[32];
    std::snprintf(d, sizeof(d), "%.3f", def);
    GetPrivateProfileStringA("nexus", key, d, b, sizeof(b), path);
    return static_cast<float>(std::atof(b));
}

static void SaveConfig(const char* name)
{
    if (!EnsureConfigDir() || !name || !name[0]) return;
    char p[MAX_PATH];
    ConfigPath(name, p);

    CfgWriteInt(p, "esp_on", g_espOn);
    CfgWriteInt(p, "esp_boxes", g_espBoxes);
    CfgWriteInt(p, "esp_mine_workers", g_espMineWorkers);
    CfgWriteInt(p, "esp_names", g_espNames);
    CfgWriteInt(p, "esp_hero_arrows", g_heroArrows);
    CfgWriteInt(p, "esp_player_colors", g_playerColors);
    CfgWriteFloat(p, "esp_text", g_espTextSize);
    CfgWriteInt(p, "esp_box_in_view", g_espInView);
    for (int c = 0; c < ESP_CAT_COUNT; ++c) {
        char k[24];
        std::snprintf(k, sizeof(k), "esp_cat%d", c);
        CfgWriteInt(p, k, g_espShow[c]);
    }
    CfgWriteInt(p, "hpbars", g_hpBarsUserWant);
    CfgWriteInt(p, "manabars", g_manaBars);
    CfgWriteFloat(p, "esp_global_x", g_espGlobalX);
    CfgWriteFloat(p, "esp_global_y", g_espGlobalY);
    for (int i = 0; i < BOX_TUNE_COUNT; ++i) {
        char k[32];
        std::snprintf(k, sizeof(k), "esp_align_%d_x", i); CfgWriteFloat(p, k, g_boxTuning[i].x);
        std::snprintf(k, sizeof(k), "esp_align_%d_y", i); CfgWriteFloat(p, k, g_boxTuning[i].y);
        std::snprintf(k, sizeof(k), "esp_align_%d_size", i); CfgWriteFloat(p, k, g_boxTuning[i].height);
    }
    CfgWriteInt(p, "hpbar_orient", g_hpBarOrient);
    CfgWriteInt(p, "hpbar_side", g_hpBarSide);
    CfgWriteInt(p, "fog_mode", g_fogMode);
    CfgWriteInt(p, "cam_zoom", g_camZoomOn);
    CfgWriteFloat(p, "cam_dist", g_desiredCamDist);
    CfgWriteInt(p, "watermark", g_showWatermark);
    CfgWriteInt(p, "dark", g_darkMode);
    CfgWriteInt(p, "feat_maphack", g_featMaphack.enabled);
    for (int i = 1; i < g_allFeaturesCount; ++i) {
        char k[24];
        std::snprintf(k, sizeof(k), "feat%d", g_allFeatures[i].configSlot);
        CfgWriteInt(p, k, g_allFeatures[i].toggle->enabled);
    }
    for (int i = 0; i < HK_COUNT; ++i) {
        char k[24];
        std::snprintf(k, sizeof(k), "hk_%s", HK_INI_KEYS[i]);
        CfgWriteInt(p, k, g_hkKey[i]);
    }

    std::snprintf(g_cfgLoaded, sizeof(g_cfgLoaded), "%s", name);
    std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "Saved '%s'", name);
    Log("config saved: %s", p);
}

static void LoadConfig(const char* name)
{
    if (!EnsureConfigDir() || !name || !name[0]) return;
    char p[MAX_PATH];
    ConfigPath(name, p);
    if (GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES) {
        std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "'%s' is missing", name);
        RefreshConfigList();
        return;
    }

    g_espOn        = CfgReadInt(p, "esp_on", 0) != 0;
    g_espBoxes     = CfgReadInt(p, "esp_boxes", 0) != 0;
    g_espMineWorkers = CfgReadInt(p, "esp_mine_workers", 0) != 0;
    g_espNames     = CfgReadInt(p, "esp_names", 0) != 0;
    g_heroArrows   = CfgReadInt(p, "esp_hero_arrows", 0) != 0;
    g_playerColors = CfgReadInt(p, "esp_player_colors", 0) != 0;
    g_espTextSize  = CfgReadFloat(p, "esp_text", 20.0f);
    g_espInView = CfgReadInt(p, "esp_box_in_view", 0) != 0;
    for (int c = 0; c < ESP_CAT_COUNT; ++c) {
        char k[24];
        std::snprintf(k, sizeof(k), "esp_cat%d", c);
        g_espShow[c] = CfgReadInt(p, k, 1) != 0;
    }
    g_hpBarsUserWant = CfgReadInt(p, "hpbars", 0) != 0;
    g_manaBars = CfgReadInt(p, "manabars", 0) != 0;
    g_espGlobalX = std::clamp(CfgReadFloat(p, "esp_global_x", 0.0f), -2.0f, 2.0f);
    g_espGlobalY = std::clamp(CfgReadFloat(p, "esp_global_y", 0.0f), -2.0f, 2.0f);
    for (int i = 0; i < BOX_TUNE_COUNT; ++i) {
        char k[32];
        std::snprintf(k, sizeof(k), "esp_align_%d_x", i); g_boxTuning[i].x = std::clamp(CfgReadFloat(p, k, ESP_BOX_PRESETS[i].x), -2.0f, 2.0f);
        std::snprintf(k, sizeof(k), "esp_align_%d_y", i); g_boxTuning[i].y = std::clamp(CfgReadFloat(p, k, ESP_BOX_PRESETS[i].y), -2.0f, 2.0f);
        std::snprintf(k, sizeof(k), "esp_align_%d_size", i); g_boxTuning[i].height = std::clamp(CfgReadFloat(p, k, ESP_BOX_PRESETS[i].height), 0.5f, 3.0f);
    }
    g_hpBarOrient = CfgReadInt(p, "hpbar_orient", HPBAR_HORIZONTAL) == HPBAR_VERTICAL
                        ? HPBAR_VERTICAL : HPBAR_HORIZONTAL;
    g_hpBarSide   = CfgReadInt(p, "hpbar_side", 0) ? 1 : 0;
    g_showWatermark = CfgReadInt(p, "watermark", 1) != 0;
    g_darkMode      = CfgReadInt(p, "dark", 1) != 0;

    const int savedMaphack = CfgReadInt(p, "feat_maphack", -1);
    if (savedMaphack >= 0) {
        if (savedMaphack) EnableFeature(g_featMaphack);
        else              DisableFeature(g_featMaphack);
    } else {
        const bool oldMaphack = CfgReadInt(p, "feat0", 0) != 0 || CfgReadInt(p, "feat1", 0) != 0;
        if (oldMaphack) EnableFeature(g_featMaphack);
        else            DisableFeature(g_featMaphack);
    }
    for (int i = 1; i < g_allFeaturesCount; ++i) {
        char k[24];
        std::snprintf(k, sizeof(k), "feat%d", g_allFeatures[i].configSlot + (savedMaphack < 0 ? 1 : 0));
        if (CfgReadInt(p, k, 0)) EnableFeature(*g_allFeatures[i].toggle);
        else                     DisableFeature(*g_allFeatures[i].toggle);
    }
    SetFogMode(CfgReadInt(p, "fog_mode", FOG_STANDARD));

    for (int i = 0; i < HK_COUNT; ++i) {
        char k[24];
        std::snprintf(k, sizeof(k), "hk_%s", HK_INI_KEYS[i]);
        const int vk = CfgReadInt(p, k, 0);
        g_hkKey[i] = (vk > 0 && vk < 256 && vk != MENU_KEY) ? vk : 0;
    }

    g_camZoomOn = CfgReadInt(p, "cam_zoom", 0) != 0;
    const float cd = CfgReadFloat(p, "cam_dist", 0.0f);
    if (g_camZoomOn && cd > 10.0f) {
        SetCameraDistance(cd);
    } else {
        g_camZoomOn = false;
        SetCameraDistance(CAMERA_DIST_DEFAULT);
        g_desiredCamDist = 0.0f;
    }

    std::snprintf(g_cfgLoaded, sizeof(g_cfgLoaded), "%s", name);
    std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "Loaded '%s'", name);
    Log("config loaded: %s", p);
}

static void UnloadConfig()
{
    g_espOn = g_espBoxes = g_espNames = g_espInView = false;
    g_espMineWorkers = false;
    g_heroArrows = g_playerColors = false;
    g_hpBarsUserWant = g_hpBarsOn = g_manaBars = false;
    ResetGamePatches();
    SetCameraDistance(CAMERA_DIST_DEFAULT);
    g_desiredCamDist = 0.0f;
    g_camZoomOn = false;
    for (int i = 0; i < HK_COUNT; ++i) g_hkKey[i] = 0;
    g_cfgLoaded[0] = 0;
    std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "Unloaded: everything is off");
    Log("config unloaded: all features disabled");
}

static void DeleteConfig(const char* name)
{
    char p[MAX_PATH];
    ConfigPath(name, p);
    if (DeleteFileA(p)) {
        if (std::strcmp(g_cfgLoaded, name) == 0) g_cfgLoaded[0] = 0;
        std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "Deleted '%s'", name);
        Log("config deleted: %s", p);
    } else {
        std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "Could not delete '%s'", name);
    }
    RefreshConfigList();
}

static void RenameConfig(const char* from, const char* to)
{
    if (!to || !to[0] || std::strcmp(from, to) == 0) return;
    char a[MAX_PATH], b[MAX_PATH];
    ConfigPath(from, a);
    ConfigPath(to, b);
    if (GetFileAttributesA(b) != INVALID_FILE_ATTRIBUTES) {
        std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "'%s' already exists", to);
        return;
    }
    if (MoveFileA(a, b)) {
        if (std::strcmp(g_cfgLoaded, from) == 0)
            std::snprintf(g_cfgLoaded, sizeof(g_cfgLoaded), "%s", to);
        std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "Renamed to '%s'", to);
    } else {
        std::snprintf(g_cfgStatus, sizeof(g_cfgStatus), "Could not rename '%s'", from);
    }
    RefreshConfigList();
}

static void SaveUiPrefs()
{
    if (!g_logPath[0]) return;
    char path[MAX_PATH];
    SettingsIniPath(path);
    WritePrivateProfileStringA("ui", "dark_mode", g_darkMode ? "1" : "0", path);
    WritePrivateProfileStringA("ui", "watermark", g_showWatermark ? "1" : "0", path);
}

static void LoadUiPrefs()
{
    if (!g_logPath[0]) return;
    char path[MAX_PATH];
    SettingsIniPath(path);
    g_darkMode      = GetPrivateProfileIntA("ui", "dark_mode", 1, path) != 0;
    g_showWatermark = GetPrivateProfileIntA("ui", "watermark", 1, path) != 0;
}

#include "nexus_ui.h"

static bool ForegroundIsGame()
{
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

static BOOL WINAPI HookSetCursorPos(int x, int y)
{
    if (g_open && ForegroundIsGame()) return TRUE;
    return g_origSetCursorPos(x, y);
}

static BOOL WINAPI HookClipCursor(const RECT* rect)
{
    if (g_open && ForegroundIsGame()) return g_origClipCursor(nullptr);
    return g_origClipCursor(rect);
}

static void SetOpen(bool open)
{
    if (open == g_open) return;
    if (open) {
        ImGuiIO& io = ImGui::GetIO();
        io.ClearEventsQueue();
        io.ClearInputMouse();
        g_menuMouseBlocked = ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) ? 1u : 0u) |
                             ((GetAsyncKeyState(VK_RBUTTON) & 0x8000) ? 2u : 0u) |
                             ((GetAsyncKeyState(VK_MBUTTON) & 0x8000) ? 4u : 0u) |
                             ((GetAsyncKeyState(VK_XBUTTON1) & 0x8000) ? 8u : 0u) |
                             ((GetAsyncKeyState(VK_XBUTTON2) & 0x8000) ? 16u : 0u);
        POINT cursor;
        if (GetCursorPos(&cursor) && ScreenToClient(GetForegroundWindow(), &cursor))
            io.AddMousePosEvent(static_cast<float>(cursor.x), static_cast<float>(cursor.y));
        g_menuHadPreviousClip = GetClipCursor(&g_menuPreviousClip) != 0;
        if (g_origClipCursor) g_origClipCursor(nullptr);
    } else {
        HWND hwnd = GetForegroundWindow();
        if (g_menuMouseDown & 1u) ImGui_ImplWin32_WndProcHandler(hwnd, WM_LBUTTONUP, 0, 0);
        if (g_menuMouseDown & 2u) ImGui_ImplWin32_WndProcHandler(hwnd, WM_RBUTTONUP, 0, 0);
        if (g_menuMouseDown & 4u) ImGui_ImplWin32_WndProcHandler(hwnd, WM_MBUTTONUP, 0, 0);
        if (g_menuMouseDown & 8u) ImGui_ImplWin32_WndProcHandler(hwnd, WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON1), 0);
        if (g_menuMouseDown & 16u) ImGui_ImplWin32_WndProcHandler(hwnd, WM_XBUTTONUP, MAKEWPARAM(0, XBUTTON2), 0);
        g_menuMouseDown = g_menuMouseBlocked = 0;
        if (g_menuHadPreviousClip && g_origClipCursor) {
            g_origClipCursor(&g_menuPreviousClip);
            g_menuHadPreviousClip = false;
        }
    }
    g_open = open;
    Log("menu %s", open ? "opened" : "closed");
}

static void PollKeys()
{
    static bool menuWasDown = false, escWasDown = false;
    bool menuDown = (GetAsyncKeyState(MENU_KEY)  & 0x8000) != 0;
    bool escDown  = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    const bool front = ForegroundIsGame();
    const bool settingKey = g_hkCapture >= 0 || GetTickCount64() - g_hkCaptureEnd < 300;
    if (front && !settingKey) {
        if (menuDown && !menuWasDown) SetOpen(!g_open);
        if (escDown && !escWasDown && g_open) SetOpen(false);
    }
    if (!g_open) g_hkCapture = -1;
    menuWasDown = menuDown;
    escWasDown  = escDown;
    PollHotkeys(front);
}

static void LoadFonts()
{
    ImGuiIO& io = ImGui::GetIO();
    char dir[MAX_PATH] = {};
    GetWindowsDirectoryA(dir, MAX_PATH);
    char regular[MAX_PATH], bold[MAX_PATH];
    std::snprintf(regular, sizeof(regular), "%s\\Fonts\\segoeui.ttf", dir);
    std::snprintf(bold,    sizeof(bold),    "%s\\Fonts\\segoeuib.ttf", dir);

    bool haveRegular = GetFileAttributesA(regular) != INVALID_FILE_ATTRIBUTES;
    bool haveBold    = GetFileAttributesA(bold)    != INVALID_FILE_ATTRIBUTES;

    g_fontBody  = haveRegular ? io.Fonts->AddFontFromFileTTF(regular, 18.0f) : io.Fonts->AddFontDefault();
    g_fontBold  = haveBold    ? io.Fonts->AddFontFromFileTTF(bold, 19.0f)    : g_fontBody;
    g_fontTitle = haveBold    ? io.Fonts->AddFontFromFileTTF(bold, 24.0f)    : g_fontBody;
    g_fontSmall = haveRegular ? io.Fonts->AddFontFromFileTTF(regular, 15.0f) : g_fontBody;
    g_fontEsp   = haveBold    ? io.Fonts->AddFontFromFileTTF(bold, 40.0f)
                : haveRegular ? io.Fonts->AddFontFromFileTTF(regular, 40.0f) : nullptr;
}

typedef void (APIENTRY* PFN_GLENUM)(GLenum);
typedef void (APIENTRY* PFN_GLBINDBUF)(GLenum, GLuint);
typedef void (APIENTRY* PFN_GLUINT)(GLuint);
typedef void (APIENTRY* PFN_GLBINDSAMPLER)(GLuint, GLuint);
static PFN_GLENUM        g_glActiveTexture       = nullptr;
static PFN_GLENUM        g_glClientActiveTexture = nullptr;
static PFN_GLBINDBUF     g_glBindBuffer          = nullptr;
static PFN_GLUINT        g_glUseProgram          = nullptr;
static PFN_GLBINDSAMPLER g_glBindSampler         = nullptr;

static const GLenum kGL_TEXTURE0                      = 0x84C0;
static const GLenum kGL_ACTIVE_TEXTURE                = 0x84E0;
static const GLenum kGL_CLIENT_ACTIVE_TEXTURE         = 0x84E1;
static const GLenum kGL_MAX_TEXTURE_UNITS             = 0x84E2;
static const GLenum kGL_TEXTURE_3D                    = 0x806F;
static const GLenum kGL_TEXTURE_CUBE_MAP              = 0x8513;
static const GLenum kGL_TEXTURE_RECTANGLE             = 0x84F5;
static const GLenum kGL_ARRAY_BUFFER                  = 0x8892;
static const GLenum kGL_ELEMENT_ARRAY_BUFFER          = 0x8893;
static const GLenum kGL_ARRAY_BUFFER_BINDING          = 0x8894;
static const GLenum kGL_ELEMENT_ARRAY_BUFFER_BINDING  = 0x8895;
static const GLenum kGL_PIXEL_UNPACK_BUFFER           = 0x88EC;
static const GLenum kGL_PIXEL_UNPACK_BUFFER_BINDING   = 0x88EF;
static const GLenum kGL_CURRENT_PROGRAM               = 0x8B8D;
static const GLenum kGL_SAMPLER_BINDING               = 0x8919;
static const GLenum kGL_VERTEX_PROGRAM_ARB            = 0x8620;
static const GLenum kGL_FRAGMENT_PROGRAM_ARB          = 0x8804;
static const GLenum kGL_REGISTER_COMBINERS_NV         = 0x8522;
static const GLenum kGL_TEXTURE_SHADER_NV             = 0x86DE;
static const GLenum kGL_FRAGMENT_SHADER_ATI           = 0x8920;
static const GLenum kGL_COLOR_SUM                     = 0x8458;

static void* GLProc(const char* name, const char* altName)
{
    const char* names[2] = { name, altName };
    for (const char* n : names) {
        if (!n) continue;
        PROC p = wglGetProcAddress(n);
        intptr_t v = reinterpret_cast<intptr_t>(p);
        if (p && v > 3 && v != -1) return reinterpret_cast<void*>(p);
    }
    return nullptr;
}

static void LoadGLFunctions()
{
    g_glActiveTexture       = reinterpret_cast<PFN_GLENUM>(GLProc("glActiveTexture", "glActiveTextureARB"));
    g_glClientActiveTexture = reinterpret_cast<PFN_GLENUM>(GLProc("glClientActiveTexture", "glClientActiveTextureARB"));
    g_glBindBuffer          = reinterpret_cast<PFN_GLBINDBUF>(GLProc("glBindBuffer", "glBindBufferARB"));
    g_glUseProgram          = reinterpret_cast<PFN_GLUINT>(GLProc("glUseProgram", nullptr));
    g_glBindSampler         = reinterpret_cast<PFN_GLBINDSAMPLER>(GLProc("glBindSampler", nullptr));
}

static void ClearGLErrors() { for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {} }

static void DisableTextureTargets()
{
    glDisable(GL_TEXTURE_1D);
    glDisable(kGL_TEXTURE_3D);
    glDisable(kGL_TEXTURE_CUBE_MAP);
    glDisable(kGL_TEXTURE_RECTANGLE);
    glDisable(GL_TEXTURE_GEN_S);
    glDisable(GL_TEXTURE_GEN_T);
    glDisable(GL_TEXTURE_GEN_R);
    glDisable(GL_TEXTURE_GEN_Q);
}

struct SavedGL { GLint activeTex, clientTex, arrayBuf, elemBuf, unpackBuf, program, sampler; };

static void BeginMenuGL(SavedGL& s)
{
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glPushClientAttrib(GL_CLIENT_ALL_ATTRIB_BITS);

    s.activeTex = s.clientTex = static_cast<GLint>(kGL_TEXTURE0);
    s.arrayBuf = s.elemBuf = s.unpackBuf = s.program = s.sampler = 0;

    GLint units = 1;
    if (g_glActiveTexture) {
        glGetIntegerv(kGL_ACTIVE_TEXTURE, &s.activeTex);
        glGetIntegerv(kGL_MAX_TEXTURE_UNITS, &units);
        if (units < 1) units = 1;
        if (units > 8) units = 8;
        for (GLint u = 1; u < units; ++u) {
            g_glActiveTexture(kGL_TEXTURE0 + static_cast<GLenum>(u));
            glDisable(GL_TEXTURE_2D);
            DisableTextureTargets();
        }
        g_glActiveTexture(kGL_TEXTURE0);
    }
    if (g_glClientActiveTexture) {
        glGetIntegerv(kGL_CLIENT_ACTIVE_TEXTURE, &s.clientTex);
        for (GLint u = 1; u < units; ++u) {
            g_glClientActiveTexture(kGL_TEXTURE0 + static_cast<GLenum>(u));
            glDisableClientState(GL_TEXTURE_COORD_ARRAY);
        }
        g_glClientActiveTexture(kGL_TEXTURE0);
    }
    if (g_glBindBuffer) {
        glGetIntegerv(kGL_ARRAY_BUFFER_BINDING, &s.arrayBuf);
        glGetIntegerv(kGL_ELEMENT_ARRAY_BUFFER_BINDING, &s.elemBuf);
        glGetIntegerv(kGL_PIXEL_UNPACK_BUFFER_BINDING, &s.unpackBuf);
    }
    if (g_glUseProgram)  glGetIntegerv(kGL_CURRENT_PROGRAM, &s.program);
    if (g_glBindSampler) glGetIntegerv(kGL_SAMPLER_BINDING, &s.sampler);
    ClearGLErrors();

    DisableTextureTargets();
    if (g_glBindBuffer) {
        g_glBindBuffer(kGL_ARRAY_BUFFER, 0);
        g_glBindBuffer(kGL_ELEMENT_ARRAY_BUFFER, 0);
        g_glBindBuffer(kGL_PIXEL_UNPACK_BUFFER, 0);
    }
    if (g_glUseProgram && s.program)  g_glUseProgram(0);
    if (g_glBindSampler && s.sampler) g_glBindSampler(0, 0);

    glDisable(kGL_REGISTER_COMBINERS_NV);
    glDisable(kGL_TEXTURE_SHADER_NV);
    glDisable(kGL_FRAGMENT_SHADER_ATI);
    glDisable(kGL_VERTEX_PROGRAM_ARB);
    glDisable(kGL_FRAGMENT_PROGRAM_ARB);
    glDisable(kGL_COLOR_SUM);
    glDisable(GL_FOG);
    glDisable(GL_ALPHA_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

    glPixelStorei(GL_UNPACK_SWAP_BYTES, GL_FALSE);
    glPixelStorei(GL_UNPACK_LSB_FIRST, GL_FALSE);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    ClearGLErrors();

    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
}

static void EndMenuGL(const SavedGL& s)
{
    glMatrixMode(GL_TEXTURE);
    glPopMatrix();
    if (g_glBindSampler && s.sampler) g_glBindSampler(0, static_cast<GLuint>(s.sampler));
    if (g_glUseProgram && s.program)  g_glUseProgram(static_cast<GLuint>(s.program));
    if (g_glBindBuffer) {
        g_glBindBuffer(kGL_ARRAY_BUFFER, static_cast<GLuint>(s.arrayBuf));
        g_glBindBuffer(kGL_ELEMENT_ARRAY_BUFFER, static_cast<GLuint>(s.elemBuf));
        g_glBindBuffer(kGL_PIXEL_UNPACK_BUFFER, static_cast<GLuint>(s.unpackBuf));
    }
    if (g_glClientActiveTexture) g_glClientActiveTexture(static_cast<GLenum>(s.clientTex));
    if (g_glActiveTexture)       g_glActiveTexture(static_cast<GLenum>(s.activeTex));
    glPopClientAttrib();
    glPopAttrib();
    ClearGLErrors();
}

typedef BOOL (WINAPI* WglMakeCurrentFn)(HDC, HGLRC);
typedef BOOL (WINAPI* SwapFn)(HDC);
typedef BOOL (WINAPI* SwapLayerFn)(HDC, UINT);
static WglMakeCurrentFn g_origWglMakeCurrent = nullptr;
static SwapFn      g_origWglSwap   = nullptr;
static SwapFn      g_origGdiSwap   = nullptr;
static SwapLayerFn g_origLayerSwap = nullptr;
static int     g_swapDepth   = 0;
static HWND    g_hwnd        = nullptr;
static WNDPROC g_origWndProc = nullptr;
static bool    g_ready       = false;  
static bool    g_initFailed  = false;
static bool    g_rendererReady = false;
static HGLRC   g_rendererContext = nullptr;
static ImGuiContext* g_imguiContext = nullptr;

static LRESULT CALLBACK MenuWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static void ResetCapturedProjection()
{
    g_projCandCount = 0;
    g_projCur = -1;
    g_proj = {};
    g_projPending = {};
    g_projMatch = 0;
    g_projPendingRun = 0;
    g_glViewportKnown = false;
    g_glMatrixMode = GL_MODELVIEW_MODE;
    g_lastMvOk = false;
    g_mvIdentity = false;
    g_cam.ok = false;
}

static bool InitOpenGLRendererForCurrentContext()
{
    const HGLRC current = wglGetCurrentContext();
    if (!current || !g_imguiContext) return false;

    if (g_rendererReady)
        return g_rendererContext == current;

    ImGui::SetCurrentContext(g_imguiContext);
    LoadGLFunctions();

    if (!ImGui_ImplOpenGL2_Init()) {
        Log("OpenGL2 renderer re-init FAILED for context %p", static_cast<void*>(current));
        return false;
    }

    g_rendererContext = current;
    g_rendererReady = true;
    Log("OpenGL2 renderer initialized for context %p", static_cast<void*>(current));
    return true;
}

static BOOL WINAPI HookWglMakeCurrent(HDC hdc, HGLRC context)
{
    const HGLRC previous = wglGetCurrentContext();
    if (g_rendererReady && previous && previous == g_rendererContext && context != previous) {
        ImGui::SetCurrentContext(g_imguiContext);
        ImGui_ImplOpenGL2_Shutdown();
        g_rendererReady = false;
        g_rendererContext = nullptr;
        ResetCapturedProjection();
        g_glActiveTexture = nullptr;
        g_glClientActiveTexture = nullptr;
        g_glBindBuffer = nullptr;
        g_glUseProgram = nullptr;
        g_glBindSampler = nullptr;
        Log("OpenGL context switch %p -> %p; renderer resources released", 
            static_cast<void*>(previous), static_cast<void*>(context));
    }

    const BOOL ok = g_origWglMakeCurrent(hdc, context);
    if (!ok) Log("wglMakeCurrent(%p, %p) failed (error %lu)",
                 static_cast<void*>(hdc), static_cast<void*>(context), GetLastError());
    return ok;
}

static void InitOverlay(HDC hdc)
{
    g_hwnd = WindowFromDC(hdc);
    char cls[128] = "";
    if (g_hwnd) GetClassNameA(g_hwnd, cls, sizeof(cls));
    Log("first frame: hdc=%p window=%p class='%s' context=%p", static_cast<void*>(hdc),
        static_cast<void*>(g_hwnd), cls, static_cast<void*>(wglGetCurrentContext()));
    if (!g_hwnd) { g_initFailed = true; Log("ERROR: no window for this frame"); return; }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    g_imguiContext = ImGui::GetCurrentContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    LoadGLFunctions();
    LoadFonts();
    NexusUI::ApplyStyle();
    bool w32 = ImGui_ImplWin32_Init(g_hwnd);
    bool gl  = w32 && InitOpenGLRendererForCurrentContext();
    Log("ImGui win32 init: %s, opengl2 init: %s", w32 ? "ok" : "FAILED", gl ? "ok" : "FAILED");

    SetLastError(0);
    g_origWndProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(g_hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(MenuWndProc)));
    Log("window procedure hook: %s (error %lu)", g_origWndProc ? "ok" : "FAILED", GetLastError());

    if (!w32 || !gl || !g_origWndProc) { g_initFailed = true; return; }
    g_ready = true;
    LoadUiPrefs();

    if (void* fn = GLProc("glDrawRangeElements", "glDrawRangeElementsEXT")) {
        MH_STATUS hs = MH_CreateHook(fn, reinterpret_cast<void*>(&HookDrawRangeElements),
                                     reinterpret_cast<void**>(&g_origDrawRangeElements));
        if (hs == MH_OK) hs = MH_EnableHook(fn);
        Log("hook glDrawRangeElements at %p: %s", fn, MH_StatusToString(hs));
    }
    Log("overlay ready");
}

static LRESULT CALLBACK MenuWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if ((msg == WM_KEYDOWN || msg == WM_KEYUP) && wp == static_cast<WPARAM>(MENU_KEY)) return 0;

    if (g_open && g_ready && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) && HotkeyCaptureKey(static_cast<int>(wp)))
        return 0;

    const bool mouse = (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST);
    unsigned int button = 0;
    bool down = false, up = false;
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_LBUTTONUP) button = 1u;
    if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK || msg == WM_RBUTTONUP) button = 2u;
    if (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK || msg == WM_MBUTTONUP) button = 4u;
    if (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK || msg == WM_XBUTTONUP)
        button = HIWORD(wp) == XBUTTON1 ? 8u : 16u;
    if (button) {
        up = msg == WM_LBUTTONUP || msg == WM_RBUTTONUP || msg == WM_MBUTTONUP || msg == WM_XBUTTONUP;
        down = !up;
    }
    bool forwardMouse = g_open;
    if (g_open && button) {
        if (g_menuMouseBlocked & button) {
            if (up) g_menuMouseBlocked &= ~button;
            forwardMouse = false;
        } else if (down) g_menuMouseDown |= button;
        else g_menuMouseDown &= ~button;
    }
    if (g_ready && (!mouse || forwardMouse) && (msg != WM_SETCURSOR || g_open))
        ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp);

    if (g_open && g_ready) {
        if ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg >= WM_KEYFIRST && msg <= WM_KEYLAST))
            return 0;
        if (msg == WM_SETCURSOR) return TRUE;
    }
    return CallWindowProcA(g_origWndProc, hwnd, msg, wp, lp);
}

static void LogBoolChange(const char* name, bool now, bool& prev)
{
    if (now == prev) return;
    prev = now;
    Log("%s: %s", name, now ? "on" : "off");
}

static void LogStateChanges()
{
    static bool seeded = false;
    static bool esp, boxes, mineWorkers, names, hp, espInView, water, dark, zoom;
    static bool cat[ESP_CAT_COUNT];
    static bool feat[32];
    static int  orient, side, fog, page;
    static float text;

    const int nFeat = g_allFeaturesCount < 32 ? g_allFeaturesCount : 32;

    if (!seeded) {
        seeded = true;
        esp = g_espOn; boxes = g_espBoxes; names = g_espNames; hp = g_hpBarsUserWant;
        espInView = g_espInView;
        mineWorkers = g_espMineWorkers;
        water = g_showWatermark; dark = g_darkMode; zoom = g_camZoomOn;
        for (int i = 0; i < ESP_CAT_COUNT; ++i) cat[i] = g_espShow[i];
        for (int i = 0; i < nFeat; ++i) feat[i] = g_allFeatures[i].toggle->enabled;
        orient = g_hpBarOrient; side = g_hpBarSide; fog = g_fogMode; page = g_page;
        text = g_espTextSize;
        Log("settings at start: esp=%d names=%d hpbars=%d fog=%s text=%.0f",
            esp, names, hp, FOG_MODE_NAMES[fog], text);
        return;
    }

    LogBoolChange("Enemy ESP", g_espOn, esp);
    LogBoolChange("ESP boxes", g_espBoxes, boxes);
    LogBoolChange("Gold mine workers", g_espMineWorkers, mineWorkers);
    LogBoolChange("Unit names", g_espNames, names);
    LogBoolChange("HP bars", g_hpBarsUserWant, hp);
    LogBoolChange("ESP for units in view", g_espInView, espInView);
    LogBoolChange("Watermark", g_showWatermark, water);
    LogBoolChange("Dark mode", g_darkMode, dark);
    LogBoolChange("Camera zoom override", g_camZoomOn, zoom);
    for (int i = 0; i < ESP_CAT_COUNT; ++i)
        LogBoolChange(ESP_CAT_NAMES[i], g_espShow[i], cat[i]);
    for (int i = 0; i < nFeat; ++i)
        LogBoolChange(g_allFeatures[i].name, g_allFeatures[i].toggle->enabled, feat[i]);

    if (g_hpBarOrient != orient) {
        orient = g_hpBarOrient;
        Log("HP bar orientation: %s", orient == HPBAR_VERTICAL ? "vertical" : "horizontal");
    }
    if (g_hpBarSide != side) {
        side = g_hpBarSide;
        Log("HP bar placement: %s", orient == HPBAR_VERTICAL ? (side ? "right" : "left")
                                                             : (side ? "below" : "above"));
    }
    if (g_fogMode != fog)  { fog = g_fogMode;  Log("Fog of war: %s", FOG_MODE_NAMES[fog]); }
    if (g_page != page)    { page = g_page;    Log("menu page: %d", page); }
    if (std::fabs(g_espTextSize - text) > 0.5f) { text = g_espTextSize; Log("Text size: %.0f", text); }
}

static void OnFrame(HDC hdc, const char* via)
{
    static bool loggedFirst = false;
    if (!loggedFirst) {
        loggedFirst = true;
        Log("game frames are going through %s (thread %lu)", via, GetCurrentThreadId());
    }

    if (g_initFailed || !wglGetCurrentContext()) return;
    if (!g_ready) InitOverlay(hdc);
    if (!g_ready) return;
    if (!g_rendererReady) {
        if (!InitOpenGLRendererForCurrentContext()) return;
    } else if (g_rendererContext != wglGetCurrentContext()) {
        Log("ERROR: active HGLRC %p does not match ImGui renderer HGLRC %p; skipping overlay frame",
            static_cast<void*>(wglGetCurrentContext()), static_cast<void*>(g_rendererContext));
        return;
    }
    ImGui::SetCurrentContext(g_imguiContext);

    CommitProjectionFrame();
    PollKeys();
    UpdateMatchState();
    TickCameraDistance();
    TickHpBarGating();
    LogStateChanges();
    const bool gameMenuVisible = g_matchId && GameMenuVisible();
    if (!gameMenuVisible) UpdateEnemyUnits();

    const bool hkToast = g_hkToast[0] && GetTickCount64() < g_hkToastUntil;
    const bool wantEsp = !gameMenuVisible && g_espOn && g_matchId && HasEspTargets();
    const bool wantWatermark = g_showWatermark && !gameMenuVisible;
    if (!g_open && !wantWatermark && !hkToast && !wantEsp) return;

    SavedGL saved;
    BeginMenuGL(saved);

    ImGui_ImplOpenGL2_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    g_espWinW = static_cast<int>(ImGui::GetIO().DisplaySize.x);
    g_espWinH = static_cast<int>(ImGui::GetIO().DisplaySize.y);
    ImGui::GetIO().MouseDrawCursor = g_open;
    NexusUI::Font(g_fontBody);
    if (hkToast) NexusUI::Badge(g_hkToast, wantWatermark && !g_open ? 50.0f : 12.0f);
    g_espMenuShown = false;
    if (g_open) {
        NexusUI::DrawMenu();
    } else if (wantWatermark) {
        char mark[64];
        std::snprintf(mark, sizeof(mark), "%s   /   Home", MENU_TITLE);
        NexusUI::Badge(mark, 12.0f);
    }
    if (wantEsp) DrawEnemyEsp();
    ImGui::PopFont();
    ImGui::Render();
    ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());

    EndMenuGL(saved);
}

static BOOL WINAPI HookWglSwap(HDC hdc)
{
    if (g_swapDepth == 0) OnFrame(hdc, "wglSwapBuffers");
    ++g_swapDepth;
    BOOL r = g_origWglSwap(hdc);
    --g_swapDepth;
    return r;
}

static BOOL WINAPI HookGdiSwap(HDC hdc)
{
    if (g_swapDepth == 0) OnFrame(hdc, "SwapBuffers");
    ++g_swapDepth;
    BOOL r = g_origGdiSwap(hdc);
    --g_swapDepth;
    return r;
}

static BOOL WINAPI HookLayerSwap(HDC hdc, UINT planes)
{
    if (g_swapDepth == 0) OnFrame(hdc, "wglSwapLayerBuffers");
    ++g_swapDepth;
    BOOL r = g_origLayerSwap(hdc, planes);
    --g_swapDepth;
    return r;
}

static void CreateHookLogged(void* target, void* detour, void** original, const char* name)
{
    if (!target) { Log("hook %s: function not found", name); return; }
    MH_STATUS st = MH_CreateHook(target, detour, original);
    Log("hook %s at %p: %s", name, target, MH_StatusToString(st));
}

static DWORD WINAPI SetupThread(LPVOID)
{
    Log("DLL loaded into the game (PID %lu), built %s %s. Waiting for Game.dll and opengl32.dll...",
        GetCurrentProcessId(), __DATE__, __TIME__);

    HMODULE gl = nullptr;
    while ((g_gameBase = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(GetModuleHandleA("Game.dll")))) == 0 ||
           (gl = GetModuleHandleA("opengl32.dll")) == nullptr)
        Sleep(250);
    if (!w3mem::Init()) { Log("w3mem: Game.dll not found"); return 0; }
    Log("Game.dll at %08X, opengl32.dll at %p, d3d8.dll %s", g_gameBase, static_cast<void*>(gl),
        GetModuleHandleA("d3d8.dll") ? "ALSO LOADED (is the game really in -opengl mode?)" : "not loaded");

    MH_STATUS st = MH_Initialize();
    Log("MinHook init: %s", MH_StatusToString(st));
    if (st != MH_OK) return 0;

    void* makeCurrent = reinterpret_cast<void*>(GetProcAddress(gl, "wglMakeCurrent"));
    void* wglSwap   = reinterpret_cast<void*>(GetProcAddress(gl, "wglSwapBuffers"));
    void* layerSwap = reinterpret_cast<void*>(GetProcAddress(gl, "wglSwapLayerBuffers"));
    void* gdiSwap   = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("gdi32.dll"), "SwapBuffers"));

    CreateHookLogged(makeCurrent, reinterpret_cast<void*>(&HookWglMakeCurrent),
                     reinterpret_cast<void**>(&g_origWglMakeCurrent), "wglMakeCurrent");
    CreateHookLogged(wglSwap, reinterpret_cast<void*>(&HookWglSwap), reinterpret_cast<void**>(&g_origWglSwap),
                     "wglSwapBuffers");
    if (layerSwap != wglSwap)
        CreateHookLogged(layerSwap, reinterpret_cast<void*>(&HookLayerSwap),
                         reinterpret_cast<void**>(&g_origLayerSwap), "wglSwapLayerBuffers");
    if (gdiSwap != wglSwap && gdiSwap != layerSwap)
        CreateHookLogged(gdiSwap, reinterpret_cast<void*>(&HookGdiSwap), reinterpret_cast<void**>(&g_origGdiSwap),
                         "SwapBuffers");

    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glLoadMatrixf")), reinterpret_cast<void*>(&HookLoadMatrixf),
                     reinterpret_cast<void**>(&g_origLoadMatrixf), "glLoadMatrixf");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glMultMatrixf")), reinterpret_cast<void*>(&HookMultMatrixf),
                     reinterpret_cast<void**>(&g_origMultMatrixf), "glMultMatrixf");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glLoadMatrixd")), reinterpret_cast<void*>(&HookLoadMatrixd),
                     reinterpret_cast<void**>(&g_origLoadMatrixd), "glLoadMatrixd");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glMultMatrixd")), reinterpret_cast<void*>(&HookMultMatrixd),
                     reinterpret_cast<void**>(&g_origMultMatrixd), "glMultMatrixd");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glFrustum")), reinterpret_cast<void*>(&HookFrustum),
                     reinterpret_cast<void**>(&g_origFrustum), "glFrustum");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glOrtho")), reinterpret_cast<void*>(&HookOrtho),
                     reinterpret_cast<void**>(&g_origOrtho), "glOrtho");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glMatrixMode")), reinterpret_cast<void*>(&HookMatrixMode),
                     reinterpret_cast<void**>(&g_origMatrixMode), "glMatrixMode");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glLoadIdentity")), reinterpret_cast<void*>(&HookLoadIdentity),
                     reinterpret_cast<void**>(&g_origLoadIdentity), "glLoadIdentity");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glViewport")), reinterpret_cast<void*>(&HookViewport),
                     reinterpret_cast<void**>(&g_origViewport), "glViewport");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glDrawElements")), reinterpret_cast<void*>(&HookDrawElements),
                     reinterpret_cast<void**>(&g_origDrawElements), "glDrawElements");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glDrawArrays")), reinterpret_cast<void*>(&HookDrawArrays),
                     reinterpret_cast<void**>(&g_origDrawArrays), "glDrawArrays");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glBegin")), reinterpret_cast<void*>(&HookBegin),
                     reinterpret_cast<void**>(&g_origBegin), "glBegin");
    CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(gl, "glCallList")), reinterpret_cast<void*>(&HookCallList),
                     reinterpret_cast<void**>(&g_origCallList), "glCallList");

    HMODULE user32 = GetModuleHandleA("user32.dll");
    if (user32) {
        CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(user32, "SetCursorPos")),
                         reinterpret_cast<void*>(&HookSetCursorPos),
                         reinterpret_cast<void**>(&g_origSetCursorPos), "SetCursorPos");
        CreateHookLogged(reinterpret_cast<void*>(GetProcAddress(user32, "ClipCursor")),
                         reinterpret_cast<void*>(&HookClipCursor),
                         reinterpret_cast<void**>(&g_origClipCursor), "ClipCursor");
    }

    st = MH_EnableHook(MH_ALL_HOOKS);
    Log("hooks enabled: %s. If no 'game frames' line follows, the game isn't drawing through OpenGL.",
        MH_StatusToString(st));
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_DETACH) {
        ResetGamePatches();
        g_camZoomOn = false;
        g_desiredCamDist = 0.0f;
        if (g_gameBase) {
            float def = CAMERA_DIST_DEFAULT;
            SafePatch(g_gameBase + CAMERA_DIST_OFFSET, &def, sizeof(float));
        }
    }
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);

        bool haveLog = false;
        char logDir[MAX_PATH];
        if (NexusSubdir("logs", logDir, sizeof(logDir))) {
            std::snprintf(g_logPath, MAX_PATH, "%s\\Nexus.log", logDir);
            FILE* f = std::fopen(g_logPath, "w");
            if (f) { std::fclose(f); haveLog = true; }
        }
        if (!haveLog && GetModuleFileNameA(inst, g_logPath, MAX_PATH)) {
            char* dot = std::strrchr(g_logPath, '.');
            if (dot) std::strcpy(dot, ".log");
            FILE* f = std::fopen(g_logPath, "w");
            if (f) { std::fclose(f); haveLog = true; }
        }
        if (!haveLog) {
            char tmp[MAX_PATH] = "";
            if (GetTempPathA(MAX_PATH, tmp)) {
                std::snprintf(g_logPath, MAX_PATH, "%sNexus.log", tmp);
                FILE* f = std::fopen(g_logPath, "w");
                if (f) { std::fclose(f); haveLog = true; }
            }
        }
        if (!haveLog) g_logPath[0] = '\0';
        Log("DllMain: attached, log at %s", g_logPath);

        HANDLE t = CreateThread(nullptr, 0, SetupThread, nullptr, 0, nullptr);
        if (t) CloseHandle(t);
    }
    return TRUE;
}

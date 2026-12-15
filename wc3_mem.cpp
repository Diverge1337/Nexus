#include "wc3_mem.h"
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace w3mem {

uint32_t g_gameBase = 0;
static WalkStats g_walk{};
const WalkStats& LastWalk() { return g_walk; }

bool Init()
{
    HMODULE h = GetModuleHandleA("Game.dll");
    if (!h) return false;
    g_gameBase = reinterpret_cast<uint32_t>(h);
    return true;
}

bool Readable(uint32_t a, uint32_t size)
{
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(a)), &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    const uint32_t start = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mbi.BaseAddress));
    return start + static_cast<uint32_t>(mbi.RegionSize) >= a + size;
}

static bool Rd(uint32_t a, void* o, SIZE_T n)
{
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(a)), o, n, &got)
           && got == n;
}

uint32_t Resolve(uint32_t base, const uint32_t* offsets, int n)
{
    if (n <= 0) return base;
    uint32_t v = 0;
    if (!Rd(base, &v, 4)) return 0;
    for (int i = n - 1; i > 0; --i) {
        if (!Rd(v + offsets[i], &v, 4)) return 0;
    }
    return v + offsets[0];
}

constexpr uint32_t GW_BASE = 0x00AB65F4;

uint32_t GameWar3()
{
    uint32_t gw = 0;
    return Rd(g_gameBase + GW_BASE, &gw, 4) ? gw : 0;
}

int LocalSlot()
{
    if (const uint32_t gw = GameWar3()) {
        uint16_t w = 0xFFFF;
        if (Rd(gw + 0x28, &w, 2) && w < 12) return w;
    }
    static const uint32_t ADDRS[] = { 0x00AB632C, 0x00AACAC9, 0x00AB83AD };
    for (uint32_t a : ADDRS) {
        uint8_t b = 0xFF;
        if (Rd(g_gameBase + a, &b, 1) && b < 12) return b;
    }
    return -1;
}

constexpr uint32_t M_BASE           = 0x00AB7788;
constexpr uint32_t VTABLE_UNIT      = 0x00931934;
constexpr uint32_t TAG_W3U          = 0x2B773375;

static uint32_t ResolveObject(uint32_t hpIdHi, uint32_t hpIdLo)
{
    uint32_t M = 0;
    if (!Rd(g_gameBase + M_BASE, &M, 4) || !M) return 0;

    const bool hi = (hpIdHi & 0x80000000u) != 0;
    const uint32_t tOff = hi ? 0x2Cu : 0x0Cu;
    const uint32_t idx  = hi ? (hpIdHi & 0x7FFFFFFFu) : hpIdHi;

    uint32_t tbl = 0, cnt = 0;
    if (!Rd(M + tOff, &tbl, 4) || !Rd(M + tOff + 0x10, &cnt, 4)) return 0;
    if (!tbl || idx >= cnt) return 0;

    uint32_t marker = 0, obj = 0;
    if (!Rd(tbl + idx * 8, &marker, 4) || marker != 0xFFFFFFFEu) return 0;
    if (!Rd(tbl + idx * 8 + 4, &obj, 4) || !obj) return 0;

    uint32_t pairLo = 0;
    if (!Rd(obj + 0x18, &pairLo, 4) || pairLo != hpIdLo) return 0;
    return obj;
}

static uint32_t AgentAt(uint32_t address)
{
    uint32_t link[2], state, agent;
    if (!Rd(address, link, sizeof(link)) || (link[0] & link[1]) == 0xffffffffu) return 0;
    const uint32_t object = ResolveObject(link[0], link[1]);
    if (!object || !Rd(object + 0x20, &state, 4) || state || !Rd(object + 0x54, &agent, 4)) return 0;
    return agent;
}

constexpr uint32_t VTABLE_HARVEST = 0x882f8c;
constexpr uint32_t VTABLE_WISP_HARVEST = 0x8ed8ec;
constexpr uint32_t VTABLE_ACOLYTE_HARVEST = 0x87f09c;
constexpr uint32_t VTABLE_ENTANGLE_CARGO = 0x8bcb04;

static uint32_t FindAbility(uint32_t unit, std::initializer_list<uint32_t> classes, uint32_t& type)
{
    uint32_t ability = AgentAt(unit + 0x1dc);
    for (int n = 0; ability && n < 512; ++n, ability = AgentAt(ability + 0x24)) {
        uint32_t vt;
        if (!Rd(ability, &vt, 4)) break;
        type = vt - g_gameBase;
        for (uint32_t expected : classes) if (type == expected) return ability;
    }
    return 0;
}

uint32_t GoldHarvestTarget(uint32_t worker)
{
    uint32_t type, flags;
    const uint32_t ability = FindAbility(worker,
        {VTABLE_HARVEST, VTABLE_WISP_HARVEST, VTABLE_ACOLYTE_HARVEST}, type);
    if (!ability || !Rd(ability + 0x20, &flags, 4)) return 0;
    constexpr uint32_t activeOrder = 0x1u;
    if (type == VTABLE_ACOLYTE_HARVEST) {
        if (flags & 0x180u) return AgentAt(ability + 0x74);
        const uint32_t order = (flags & activeOrder) ? AgentAt(worker + 0x19c) : 0;
        return order ? AgentAt(order + 0x58) : 0;
    }
    constexpr uint32_t lumber = 0x80u, queued = 0x8000u, wispHarvest = 0x100u;
    const uint32_t active = activeOrder | (type == VTABLE_HARVEST ? queued : wispHarvest);
    if (!(flags & active) || (flags & lumber)) return 0;
    return AgentAt(ability + 0x180);
}

void ReadEntangledWorkers(uint32_t mine, std::vector<uint32_t>& workers)
{
    workers.clear();
    uint32_t type;
    const uint32_t ability = FindAbility(mine, {VTABLE_ENTANGLE_CARGO}, type);
    if (!ability) return;
    for (int i = 0; i < 10; ++i) {
        if (uint32_t worker = AgentAt(ability + 0x84 + 12 * i)) workers.push_back(worker);
    }
}

bool ReadHeroSkills(uint32_t unit, std::vector<HeroSkill>& out)
{
    out.clear();
    uint32_t hero = 0, ids[5] = {}, link[2] = {};
    if (!unit || !Rd(unit + 0x1f0, &hero, 4) || !hero ||
        !Rd(hero + 0xf4, ids, sizeof(ids)) || !Rd(unit + 0x1dc, link, sizeof(link))) return false;
    for (int n = 0; n < 512 && (link[0] & link[1]) != 0xffffffffu; ++n) {
        const uint32_t object = ResolveObject(link[0], link[1]);
        uint32_t state = 1, ability = 0, next[2] = {}, rawcode = 0, level = 0;
        if (!object || !Rd(object + 0x20, &state, 4) || state ||
            !Rd(object + 0x54, &ability, 4) || !ability ||
            !Rd(ability + 0x24, next, sizeof(next)) ||
            !Rd(ability + 0x34, &rawcode, 4) || !Rd(ability + 0x50, &level, 4)) return false;
        for (uint32_t id : ids) {
            if (id && id == rawcode && level < 100) {
                bool duplicate = false;
                for (const auto& skill : out) if (skill.rawcode == id) duplicate = true;
                if (!duplicate) out.push_back({ id, level + 1 });
            }
        }
        link[0] = next[0]; link[1] = next[1];
    }
    return (link[0] & link[1]) == 0xffffffffu;
}

static bool WalkTable(uint32_t tablePtr, uint32_t count, std::vector<UnitRef>& out)
{
    if (!count) return true;
    if (!tablePtr || count > 0x400000u) { ++g_walk.skippedTables; return true; }

    static uint32_t block[2 * 4096];
    uint32_t blockStart = 0, blockLen = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (i >= blockStart + blockLen) {
            blockStart = i;
            blockLen   = count - i < 4096 ? count - i : 4096;
            if (!Rd(tablePtr + i * 8, block, blockLen * 8)) break;
        }
        const uint32_t markerAddr = tablePtr + i * 8;
        const uint32_t marker     = block[(i - blockStart) * 2];
        const uint32_t companion  = block[(i - blockStart) * 2 + 1];
        if (marker != 0xFFFFFFFEu) continue;
        ++g_walk.inUse;
        if (!companion) continue;

        uint32_t tag = 0;
        if (!Rd(companion + 0x10, &tag, 4) || tag != TAG_W3U) continue;
        ++g_walk.w3u;

        UnitRef u{};
        uint32_t vt = 0;
        if (!Rd(companion + 0x54, &u.unit, 4) || !u.unit) continue;
        if (!Rd(u.unit, &vt, 4) || vt != g_gameBase + VTABLE_UNIT) continue;
        ++g_walk.unitVt;

        u.tableAddr = markerAddr;
        u.entryAddr = markerAddr + 4;
        u.companion = companion;

        uint32_t rawOwner = 0, slot58 = 0, unitFlags = 0;
        if (!Rd(u.unit + 0x24, &rawOwner, 4)) continue;
        if (!Rd(u.unit + 0x5c, &unitFlags, 4)) continue;
        u.dead  = (rawOwner & 0x80000000u) != 0 || (unitFlags & 0x100u) != 0;
        u.owner = Rd(u.unit + 0x58, &slot58, 4) ? static_cast<int>(slot58 & 0xFF)
                                                : static_cast<int>(rawOwner & 0xFF);

        if (!Rd(u.unit + 0x30,  &u.typeId, 4)) continue;
        if (!Rd(u.unit + 0x284, &u.x, 4)) continue;
        if (!Rd(u.unit + 0x288, &u.y, 4)) continue;
        if (!Rd(u.unit + 0x28C, &u.z, 4)) continue;
        if (!Rd(u.unit + 0x290, &u.facing, 4)) continue;

        uint32_t hpHi = 0, hpLo = 0;
        if (Rd(u.unit + 0xA0, &hpHi, 4) && Rd(u.unit + 0xA4, &hpLo, 4))
            u.hpObject = ResolveObject(hpHi, hpLo);
        if (u.hpObject) {
            ++g_walk.withHp;
            Rd(u.hpObject + 0x78, &u.hp, 4);
            Rd(u.hpObject + 0x84, &u.maxHp, 4);
        }
        out.push_back(u);
    }
    return true;
}

bool EnumerateUnits(std::vector<UnitRef>& out)
{
    out.clear();
    g_walk = WalkStats{};
    uint32_t M = 0;
    if (!Rd(g_gameBase + M_BASE, &M, 4) || !M) return false;
    g_walk.manager = M;
    uint32_t normTbl = 0, normCnt = 0, hiTbl = 0, hiCnt = 0;
    if (!Rd(M + 0x0C, &normTbl, 4) || !Rd(M + 0x1C, &normCnt, 4)) return false;
    if (!Rd(M + 0x2C, &hiTbl,   4) || !Rd(M + 0x3C, &hiCnt,   4)) return false;
    g_walk.normCount = normCnt;
    g_walk.hiCount   = hiCnt;
    WalkTable(normTbl, normCnt, out);
    WalkTable(hiTbl,   hiCnt,   out);
    return true;
}

// ------ players, alliances ------
uint32_t PlayerObject(int slot)
{
    if (slot < 0 || slot > 15) return 0;
    const uint32_t gw = GameWar3();
    uint32_t p = 0;
    return (gw && Rd(gw + 0x58 + static_cast<uint32_t>(slot) * 4, &p, 4)) ? p : 0;
}

uint16_t VisionSet(int slot)
{
    const uint32_t p = PlayerObject(slot);
    uint16_t v = 0;
    return (p && Rd(p + 0x2E0, &v, 2)) ? v : 0;
}

bool AllianceMask(int slot, int type, uint32_t& mask)
{
    mask = 0;
    const uint32_t p = PlayerObject(slot);
    uint32_t A = 0;
    if (!p || !Rd(p + 0x38, &A, 4) || !A) return false;
    const uint32_t ref = A + 0x38 + static_cast<uint32_t>(type) * 0x10;
    uint32_t id1 = 0, id2 = 0;
    if (!Rd(ref + 8, &id1, 4) || !Rd(ref + 0xC, &id2, 4)) return false;
    const uint32_t o = ResolveObject(id1, id2);
    return o && Rd(o + 0x78, &mask, 4);
}

// ------ visibility ------
bool ReadVision(int slot, Vision& v)
{
    v = Vision{};
    v.slot      = slot;
    v.visionSet = VisionSet(slot);
    const uint32_t gw = GameWar3();
    uint32_t F = 0;
    if (!gw || !Rd(gw + 0x34, &F, 4) || !F) return false;
    uint32_t black = 0, fog = 0;
    v.fogOk = Rd(F + 0x60, &v.width, 4) && Rd(F + 0x6C, &v.height, 4) && Rd(F + 0x68, &v.rowShift, 4) &&
              Rd(F + 0x30, &v.gridVis, 4) && Rd(F + 0x2C, &v.gridBlk, 4) &&
              Rd(F + 0x48, &v.originX, 4) && Rd(F + 0x44, &v.originY, 4) &&
              Rd(F + 0x70, &v.scaleX, 4) && Rd(F + 0x74, &v.scaleY, 4) &&
              Rd(F + 0x10, &black, 4) && Rd(F + 0x14, &fog, 4) &&
              v.width > 0 && v.height > 0 && v.rowShift >= 0 && v.rowShift < 16 && v.gridVis && v.gridBlk;
    v.mode = (black ? 1 : 0) | (fog ? 2 : 0);
    return v.fogOk;
}

// Fog state at a point for v.slot: 4 visible, 2 fogged, 1 masked.
static int FogState(const Vision& v, float x, float y)
{
    static const int STATES[4][3] = { {4, 4, 4}, {4, 4, 1}, {4, 2, 2}, {4, 2, 1} };
    auto cell = [](float f, int32_t hi) {
        const int32_t c = static_cast<int32_t>(std::floor(f));
        return c < 0 ? 0 : (c > hi ? hi : c);
    };
    const int32_t cx  = cell((x - v.originX) * v.scaleX, v.width - 1);
    const int32_t cy  = cell((y - v.originY) * v.scaleY, v.height - 1);
    const uint32_t idx = (static_cast<uint32_t>(cy) << v.rowShift) + static_cast<uint32_t>(cx);
    uint16_t vis = 0, blk = 0;
    Rd(v.gridVis + idx * 2, &vis, 2);
    Rd(v.gridBlk + idx * 2, &blk, 2);
    const uint32_t visBits = vis | 0xF000u;
    const uint32_t blkBits = blk & 0x0FFFu;
    const uint32_t bit = 1u << v.slot;
    const int* tri = STATES[v.mode & 3];
    if (visBits & bit) return tri[0];
    if (bit & ~blkBits) return tri[1];
    return tri[2];
}

// Slots that detect this (invisible) unit: resolve(+130, +134) -> +54 -> D, D+24.
static uint32_t DetectMask(uint32_t unit)
{
    uint32_t a = 0, b = 0;
    if (!Rd(unit + 0x130, &a, 4) || !Rd(unit + 0x134, &b, 4) || (a & b) == 0xFFFFFFFFu) return 0;
    const uint32_t c = ResolveObject(a, b);
    uint32_t c20 = 1, D = 0, mask = 0;
    if (!c || !Rd(c + 0x20, &c20, 4) || c20 != 0) return 0;
    if (!Rd(c + 0x54, &D, 4) || !D) return 0;
    return Rd(D + 0x24, &mask, 4) ? mask : 0;
}

bool UnitVisible(const Vision& v, uint32_t unit, float x, float y)
{
    if (v.slot < 0 || v.slot > 15) return false;
    uint32_t own = 0, flags = 0, always1 = 0, always2 = 0;
    Rd(unit + 0x58, &own, 4);
    Rd(unit + 0x5C, &flags, 4);
    own &= 0xFF;
    const bool invisible = (flags & 0x01000000u) != 0;
    const bool hidden = invisible && own < 16 && ((v.visionSet >> own) & 1u) == 0 &&
                        (DetectMask(unit) & v.visionSet) == 0;
    bool vis = !hidden && v.fogOk && FogState(v, x, y) == 4;
    if (!vis && Rd(unit + 0x148, &always1, 4) && Rd(unit + 0x14C, &always2, 4) &&
        (((always1 | always2) >> v.slot) & 1u))
        vis = true;
    return vis;
}

// ------ camera ------
static bool ReadCameraStruct(uint32_t& s)
{
    uint32_t v = 0;
    if (!Rd(g_gameBase + 0x00AB4FA8, &v, 4) || !v) return false;
    if (!Rd(v + 0x38, &v, 4) || !v) return false;
    if (!Rd(v + 0x10, &v, 4) || !v) return false;
    if (!Rd(v + 0x1C, &v, 4) || !v) return false;
    s = v;
    return true;
}

bool ReadCamera(CameraState& c)
{
    uint32_t s = 0;
    if (!ReadCameraStruct(s)) return false;
    c.structAddr = s;
    if (!Rd(s + 0x1C, &c.eye[0],    4)) return false;
    if (!Rd(s + 0x20, &c.eye[1],    4)) return false;
    if (!Rd(s + 0x24, &c.eye[2],    4)) return false;
    if (!Rd(s + 0x44, &c.target[0], 4)) return false;
    if (!Rd(s + 0x48, &c.target[1], 4)) return false;
    if (!Rd(s + 0x4C, &c.target[2], 4)) return false;
    if (!Rd(s + 0x6C, &c.distance,  4)) return false;
    if (!Rd(s + 0xF4, &c.fov,       4)) return false;
    if (!Rd(s + 0xCC, &c.aoa,       4)) return false;
    if (!Rd(s + 0x144, &c.rotation, 4)) return false;
    return true;
}

} 

#pragma once
#include <cstdint>
#include <windows.h>
#include <vector>

namespace w3mem {

extern uint32_t g_gameBase;
bool  Init();
bool  Readable(uint32_t a, uint32_t size = 4);

uint32_t Resolve(uint32_t base, const uint32_t* offsets, int n);

// ------ local player ------
int LocalSlot();   

// ---- players, alliances, vision (GameWar3 = [Game.dll+AB65F4]) -------------

uint32_t GameWar3();
uint32_t PlayerObject(int slot);                       // [GW+58+slot*4], slot 0..15
uint16_t VisionSet(int slot);                          // word [player+2E0]: slots whose vision it uses
bool     AllianceMask(int slot, int type, uint32_t& mask);   // type 0 = allied; bit N = toward slot N

// ------ object manager ------
struct UnitRef {
    uint32_t tableAddr;   // marker cell (0xFFFFFFFE when in use)
    uint32_t entryAddr;   // markerAddr + 4 -> companion pointer
    uint32_t companion;   // vtable Game.dll+9520D4, +10 == '+w3u'
    uint32_t unit;        // vtable Game.dll+931934
    uint32_t hpObject;    // vtable Game.dll+952DEC (0 if not resolvable)
    uint32_t typeId;      // rawcode from unit+30
    int      owner;       // 0..15, unit+58 (what the game itself reads)
    bool     dead;        // unit+24 high bit or unit+5c death flag (0x100)
    float    x, y, z;     // unit+284/288/28C
    float    facing;      // unit+290
    float    hp, maxHp;   // HP companion +78 / +84
};

bool EnumerateUnits(std::vector<UnitRef>& out);
uint32_t GoldHarvestTarget(uint32_t worker);
void ReadEntangledWorkers(uint32_t mine, std::vector<uint32_t>& workers);

struct HeroSkill { uint32_t rawcode; uint32_t level; };
bool ReadHeroSkills(uint32_t unit, std::vector<HeroSkill>& out);

struct WalkStats {
    uint32_t manager;            // [Game.dll+AB7788]
    uint32_t normCount, hiCount; // [M+1C], [M+3C]
    int inUse;                   // cells marked FFFFFFFE
    int w3u;                     // whose object has '+w3u' at +10
    int unitVt;                  // whose +54 is a unit (vtable Game.dll+931934)
    int withHp;                  // whose HP object resolved
    int skippedTables;           // tables not walked (null pointer or absurd count)
};
const WalkStats& LastWalk();

// ------ visibility (same rule as the game's IsUnitVisible) ------
struct Vision {
    int      slot;
    uint16_t visionSet;
    bool     fogOk;
    uint32_t gridVis, gridBlk;
    int32_t  width, height, rowShift;
    float    originX, originY, scaleX, scaleY;
    int      mode;
};
bool ReadVision(int slot, Vision& v);
bool UnitVisible(const Vision& v, uint32_t unit, float x, float y);

// ------ camera ------
struct CameraState {
    float eye[3];
    float target[3];
    float distance; 
    float fov;
    float aoa;
    float rotation;
    uint32_t structAddr;
};

bool ReadCamera(CameraState& out);

} 

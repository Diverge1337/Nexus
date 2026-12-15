#pragma once
#include "patch.h"
static FeatureToggle g_featMaphack = { {
    { 0x36143C, "\x00",       1, "Maphack:minimap" },
    { 0x3A159B, "\x90\x90",  2, "Maphack:main-dots" },
    { 0x361176, "\xEB",       1, "Maphack:main-creeps" },
}, 3 };

static FeatureToggle g_featRevealInvisibles = { {
    { 0x399A98, "\xEB", 1, "RevealInvisibles" },
}, 1 };

static FeatureToggle g_featRevealIllusions = { {
    { 0x282A5C, "\x40\xC3", 2, "RevealIllusions" },
}, 1 };

static FeatureToggle g_featClickableUnits = { {
    { 0x2851B2, "\xEB", 1, "ClickableUnits" },
    { 0x2026DC, "\x90\x90\x90\x90\x90\x90", 6, "Skills:jz" },
    { 0x0C838D, "\x8C", 1, "Skills:flag" },
    { 0x28E1DE, "\xEB", 1, "Skills:jnz" },
    { 0x34F2A8, "\x90\x90", 2, "Skills:cmp1" },
    { 0x34F2E9, "\x00", 1, "Skills:cmp2" },
    { 0x34DDA2, "\xB8\xC8\x00\x00\x00\x90", 6, "Trade:1" },
    { 0x34DDAA, "\xB8\x64\x00\x00\x00\x90", 6, "Trade:2" },
    { 0x35FA4A, "\x90\x90", 2, "Trade:3" },
}, 9 };

static FeatureToggle g_featShowPings = { {
    { 0x43EE96, "\x3B", 1, "Pings:1" },
    { 0x43EE99, "\x85", 1, "Pings:2" },
    { 0x43EEA9, "\x3B", 1, "Pings:3" },
    { 0x43EEAC, "\x85", 1, "Pings:4" },
}, 4 };

static FeatureToggle g_featShowMissiles = { {
    { 0x38E9F1, "\xFF", 1, "ShowMissiles" },
}, 1 };

static FeatureToggle g_featShowRallyPoints = { {
    { 0x04B7D3, "\x90\x90", 2, "ShowRallyPoints" },
}, 1 };

static FeatureToggle g_featShowRunes = { {
    { 0x3A14DB, "\xEB", 1, "ShowRunes" },
}, 1 };

static FeatureToggle g_featBypassAH = { {
    { 0x3C639C, "\xB8", 1, "BypassAH:1" },
    { 0x3C63A1, "\xEB", 1, "BypassAH:2" },
    { 0x3CB872, "\xEB", 1, "BypassAH:3" },
}, 3 };

//-------------- fog-of-war cycling --------------//

enum FogMode { FOG_STANDARD = 0, FOG_SHARED, FOG_NONE, FOG_MODE_COUNT };

static const PatchSite FOG_A[] = {
    { 0x74C9F1, "\x8B\x54\x24\x28\x52",    5, "FogA:standard" },
    { 0x74C9F1, "\x68\xFF\x00\x00\x00",     5, "FogA:shared"   },
    { 0x74C9F1, "\x8B\x14\x24\x90\x52",     5, "FogA:none"     },
};
static const PatchSite FOG_B[] = {
    { 0x3564B8, "\x66\x23\xC2",             3, "FogB:standard" },
    { 0x3564B8, "\x66\x21\xC0",             3, "FogB:shared"   },
    { 0x3564B8, "\x66\x09\xD0",             3, "FogB:none"     },
};
static const char* const FOG_MODE_NAMES[] = { "Standard", "Shared", "None" };

static int g_fogMode = FOG_STANDARD;

inline bool SetFogMode(int mode)
{
    if (mode < 0 || mode >= FOG_MODE_COUNT) return false;
    if (!g_gameBase || !g_matchId) return false;

    bool ok = true;
    ok &= SafePatch(g_gameBase + FOG_A[mode].offset,
                     FOG_A[mode].patchBytes, FOG_A[mode].len);
    ok &= SafePatch(g_gameBase + FOG_B[mode].offset,
                     FOG_B[mode].patchBytes, FOG_B[mode].len);
    if (ok) {
        g_fogMode = mode;
        Log("Fog mode set to %s", FOG_MODE_NAMES[mode]);
    }
    return ok;
}

inline void CycleFogMode()
{
    SetFogMode((g_fogMode + 1) % FOG_MODE_COUNT);
}



struct NamedToggle {
    const char*    name;
    FeatureToggle* toggle;
};

static NamedToggle g_allFeatures[] = {
    { "Maphack",               &g_featMaphack          },
    { "Reveal Invisibles",     &g_featRevealInvisibles },
    { "Reveal Illusions",      &g_featRevealIllusions  },
    { "Clickable Units",       &g_featClickableUnits   },
    { "Show Enemy Pings",      &g_featShowPings        },
    { "Show Missiles",         &g_featShowMissiles     },
    { "Show Rally Points",     &g_featShowRallyPoints  },
    { "Show Runes",            &g_featShowRunes        },
};
static const int g_allFeaturesCount =
    static_cast<int>(sizeof(g_allFeatures) / sizeof(g_allFeatures[0]));

inline void ResetGamePatches()
{
    for (int i = 0; i < g_allFeaturesCount; ++i)
        DisableFeature(*g_allFeatures[i].toggle);
    SetFogMode(FOG_STANDARD);
}

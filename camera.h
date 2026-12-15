#pragma once

#include "patch.h"
#include <algorithm>

static const uint32_t CAMERA_DIST_OFFSET = 0x93645C;

static const float CAMERA_DIST_MIN     = 250.0f;
static const float CAMERA_DIST_MAX     = 3050.0f;
static const float CAMERA_DIST_DEFAULT = 1650.0f;


static float g_desiredCamDist = 0.0f;

inline float ReadCameraDistance()
{
    if (g_desiredCamDist > 0.0f) return g_desiredCamDist;
    float val = CAMERA_DIST_DEFAULT;
    if (g_gameBase)
        ReadMem(g_gameBase + CAMERA_DIST_OFFSET, &val, sizeof(val));
    return val;
}

inline bool SetCameraDistance(float dist)
{
    if (!g_gameBase) return false;

    if (dist < CAMERA_DIST_MIN) dist = CAMERA_DIST_MIN;
    if (dist > CAMERA_DIST_MAX) dist = CAMERA_DIST_MAX;

    g_desiredCamDist = dist;
    

    SafePatch(g_gameBase + CAMERA_DIST_OFFSET, &dist, sizeof(float));

    Log("Camera distance set to %.0f", dist);
    return true;
}


inline bool WriteGameFloat(uint32_t addr, float val)
{
    if (!addr) return false;
    DWORD oldProt = 0;
    auto* target = reinterpret_cast<float*>(static_cast<uintptr_t>(addr));
    if (!VirtualProtect(target, sizeof(float), PAGE_READWRITE, &oldProt))
        return false;
    *target = val;
    DWORD tmp = 0;
    VirtualProtect(target, sizeof(float), oldProt, &tmp);
    return true;
}


inline void TickCameraDistance()
{
    if (g_desiredCamDist <= 0.0f || !g_gameBase || !g_matchId) return;
    float current = 0.0f;
    ReadMem(g_gameBase + CAMERA_DIST_OFFSET, &current, sizeof(current));
    if (std::fabs(current - g_desiredCamDist) > 0.5f)
        SafePatch(g_gameBase + CAMERA_DIST_OFFSET, &g_desiredCamDist, sizeof(float));
}

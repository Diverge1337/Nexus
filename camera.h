#pragma once

#include "patch.h"
#include <algorithm>

static const uint32_t CAMERA_DIST_OFFSET = 0x93645C;

static const float CAMERA_DIST_MIN     = 250.0f;
static const float CAMERA_DIST_MAX     = 3050.0f;
static const float CAMERA_DIST_DEFAULT = 1650.0f;


static bool g_cameraPending = false;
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
    g_cameraPending = g_matchId != 0;
    

    SafePatch(g_gameBase + CAMERA_DIST_OFFSET, &dist, sizeof(float));

    Log("Camera distance set to %.0f", dist);
    return true;
}


inline void TickCameraDistance(bool ready)
{
    static uint32_t lastMatch = 0;
    if (lastMatch != g_matchId) {
        lastMatch = g_matchId;
        g_cameraPending = g_matchId && g_desiredCamDist > 0.0f;
    }
    if (!g_gameBase || !ready) return;
    if (g_cameraPending) {
        uint32_t ui = 0, camera = 0;
        if (!ReadMem(g_gameBase + 0xAB4F80, &ui, 4) || !ui ||
            !ReadMem(ui + 0x254, &camera, 4) || !camera || !w3mem::Readable(camera, 0x110)) return;
        using SetField = void (__thiscall *)(void*, int, float, float, int);
        auto setField = reinterpret_cast<SetField>(g_gameBase + 0x305A60);
        const float distance = g_desiredCamDist > 0.0f ? g_desiredCamDist : CAMERA_DIST_DEFAULT;
        setField(reinterpret_cast<void*>(camera), 0, distance, 0.0f, 1);
        g_cameraPending = false;
    }
    if (g_desiredCamDist <= 0.0f) return;
    float current = 0.0f;
    ReadMem(g_gameBase + CAMERA_DIST_OFFSET, &current, sizeof(current));
    if (std::fabs(current - g_desiredCamDist) > 0.5f)
        SafePatch(g_gameBase + CAMERA_DIST_OFFSET, &g_desiredCamDist, sizeof(float));
}

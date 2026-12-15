// Depends on: g_gameBase (uint32_t, from wc3.cpp)
//             ReadMem()  (from wc3.cpp)
//             Log()      (from wc3.cpp)


#pragma once
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h> 
#include <cstdint>
#include <cstring>


extern uint32_t g_gameBase;
extern uint32_t g_matchId;
bool ReadMem(uint32_t addr, void* out, SIZE_T size);
void Log(const char* fmt, ...);


inline bool SafePatch(uint32_t addr, const void* bytes, size_t len)
{
    if (!addr || !bytes || !len || len > 64) return false;
    HMODULE mod = reinterpret_cast<HMODULE>(static_cast<uintptr_t>(g_gameBase));
    MODULEINFO mi{};
    if (!GetModuleInformation(GetCurrentProcess(), mod, &mi, sizeof(mi))) {
        Log("SafePatch: GetModuleInformation failed for base %08X", g_gameBase);
        return false;
    }
    uintptr_t imgEnd = static_cast<uintptr_t>(g_gameBase) + mi.SizeOfImage;
    if (addr < g_gameBase || static_cast<uintptr_t>(addr) + len > imgEnd) {
        Log("SafePatch: %08X+%zu outside Game.dll [%08X..%08X)",
            addr, len, g_gameBase, static_cast<uint32_t>(imgEnd));
        return false;
    }

    DWORD oldProt = 0;
    auto* target = reinterpret_cast<LPVOID>(static_cast<uintptr_t>(addr));
    if (!VirtualProtect(target, len, PAGE_EXECUTE_READWRITE, &oldProt)) {
        Log("SafePatch: VirtualProtect failed at %08X (err %lu)", addr, GetLastError());
        return false;
    }

    std::memcpy(target, bytes, len);

    DWORD tmp = 0;
    VirtualProtect(target, len, oldProt, &tmp);
    return true;
}



struct PatchSite {
    uint32_t    offset;
    const char* patchBytes;
    uint8_t     len;
    const char* name;
};

inline bool ValidateAndApply(const PatchSite* sites, int count)
{
    for (int i = 0; i < count; ++i) {
        uint32_t addr = g_gameBase + sites[i].offset;
        uint8_t buf[16];
        if (sites[i].len > sizeof(buf)) return false;
        if (!ReadMem(addr, buf, sites[i].len)) {
            Log("ValidateAndApply: '%s' unreadable at %08X", sites[i].name, addr);
            return false;
        }
    }
    bool ok = true;
    for (int i = 0; i < count; ++i)
        ok &= SafePatch(g_gameBase + sites[i].offset,
                         sites[i].patchBytes, sites[i].len);
    return ok;
}

static const int TOGGLE_MAX_SITES = 24;
static const int TOGGLE_MAX_BYTES = 16;

struct FeatureToggle {
    PatchSite sites[TOGGLE_MAX_SITES];
    int       count;
    bool      enabled;
    bool      validated;
    uint8_t   savedOriginal[TOGGLE_MAX_SITES][TOGGLE_MAX_BYTES];
};

inline bool EnableFeature(FeatureToggle& f)
{
    if (f.enabled) return true;
    if (!g_gameBase) return false;

    if (!f.validated) {
        for (int i = 0; i < f.count; ++i) {
            if (f.sites[i].len > TOGGLE_MAX_BYTES) return false;
            if (!ReadMem(g_gameBase + f.sites[i].offset,
                         f.savedOriginal[i], f.sites[i].len)) {
                Log("EnableFeature: can't read '%s' at %08X",
                    f.sites[i].name, g_gameBase + f.sites[i].offset);
                return false;
            }
        }
        f.validated = true;
    }

    for (int i = 0; i < f.count; ++i) {
        if (!SafePatch(g_gameBase + f.sites[i].offset, f.sites[i].patchBytes, f.sites[i].len)) {
            Log("EnableFeature: failed '%s'; restoring earlier sites", f.sites[i].name);
            for (int j = i - 1; j >= 0; --j)
                if (!SafePatch(g_gameBase + f.sites[j].offset, f.savedOriginal[j], f.sites[j].len))
                    Log("EnableFeature: rollback failed for '%s'", f.sites[j].name);
            return false;
        }
    }
    f.enabled = true;
    return true;
}

inline bool DisableFeature(FeatureToggle& f)
{
    if (!f.enabled || !f.validated) return false;
    bool ok = true;
    for (int i = 0; i < f.count; ++i)
        if (!SafePatch(g_gameBase + f.sites[i].offset, f.savedOriginal[i], f.sites[i].len)) {
            Log("DisableFeature: failed to restore '%s'", f.sites[i].name);
            ok = false;
        }
    if (!ok) return false;
    f.enabled = false;
    return true;
}

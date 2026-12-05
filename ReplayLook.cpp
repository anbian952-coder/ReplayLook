// ReplayLook.asi - v11 (reviewed / optimized)
//
// Keeps the player's own MetaPed appearance alive during RDR2 mission replay,
// fully automatic, no hotkeys (F6 is photo mode in RDR2).
//
// What changed vs v10:
//   * deferred verification - the old code read the ped one instruction after
//     _APPLY_SHOP_ITEM_TO_PED, which always reads 0 (metaped needs a frame), so the
//     tag fallback ran *every* time and rebuilt the ped 3x. Now the result is checked
//     on a later tick, and the tag path only runs when the shop path really failed.
//   * component count comes from _GET_NUM_COMPONENTS_IN_PED instead of "3 misses in a row",
//     so a single empty index no longer truncates the scan.
//   * log rotates at 512 KB, unused natives removed, fewer _UPDATE_PED_VARIATION calls.

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>

typedef uint64_t u64;
typedef uint32_t u32;
typedef int32_t  i32;

// ------------------------------------------------------------------ log
static char g_logPath[MAX_PATH] = {0};

static void logInit(HMODULE self) {
    char mod[MAX_PATH] = {0};
    GetModuleFileNameA(self, mod, MAX_PATH);
    char* slash = strrchr(mod, '\\');
    if (slash) *(slash + 1) = 0;
    lstrcpynA(g_logPath, mod, MAX_PATH);
    lstrcatA(g_logPath, "ReplayLook.log");
}

static void logRotate(void) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExA(g_logPath, GetFileExInfoStandard, &fad)) return;
    if (fad.nFileSizeLow < 512u * 1024u) return;
    char old[MAX_PATH];
    lstrcpynA(old, g_logPath, MAX_PATH);
    lstrcatA(old, ".old");
    DeleteFileA(old);
    MoveFileA(g_logPath, old);
}

static void logf(const char* fmt, ...) {
    if (!g_logPath[0]) return;
    char buf[1024];
    SYSTEMTIME st; GetLocalTime(&st);
    int n = sprintf_s(buf, sizeof(buf), "[%02d:%02d:%02d.%03d] ",
                      st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt);
    vsprintf_s(buf + n, sizeof(buf) - n, fmt, ap);
    va_end(ap);
    int len = (int)strlen(buf);
    buf[len++] = '\r'; buf[len++] = '\n';
    HANDLE h = CreateFileA(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) { DWORD w = 0; WriteFile(h, buf, (DWORD)len, &w, NULL); CloseHandle(h); }
}

// ------------------------------------------------------------------ ScriptHook
static void (*p_nativeInit)(u64) = nullptr;
static void (*p_nativePush64)(u64) = nullptr;
static u64* (*p_nativeCall)(void) = nullptr;
static void (*p_scriptRegister)(HMODULE, void (*)(void)) = nullptr;
static void (*p_scriptWait)(u32) = nullptr;

// ------------------------------------------------------------------ natives (only what is used)
static const u64 N_PLAYER_PED_ID            = 0x096275889B8E0EE0ULL; // PLAYER::PLAYER_PED_ID
static const u64 N_PLAYER_ID                = 0x217E9DC48139933DULL; // PLAYER::PLAYER_ID
static const u64 N_IS_PLAYER_CONTROL_ON     = 0x7964097FCE4C244BULL; // PLAYER::IS_PLAYER_CONTROL_ON
static const u64 N_GET_MISSION_FLAG         = 0xB15CD1CF58771DE1ULL; // MISC::GET_MISSION_FLAG
static const u64 N_GET_GAME_TIMER           = 0x4F67E8ECA7D3F667ULL; // MISC::GET_GAME_TIMER
static const u64 N_UPDATE_PED_VARIATION     = 0xCC8CA3E88256E58FULL; // PED::_UPDATE_PED_VARIATION
static const u64 N_GET_META_PED_ASSET_GUIDS = 0xA9C28516A6DC9D56ULL; // PED::GET_META_PED_ASSET_GUIDS
static const u64 N_GET_META_PED_ASSET_TINT  = 0xE7998FEC53A33BBEULL; // PED::GET_META_PED_ASSET_TINT
static const u64 N_SET_META_PED_TAG         = 0xBC6DF00D7A4A6819ULL; // PED::_SET_META_PED_TAG
static const u64 N_GET_COMP_CATEGORY        = 0xCCB97B51893C662FULL; // PED::_GET_PED_COMPONENT_CATEGORY_BY_INDEX
static const u64 N_NUM_COMPONENTS           = 0x90403E8107B60E81ULL; // PED::_GET_NUM_COMPONENTS_IN_PED
static const u64 N_ACTIVE_COMPONENTS_UPDATED= 0xAAB86462966168CEULL; // PED::_SET_ACTIVE_META_PED_COMPONENTS_UPDATED
static const u64 N_RESET_COMPONENTS         = 0x0BFA1BD465CDFEFDULL; // PED::_RESET_PED_COMPONENTS
static const u64 N_GET_SHOP_ITEM_AT_INDEX   = 0x77BA37622E22023BULL; // -> shop component hash
static const u64 N_SET_WEARABLE_STATE       = 0x66B957AAC2EAAEABULL; // (ped,comp,state,0,1,1)
static const u64 N_APPLY_SHOP_ITEM          = 0xD3A7B003ED343FD9ULL; // (ped,comp,immediately,isMp,p4)

static u64 callp(u64 hash, const u64* args, int n) {
    p_nativeInit(hash);
    for (int i = 0; i < n; ++i) p_nativePush64(args[i]);
    u64* r = p_nativeCall();
    return r ? *r : 0;
}
static u64 call0(u64 h)               { return callp(h, nullptr, 0); }
static u64 call1(u64 h, u64 a)        { u64 v[1] = {a};    return callp(h, v, 1); }
static u64 call2(u64 h, u64 a, u64 b) { u64 v[2] = {a, b}; return callp(h, v, 2); }

static void updateVariation(u64 ped) {
    call2(N_ACTIVE_COMPONENTS_UPDATED, ped, 0);
    u64 v[6] = {ped, 1, 1, 1, 1, 1};
    callp(N_UPDATE_PED_VARIATION, v, 6);
}

// ------------------------------------------------------------------ appearance model
#define MAXCOMP 64
struct Comp {
    u64 drawable, albedo, normal, material, palette, category;
    i32 t0, t1, t2;
    u64 shopItem, wearableState;
};
static Comp g_base[MAXCOMP];
static Comp g_cur[MAXCOMP];        // scratch, tick is single threaded
static int  g_baseCount = 0;
static int  g_baseStates = 0;

// full = read tint + shop item + wearable state (only needed when snapshotting)
static int readComponents(u64 ped, Comp* out, bool full) {
    u64 cnt = call1(N_NUM_COMPONENTS, ped);
    int maxN = (cnt >= 2 && cnt <= MAXCOMP) ? (int)cnt : MAXCOMP;

    int n = 0;
    for (int i = 0; i < maxN; ++i) {
        u64 drawable = 0, albedo = 0, normal = 0, material = 0;
        u64 palette = 0; i32 t0 = 0, t1 = 0, t2 = 0;

        u64 a[6] = {ped, (u64)i, (u64)(uintptr_t)&drawable, (u64)(uintptr_t)&albedo,
                    (u64)(uintptr_t)&normal, (u64)(uintptr_t)&material};
        if (!callp(N_GET_META_PED_ASSET_GUIDS, a, 6) || !drawable) continue;

        Comp& c = out[n];
        c.drawable = drawable; c.albedo = albedo;
        c.normal = normal;     c.material = material;
        c.category = call2(N_GET_COMP_CATEGORY, ped, (u64)i);
        c.palette = 0; c.t0 = c.t1 = c.t2 = 0;
        c.shopItem = 0; c.wearableState = 0;

        if (full) {
            u64 b[6] = {ped, (u64)i, (u64)(uintptr_t)&palette, (u64)(uintptr_t)&t0,
                        (u64)(uintptr_t)&t1, (u64)(uintptr_t)&t2};
            if (callp(N_GET_META_PED_ASSET_TINT, b, 6)) { c.palette = palette; c.t0 = t0; c.t1 = t1; c.t2 = t2; }

            // singleplayer: resolveSelection = false (use the cached shop entry)
            u64 flag = 0, wstate = 0;
            u64 s[5] = {ped, (u64)i, 0, (u64)(uintptr_t)&flag, (u64)(uintptr_t)&wstate};
            u64 item = callp(N_GET_SHOP_ITEM_AT_INDEX, s, 5);
            c.shopItem = item;
            c.wearableState = item ? wstate : 0;
        }
        n++;
    }
    return n;
}

static bool sameHash(u64 a, u64 b) { return (u32)a == (u32)b; }

static bool satisfied(const Comp* cur, int cn) {
    for (int i = 0; i < g_baseCount; ++i) {
        bool found = false;
        for (int k = 0; k < cn; ++k) if (sameHash(g_base[i].drawable, cur[k].drawable)) { found = true; break; }
        if (!found) return false;
    }
    for (int k = 0; k < cn; ++k) {
        if (!cur[k].category) continue;
        bool inBase = false;
        for (int i = 0; i < g_baseCount; ++i)
            if (g_base[i].category && sameHash(g_base[i].category, cur[k].category)) { inBase = true; break; }
        if (!inBase) return false;
    }
    return true;
}

static void snapshot(u64 ped, const char* why) {
    int n = readComponents(ped, g_base, true);
    if (n < 2) { logf("snapshot(%s): %d comps, ignored", why, n); return; }
    g_baseCount = n;
    g_baseStates = 0;
    for (int i = 0; i < n; ++i) if (g_base[i].wearableState) g_baseStates++;
    logf("snapshot(%s): %d comps, %d with state", why, n, g_baseStates);
    for (int i = 0; i < n; ++i)
        logf("   base[%d] drawable=0x%llX cat=0x%llX item=0x%llX state=0x%llX palette=0x%llX t=%d/%d/%d",
             i, g_base[i].drawable, g_base[i].category, g_base[i].shopItem,
             g_base[i].wearableState, g_base[i].palette, g_base[i].t0, g_base[i].t1, g_base[i].t2);
}

static void applyTags(u64 ped) {
    for (int i = 0; i < g_baseCount; ++i) {
        u64 v[9] = {ped,
                    g_base[i].drawable, g_base[i].albedo, g_base[i].normal, g_base[i].material,
                    g_base[i].palette,
                    (u64)(u32)g_base[i].t0, (u64)(u32)g_base[i].t1, (u64)(u32)g_base[i].t2};
        callp(N_SET_META_PED_TAG, v, 9);
    }
}

static int writeStates(u64 ped) {
    int s = 0;
    for (int i = 0; i < g_baseCount; ++i) {
        if (!g_base[i].shopItem || !g_base[i].wearableState) continue;
        u64 v[6] = {ped, g_base[i].shopItem, g_base[i].wearableState, 0, 1, 1};
        callp(N_SET_WEARABLE_STATE, v, 6);
        s++;
    }
    return s;
}

// ------------------------------------------------------------------ state machine
static u32 g_iters = 0, g_lastScan = 0, g_lastApply = 0, g_lastBeat = 0;
static int g_fixCount = 0;
static int g_pending = 0;          // ticks left before judging a restore
static bool g_prevScripted = false;
static u64  g_candSum   = 0;   // debounce candidate for "player changed clothes"
static int  g_candTick  = 0;

static void tick(void) {
    g_iters++;
    u32 now = (u32)call0(N_GET_GAME_TIMER);
    if (g_iters <= 3) logf("tick #%u", g_iters);
    if (now - g_lastScan < 1000) return;
    g_lastScan = now;

    u64 ped = call0(N_PLAYER_PED_ID);
    if (!ped) return;

    u64 mission = call0(N_GET_MISSION_FLAG);
    u64 control = call1(N_IS_PLAYER_CONTROL_ON, call0(N_PLAYER_ID));
    // Only a running mission counts as "the game is overriding my look".
    // Player control is off whenever a menu / wardrobe / shop is open, and that must
    // NOT be treated as an override - otherwise changing clothes gets reverted.
    bool scripted = (mission != 0);

    if (scripted && !g_prevScripted) { g_fixCount = 0; g_lastApply = 0; g_pending = 0; g_candSum = 0; g_candTick = 0; }
    g_prevScripted = scripted;

    int cn = readComponents(ped, g_cur, false);
    if (cn < 2) return;

    bool ok = (g_baseCount > 0) && satisfied(g_cur, cn);

    // judge the previous restore now that the metaped had a frame to rebuild
    if (g_pending > 0) {
        g_pending--;
        if (ok) {
            g_pending = 0;
            logf("restore #%d verified", g_fixCount);
        } else if (g_pending == 0) {
            logf("   shop items did not rebuild (%d comps) -> tag fallback", cn);
            applyTags(ped);
            writeStates(ped);
            updateVariation(ped);
            g_pending = 1;                       // verify the fallback on the next tick
        }
    }

    if (now - g_lastBeat > 10000) {
        g_lastBeat = now;
        logf("beat: iters=%u ped=%u comps=%d base=%d ok=%d mission=%llu control=%llu fixes=%d",
             g_iters, (unsigned)ped, cn, g_baseCount, (int)ok, mission, control, g_fixCount);
    }

    if (g_baseCount == 0) { snapshot(ped, "initial"); return; }
    if (ok) { g_fixCount = 0; return; }

    if (!scripted) {
        // debounce: only adopt a look that stays the same for two consecutive scans
        u64 sum = 0;
        for (int i = 0; i < cn; ++i) sum = sum * 1315423911ULL ^ (u32)g_cur[i].drawable;
        if (sum == g_candSum) {
            snapshot(ped, "free roam change");
            g_candSum = 0; g_candTick = 0;
        } else {
            g_candSum = sum;
            if (++g_candTick > 5) { g_candSum = 0; g_candTick = 0; }
        }
        g_fixCount = 0;
        return;
    }

    int shift = g_fixCount <= 3 ? g_fixCount : 4;
    u32 wait = 2000u << (shift > 3 ? 3 : shift);
    if (wait > 20000u) wait = 20000u;

    if (now - g_lastApply >= wait && g_fixCount < 20) {
        call1(N_RESET_COMPONENTS, ped);
        updateVariation(ped);
        for (int i = 0; i < g_baseCount; ++i) {
            if (!g_base[i].shopItem) continue;
            u64 v[5] = {ped, g_base[i].shopItem, 1, 0, 1};
            callp(N_APPLY_SHOP_ITEM, v, 5);
        }
        int states = writeStates(ped);
        updateVariation(ped);
        g_lastApply = now;
        g_fixCount++;
        g_pending = 2;
        logf("restore #%d comps=%d states=%d", g_fixCount, cn, states);
    }
}

static void mainLoop(void) {
    logf("mainLoop entered");
    for (;;) {
        tick();
        if (p_scriptWait) p_scriptWait(0); else Sleep(1);
    }
}

// ------------------------------------------------------------------ hook thread
static DWORD WINAPI hookThread(LPVOID param) {
    HMODULE self = (HMODULE)param;
    logRotate();
    logf("==== ReplayLook v11, module=0x%p ====", self);

    HMODULE sh = nullptr;
    for (int i = 0; i < 20; ++i) {               // 10 s is plenty; do not stall the loader
        sh = GetModuleHandleA("ScriptHookRDR2.dll");
        if (sh) break;
        sh = LoadLibraryA("ScriptHookRDR2.dll");
        if (sh) { logf("ScriptHookRDR2.dll loaded by us (%d)", i); break; }
        Sleep(500);
    }
    if (!sh) {
        logf("FATAL: ScriptHookRDR2.dll not present");
        // Tell the user instead of failing silently: write a marker next to RDR2.exe and pop once.
        char note[MAX_PATH] = {0};
        lstrcpynA(note, g_logPath, MAX_PATH);
        char* dot = strrchr(note, '.');
        if (dot) *dot = 0;
        lstrcatA(note, "_MISSING_SCRIPT_HOOK.txt");
        HANDLE h = CreateFileA(note, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            const char* msg =
                "ReplayLook is installed but ScriptHookRDR2 is missing.\r\n\r\n"
                "Download it here (free):\r\n"
                "  https://www.dev-c.com/rdr2/scripthookrdr2/\r\n\r\n"
                "Then copy BOTH files into this folder (next to RDR2.exe):\r\n"
                "  ScriptHookRDR2.dll\r\n"
                "  dinput8.dll\r\n\r\n"
                "Delete this txt file after installing.\r\n";
            DWORD w = 0;
            WriteFile(h, msg, (DWORD)strlen(msg), &w, NULL);
            CloseHandle(h);
        }
        MessageBoxA(NULL,
            "ReplayLook needs ScriptHookRDR2.\n\n"
            "Download: https://www.dev-c.com/rdr2/scripthookrdr2/\n\n"
            "Put ScriptHookRDR2.dll and dinput8.dll next to RDR2.exe,\n"
            "then start the game again.",
            "ReplayLook - missing requirement",
            MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
        return 0;
    }

    p_nativeInit     = (void (*)(u64))GetProcAddress(sh, "?nativeInit@@YAX_K@Z");
    if (!p_nativeInit) p_nativeInit = (void (*)(u64))GetProcAddress(sh, "nativeInit");
    p_nativePush64   = (void (*)(u64))GetProcAddress(sh, "?nativePush64@@YAX_K@Z");
    if (!p_nativePush64) p_nativePush64 = (void (*)(u64))GetProcAddress(sh, "nativePush64");
    p_nativeCall     = (u64* (*)(void))GetProcAddress(sh, "?nativeCall@@YAPEA_KXZ");
    if (!p_nativeCall) p_nativeCall = (u64* (*)(void))GetProcAddress(sh, "nativeCall");
    p_scriptRegister = (void (*)(HMODULE, void (*)(void)))GetProcAddress(sh, "?scriptRegister@@YAXPEAUHINSTANCE__@@P6AXXZ@Z");
    if (!p_scriptRegister) p_scriptRegister = (void (*)(HMODULE, void (*)(void)))GetProcAddress(sh, "scriptRegister");
    p_scriptWait     = (void (*)(u32))GetProcAddress(sh, "?scriptWait@@YAXK@Z");
    if (!p_scriptWait) p_scriptWait = (void (*)(u32))GetProcAddress(sh, "scriptWait");

    logf("exports: init=%p push=%p call=%p register=%p wait=%p",
         (void*)p_nativeInit, (void*)p_nativePush64, (void*)p_nativeCall,
         (void*)p_scriptRegister, (void*)p_scriptWait);
    if (!p_nativeInit || !p_nativePush64 || !p_nativeCall || !p_scriptRegister) {
        logf("FATAL: exports unresolved");
        return 0;
    }
    p_scriptRegister(self, mainLoop);
    logf("scriptRegister done");
    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        logInit(hModule);
        logf("DllMain attach");
        HANDLE t = CreateThread(NULL, 0, hookThread, hModule, 0, NULL);
        if (t) CloseHandle(t); else logf("CreateThread failed %lu", GetLastError());
    }
    return TRUE;
}



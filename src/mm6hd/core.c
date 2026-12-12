/* MM6HD - Grundfunktionen: Protokoll, Speicher-Patches, Einstellungen, DLL-Einstieg */
#include "mm6hd.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

hd_config_t hd_cfg;
static char g_logpath[MAX_PATH];
static CRITICAL_SECTION g_logcs;
static int g_log_ready;

void hd_log_init(const char *gamedir)
{
    InitializeCriticalSection(&g_logcs);
    snprintf(g_logpath, sizeof g_logpath, "%smm6hd.log", gamedir);
    FILE *f = fopen(g_logpath, "w");
    if (f) fclose(f);
    g_log_ready = 1;
}

void hd_log(const char *fmt, ...)
{
    if (!g_log_ready) return;
    EnterCriticalSection(&g_logcs);
    FILE *f = fopen(g_logpath, "a");
    if (f) {
        va_list ap;
        fprintf(f, "[%8lu] ", (unsigned long)GetTickCount());
        va_start(ap, fmt);
        vfprintf(f, fmt, ap);
        va_end(ap);
        fputc('\n', f);
        fclose(f);
    }
    LeaveCriticalSection(&g_logcs);
}

int hd_write(void *addr, const void *data, size_t n)
{
    DWORD old;
    if (!VirtualProtect(addr, n, PAGE_EXECUTE_READWRITE, &old)) {
        hd_log("FEHLER: VirtualProtect %p", addr);
        return 0;
    }
    memcpy(addr, data, n);
    VirtualProtect(addr, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), addr, n);
    return 1;
}

void *hd_hook_call(uint32_t call_addr, void *new_target)
{
    uint8_t *p = (uint8_t *)call_addr;
    if (*p != 0xE8) {
        hd_log("FEHLER: an %08x steht kein CALL (Byte %02x)", call_addr, *p);
        return NULL;
    }
    int32_t old_rel;
    memcpy(&old_rel, p + 1, 4);
    void *old_target = (void *)(call_addr + 5 + old_rel);
    int32_t new_rel = (int32_t)((uint32_t)new_target - (call_addr + 5));
    if (!hd_write(p + 1, &new_rel, 4)) return NULL;
    return old_target;
}

int hd_hook_jmp(uint32_t addr, void *new_target)
{
    uint8_t buf[5];
    int32_t rel = (int32_t)((uint32_t)new_target - (addr + 5));
    buf[0] = 0xE9;
    memcpy(buf + 1, &rel, 4);
    return hd_write((void *)addr, buf, 5);
}

/* Leitet eine ganze Funktion um: an ihren Anfang wird ein Sprung zu new_target geschrieben.
 * len = Laenge der vollstaendigen Befehle am Funktionsanfang, die dabei ueberschrieben werden (mindestens 5).
 * Diese Befehle duerfen keine relativen Spruenge enthalten. Rueckgabe: Zeiger, ueber den das Original
 * weiterhin aufgerufen werden kann. */
void *hd_detour(uint32_t addr, int len, void *new_target)
{
    uint8_t *tramp = VirtualAlloc(NULL, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp || len < 5 || len > 16) return NULL;
    memcpy(tramp, (void *)addr, len);
    tramp[len] = 0xE9;
    int32_t rel = (int32_t)((addr + len) - ((uint32_t)tramp + len + 5));
    memcpy(tramp + len + 1, &rel, 4);
    uint8_t buf[16];
    memset(buf, 0x90, sizeof buf);
    buf[0] = 0xE9;
    rel = (int32_t)((uint32_t)new_target - (addr + 5));
    memcpy(buf + 1, &rel, 4);
    if (!hd_write((void *)addr, buf, len)) return NULL;
    return tramp;
}

void hd_config_load(void)
{
    char ini[MAX_PATH];
    GetModuleFileNameA(NULL, hd_cfg.gamedir, MAX_PATH);
    char *s = strrchr(hd_cfg.gamedir, '\\');
    if (s) s[1] = 0;
    snprintf(ini, sizeof ini, "%smm6hd.ini", hd_cfg.gamedir);
    hd_cfg.enabled = GetPrivateProfileIntA("MM6HD", "Enabled", 1, ini);
    hd_cfg.widescreen = GetPrivateProfileIntA("MM6HD", "Widescreen", 1, ini);
    hd_cfg.scale = GetPrivateProfileIntA("MM6HD", "Scale", 0, ini);
    hd_cfg.target_ms = GetPrivateProfileIntA("MM6HD", "TargetMs", 20, ini);
    if (hd_cfg.target_ms < 5) hd_cfg.target_ms = 5;
    hd_cfg.test = GetPrivateProfileIntA("MM6HD", "Test", 0, ini);
    hd_cfg.internal_shots = GetPrivateProfileIntA("MM6HD", "InternalShots", 0, ini);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)inst; (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        hd_config_load();
        hd_log_init(hd_cfg.gamedir);
        hd_log("MM6HD Version 0.7 (gebaut " __DATE__ " " __TIME__ "), Spielordner: %s", hd_cfg.gamedir);
        hd_log("Enabled=%d Widescreen=%d Scale=%d TargetMs=%d Test=%d InternalShots=%d", hd_cfg.enabled, hd_cfg.widescreen, hd_cfg.scale, hd_cfg.target_ms, hd_cfg.test, hd_cfg.internal_shots);
        /* Windows-Skalierung (z. B. 150 % auf einem 4K-Monitor) abschalten, damit das Spiel die echte
           Bildschirmaufloesung sieht. GOG setzt dafuer beim Original die Kompatibilitaetseinstellung HIGHDPIAWARE. */
        int sw0 = GetSystemMetrics(SM_CXSCREEN), sh0 = GetSystemMetrics(SM_CYSCREEN), dpi_ok = -1;
        BOOL (WINAPI *set_dpi)(void) = (void *)GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDPIAware");
        if (set_dpi) dpi_ok = set_dpi();
        hd_log("Bildschirm %dx%d, vor dem Abschalten der Skalierung %dx%d (SetProcessDPIAware=%d)",
               GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), sw0, sh0, dpi_ok);
        /* Eigener Registrierungszweig: Das Spiel legt seine Einstellungen (Lautstaerke, Tasten usw.) unter
           HKLM\SOFTWARE\New World Computing\... ab. Damit diese Kopie die Einstellungen der Original-Installation
           weder liest noch veraendert, wird der Firmenschluessel auf "MM6HD" umbenannt. */
        if (!memcmp((void *)0x4C0850, "New World Computing", 20))
            hd_write((void *)0x4C0850, "MM6HD\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 20);
        else
            hd_log("Hinweis: Registrierungsname an 0x4C0850 unerwartet, bleibt unveraendert");
        if (hd_cfg.enabled) hd_render_init();
        if (hd_cfg.test) hd_test_start();
    }
    return TRUE;
}

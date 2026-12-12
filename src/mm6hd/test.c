/* MM6HD - Testautomatik: fuehrt die Befehle aus mm6hd-test.txt aus (nur wenn Test=1 in mm6hd.ini).
 *
 * Befehle (eine Zeile je Befehl, # leitet Kommentar ein):
 *   wait <ms>               warten
 *   click <x> <y>           Linksklick, Koordinaten im 640x480-Raster des Spiels
 *   rclick <x> <y>          Rechtsklick
 *   rdown <x> <y> / rup     rechte Maustaste druecken und halten / loslassen
 *   move <x> <y>            Maus bewegen
 *   smove <x> <y>           Maus auf eine Fensterposition in Pixeln bewegen (fuer Breitbild)
 *   sclick <x> <y>          Linksklick auf eine Fensterposition in Pixeln
 *   key <vk> [ms]           Taste druecken und nach ms (Standard 80) loslassen, vk dezimal oder 0x..
 *   keydown <vk> / keyup <vk>
 *   shot <name>             Bildschirmfoto anfordern (das Testskript ausserhalb nimmt es auf)
 *   waitfor <adresse> <wert> [ms]   warten, bis das Doppelwort an der Adresse den Wert hat (Standard hoechstens 30 s)
 *   peek <adresse> [n]      n Doppelworte ab Adresse ins Protokoll schreiben
 *   poke <adresse> <wert>   Doppelwort schreiben
 *   set <name> <wert>       interne Variable setzen (off, fix, dump)
 *   dump <adresse> <laenge> Speicherbereich in die Datei dump-<adresse>.bin schreiben
 *   monster <nr> <dx> <dy>  Monster relativ zur Gruppe erscheinen lassen (z. B. monster 1 0 600)
 *   map <x> <y> <z> <richtung> <name>   Gruppe auf eine andere Karte versetzen (z. B. map 601 6871 177 1400 D01.blv)
 *   back                    ESC druecken, falls nicht die Spielansicht offen ist
 *   event <nr>              Karten-Ereignis ausfuehren (z. B. Haus betreten)
 *   gotonpc <abstand>       den naechsten Buerger mit Gespraechspartner vor die Gruppe stellen
 *   time <stunden>          Spielzeit vorstellen
 *   log <text>              Text ins Protokoll
 *   info                    Fenster- und Anzeigegroessen ins Protokoll schreiben
 *   quit                    Spiel beenden
 */
#include "mm6hd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Aktionen, die im Hauptablauf des Spiels ausgefuehrt werden muessen ---- */
static volatile int pending_map, pending_monster, pending_event, pending_goto;
static int first_spawn = -1;                      /* Index des ersten selbst erzeugten Monsters */
static int mon_id, mon_dx, mon_dy;
static int map_x, map_y, map_z, map_dir;
static char map_name[32];
typedef void (*void_fn)(void);
static void_fn orig_frame;

static void my_frame(void)
{
    if (pending_map) {
        pending_map = 0;
        int *mv = (int *)0x551D20;                 /* Zielposition fuer den Kartenwechsel */
        mv[0] = map_x; mv[1] = map_y; mv[2] = map_z; mv[3] = map_dir; mv[4] = 0; mv[5] = 0; mv[6] = 1;
        hd_log("Test: Kartenwechsel nach %s (%d,%d,%d)", map_name, map_x, map_y, map_z);
        ((void (__fastcall *)(const char *, int))0x43FA50)(map_name, 0);
    }
    if (pending_monster) {
        pending_monster = 0;
        if (first_spawn < 0) first_spawn = *(int *)0x5B22F8;
        int *party = (int *)0x908C98;              /* X, Y, Z der Gruppe */
        ((void (__fastcall *)(int, int, int, int))0x4A35F0)(mon_id, party[0] + mon_dx, party[1] + mon_dy, party[2]);
        hd_log("Test: Monster %d bei %d,%d,%d (Anzahl jetzt %d)", mon_id, party[0] + mon_dx, party[1] + mon_dy, party[2], *(int *)0x5B22F8);
    }
    if (pending_goto) {
        int dist = pending_goto;
        pending_goto = 0;
        int count = *(int *)0x5B22F8, *party = (int *)0x908C98, best = -1;
        long long bestd = 0;
        if (first_spawn >= 0 && count > first_spawn) count = first_spawn;
        for (int i = 0; i < count && i < 500; i++) {
            const uint8_t *m = (const uint8_t *)0x56F478 + i * 0x224;
            int id = *(const short *)(m + 0x76), hp = *(const short *)(m + 0x28);
            (void)id;
            if (*(const short *)(m + 0x20) <= 0 || hp <= 0) continue;      /* nur Figuren mit Gespraechspartner */
            long long dx = *(const short *)(m + 0x7E) - party[0], dy = *(const short *)(m + 0x80) - party[1];
            long long d = dx * dx + dy * dy;
            if (best < 0 || d < bestd) { best = i; bestd = d; }
        }
        if (best >= 0) {
            /* den Buerger vor die Gruppe stellen (Gruppe blickt nach dem Start nach Norden) */
            short *pos = (short *)((uint8_t *)0x56F478 + best * 0x224 + 0x7E);
            pos[0] = (short)party[0]; pos[1] = (short)(party[1] + dist); pos[2] = (short)party[2];
            hd_log("Test: Buerger %d vor die Gruppe gestellt (%d,%d,%d)", best, pos[0], pos[1], pos[2]);
        } else {
            char buf[400]; int n = 0;
            for (int i = 0; i < count && i < 500 && n < 380; i += 8) {
                const uint8_t *m = (const uint8_t *)0x56F478 + i * 0x224;
                n += snprintf(buf + n, sizeof buf - n, "%d:%d/%d/%d ", i, *(const short *)(m + 0x76), *(const short *)(m + 0x28), *(const short *)(m + 0x20));
            }
            hd_log("Test: kein Buerger gefunden (%d Monster; Index:Art/TP/NPC) %s", count, buf);
        }
    }
    if (pending_event) {
        int id = pending_event;
        pending_event = 0;
        hd_log("Test: Ereignis %d", id);
        ((void (__fastcall *)(int, int))0x43C7C0)(id, 1);
    }
    orig_frame();
}

static void game_to_screen(int gx, int gy, POINT *out)
{
    HWND w = *MM6_MAINWINDOW;
    RECT rc;
    POINT p = {0, 0};
    GetClientRect(w, &rc);
    ClientToScreen(w, &p);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0) { cw = 640; ch = 480; }
    /* 4:3-Bereich mittig im Fenster */
    int vw = cw, vh = ch;
    if (cw * 3 > ch * 4) vw = ch * 4 / 3; else vh = cw * 3 / 4;
    int ox = (cw - vw) / 2, oy = (ch - vh) / 2;
    out->x = p.x + ox + (gx * vw + vw / 2) / 640;
    out->y = p.y + oy + (gy * vh + vh / 2) / 480;
}

static void mouse_move(int gx, int gy)
{
    POINT p;
    game_to_screen(gx, gy, &p);
    SetCursorPos(p.x, p.y);
    /* zusaetzlich ein echtes Bewegungsereignis, damit das Spiel WM_MOUSEMOVE erhaelt */
    INPUT in = {0};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    in.mi.dx = 0; in.mi.dy = 0;
    SendInput(1, &in, sizeof in);
}

static void mouse_button(DWORD down, DWORD up)
{
    INPUT in = {0};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = down;
    SendInput(1, &in, sizeof in);
    Sleep(60);
    in.mi.dwFlags = up;
    SendInput(1, &in, sizeof in);
}

static void key_event(int vk, int up)
{
    INPUT in = {0};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = (WORD)vk;
    in.ki.wScan = (WORD)MapVirtualKeyA(vk, 0);
    in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &in, sizeof in);
}

static void request_shot(const char *name)
{
    char dir[MAX_PATH], req[MAX_PATH];
    snprintf(dir, sizeof dir, "%sshots", hd_cfg.gamedir);
    CreateDirectoryA(dir, NULL);
    if (hd_cfg.internal_shots) {
        snprintf(req, sizeof req, "%.200s\\%.40s.bmp", dir, name);
        hd_request_shot(req);
        for (int i = 0; i < 50 && hd_shot_busy(); i++) Sleep(100);
        return;
    }
    snprintf(req, sizeof req, "%s\\%s.req", dir, name);
    FILE *f = fopen(req, "w");
    if (!f) { hd_log("shot: kann %s nicht anlegen", req); return; }
    fclose(f);
    for (int i = 0; i < 100; i++) {           /* bis zu 10 s warten, bis das Foto aufgenommen wurde */
        if (GetFileAttributesA(req) == INVALID_FILE_ATTRIBUTES) return;
        Sleep(100);
    }
    hd_log("shot %s: keine Bestaetigung", name);
    DeleteFileA(req);
}

static DWORD WINAPI test_thread(LPVOID arg)
{
    (void)arg;
    char path[MAX_PATH], line[512];
    snprintf(path, sizeof path, "%smm6hd-test.txt", hd_cfg.gamedir);
    FILE *f = fopen(path, "r");
    if (!f) { hd_log("Test: %s nicht gefunden", path); return 0; }
    hd_log("Test: Skript gestartet");
    while (fgets(line, sizeof line, f)) {
        char cmd[32] = "", a1[256] = "";
        unsigned long v1 = 0, v2 = 0;
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        if (sscanf(line, "%31s %255[^\r\n]", cmd, a1) < 1) continue;
        char *rest = a1;
        v1 = strtoul(rest, &rest, 0);
        v2 = strtoul(rest, &rest, 0);
        if (!strcmp(cmd, "wait")) Sleep(v1);
        else if (!strcmp(cmd, "move")) mouse_move(v1, v2);
        else if (!strcmp(cmd, "click")) { mouse_move(v1, v2); Sleep(80); mouse_button(MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP); }
        else if (!strcmp(cmd, "rclick")) { mouse_move(v1, v2); Sleep(80); mouse_button(MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP); }
        else if (!strcmp(cmd, "smove") || !strcmp(cmd, "sclick")) {
            POINT o = {0, 0};
            ClientToScreen(*MM6_MAINWINDOW, &o);
            SetCursorPos(o.x + v1, o.y + v2);
            INPUT in = {0}; in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_MOVE; SendInput(1, &in, sizeof in);
            if (cmd[1] == 'c') { Sleep(80); mouse_button(MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP); }
        }
        else if (!strcmp(cmd, "rdown")) {
            if (a1[0]) { mouse_move(v1, v2); Sleep(80); }       /* ohne Angabe: an der aktuellen Mausposition */
            INPUT in = {0}; in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN; SendInput(1, &in, sizeof in);
        }
        else if (!strcmp(cmd, "rup")) {
            INPUT in = {0}; in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_RIGHTUP; SendInput(1, &in, sizeof in);
        }
        else if (!strcmp(cmd, "key")) { key_event(v1, 0); Sleep(v2 ? v2 : 80); key_event(v1, 1); }
        else if (!strcmp(cmd, "keydown")) key_event(v1, 0);
        else if (!strcmp(cmd, "keyup")) key_event(v1, 1);
        else if (!strcmp(cmd, "shot")) request_shot(a1);
        else if (!strcmp(cmd, "set")) {
            char name[32] = ""; int val = 0;
            sscanf(a1, "%31s %i", name, &val);
            if (!strcmp(name, "off")) hd_exp_off = val;            /* 1 = hochaufgeloestes 3D-Bild aus */
            else if (!strcmp(name, "fix")) hd_exp_fix = val;
            else if (!strcmp(name, "dump")) hd_exp_dump = val;
            else if (!strcmp(name, "band")) hd_exp_band = val;
            else hd_log("Test: unbekannte Variable '%s'", name);
        }
        else if (!strcmp(cmd, "dump")) {
            char fn[MAX_PATH];
            snprintf(fn, sizeof fn, "%.200sdump-%08lx.bin", hd_cfg.gamedir, v1);
            FILE *d = fopen(fn, "wb");
            if (d) {
                for (unsigned long a = v1; a < v1 + v2; a += 4096) {       /* seitenweise, nicht lesbare Seiten als Nullen */
                    static char zero[4096];
                    unsigned long n = (v1 + v2 - a) < 4096 ? (v1 + v2 - a) : 4096;
                    fwrite(IsBadReadPtr((void *)a, n) ? zero : (char *)a, 1, n, d);
                }
                fclose(d);
                hd_log("dump %08lx +%lu -> %s", v1, v2, fn);
            }
        }
        else if (!strcmp(cmd, "monster")) {
            if (sscanf(a1, "%d %d %d", &mon_id, &mon_dx, &mon_dy) == 3) pending_monster = 1;
        }
        else if (!strcmp(cmd, "map")) {
            if (sscanf(a1, "%d %d %d %d %31s", &map_x, &map_y, &map_z, &map_dir, map_name) == 5) pending_map = 1;
        }
        else if (!strcmp(cmd, "back")) { if (*MM6_CURRENT_SCREEN != 0) { key_event(27, 0); Sleep(80); key_event(27, 1); } }   /* ESC nur ausserhalb der Spielansicht */
        else if (!strcmp(cmd, "gotonpc")) { pending_goto = v1 ? (int)v1 : 200; for (int i = 0; i < 50 && pending_goto; i++) Sleep(50); }
        else if (!strcmp(cmd, "event")) { pending_event = (int)v1; for (int i = 0; i < 50 && pending_event; i++) Sleep(50); }
        else if (!strcmp(cmd, "time")) { *(long long *)0x908D08 += (long long)v1 * 15360; hd_log("Test: Spielzeit um %lu Stunden vorgestellt", v1); }
        else if (!strcmp(cmd, "log")) hd_log("Test: %s", a1);
        else if (!strcmp(cmd, "waitfor")) {
            unsigned long limit = strtoul(rest, &rest, 0);
            if (!limit) limit = 30000;
            DWORD t0 = GetTickCount();
            while (GetTickCount() - t0 < limit && (IsBadReadPtr((void *)v1, 4) || *(uint32_t *)v1 != (uint32_t)v2)) Sleep(50);
            if (*(uint32_t *)v1 != (uint32_t)v2) hd_log("waitfor %08lx: Wert %lu nicht erreicht (ist %u)", v1, v2, *(uint32_t *)v1);
        }
        else if (!strcmp(cmd, "peek")) {
            unsigned long n = v2 ? v2 : 1;
            for (unsigned long i = 0; i < n; i++) {
                uint32_t *p = (uint32_t *)(v1 + 4 * i);
                if (IsBadReadPtr(p, 4)) { hd_log("peek %08lx: nicht lesbar", v1 + 4 * i); break; }
                hd_log("peek %08lx = %08x (%d)", v1 + 4 * i, *p, (int)*p);
            }
        }
        else if (!strcmp(cmd, "poke")) { if (!IsBadWritePtr((void *)v1, 4)) *(uint32_t *)v1 = (uint32_t)v2; }
        else if (!strcmp(cmd, "info")) {
            HWND w = *MM6_MAINWINDOW; RECT rc = {0}, wr = {0};
            POINT o = {0, 0}, c = {0, 0};
            GetClientRect(w, &rc); GetWindowRect(w, &wr); ClientToScreen(w, &o); GetCursorPos(&c);
            hd_log("info: Fenster %ld,%ld-%ld,%ld Inhalt %ldx%ld Ursprung %ld,%ld Maus %ld,%ld (Spiel %d,%d) Vordergrund=%d Bildschirm %dx%d Karte=%d Schirm=%d",
                   wr.left, wr.top, wr.right, wr.bottom, rc.right, rc.bottom, o.x, o.y, c.x, c.y,
                   *(int *)0x6A6120, *(int *)0x6A6124, GetForegroundWindow() == w,
                   GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), *MM6_INDOOR_OUTDOOR, *MM6_CURRENT_SCREEN);
        }
        else if (!strcmp(cmd, "quit")) { hd_log("Test: quit"); fclose(f); TerminateProcess(GetCurrentProcess(), 0); }
        else hd_log("Test: unbekannter Befehl '%s'", cmd);
    }
    fclose(f);
    hd_log("Test: Skript beendet");
    return 0;
}

void hd_test_start(void)
{
    orig_frame = (void_fn)hd_hook_call(0x4541E5, my_frame);
    CreateThread(NULL, 0, test_thread, NULL, 0, NULL);
}

/* MM6HD - Erweiterung fuer Might and Magic VI (GOG + GrayFace MM6 Patch 2.5.7)
 * Rendert die 3D-Welt in hoher Aufloesung. Wird vom GrayFace-Patch aus dem Ordner ExeMods geladen.
 * Gemeinsame Deklarationen.
 */
#ifndef MM6HD_H
#define MM6HD_H

#include <windows.h>
#include <stdint.h>

/* ---- Adressen in der gepatchten MM6.exe (GrayFace 2.5.7, SHA-256 fe3adb9e...) ---- */
#define MM6_MAINWINDOW      ((HWND *)0x61076C)
#define MM6_SCREEN_W        ((int *)0x971074)
#define MM6_SCREEN_H        ((int *)0x971070)
#define MM6_SCREENBUFFER    ((uint16_t **)0x9B108C)
#define MM6_OBJECTBUFFER    ((int **)0x9B1090)
#define MM6_RENDERRECT      ((RECT *)0x9DE3A8)
#define MM6_SCREENMID       ((POINT *)0x9DE3C0)
#define MM6_INDOOR_OUTDOOR  ((int *)0x6107D4)   /* 1 = Innenraum, 2 = Aussenwelt */
#define MM6_CURRENT_SCREEN  ((int *)0x4BCDD8)
#define MM6_SNOW            ((int *)0x61A96C)        /* 1 = es schneit */

/* ---- log.c ---- */
void hd_log(const char *fmt, ...);
void hd_log_init(const char *gamedir);

/* ---- hook.c ---- */
int  hd_write(void *addr, const void *data, size_t n);
void *hd_hook_call(uint32_t call_addr, void *new_target);   /* ersetzt Ziel eines CALL rel32, liefert altes Ziel */
int  hd_hook_jmp(uint32_t addr, void *new_target);           /* schreibt JMP rel32 */
void *hd_detour(uint32_t addr, int len, void *new_target);   /* leitet eine Funktion um, liefert Aufrufzeiger fuers Original */

/* ---- config.c ---- */
typedef struct {
    int enabled;        /* 0 = Erweiterung aus (Spiel laeuft wie mit GrayFace-Patch allein) */
    int test;           /* 1 = Testskript mm6hd-test.txt ausfuehren */
    int widescreen;     /* 1 = Breitbild-Anordnung auf Bildschirmen, die breiter als 4:3 sind */
    int scale;          /* Renderqualitaet in Prozent (50..100), 0 = automatisch */
    int target_ms;      /* Zeitrahmen je Bild fuer die automatische Renderqualitaet */
    int internal_shots; /* 1 = Bildschirmfotos selbst als BMP speichern (shots\\NAME.bmp) */
    char gamedir[MAX_PATH];
} hd_config_t;
extern hd_config_t hd_cfg;
void hd_config_load(void);

/* ---- render.c ---- */
extern int hd_exp_dump, hd_exp_fix, hd_exp_off, hd_exp_band;
void hd_render_init(void);
void hd_request_shot(const char *path);   /* naechstes fertiges Bild als BMP speichern */
int  hd_shot_busy(void);

/* ---- test.c ---- */
void hd_test_start(void);

#endif

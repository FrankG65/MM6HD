/* MM6HD - hochaufgeloestes 3D-Bild durch Kachel-Rendern, wahlweise mit Breitbild-Anordnung.
 *
 * Prinzip:
 *  - Das Spiel rendert seine 3D-Welt weiter selbst, mit dem unveraenderten Software-Renderer.
 *  - Vor dem normalen Durchgang laesst diese Erweiterung den Renderer mehrfach laufen. Jeder Durchgang erzeugt
 *    eine "Kachel" des grossen Bildes: die Brennweite ist vergroessert, die Bildmitte verschoben.
 *  - Die Kacheln werden in einen eigenen Puffer in Zielaufloesung kopiert.
 *  - Beim Anzeigen (GrayFace-Patch) wird der 3D-Bereich des hochskalierten Spielbilds durch den Kachel-Puffer
 *    ersetzt. Pixel, die das Spiel nach dem 3D-Durchgang noch veraendert hat (Text, Mauszeiger, Fenster),
 *    bleiben erhalten.
 *
 * Breitbild:
 *  - Auf Bildschirmen, die breiter als 4:3 sind, zeigt das 3D-Bild links und rechts mehr von der Welt. Die
 *    Bedienfelder behalten ihre Form: das rechte Feld rueckt an den rechten Rand, das untere Feld in die Mitte.
 *  - Der normale Durchgang des Spiels bleibt 4:3. Er zeigt einen Ausschnitt des breiten Bildes, der der Maus
 *    folgt, damit Klicks in die Welt ueberall funktionieren.
 *  - Bildschirme ohne 3D-Ansicht (Menue, Inventar, Videos) werden unverzerrt in 4:3 mittig gezeigt.
 */
#include "mm6hd.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- Adressen in MM6.exe ---- */
#define MM6_VIEWMUL_OUTDOOR ((int *)0x6296F4)   /* Brennweite der Aussenwelt */
#define MM6_INVMUL_OUTDOOR  ((int *)0x6296F8)   /* 65536 / Brennweite (fuer die Texturberechnung) */
#define MM6_FOV_OUTDOOR     ((int *)0x6296F0)   /* Sichtwinkel in Grad, bestimmt welches Gelaende vorbereitet wird */
#define MM6_MIP_DIST        ((int *)0x629760)   /* drei Entfernungsschwellen fuer die Texturstufen */
#define MM6_FLAGS           ((unsigned *)0x90E838) /* Bit 2: Ansicht hat sich geaendert, alles neu zeichnen */
#define MM6_VIEWPORT        ((RECT *)0x9DE398)  /* 3D-Rechteck, wie es der Innenraum-Renderer uebergeben bekommt */
#define FN_DRAW_OUTDOOR     0x469FF0            /* zeichnet die Aussenwelt (ECX: Ansicht hat sich geaendert) */
#define FN_DRAW_INDOOR      0x437040            /* zeichnet einen Innenraum */
#define CALL_INDOOR_SETUP   0x43304C            /* Aufruf der Einrichtungsroutine 0x434480 des Innenraum-Renderers */
#define CALL_INDOOR_PARTICLES 0x4371C8          /* Aufruf der Partikel-Fortschreibung 0x434DD0 im Innenraum-Durchgang */
#define MM6_INDOOR_STATE    ((int *)0x524720)   /* Zustand des Innenraum-Renderers */
#define IN_FOCAL  (0x30 / 4)                    /* Brennweite als 16.16-Festkommazahl */
#define IN_INV    (0x34 / 4)                    /* 65536 / Brennweite */
#define IN_CX     (0x64 / 4)                    /* Bildmitte x */
#define IN_CY     (0x68 / 4)                    /* Bildmitte y */
#define NEAR_Z              0x200000

/* ---- Adressen in MM6patch.dll 2.5.7 (relativ zur Ladeadresse) ---- */
#define GF_RVA_DXPROXYDRAW     0x2AB78          /* DXProxy.DXProxyDraw */
#define GF_RVA_DRAWCURSOR_FN   0x2B09C          /* DXProxy.DXProxyDrawCursor */
#define GF_RVA_DRAWCURSOR_SUB  0x2AAC8          /* DXProxy.DrawCursor */
#define GF_RVA_TRANSFORMMOUSE  0x2F8CC          /* MMHooks.TransformMousePos */
#define GF_RVA_CURSORX         0x145994         /* DXProxy.DXProxyCursorX */
#define GF_RVA_CURSORY         0x145998         /* DXProxy.DXProxyCursorY */
#define GF_RVA_RENDERW         0x145980         /* DXProxy.DXProxyRenderW */
#define GF_RVA_RENDERH         0x145984         /* DXProxy.DXProxyRenderH */
#define GF_RVA_STRETCHWFULL    0x145640         /* MMCommon.StretchWidthFull (80-Bit-Gleitkomma) */
#define GF_RVA_RESAMPLE16      0x1E7B8          /* RSResample.RSResample16 */
#define GF_RVA_SCALE_ALL       0x145A10         /* DXProxy.scale: Skalierungsangaben fuer das ganze Bild, danach im Abstand
                                                   von 0x28 Byte scaleL, scaleT, scaleR, scaleB und scale3D */
/* Aufrufe von RSResample16 in DXProxyDraw: oberer Rand, linker Rand, 3D-Ansicht, rechtes Feld, unteres Feld, ganzes Bild */
static const uint32_t gf_scale_calls[6] = { 0x2AF7F, 0x2AF9C, 0x2AFF3, 0x2B010, 0x2B02D, 0x2B04C };

#define VIEW_L 8
#define VIEW_T 8
#define VIEW_W 460
#define VIEW_H 344
#define VIEW_CX 238                              /* Bildmitte der Projektion im normalen 3D-Rechteck */
/* Nutzbarer Bereich einer Kachel innerhalb des 3D-Rechtecks. Der Renderer berechnet Texturen nur alle 16 Pixel
   exakt (an Bildschirm-x, die durch 16 teilbar sind) und interpoliert dazwischen. Damit die Kacheln nahtlos
   aneinander passen, beginnt der nutzbare Bereich bei x = 16 und ist ein Vielfaches von 16 breit. */
#define TILE_X 16
#define TILE_Y 10
#define TILE_W 608
#define TILE_H 460
/* 3D-Rechteck waehrend der Kachel-Durchgaenge: fast der ganze 640x480-Puffer (gleiche Schreibweise wie das
   Original 8,8,468,351). Die Kacheln werden in eigene Hilfspuffer gerendert, damit die Oberflaeche im
   Spielbild nicht ueberschrieben wird. */
#define TV_L 8
#define TV_T 8
#define TV_R 632
#define TV_B 471
#define MAX_SCALE 6
#define MAX_EXTRA 340.0                          /* groesste Zusatzbreite in Spieleinheiten (Sichtwinkel bis 90 Grad) */
#define CAP_W 12                                 /* Bereich der Saeulenkapitelle in den oberen Ecken des 3D-Bereichs */
#define CAP_H 28
#define SLIDE_MARGIN 6

int hd_exp_dump = 0, hd_exp_fix = 3, hd_exp_off = 0, hd_exp_band = 18;

typedef void (__fastcall *draw_outdoor_fn)(int moved);
typedef void (*void_fn)(void);
typedef void (__fastcall *indoor_setup_fn)(int *self, int edx, void *params);
typedef void (__fastcall *particles_fn)(void *self);
typedef void (__attribute__((regparm(2))) *gf_draw_fn)(void *srcbuf, uint8_t *info);
typedef int (__attribute__((regparm(3))) *gf_mouse_fn)(int x, int y, int *x1);
static draw_outdoor_fn orig_draw_outdoor;
static void_fn orig_draw_indoor;
static indoor_setup_fn orig_indoor_setup;
static particles_fn orig_indoor_particles;
/* RSResample16 (Delphi): EAX = Skalierungsangaben, EDX = Quelle, ECX = Zeilenlaenge der Quelle, auf dem Stapel
   Zielzeiger und Zeilenlaenge des Ziels (der Aufgerufene raeumt ab) */
typedef void (__attribute__((regparm(3), stdcall)) *gf_resample_fn)(void *rinfo, void *src, int srcpitch, int dstpitch, void *dst);
static gf_resample_fn orig_resample;
/* Zwischenspeicher im Breitbild: Der Zwischenpuffer temp43 bleibt von Bild zu Bild erhalten. Ein Teil des
   Spielbilds (Rand, Feld) wird nur neu skaliert, wenn sich seine Quelle geaendert hat.
   Index: 0 = ganzes Bild, 1 = links, 2 = oben, 3 = rechts, 4 = unten. */
static uint16_t part_src[5][640 * 480];
static uint8_t part_ok[5];
static RECT part_rect[5];
static int part_skipped, part_scaled;
static int skip_view;                            /* der Patch soll die 3D-Ansicht nicht skalieren (sie wird ersetzt) */
static int dec_changed, dec_show;                /* Entscheidung fuer das laufende Bild: Einblendungen, 3D-Bild zeigen */
static gf_draw_fn orig_dxproxy_draw;
static gf_mouse_fn orig_transform_mouse;

/* ---- Anordnung im Zielbild ---- */
typedef struct {
    int ok;                 /* Zielgroesse bekannt */
    int W, H;               /* Zielbild des GrayFace-Patches */
    int wide;               /* Breitbild-Anordnung */
    int w43;                /* Breite des unverzerrten 4:3-Bilds bei Hoehe H */
    int epx;                /* Zusatzbreite des 3D-Bereichs in Pixeln */
    int mx;                 /* schwarzer Rand links, wenn der Bildschirm breiter ist als die groesste Anordnung */
    double S;               /* Pixel je Spieleinheit */
    double E;               /* Zusatzbreite in Spieleinheiten */
    int r8, r468;           /* Spalten im 4:3-Bild, zwischen denen der 3D-Bereich liegt */
    int ry8, ry352;         /* Zeilen, zwischen denen der 3D-Bereich liegt */
    int vx0, vx1;           /* 3D-Bereich im Zielbild (Spalten) */
} geo_t;

static uint8_t *gf_base;                         /* Ladeadresse von MM6patch.dll */
static geo_t geo;                                /* Anordnung fuer das Rendern des laufenden Bildes */
static geo_t shown;                              /* Anordnung des zuletzt angezeigten Bildes (fuer die Maus) */
static int shown_mode;                           /* 0 = 4:3 wie bisher, 1 = Breitbild mit 3D, 2 = Breitbild, 4:3 mittig */
static int slide, slide_snap, slide_shown;       /* Verschiebung des normalen Durchgangs im breiten Bild (Spielpixel) */

static uint16_t *hi_buf;                         /* Kachel-Puffer, hi_w x hi_h, Format RGB565 */
static int hi_w, hi_h;
static int hi_view_w, hi_view_h;                 /* Groesse des 3D-Bereichs im Zielbild, fuer die gerendert wurde */
/* Renderqualitaet: Anteil der Zielaufloesung, in der das 3D-Bild gerendert wird. Bei "automatisch" wird sie so
   gewaehlt, dass das Rendern je Bild im Zeitrahmen bleibt. Das Bild wird beim Anzeigen weich hochskaliert. */
static const double q_levels[] = { 1.0, 0.85, 0.75, 0.667, 0.58, 0.5 };
#define Q_COUNT ((int)(sizeof q_levels / sizeof q_levels[0]))
static int q_index;
static double q_avg_ms; static int q_cooldown;
static int hi_fresh;                             /* in diesem Bild neu gerendert */
static int hi_valid;                             /* Puffer passt zur Momentaufnahme */
static uint16_t snap[VIEW_W * VIEW_H];           /* 3D-Bereich des Spielbilds direkt nach dem 3D-Durchgang */
static uint8_t mask[(VIEW_H + 2) * (VIEW_W + 2)];
static uint8_t rowflag[VIEW_H];
static uint16_t rowcount[VIEW_H];                /* geaenderte Pixel je Zeile */
static uint16_t frame_col[VIEW_H], frame_row[VIEW_W];   /* Stichprobe des Rahmens um den 3D-Bereich */
static uint32_t lut565[65536];
static uint16_t tile_color[640 * 480];           /* Hilfspuffer fuer die Kachel-Durchgaenge */
static int tile_object[640 * 480];
static uint16_t *saved_color; static int *saved_object;
static uint32_t *temp43; static int temp43_w, temp43_h;   /* unverzerrt skaliertes Spielbild (Breitbild) */
static int in_wide_pass, gfcur_pending, gfcur_x, gfcur_y;
static int in_draw;                              /* innerhalb von my_dxproxy_draw */
static unsigned snap_gen;                        /* zaehlt die Momentaufnahmen (= Bilder mit 3D-Durchgang) */
static unsigned replaced_gen = ~0u;              /* Momentaufnahme, bei der die Ansicht als ersetzt erkannt wurde */
static unsigned shown_gen = ~0u;                 /* Momentaufnahme des zuletzt angezeigten Bildes */
/* Infofenster beim Rechtsklick (Breitbild): Spielbild vor dem Fenster und Lage des Fensters */
static uint16_t base_frame[640 * 480];
static int base_valid, pop_active, pop_x;
static uint32_t *pop_buf; static int pop_cap;

static int base_mul, my_lo_mul;                  /* Brennweite des Spiels und zuletzt selbst gesetzter Wert */
static int true_mid_x, my_mid_x;                 /* Bildmitte des Spiels und zuletzt selbst gesetzter Wert */
/* Innenraum: Vorgaben fuer den naechsten Durchgang (0 = unveraendert, 1 = Kachel, 2 = normaler Durchgang) */
static int in_mode, in_ox, in_oy, in_w, in_h;
static double in_k;
static double in_focal0, in_cx0, in_cy0;         /* Werte des Spiels fuer das normale 3D-Rechteck */
static double stat_ms; static int stat_tiles, stat_frames;
static double comp_ms; static int comp_frames;
static int in_3d;                                /* Schutz gegen verschachtelte Aufrufe */

static double now_ms(void)
{
    static LARGE_INTEGER fq;
    LARGE_INTEGER t;
    if (!fq.QuadPart) QueryPerformanceFrequency(&fq);
    QueryPerformanceCounter(&t);
    return t.QuadPart * 1000.0 / fq.QuadPart;
}

/* Berechnet die Anordnung aus der Groesse, in der der GrayFace-Patch das Spiel anzeigt. */
static void geo_compute(geo_t *g)
{
    memset(g, 0, sizeof *g);
    if (!gf_base) return;
    int rw = *(int *)(gf_base + GF_RVA_RENDERW), rh = *(int *)(gf_base + GF_RVA_RENDERH);
    if (rw < 640 || rh < 480) return;
    g->ok = 1; g->W = rw; g->H = rh;
    g->ry8 = VIEW_T * rh / 480; g->ry352 = (VIEW_T + VIEW_H) * rh / 480;
    int w43 = (rh * 4 + 1) / 3;
    if (hd_cfg.widescreen && rw - w43 >= 16) {
        g->wide = 1; g->w43 = w43;
        g->S = w43 / 640.0;
        g->epx = rw - w43;
        if (g->epx > (int)(MAX_EXTRA * g->S)) g->epx = (int)(MAX_EXTRA * g->S);
        g->mx = (rw - w43 - g->epx) / 2;
        g->E = g->epx / g->S;
    } else {
        g->w43 = rw; g->S = rw / 640.0;
    }
    g->r8 = VIEW_L * g->w43 / 640; g->r468 = (VIEW_L + VIEW_W) * g->w43 / 640;
    g->vx0 = g->mx + g->r8; g->vx1 = g->mx + g->r468 + g->epx;
}

static int alloc_hi(int w, int h)
{
    if (w != hi_w || h != hi_h || !hi_buf) {
        free(hi_buf);
        hi_buf = malloc((size_t)w * h * 2);
        hi_w = w; hi_h = h; hi_valid = 0;
        if (!hi_buf) { hi_w = hi_h = 0; return 0; }
        hd_log("render: Zielgroesse des 3D-Bilds %dx%d%s", w, h, geo.wide ? " (Breitbild)" : "");
    }
    return 1;
}

static void tile_buffers_begin(void)
{
    saved_color = *MM6_SCREENBUFFER; saved_object = *MM6_OBJECTBUFFER;
    *MM6_SCREENBUFFER = tile_color; *MM6_OBJECTBUFFER = tile_object;
}

static void tile_buffers_end(void)
{
    *MM6_SCREENBUFFER = saved_color; *MM6_OBJECTBUFFER = saved_object;
}

/* Rechnet eine Mausposition im Zielbild in Spielkoordinaten (640x480) um.
 * mode: 1 = Breitbild mit 3D-Ansicht, 2 = Breitbild mit mittigem 4:3-Bild. */
static void wide_to_game(const geo_t *g, int mode, int sl, int X, int Y, int *gx, int *gy)
{
    double x;
    int vy = Y;
    if (mode == 2) {
        x = (X - (g->W - g->w43) / 2) / g->S;
    } else if (vy >= g->ry352) {                            /* untere Reihe */
        if (X >= g->mx + g->r468 + g->epx) x = (X - g->mx - g->epx) / g->S;
        else if (X < g->mx + g->r8) x = (X - g->mx) / g->S;
        else if (X < g->mx + g->r8 + g->epx / 2) x = VIEW_L;
        else if (X >= g->mx + g->r468 + g->epx / 2) x = VIEW_L + VIEW_W - 1;
        else x = (X - g->mx - g->epx / 2) / g->S;
    } else {
        if (X >= g->vx1) x = (X - g->mx - g->epx) / g->S;
        else if (X < g->vx0) x = (X - g->mx) / g->S;
        else {                                              /* im breiten 3D-Bereich */
            int dpx = g->epx / 2 + (int)floor(sl * g->S + 0.5);
            x = VIEW_L + (double)(X - g->mx - dpx - g->r8) * VIEW_W / (g->r468 - g->r8);
            if (x < VIEW_L) x = VIEW_L;
            if (x > VIEW_L + VIEW_W - 1) x = VIEW_L + VIEW_W - 1;
        }
    }
    if (x < 0) x = 0;
    if (x > 639) x = 639;
    *gx = (int)x;
    *gy = Y * 480 / g->H;
    if (*gy > 479) *gy = 479;
    if (*gy < 0) *gy = 0;
}

/* Legt fest, welchen 4:3-Ausschnitt des breiten Bildes der normale Durchgang zeigt: mittig, ausser die Maus
 * steht links oder rechts davon im 3D-Bereich. Dann folgt der Ausschnitt der Maus, damit das Spiel dort
 * Gegenstaende und Gegner unter dem Mauszeiger findet. */
static void update_slide(void)
{
    slide = 0;
    if (!geo.wide || !geo.E) return;
    HWND wnd = *MM6_MAINWINDOW;
    POINT p; RECT rc;
    if (!wnd || !GetCursorPos(&p) || !ScreenToClient(wnd, &p) || !GetClientRect(wnd, &rc) || rc.right <= 0 || rc.bottom <= 0) return;
    int X = p.x * geo.W / rc.right, Y = p.y * geo.H / rc.bottom;
    if (Y < geo.ry8 || Y >= geo.ry352 || X < geo.vx0 || X >= geo.vx1) return;
    /* Spielkoordinate der Maus bei mittigem Ausschnitt */
    double gxc = VIEW_L + (double)(X - geo.mx - geo.epx / 2 - geo.r8) * VIEW_W / (geo.r468 - geo.r8);
    int lim = (int)(geo.E / 2);
    if (gxc < VIEW_L + SLIDE_MARGIN) slide = (int)floor(gxc - (VIEW_L + SLIDE_MARGIN));
    else if (gxc > VIEW_L + VIEW_W - 1 - SLIDE_MARGIN) slide = (int)ceil(gxc - (VIEW_L + VIEW_W - 1 - SLIDE_MARGIN));
    if (slide < -lim) slide = -lim;
    if (slide > lim) slide = lim;
}

/* Gemeinsame Vorbereitung fuer Aussenwelt und Innenraum: Anordnung bestimmen, Puffer anlegen.
 * Rueckgabe 0, wenn kein hochaufgeloestes Bild gerendert werden soll. */
static int prepare_hi(int *w, int *h)
{
    hi_fresh = 0;
    geo_compute(&geo);
    update_slide();
    if (hd_exp_off || !geo.ok) return 0;
    int vw = geo.vx1 - geo.vx0, vh = geo.ry352 - geo.ry8;
    if (vw <= VIEW_W || vh <= VIEW_H) return 0;             /* keine Vergroesserung noetig */
    if (vh > VIEW_H * MAX_SCALE) return 0;
    if (!*MM6_SCREENBUFFER || *MM6_SCREEN_W != 640) return 0;
    double q = 1.0;
    if (hd_cfg.scale >= 50 && hd_cfg.scale <= 100) q = hd_cfg.scale / 100.0;   /* fest eingestellt */
    else q = q_levels[q_index];                                                /* automatisch */
    *w = (int)(vw * q + 0.5); *h = (int)(vh * q + 0.5);
    if (*h <= VIEW_H) { *w = vw * (VIEW_H + 1) / vh; *h = VIEW_H + 1; }
    if (!alloc_hi(*w, *h)) return 0;
    hi_view_w = vw; hi_view_h = vh;
    return 1;
}

/* Automatische Renderqualitaet: gleitender Mittelwert der Renderzeit, Anpassung in Stufen mit Wartezeit. */
static void tune_quality(double ms)
{
    if (hd_cfg.scale >= 50) return;
    q_avg_ms = q_avg_ms ? q_avg_ms * 0.9 + ms * 0.1 : ms;
    if (q_cooldown > 0) { q_cooldown--; return; }
    double target = hd_cfg.target_ms;
    if (q_avg_ms > target * 1.15 && q_index < Q_COUNT - 1) {
        q_index++;
    } else if (q_index > 0) {
        double r = q_levels[q_index - 1] / q_levels[q_index];
        if (q_avg_ms * r * r < target * 0.9) q_index--; else return;
    } else return;
    hd_log("render: Renderqualitaet jetzt %d %% (Mittel %.1f ms je Bild, Ziel %.0f ms)", (int)(q_levels[q_index] * 100 + 0.5), q_avg_ms, target);
    q_avg_ms = 0; q_cooldown = 40;
}

static void log_stats(const char *what, int w, int h, int tiles, double t0, double focal, int inv)
{
    double ms = now_ms() - t0;
    tune_quality(ms);
    stat_ms += ms; stat_tiles += tiles; stat_frames++;
    if (stat_frames == 120) {
        hd_log("render %s: %dx%d, %d Kacheln je Bild, %.2f ms je Bild, Brennweite %.2f (Kehrwert %d)",
               what, w, h, stat_tiles / stat_frames, stat_ms / stat_frames, focal, inv);
        stat_ms = 0; stat_tiles = 0; stat_frames = 0;
    }
}

/* ---- Aussenwelt ---- */
static int fov_saved = -1;

static void render_tiles_outdoor(void)
{
    int w, h;
    POINT *mid = MM6_SCREENMID;
    /* Bildmitte des Spiels wiederherstellen, falls sie im letzten Bild verschoben wurde */
    if (mid->x == my_mid_x && true_mid_x) mid->x = true_mid_x;
    true_mid_x = mid->x; my_mid_x = 0;
    if (!prepare_hi(&w, &h)) return;

    /* Brennweiten bestimmen. 65536/Brennweite muss moeglichst genau ganzzahlig sein, weil das Spiel
       fuer die Texturen mit diesem ganzzahligen Kehrwert rechnet. */
    int cur = *MM6_VIEWMUL_OUTDOOR;
    if (cur != my_lo_mul || !base_mul) base_mul = cur;
    double k = (double)h / VIEW_H;
    int inv_hi = (int)(65536.0 / (base_mul * k) + 0.5);
    if (inv_hi < 1) return;
    int mul_hi = (65536 + inv_hi / 2) / inv_hi;
    int mul_lo = (int)(mul_hi / k + 0.5);
    int inv_lo = (65536 + mul_lo / 2) / mul_lo;

    POINT mid0 = *mid;
    int mip0[3] = { MM6_MIP_DIST[0], MM6_MIP_DIST[1], MM6_MIP_DIST[2] };
    double cx = w / 2.0 + (mid0.x - VIEW_CX) * k;           /* Bildmitte der Projektion im grossen Bild */
    double cy = (double)(mid0.y - VIEW_T) * h / VIEW_H;
    const int tw = TILE_W, th = TILE_H;
    int nx = (w + tw - 1) / tw, ny = (h + th - 1) / th;

    /* Breitbild: das Spiel bereitet Gelaende und Gebaeude nur innerhalb seines Sichtwinkels vor */
    if (geo.wide) {
        int need = (int)ceil(2.0 * atan((VIEW_W + geo.E) / 2.0 / base_mul) * 180.0 / 3.14159265358979) + 1;
        if (need > *MM6_FOV_OUTDOOR) { fov_saved = *MM6_FOV_OUTDOOR; *MM6_FOV_OUTDOOR = need; }
    }

    double t0 = now_ms();
    RECT rr0 = *MM6_RENDERRECT;
    MM6_RENDERRECT->left = TV_L; MM6_RENDERRECT->top = TV_T; MM6_RENDERRECT->right = TV_R; MM6_RENDERRECT->bottom = TV_B;
    tile_buffers_begin();
    *MM6_VIEWMUL_OUTDOOR = mul_hi;
    *MM6_INVMUL_OUTDOOR = inv_hi;
    for (int i = 0; i < 3; i++) {
        double m = mip0[i] * k;
        MM6_MIP_DIST[i] = m > 30000 ? 30000 : (int)m;
    }
    for (int j = 0; j < ny; j++) {
        int oy = j * th, ch = h - oy < th ? h - oy : th;
        for (int i = 0; i < nx; i++) {
            int ox = i * tw, cw = w - ox < tw ? w - ox : tw;
            mid->x = TILE_X + (int)floor(cx + 0.5) - ox;
            mid->y = TILE_Y + (int)floor(cy + 0.5) - oy;
            *MM6_FLAGS |= 2;                 /* alle neu erzeugten Flaechen zeichnen, nicht die gemerkte Liste */
            orig_draw_outdoor(2);
            const uint16_t *src = tile_color + TILE_Y * 640 + TILE_X;
            uint16_t *dst = hi_buf + (size_t)oy * w + ox;
            for (int y = 0; y < ch; y++, src += 640, dst += w)
                memcpy(dst, src, cw * 2);
        }
    }
    /* Werte fuer den normalen Durchgang des Spiels */
    tile_buffers_end();
    *MM6_RENDERRECT = rr0;
    *mid = mid0;
    if (slide) { mid->x = mid0.x - slide; my_mid_x = mid->x; }
    for (int i = 0; i < 3; i++) MM6_MIP_DIST[i] = mip0[i];
    *MM6_VIEWMUL_OUTDOOR = mul_lo;
    *MM6_INVMUL_OUTDOOR = inv_lo;
    my_lo_mul = mul_lo;
    hi_fresh = 1;
    log_stats(geo.wide ? "aussen breit" : "aussen", w, h, nx * ny, t0, mul_hi, inv_hi);
}

/* Haelt den 3D-Bereich des Spielbilds direkt nach dem normalen 3D-Durchgang fest. Alles, was das Spiel danach
 * noch dort zeichnet (Funken, Wetter, Mauszeiger, Texte, Fenster), wird beim Anzeigen als Einblendung erkannt. */
static void take_snapshot(void)
{
    if (hi_fresh) {
        const uint16_t *src = *MM6_SCREENBUFFER + VIEW_T * 640 + VIEW_L;
        for (int y = 0; y < VIEW_H; y++, src += 640)
            memcpy(snap + y * VIEW_W, src, VIEW_W * 2);
        /* Stichprobe des Rahmens: eine Spalte der linken Saeule und eine Zeile des oberen Rands */
        const uint16_t *scr = *MM6_SCREENBUFFER;
        for (int y = 0; y < VIEW_H; y++) frame_col[y] = scr[(VIEW_T + y) * 640 + 3];
        memcpy(frame_row, scr + 3 * 640 + VIEW_L, VIEW_W * 2);
        hi_valid = 1;
        hi_fresh = 0;
        snap_gen++;
        slide_snap = slide;
    } else {
        hi_valid = 0;
    }
}

static void __fastcall my_draw_outdoor(int moved)
{
    if (in_3d) { orig_draw_outdoor(moved); return; }
    in_3d = 1;
    render_tiles_outdoor();
    if (hi_fresh) { *MM6_FLAGS |= 2; moved = 2; }
    orig_draw_outdoor(moved);
    if (fov_saved >= 0) { *MM6_FOV_OUTDOOR = fov_saved; fov_saved = -1; }
    take_snapshot();
    in_3d = 0;
}

/* ---- Innenraeume ----
 * Der Innenraum-Renderer bekommt je Durchgang Kamera, Zielpuffer und 3D-Rechteck uebergeben und berechnet daraus
 * Brennweite und Bildmitte. Direkt nach dieser Einrichtung werden die Werte fuer die Kachel ueberschrieben. */
static void __fastcall my_indoor_setup(int *self, int edx, void *params)
{
    orig_indoor_setup(self, edx, params);
    if (!in_mode) {
        in_focal0 = self[IN_FOCAL] / 65536.0; in_cx0 = self[IN_CX]; in_cy0 = self[IN_CY];
        return;
    }
    /* Das Original berechnet Breite, Hoehe, Brennweite und Bildmitte aus dem 3D-Rechteck des VORIGEN Aufrufs und
       uebernimmt das neue Rechteck erst danach. Weil sich das Rechteck zwischen Kachel- und Normaldurchgang
       aendert, wird die Einrichtung ein zweites Mal aufgerufen. Danach passen alle Werte zum aktuellen Rechteck. */
    orig_indoor_setup(self, edx, params);
    if (in_mode == 2) {
        in_focal0 = self[IN_FOCAL] / 65536.0; in_cx0 = self[IN_CX]; in_cy0 = self[IN_CY];
    }
    if (in_focal0 < 1.0) return;
    int inv_hi = (int)(65536.0 / (in_focal0 * in_k) + 0.5);
    if (inv_hi < 1) inv_hi = 1;
    double focal_hi = 65536.0 / inv_hi;                    /* 65536/Brennweite ist damit exakt ganzzahlig */
    if (in_mode == 1) {
        double cx = in_w / 2.0 + (in_cx0 - VIEW_CX) * in_k;
        double cy = (in_cy0 - VIEW_T) * in_h / VIEW_H;
        self[IN_FOCAL] = (int)(focal_hi * 65536.0 + 0.5);
        self[IN_INV] = inv_hi;
        self[IN_CX] = TILE_X + (int)floor(cx + 0.5) - in_ox;
        self[IN_CY] = TILE_Y + (int)floor(cy + 0.5) - in_oy;
    } else {
        double focal_lo = focal_hi / in_k;
        self[IN_FOCAL] = (int)(focal_lo * 65536.0 + 0.5);
        self[IN_INV] = (int)(65536.0 / focal_lo + 0.5);
        self[IN_CX] = (int)in_cx0 - slide;
    }
}

static void __fastcall my_indoor_particles(void *self)
{
    if (in_mode == 1) return;                               /* Partikel nur einmal je Bild fortschreiben */
    orig_indoor_particles(self);
}

static void my_draw_indoor(void)
{
    int w, h;
    if (in_3d) { orig_draw_indoor(); return; }
    in_3d = 1;
    in_mode = 0;
    if (prepare_hi(&w, &h) && in_focal0 >= 1.0) {
        double t0 = now_ms();
        RECT vp0 = *MM6_VIEWPORT;
        MM6_VIEWPORT->left = TV_L; MM6_VIEWPORT->top = TV_T; MM6_VIEWPORT->right = TV_R; MM6_VIEWPORT->bottom = TV_B;
        tile_buffers_begin();
        const int tw = TILE_W, th = TILE_H;
        int nx = (w + tw - 1) / tw, ny = (h + th - 1) / th;
        in_w = w; in_h = h; in_k = (double)h / VIEW_H;
        in_mode = 1;
        for (int j = 0; j < ny; j++) {
            int oy = j * th, ch = h - oy < th ? h - oy : th;
            for (int i = 0; i < nx; i++) {
                int ox = i * tw, cw = w - ox < tw ? w - ox : tw;
                in_ox = ox; in_oy = oy;
                *MM6_FLAGS |= 2;
                orig_draw_indoor();
                const uint16_t *src = tile_color + TILE_Y * 640 + TILE_X;
                uint16_t *dst = hi_buf + (size_t)oy * w + ox;
                for (int y = 0; y < ch; y++, src += 640, dst += w)
                    memcpy(dst, src, cw * 2);
            }
        }
        tile_buffers_end();
        *MM6_VIEWPORT = vp0;
        in_mode = 2;
        hi_fresh = 1;
        *MM6_FLAGS |= 2;
        log_stats(geo.wide ? "innen breit" : "innen", w, h, nx * ny, t0,
                  MM6_INDOOR_STATE[IN_FOCAL] / 65536.0, MM6_INDOOR_STATE[IN_INV]);
    }
    orig_draw_indoor();
    in_mode = 0;
    take_snapshot();
    in_3d = 0;
}

/* ---- Anzeige ---- */

/* Maske: wo hat das Spiel den 3D-Bereich seit der Momentaufnahme veraendert? Rueckgabe: Zahl der Pixel. */
static int build_mask(const uint16_t *game)
{
    const int mw = VIEW_W + 2;
    memset(mask, 0, sizeof mask);
    memset(rowflag, 0, sizeof rowflag);
    memset(rowcount, 0, sizeof rowcount);
    int changed = 0;
    const uint16_t *g = game + VIEW_T * 640 + VIEW_L;
    for (int y = 0; y < VIEW_H; y++, g += 640) {
        const uint16_t *s = snap + y * VIEW_W;
        if (!memcmp(g, s, VIEW_W * 2)) continue;
        uint8_t *m = mask + (y + 1) * mw + 1;
        int n = 0;
        for (int x = 0; x < VIEW_W; x++)
            if (g[x] != s[x]) { m[x] = 1; n++; }
        rowcount[y] = (uint16_t)n; changed += n;
    }
    if (changed) {
        /* Maske um ein Pixel erweitern, damit der weich skalierte Rand der Einblendungen erhalten bleibt */
        static uint8_t tmp[(VIEW_H + 2) * (VIEW_W + 2)];
        memcpy(tmp, mask, sizeof mask);
        for (int y = 1; y <= VIEW_H; y++) {
            int any = 0;
            for (int x = 1; x <= VIEW_W; x++) {
                const uint8_t *t = tmp + y * mw + x;
                uint8_t v = t[0] | t[-1] | t[1] | t[-mw] | t[mw];
                mask[y * mw + x] = v; any |= v;
            }
            rowflag[y - 1] = (uint8_t)any;
        }
    }
    return changed;
}

/* Hat das Spiel die 3D-Ansicht durch einen anderen Bildschirm ersetzt (Inventar, Karte, Haus, Ladebild, Video)?
 * Dann wird das Spielbild unveraendert gezeigt. Grosse Einblendungen in der Spielansicht (Infofenster beim
 * Rechtsklick, flaechige Effekte) zaehlen nicht dazu: dort bleibt der Rahmen um die 3D-Ansicht erhalten. */
static int view_replaced(const uint16_t *game, int changed)
{
    if (snap_gen == replaced_gen) return 1;                 /* seit dem Ersetzen kein neues 3D-Bild */
    if (changed <= VIEW_W * VIEW_H * 6 / 10) return 0;
    if (*MM6_CURRENT_SCREEN == 0) {
        int diff = 0;
        for (int y = 0; y < VIEW_H; y++) diff += game[(VIEW_T + y) * 640 + 3] != frame_col[y];
        const uint16_t *r = game + 3 * 640 + VIEW_L;
        for (int x = 0; x < VIEW_W; x++) diff += r[x] != frame_row[x];
        if (diff <= (VIEW_H + VIEW_W) / 4) return 0;
    }
    replaced_gen = snap_gen;
    return 1;
}

/* Sucht das Infofenster, das das Spiel beim Rechtsklick ueber das Bild legt: der groesste rechteckige Bereich,
 * in dem sich das Spielbild vom Bild davor (base_frame) unterscheidet. */
static uint16_t ref_frame[640 * 480];            /* Spielbild ohne Infofenster */

static int find_popup(const uint16_t *cur, RECT *out)
{
    static uint16_t rc[480], cc[640];
    /* Bezugsbild: Bedienfelder vom letzten Bild ohne gedrueckte rechte Maustaste, 3D-Ansicht aus der
       Momentaufnahme dieses Bildes (das Spiel rendert die Ansicht auch bei offenem Fenster weiter) */
    memcpy(ref_frame, base_frame, sizeof ref_frame);
    for (int y = 0; y < VIEW_H; y++)
        memcpy(ref_frame + (VIEW_T + y) * 640 + VIEW_L, snap + y * VIEW_W, VIEW_W * 2);
    const uint16_t *base_frame = ref_frame;                 /* ab hier gilt das Bezugsbild */
    memset(rc, 0, sizeof rc);
    for (int y = 0; y < 480; y++) {
        const uint16_t *a = cur + y * 640, *b = base_frame + y * 640;
        if (!memcmp(a, b, 640 * 2)) continue;
        int n = 0;
        for (int x = 0; x < 640; x++) n += a[x] != b[x];
        rc[y] = (uint16_t)n;
    }
    /* laengste Folge von Zeilen mit vielen Aenderungen (kleine Luecken erlaubt) */
    int by0 = 0, by1 = 0, y0 = -1, gap = 0;
    for (int y = 0; y <= 480; y++) {
        int on = y < 480 && rc[y] >= 64;
        if (on) { if (y0 < 0) y0 = y; gap = 0; continue; }
        if (y0 < 0) continue;
        if (y < 480 && ++gap <= 2) continue;
        int end = y - gap + (y < 480 ? 1 : 0);
        if (y >= 480) end = 480 - gap;
        if (end - y0 > by1 - by0) { by0 = y0; by1 = end; }
        y0 = -1; gap = 0;
    }
    if (by1 - by0 < 40) return 0;
    memset(cc, 0, sizeof cc);
    for (int y = by0; y < by1; y++) {
        const uint16_t *a = cur + y * 640, *b = base_frame + y * 640;
        for (int x = 0; x < 640; x++) cc[x] += a[x] != b[x];
    }
    int need = (by1 - by0) / 4, bx0 = 0, bx1 = 0, x0 = -1;
    gap = 0;
    for (int x = 0; x <= 640; x++) {
        int on = x < 640 && cc[x] >= need;
        if (on) { if (x0 < 0) x0 = x; gap = 0; continue; }
        if (x0 < 0) continue;
        if (x < 640 && ++gap <= 2) continue;
        int end = x < 640 ? x - gap + 1 : 640 - gap;
        if (end - x0 > bx1 - bx0) { bx0 = x0; bx1 = end; }
        x0 = -1; gap = 0;
    }
    if (bx1 - bx0 < 64) return 0;
    if ((bx1 - bx0) * (by1 - by0) > 640 * 480 * 8 / 10) return 0;
    /* ein Fenster ist eine geschlossene Flaeche: fast alle Pixel im Rechteck sind veraendert (anders als bei
       Zauber-Effekten oder Figuren, die sich bewegen) */
    int filled = 0;
    for (int y = by0; y < by1; y++) {
        const uint16_t *a = cur + y * 640, *b = base_frame + y * 640;
        for (int x = bx0; x < bx1; x++) filled += a[x] != b[x];
    }
    if (filled < (bx1 - bx0) * (by1 - by0) * 9 / 10) return 0;
    out->left = bx0; out->right = bx1; out->top = by0; out->bottom = by1;
    return 1;
}

/* Legt fuer das anzuzeigende Spielbild fest, ob das hochaufgeloeste 3D-Bild eingesetzt wird (dec_show) und ob
 * es Einblendungen gibt (dec_changed). Wird vor dem Skalieren aufgerufen: Wenn das 3D-Bild eingesetzt wird,
 * braucht der GrayFace-Patch die 3D-Ansicht nicht zu skalieren. */
static void decide_view(const uint16_t *game, const geo_t *g)
{
    dec_changed = 0; dec_show = 0;
    if (!game || !g->ok || !hi_valid || !hi_buf || hi_w < 2) return;
    if (g->vx1 - g->vx0 != hi_view_w || g->ry352 - g->ry8 != hi_view_h) return;
    dec_changed = build_mask(game);
    dec_show = !view_replaced(game, dec_changed);
}

/* Ersatz fuer die Aufrufe von RSResample16 in DXProxyDraw. ri zeigt auf die Skalierungsangaben eines Teils:
 * [2] Zielbreite, [3] Zielhoehe, [6] Ziel-x, [7] Ziel-y. Die Routine des Patches mischt je Zielpixel hoechstens
 * zwei benachbarte Quellspalten und zwei Quellzeilen. */
static void __attribute__((regparm(3), stdcall)) my_resample(int *ri, void *src, int srcpitch, int dstpitch, void *dst)
{
    int off = (int)((uint8_t *)ri - (gf_base + GF_RVA_SCALE_ALL));
    int idx = off >= 0 && off % 0x28 == 0 ? off / 0x28 : -1;
    if (idx == 5 && skip_view) return;                      /* 3D-Ansicht wird durch das hochaufgeloeste Bild ersetzt */
    if (idx >= 0 && idx <= 5 && in_wide_pass && temp43 && dst == (void *)temp43 && srcpitch == 640 * 2 && src) {
        const int *all = (const int *)(gf_base + GF_RVA_SCALE_ALL);
        const uint16_t *g = src;
        int fw = all[2], fh = all[3];
        if (idx == 5) {
            part_ok[0] = 0;
        } else if (fw > 0 && fh > 0) {
            RECT r;
            r.left = ri[6] * 640 / fw - 2; r.right = ((ri[6] + ri[2]) * 640 + fw - 1) / fw + 2;
            r.top = ri[7] * 480 / fh - 2; r.bottom = ((ri[7] + ri[3]) * 480 + fh - 1) / fh + 2;
            if (r.left < 0) r.left = 0;
            if (r.top < 0) r.top = 0;
            if (r.right > 640) r.right = 640;
            if (r.bottom > 480) r.bottom = 480;
            /* Verglichen wird die Quelle des Teils. Bei den Raendern und Feldern zaehlt die 3D-Ansicht nicht mit:
               Die Zielpixel, die von ihr abhaengen, werden im Breitbild ohnehin ersetzt. */
            int same = part_ok[idx] && !memcmp(&r, &part_rect[idx], sizeof r);
            for (int pass = 0; pass < 2; pass++) {              /* 0 = vergleichen, 1 = merken */
                if (pass == 1 && same) { part_skipped++; return; }
                for (int y = r.top; y < r.bottom; y++) {
                    int seg[2][2] = { { r.left, r.right }, { 0, 0 } };
                    if (idx != 0 && y >= VIEW_T && y < VIEW_T + VIEW_H) {
                        seg[0][1] = r.right < VIEW_L ? r.right : VIEW_L;
                        seg[1][0] = r.left > VIEW_L + VIEW_W ? r.left : VIEW_L + VIEW_W; seg[1][1] = r.right;
                    }
                    for (int k = 0; k < 2; k++) {
                        int n = (seg[k][1] - seg[k][0]) * 2;
                        if (n <= 0) continue;
                        const uint16_t *a = g + y * 640 + seg[k][0];
                        uint16_t *b = part_src[idx] + y * 640 + seg[k][0];
                        if (pass == 0) { if (same && memcmp(a, b, n)) same = 0; }
                        else memcpy(b, a, n);
                    }
                    if (pass == 0 && !same) break;
                }
            }
            part_rect[idx] = r; part_ok[idx] = 1; part_scaled++;
            if (idx == 0) part_ok[1] = part_ok[2] = part_ok[3] = part_ok[4] = 0;    /* ganzes Bild ueberschreibt die Teile */
            else part_ok[0] = 0;
        }
    }
    orig_resample(ri, src, srcpitch, dstpitch, dst);
}

/* Zeit von Bild zu Bild, fuer das Protokoll */
static void frame_tick(void)
{
    static double last, sum; static int n;
    double t = now_ms();
    if (last && t - last < 1000.0) { sum += t - last; n++; }
    last = t;
    if (n == 300) {
        hd_log("bild: im Mittel %.1f ms von Bild zu Bild (%.0f Bilder je Sekunde), Teile neu skaliert %d, unveraendert uebernommen %d",
               sum / n, 1000.0 * n / sum, part_scaled, part_skipped);
        sum = 0; n = 0; part_scaled = part_skipped = 0;
    }
}

/* ---- Arbeitsfaeden fuer das Einsetzen des 3D-Bilds (zeilenweise aufteilbar) ---- */
#define MAX_WORKERS 12
typedef void (*rows_fn)(void *ctx, int y0, int y1);
static struct { HANDLE th, go, done; rows_fn fn; void *ctx; int a, b; } wk[MAX_WORKERS];
static int n_workers;

static DWORD WINAPI worker_main(LPVOID p)
{
    int i = (int)(INT_PTR)p;
    for (;;) {
        WaitForSingleObject(wk[i].go, INFINITE);
        wk[i].fn(wk[i].ctx, wk[i].a, wk[i].b);
        SetEvent(wk[i].done);
    }
    return 0;
}

static void workers_init(void)
{
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int want = (int)si.dwNumberOfProcessors / 2 - 1;
    if (want > MAX_WORKERS) want = MAX_WORKERS;
    for (int i = 0; i < want; i++) {
        wk[i].go = CreateEventA(NULL, FALSE, FALSE, NULL);
        wk[i].done = CreateEventA(NULL, FALSE, FALSE, NULL);
        wk[i].th = CreateThread(NULL, 0, worker_main, (LPVOID)(INT_PTR)i, 0, NULL);
        if (!wk[i].go || !wk[i].done || !wk[i].th) break;
        n_workers++;
    }
}

static void parallel_rows(rows_fn fn, void *ctx, int y0, int y1)
{
    int rows = y1 - y0, parts = n_workers + 1;
    if (rows < 64 || parts < 2) { fn(ctx, y0, y1); return; }
    HANDLE done[MAX_WORKERS];
    int per = rows / parts, y = y0;
    for (int i = 0; i < n_workers; i++) {
        wk[i].fn = fn; wk[i].ctx = ctx; wk[i].a = y; wk[i].b = y + per; y += per;
        done[i] = wk[i].done;
        SetEvent(wk[i].go);
    }
    fn(ctx, y, y1);
    WaitForMultipleObjects(n_workers, done, TRUE, INFINITE);
}

/* ---- Zeilen des 3D-Bereichs erzeugen ---- */
typedef struct {
    uint32_t *dest; int pitch;       /* Zielflaeche */
    int x0, y0, w, h;                /* 3D-Bereich im Zielbild */
    int changed;                     /* es gibt Einblendungen */
    int scaled;                      /* 3D-Bild ist kleiner als der Zielbereich und wird hochskaliert */
    const int *sx0; const uint16_t *swx;   /* Skalierung: linke Quellspalte und Gewicht (0..256) je Zielspalte */
    const int *ovx; const uint16_t *ovw;   /* Einblendungen: linke Spalte im Spielbild und Gewicht je Spalte des 4:3-Bereichs */
    /* 4:3-Anordnung */
    const int *xmap;                 /* Spalte im Spielbild je Zielspalte */
    /* Breitbild */
    const geo_t *g; const int *lxg; int dpx, span, capw;
    const uint16_t *game;            /* Spielbild 640x480 */
} view_job;

static inline uint32_t mix32(uint32_t a, uint32_t b, unsigned wb)
{
    unsigned wa = 256 - wb;
    uint32_t rb = (((a & 0xFF00FF) * wa + (b & 0xFF00FF) * wb) >> 8) & 0xFF00FF;
    uint32_t gg = (((a & 0x00FF00) * wa + (b & 0x00FF00) * wb) >> 8) & 0x00FF00;
    return rb | gg;
}

/* Erzeugt Zeile y des 3D-Bereichs (w Pixel) aus dem Kachel-Puffer. vt ist ein Arbeitspuffer mit hi_w Eintraegen. */
static void hi_row(const view_job *j, int y, uint32_t *out, uint32_t *vt)
{
    if (!j->scaled) {
        const uint16_t *src = hi_buf + (size_t)y * hi_w;
        for (int x = 0; x < j->w; x++) out[x] = lut565[src[x]];
        return;
    }
    /* weiche Skalierung: erst zwei Quellzeilen senkrecht mischen, dann waagerecht */
    int fy = ((2 * y + 1) * hi_h * 128) / j->h - 128;         /* Quellzeile mal 256 */
    if (fy < 0) fy = 0;
    int ya = fy >> 8, yb = ya + 1;
    unsigned wy = fy & 255;
    if (yb >= hi_h) { yb = hi_h - 1; if (ya > yb) ya = yb; }
    const uint16_t *ra = hi_buf + (size_t)ya * hi_w, *rb = hi_buf + (size_t)yb * hi_w;
    if (wy < 8) for (int x = 0; x < hi_w; x++) vt[x] = lut565[ra[x]];
    else for (int x = 0; x < hi_w; x++) vt[x] = mix32(lut565[ra[x]], lut565[rb[x]], wy);
    const int *sx0 = j->sx0; const uint16_t *swx = j->swx;
    for (int x = 0; x < j->w; x++) {
        int s = sx0[x];
        out[x] = mix32(vt[s], vt[s + 1], swx[x]);
    }
}

/* Einblendungen des Spiels im 3D-Bereich (Texte, Funken, Kapitelle) werden direkt aus dem Spielbild skaliert:
 * weich, mit leicht verschaerften Uebergaengen. */
static inline unsigned ov_sharp(unsigned w)
{
    int s = ((int)w - 128) * 2 + 128;
    return s < 0 ? 0 : s > 256 ? 256 : (unsigned)s;
}

typedef struct { const uint16_t *r0, *r1; unsigned wy; } ov_row;

static inline void ov_row_init(ov_row *o, const uint16_t *game, int y, int h)
{
    int fy = ((2 * y + 1) * VIEW_H * 128) / h - 128;
    if (fy < 0) fy = 0;
    int ya = fy >> 8, yb = ya + 1;
    if (ya > VIEW_H - 1) ya = VIEW_H - 1;
    if (yb > VIEW_H - 1) yb = VIEW_H - 1;
    o->r0 = game + (VIEW_T + ya) * 640 + VIEW_L;
    o->r1 = game + (VIEW_T + yb) * 640 + VIEW_L;
    o->wy = ov_sharp(fy & 255);
}

static inline uint32_t ov_px(const ov_row *o, int a, unsigned wx)
{
    int b = a + 1 < VIEW_W ? a + 1 : a;
    uint32_t top = mix32(lut565[o->r0[a]], lut565[o->r0[b]], wx);
    uint32_t bot = mix32(lut565[o->r1[a]], lut565[o->r1[b]], wx);
    return mix32(top, bot, o->wy);
}

static void view_rows(void *ctx, int ya, int yb)
{
    const view_job *j = ctx;
    const int mw = VIEW_W + 2, w = j->w;
    uint32_t *tmp = malloc(((size_t)w + hi_w + 2) * 4);
    if (!tmp) return;
    uint32_t *vt = tmp + w;
    for (int y = ya; y < yb; y++) {
        int Y = j->y0 + y;
        uint32_t *d = (uint32_t *)((uint8_t *)j->dest + (size_t)Y * j->pitch) + j->x0;
        int ly = y * VIEW_H / j->h;
        if (!j->changed || !rowflag[ly]) { hi_row(j, y, d, vt); continue; }
        hi_row(j, y, tmp, vt);
        const uint8_t *m = mask + (ly + 1) * mw + 1;
        ov_row o;
        ov_row_init(&o, j->game, y, j->h);
        if (!j->g) {
            /* 4:3-Anordnung: maskierte Pixel zeigen das skalierte Spielbild */
            for (int x = 0; x < w; x++)
                d[x] = m[j->xmap[x]] ? ov_px(&o, j->ovx[x], j->ovw[x]) : tmp[x];
            continue;
        }
        /* Breitbild: Einblendungen liegen im 4:3-Ausschnitt, verschoben um den Versatz des normalen Durchgangs */
        const geo_t *g = j->g;
        int caprow = ly < CAP_H;
        for (int x = 0; x < w; x++) {
            int lx = j->lxg[x];
            if (lx >= 0 && m[lx] && !(caprow && (lx < CAP_W || lx >= VIEW_W - CAP_W))) d[x] = ov_px(&o, j->ovx[x - j->dpx], j->ovw[x - j->dpx]);
            else d[x] = tmp[x];
        }
        /* Schnee: das Spiel zeichnet die weissen Flocken nur in seinen 4:3-Ausschnitt. Links und rechts davon
           wird das Flockenmuster dieser Zeile wiederholt, damit es im ganzen breiten Bild schneit. */
        if (*MM6_SNOW && rowcount[ly] <= 60) {               /* nur bei Schnee, nicht bei Fenstern und Texten */
            const uint16_t *grow = j->game + (VIEW_T + ly) * 640 + VIEW_L;
            const uint16_t *srow = snap + ly * VIEW_W;
            for (int x = 0; x < w; x++) {
                if (j->lxg[x] >= 0) continue;
                int x43 = (x - j->dpx) % j->span;
                if (x43 < 0) x43 += j->span;
                int lx = x43 * VIEW_W / j->span;
                if (grow[lx] == 0xFFFF && srow[lx] != 0xFFFF) d[x] = 0xFFFFFF;
            }
        }
        if (caprow) {
            /* Saeulenkapitelle bleiben an den Raendern des breiten 3D-Bereichs */
            for (int x = 0; x < j->capw && x < w && x < j->span; x++) {
                int lx = x * VIEW_W / j->span;
                if (lx < CAP_W && m[lx]) d[x] = ov_px(&o, j->ovx[x], j->ovw[x]);
            }
            for (int x = w - j->capw; x < w; x++) {
                int x43 = x - g->epx;
                if (x < 0 || x43 < 0 || x43 >= j->span) continue;
                int lx = x43 * VIEW_W / j->span;
                if (lx >= VIEW_W - CAP_W && m[lx]) d[x] = ov_px(&o, j->ovx[x43], j->ovw[x43]);
            }
        }
    }
    free(tmp);
}

/* Bereitet die Skalierungstabellen vor und verteilt die Zeilen auf die Arbeitsfaeden. */
static void run_view_job(view_job *j)
{
    static int *sx0; static uint16_t *swx; static int tab_w, tab_hw;
    j->scaled = !(hi_w == j->w && hi_h == j->h);
    if (j->scaled && (tab_w != j->w || tab_hw != hi_w)) {
        free(sx0); free(swx);
        sx0 = malloc(sizeof(int) * j->w); swx = malloc(sizeof(uint16_t) * j->w);
        tab_w = j->w; tab_hw = hi_w;
        for (int x = 0; x < j->w; x++) {
            int fx = ((2 * x + 1) * hi_w * 128) / j->w - 128;
            if (fx < 0) fx = 0;
            int a = fx >> 8; unsigned wgt = fx & 255;
            if (a >= hi_w - 1) { a = hi_w - 2; wgt = 256; }
            if (a < 0) { a = 0; wgt = 0; }
            sx0[x] = a; swx[x] = (uint16_t)wgt;
        }
    }
    j->sx0 = sx0; j->swx = swx;
    static int *ovx; static uint16_t *ovw; static int ov_span;
    int span = j->g ? j->span : j->w;
    if (ov_span != span) {
        free(ovx); free(ovw);
        ovx = malloc(sizeof(int) * span); ovw = malloc(sizeof(uint16_t) * span);
        ov_span = span;
        for (int x = 0; x < span; x++) {
            int fx = ((2 * x + 1) * VIEW_W * 128) / span - 128;
            if (fx < 0) fx = 0;
            int a = fx >> 8;
            if (a > VIEW_W - 1) a = VIEW_W - 1;
            ovx[x] = a; ovw[x] = (uint16_t)ov_sharp(fx & 255);
        }
    }
    j->ovx = ovx; j->ovw = ovw;
    parallel_rows(view_rows, j, 0, j->h);
}

/* 4:3-Anordnung: setzt das hochaufgeloeste 3D-Bild in das bereits skalierte Zielbild (32 Bit) ein. */
static void compose(const uint16_t *game, uint32_t *dest, int pitch)
{
    geo_t g;
    geo_compute(&g);
    shown = g; shown_mode = 0; slide_shown = 0;
    if (!g.ok || g.wide || !dec_show) return;               /* Ansicht ersetzt oder kein 3D-Bild: Spielbild zeigen */
    int w = g.vx1 - g.vx0, h = g.ry352 - g.ry8;
    int changed = dec_changed;
    static int *xmap; static int xmap_w;
    if (xmap_w != w) {
        free(xmap); xmap = malloc(sizeof(int) * w); xmap_w = w;
        for (int x = 0; x < w; x++) xmap[x] = x * VIEW_W / w;
    }
    view_job j = {0};
    j.dest = dest; j.pitch = pitch; j.x0 = g.vx0; j.y0 = g.ry8; j.w = w; j.h = h; j.changed = changed; j.xmap = xmap;
    j.game = game;
    run_view_job(&j);
}

/* Kopiert Spalten [sx0, sx1) des 4:3-Bilds nach dest ab Spalte dx, Zeilen [y0, y1). */
static void blit43(uint32_t *dest, int pitch, int dx, int sx0, int sx1, int y0, int y1)
{
    for (int y = y0; y < y1; y++)
        memcpy((uint32_t *)((uint8_t *)dest + (size_t)y * pitch) + dx, temp43 + (size_t)y * temp43_w + sx0, (size_t)(sx1 - sx0) * 4);
}

/* Fuellt Zielspalten [dx0, dx1) durch gespiegeltes Wiederholen der Spalten [sx0, sx1) des 4:3-Bilds.
 * anchor = Zielspalte, an der die Quelle mit sx0 beginnt (fuer nahtlosen Anschluss).
 * dir = 1: Muster laeuft nach rechts, -1: nach links (spiegelbildlich). */
static void tile43(uint32_t *dest, int pitch, int dx0, int dx1, int sx0, int sx1, int anchor, int dir, int y0, int y1)
{
    int n = sx1 - sx0;
    if (n <= 0 || dx1 <= dx0) return;
    static int *map; static int map_n;
    int cnt = dx1 - dx0;
    if (map_n < cnt) { free(map); map = malloc(sizeof(int) * cnt); map_n = cnt; }
    for (int i = 0; i < cnt; i++) {
        int t = (dir > 0 ? dx0 + i - anchor : anchor - (dx0 + i)) % (2 * n);
        if (t < 0) t += 2 * n;
        map[i] = sx0 + (t < n ? t : 2 * n - 1 - t);
    }
    for (int y = y0; y < y1; y++) {
        const uint32_t *s = temp43 + (size_t)y * temp43_w;
        uint32_t *d = (uint32_t *)((uint8_t *)dest + (size_t)y * pitch) + dx0;
        for (int i = 0; i < cnt; i++) d[i] = s[map[i]];
    }
}

static void fill_black(uint32_t *dest, int pitch, int x0, int x1, int y0, int y1)
{
    if (x1 <= x0) return;
    for (int y = y0; y < y1; y++)
        memset((uint32_t *)((uint8_t *)dest + (size_t)y * pitch) + x0, 0, (size_t)(x1 - x0) * 4);
}

/* Breitbild: baut das Zielbild aus dem unverzerrt skalierten Spielbild (temp43) und dem hochaufgeloesten
 * 3D-Bild zusammen. */
static void compose_wide(const uint16_t *game, uint32_t *dest, int pitch, const geo_t *g)
{
    int w = g->vx1 - g->vx0, h = g->ry352 - g->ry8;
    int changed = dec_changed, mode = dec_show ? 1 : 2;
    if (hd_cfg.test && mode != shown_mode)
        hd_log("anzeige breit: Anordnung %d (Bildschirm %d, %d %% der Ansicht veraendert)", mode, *MM6_CURRENT_SCREEN, changed * 100 / (VIEW_W * VIEW_H));
    int remap = mode != shown_mode || slide_snap != slide_shown;
    shown = *g; shown_mode = mode; slide_shown = slide_snap;
    if (remap) {
        /* Die Zuordnung von Fenster- zu Spielkoordinaten hat sich geaendert. Das Spiel merkt sich die Mausposition
           nur bei Mausbewegungen, deshalb wird die aktuelle Position noch einmal gemeldet. */
        HWND wnd = *MM6_MAINWINDOW;
        POINT p;
        if (wnd && GetCursorPos(&p) && ScreenToClient(wnd, &p))
            PostMessageA(wnd, WM_MOUSEMOVE, 0, MAKELPARAM(p.x, p.y));
    }
    if (mode == 2) {
        /* keine 3D-Ansicht: Spielbild unverzerrt in die Mitte, Raender schwarz */
        int off = (g->W - g->w43) / 2;
        fill_black(dest, pitch, 0, off, 0, g->H);
        fill_black(dest, pitch, off + g->w43, g->W, 0, g->H);
        blit43(dest, pitch, off, 0, g->w43, 0, g->H);
        return;
    }
    const int mx = g->mx, epx = g->epx, r8 = g->r8, r468 = g->r468;
    fill_black(dest, pitch, 0, mx, 0, g->H);
    fill_black(dest, pitch, mx + g->w43 + epx, g->W, 0, g->H);
    /* linke Saeule und rechtes Feld */
    blit43(dest, pitch, mx, 0, r8, 0, g->H);
    blit43(dest, pitch, mx + r468 + epx, r468, g->w43, 0, g->H);
    /* oberer Rand: beide Enden bleiben, dazwischen wird ein ruhiges Mittelstueck wiederholt statt gestreckt */
    int endw = (int)(40 * g->S);
    blit43(dest, pitch, mx + r8, r8, r8 + endw, 0, g->ry8);
    blit43(dest, pitch, mx + r468 + epx - endw, r468 - endw, r468, 0, g->ry8);
    tile43(dest, pitch, mx + r8 + endw, mx + r468 + epx - endw, r8 + endw, r468 - endw, mx + r8 + endw, 1, 0, g->ry8);
    /* unteres Feld in die Mitte. Die Luecken links und rechts fuellt der Marmorstreifen vom rechten Ende des
       Feldes, spiegelbildlich wiederholt. So entstehen auf beiden Seiten gleiche Pfeiler. */
    int half = epx / 2;
    int band = (int)(hd_exp_band * g->S);
    blit43(dest, pitch, mx + r8 + half, r8, r468, g->ry352, g->H);
    tile43(dest, pitch, mx + r8, mx + r8 + half, r468 - band, r468, mx + r8 + half - 1 + band, -1, g->ry352, g->H);
    tile43(dest, pitch, mx + r468 + half, mx + r468 + epx, r468 - band, r468, mx + r468 + half - band, 1, g->ry352, g->H);

    /* 3D-Bereich */
    int dpx = half + (int)floor(slide_shown * g->S + 0.5);  /* Versatz des normalen Durchgangs im breiten Bild */
    int span = r468 - r8;
    static int *lxg; static int lxg_n;
    if (lxg_n < w) { free(lxg); lxg = malloc(sizeof(int) * w); lxg_n = w; }
    for (int x = 0; x < w; x++) {
        int x43 = x - dpx;                                  /* Spalte relativ zu r8 im 4:3-Bild */
        lxg[x] = (x43 >= 0 && x43 < span) ? x43 * VIEW_W / span : -1;
    }
    view_job j = {0};
    j.dest = dest; j.pitch = pitch; j.x0 = g->vx0; j.y0 = g->ry8; j.w = w; j.h = h; j.changed = changed;
    j.g = g; j.lxg = lxg; j.dpx = dpx; j.span = span; j.capw = (int)(CAP_W * g->S); j.game = game;
    run_view_job(&j);
}

/* ---- Bildschirmfoto des fertigen Zielbilds (fuer Selbsttests ohne aeusseres Aufnahmeprogramm) ---- */
static char shot_path[MAX_PATH];
static volatile int shot_pending;

void hd_request_shot(const char *path)
{
    lstrcpynA(shot_path, path, MAX_PATH);
    shot_pending = 1;
}

int hd_shot_busy(void) { return shot_pending; }

static void write_shot(const uint32_t *surf, int pitch)
{
    int w = *(int *)(gf_base + GF_RVA_RENDERW), h = *(int *)(gf_base + GF_RVA_RENDERH);
    shot_pending = 0;
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return;
    HANDLE f = CreateFileA(shot_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { hd_log("Bildschirmfoto: kann %s nicht schreiben", shot_path); return; }
    BITMAPFILEHEADER fh = {0};
    BITMAPINFOHEADER ih = {0};
    DWORD wr, size = (DWORD)w * h * 4;
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + size;
    ih.biSize = sizeof ih; ih.biWidth = w; ih.biHeight = -h; ih.biPlanes = 1; ih.biBitCount = 32; ih.biSizeImage = size;
    WriteFile(f, &fh, sizeof fh, &wr, NULL);
    WriteFile(f, &ih, sizeof ih, &wr, NULL);
    for (int y = 0; y < h; y++)
        WriteFile(f, (const uint8_t *)surf + (size_t)y * pitch, w * 4, &wr, NULL);
    CloseHandle(f);
    hd_log("Bildschirmfoto %dx%d: %s (Anordnung %d, 3D-Bild %s, %dx%d)", w, h, shot_path, shown_mode,
           hi_valid ? "hochaufgeloest" : "normal", hi_w, hi_h);
}

static void gf_cursor(uint32_t *surf, int pitch)
{
    ((void (__attribute__((regparm(2))) *)(void *, int))(gf_base + GF_RVA_DRAWCURSOR_SUB))(surf, pitch);
}

/* Ersatz fuer DXProxyDrawCursor im GrayFace-Patch (Delphi-Aufrufkonvention: EAX, EDX).
 * Wird am Ende von DXProxyDraw aufgerufen. info ist ein DDSURFACEDESC2 der gesperrten 32-Bit-Zielflaeche. */
static void __attribute__((regparm(2))) my_draw_cursor(void *srcbuf, uint8_t *info)
{
    uint32_t *surf = *(uint32_t **)(info + 0x24);
    int pitch = *(int *)(info + 0x10);
    int *cursor_x = (int *)(gf_base + GF_RVA_CURSORX);
    if (in_wide_pass) {
        /* Breitbild: der Zeiger des Patches wird spaeter an der umgerechneten Stelle gezeichnet */
        gfcur_pending = *cursor_x > 0;
        gfcur_x = *cursor_x; gfcur_y = *(int *)(gf_base + GF_RVA_CURSORY);
        *cursor_x = 0;
        return;
    }
    if (surf && srcbuf) {
        double t0 = now_ms();
        if (!in_draw) { geo_t g; geo_compute(&g); decide_view(srcbuf, &g); }
        compose((const uint16_t *)srcbuf, surf, pitch);
        comp_ms += now_ms() - t0;
        if (++comp_frames == 300) {
            hd_log("anzeige: Einsetzen des 3D-Bilds %.2f ms je Bild (%dx%d)", comp_ms / comp_frames, hi_w, hi_h);
            comp_ms = 0; comp_frames = 0;
        }
    }
    if (*cursor_x > 0) gf_cursor(surf, pitch);
    *cursor_x = 0;
    if (shot_pending && surf) write_shot(surf, pitch);
}

/* Umleitung von DXProxyDraw: skaliert das 640x480-Spielbild auf die Zielflaeche.
 * Im Breitbild laesst diese Routine den Patch unverzerrt in einen Zwischenpuffer skalieren und setzt das
 * Zielbild danach selbst zusammen. */
/* Laesst den GrayFace-Patch das Spielbild src unverzerrt in den Zwischenpuffer temp43 skalieren. */
static void scale43(const void *src, uint8_t *info, const geo_t *g)
{
    int *render_w = (int *)(gf_base + GF_RVA_RENDERW);
    uint32_t *surf = *(uint32_t **)(info + 0x24);
    int pitch = *(int *)(info + 0x10);
    *render_w = g->w43;
    *(uint32_t **)(info + 0x24) = temp43;
    *(int *)(info + 0x10) = g->w43 * 4;
    in_wide_pass = 1;
    orig_dxproxy_draw((void *)src, info);
    in_wide_pass = 0;
    *render_w = g->W;
    *(uint32_t **)(info + 0x24) = surf;
    *(int *)(info + 0x10) = pitch;
}

static void __attribute__((regparm(2))) my_dxproxy_draw(void *srcbuf, uint8_t *info)
{
    geo_t g;
    geo_compute(&g);
    uint32_t *surf = *(uint32_t **)(info + 0x24);
    int pitch = *(int *)(info + 0x10);
    frame_tick();
    if (!g.ok || !g.wide || !surf || !srcbuf) {
        /* 4:3-Anordnung: der Patch skaliert direkt ins Ziel, das 3D-Bild wird am Ende eingesetzt (my_draw_cursor) */
        decide_view(g.wide ? NULL : srcbuf, &g);
        in_draw = 1; skip_view = dec_show && surf;
        orig_dxproxy_draw(srcbuf, info);
        in_draw = 0; skip_view = 0;
        return;
    }
    if (temp43_w != g.w43 || temp43_h != g.H || !temp43) {
        free(temp43);
        temp43 = malloc((size_t)g.w43 * g.H * 4);
        temp43_w = g.w43; temp43_h = g.H;
        memset(part_ok, 0, sizeof part_ok);
        if (!temp43) { temp43_w = temp43_h = 0; dec_show = 0; orig_dxproxy_draw(srcbuf, info); return; }
    }
    double t0 = now_ms();

    /* Infofenster beim Rechtsklick: Das Spiel zeichnet es in einer eigenen Schleife ueber das fertige Bild, ohne
       die 3D-Ansicht neu zu rendern. Im Breitbild liegen Ansicht und Bedienfelder an anderen Stellen, ein Fenster
       ueber beide wuerde zerteilt. Deshalb wird das Bild ohne Fenster zusammengesetzt und das Fenster als Ganzes
       an der Maus darueber gelegt. */
    const uint16_t *game = srcbuf;
    int fresh = snap_gen != shown_gen;
    shown_gen = snap_gen;
    RECT pr = {0, 0, 0, 0};
    int popup = 0;
    int rmb = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON) & 0x8000) != 0;
    if (!rmb) {
        if (fresh && *MM6_CURRENT_SCREEN == 0) { memcpy(base_frame, srcbuf, sizeof base_frame); base_valid = 1; }
        else if (*MM6_CURRENT_SCREEN != 0) base_valid = 0;
    } else if (fresh && hi_valid && base_valid && shown_mode == 1 && *MM6_CURRENT_SCREEN == 0) {
        popup = find_popup(srcbuf, &pr);
    }
    if (!popup) pop_active = 0;

    gfcur_pending = 0;
    if (!popup) { decide_view(srcbuf, &g); skip_view = dec_show; }
    scale43(srcbuf, info, &g);
    skip_view = 0;
    int cur_pending = gfcur_pending, cur_x = gfcur_x, cur_y = gfcur_y;
    int px0 = 0, px1 = 0, py0 = 0, py1 = 0;
    if (popup) {
        px0 = pr.left * g.w43 / 640; px1 = pr.right * g.w43 / 640;
        py0 = pr.top * g.H / 480; py1 = pr.bottom * g.H / 480;
        int n = (px1 - px0) * (py1 - py0);
        if (n > pop_cap) { free(pop_buf); pop_buf = malloc((size_t)n * 4); pop_cap = pop_buf ? n : 0; }
        if (n <= 0 || !pop_buf) popup = 0;
    }
    if (popup) {
        for (int y = py0; y < py1; y++)
            memcpy(pop_buf + (size_t)(y - py0) * (px1 - px0), temp43 + (size_t)y * temp43_w + px0, (size_t)(px1 - px0) * 4);
        /* Spielbild ohne das Fenster: ausserhalb des Fensters das aktuelle Bild, innerhalb das Bezugsbild */
        for (int y = 0; y < 480; y++) {
            if (y < pr.top || y >= pr.bottom) { memcpy(ref_frame + y * 640, (const uint16_t *)srcbuf + y * 640, 640 * 2); continue; }
            memcpy(ref_frame + y * 640, (const uint16_t *)srcbuf + y * 640, pr.left * 2);
            memcpy(ref_frame + y * 640 + pr.right, (const uint16_t *)srcbuf + y * 640 + pr.right, (640 - pr.right) * 2);
        }
        decide_view(ref_frame, &g);
        skip_view = dec_show;
        scale43(ref_frame, info, &g);
        skip_view = 0;
        game = ref_frame;
    } else if (px1) {
        decide_view(srcbuf, &g);                            /* Fenster doch nicht darstellbar: Bild wie es ist */
    }
    gfcur_pending = cur_pending; gfcur_x = cur_x; gfcur_y = cur_y;

    compose_wide(game, surf, pitch, &g);

    if (popup && shown_mode == 1) {
        if (!pop_active) {
            /* Lage des Fensters: gleicher Abstand zur Maus wie im Spielbild */
            HWND wnd = *MM6_MAINWINDOW;
            POINT p; RECT rc;
            pop_x = g.mx + g.epx / 2 + px0;
            if (wnd && GetCursorPos(&p) && ScreenToClient(wnd, &p) && GetClientRect(wnd, &rc) && rc.right > 0 && rc.bottom > 0) {
                int X = p.x * g.W / rc.right, Y = p.y * g.H / rc.bottom, gx, gy;
                wide_to_game(&shown, 1, slide_shown, X, Y, &gx, &gy);
                pop_x = X + px0 - gx * g.w43 / 640;
            }
            if (pop_x > g.W - (px1 - px0)) pop_x = g.W - (px1 - px0);
            if (pop_x < 0) pop_x = 0;
            pop_active = 1;
            if (hd_cfg.test) hd_log("anzeige breit: Infofenster %ld,%ld-%ld,%ld im Spielbild, angezeigt ab Spalte %d", pr.left, pr.top, pr.right, pr.bottom, pop_x);
        }
        int pw = px1 - px0, x = pop_x;
        if (x > g.W - pw) x = g.W - pw;
        if (x < 0) x = 0;
        if (pw > g.W) pw = g.W;
        for (int y = py0; y < py1; y++)
            memcpy((uint32_t *)((uint8_t *)surf + (size_t)y * pitch) + x, pop_buf + (size_t)(y - py0) * (px1 - px0), (size_t)pw * 4);
    }

    if (gfcur_pending) {
        int *cursor_x = (int *)(gf_base + GF_RVA_CURSORX), *cursor_y = (int *)(gf_base + GF_RVA_CURSORY);
        int x = gfcur_x;
        if (shown_mode == 2) x += (g.W - g.w43) / 2;
        else if (x >= g.r468) x += g.mx + g.epx;
        else if (x >= g.r8 && gfcur_y < g.ry352) x += g.mx + g.epx / 2 + (int)floor(slide_shown * g.S + 0.5);
        else x += g.mx;
        *cursor_x = x; *cursor_y = gfcur_y;
        gf_cursor(surf, pitch);
        *cursor_x = 0;
    }
    comp_ms += now_ms() - t0;
    if (++comp_frames == 300) {
        hd_log("anzeige breit: Skalieren und Zusammensetzen %.2f ms je Bild (%dx%d, 3D-Bild %dx%d)", comp_ms / comp_frames, g.W, g.H, hi_w, hi_h);
        comp_ms = 0; comp_frames = 0;
    }
    if (shot_pending) write_shot(surf, pitch);
}

/* Umleitung von TransformMousePos im GrayFace-Patch (Delphi: EAX = x, EDX = y, ECX = Zeiger auf Ergebnis x,
 * Rueckgabe y). Rechnet Fensterkoordinaten in Spielkoordinaten um. Im Breitbild liegen die Bedienfelder an
 * anderen Stellen als im gestreckten Bild, von dem der Patch ausgeht. */
static int __attribute__((regparm(3))) my_transform_mouse(int x, int y, int *x1)
{
    if (shown_mode && shown.ok && shown.wide) {
        RECT rc;
        HWND wnd = *MM6_MAINWINDOW;
        if (wnd && GetClientRect(wnd, &rc) && rc.right > 0 && rc.bottom > 0) {
            int gx, gy;
            wide_to_game(&shown, shown_mode, slide_shown, x * shown.W / rc.right, y * shown.H / rc.bottom, &gx, &gy);
            /* Position so vorgeben, dass die lineare Umrechnung des Patches die gewuenschte Spielkoordinate liefert */
            x = (gx * 2 + 1) * rc.right / (2 * 640);
        }
    }
    return orig_transform_mouse(x, y, x1);
}

/* Ersatz fuer die Sichtbarkeitspruefung einer Bodenzelle (Original bei 0x471820).
 * Das Original vergleicht die Bildschirmkoordinaten aller vier Ecken mit dem 3D-Rechteck. Fuer Ecken hinter der
 * nahen Schnittebene sind diese Koordinaten veraltet (sie werden nicht neu berechnet). Solche Zellen werden hier
 * immer an die Schnittroutinen weitergegeben.
 * Eckpunkt: [3] = Tiefe (16.16), [6] = Bildschirm-x, [7] = Bildschirm-y. */
static int __fastcall my_cell_visible(int *v1, int *v2, int *v3, int *v4, int unused)
{
    (void)unused;
    int b1 = v1[3] < NEAR_Z, b2 = v2[3] < NEAR_Z, b3 = v3[3] < NEAR_Z, b4 = v4[3] < NEAR_Z;
    if (b1 && b2 && b3 && b4) return 0;
    if ((hd_exp_fix & 1) && (b1 || b2 || b3 || b4)) return 1;
    RECT *rr = MM6_RENDERRECT;
    if (v1[6] < rr->left && v2[6] < rr->left && v3[6] < rr->left && v4[6] < rr->left) return 0;
    if (v1[6] > rr->right && v2[6] > rr->right && v3[6] > rr->right && v4[6] > rr->right) return 0;
    if (v1[7] < rr->top && v2[7] < rr->top && v3[7] < rr->top && v4[7] < rr->top) return 0;
    if (v1[7] > rr->bottom && v2[7] > rr->bottom && v3[7] > rr->bottom && v4[7] > rr->bottom) return 0;
    return 1;
}

/* Ersatz fuer die Berechnung der Tiefenebene einer Flaeche aus drei Eckpunkten (Original bei 0x478880).
 * Das Original merkt sich die Bildschirmkoordinaten der ersten Ecke nur mit 16 Bit und rechnet mit 32-Bit-Ganzzahlen.
 * Bei vergroesserten Kacheln koennen Ecken naher, grosser Flaechen ausserhalb dieses Bereichs liegen. Hier wird mit
 * Gleitkomma gerechnet und der Bezugspunkt in die Mitte des 3D-Rechtecks gelegt (mathematisch gleichwertig). */
static void __fastcall my_depth_plane(int *v1, int *v2, int *v3, float *surf)
{
    int z1 = v1[3], z2 = v2[3], z3 = v3[3];
    if (z1 < 0x60000 || z2 < 0x60000 || z3 < 0x60000) return;
    double w1 = 65536.0 / z1, d2 = 65536.0 / z2 - w1, d3 = 65536.0 / z3 - w1;
    double x1 = v1[6], y1 = v1[7];
    double ax = v2[6] - x1, ay = v2[7] - y1;
    double bx = v3[6] - x1, by = v3[7] - y1;
    double det = by * ax - ay * bx;
    double gx = 0.0, gy = 0.0;
    if (det != 0.0) {
        gx = (by * d2 - ay * d3) / det;
        gy = (ax * d3 - bx * d2) / det;
    }
    RECT *rr = MM6_RENDERRECT;
    int xr = (rr->left + rr->right) / 2, yr = (rr->top + rr->bottom) / 2;
    if (!(hd_exp_fix & 2)) { xr = v1[6]; yr = v1[7]; }      /* Bezugspunkt wie im Original (nur fuer Vergleichstests) */
    *(short *)((char *)surf + 0x44) = (short)xr;
    *(short *)((char *)surf + 0x46) = (short)yr;
    surf[0] = (float)(w1 + (xr - x1) * gx + (yr - y1) * gy);
    surf[1] = (float)gx;
    surf[2] = (float)gy;
}

void hd_render_init(void)
{
    for (int c = 0; c < 65536; c++) {
        int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
        lut565[c] = ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
    }
    gf_base = (uint8_t *)GetModuleHandleA("MM6patch.dll");
    /* Pruefen, ob die MM6patch.dll die erwartete Fassung 2.5.7 ist */
    static const struct { uint32_t rva; uint8_t len; uint8_t bytes[8]; } expect_gf[] = {
        { GF_RVA_DRAWCURSOR_FN, 2, { 0x83, 0x3D } },
        { GF_RVA_DXPROXYDRAW, 8, { 0x55, 0x8B, 0xEC, 0xB9, 0x28, 0x00, 0x00, 0x00 } },
        { GF_RVA_TRANSFORMMOUSE, 6, { 0x53, 0x56, 0x57, 0x83, 0xC4, 0xF0 } },
    };
    int gf_ok = gf_base != NULL;
    for (unsigned i = 0; gf_ok && i < sizeof expect_gf / sizeof expect_gf[0]; i++)
        if (memcmp(gf_base + expect_gf[i].rva, expect_gf[i].bytes, expect_gf[i].len)) gf_ok = 0;
    if (gf_ok && *(uint32_t *)(gf_base + GF_RVA_DRAWCURSOR_FN + 2) != (uint32_t)(gf_base + GF_RVA_CURSORX)) gf_ok = 0;
    for (int i = 0; gf_ok && i < 6; i++) {                  /* die sechs Skalier-Aufrufe in DXProxyDraw */
        const uint8_t *c = gf_base + gf_scale_calls[i];
        if (c[0] != 0xE8 || c + 5 + *(const int32_t *)(c + 1) != gf_base + GF_RVA_RESAMPLE16) gf_ok = 0;
    }
    if (!gf_ok) {
        hd_log("render: MM6patch.dll passt nicht zu Version 2.5.7, hochaufgeloestes 3D-Bild bleibt aus");
        gf_base = NULL;
        return;
    }
    /* Pruefen, ob an allen Einhaengepunkten der erwartete Originalcode steht (richtige Fassung der MM6.exe) */
    static const struct { uint32_t addr; uint8_t len; uint8_t bytes[6]; } expect_exe[] = {
        { FN_DRAW_OUTDOOR, 5, { 0xA1, 0xA8, 0x8C, 0x90, 0x00 } },
        { FN_DRAW_INDOOR, 6, { 0x8B, 0x0D, 0xA8, 0xD2, 0x52, 0x00 } },
        { 0x478880, 6, { 0x83, 0xEC, 0x2C, 0x8B, 0x41, 0x0C } },
        { CALL_INDOOR_SETUP, 1, { 0xE8 } },
        { CALL_INDOOR_PARTICLES, 1, { 0xE8 } },
        { 0x470A1A, 1, { 0xE8 } },
    };
    for (unsigned i = 0; i < sizeof expect_exe / sizeof expect_exe[0]; i++) {
        if (memcmp((void *)expect_exe[i].addr, expect_exe[i].bytes, expect_exe[i].len)) {
            hd_log("render: MM6.exe hat an %08x unerwarteten Code, hochaufgeloestes 3D-Bild bleibt aus", expect_exe[i].addr);
            gf_base = NULL;
            return;
        }
    }
    workers_init();
    hd_hook_jmp((uint32_t)(gf_base + GF_RVA_DRAWCURSOR_FN), my_draw_cursor);
    orig_dxproxy_draw = (gf_draw_fn)hd_detour((uint32_t)(gf_base + GF_RVA_DXPROXYDRAW), 8, my_dxproxy_draw);
    if (!orig_dxproxy_draw) hd_log("render: FEHLER beim Umleiten der Anzeige");
    /* Der Patch skaliert das Spielbild in Teilen (Raender, Felder, 3D-Ansicht). Die 3D-Ansicht wird uebersprungen,
       wenn sie ohnehin durch das hochaufgeloeste Bild ersetzt wird. Im Breitbild werden unveraenderte Teile aus
       dem vorigen Bild uebernommen. */
    for (int i = 0; i < 6; i++)
        orig_resample = (gf_resample_fn)hd_hook_call((uint32_t)(gf_base + gf_scale_calls[i]), my_resample);
    if (hd_cfg.widescreen) {
        /* Der Patch soll auf breiten Bildschirmen die ganze Flaeche nutzen. Das Bild setzt diese Erweiterung
           dann selbst unverzerrt zusammen. StretchWidthFull = 3,0 als 80-Bit-Gleitkommazahl. */
        static const uint8_t ext3[10] = { 0, 0, 0, 0, 0, 0, 0, 0xC0, 0x00, 0x40 };
        memcpy(gf_base + GF_RVA_STRETCHWFULL, ext3, 10);
        orig_transform_mouse = (gf_mouse_fn)hd_detour((uint32_t)(gf_base + GF_RVA_TRANSFORMMOUSE), 6, my_transform_mouse);
        if (!orig_transform_mouse) hd_log("render: FEHLER beim Umleiten der Maus fuer Breitbild");
    }
    hd_hook_call(0x470A1A, my_cell_visible);
    hd_hook_jmp(0x478880, my_depth_plane);
    orig_draw_outdoor = (draw_outdoor_fn)hd_detour(FN_DRAW_OUTDOOR, 5, my_draw_outdoor);
    orig_indoor_setup = (indoor_setup_fn)hd_hook_call(CALL_INDOOR_SETUP, my_indoor_setup);
    orig_indoor_particles = (particles_fn)hd_hook_call(CALL_INDOOR_PARTICLES, my_indoor_particles);
    orig_draw_indoor = (void_fn)hd_detour(FN_DRAW_INDOOR, 6, my_draw_indoor);
    if (!orig_draw_outdoor || !orig_draw_indoor) hd_log("render: FEHLER beim Umleiten der Zeichenfunktionen");
    hd_log("render: Einhaengepunkte gesetzt (MM6patch.dll bei %p, Breitbild %s, Renderqualitaet %s, %d Arbeitsfaeden)", gf_base,
           hd_cfg.widescreen ? "ein" : "aus", hd_cfg.scale >= 50 ? "fest" : "automatisch", n_workers);
}

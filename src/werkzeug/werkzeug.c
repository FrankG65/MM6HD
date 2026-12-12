/* MM6-HD-Werkzeug: kleines Einstellungsprogramm fuer den Spielordner MM6-HD.
 *
 * Reiter: Uebersicht, Kopieren, Texturpaket, Einstellungen, Protokoll, Erweiterung.
 *
 * Grundsaetze:
 *  - Das Programm schreibt nur in den oben gewaehlten Spielordner und, beim Kopieren, in das Ziel.
 *  - Ein Ordner mit MM6.exe, aber ohne die Erweiterung MM6HD, gilt als Original und wird nie angefasst.
 *  - Bevor eine vorhandene Datei durch eine andere ersetzt wird, fragt das Programm nach. Zur Wahl stehen:
 *    vorher sichern (in den Unterordner "Sicherung"), ohne Sicherung ersetzen oder abbrechen.
 *    Einstellungen und die Erweiterung mm6hd.dll werden vor jeder Aenderung von selbst gesichert.
 *  - Alles, was das Programm tut, steht in werkzeug.log im Spielordner.
 *
 * Bauen:  make -C werkzeug      (i686-w64-mingw32-gcc und i686-w64-mingw32-windres)
 * Diese Datei ist in UTF-8 gespeichert; die Texte der Oberflaeche enthalten Umlaute.
 */
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0601
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <uxtheme.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include "resource.h"

#define APPNAME      T(L"MM6-HD Werkzeug", L"MM6-HD Tool")
#define MAXP         520
#define WM_APP_DONE  (WM_APP + 1)
#define WM_APP_AUTO  (WM_APP + 2)
#define WM_APP_ASK   (WM_APP + 3)

enum { P_OVER, P_COPY, P_TEX, P_SET, P_LOG, P_DLL, P_SETUP, P_COUNT };
enum { JOB_COPY = 1, JOB_TEXON, JOB_CHECK, JOB_SETUP };
enum { PATCH_NONE, PATCH_257, PATCH_OTHER };

/* SHA-256 der Dateien, die der GrayFace MM6 Patch 2.5.7 installiert (in beiden Fassungen dieselben),
 * und der beiden Installationsdateien des Patches (englisch und "for localized versions"). */
#define SHA_MM6EXE_257    "fe3adb9ed62cb300f979ef337a9c093a0115d656ebf9ed758408532699ebf4d7"
#define SHA_PATCHDLL_257  "93c367c2fc19f02efb8fdcfa869ce195dedebfc3f7a5a629287c9d38243d8520"
#define SHA_INSTALLER_LOC "ee23b0a30262a19a30213a3cf57f90ce7cda97cad2089d0d0ec9b6b7c23afaac"
#define SHA_INSTALLER_EN  "29825cf57c2519b341291b2bbd633bc42306ee43f3bca516d25fb6d652879109"
enum { TEX_NONE, TEX_ON, TEX_PARKED, TEX_PARTIAL };

static int g_en;                    /* Sprache der Oberflaeche: 0 = Deutsch, 1 = Englisch */
#define T(de, en)    (g_en ? (en) : (de))
#define NT(n, de1, den, en1, enn)  ((n) == 1 ? T(de1, en1) : T(den, enn))   /* Text fuer genau eins oder fuer mehrere */
#define LANG_OFFSET  100            /* die englischen Dialoge haben die Kennzahl des deutschen plus 100 */

static HINSTANCE g_inst;
static HWND g_main, g_tab, g_page[P_COUNT];
static HFONT g_mono;
static int g_cur;
static wchar_t g_self[MAXP];        /* Ordner, in dem das Werkzeug liegt */
static wchar_t g_selfexe[MAXP];     /* das laufende Werkzeug selbst (voller Pfad der EXE) */
static wchar_t g_dir[MAXP];         /* Spielordner, mit dem gearbeitet wird (leer = noch keiner) */
static wchar_t g_texsrc[MAXP];      /* Ordner mit dem Texturpaket */
static CRITICAL_SECTION g_cs;
static volatile LONG g_cancel;
static int g_busy;
static struct { unsigned long long total, done; wchar_t text[300]; } g_prog;
static wchar_t g_res[12000];        /* Ergebnistext der laufenden Aufgabe */
static struct {
    int kind, texmode, verify, link, page, ctrl;
    int policy;   /* Antwort auf die Frage vor dem Ersetzen: 0 = noch nicht gefragt, 1 = vorher sichern, 2 = ohne Sicherung, -1 = abbrechen */
    wchar_t dir[MAXP], src[MAXP], dst[MAXP], texsrc[MAXP], inst[MAXP];
    wchar_t bakdir[MAXP];   /* Ordner, in den beim Kopieren und Einrichten die ersetzten Dateien gesichert werden */
} g_job;

/* Schalter fuer automatische Tests (siehe WinMain) */
typedef struct { int type, id; wchar_t text[MAXP]; } step_t;
static step_t g_steps[40];
static int g_nsteps, g_step, g_auto, g_auto_no, g_quit_when_idle, g_wait_ms = 1500, g_exit_code, g_paused, g_stay;
static int g_auto_nobak, g_show_ask, g_plain_ask;
static wchar_t g_preset_file[MAXP], g_marker[MAXP];

/* ------------------------------------------------------------------ kleine Helfer */

static void fmtw(wchar_t *out, size_t n, const wchar_t *f, ...)
{
    va_list ap;
    va_start(ap, f);
    _vsnwprintf(out, n, f, ap);
    va_end(ap);
    out[n - 1] = 0;
}

static void pjoin(wchar_t *out, const wchar_t *a, const wchar_t *b) { fmtw(out, MAXP, L"%ls\\%ls", a, b); }
static int exists(const wchar_t *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

static int is_dir(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int parent_of(wchar_t *out, const wchar_t *p)   /* 0, wenn es keinen uebergeordneten Ordner gibt */
{
    wchar_t *s;
    if (out != p) lstrcpynW(out, p, MAXP);
    s = wcsrchr(out, L'\\');
    if (!s) return 0;
    *s = 0;
    return 1;
}

static void mkdirs(const wchar_t *p)
{
    wchar_t t[MAXP], *s;
    lstrcpynW(t, p, MAXP);
    for (s = t + 3; s < t + wcslen(t); s++)
        if (*s == L'\\') { *s = 0; CreateDirectoryW(t, NULL); *s = L'\\'; }
    CreateDirectoryW(t, NULL);
}

static void mkparent(const wchar_t *file)
{
    wchar_t t[MAXP];
    if (parent_of(t, file)) mkdirs(t);
}

static unsigned long long file_size(const wchar_t *p)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &d)) return 0;
    return ((unsigned long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;
}

static void stamp(wchar_t *out)   /* 20261211-221500 */
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    fmtw(out, 32, L"%04d%02d%02d-%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

static void mbtext(wchar_t *out, unsigned long long b)   /* 530,2 MB */
{
    unsigned long long t = b * 10 / 1048576;
    fmtw(out, 32, L"%I64u,%I64u MB", t / 10, t % 10);
}

static int file_time_text(const wchar_t *p, wchar_t *out)   /* 11.12.2026 19:45 */
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    FILETIME lt;
    SYSTEMTIME t;
    out[0] = 0;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &d)) return 0;
    FileTimeToLocalFileTime(&d.ftLastWriteTime, &lt);
    FileTimeToSystemTime(&lt, &t);
    fmtw(out, 32, L"%02d.%02d.%04d %02d:%02d", t.wDay, t.wMonth, t.wYear, t.wHour, t.wMinute);
    return 1;
}

static void full_path(wchar_t *out, const wchar_t *in)   /* vollstaendiger Pfad ohne Schraegstrich am Ende */
{
    wchar_t t[MAXP];
    size_t n;
    while (*in == L' ' || *in == L'"') in++;
    lstrcpynW(t, in, MAXP);
    n = wcslen(t);
    while (n && (t[n - 1] == L' ' || t[n - 1] == L'"')) t[--n] = 0;
    for (wchar_t *s = t; *s; s++) if (*s == L'/') *s = L'\\';
    out[0] = 0;
    if (!t[0]) return;
    if (!GetFullPathNameW(t, MAXP, out, NULL)) lstrcpynW(out, t, MAXP);
    n = wcslen(out);
    while (n > 3 && out[n - 1] == L'\\') out[--n] = 0;
}

static int same_path(const wchar_t *a, const wchar_t *b)
{
    wchar_t x[MAXP], y[MAXP];
    full_path(x, a);
    full_path(y, b);
    return _wcsicmp(x, y) == 0;
}

static int is_inside(const wchar_t *inner, const wchar_t *outer)   /* inner liegt unterhalb von outer */
{
    wchar_t x[MAXP], y[MAXP];
    size_t n;
    full_path(x, inner);
    full_path(y, outer);
    n = wcslen(y);
    return wcslen(x) > n && !_wcsnicmp(x, y, n) && (x[n] == L'\\' || y[n - 1] == L'\\');
}

/* Liest eine Datei ganz in den Speicher (hoechstens max Bytes vom Ende), mit Nullbyte am Schluss. */
static char *read_tail(const wchar_t *p, DWORD max, DWORD *len, int *cut)
{
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz, pos;
    DWORD n, got = 0;
    char *buf;
    if (cut) *cut = 0;
    if (f == INVALID_HANDLE_VALUE) return NULL;
    GetFileSizeEx(f, &sz);
    pos.QuadPart = 0;
    if (sz.QuadPart > max) { pos.QuadPart = sz.QuadPart - max; if (cut) *cut = 1; }
    n = (DWORD)(sz.QuadPart - pos.QuadPart);
    SetFilePointerEx(f, pos, NULL, FILE_BEGIN);
    buf = malloc(n + 2);
    if (buf) { ReadFile(f, buf, n, &got, NULL); buf[got] = 0; buf[got + 1] = 0; }
    CloseHandle(f);
    if (len) *len = got;
    return buf;
}

/* ------------------------------------------------------------------ Protokoll und Meldungen */

static void log_line(const wchar_t *s)
{
    wchar_t p[MAXP], line[2300];
    char u[7000];
    SYSTEMTIME t;
    HANDLE f;
    DWORD w;
    int n;
    /* ohne Spielordner (aus dem Paket gestartet) steht das Protokoll neben dem Werkzeug */
    GetLocalTime(&t);
    pjoin(p, g_dir[0] ? g_dir : g_self, L"werkzeug.log");
    fmtw(line, 2300, L"%04d-%02d-%02d %02d:%02d:%02d  %ls\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, s);
    n = WideCharToMultiByte(CP_UTF8, 0, line, -1, u, sizeof u, NULL, NULL);
    if (n <= 1) return;
    f = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    WriteFile(f, u, n - 1, &w, NULL);
    CloseHandle(f);
}

/* Eine Zeile fuer das Ergebnisfeld und fuer werkzeug.log */
static void note(const wchar_t *f, ...)
{
    wchar_t s[2000];
    size_t l;
    va_list ap;
    va_start(ap, f);
    _vsnwprintf(s, 2000, f, ap);
    va_end(ap);
    s[1999] = 0;
    EnterCriticalSection(&g_cs);
    l = wcslen(g_res);
    if (l + wcslen(s) + 3 < sizeof g_res / sizeof g_res[0]) { wcscpy(g_res + l, s); wcscat(g_res, L"\r\n"); }
    LeaveCriticalSection(&g_cs);
    log_line(s);
}

static void res_clear(void) { EnterCriticalSection(&g_cs); g_res[0] = 0; LeaveCriticalSection(&g_cs); }

static int ask(const wchar_t *text)
{
    if (g_auto) {
        wchar_t s[1800];
        fmtw(s, 1800, T(L"Frage (im Testlauf automatisch mit %ls beantwortet): %ls", L"Question (answered automatically with %ls in a test run): %ls"), g_auto_no ? T(L"Nein", L"No") : T(L"Ja", L"Yes"), text);
        log_line(s);
        return !g_auto_no;
    }
    return MessageBoxW(g_main, text, APPNAME, MB_YESNO | MB_ICONQUESTION) == IDYES;
}

/* Bricht lange Pfade fuer die Anzeige hinter einem Rueckstrich um: Zeilen, die mit einem Laufwerk oder \\ beginnen
 * und laenger als lim Zeichen sind. So bleibt auch das Ende eines langen Pfads in jedem Meldungsfenster lesbar. */
static void wrap_paths(wchar_t *out, size_t n, const wchar_t *in, int lim)
{
    size_t o = 0;
    while (*in && o + 2 < n) {
        const wchar_t *e = wcschr(in, L'\n');
        size_t len = e ? (size_t)(e - in) : wcslen(in);
        int path = len > 3 && ((in[1] == L':' && in[2] == L'\\') || (in[0] == L'\\' && in[1] == L'\\'));
        while (path && len > (size_t)lim) {
            size_t cut = 0;
            for (size_t i = 3; i < (size_t)lim; i++) if (in[i] == L'\\') cut = i + 1;
            if (!cut || o + cut + 2 >= n) break;
            memcpy(out + o, in, cut * sizeof(wchar_t));
            o += cut;
            out[o++] = L'\n';
            in += cut;
            len -= cut;
        }
        if (o + len + 2 >= n) len = n - o - 2;
        memcpy(out + o, in, len * sizeof(wchar_t));
        o += len;
        in += len;
        if (*in == L'\n') { out[o++] = L'\n'; in++; }
    }
    out[o] = 0;
}

/* Frage vor dem Ersetzen vorhandener Dateien, mit drei Antworten:
 * 1 = vorher sichern und ersetzen, 2 = ohne Sicherung ersetzen, 0 = abbrechen (nichts veraendern).
 * Der Text besteht aus der Frage, einer Leerzeile und den Einzelheiten. Nur im Thread des Fensters aufrufen;
 * die laufende Aufgabe fragt ueber job_policy(). */
static int ask3(const wchar_t *text)
{
    typedef HRESULT (WINAPI *td_fn)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);
    const wchar_t *names[3] = { T(L"Abbrechen", L"Cancel"), T(L"Sichern und ersetzen", L"Back up and replace"),
                                T(L"Ohne Sicherung ersetzen", L"Replace without backup") };
    wchar_t s[2600], shown[2400], head[400];
    const wchar_t *body;
    td_fn td = NULL;
    int r = -1;
    if (g_auto && !g_show_ask) {
        r = g_auto_no ? 0 : g_auto_nobak ? 2 : 1;
        fmtw(s, 2600, T(L"Frage (im Testlauf automatisch mit „%ls“ beantwortet): %ls", L"Question (answered automatically with \"%ls\" in a test run): %ls"), names[r], text);
        log_line(s);
        return r;
    }
    if (g_auto) SetTimer(g_main, 5, 700, NULL);   /* Testlauf mit sichtbarer Frage: die Marke fuer das Bildschirmfoto folgt gleich */
    wrap_paths(shown, 2400, text, 62);
    body = wcsstr(shown, L"\n\n");
    lstrcpynW(head, shown, body && body - shown < 399 ? (int)(body - shown) + 1 : 400);
    body = body ? body + 2 : L"";
    if (!g_plain_ask) td = (td_fn)(void *)GetProcAddress(GetModuleHandleW(L"comctl32.dll"), "TaskDialogIndirect");
    if (td) {
        TASKDIALOG_BUTTON b[3] = { { 101, names[1] }, { 102, names[2] }, { IDCANCEL, names[0] } };
        TASKDIALOGCONFIG c;
        int pressed = 0;
        memset(&c, 0, sizeof c);
        c.cbSize = sizeof c;
        c.hwndParent = g_main;
        c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        c.cxWidth = 290;   /* in Dialogeinheiten: breit genug fuer Zeilen mit 62 Zeichen */
        c.pszWindowTitle = APPNAME;
        c.pszMainIcon = TD_WARNING_ICON;
        c.pszMainInstruction = head;
        c.pszContent = body;
        c.cButtons = 3;
        c.pButtons = b;
        c.nDefaultButton = 101;
        if (SUCCEEDED(td(&c, &pressed, NULL, NULL))) r = pressed == 101 ? 1 : pressed == 102 ? 2 : 0;
    }
    if (r < 0) {   /* ohne die neuere Dialogart von Windows: einfache Frage mit Ja, Nein, Abbrechen */
        fmtw(s, 2600, T(L"%ls\n\nJa = vorher sichern und ersetzen\nNein = ohne Sicherung ersetzen\nAbbrechen = nichts verändern", L"%ls\n\nYes = back up first and replace\nNo = replace without backup\nCancel = change nothing"), shown);
        r = MessageBoxW(g_main, s, APPNAME, MB_YESNOCANCEL | MB_ICONWARNING);
        r = r == IDYES ? 1 : r == IDNO ? 2 : 0;
    }
    fmtw(s, 2600, T(L"Frage: %ls Antwort: %ls", L"Question: %ls Answer: %ls"), head, names[r]);
    log_line(s);
    return r;
}

static void tell(const wchar_t *text, UINT icon)
{
    wchar_t s[1800];
    fmtw(s, 1800, T(L"Meldung: %ls", L"Message: %ls"), text);
    log_line(s);
    if (g_auto) { if (icon != MB_ICONINFORMATION) g_exit_code = 2; return; }
    MessageBoxW(g_main, text, APPNAME, MB_OK | icon);
}

static void status(const wchar_t *f, ...)
{
    wchar_t s[400];
    va_list ap;
    va_start(ap, f);
    _vsnwprintf(s, 400, f, ap);
    va_end(ap);
    s[399] = 0;
    SetDlgItemTextW(g_main, IDC_STATUS, s);
}

static void set_text(HWND pg, int id, const wchar_t *f, ...)   /* setzt den Text nur, wenn er sich aendert */
{
    wchar_t s[1500], old[1500];
    va_list ap;
    va_start(ap, f);
    _vsnwprintf(s, 1500, f, ap);
    va_end(ap);
    s[1499] = 0;
    GetDlgItemTextW(pg, id, old, 1500);
    if (wcscmp(s, old)) SetDlgItemTextW(pg, id, s);
}

static void prog_text(const wchar_t *f, ...)
{
    wchar_t s[300];
    va_list ap;
    va_start(ap, f);
    _vsnwprintf(s, 300, f, ap);
    va_end(ap);
    s[299] = 0;
    EnterCriticalSection(&g_cs);
    wcscpy(g_prog.text, s);
    LeaveCriticalSection(&g_cs);
}

static void prog_add(unsigned long long n)
{
    EnterCriticalSection(&g_cs);
    g_prog.done += n;
    LeaveCriticalSection(&g_cs);
}

static void prog_total(unsigned long long n)
{
    EnterCriticalSection(&g_cs);
    g_prog.total = n;
    g_prog.done = 0;
    LeaveCriticalSection(&g_cs);
}

/* ------------------------------------------------------------------ Dateien vergleichen, auflisten, kopieren */

/* 1 = gleich, 0 = verschieden oder nicht lesbar, -1 = abgebrochen */
static int files_equal(const wchar_t *a, const wchar_t *b, int count)
{
    enum { BUF = 262144 };
    HANDLE fa, fb;
    unsigned char *x, *y;
    DWORD ra, rb;
    int r = 1;
    if (!exists(a) || !exists(b) || file_size(a) != file_size(b)) return 0;
    fa = CreateFileW(a, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    fb = CreateFileW(b, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    x = malloc(BUF);
    y = malloc(BUF);
    if (fa == INVALID_HANDLE_VALUE || fb == INVALID_HANDLE_VALUE || !x || !y) r = 0;
    while (r == 1) {
        if (!ReadFile(fa, x, BUF, &ra, NULL) || !ReadFile(fb, y, BUF, &rb, NULL) || ra != rb) { r = 0; break; }
        if (!ra) break;
        if (memcmp(x, y, ra)) { r = 0; break; }
        if (count) { prog_add(ra); if (g_cancel) r = -1; }
    }
    if (fa != INVALID_HANDLE_VALUE) CloseHandle(fa);
    if (fb != INVALID_HANDLE_VALUE) CloseHandle(fb);
    free(x);
    free(y);
    return r;
}

/* Vergleicht eine neue Datei mit der schon vorhandenen und zaehlt dabei im Fortschritt mit.
 * 1 = gleich (der Fortschritt steht danach um whole weiter), 0 = verschieden, -1 = abgebrochen */
static int same_counted(const wchar_t *a, const wchar_t *b, unsigned long long whole)
{
    unsigned long long before;
    int r;
    EnterCriticalSection(&g_cs);
    before = g_prog.done;
    LeaveCriticalSection(&g_cs);
    r = files_equal(a, b, 1);
    EnterCriticalSection(&g_cs);
    g_prog.done = before + (r == 1 ? whole : 0);
    LeaveCriticalSection(&g_cs);
    return r;
}

typedef struct { wchar_t *rel; unsigned long long size; int dir; } fent;
typedef struct { fent *v; int n, cap; unsigned long long bytes; } flist;

static void fl_add(flist *l, const wchar_t *rel, unsigned long long size, int dir)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 256;
        l->v = realloc(l->v, l->cap * sizeof(fent));
    }
    l->v[l->n].rel = _wcsdup(rel);
    l->v[l->n].size = size;
    l->v[l->n].dir = dir;
    l->n++;
    l->bytes += size;
}

static void fl_free(flist *l)
{
    for (int i = 0; i < l->n; i++) free(l->v[i].rel);
    free(l->v);
    memset(l, 0, sizeof *l);
}

/* Listet alle Dateien und Ordner unterhalb von root auf (Pfade relativ zu root). */
static void fl_scan(flist *l, const wchar_t *root, const wchar_t *rel, int (*skip)(const wchar_t *))
{
    wchar_t pat[MAXP], sub[MAXP];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    if (rel[0]) fmtw(pat, MAXP, L"%ls\\%ls\\*", root, rel); else fmtw(pat, MAXP, L"%ls\\*", root);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (rel[0]) fmtw(sub, MAXP, L"%ls\\%ls", rel, fd.cFileName); else lstrcpynW(sub, fd.cFileName, MAXP);
        if (skip && skip(sub)) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            fl_add(l, sub, 0, 1);
            fl_scan(l, root, sub, skip);
        } else {
            fl_add(l, sub, ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow, 0);
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

/* Beim Kopieren des Spielordners bleiben Sicherungen, Protokolle und Testreste zurueck. */
static int skip_game(const wchar_t *rel)
{
    static const wchar_t *top[] = { L"Sicherung", L"shots", L"mm6hd.log", L"werkzeug.log", L"ErrorLog.txt",
                                    L"mm6hd-test.txt", L"mm6hd.ini.bak", NULL };
    for (int i = 0; top[i]; i++) if (!_wcsicmp(rel, top[i])) return 1;
    if (!wcschr(rel, L'\\') && (!_wcsnicmp(rel, L"dump-", 5) || !_wcsnicmp(rel, L"surf-", 5))) return 1;
    return 0;
}

/* Diese Dateien werden am Ziel nie ueberschrieben, wenn es sie dort schon gibt. */
static int keep_existing(const wchar_t *rel)
{
    return !_wcsicmp(rel, L"MM6.ini") || !_wcsicmp(rel, L"mm6hd.ini") || !_wcsicmp(rel, L"mm6lang.ini") ||
           !_wcsicmp(rel, L"data\\new.lod") ||   /* laufender Spielstand, den das Spiel selbst fortschreibt */
           !_wcsnicmp(rel, L"Saves\\", 6);
}

static DWORD CALLBACK copy_cb(LARGE_INTEGER total, LARGE_INTEGER done, LARGE_INTEGER st, LARGE_INTEGER sd, DWORD num,
                              DWORD reason, HANDLE hs, HANDLE hd, LPVOID ctx)
{
    unsigned long long *base = ctx;
    (void)total; (void)st; (void)sd; (void)num; (void)reason; (void)hs; (void)hd;
    EnterCriticalSection(&g_cs);
    g_prog.done = *base + (unsigned long long)done.QuadPart;
    LeaveCriticalSection(&g_cs);
    return g_cancel ? PROGRESS_CANCEL : PROGRESS_CONTINUE;
}

/* 1 = kopiert, 0 = Fehler, -1 = abgebrochen */
static int copy_file(const wchar_t *src, const wchar_t *dst)
{
    unsigned long long base;
    BOOL cancel = FALSE;
    DWORD a;
    mkparent(dst);
    if (exists(dst)) SetFileAttributesW(dst, FILE_ATTRIBUTE_NORMAL);
    EnterCriticalSection(&g_cs);
    base = g_prog.done;
    LeaveCriticalSection(&g_cs);
    if (!CopyFileExW(src, dst, copy_cb, &base, &cancel, 0)) {
        DWORD e = GetLastError();
        if (e == ERROR_REQUEST_ABORTED) return -1;
        note(T(L"FEHLER: %ls ließ sich nicht kopieren (Windows-Fehler %lu).", L"ERROR: %ls could not be copied (Windows error %lu)."), src, e);
        return 0;
    }
    a = GetFileAttributesW(dst);
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) SetFileAttributesW(dst, a & ~FILE_ATTRIBUTE_READONLY);
    EnterCriticalSection(&g_cs);
    g_prog.done = base + file_size(src);
    LeaveCriticalSection(&g_cs);
    return 1;
}

/* moved = verschobene Dateien, replaced = dabei ersetzte vorhandene Dateien, backed = davon vorher gesichert */
typedef struct { int moved, backed, failed, replaced; } cnt_t;

/* Antwort auf die Frage vor dem Ersetzen fuer die laufende Aufgabe: 1 = vorher sichern, 2 = ohne Sicherung,
 * -1 = abbrechen. Gefragt wird hoechstens einmal je Aufgabe und bevor die erste Datei ersetzt wird. file ist die
 * erste betroffene Datei, bakroot der Ordner, in den die Sicherung kaeme. Die Frage stellt das Fenster. */
static int job_policy(const wchar_t *file, const wchar_t *bakroot)
{
    if (!g_job.policy) {
        wchar_t q[1800];
        fmtw(q, 1800, T(L"Vorhandene Dateien ersetzen?\n\nAm Ziel liegt schon eine andere Datei mit diesem Namen:\n%ls\n\nDie Antwort gilt auch für alle weiteren Dateien dieser Aufgabe. Mit Sicherung kommen die bisherigen Dateien vor dem Ersetzen nach:\n%ls",
                        L"Replace existing files?\n\nThe destination already contains a different file with this name:\n%ls\n\nThe answer also applies to all further files of this task. With a backup, the current files are first moved to:\n%ls"), file, bakroot);
        g_job.policy = (int)SendMessageW(g_main, WM_APP_ASK, 0, (LPARAM)q);
        if (g_job.policy != 1 && g_job.policy != 2) g_job.policy = -1;
    }
    return g_job.policy;
}

/* Vor dem Ersetzen der vorhandenen, anderen Datei file: fragt (job_policy) und legt sie auf Wunsch nach bakroot\rel.
 * 1 = darf ersetzt werden, 0 = Fehler (die Datei bleibt unveraendert), -1 = abgebrochen */
static int guard_replace(const wchar_t *file, const wchar_t *bakroot, const wchar_t *rel, cnt_t *n)
{
    wchar_t k[MAXP];
    int p = job_policy(file, bakroot);
    if (p < 0) return -1;
    if (p == 2) { n->replaced++; return 1; }
    pjoin(k, bakroot, rel);
    if (exists(k)) return 1;   /* in dieser Aufgabe schon gesichert: der erste Stand bleibt die Sicherung */
    mkparent(k);
    SetFileAttributesW(file, FILE_ATTRIBUTE_NORMAL);
    if (!MoveFileExW(file, k, MOVEFILE_COPY_ALLOWED)) {
        note(T(L"FEHLER: %ls ließ sich nicht sichern (Windows-Fehler %lu). Die Datei bleibt unverändert.", L"ERROR: %ls could not be backed up (Windows error %lu). The file stays unchanged."), rel, GetLastError());
        return 0;
    }
    n->replaced++;
    n->backed++;
    return 1;
}

/* Verschiebt eine Datei oder einen Ordner von src nach dst und fuehrt Ordner dabei zusammen.
 * Liegt am Ziel schon eine andere Datei, kommt sie vorher nach bak (wenn bak angegeben ist), sonst wird sie ersetzt. */
static void move_merge(const wchar_t *src, const wchar_t *dst, const wchar_t *bak, cnt_t *n)
{
    if (is_dir(src)) {
        wchar_t pat[MAXP], s[MAXP], d[MAXP], k[MAXP];
        wchar_t (*names)[MAX_PATH] = NULL;
        int cnt = 0, cap = 0;
        WIN32_FIND_DATAW fd;
        HANDLE h;
        if (!exists(dst)) {
            mkparent(dst);
            if (MoveFileW(src, dst)) { n->moved++; return; }
        }
        mkdirs(dst);
        fmtw(pat, MAXP, L"%ls\\*", src);
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                if (cnt == cap) { cap = cap ? cap * 2 : 64; names = realloc(names, cap * sizeof *names); }
                lstrcpynW(names[cnt++], fd.cFileName, MAX_PATH);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        for (int i = 0; i < cnt; i++) {
            pjoin(s, src, names[i]);
            pjoin(d, dst, names[i]);
            if (bak) pjoin(k, bak, names[i]);
            move_merge(s, d, bak ? k : NULL, n);
        }
        free(names);
        RemoveDirectoryW(src);   /* gelingt nur, wenn der Ordner leer geworden ist */
        return;
    }
    if (exists(dst)) {
        if (files_equal(src, dst, 0) == 1) {
            SetFileAttributesW(src, FILE_ATTRIBUTE_NORMAL);
            DeleteFileW(src);
            return;
        }
        SetFileAttributesW(dst, FILE_ATTRIBUTE_NORMAL);
        if (bak) {
            mkparent(bak);
            if (!MoveFileExW(dst, bak, MOVEFILE_REPLACE_EXISTING)) { n->failed++; return; }
            n->backed++;
        }
        n->replaced++;
    } else {
        mkparent(dst);
    }
    if (MoveFileExW(src, dst, MOVEFILE_REPLACE_EXISTING)) n->moved++; else n->failed++;
}

/* Wuerde move_merge(src, dst) eine vorhandene, andere Datei ersetzen? Dann 1, und out nennt die erste solche Datei. */
static int merge_conflict(const wchar_t *src, const wchar_t *dst, wchar_t *out)
{
    if (!exists(dst)) return 0;
    if (is_dir(src)) {
        wchar_t pat[MAXP], a[MAXP], b[MAXP];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int found = 0;
        fmtw(pat, MAXP, L"%ls\\*", src);
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return 0;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            pjoin(a, src, fd.cFileName);
            pjoin(b, dst, fd.cFileName);
            found = merge_conflict(a, b, out);
        } while (!found && FindNextFileW(h, &fd));
        FindClose(h);
        return found;
    }
    if (is_dir(dst) || files_equal(src, dst, 0) == 1) return 0;
    lstrcpynW(out, dst, MAXP);
    return 1;
}

/* ------------------------------------------------------------------ Spielordner erkennen */

static int is_hd_folder(const wchar_t *dir)   /* Ordner mit MM6.exe und der Erweiterung MM6HD */
{
    wchar_t a[MAXP], b[MAXP], c[MAXP];
    if (!dir[0]) return 0;
    pjoin(a, dir, L"MM6.exe");
    pjoin(b, dir, L"ExeMods\\mm6hd.dll");
    pjoin(c, dir, L"mm6hd.ini");
    return exists(a) && (exists(b) || exists(c));
}

static int has_game(const wchar_t *dir)
{
    wchar_t a[MAXP];
    pjoin(a, dir, L"MM6.exe");
    return exists(a);
}

/* Zweiter Weg, ein laufendes Spiel zu erkennen: gehoert eines der sichtbaren Fenster zu dieser MM6.exe? */
static BOOL CALLBACK win_cb(HWND w, LPARAM lp)
{
    struct { const wchar_t *exe; int found; } *c = (void *)lp;
    wchar_t path[MAXP];
    DWORD pid = 0, n = MAXP;
    HANDLE p;
    GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId()) return TRUE;
    p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return TRUE;
    if (QueryFullProcessImageNameW(p, 0, path, &n) && same_path(path, c->exe)) c->found = 1;
    CloseHandle(p);
    return !c->found;
}

static int game_running(const wchar_t *dir)
{
    struct { const wchar_t *exe; int found; } wc;
    wchar_t exe[MAXP], path[MAXP];
    PROCESSENTRY32W pe;
    HANDLE s, p;
    DWORD n;
    int found = 0;
    pjoin(exe, dir, L"MM6.exe");
    s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (s == INVALID_HANDLE_VALUE) return 0;
    pe.dwSize = sizeof pe;
    if (Process32FirstW(s, &pe)) do {
        if (_wcsicmp(pe.szExeFile, L"MM6.exe")) continue;
        p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        n = MAXP;
        if (p && QueryFullProcessImageNameW(p, 0, path, &n)) { if (same_path(path, exe)) found = 1; }
        else found = 1;   /* Pfad nicht lesbar: vorsichtshalber als laufend werten */
        if (p) CloseHandle(p);
    } while (!found && Process32NextW(s, &pe));
    CloseHandle(s);
    if (!found) {
        wc.exe = exe;
        wc.found = 0;
        EnumWindows(win_cb, (LPARAM)&wc);
        found = wc.found;
    }
    return found;
}

/* ------------------------------------------------------------------ Texturpaket */

/* Alles, was zum Texturpaket gehoert: die Dateien des Pakets und was MMExtension beim Spielen anlegt. */
static const wchar_t *tex_items[] = {
    L"data\\hd.bitmaps.lod", L"data\\hd.sprites.lod", L"Scripts", L"ExeMods\\MMExtension.dll", L"ExeMods\\MMExtension",
    L"MMExtension.txt", L"LIESMICH-Texturpaket.txt", L"pruefsummen-texturpaket.sha256", L"checksums-textures.sha256", L"DataFiles", L"data\\Tables", NULL
};

static int is_texpack(const wchar_t *p)
{
    static const wchar_t *need[] = { L"data\\hd.bitmaps.lod", L"data\\hd.sprites.lod", L"Scripts\\General\\mm6hd.lua",
                                     L"ExeMods\\MMExtension.dll", NULL };
    wchar_t a[MAXP];
    if (!p[0]) return 0;
    for (int i = 0; need[i]; i++) { pjoin(a, p, need[i]); if (!exists(a)) return 0; }
    return 1;
}

/* Datei vorhanden oder Ordner mit mindestens einer Datei darin (leere Ordner zaehlen nicht) */
static int has_files(const wchar_t *p)
{
    wchar_t pat[MAXP], s[MAXP];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int found = 0;
    if (!exists(p)) return 0;
    if (!is_dir(p)) return 1;
    fmtw(pat, MAXP, L"%ls\\*", p);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        pjoin(s, p, fd.cFileName);
        found = has_files(s);
    } while (!found && FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

/* Der Ordner mit dem Texturpaket darf MM6-HD-Texturpaket oder MM6HD-Textures heissen. Sucht ihn in parent. */
static const wchar_t *tex_names[] = { L"MM6-HD-Texturpaket", L"MM6HD-Textures", NULL };

static int texpack_in(const wchar_t *parent, wchar_t *out)
{
    wchar_t c[MAXP];
    for (int i = 0; tex_names[i]; i++) {
        pjoin(c, parent, tex_names[i]);
        if (is_texpack(c)) { lstrcpynW(out, c, MAXP); return 1; }
    }
    return 0;
}

static int tex_state(const wchar_t *dir)
{
    wchar_t a[MAXP];
    int any = 0;
    if (is_texpack(dir)) return TEX_ON;
    for (int i = 0; tex_items[i]; i++) { pjoin(a, dir, tex_items[i]); if (has_files(a)) any = 1; }
    if (any) return TEX_PARTIAL;
    pjoin(a, dir, L"Sicherung\\Texturpaket-aus\\data\\hd.bitmaps.lod");
    return exists(a) ? TEX_PARKED : TEX_NONE;
}

/* Schaltet das Texturpaket im Spielordner dir ein: zuerst aus Sicherung\Texturpaket-aus, sonst aus texsrc.
 * tl ist die schon gelesene Dateiliste von texsrc oder NULL. Rueckgabe 0 = gut, 1 = Fehler, 2 = abgebrochen.
 * Liegt im Spielordner schon eine andere Datei gleichen Namens, wird vor der ersten Aenderung gefragt (job_policy);
 * gesichert wird nach Sicherung\Vor-Texturpaket, von dort holt das Ausschalten die Dateien zurueck. */
static int tex_install(const wchar_t *dir, const wchar_t *texsrc, flist *tl)
{
    wchar_t park[MAXP], bak[MAXP], a[MAXP], b[MAXP], first[MAXP], st[32];
    unsigned long long mul = g_job.verify ? 2 : 1;
    cnt_t n = { 0, 0, 0, 0 };
    flist own = { 0 };
    int rc = 0, copied = 0, same = 0, changed = 0, r;
    fmtw(park, MAXP, L"%ls\\Sicherung\\Texturpaket-aus", dir);
    fmtw(bak, MAXP, L"%ls\\Sicherung\\Vor-Texturpaket", dir);
    if (exists(bak)) { stamp(st); fmtw(bak, MAXP, L"%ls\\Sicherung\\Vor-Texturpaket-%ls", dir, st); }
    if (is_dir(park)) {
        prog_text(T(L"Hole das Texturpaket aus Sicherung\\Texturpaket-aus zurück ...", L"Restoring the texture pack from Sicherung\\Texturpaket-aus ..."));
        if (merge_conflict(park, dir, first) && job_policy(first, bak) < 0) {
            note(T(L"Abgebrochen. Es wurde nichts verändert.", L"Cancelled. Nothing was changed."));
            return 2;
        }
        move_merge(park, dir, g_job.policy == 2 ? NULL : bak, &n);
        changed = 1;
        if (n.failed) { note(T(L"FEHLER: %d Dateien ließen sich nicht zurückholen.", L"ERROR: %d files could not be restored."), n.failed); return 1; }
        note(T(L"Texturpaket aus Sicherung\\Texturpaket-aus zurückgeholt.", L"Texture pack restored from Sicherung\\Texturpaket-aus."));
    }
    if (tex_state(dir) != TEX_ON) {
        ULARGE_INTEGER fr;
        char *ts;   /* je Datei: 0 = im Spielordner neu, 1 = liegt dort gleich vor, 2 = liegt dort anders vor */
        if (!is_texpack(texsrc)) {
            note(T(L"FEHLER: Der Ordner mit dem Texturpaket fehlt oder ist unvollständig: %ls", L"ERROR: The folder with the texture pack is missing or incomplete: %ls"), texsrc[0] ? texsrc : T(L"(nicht angegeben)", L"(not specified)"));
            return 1;
        }
        if (!tl) { prog_text(T(L"Lese den Inhalt des Texturpakets ...", L"Reading the contents of the texture pack ...")); fl_scan(&own, texsrc, L"", NULL); tl = &own; prog_total(own.bytes * mul); }
        if (GetDiskFreeSpaceExW(dir, &fr, NULL, NULL) && fr.QuadPart < tl->bytes + 20 * 1048576ULL) {
            wchar_t m[32];
            mbtext(m, tl->bytes);
            note(T(L"FEHLER: Auf dem Laufwerk ist zu wenig Platz frei (gebraucht werden %ls).", L"ERROR: Not enough free space on the drive (%ls needed)."), m);
            fl_free(&own);
            return 1;
        }
        ts = calloc(tl->n + 1, 1);
        first[0] = 0;
        /* zuerst nur vergleichen: Was liegt schon im Spielordner, und ist es gleich? Noch wird nichts veraendert. */
        for (int i = 0; i < tl->n && !rc; i++) {
            fent *e = &tl->v[i];
            if (e->dir) continue;
            pjoin(a, texsrc, e->rel);
            pjoin(b, dir, e->rel);
            if (!exists(b)) continue;
            prog_text(T(L"Vergleiche %ls", L"Comparing %ls"), e->rel);
            r = same_counted(a, b, e->size * mul);
            if (r < 0) rc = 2;
            else if (r) { ts[i] = 1; same++; }
            else { ts[i] = 2; if (!first[0]) lstrcpynW(first, b, MAXP); }
        }
        /* fragen, bevor die erste vorhandene Datei ersetzt wird */
        if (!rc && first[0] && job_policy(first, bak) < 0) rc = 2;
        for (int i = 0; i < tl->n && !rc; i++) {
            fent *e = &tl->v[i];
            pjoin(a, texsrc, e->rel);
            pjoin(b, dir, e->rel);
            if (e->dir) { mkdirs(b); continue; }
            if (ts[i] == 1) continue;
            changed = 1;
            if (ts[i] == 2) {
                r = guard_replace(b, bak, e->rel, &n);
                if (r <= 0) { rc = r < 0 ? 2 : 1; break; }
            }
            prog_text(T(L"Kopiere %ls", L"Copying %ls"), e->rel);
            r = copy_file(a, b);
            if (r < 0) rc = 2; else if (!r) rc = 1;
            else {
                copied++;
                if (g_job.verify) {
                    r = files_equal(a, b, 1);
                    if (r < 0) rc = 2;
                    else if (!r) { note(T(L"FEHLER: %ls ist im Spielordner nicht gleich der Quelle.", L"ERROR: %ls in the game folder does not match the source."), e->rel); rc = 1; }
                }
            }
        }
        free(ts);
        fl_free(&own);
        if (!rc) note(T(L"Texturpaket aus %ls eingebaut: %d Dateien kopiert, %d schon vorhanden und gleich.", L"Texture pack installed from %ls: %d files copied, %d already present and identical."), texsrc, copied, same);
    }
    else if (tl) prog_add(tl->bytes * mul);   /* war schon vollstaendig: nichts zu kopieren */
    if (n.backed) note(NT(n.backed, L"%d vorhandene Datei wurde vorher gesichert in %ls.", L"%d vorhandene Dateien wurden vorher gesichert in %ls.", L"%d existing file was backed up first to %ls.", L"%d existing files were backed up first to %ls."), n.backed, bak);
    if (n.replaced > n.backed) note(NT(n.replaced - n.backed, L"%d vorhandene Datei wurde ohne Sicherung ersetzt.", L"%d vorhandene Dateien wurden ohne Sicherung ersetzt.", L"%d existing file was replaced without a backup.", L"%d existing files were replaced without a backup."), n.replaced - n.backed);
    if (!rc && !n.replaced) note(T(L"Es wurde keine vorhandene Datei ersetzt.", L"No existing file was replaced."));
    if (rc == 2) note(changed ? T(L"Abgebrochen. Das Texturpaket ist unvollständig; bitte noch einmal einschalten oder ausschalten.", L"Cancelled. The texture pack is incomplete; please switch it on or off once more.")
                              : T(L"Abgebrochen. Es wurde nichts verändert.", L"Cancelled. Nothing was changed."));
    if (!rc && tex_state(dir) != TEX_ON) { note(T(L"FEHLER: Das Texturpaket ist nach dem Einbau nicht vollständig.", L"ERROR: The texture pack is not complete after installation.")); rc = 1; }
    if (!rc) {
        pjoin(a, dir, L"DataFiles");
        note(T(L"Das Texturpaket ist eingeschaltet.%ls", L"The texture pack is switched on.%ls"), exists(a) ? L"" :
             T(L" Beim nächsten Spielstart meldet MMExtension auf Englisch, dass es Tabellen anlegt: mit OK bestätigen. Die ersten beiden Spielstarts dauern rund 20 Sekunden länger.", L" On the next game start MMExtension reports that it is going to generate tables: confirm with OK. The first two game starts take about 20 seconds longer."));
    }
    pjoin(a, dir, L"Sicherung");
    RemoveDirectoryW(a);   /* nur, wenn der Ordner leer ist */
    return rc;
}

static int tex_off(const wchar_t *dir)
{
    wchar_t a[MAXP], b[MAXP], k[MAXP], bak[MAXP], old[MAXP], st[32];
    cnt_t n = { 0, 0, 0, 0 }, m = { 0, 0, 0, 0 };
    stamp(st);
    /* Liegt in Sicherung\Texturpaket-aus schon eine andere Datei gleichen Namens, kommt sie vorher in einen eigenen Ordner. */
    fmtw(old, MAXP, L"%ls\\Sicherung\\Texturpaket-aus-alt-%ls", dir, st);
    for (int i = 0; tex_items[i]; i++) {
        pjoin(a, dir, tex_items[i]);
        if (!exists(a)) continue;
        fmtw(b, MAXP, L"%ls\\Sicherung\\Texturpaket-aus\\%ls", dir, tex_items[i]);
        pjoin(k, old, tex_items[i]);
        move_merge(a, b, k, &n);
    }
    if (n.failed) { note(T(L"FEHLER: %d Dateien ließen sich nicht verschieben. Läuft das Spiel noch?", L"ERROR: %d files could not be moved. Is the game still running?"), n.failed); return 1; }
    note(T(L"Texturpaket ausgeschaltet. Es liegt jetzt in Sicherung\\Texturpaket-aus und ist von dort sofort wieder einschaltbar.", L"Texture pack switched off. It is now in Sicherung\\Texturpaket-aus and can be switched on again from there at once."));
    if (n.backed) note(T(L"%d ältere Dateien, die schon in Sicherung\\Texturpaket-aus lagen und anders waren, liegen jetzt in %ls.", L"%d older files that were already in Sicherung\\Texturpaket-aus and differed are now in %ls."), n.backed, old);
    fmtw(bak, MAXP, L"%ls\\Sicherung\\Vor-Texturpaket", dir);
    if (is_dir(bak)) {
        fmtw(old, MAXP, L"%ls\\Sicherung\\Vor-Zuruecklegen-%ls", dir, st);
        move_merge(bak, dir, old, &m);
        if (m.failed) { note(T(L"FEHLER: %d gesicherte Dateien ließen sich nicht zurücklegen, sie liegen weiter in %ls.", L"ERROR: %d backed-up files could not be put back, they remain in %ls."), m.failed, bak); return 1; }
        note(T(L"Die vor dem Einbau gesicherten Dateien liegen wieder an ihrem Platz.", L"The files backed up before installation are back in their place."));
        if (m.backed) note(T(L"%d Dateien, die inzwischen an diesen Plätzen lagen, wurden vorher gesichert in %ls.", L"%d files that had meanwhile taken these places were backed up first to %ls."), m.backed, old);
    }
    return 0;
}

/* Loescht ausschliesslich unterhalb von ...\Sicherung\Texturpaket-aus. */
static int rm_tree(const wchar_t *p)
{
    if (!wcsstr(p, L"\\Sicherung\\Texturpaket-aus")) return 0;
    if (is_dir(p)) {
        wchar_t pat[MAXP], s[MAXP];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        fmtw(pat, MAXP, L"%ls\\*", p);
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                pjoin(s, p, fd.cFileName);
                rm_tree(s);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        return RemoveDirectoryW(p);
    }
    SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
    return DeleteFileW(p);
}

/* ------------------------------------------------------------------ Pruefsummen (SHA-256) */

typedef struct { unsigned int h[8]; unsigned long long len; unsigned char buf[64]; int n; } sha_t;

static const unsigned int sha_k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(sha_t *s, const unsigned char *p)
{
    unsigned int w[64], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++) w[i] = (unsigned int)p[i * 4] << 24 | p[i * 4 + 1] << 16 | p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (; i < 64; i++) {
        unsigned int s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        unsigned int s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + sha_k[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha_init(sha_t *s)
{
    static const unsigned int iv[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, iv, sizeof iv);
    s->len = 0;
    s->n = 0;
}

static void sha_update(sha_t *s, const unsigned char *p, size_t n)
{
    s->len += n;
    while (n) {
        size_t k = 64 - s->n;
        if (k > n) k = n;
        memcpy(s->buf + s->n, p, k);
        s->n += (int)k; p += k; n -= k;
        if (s->n == 64) { sha_block(s, s->buf); s->n = 0; }
    }
}

static void sha_final(sha_t *s, char hex[65])
{
    unsigned long long bits = s->len * 8;
    unsigned char pad[72] = { 0x80 }, lenb[8];
    int padn = (s->n < 56) ? 56 - s->n : 120 - s->n;
    for (int i = 0; i < 8; i++) lenb[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha_update(s, pad, padn);
    sha_update(s, lenb, 8);
    for (int i = 0; i < 8; i++) sprintf(hex + i * 8, "%08x", s->h[i]);
}

/* 1 = berechnet, 0 = nicht lesbar, -1 = abgebrochen */
static int sha256_file(const wchar_t *p, char hex[65])
{
    enum { BUF = 262144 };
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    unsigned char *buf;
    sha_t s;
    DWORD r;
    int rc = 1;
    if (f == INVALID_HANDLE_VALUE) return 0;
    buf = malloc(BUF);
    sha_init(&s);
    while (ReadFile(f, buf, BUF, &r, NULL) && r) {
        sha_update(&s, buf, r);
        prog_add(r);
        if (g_cancel) { rc = -1; break; }
    }
    CloseHandle(f);
    free(buf);
    sha_final(&s, hex);
    return rc;
}

/* Prueft den Spielordner gegen alle Listen pruefsummen*.sha256, die in ihm liegen. */
static int job_check(void)
{
    typedef struct { char hex[65]; wchar_t rel[MAX_PATH]; } chk_t;
    const wchar_t *dir = g_job.dir;
    wchar_t pat[MAXP], p[MAXP], bad[1200] = L"", miss[1200] = L"";
    WIN32_FIND_DATAW fd;
    HANDLE h;
    chk_t *v = NULL;
    int n = 0, cap = 0, lists = 0, ok = 0, nbad = 0, nmiss = 0, rc = 0;
    unsigned long long total = 0;
    for (int art = 0; art < 2; art++) {
    fmtw(pat, MAXP, art ? L"%ls\\checksums*.sha256" : L"%ls\\pruefsummen*.sha256", dir);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char *buf, *line, *next;
            pjoin(p, dir, fd.cFileName);
            buf = read_tail(p, 4 * 1048576, NULL, NULL);
            if (!buf) continue;
            lists++;
            for (line = buf; line && *line; line = next) {
                char *e = strpbrk(line, "\r\n"), *name;
                next = e ? e + 1 : NULL;
                if (e) *e = 0;
                if (strlen(line) < 67 || strspn(line, "0123456789abcdefABCDEF") != 64) continue;
                name = line + 64;
                while (*name == ' ' || *name == '*') name++;
                if (!strncmp(name, "./", 2)) name += 2;
                if (n == cap) { cap = cap ? cap * 2 : 128; v = realloc(v, cap * sizeof *v); }
                memcpy(v[n].hex, line, 64);
                v[n].hex[64] = 0;
                CharLowerA(v[n].hex);
                MultiByteToWideChar(CP_UTF8, 0, name, -1, v[n].rel, MAX_PATH);
                for (wchar_t *s = v[n].rel; *s; s++) if (*s == L'/') *s = L'\\';
                n++;
            }
            free(buf);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    }
    if (!n) {
        note(T(L"Im Spielordner liegt keine Prüfsummenliste (pruefsummen.sha256 oder checksums-mm6hd.sha256). Es wurde nichts geprüft.", L"There is no checksum list in the game folder (checksums-mm6hd.sha256 or pruefsummen.sha256). Nothing was verified."));
        free(v);
        return 1;
    }
    for (int i = 0; i < n; i++) { pjoin(p, dir, v[i].rel); total += file_size(p); }
    prog_total(total);
    for (int i = 0; i < n && rc != 2; i++) {
        char hex[65];
        int r;
        pjoin(p, dir, v[i].rel);
        prog_text(T(L"Prüfe %ls", L"Verifying %ls"), v[i].rel);
        if (!exists(p)) {
            if (nmiss++ < 8 && wcslen(miss) < 1000) { wcscat(miss, L"\r\n   "); wcscat(miss, v[i].rel); }
            continue;
        }
        r = sha256_file(p, hex);
        if (r < 0) { rc = 2; break; }
        if (r && !strcmp(hex, v[i].hex)) ok++;
        else if (nbad++ < 8 && wcslen(bad) < 1000) { wcscat(bad, L"\r\n   "); wcscat(bad, v[i].rel); }
    }
    free(v);
    if (rc == 2) { note(T(L"Prüfung abgebrochen.", L"Verification cancelled.")); return 2; }
    if (!nbad && !nmiss) note(T(L"%d Dateien geprüft: alle vollständig und unverändert.", L"%d files verified: all complete and unchanged."), ok);
    else {
        note(T(L"%d Dateien geprüft: %d in Ordnung, %d verändert, %d nicht vorhanden.", L"%d files verified: %d OK, %d changed, %d missing."), n, ok, nbad, nmiss);
        if (nbad) note(T(L"Verändert:%ls%ls", L"Changed:%ls%ls"), bad, nbad > 8 ? L"\r\n   ..." : L"");
        if (nmiss) note(T(L"Es fehlen:%ls%ls", L"Missing:%ls%ls"), miss, nmiss > 8 ? L"\r\n   ..." : L"");
        rc = 1;
    }
    return rc;
}

/* ------------------------------------------------------------------ Kopieren des Spielordners */

static int job_copy(void)
{
    const wchar_t *src = g_job.src, *dst = g_job.dst;
    wchar_t a[MAXP], b[MAXP], vol[MAXP], m[32], td[MAXP] = L"", tbak[MAXP], first[MAXP] = L"";
    unsigned long long need, mul = g_job.verify ? 2 : 1, bytes = 0;
    ULARGE_INTEGER fr;
    flist fl = { 0 }, tl = { 0 };
    cnt_t n = { 0, 0, 0, 0 }, tn = { 0, 0, 0, 0 };
    char *fs, *ts;   /* je Datei: 0 = am Ziel neu, 1 = liegt dort gleich vor, 2 = liegt dort anders vor, 3 = bleibt, wie sie ist */
    int copied = 0, kept = 0, same = 0, tsame = 0, tc = 0, rc = 0, r, self_skipped = 0, existed, started, tex_there = 0;

    prog_text(T(L"Lese den Inhalt des Spielordners ...", L"Reading the contents of the game folder ..."));
    fl_scan(&fl, src, L"", skip_game);
    if (g_job.texmode) fl_scan(&tl, g_job.texsrc, L"", NULL);
    need = fl.bytes + tl.bytes;
    prog_total(need * mul);
    existed = has_files(dst);
    fs = calloc(fl.n + 1, 1);
    ts = calloc(tl.n + 1, 1);
    fmtw(tbak, MAXP, L"%ls\\Texturpaket-Ordner", g_job.bakdir);

    lstrcpynW(vol, dst, MAXP);
    while (!is_dir(vol) && parent_of(vol, vol)) ;
    if (wcslen(vol) == 2) wcscat(vol, L"\\");
    if (GetDiskFreeSpaceExW(vol, &fr, NULL, NULL) && fr.QuadPart < need + 20 * 1048576ULL) {
        mbtext(m, need);
        note(T(L"FEHLER: Am Ziel ist zu wenig Platz frei (gebraucht werden %ls).", L"ERROR: Not enough free space at the destination (%ls needed)."), m);
        rc = 1;
    }
    if (!rc) {
        mkdirs(dst);
        if (!is_dir(dst)) { note(T(L"FEHLER: Der Zielordner lässt sich nicht anlegen: %ls", L"ERROR: The destination folder cannot be created: %ls"), dst); rc = 1; }
    }
    if (g_job.texmode == 2) {   /* der Ordner behaelt am Ziel den Namen, den er an der Quelle hat */
        wchar_t par[MAXP];
        const wchar_t *nm = wcsrchr(g_job.texsrc, L'\\');
        if (!parent_of(par, dst)) lstrcpynW(par, dst, MAXP);
        pjoin(td, par, nm && nm[1] ? nm + 1 : tex_names[0]);
        if (same_path(td, g_job.texsrc)) {   /* der Zusatz liegt schon genau dort */
            tex_there = 1;
            prog_add(tl.bytes * mul);
            tl.n = 0;
        }
    }

    /* 1. Nur vergleichen: Was liegt am Ziel schon, und ist es gleich? Noch wird nichts veraendert. */
    for (int i = 0; i < fl.n && !rc; i++) {
        fent *e = &fl.v[i];
        if (e->dir) continue;
        pjoin(a, src, e->rel);
        pjoin(b, dst, e->rel);
        if (keep_existing(e->rel) && exists(b)) { fs[i] = 3; kept++; prog_add(e->size * mul); continue; }
        if (same_path(b, g_selfexe)) {   /* das laufende Werkzeug kann sich nicht selbst ersetzen */
            self_skipped = files_equal(a, b, 0) == 1 ? 0 : 1;
            fs[i] = 3;
            prog_add(e->size * mul);
            continue;
        }
        if (!existed || !exists(b)) continue;
        prog_text(T(L"Vergleiche %ls", L"Comparing %ls"), e->rel);
        r = same_counted(a, b, e->size * mul);
        if (r < 0) rc = 2;
        else if (r) { fs[i] = 1; same++; }
        else { fs[i] = 2; if (!first[0]) lstrcpynW(first, b, MAXP); }
    }
    for (int i = 0; g_job.texmode == 2 && i < tl.n && !rc; i++) {
        fent *e = &tl.v[i];
        if (e->dir) continue;
        pjoin(a, g_job.texsrc, e->rel);
        pjoin(b, td, e->rel);
        if (!exists(b)) continue;
        prog_text(T(L"Vergleiche Texturpaket: %ls", L"Comparing texture pack: %ls"), e->rel);
        r = same_counted(a, b, e->size * mul);
        if (r < 0) rc = 2;
        else if (r) { ts[i] = 1; tsame++; }
        else { ts[i] = 2; if (!first[0]) lstrcpynW(first, b, MAXP); }
    }
    /* 2. Fragen, bevor die erste vorhandene Datei ersetzt wird (wenn das nicht schon vor dem Start geklaert wurde) */
    if (!rc && first[0] && job_policy(first, g_job.bakdir) < 0) rc = 2;
    if (rc == 2) note(T(L"Abgebrochen. Am Ziel wurde nichts verändert.", L"Cancelled. Nothing was changed at the destination."));
    started = !rc;

    /* 3. Kopieren */
    for (int i = 0; i < fl.n && !rc; i++) {
        fent *e = &fl.v[i];
        pjoin(a, src, e->rel);
        pjoin(b, dst, e->rel);
        if (e->dir) { mkdirs(b); continue; }
        if (fs[i] == 1 || fs[i] == 3) continue;
        if (fs[i] == 2) {
            r = guard_replace(b, g_job.bakdir, e->rel, &n);
            if (r <= 0) { rc = r < 0 ? 2 : 1; break; }
        }
        prog_text(T(L"Kopiere %ls", L"Copying %ls"), e->rel);
        r = copy_file(a, b);
        if (r < 0) rc = 2; else if (!r) rc = 1;
        else {
            copied++;
            bytes += e->size;
            if (g_job.verify) {
                r = files_equal(a, b, 1);
                if (r < 0) rc = 2;
                else if (!r) { note(T(L"FEHLER: %ls ist am Ziel nicht gleich der Quelle.", L"ERROR: %ls at the destination does not match the source."), e->rel); rc = 1; }
            }
        }
    }
    if (rc == 2 && started) note(T(L"Abgebrochen. Am Ziel liegt ein unvollständiger Stand; zum Fertigstellen noch einmal kopieren.", L"Cancelled. The destination is incomplete; copy once more to finish."));
    if (!rc) {
        mbtext(m, bytes);
        note(NT(copied, L"Spielordner kopiert nach %ls: %d Datei (%ls)%ls.", L"Spielordner kopiert nach %ls: %d Dateien (%ls)%ls.", L"Game folder copied to %ls: %d file (%ls)%ls.", L"Game folder copied to %ls: %d files (%ls)%ls."), dst, copied, m,
             g_job.verify ? T(L", jede Datei mit der Quelle verglichen", L", each file compared with the source") : L"");
        if (same) note(NT(same, L"%d Datei lag am Ziel schon gleich vor und wurde nicht noch einmal kopiert.", L"%d Dateien lagen am Ziel schon gleich vor und wurden nicht noch einmal kopiert.", L"%d file was already present and identical at the destination and was not copied again.", L"%d files were already present and identical at the destination and were not copied again."), same);
        if (kept) note(T(L"%d vorhandene Dateien am Ziel behalten (Spielstände und Einstellungen).", L"%d existing files kept at the destination (saved games and settings)."), kept);
        if (existed && !n.replaced) note(T(L"Am Ziel wurde keine vorhandene Datei ersetzt.", L"No existing file was replaced at the destination."));
        if (self_skipped) note(T(L"Das Werkzeug am Ziel blieb, wie es ist, weil es gerade läuft. Um auch das Werkzeug zu erneuern, das Werkzeug aus der Quelle starten und von dort kopieren.", L"The tool at the destination was left as it is because it is running. To update the tool as well, start the tool from the source and copy from there."));
    }
    if (n.backed) note(NT(n.backed, L"%d vorhandene Datei wurde vorher gesichert in %ls.", L"%d vorhandene Dateien wurden vorher gesichert in %ls.", L"%d existing file was backed up first to %ls.", L"%d existing files were backed up first to %ls."), n.backed, g_job.bakdir);
    if (n.replaced > n.backed) note(NT(n.replaced - n.backed, L"%d vorhandene Datei wurde ohne Sicherung ersetzt.", L"%d vorhandene Dateien wurden ohne Sicherung ersetzt.", L"%d existing file was replaced without a backup.", L"%d existing files were replaced without a backup."), n.replaced - n.backed);
    if (!rc && g_job.texmode == 1) rc = tex_install(dst, g_job.texsrc, &tl);
    if (!rc && tex_there) note(T(L"Das Texturpaket liegt schon neben dem Ziel: %ls", L"The texture pack is already next to the destination: %ls"), td);
    if (!rc && g_job.texmode == 2) {
        for (int i = 0; i < tl.n && !rc; i++) {
            fent *e = &tl.v[i];
            pjoin(a, g_job.texsrc, e->rel);
            pjoin(b, td, e->rel);
            if (e->dir) { mkdirs(b); continue; }
            if (ts[i] == 1) continue;
            if (ts[i] == 2) {
                r = guard_replace(b, tbak, e->rel, &tn);
                if (r <= 0) { rc = r < 0 ? 2 : 1; break; }
            }
            prog_text(T(L"Kopiere Texturpaket: %ls", L"Copying texture pack: %ls"), e->rel);
            r = copy_file(a, b);
            if (r < 0) rc = 2; else if (!r) rc = 1;
            else {
                tc++;
                if (g_job.verify) {
                    r = files_equal(a, b, 1);
                    if (r < 0) rc = 2;
                    else if (!r) { note(T(L"FEHLER: %ls ist am Ziel nicht gleich der Quelle.", L"ERROR: %ls at the destination does not match the source."), e->rel); rc = 1; }
                }
            }
        }
        if (tn.backed) note(NT(tn.backed, L"%d vorhandene Datei im Ordner des Texturpakets wurde vorher gesichert in %ls.", L"%d vorhandene Dateien im Ordner des Texturpakets wurden vorher gesichert in %ls.", L"%d existing file in the texture pack folder was backed up first to %ls.", L"%d existing files in the texture pack folder were backed up first to %ls."), tn.backed, tbak);
        if (tn.replaced > tn.backed) note(NT(tn.replaced - tn.backed, L"%d vorhandene Datei im Ordner des Texturpakets wurde ohne Sicherung ersetzt.", L"%d vorhandene Dateien im Ordner des Texturpakets wurden ohne Sicherung ersetzt.", L"%d existing file in the texture pack folder was replaced without a backup.", L"%d existing files in the texture pack folder were replaced without a backup."), tn.replaced - tn.backed);
        if (!rc && (tc || tsame)) note(T(L"Texturpaket als Ordner daneben gelegt: %ls (%d Dateien kopiert, %d lagen dort schon gleich vor). Einschalten im Reiter Texturpaket.", L"Texture pack placed as a folder next to it: %ls (%d files copied, %d were already there and identical). Switch it on in the tab Texture pack."), td, tc, tsame);
        if (rc == 2) note(T(L"Abgebrochen. Der Ordner mit dem Texturpaket am Ziel ist unvollständig; zum Fertigstellen noch einmal kopieren.", L"Cancelled. The folder with the texture pack at the destination is incomplete; copy once more to finish."));
    }
    free(fs);
    free(ts);
    fl_free(&fl);
    fl_free(&tl);
    return rc;
}

/* ------------------------------------------------------------------ Einrichten aus einem vorhandenen Spiel */

/* Beim Einrichten bleiben zusaetzlich das Deinstallationsprogramm der Quelle (es wuerde das Original entfernen),
 * Verknuepfungen und die Dateilisten von GOG zurueck. */
static int skip_setup(const wchar_t *rel)
{
    size_t n = wcslen(rel);
    if (!wcschr(rel, L'\\')) {
        if (!_wcsnicmp(rel, L"unins", 5)) return 1;
        if (!_wcsicmp(rel, L"goglog.ini") || !_wcsicmp(rel, L"goggame-galaxyFileList.ini")) return 1;
        if (n > 4 && !_wcsicmp(rel + n - 4, L".lnk")) return 1;
    }
    return skip_game(rel);
}

/* Ist in diesem Spielordner der GrayFace MM6 Patch 2.5.7 installiert? Erkannt an den Pruefsummen. */
static int patch_state(const wchar_t *dir)
{
    wchar_t a[MAXP], b[MAXP];
    char h1[65], h2[65];
    pjoin(a, dir, L"MM6.exe");
    pjoin(b, dir, L"MM6patch.dll");
    if (!exists(b)) return PATCH_NONE;
    if (sha256_file(a, h1) == 1 && sha256_file(b, h2) == 1 && !strcmp(h1, SHA_MM6EXE_257) && !strcmp(h2, SHA_PATCHDLL_257))
        return PATCH_257;
    return PATCH_OTHER;
}

/* Was das Werkzeug zum Einrichten mitbringt: die Dateien, die neben ihm liegen. */
static const wchar_t *addon_files[] = { L"ExeMods\\mm6hd.dll", L"mm6hd.ini", L"Selbsttest.bat", L"selbsttest\\mm6hd-test.txt",
                                        L"pruefsummen-mm6hd.sha256", L"MM6HD-Selftest.bat", L"selftest\\mm6hd-test.txt",
                                        L"checksums-mm6hd.sha256", NULL };

/* Dateien, die die Installation des GrayFace MM6 Patch 2.5.7 in den Spielordner schreibt (aus dem Protokoll der Installation) */
static const wchar_t *patch_files[] = {
    L"MM6.exe", L"MM6patch.dll", L"MP3DEC.ASI", L"MSS32.DLL", L"SmackW32.dll",
    L"Data\\00 add.icons.lod", L"Data\\00 patch.bitmaps.lod", L"Data\\00 patch.sprites.lod", L"Data\\00 patch.games.lod",
    L"Data\\00 patch.icons.lod", L"Data\\MouseCursorShooter.bmp", L"Data\\MouseCursorShooterHD.bmp",
    L"Data\\MouseLookCursor.bmp", L"Data\\MouseLookCursorHD.bmp", L"MM6Patch ReadMe.TXT", L"MM6Patch ReadMe_rus.TXT", NULL
};

/* Dateien, die Schritt 2 und 3 des Einrichtens schreiben, und ob sie schon vor dem Einrichten im neuen Ordner lagen
 * (pre = 1: lag schon dort und ist noch nicht behandelt). */
typedef struct { const wchar_t *rel[48]; char pre[48]; int n; } watch_t;

static void watch_done(watch_t *w, const wchar_t *rel)
{
    for (int i = 0; i < w->n; i++) if (!_wcsicmp(w->rel[i], rel)) w->pre[i] = 0;
}

/* Vor dem Ersetzen von dst\rel in Schritt 2 und 3: Lag die Datei schon vor dem Einrichten dort, dann fragen und
 * auf Wunsch sichern. 1 = weiter, 0 = Fehler, -1 = abgebrochen */
static int watch_guard(watch_t *w, const wchar_t *dst, const wchar_t *rel, cnt_t *n)
{
    wchar_t b[MAXP];
    for (int i = 0; i < w->n; i++) {
        if (!w->pre[i] || _wcsicmp(w->rel[i], rel)) continue;
        w->pre[i] = 0;
        pjoin(b, dst, rel);
        return exists(b) ? guard_replace(b, g_job.bakdir, rel, n) : 1;
    }
    return 1;
}

static int addon_present(void)
{
    wchar_t a[MAXP];
    pjoin(a, g_self, addon_files[0]);
    return exists(a);
}

static int job_setup(void)
{
    const wchar_t *src = g_job.src, *dst = g_job.dst;
    const wchar_t *toolname = wcsrchr(g_selfexe, L'\\') ? wcsrchr(g_selfexe, L'\\') + 1 : L"MM6-HD-Werkzeug.exe";
    wchar_t a[MAXP], b[MAXP], vol[MAXP], m[32], par[MAXP + 80], first[MAXP] = L"";
    unsigned long long bytes = 0;
    ULARGE_INTEGER fr;
    flist fl = { 0 };
    cnt_t n = { 0, 0, 0, 0 };
    watch_t w;
    char *fs;   /* je Datei: 0 = im neuen Ordner neu, 1 = liegt dort gleich vor, 2 = liegt dort anders vor */
    int copied = 0, rc = 0, r, st, added = 0, existed, same = 0;

    prog_text(T(L"Lese das vorhandene Spiel ...", L"Reading the existing game ..."));
    fl_scan(&fl, src, L"", skip_setup);
    prog_total(fl.bytes * 2);
    existed = has_files(dst);   /* im neuen Ordner liegt schon etwas */
    fs = calloc(fl.n + 1, 1);
    w.n = 0;
    for (int i = 0; patch_files[i]; i++) w.rel[w.n++] = patch_files[i];
    for (int i = 0; addon_files[i]; i++) w.rel[w.n++] = addon_files[i];
    w.rel[w.n++] = toolname;
    for (int i = 0; i < w.n; i++) { pjoin(b, dst, w.rel[i]); w.pre[i] = existed && exists(b) && !is_dir(b); }
    lstrcpynW(vol, dst, MAXP);
    while (!is_dir(vol) && parent_of(vol, vol)) ;
    if (wcslen(vol) == 2) wcscat(vol, L"\\");
    if (GetDiskFreeSpaceExW(vol, &fr, NULL, NULL) && fr.QuadPart < fl.bytes + 60 * 1048576ULL) {
        mbtext(m, fl.bytes + 60 * 1048576ULL);
        note(T(L"FEHLER: Am Ziel ist zu wenig Platz frei (gebraucht werden rund %ls).", L"ERROR: Not enough free space at the destination (about %ls needed)."), m);
        rc = 1;
    }
    if (!rc) {
        mkdirs(dst);
        if (!is_dir(dst)) { note(T(L"FEHLER: Der neue Spielordner lässt sich nicht anlegen: %ls", L"ERROR: The new game folder cannot be created: %ls"), dst); rc = 1; }
    }
    /* Liegt im neuen Ordner schon etwas: zuerst nur vergleichen, noch wird nichts veraendert */
    for (int i = 0; existed && i < fl.n && !rc; i++) {
        fent *e = &fl.v[i];
        if (e->dir) continue;
        pjoin(a, src, e->rel);
        pjoin(b, dst, e->rel);
        if (!exists(b)) continue;
        prog_text(T(L"Vergleiche %ls", L"Comparing %ls"), e->rel);
        r = same_counted(a, b, e->size * 2);
        if (r < 0) rc = 2;
        else if (r) { fs[i] = 1; same++; }
        else { fs[i] = 2; if (!first[0]) lstrcpynW(first, b, MAXP); }
    }
    if (!rc && first[0] && job_policy(first, g_job.bakdir) < 0) rc = 2;
    if (rc == 2) {
        note(T(L"Abgebrochen. Im neuen Spielordner wurde nichts verändert.", L"Cancelled. Nothing was changed in the new game folder."));
        fl_free(&fl);
        free(fs);
        return 2;
    }
    /* 1. Das vorhandene Spiel kopieren (es wird nur gelesen) */
    for (int i = 0; i < fl.n && !rc; i++) {
        fent *e = &fl.v[i];
        pjoin(a, src, e->rel);
        pjoin(b, dst, e->rel);
        if (e->dir) { mkdirs(b); continue; }
        if (fs[i] == 1) continue;
        if (fs[i] == 2) {
            r = guard_replace(b, g_job.bakdir, e->rel, &n);
            if (r <= 0) { rc = r < 0 ? 2 : 1; break; }
            watch_done(&w, e->rel);
        }
        prog_text(T(L"Kopiere %ls", L"Copying %ls"), e->rel);
        r = copy_file(a, b);
        if (r < 0) rc = 2; else if (!r) rc = 1;
        else {
            copied++;
            bytes += e->size;
            r = files_equal(a, b, 1);
            if (r < 0) rc = 2;
            else if (!r) { note(T(L"FEHLER: %ls ist in der Kopie nicht gleich der Quelle.", L"ERROR: %ls in the copy does not match the source."), e->rel); rc = 1; }
        }
    }
    fl_free(&fl);
    free(fs);
    if (rc == 2) { note(T(L"Abgebrochen. Der neue Spielordner ist unvollständig: %ls", L"Cancelled. The new game folder is incomplete: %ls"), dst); return 2; }
    if (rc) return rc;
    mbtext(m, bytes);
    note(T(L"1. Spiel kopiert nach %ls: %d Dateien (%ls), jede Datei mit der Quelle verglichen. Das vorhandene Spiel wurde nur gelesen.", L"1. Game copied to %ls: %d files (%ls), each file compared with the source. The existing game was only read."), dst, copied, m);
    if (same) note(NT(same, L"%d Datei lag im neuen Ordner schon gleich vor und wurde nicht noch einmal kopiert.", L"%d Dateien lagen im neuen Ordner schon gleich vor und wurden nicht noch einmal kopiert.", L"%d file was already present and identical in the new folder and was not copied again.", L"%d files were already present and identical in the new folder and were not copied again."), same);

    /* 2. GrayFace MM6 Patch 2.5.7 in die Kopie installieren, wenn er dort noch fehlt */
    prog_text(T(L"Prüfe den GrayFace-Patch in der Kopie ...", L"Checking the GrayFace patch in the copy ..."));
    st = patch_state(dst);
    if (st == PATCH_257) {
        note(T(L"2. Der GrayFace MM6 Patch 2.5.7 ist in der Kopie schon enthalten.", L"2. GrayFace MM6 Patch 2.5.7 is already included in the copy."));
    } else if (!g_job.inst[0]) {
        note(T(L"FEHLER: In der Kopie fehlt der GrayFace MM6 Patch 2.5.7, und es wurde keine Patch-Datei angegeben.", L"ERROR: GrayFace MM6 Patch 2.5.7 is missing in the copy and no patch file was given."));
        return 1;
    } else {
        SHELLEXECUTEINFOW sei;
        DWORD code = 0;
        HRESULT co;
        /* Dateien, die die Installation schreibt und die schon vorher im neuen Ordner lagen: fragen, auf Wunsch sichern */
        for (int i = 0; existed && patch_files[i]; i++) {
            r = watch_guard(&w, dst, patch_files[i], &n);
            if (r <= 0) {
                if (r < 0) note(T(L"Abgebrochen. Der neue Spielordner enthält bisher nur die Kopie des Spiels: %ls", L"Cancelled. The new game folder so far only contains the copy of the game: %ls"), dst);
                return r < 0 ? 2 : 1;
            }
        }
        co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        prog_text(T(L"Installiere den GrayFace MM6 Patch 2.5.7 in die Kopie ...", L"Installing GrayFace MM6 Patch 2.5.7 into the copy ..."));
        fmtw(par, MAXP + 80, L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LANG=en /DIR=\"%ls\"", dst);
        memset(&sei, 0, sizeof sei);
        sei.cbSize = sizeof sei;
        sei.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
        sei.lpVerb = L"open";
        sei.lpFile = g_job.inst;
        sei.lpParameters = par;
        sei.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&sei) || !sei.hProcess) {
            note(T(L"FEHLER: Die Patch-Datei ließ sich nicht starten (Windows-Fehler %lu). Der neue Ordner enthält bisher nur die Kopie des Spiels.", L"ERROR: The patch file could not be started (Windows error %lu). The new folder so far only contains the copy of the game."), GetLastError());
            if (SUCCEEDED(co)) CoUninitialize();
            return 1;
        }
        WaitForSingleObject(sei.hProcess, INFINITE);
        GetExitCodeProcess(sei.hProcess, &code);
        CloseHandle(sei.hProcess);
        if (SUCCEEDED(co)) CoUninitialize();
        st = patch_state(dst);
        if (st != PATCH_257) {
            note(T(L"FEHLER: Nach der Installation ist der Patch 2.5.7 in der Kopie nicht zu erkennen (Rückgabewert %lu). Bitte den Patch von Hand in %ls installieren.", L"ERROR: After the installation patch 2.5.7 cannot be recognised in the copy (exit code %lu). Please install the patch by hand into %ls."), code, dst);
            return 1;
        }
        note(T(L"2. GrayFace MM6 Patch 2.5.7 in die Kopie installiert und an den Prüfsummen von MM6.exe und MM6patch.dll erkannt.", L"2. GrayFace MM6 Patch 2.5.7 installed into the copy and recognised by the checksums of MM6.exe and MM6patch.dll."));
    }

    /* 3. MM6HD und das Werkzeug dazulegen */
    prog_text(T(L"Lege MM6HD dazu ...", L"Adding MM6HD ..."));
    for (int i = 0; addon_files[i] && !rc; i++) {
        pjoin(a, g_self, addon_files[i]);
        pjoin(b, dst, addon_files[i]);
        if (!exists(a)) continue;
        if (same_path(a, b)) { added++; continue; }   /* das Werkzeug liegt selbst im neuen Ordner: die Datei ist schon da */
        if (exists(b) && files_equal(a, b, 0) != 1 && watch_guard(&w, dst, addon_files[i], &n) != 1) { rc = 1; break; }
        if (copy_file(a, b) != 1 || files_equal(a, b, 0) != 1) { note(T(L"FEHLER: %ls ließ sich nicht in die Kopie legen.", L"ERROR: %ls could not be placed into the copy."), addon_files[i]); rc = 1; }
        else added++;
    }
    if (!rc) {
        pjoin(b, dst, toolname);   /* unter seinem eigenen Namen */
        r = exists(b) && !same_path(b, g_selfexe) && files_equal(g_selfexe, b, 0) != 1 ? watch_guard(&w, dst, toolname, &n) : 1;
        if (r == 1 && (same_path(b, g_selfexe) || copy_file(g_selfexe, b) == 1)) added++;
        else { note(T(L"FEHLER: Das Werkzeug ließ sich nicht in die Kopie legen.", L"ERROR: The tool could not be placed into the copy.")); rc = 1; }
    }
    if (rc) return rc;
    note(T(L"3. MM6HD dazugelegt (%d Dateien, darunter ExeMods\\mm6hd.dll und dieses Werkzeug).", L"3. MM6HD added (%d files, among them ExeMods\\mm6hd.dll and this tool)."), added);
    if (n.backed) note(NT(n.backed, L"%d vorhandene Datei wurde vorher gesichert in %ls.", L"%d vorhandene Dateien wurden vorher gesichert in %ls.", L"%d existing file was backed up first to %ls.", L"%d existing files were backed up first to %ls."), n.backed, g_job.bakdir);
    if (n.replaced > n.backed) note(NT(n.replaced - n.backed, L"%d vorhandene Datei wurde ohne Sicherung ersetzt.", L"%d vorhandene Dateien wurden ohne Sicherung ersetzt.", L"%d existing file was replaced without a backup.", L"%d existing files were replaced without a backup."), n.replaced - n.backed);
    if (existed && !n.replaced) note(T(L"Im neuen Ordner wurde keine vorhandene Datei ersetzt.", L"No existing file was replaced in the new folder."));
    if (!is_hd_folder(dst)) { note(T(L"FEHLER: Der neue Ordner ist nicht vollständig.", L"ERROR: The new folder is not complete.")); return 1; }
    return 0;
}

static DWORD WINAPI job_thread(LPVOID x)
{
    int rc = 1;
    (void)x;
    switch (g_job.kind) {
    case JOB_COPY:  rc = job_copy(); break;
    case JOB_TEXON: rc = tex_install(g_job.dir, g_job.texsrc, NULL); break;
    case JOB_CHECK: rc = job_check(); break;
    case JOB_SETUP: rc = job_setup(); break;
    }
    PostMessageW(g_main, WM_APP_DONE, rc, 0);
    return 0;
}

/* ------------------------------------------------------------------ Erweiterung (mm6hd.dll) */

/* 1 = 32-Bit-DLL mit der Kennung "MM6HD Version", ver erhaelt die Versionsnummer */
static int dll_version(const wchar_t *p, wchar_t *ver)
{
    static const char key[] = "MM6HD Version ";
    DWORD len = 0, pe;
    char *buf = read_tail(p, 16 * 1048576, &len, NULL);
    int ok = 0;
    ver[0] = 0;
    if (!buf) return 0;
    if (len > 0x200 && buf[0] == 'M' && buf[1] == 'Z') {
        pe = *(DWORD *)(buf + 0x3C);
        if (pe < len - 0x20 && !memcmp(buf + pe, "PE\0\0", 4) && *(WORD *)(buf + pe + 4) == 0x14C && (*(WORD *)(buf + pe + 22) & 0x2000)) {
            for (DWORD i = 0; i + sizeof key + 8 < len; i++) {
                if (buf[i] == 'M' && !memcmp(buf + i, key, sizeof key - 1)) {
                    int k = 0;
                    const char *s = buf + i + sizeof key - 1;
                    while (k < 15 && ((s[k] >= '0' && s[k] <= '9') || s[k] == '.')) { ver[k] = (wchar_t)s[k]; k++; }
                    ver[k] = 0;
                    ok = k > 0;
                    break;
                }
            }
        }
    }
    free(buf);
    return ok;
}

static wchar_t g_baks[100][96];
static int g_nbaks, g_baks_dirty = 1;

/* Setzt newfile als ExeMods\mm6hd.dll ein und sichert vorher die bisherige Datei. */
static void dll_replace(const wchar_t *newfile)
{
    wchar_t target[MAXP], bak[MAXP], nv[32], cv[32], st[32], q[900];
    HWND pg = g_page[P_DLL];
    res_clear();
    pjoin(target, g_dir, L"ExeMods\\mm6hd.dll");
    if (same_path(newfile, target)) { tell(T(L"Das ist die Datei, die schon eingebaut ist.", L"This is the file that is already installed."), MB_ICONINFORMATION); return; }
    if (!dll_version(newfile, nv)) {
        tell(T(L"Diese Datei ist keine Erweiterung MM6HD (erwartet wird eine mm6hd.dll). Es wurde nichts verändert.", L"This file is not an MM6HD add-on (an mm6hd.dll is expected). Nothing was changed."), MB_ICONWARNING);
        return;
    }
    if (game_running(g_dir)) { tell(T(L"Das Spiel läuft gerade. Bitte zuerst beenden.", L"The game is running. Please close it first."), MB_ICONWARNING); return; }
    if (exists(target) && files_equal(newfile, target, 0) == 1) {
        tell(T(L"Die gewählte Datei ist gleich der eingebauten. Es gibt nichts zu tun.", L"The chosen file is identical to the installed one. Nothing to do."), MB_ICONINFORMATION);
        return;
    }
    if (!dll_version(target, cv)) wcscpy(cv, exists(target) ? T(L"unbekannt", L"unknown") : T(L"keine", L"none"));
    fmtw(q, 900, T(L"MM6HD Version %ls einsetzen?\n\nEingebaut ist Version %ls. Die bisherige Datei wird vorher in den Ordner Sicherung kopiert.", L"Install MM6HD version %ls?\n\nVersion %ls is installed. The current file is first copied to the folder Sicherung (backup)."), nv, cv);
    if (!ask(q)) return;
    if (exists(target)) {
        stamp(st);
        fmtw(bak, MAXP, L"%ls\\Sicherung\\mm6hd-v%ls-%ls.dll", g_dir, cv, st);
        mkparent(bak);
        if (!CopyFileW(target, bak, TRUE)) {
            note(T(L"FEHLER: Die bisherige Datei ließ sich nicht sichern (Windows-Fehler %lu). Es wurde nichts verändert.", L"ERROR: The current file could not be backed up (Windows error %lu). Nothing was changed."), GetLastError());
            SetDlgItemTextW(pg, IDC_D_RESULT, g_res);
            return;
        }
        note(T(L"Bisherige Erweiterung (Version %ls) gesichert: %ls", L"Previous add-on (version %ls) backed up: %ls"), cv, bak);
        SetFileAttributesW(target, FILE_ATTRIBUTE_NORMAL);
    } else {
        mkparent(target);
    }
    if (!CopyFileW(newfile, target, FALSE) || files_equal(newfile, target, 0) != 1)
        note(T(L"FEHLER: Die neue Datei ließ sich nicht einsetzen (Windows-Fehler %lu).", L"ERROR: The new file could not be installed (Windows error %lu)."), GetLastError());
    else
        note(T(L"MM6HD Version %ls ist jetzt eingebaut (aus %ls).", L"MM6HD version %ls is now installed (from %ls)."), nv, newfile);
    SetDlgItemTextW(pg, IDC_D_RESULT, g_res);
}

/* ------------------------------------------------------------------ Einstellungen (INI-Dateien) */

/* Die INI-Dateien werden hier selbst gelesen und geschrieben (nicht ueber die Windows-Funktionen), damit jede
 * andere Zeile, auch jeder Kommentar, Zeichen fuer Zeichen erhalten bleibt.
 *
 * ini_find sucht key im Abschnitt sec des Dateiinhalts b. Rueckgabe 1: der Wert steht in b[*vs .. *ve).
 * Rueckgabe 0: *ins ist die Stelle, an der eine neue Zeile einzufuegen waere; *have_sec sagt, ob es den Abschnitt gibt. */
static int ini_find(const char *b, DWORD len, const char *sec, const char *key, DWORD *vs, DWORD *ve, DWORD *ins, int *have_sec)
{
    DWORD i = 0;
    int in = 0;
    *ins = len;
    *have_sec = 0;
    while (i < len) {
        DWORD ls = i, e, s, q, k;
        while (i < len && b[i] != '\n') i++;
        e = i;
        if (i < len) i++;                                   /* i steht jetzt am Anfang der naechsten Zeile */
        if (e > ls && b[e - 1] == '\r') e--;
        s = ls;
        while (s < e && (b[s] == ' ' || b[s] == '\t')) s++;
        if (s == e) continue;                               /* Leerzeile */
        if (b[s] == '[') {
            if (in) return 0;                               /* der gesuchte Abschnitt ist zu Ende */
            q = s + 1;
            while (q < e && b[q] != ']') q++;
            in = (q - s - 1 == strlen(sec)) && !_strnicmp(b + s + 1, sec, q - s - 1);
            if (in) { *have_sec = 1; *ins = i; }
            continue;
        }
        if (!in) continue;
        *ins = i;                                           /* hinter der letzten nicht leeren Zeile des Abschnitts */
        if (b[s] == ';') continue;
        q = s;
        while (q < e && b[q] != '=') q++;
        if (q == e) continue;
        k = q;
        while (k > s && (b[k - 1] == ' ' || b[k - 1] == '\t')) k--;
        if (k - s == strlen(key) && !_strnicmp(b + s, key, k - s)) {
            q++;
            while (q < e && (b[q] == ' ' || b[q] == '\t')) q++;
            *vs = q;
            *ve = e;
            return 1;
        }
    }
    return 0;
}

static void narrow(char *out, const wchar_t *in, int n)
{
    int i = 0;
    for (; in[i] && i < n - 1; i++) out[i] = (char)in[i];
    out[i] = 0;
}

static int ini_get(const wchar_t *file, const wchar_t *sec, const wchar_t *key, int def)
{
    wchar_t p[MAXP];
    char s[64], k[64], *b;
    DWORD len = 0, vs = 0, ve = 0, ins;
    int have, r = def;
    pjoin(p, g_dir, file);
    narrow(s, sec, 64);
    narrow(k, key, 64);
    b = read_tail(p, 4 * 1048576, &len, NULL);
    if (!b) return def;
    if (ini_find(b, len, s, k, &vs, &ve, &ins, &have) && ve > vs) r = atoi(b + vs);
    free(b);
    return r;
}

/* Setzt key=val. Geaendert wird nur diese eine Zeile; fehlt sie, kommt sie ans Ende ihres Abschnitts. */
static void ini_set(const wchar_t *file, const wchar_t *sec, const wchar_t *key, int val)
{
    wchar_t p[MAXP];
    char s[64], k[64], v[16], add[200], *b, *o;
    const char *eol;
    DWORD len = 0, vs = 0, ve = 0, ins = 0, w, n = 0;
    HANDLE f;
    int have = 0, found;
    pjoin(p, g_dir, file);
    narrow(s, sec, 64);
    narrow(k, key, 64);
    sprintf(v, "%d", val);
    b = read_tail(p, 4 * 1048576, &len, NULL);
    if (!b) { b = calloc(1, 2); len = 0; }
    eol = (len && !strstr(b, "\r\n")) ? "\n" : "\r\n";
    found = ini_find(b, len, s, k, &vs, &ve, &ins, &have);
    if (found && ve - vs == strlen(v) && !memcmp(b + vs, v, ve - vs)) { free(b); return; }   /* steht schon so drin */
    o = malloc(len + 300);
    if (found) {
        memcpy(o, b, vs); n = vs;
        memcpy(o + n, v, strlen(v)); n += (DWORD)strlen(v);
        memcpy(o + n, b + ve, len - ve); n += len - ve;
    } else {
        add[0] = 0;
        if (ins > 0 && b[ins - 1] != '\n') strcat(add, eol);
        if (!have) { if (len) strcat(add, eol); strcat(add, "["); strcat(add, s); strcat(add, "]"); strcat(add, eol); }
        strcat(add, k); strcat(add, "="); strcat(add, v); strcat(add, eol);
        memcpy(o, b, ins); n = ins;
        memcpy(o + n, add, strlen(add)); n += (DWORD)strlen(add);
        memcpy(o + n, b + ins, len - ins); n += len - ins;
    }
    if (exists(p)) SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) { WriteFile(f, o, n, &w, NULL); CloseHandle(f); }
    free(o);
    free(b);
}

/* Schreibt nur, wenn sich der wirksame Wert aendert (def = Wert, der ohne Eintrag gilt). */
static void ini_put(const wchar_t *file, const wchar_t *sec, const wchar_t *key, int val, int def)
{
    if (ini_get(file, sec, key, def) != val) ini_set(file, sec, key, val);
}

static const int scale_vals[] = { 0, 100, 85, 75, 67, 58, 50 };
static const wchar_t *scale_name(int i)
{
    static const wchar_t *plain[] = { L"", L"", L"85 %", L"75 %", L"67 %", L"58 %", L"" };
    if (i == 0) return T(L"Automatisch (empfohlen)", L"Automatic (recommended)");
    if (i == 1) return T(L"100 % (schärfstes Bild)", L"100 % (sharpest picture)");
    if (i == 6) return T(L"50 % (am flüssigsten)", L"50 % (smoothest)");
    return plain[i];
}

static void settings_load(void)
{
    HWND pg = g_page[P_SET], cb = GetDlgItem(pg, IDC_E_SCALE);
    int sc, sel = -1, i;
    if (!g_dir[0]) return;
    CheckDlgButton(pg, IDC_E_ENABLED, ini_get(L"mm6hd.ini", L"MM6HD", L"Enabled", 1) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(pg, IDC_E_WIDE, ini_get(L"mm6hd.ini", L"MM6HD", L"Widescreen", 1) ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemInt(pg, IDC_E_TARGET, ini_get(L"mm6hd.ini", L"MM6HD", L"TargetMs", 20), FALSE);
    sc = ini_get(L"mm6hd.ini", L"MM6HD", L"Scale", 0);
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    for (i = 0; i < 7; i++) {
        int k = (int)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)scale_name(i));
        SendMessageW(cb, CB_SETITEMDATA, k, scale_vals[i]);
        if (scale_vals[i] == sc) sel = k;
    }
    if (sel < 0) {
        wchar_t t[64];
        fmtw(t, 64, T(L"%d %% (Wert aus der Datei)", L"%d %% (value from the file)"), sc);
        sel = (int)SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)t);
        SendMessageW(cb, CB_SETITEMDATA, sel, sc);
    }
    SendMessageW(cb, CB_SETCURSEL, sel, 0);
    CheckDlgButton(pg, IDC_E_NOINTRO, ini_get(L"MM6.ini", L"Settings", L"NoIntro", 0) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(pg, IDC_E_RUN, ini_get(L"MM6.ini", L"Settings", L"AlwaysRun", 1) ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(pg, IDC_E_MOUSE, ini_get(L"MM6.ini", L"Settings", L"MouseLook", 0) ? BST_CHECKED : BST_UNCHECKED);
}

/* Legt den bisherigen Inhalt einer INI-Datei nach Sicherung\Einstellungen. Rueckgabe: Kopie des Inhalts zum spaeteren Vergleich. */
static char *ini_backup(const wchar_t *file, const wchar_t *st, wchar_t *bakpath, DWORD *len)
{
    wchar_t p[MAXP], base[64];
    char *old;
    HANDLE f;
    DWORD w;
    pjoin(p, g_dir, file);
    bakpath[0] = 0;
    old = read_tail(p, 4 * 1048576, len, NULL);
    if (!old) return NULL;
    lstrcpynW(base, file, 64);
    if (wcsrchr(base, L'.')) *wcsrchr(base, L'.') = 0;
    fmtw(bakpath, MAXP, L"%ls\\Sicherung\\Einstellungen\\%ls-%ls.ini", g_dir, base, st);
    mkparent(bakpath);
    f = CreateFileW(bakpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { bakpath[0] = 0; return old; }
    WriteFile(f, old, *len, &w, NULL);
    CloseHandle(f);
    return old;
}

/* Vergleicht nach dem Schreiben: unveraenderte Datei -> Sicherung wieder entfernen. 1 = Datei wurde geaendert. */
static int ini_changed(const wchar_t *file, char *old, DWORD oldlen, const wchar_t *bakpath)
{
    wchar_t p[MAXP];
    DWORD len = 0;
    char *now;
    int ch;
    pjoin(p, g_dir, file);
    now = read_tail(p, 4 * 1048576, &len, NULL);
    ch = !old || !now || len != oldlen || memcmp(old, now, len);
    if (!ch && bakpath[0]) DeleteFileW(bakpath);
    free(now);
    free(old);
    return ch;
}

static void settings_save(void)
{
    HWND pg = g_page[P_SET];
    wchar_t st[32], b1[MAXP], b2[MAXP], msg[1200];
    char *o1, *o2;
    DWORD l1 = 0, l2 = 0;
    BOOL okn;
    int tms = (int)GetDlgItemInt(pg, IDC_E_TARGET, &okn, FALSE), sel, c1, c2;
    if (!okn || tms < 5 || tms > 100) { tell(T(L"Der Zeitrahmen muss zwischen 5 und 100 Millisekunden liegen.", L"The time budget must be between 5 and 100 milliseconds."), MB_ICONWARNING); return; }
    if (game_running(g_dir)) { tell(T(L"Das Spiel läuft gerade. Bitte zuerst beenden, sonst gehen die Änderungen verloren.", L"The game is running. Please close it first, otherwise the changes are lost."), MB_ICONWARNING); return; }
    stamp(st);
    o1 = ini_backup(L"mm6hd.ini", st, b1, &l1);
    o2 = ini_backup(L"MM6.ini", st, b2, &l2);
    ini_put(L"mm6hd.ini", L"MM6HD", L"Enabled", IsDlgButtonChecked(pg, IDC_E_ENABLED) == BST_CHECKED, 1);
    ini_put(L"mm6hd.ini", L"MM6HD", L"Widescreen", IsDlgButtonChecked(pg, IDC_E_WIDE) == BST_CHECKED, 1);
    sel = (int)SendDlgItemMessageW(pg, IDC_E_SCALE, CB_GETCURSEL, 0, 0);
    if (sel >= 0) ini_put(L"mm6hd.ini", L"MM6HD", L"Scale", (int)SendDlgItemMessageW(pg, IDC_E_SCALE, CB_GETITEMDATA, sel, 0), 0);
    ini_put(L"mm6hd.ini", L"MM6HD", L"TargetMs", tms, 20);
    ini_put(L"MM6.ini", L"Settings", L"NoIntro", IsDlgButtonChecked(pg, IDC_E_NOINTRO) == BST_CHECKED, 0);
    ini_put(L"MM6.ini", L"Settings", L"AlwaysRun", IsDlgButtonChecked(pg, IDC_E_RUN) == BST_CHECKED, 1);
    ini_put(L"MM6.ini", L"Settings", L"MouseLook", IsDlgButtonChecked(pg, IDC_E_MOUSE) == BST_CHECKED, 0);
    c1 = ini_changed(L"mm6hd.ini", o1, l1, b1);
    c2 = ini_changed(L"MM6.ini", o2, l2, b2);
    if (!c1 && !c2) wcscpy(msg, T(L"Es hat sich nichts geändert, die Dateien bleiben, wie sie sind.", L"Nothing has changed, the files stay as they are."));
    else {
        wcscpy(msg, T(L"Gespeichert:", L"Saved:"));
        if (c1) { wcscat(msg, L" mm6hd.ini"); if (b1[0]) { wcscat(msg, T(L" (vorher gesichert als ", L" (previous version saved as ")); wcscat(msg, wcsrchr(b1, L'\\') + 1); wcscat(msg, L")"); } }
        if (c2) { wcscat(msg, c1 ? L", MM6.ini" : L" MM6.ini"); if (b2[0]) { wcscat(msg, T(L" (vorher gesichert als ", L" (previous version saved as ")); wcscat(msg, wcsrchr(b2, L'\\') + 1); wcscat(msg, L")"); } }
        wcscat(msg, T(L". Die Sicherungen liegen in Sicherung\\Einstellungen. Die Änderungen gelten ab dem nächsten Spielstart.", L". The backups are in Sicherung\\Einstellungen. The changes take effect at the next game start."));
    }
    log_line(msg);
    SetDlgItemTextW(pg, IDC_E_INFO, msg);
    status(L"%ls", c1 || c2 ? T(L"Einstellungen gespeichert.", L"Settings saved.") : T(L"Einstellungen unverändert.", L"Settings unchanged."));
}

static void settings_defaults(void)
{
    HWND pg = g_page[P_SET];
    CheckDlgButton(pg, IDC_E_ENABLED, BST_CHECKED);
    CheckDlgButton(pg, IDC_E_WIDE, BST_CHECKED);
    SendDlgItemMessageW(pg, IDC_E_SCALE, CB_SETCURSEL, 0, 0);
    SetDlgItemInt(pg, IDC_E_TARGET, 20, FALSE);
    CheckDlgButton(pg, IDC_E_NOINTRO, BST_UNCHECKED);
    CheckDlgButton(pg, IDC_E_RUN, BST_CHECKED);
    CheckDlgButton(pg, IDC_E_MOUSE, BST_UNCHECKED);
    SetDlgItemTextW(pg, IDC_E_INFO, T(L"Die Vorgaben sind eingesetzt, aber noch nicht gespeichert. Zum Übernehmen auf Speichern klicken.", L"The defaults are filled in but not saved yet. Click Save to apply them."));
}

/* ------------------------------------------------------------------ Auswertung von mm6hd.log */

typedef struct { int have, sw, sh, rw, rh, q, fps_n, errors; double fps; char ver[24]; wchar_t when[32]; } runinfo;

static void run_info(const wchar_t *dir, runinfo *r)
{
    wchar_t p[MAXP];
    char *buf, *line, *next, *s, *q;
    int rendered = 0;
    memset(r, 0, sizeof *r);
    pjoin(p, dir, L"mm6hd.log");
    buf = read_tail(p, 32 * 1048576, NULL, NULL);
    if (!buf) return;
    r->have = 1;
    file_time_text(p, r->when);
    for (line = buf; line && *line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if ((s = strstr(line, "MM6HD Version ")) && !r->ver[0]) {
            int k = 0;
            s += 14;
            while (k < 20 && ((s[k] >= '0' && s[k] <= '9') || s[k] == '.')) { r->ver[k] = s[k]; k++; }
        }
        if ((s = strstr(line, "] Bildschirm ")) && !r->sw) sscanf(s + 13, "%dx%d", &r->sw, &r->sh);
        if ((s = strstr(line, "] render aussen")) || (s = strstr(line, "] render innen"))) {
            if ((q = strstr(s, ": "))) sscanf(q + 2, "%dx%d", &r->rw, &r->rh);
            rendered = 1;
        }
        if ((s = strstr(line, "Renderqualitaet jetzt "))) r->q = atoi(s + 22);
        if ((s = strstr(line, "] bild: "))) {
            if (rendered && (q = strchr(s, '('))) { r->fps += atof(q + 1); r->fps_n++; }
            rendered = 0;
        }
        if (strstr(line, "FEHLER")) r->errors++;
    }
    if (r->fps_n) r->fps /= r->fps_n;
    free(buf);
}

static void run_text(const runinfo *r, wchar_t *out, size_t n)
{
    wchar_t t[200];
    if (!r->have) { fmtw(out, n, T(L"noch kein Protokoll (aus diesem Ordner wurde das Spiel noch nicht gestartet)", L"no log yet (the game has not been started from this folder)")); return; }
    fmtw(out, n, T(L"am %ls mit MM6HD %hs", L"on %ls with MM6HD %hs"), r->when, r->ver[0] ? r->ver : "?");
    if (r->sw) { fmtw(t, 200, T(L", Bildschirm %d×%d", L", screen %d×%d"), r->sw, r->sh); wcsncat(out, t, n - wcslen(out) - 1); }
    if (r->rw) { fmtw(t, 200, T(L", 3D-Bild %d×%d", L", 3D picture %d×%d"), r->rw, r->rh); wcsncat(out, t, n - wcslen(out) - 1); }
    if (r->q) { fmtw(t, 200, T(L" (Renderqualität %d %%)", L" (render quality %d %%)"), r->q); wcsncat(out, t, n - wcslen(out) - 1); }
    if (r->fps_n) { fmtw(t, 200, T(L", im Spiel im Mittel %d Bilder je Sekunde", L", %d frames per second on average in the game"), (int)(r->fps + 0.5)); wcsncat(out, t, n - wcslen(out) - 1); }
    if (r->errors) fmtw(t, 200, T(L", %d Fehlermeldungen (siehe Reiter Protokoll)", L", %d error messages (see tab Log)"), r->errors); else wcscpy(t, T(L", keine Fehlermeldungen", L", no error messages"));
    wcsncat(out, t, n - wcslen(out) - 1);
}

/* ------------------------------------------------------------------ Anzeige der Reiter auffrischen */

static const wchar_t *tex_state_text(int st)
{
    switch (st) {
    case TEX_ON:      return T(L"eingeschaltet", L"switched on");
    case TEX_PARKED:  return T(L"ausgeschaltet (liegt in Sicherung\\Texturpaket-aus bereit)", L"switched off (ready in Sicherung\\Texturpaket-aus)");
    case TEX_PARTIAL: return T(L"unvollständig (im Reiter Texturpaket noch einmal einschalten oder ausschalten)", L"incomplete (switch it on or off once more in the tab Texture pack)");
    }
    return T(L"nicht eingebaut", L"not installed");
}

static void refresh_over(void)
{
    static const wchar_t *need[] = { L"MM6.exe", L"MM6patch.dll", L"ExeMods\\mm6hd.dll", L"data\\BITMAPS.LOD", L"data\\SPRITES.LOD",
                                     L"data\\icons.lod", L"data\\Games.lod", NULL };
    HWND pg = g_page[P_OVER];
    wchar_t a[MAXP], miss[400] = L"", v[32], t[32], line[900];
    runinfo ri;
    int nm = 0, sc;
    if (!g_dir[0]) {
        set_text(pg, IDC_S_GAME, T(L"Bitte oben den Spielordner MM6-HD wählen.", L"Please choose the game folder MM6-HD at the top."));
        set_text(pg, IDC_S_DLL, L""); set_text(pg, IDC_S_TEX, L""); set_text(pg, IDC_S_SET, L""); set_text(pg, IDC_S_RUN, L"");
        return;
    }
    for (int i = 0; need[i]; i++) {
        pjoin(a, g_dir, need[i]);
        if (!exists(a)) { if (nm++) wcscat(miss, L", "); wcscat(miss, need[i]); }
    }
    if (nm) set_text(pg, IDC_S_GAME, T(L"unvollständig, es fehlt: %ls", L"incomplete, missing: %ls"), miss);
    else set_text(pg, IDC_S_GAME, T(L"vollständig (Spiel, GrayFace-Patch und Erweiterung vorhanden)%ls", L"complete (game, GrayFace patch and add-on present)%ls"), game_running(g_dir) ? T(L", läuft gerade", L", currently running") : L"");
    pjoin(a, g_dir, L"ExeMods\\mm6hd.dll");
    if (dll_version(a, v)) { file_time_text(a, t); set_text(pg, IDC_S_DLL, T(L"MM6HD Version %ls (Datei vom %ls, %I64u KB)", L"MM6HD version %ls (file dated %ls, %I64u KB)"), v, t, (file_size(a) + 512) / 1024); }
    else set_text(pg, IDC_S_DLL, exists(a) ? T(L"mm6hd.dll ist vorhanden, aber nicht als MM6HD erkennbar", L"mm6hd.dll is present but not recognisable as MM6HD") : T(L"fehlt (ExeMods\\mm6hd.dll)", L"missing (ExeMods\\mm6hd.dll)"));
    sc = tex_state(g_dir);
    if (sc == TEX_NONE && is_texpack(g_texsrc)) set_text(pg, IDC_S_TEX, T(L"nicht eingebaut (das Paket liegt bereit, einschalten im Reiter Texturpaket)", L"not installed (the pack is ready, switch it on in the tab Texture pack)"));
    else set_text(pg, IDC_S_TEX, L"%ls", tex_state_text(sc));
    sc = ini_get(L"mm6hd.ini", L"MM6HD", L"Scale", 0);
    if (sc) fmtw(v, 32, L"%d %%", sc); else wcscpy(v, T(L"automatisch", L"automatic"));
    set_text(pg, IDC_S_SET, T(L"hohe Auflösung %ls, Breitbild %ls, Renderqualität %ls", L"high resolution %ls, widescreen %ls, render quality %ls"),
             ini_get(L"mm6hd.ini", L"MM6HD", L"Enabled", 1) ? T(L"ein", L"on") : T(L"aus", L"off"),
             ini_get(L"mm6hd.ini", L"MM6HD", L"Widescreen", 1) ? T(L"ein", L"on") : T(L"aus", L"off"), v);
    run_info(g_dir, &ri);
    run_text(&ri, line, 900);
    set_text(pg, IDC_S_RUN, L"%ls", line);
}

/* Liest die Quelle fuer das Kopieren aus dem Feld im Reiter "Kopieren". Wurde der Ordner darueber angegeben,
 * gilt der Unterordner MM6-HD. Rueckgabe 1, wenn dort ein MM6-HD liegt. */
static int copy_source(wchar_t *out)
{
    wchar_t raw[MAXP], c[MAXP];
    GetDlgItemTextW(g_page[P_COPY], IDC_C_SRC, raw, MAXP);
    full_path(out, raw);
    if (!out[0]) return 0;
    pjoin(c, out, L"MM6-HD");
    if (!is_hd_folder(out) && is_hd_folder(c)) lstrcpynW(out, c, MAXP);
    return is_hd_folder(out);
}

/* Welches Texturpaket wird mitkopiert? Zuerst der Ordner neben der Quelle, sonst der aus dem Reiter "Texturpaket". */
static int copy_texpack(const wchar_t *src, wchar_t *out)
{
    wchar_t par[MAXP], c[MAXP];
    out[0] = 0;
    if (parent_of(par, src) && texpack_in(par, c)) { lstrcpynW(out, c, MAXP); return 1; }
    if (is_texpack(g_texsrc)) { lstrcpynW(out, g_texsrc, MAXP); return 1; }
    return 0;
}

static void refresh_copy(void)
{
    HWND pg = g_page[P_COPY], cb = GetDlgItem(pg, IDC_C_TEX);
    wchar_t src[MAXP], tex[MAXP];
    int ok = copy_source(src), have = ok && copy_texpack(src, tex), sel = (int)SendMessageW(cb, CB_GETCURSEL, 0, 0);
    int count = (int)SendMessageW(cb, CB_GETCOUNT, 0, 0);
    if (count != (have ? 3 : 1)) {
        SendMessageW(cb, CB_RESETCONTENT, 0, 0);
        if (have) {
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(L"mitkopieren und gleich einschalten", L"copy and switch on at once"));
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(L"als Ordner daneben legen (später einschaltbar)", L"place as a folder next to it (switch on later)"));
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(L"nicht mitkopieren", L"do not copy"));
            SendMessageW(cb, CB_SETCURSEL, sel >= 0 && sel < 3 && count == 3 ? sel : 0, 0);
        } else {
            SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)T(L"nicht gefunden", L"not found"));
            SendMessageW(cb, CB_SETCURSEL, 0, 0);
        }
        EnableWindow(cb, have);
    }
    if (!src[0]) set_text(pg, IDC_C_TEXINFO, T(L"Bitte die Quelle angeben: den Ordner MM6-HD, der kopiert werden soll.", L"Please enter the source: the folder MM6-HD that is to be copied."));
    else if (!ok) set_text(pg, IDC_C_TEXINFO, T(L"In der Quelle liegt kein MM6-HD (erwartet werden MM6.exe und ExeMods\\mm6hd.dll).", L"There is no MM6-HD in the source (MM6.exe and ExeMods\\mm6hd.dll are expected)."));
    else if (have) set_text(pg, IDC_C_TEXINFO, T(L"Texturpaket aus %ls", L"Texture pack from %ls"), tex);
    else set_text(pg, IDC_C_TEXINFO, T(L"Neben der Quelle liegt kein Ordner MM6-HD-Texturpaket.", L"There is no texture pack folder next to the source."));
}

static void refresh_tex(void)
{
    HWND pg = g_page[P_TEX];
    wchar_t park[MAXP];
    int st = g_dir[0] ? tex_state(g_dir) : TEX_NONE;
    fmtw(park, MAXP, L"%ls\\Sicherung\\Texturpaket-aus", g_dir);
    set_text(pg, IDC_T_STATE, L"%ls", g_dir[0] ? tex_state_text(st) : T(L"(bitte oben den Spielordner wählen)", L"(please choose the game folder at the top)"));
    EnableWindow(GetDlgItem(pg, IDC_T_ON), g_dir[0] && st != TEX_ON);
    EnableWindow(GetDlgItem(pg, IDC_T_OFF), g_dir[0] && (st == TEX_ON || st == TEX_PARTIAL));
    EnableWindow(GetDlgItem(pg, IDC_T_DEL), g_dir[0] && is_dir(park) && st != TEX_ON && st != TEX_PARTIAL);
}

static const wchar_t *log_files[] = { L"mm6hd.log", L"ErrorLog.txt", L"werkzeug.log" };

static void refresh_log(void)
{
    HWND pg = g_page[P_LOG], ed = GetDlgItem(pg, IDC_L_TEXT);
    wchar_t p[MAXP], sum[900], *w, *o;
    int sel = (int)SendDlgItemMessageW(pg, IDC_L_FILE, CB_GETCURSEL, 0, 0), cut = 0, n, i, k;
    DWORD len = 0;
    char *buf;
    if (sel < 0 || sel > 2) sel = 0;
    if (!g_dir[0]) { SetWindowTextW(ed, L""); set_text(pg, IDC_L_SUMMARY, T(L"Bitte oben den Spielordner wählen.", L"Please choose the game folder at the top.")); return; }
    pjoin(p, g_dir, log_files[sel]);
    buf = read_tail(p, 400000, &len, &cut);
    if (!buf) {
        SetWindowTextW(ed, L"");
        set_text(pg, IDC_L_SUMMARY, sel == 0 ? T(L"Noch kein Protokoll vorhanden. mm6hd.log entsteht bei jedem Spielstart neu.", L"No log yet. mm6hd.log is created anew at every game start.")
                                   : sel == 1 ? T(L"ErrorLog.txt gibt es nicht. Das ist gut: Der GrayFace-Patch legt die Datei nur nach einem Absturz an.", L"There is no ErrorLog.txt. That is good: the GrayFace patch only creates this file after a crash.")
                                              : T(L"Das Werkzeug hat in diesem Ordner noch nichts aufgezeichnet.", L"The tool has not recorded anything in this folder yet."));
        return;
    }
    n = MultiByteToWideChar(sel == 2 ? CP_UTF8 : CP_ACP, 0, buf, (int)len, NULL, 0);
    w = malloc((n + 1) * sizeof(wchar_t));
    o = malloc((n * 2 + 1) * sizeof(wchar_t));
    MultiByteToWideChar(sel == 2 ? CP_UTF8 : CP_ACP, 0, buf, (int)len, w, n);
    i = 0;
    if (cut) while (i < n && w[i] != L'\n') i++;   /* angeschnittene erste Zeile weglassen */
    for (k = 0; i < n; i++) {
        if (w[i] == L'\r') continue;
        if (w[i] == L'\n') o[k++] = L'\r';
        o[k++] = w[i] ? w[i] : L' ';
    }
    o[k] = 0;
    SendMessageW(ed, EM_SETLIMITTEXT, 0, 0);
    SetWindowTextW(ed, o);
    SendMessageW(ed, EM_SETSEL, k, k);
    SendMessageW(ed, EM_SCROLLCARET, 0, 0);
    free(w); free(o); free(buf);
    if (sel == 0) {
        runinfo ri;
        run_info(g_dir, &ri);
        run_text(&ri, sum, 800);
        set_text(pg, IDC_L_SUMMARY, T(L"Letzter Spielstart %ls.%ls", L"Last game start %ls.%ls"), sum, cut ? T(L" Angezeigt wird das Ende der Datei.", L" The end of the file is shown.") : L"");
    } else {
        wchar_t t[32], m[32];
        file_time_text(p, t);
        mbtext(m, file_size(p));
        set_text(pg, IDC_L_SUMMARY, T(L"%ls, zuletzt geändert am %ls, %ls.%ls", L"%ls, last changed on %ls, %ls.%ls"), log_files[sel], t, m, cut ? T(L" Angezeigt wird das Ende der Datei.", L" The end of the file is shown.") : L"");
    }
}

static void refresh_dll(void)
{
    HWND pg = g_page[P_DLL], lb = GetDlgItem(pg, IDC_D_LIST);
    wchar_t a[MAXP], v[32], t[32], line[300];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int old = g_nbaks, sel = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
    if (!g_dir[0]) { set_text(pg, IDC_D_CUR, T(L"(bitte oben den Spielordner wählen)", L"(please choose the game folder at the top)")); return; }
    pjoin(a, g_dir, L"ExeMods\\mm6hd.dll");
    if (dll_version(a, v)) { file_time_text(a, t); set_text(pg, IDC_D_CUR, T(L"MM6HD Version %ls (Datei vom %ls, %I64u Bytes)", L"MM6HD version %ls (file dated %ls, %I64u bytes)"), v, t, file_size(a)); }
    else set_text(pg, IDC_D_CUR, exists(a) ? T(L"mm6hd.dll ist vorhanden, aber nicht als MM6HD erkennbar", L"mm6hd.dll is present but not recognisable as MM6HD") : T(L"keine (ExeMods\\mm6hd.dll fehlt)", L"none (ExeMods\\mm6hd.dll is missing)"));
    g_nbaks = 0;
    fmtw(a, MAXP, L"%ls\\Sicherung\\mm6hd-*.dll", g_dir);
    h = FindFirstFileW(a, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { if (g_nbaks < 100) lstrcpynW(g_baks[g_nbaks++], fd.cFileName, 96); } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!g_baks_dirty && g_nbaks == old && SendMessageW(lb, LB_GETCOUNT, 0, 0) == (g_nbaks ? g_nbaks : 1)) return;
    g_baks_dirty = 0;
    SendMessageW(lb, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < g_nbaks; i++) {
        fmtw(a, MAXP, L"%ls\\Sicherung\\%ls", g_dir, g_baks[i]);
        dll_version(a, v);
        file_time_text(a, t);
        fmtw(line, 300, T(L"Version %ls, Datei vom %ls   (%ls)", L"Version %ls, file dated %ls   (%ls)"), v[0] ? v : L"?", t, g_baks[i]);
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)line);
    }
    if (!g_nbaks) SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)T(L"(noch keine Sicherung vorhanden)", L"(no backup yet)"));
    else if (sel >= 0) SendMessageW(lb, LB_SETCURSEL, sel, 0);
    EnableWindow(GetDlgItem(pg, IDC_D_RESTORE), g_nbaks > 0);
}

static void refresh_light(void)   /* was sich von aussen aendern kann */
{
    refresh_over();
    refresh_copy();
    refresh_tex();
    refresh_dll();
}

static void find_texsrc(void)
{
    wchar_t par[MAXP], c[MAXP];
    if (is_texpack(g_texsrc)) return;
    if (g_dir[0] && parent_of(par, g_dir) && texpack_in(par, c)) { wcscpy(g_texsrc, c); return; }
    if (parent_of(par, g_self) && texpack_in(par, c)) { wcscpy(g_texsrc, c); return; }
    if (texpack_in(g_self, c)) wcscpy(g_texsrc, c);
}

static void set_dir(const wchar_t *dir)
{
    lstrcpynW(g_dir, dir, MAXP);
    g_baks_dirty = 1;
    SetDlgItemTextW(g_main, IDC_DIR, g_dir[0] ? g_dir : T(L"(noch nicht gewählt)", L"(not chosen yet)"));
    find_texsrc();
    SetDlgItemTextW(g_page[P_TEX], IDC_T_SRC, g_texsrc);
    settings_load();
    refresh_light();
    refresh_log();
    if (g_dir[0]) { wchar_t s[MAXP + 40]; fmtw(s, MAXP + 40, T(L"Spielordner: %ls", L"Game folder: %ls"), g_dir); log_line(s); }
}

static int need_dir(void)
{
    if (g_dir[0]) return 1;
    tell(T(L"Bitte zuerst oben den Spielordner MM6-HD wählen.", L"Please choose the game folder MM6-HD at the top first."), MB_ICONINFORMATION);
    return 0;
}

/* ------------------------------------------------------------------ Auswahldialoge, Verknuepfung */

static int pick_folder(const wchar_t *title, const wchar_t *start, wchar_t *out)
{
    IFileOpenDialog *d = NULL;
    BROWSEINFOW bi;
    LPITEMIDLIST id;
    int ok = 0;
    if (g_auto) return 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d)) && d) {
        DWORD o = 0;
        IShellItem *it = NULL;
        IFileOpenDialog_GetOptions(d, &o);
        IFileOpenDialog_SetOptions(d, o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        IFileOpenDialog_SetTitle(d, title);
        if (start && start[0] && SUCCEEDED(SHCreateItemFromParsingName(start, NULL, &IID_IShellItem, (void **)&it)) && it) {
            IFileOpenDialog_SetFolder(d, it);
            IShellItem_Release(it);
            it = NULL;
        }
        if (SUCCEEDED(IFileOpenDialog_Show(d, g_main)) && SUCCEEDED(IFileOpenDialog_GetResult(d, &it)) && it) {
            PWSTR p = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p)) && p) { lstrcpynW(out, p, MAXP); CoTaskMemFree(p); ok = 1; }
            IShellItem_Release(it);
        }
        IFileOpenDialog_Release(d);
        return ok;
    }
    memset(&bi, 0, sizeof bi);
    bi.hwndOwner = g_main;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    id = SHBrowseForFolderW(&bi);
    if (id) { ok = SHGetPathFromIDListW(id, out); CoTaskMemFree(id); }
    return ok;
}

/* Liest, wohin eine vorhandene Verknuepfung zeigt. 1 = gelesen */
static int shortcut_target(const wchar_t *lnk, wchar_t *target)
{
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    int ok = 0;
    target[0] = 0;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl)) || !sl) return 0;
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf)) && pf) {
        if (SUCCEEDED(IPersistFile_Load(pf, lnk, STGM_READ)) && SUCCEEDED(IShellLinkW_GetPath(sl, target, MAXP, NULL, SLGP_RAWPATH)) && target[0]) ok = 1;
        IPersistFile_Release(pf);
    }
    IShellLinkW_Release(sl);
    if (!ok) target[0] = 0;
    return ok;
}

/* Legt auf dem Desktop die Verknuepfung "Might and Magic VI HD" auf dir\MM6.exe an.
 * Gibt es dort schon eine Verknuepfung dieses Namens, die woandershin zeigt, wird vorher gefragt; auf Wunsch kommt
 * eine Kopie der bisherigen nach dir\Sicherung (bak nennt sie dann, sonst bleibt bak leer).
 * Rueckgabe: 1 = angelegt, 2 = gab es schon und zeigt auf dieses Spiel, 3 = ohne Sicherung ersetzt,
 * -1 = die vorhandene blieb auf Wunsch, 0 = Fehler. */
static int make_shortcut(const wchar_t *dir, wchar_t *lnk, wchar_t *bak)
{
    wchar_t desk[MAXP], exe[MAXP], old[MAXP], q[2400], st[32];
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    int ok = 0, replaced = 0;
    lnk[0] = 0;
    bak[0] = 0;
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, 0, desk))) return 0;
    pjoin(lnk, desk, L"Might and Magic VI HD.lnk");
    pjoin(exe, dir, L"MM6.exe");
    if (exists(lnk)) {
        int p;
        if (shortcut_target(lnk, old) && same_path(old, exe)) return 2;
        stamp(st);
        fmtw(bak, MAXP, L"%ls\\Sicherung\\Verknuepfung-%ls.lnk", dir, st);
        fmtw(q, 2400, T(L"Die vorhandene Verknüpfung auf dem Desktop ersetzen?\n\nAuf dem Desktop gibt es schon eine Verknüpfung „Might and Magic VI HD“. Sie zeigt auf:\n%ls\n\nDie neue Verknüpfung zeigt auf:\n%ls\n\nMit Sicherung wird die bisherige Verknüpfung vorher kopiert nach:\n%ls",
                        L"Replace the existing shortcut on the desktop?\n\nThere already is a shortcut \"Might and Magic VI HD\" on the desktop. It points to:\n%ls\n\nThe new shortcut points to:\n%ls\n\nWith a backup, the current shortcut is first copied to:\n%ls"),
             old[0] ? old : T(L"(nicht lesbar)", L"(not readable)"), exe, bak);
        p = ask3(q);
        if (p != 1) bak[0] = 0;
        if (!p) return -1;
        if (p == 1) {
            mkparent(bak);
            if (!CopyFileW(lnk, bak, TRUE)) { bak[0] = 0; return 0; }
        }
        replaced = 1;
    }
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl)) || !sl) return 0;
    IShellLinkW_SetPath(sl, exe);
    IShellLinkW_SetWorkingDirectory(sl, dir);
    IShellLinkW_SetDescription(sl, T(L"Might and Magic VI in hoher Auflösung (MM6-HD)", L"Might and Magic VI in high resolution (MM6-HD)"));
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf)) && pf) {
        ok = SUCCEEDED(IPersistFile_Save(pf, lnk, TRUE));
        IPersistFile_Release(pf);
    }
    IShellLinkW_Release(sl);
    return !ok ? 0 : replaced && !bak[0] ? 3 : 1;
}

/* Verknuepfung nach dem Kopieren oder Einrichten, mit Zeilen fuer das Ergebnisfeld */
static void link_after_job(const wchar_t *dir)
{
    wchar_t lnk[MAXP], bak[MAXP];
    int r = make_shortcut(dir, lnk, bak);
    if (r == 1) {
        note(T(L"Verknüpfung auf dem Desktop angelegt: %ls", L"Shortcut created on the desktop: %ls"), lnk);
        if (bak[0]) note(T(L"Die bisherige Verknüpfung wurde vorher gesichert: %ls", L"The previous shortcut was backed up first: %ls"), bak);
    }
    else if (r == 2) note(T(L"Die Verknüpfung auf dem Desktop gibt es schon, sie zeigt auf dieses Spiel: %ls", L"The shortcut on the desktop already exists and points to this game: %ls"), lnk);
    else if (r == 3) note(T(L"Verknüpfung auf dem Desktop ersetzt, ohne Sicherung der bisherigen: %ls", L"Shortcut on the desktop replaced, without a backup of the previous one: %ls"), lnk);
    else if (r < 0) note(T(L"Die vorhandene Verknüpfung auf dem Desktop blieb, wie sie ist: %ls", L"The existing shortcut on the desktop was left as it is: %ls"), lnk);
    else note(T(L"Die Verknüpfung auf dem Desktop ließ sich nicht anlegen.", L"The shortcut on the desktop could not be created."));
}

static void open_in_editor(const wchar_t *file)
{
    wchar_t p[MAXP], arg[MAXP + 4];
    if (!need_dir()) return;
    pjoin(p, g_dir, file);
    if (!exists(p)) { tell(T(L"Diese Datei gibt es im Spielordner noch nicht.", L"This file does not exist in the game folder yet."), MB_ICONINFORMATION); return; }
    if (g_auto) return;
    fmtw(arg, MAXP + 4, L"\"%ls\"", p);
    ShellExecuteW(g_main, L"open", L"notepad.exe", arg, g_dir, SW_SHOWNORMAL);
}

/* ------------------------------------------------------------------ Aufgaben starten und beenden */

static void enable_ui(BOOL on)
{
    EnableWindow(g_tab, on);
    EnableWindow(g_page[g_cur], on);
    EnableWindow(GetDlgItem(g_main, IDC_PICKDIR), on);
    ShowWindow(GetDlgItem(g_main, IDC_CANCEL), on ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(g_main, IDC_PROGRESS), on ? SW_HIDE : SW_SHOW);
    EnableWindow(GetDlgItem(g_main, IDC_CANCEL), !on);
}

static void start_job(int kind, int page, int ctrl)
{
    HANDLE t;
    g_job.kind = kind;
    g_job.page = page;
    g_job.ctrl = ctrl;
    lstrcpynW(g_job.dir, g_dir, MAXP);
    res_clear();
    prog_total(0);
    prog_text(L"");
    g_cancel = 0;
    g_busy = 1;
    SetDlgItemTextW(g_page[page], ctrl, L"");
    SendDlgItemMessageW(g_main, IDC_PROGRESS, PBM_SETPOS, 0, 0);
    enable_ui(FALSE);
    SetTimer(g_main, 1, 100, NULL);
    t = CreateThread(NULL, 0, job_thread, NULL, 0, NULL);
    if (t) CloseHandle(t); else PostMessageW(g_main, WM_APP_DONE, 1, 0);
}

static void read_texsrc(void);

static void show_page(int i)
{
    if (i < 0 || i >= P_COUNT) return;
    if (g_cur == P_TEX && i != P_TEX) read_texsrc();   /* ein von Hand eingetragener Pfad gilt auch fuer die anderen Reiter */
    ShowWindow(g_page[g_cur], SW_HIDE);
    g_cur = i;
    TabCtrl_SetCurSel(g_tab, i);
    if (i == P_SET) settings_load();
    if (i == P_LOG) refresh_log();
    refresh_light();
    ShowWindow(g_page[i], SW_SHOW);
}

static void write_marker(void)   /* die Marke enthaelt das Ergebnis des Testlaufs */
{
    HANDLE f;
    char t[16];
    DWORD w;
    if (!g_marker[0]) return;
    f = CreateFileW(g_marker, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    sprintf(t, "%d", g_exit_code);
    if (f != INVALID_HANDLE_VALUE) { WriteFile(f, t, (DWORD)strlen(t), &w, NULL); CloseHandle(f); }
}

static void job_reset(void)   /* vor jeder Aufgabe: die Frage vor dem Ersetzen ist noch offen */
{
    g_job.policy = 0;
    g_job.bakdir[0] = 0;
}

static void run_steps(void)
{
    wchar_t cls[32];
    while (!g_busy && !g_paused && g_step < g_nsteps) {
        step_t *s = &g_steps[g_step++];
        HWND pg = g_page[g_cur], c = GetDlgItem(pg, s->id);
        switch (s->type) {
        case 'r': show_page(s->id); break;
        case 'p': g_paused = 1; SetTimer(g_main, 3, s->id, NULL); break;
        case 'a': SetTimer(g_main, 4, s->id, NULL); break;
        case 't': SetDlgItemTextW(pg, s->id, s->text); break;
        case 'h': CheckDlgButton(pg, s->id, _wtoi(s->text) ? BST_CHECKED : BST_UNCHECKED); break;
        case 'w':
            GetClassNameW(c, cls, 32);
            SendMessageW(c, _wcsicmp(cls, L"ListBox") ? CB_SETCURSEL : LB_SETCURSEL, _wtoi(s->text), 0);
            if (_wcsicmp(cls, L"ListBox")) SendMessageW(pg, WM_COMMAND, MAKEWPARAM(s->id, CBN_SELCHANGE), (LPARAM)c);
            break;
        case 'k':
            if (c && !IsWindowEnabled(c)) { log_line(T(L"Testlauf: Der Knopf ist gesperrt und wurde nicht gedrückt.", L"Test run: the button is disabled and was not pressed.")); g_exit_code = 3; break; }
            SendMessageW(c ? pg : g_main, WM_COMMAND, MAKEWPARAM(s->id, BN_CLICKED), (LPARAM)c);
            break;
        }
    }
    if (!g_busy && !g_paused && g_step >= g_nsteps && g_quit_when_idle) {
        g_quit_when_idle = 0;
        write_marker();
        SetTimer(g_main, 2, g_wait_ms, NULL);
    }
}

/* ------------------------------------------------------------------ Bedienung der einzelnen Reiter */

/* Prueft das Ziel fuer das Kopieren und fragt bei Bedarf nach. 1 = es darf kopiert werden. */
static int check_dest(wchar_t *dst, const wchar_t *src)
{
    static const wchar_t *envs[] = { L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramW6432", NULL };
    wchar_t pat[MAXP], pf[MAXP], q[1800];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int nonempty = 0;
    if (!dst[0] || !((dst[1] == L':' && dst[2] == L'\\') || (dst[0] == L'\\' && dst[1] == L'\\'))) {
        tell(T(L"Bitte als Ziel einen vollständigen Pfad angeben, zum Beispiel C:\\Spiele\\MM6-HD.", L"Please enter a full path as destination, for example C:\\Games\\MM6-HD."), MB_ICONWARNING);
        return 0;
    }
    if (wcslen(dst) <= 3) { tell(T(L"Bitte nicht direkt in ein Laufwerk kopieren, sondern in einen Ordner, zum Beispiel C:\\Spiele\\MM6-HD.", L"Please do not copy directly into a drive but into a folder, for example C:\\Games\\MM6-HD."), MB_ICONWARNING); return 0; }
    if (same_path(dst, src)) { tell(T(L"Ziel und Quelle sind derselbe Ordner.", L"Destination and source are the same folder."), MB_ICONWARNING); return 0; }
    if (is_inside(dst, src) || is_inside(src, dst)) { tell(T(L"Ziel und Quelle dürfen nicht ineinander liegen.", L"Destination and source must not lie inside each other."), MB_ICONWARNING); return 0; }
    if (has_game(dst) && !is_hd_folder(dst)) {
        tell(T(L"Am Ziel liegt ein Might and Magic VI ohne die Erweiterung MM6HD, vermutlich das Original. Dieser Ordner wird nicht verändert. Bitte ein anderes Ziel wählen.", L"At the destination there is a Might and Magic VI without the MM6HD add-on, probably the original. This folder will not be changed. Please choose another destination."), MB_ICONWARNING);
        return 0;
    }
    if (is_hd_folder(dst)) {
        if (game_running(dst)) { tell(T(L"Das Spiel am Ziel läuft gerade. Bitte zuerst beenden.", L"The game at the destination is running. Please close it first."), MB_ICONWARNING); return 0; }
        fmtw(q, 1800, T(L"Am Ziel liegt schon ein MM6-HD. Soll es aktualisiert werden?\n\nSpielstände und Einstellungen am Ziel bleiben erhalten. Alle anderen Dateien, die sich von der Quelle unterscheiden, werden durch die der Quelle ersetzt.\n\nMit Sicherung kommen die bisherigen Dateien vor dem Ersetzen nach:\n%ls",
                        L"There already is an MM6-HD at the destination. Update it?\n\nSaved games and settings at the destination are kept. All other files that differ from the source are replaced by those of the source.\n\nWith a backup, the current files are first moved to:\n%ls"), g_job.bakdir);
        g_job.policy = ask3(q);
        if (!g_job.policy) return 0;
    } else {
        fmtw(pat, MAXP, L"%ls\\*", dst);
        h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do { if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) nonempty = 1; } while (!nonempty && FindNextFileW(h, &fd));
            FindClose(h);
        }
        if (nonempty) {
            fmtw(q, 1800, T(L"Der Zielordner ist nicht leer. Trotzdem hineinkopieren?\n\nEr enthält kein MM6-HD. Dateien dort, die so heißen wie Dateien der Quelle, aber anders sind, würden ersetzt.\n\nMit Sicherung kommen die bisherigen Dateien vor dem Ersetzen nach:\n%ls",
                            L"The destination folder is not empty. Copy into it anyway?\n\nIt does not contain an MM6-HD. Files there that have the same name as files of the source but differ would be replaced.\n\nWith a backup, the current files are first moved to:\n%ls"), g_job.bakdir);
            g_job.policy = ask3(q);
            if (!g_job.policy) return 0;
        }
    }
    for (int i = 0; envs[i]; i++) {
        if (GetEnvironmentVariableW(envs[i], pf, MAXP) && pf[0] && is_inside(dst, pf)) {
            if (!ask(T(L"Unter dem Programme-Ordner von Windows darf das Spiel nicht in seinen eigenen Ordner schreiben (Spielstände, Einstellungen). Besser ist ein Ordner wie C:\\Spiele\\MM6-HD.\n\nTrotzdem dorthin kopieren?", L"Below the Windows Program Files folder the game is not allowed to write into its own folder (saved games, settings). A folder like C:\\Games\\MM6-HD is better.\n\nCopy there anyway?"))) return 0;
            break;
        }
    }
    return 1;
}

static void cmd_copy(void)
{
    HWND pg = g_page[P_COPY];
    wchar_t raw[MAXP], dst[MAXP], src[MAXP], tex[MAXP], l[2 * MAXP + 40], st[32];
    int sel = (int)SendDlgItemMessageW(pg, IDC_C_TEX, CB_GETCURSEL, 0, 0), have;
    job_reset();
    if (!copy_source(src)) {
        if (!src[0]) tell(T(L"Bitte die Quelle angeben: den Ordner MM6-HD, der kopiert werden soll.", L"Please enter the source: the folder MM6-HD that is to be copied."), MB_ICONWARNING);
        else tell(has_game(src) ? T(L"In der Quelle liegt ein Might and Magic VI ohne die Erweiterung MM6HD, vermutlich das Original. Kopiert wird nur ein Ordner MM6-HD. Aus dem Original macht der Reiter Einrichten eine Kopie mit hoher Auflösung.", L"In the source there is a Might and Magic VI without the MM6HD add-on, probably the original. Only a folder MM6-HD is copied. The tab Set up turns the original into a high-resolution copy.")
                                : T(L"In der Quelle liegt kein MM6-HD (erwartet werden MM6.exe und ExeMods\\mm6hd.dll).", L"There is no MM6-HD in the source (MM6.exe and ExeMods\\mm6hd.dll are expected)."), MB_ICONWARNING);
        return;
    }
    GetDlgItemTextW(pg, IDC_C_DST, raw, MAXP);
    full_path(dst, raw);
    stamp(st);
    fmtw(g_job.bakdir, MAXP, L"%ls\\Sicherung\\Vor-Kopieren-%ls", dst, st);
    if (!check_dest(dst, src)) return;
    have = copy_texpack(src, tex);
    g_job.texmode = have ? (sel == 0 ? 1 : sel == 1 ? 2 : 0) : 0;
    g_job.verify = IsDlgButtonChecked(pg, IDC_C_VERIFY) == BST_CHECKED;
    g_job.link = IsDlgButtonChecked(pg, IDC_C_LINK) == BST_CHECKED;
    lstrcpynW(g_job.src, src, MAXP);
    lstrcpynW(g_job.dst, dst, MAXP);
    lstrcpynW(g_job.texsrc, tex, MAXP);
    SetDlgItemTextW(pg, IDC_C_SRC, src);
    SetDlgItemTextW(pg, IDC_C_DST, dst);
    fmtw(l, 2 * MAXP + 40, T(L"Kopieren von %ls nach %ls", L"Copying from %ls to %ls"), src, dst);
    log_line(l);
    start_job(JOB_COPY, P_COPY, IDC_C_RESULT);
}

static void read_texsrc(void)   /* uebernimmt den Pfad aus dem Feld "Quelle" im Reiter Texturpaket */
{
    wchar_t raw[MAXP], p[MAXP], c[MAXP];
    GetDlgItemTextW(g_page[P_TEX], IDC_T_SRC, raw, MAXP);
    full_path(p, raw);
    if (p[0] && !is_texpack(p) && texpack_in(p, c)) wcscpy(p, c);   /* der Ordner darueber wurde gewaehlt */
    lstrcpynW(g_texsrc, p, MAXP);
}

static void cmd_tex(int id)
{
    HWND pg = g_page[P_TEX];
    wchar_t park[MAXP];
    if (!need_dir()) return;
    if (game_running(g_dir)) { tell(T(L"Das Spiel läuft gerade. Bitte zuerst beenden.", L"The game is running. Please close it first."), MB_ICONWARNING); return; }
    fmtw(park, MAXP, L"%ls\\Sicherung\\Texturpaket-aus", g_dir);
    if (id == IDC_T_ON) {
        read_texsrc();
        if (!is_dir(park) && !is_texpack(g_texsrc)) {
            tell(T(L"Bitte im Feld Quelle den Ordner MM6-HD-Texturpaket angeben. Er liegt neben dem Spielordner, so wie er geliefert wurde.", L"Please enter the folder with the texture pack in the field Source. It lies next to the game folder."), MB_ICONWARNING);
            return;
        }
        if (is_inside(g_texsrc, g_dir) && !wcsstr(g_texsrc, L"\\MM6-HD-Texturpaket") && !wcsstr(g_texsrc, L"\\MM6HD-Textures")) {
            tell(T(L"Die Quelle des Texturpakets darf nicht der Spielordner selbst sein.", L"The source of the texture pack must not be the game folder itself."), MB_ICONWARNING);
            return;
        }
        job_reset();
        g_job.verify = 1;
        g_job.texmode = 1;
        lstrcpynW(g_job.texsrc, g_texsrc, MAXP);
        start_job(JOB_TEXON, P_TEX, IDC_T_RESULT);
        return;
    }
    res_clear();
    if (id == IDC_T_OFF) {
        tex_off(g_dir);
    } else if (id == IDC_T_DEL) {
        if (!is_dir(park)) return;
        if (!ask(T(L"Das abgeschaltete Texturpaket in Sicherung\\Texturpaket-aus endgültig löschen?\n\nDas gibt rund 360 MB frei. Zum erneuten Einschalten wird dann wieder der Ordner MM6-HD-Texturpaket gebraucht.", L"Delete the switched-off texture pack in Sicherung\\Texturpaket-aus for good?\n\nThis frees about 360 MB. To switch it on again the folder with the texture pack is needed again."))) return;
        if (rm_tree(park)) note(T(L"Das abgeschaltete Texturpaket wurde gelöscht (Sicherung\\Texturpaket-aus).", L"The switched-off texture pack was deleted (Sicherung\\Texturpaket-aus)."));
        else note(T(L"FEHLER: Sicherung\\Texturpaket-aus ließ sich nicht vollständig löschen.", L"ERROR: Sicherung\\Texturpaket-aus could not be deleted completely."));
        parent_of(park, park);
        RemoveDirectoryW(park);   /* den Ordner Sicherung nur entfernen, wenn er leer ist */
    }
    SetDlgItemTextW(pg, IDC_T_RESULT, g_res);
    refresh_light();
}

static void cmd_dll(int id)
{
    HWND pg = g_page[P_DLL];
    wchar_t file[MAXP] = L"";
    if (!need_dir()) return;
    if (id == IDC_D_REPLACE) {
        if (g_preset_file[0]) lstrcpynW(file, g_preset_file, MAXP);
        else if (!g_auto) {
            OPENFILENAMEW of;
            memset(&of, 0, sizeof of);
            of.lStructSize = sizeof of;
            of.hwndOwner = g_main;
            of.lpstrFilter = T(L"Erweiterung MM6HD (mm6hd*.dll)\0mm6hd*.dll\0Alle DLL-Dateien\0*.dll\0", L"MM6HD add-on (mm6hd*.dll)\0mm6hd*.dll\0All DLL files\0*.dll\0");
            of.lpstrFile = file;
            of.nMaxFile = MAXP;
            of.lpstrTitle = T(L"Neue mm6hd.dll auswählen", L"Choose the new mm6hd.dll");
            of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
            if (!GetOpenFileNameW(&of)) return;
        }
        if (!file[0]) return;
    } else {
        int sel = (int)SendDlgItemMessageW(pg, IDC_D_LIST, LB_GETCURSEL, 0, 0);
        if (sel < 0 || sel >= g_nbaks) { tell(T(L"Bitte zuerst in der Liste eine Sicherung anklicken.", L"Please click a backup in the list first."), MB_ICONINFORMATION); return; }
        fmtw(file, MAXP, L"%ls\\Sicherung\\%ls", g_dir, g_baks[sel]);
    }
    dll_replace(file);
    g_baks_dirty = 1;
    refresh_light();
}

static void cmd_over(int id)
{
    wchar_t p[MAXP], lnk[MAXP], bak[MAXP], msg[2 * MAXP + 300];
    int r;
    if (!need_dir()) return;
    switch (id) {
    case IDC_PLAY:
        if (game_running(g_dir)) { tell(T(L"Das Spiel läuft schon.", L"The game is already running."), MB_ICONINFORMATION); return; }
        pjoin(p, g_dir, L"MM6.exe");
        log_line(T(L"Spiel gestartet.", L"Game started."));
        if ((INT_PTR)ShellExecuteW(g_main, L"open", p, NULL, g_dir, SW_SHOWNORMAL) <= 32)
            tell(T(L"Das Spiel ließ sich nicht starten.", L"The game could not be started."), MB_ICONWARNING);
        break;
    case IDC_SELFTEST:
        pjoin(p, g_dir, L"MM6HD-Selftest.bat");
        if (!exists(p)) pjoin(p, g_dir, L"Selbsttest.bat");
        if (!exists(p)) { tell(T(L"Die Selbsttest-Datei (Selbsttest.bat oder MM6HD-Selftest.bat) fehlt im Spielordner.", L"The self-test file (MM6HD-Selftest.bat) is missing in the game folder."), MB_ICONWARNING); return; }
        if (game_running(g_dir)) { tell(T(L"Das Spiel läuft gerade. Bitte zuerst beenden.", L"The game is running. Please close it first."), MB_ICONWARNING); return; }
        if (!ask(T(L"Der Selbsttest startet das Spiel, klickt sich selbst bis in die Spielwelt, macht Bildschirmfotos (Ordner shots) und beendet sich nach etwa einer Minute.\n\nMaus und Tastatur solange bitte nicht benutzen. Jetzt starten?", L"The self-test starts the game, clicks its own way into the game world, takes screenshots (folder shots) and quits after about one minute.\n\nPlease do not use mouse and keyboard meanwhile. Start now?"))) return;
        log_line(T(L"Selbsttest gestartet.", L"Self-test started."));
        if (!g_auto) ShellExecuteW(g_main, L"open", p, NULL, g_dir, SW_SHOWNORMAL);
        break;
    case IDC_SHORTCUT:
        r = make_shortcut(g_dir, lnk, bak);
        if (r == 1 && bak[0]) { fmtw(msg, 2 * MAXP + 300, T(L"Verknüpfung angelegt: %ls\n\nDie bisherige Verknüpfung wurde vorher gesichert:\n%ls", L"Shortcut created: %ls\n\nThe previous shortcut was backed up first:\n%ls"), lnk, bak); tell(msg, MB_ICONINFORMATION); }
        else if (r == 1) { fmtw(msg, 2 * MAXP + 300, T(L"Verknüpfung angelegt: %ls", L"Shortcut created: %ls"), lnk); tell(msg, MB_ICONINFORMATION); }
        else if (r == 2) tell(T(L"Die Verknüpfung auf dem Desktop gibt es schon, sie zeigt auf dieses Spiel.", L"The shortcut on the desktop already exists and points to this game."), MB_ICONINFORMATION);
        else if (r == 3) { fmtw(msg, 2 * MAXP + 300, T(L"Verknüpfung ersetzt, ohne Sicherung der bisherigen: %ls", L"Shortcut replaced, without a backup of the previous one: %ls"), lnk); tell(msg, MB_ICONINFORMATION); }
        else if (r < 0) tell(T(L"Die vorhandene Verknüpfung auf dem Desktop blieb, wie sie ist.", L"The existing shortcut on the desktop was left as it is."), MB_ICONINFORMATION);
        else tell(T(L"Die Verknüpfung ließ sich nicht anlegen.", L"The shortcut could not be created."), MB_ICONWARNING);
        break;
    case IDC_OPENDIR:
        if (!g_auto) ShellExecuteW(g_main, L"explore", g_dir, NULL, NULL, SW_SHOWNORMAL);
        break;
    case IDC_OPENBAK:
        pjoin(p, g_dir, L"Sicherung");
        if (!is_dir(p)) { tell(T(L"Es gibt noch keine Sicherungen. Der Ordner Sicherung entsteht, sobald das Werkzeug zum ersten Mal eine Datei ersetzt.", L"There are no backups yet. The folder Sicherung (backup) is created as soon as the tool replaces a file for the first time."), MB_ICONINFORMATION); return; }
        if (!g_auto) ShellExecuteW(g_main, L"explore", p, NULL, NULL, SW_SHOWNORMAL);
        break;
    case IDC_VERIFY:
        start_job(JOB_CHECK, P_OVER, IDC_S_VERIFY);
        break;
    }
}

/* ---- Reiter "Einrichten" ---- */

/* Sucht eine GOG-Installation von Might and Magic VI (nur lesend) als Vorschlag fuer das vorhandene Spiel. */
static int find_gog(wchar_t *out)
{
    HKEY k;
    DWORD type = 0, n = MAXP * sizeof(wchar_t);
    int ok = 0;
    out[0] = 0;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\GOG.com\\Games\\1207661253", 0, KEY_READ | KEY_WOW64_32KEY, &k) != ERROR_SUCCESS) return 0;
    if (RegQueryValueExW(k, L"path", NULL, &type, (BYTE *)out, &n) == ERROR_SUCCESS && type == REG_SZ) {
        out[MAXP - 1] = 0;
        ok = has_game(out);
    }
    RegCloseKey(k);
    if (!ok) out[0] = 0;
    return ok;
}

static void refresh_setup(void)
{
    HWND pg = g_page[P_SETUP];
    wchar_t raw[MAXP], src[MAXP], a[MAXP];
    GetDlgItemTextW(pg, IDC_R_SRC, raw, MAXP);
    full_path(src, raw);
    pjoin(a, src, L"MM6patch.dll");
    if (!addon_present()) set_text(pg, IDC_R_INFO, T(L"Neben dem Werkzeug fehlt ExeMods\\mm6hd.dll. Bitte das Werkzeug aus dem Ordner starten, in dem es geliefert wurde.", L"ExeMods\\mm6hd.dll is missing next to the tool. Please start the tool from the folder in which it was delivered."));
    else if (!src[0]) set_text(pg, IDC_R_INFO, T(L"Bitte das vorhandene Spiel angeben: den Ordner, in dem MM6.exe liegt.", L"Please enter the existing game: the folder containing MM6.exe."));
    else if (!has_game(src)) set_text(pg, IDC_R_INFO, T(L"In diesem Ordner liegt kein Might and Magic VI (MM6.exe fehlt).", L"There is no Might and Magic VI in this folder (MM6.exe is missing)."));
    else if (exists(a)) set_text(pg, IDC_R_INFO, T(L"Im vorhandenen Spiel ist schon ein GrayFace-Patch installiert. Ist es die Version 2.5.7, wird keine Patch-Datei gebraucht.", L"A GrayFace patch is already installed in the existing game. If it is version 2.5.7, no patch file is needed."));
    else set_text(pg, IDC_R_INFO, T(L"Das vorhandene Spiel hat noch keinen GrayFace-Patch. Bitte die Datei MM6.Patch ... v2.5.7.exe von der Seite von GrayFace herunterladen und hier angeben.", L"The existing game has no GrayFace patch yet. Please download the file MM6.Patch ... v2.5.7.exe from the GrayFace site and enter it here."));
}

static void cmd_setup(void)
{
    static const wchar_t *envs[] = { L"ProgramFiles", L"ProgramFiles(x86)", L"ProgramW6432", NULL };
    HWND pg = g_page[P_SETUP];
    wchar_t raw[MAXP], src[MAXP], dst[MAXP], inst[MAXP], pat[MAXP], pf[MAXP], l[2 * MAXP + 60], q[1800], ts[32];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    char hex[65];
    int nonempty = 0, st;
    job_reset();
    if (!addon_present()) { tell(T(L"Neben dem Werkzeug fehlt ExeMods\\mm6hd.dll. Bitte das Werkzeug aus dem Ordner starten, in dem es geliefert wurde.", L"ExeMods\\mm6hd.dll is missing next to the tool. Please start the tool from the folder in which it was delivered."), MB_ICONWARNING); return; }
    GetDlgItemTextW(pg, IDC_R_SRC, raw, MAXP);
    full_path(src, raw);
    if (!src[0] || !has_game(src)) { tell(T(L"Bitte das vorhandene Spiel angeben: den Ordner, in dem MM6.exe liegt.", L"Please enter the existing game: the folder containing MM6.exe."), MB_ICONWARNING); return; }
    GetDlgItemTextW(pg, IDC_R_DST, raw, MAXP);
    full_path(dst, raw);
    if (!dst[0] || !((dst[1] == L':' && dst[2] == L'\\') || (dst[0] == L'\\' && dst[1] == L'\\')) || wcslen(dst) <= 3) {
        tell(T(L"Bitte als neuen Spielordner einen vollständigen Pfad angeben, zum Beispiel C:\\Spiele\\MM6-HD.", L"Please enter a full path as the new game folder, for example C:\\Games\\MM6-HD."), MB_ICONWARNING);
        return;
    }
    if (same_path(dst, src) || is_inside(dst, src) || is_inside(src, dst)) {
        tell(T(L"Der neue Spielordner muss ein anderer Ordner sein als das vorhandene Spiel und darf nicht darin liegen. Das vorhandene Spiel wird nicht verändert.", L"The new game folder must be a different folder than the existing game and must not lie inside it. The existing game is not changed."), MB_ICONWARNING);
        return;
    }
    if (has_game(dst)) {
        tell(T(L"Im neuen Spielordner liegt schon ein Might and Magic VI. Bitte einen anderen, leeren Ordner wählen. Ein vorhandenes MM6-HD aktualisiert der Reiter Kopieren.", L"There already is a Might and Magic VI in the new game folder. Please choose another, empty folder. An existing MM6-HD is updated by the tab Copy."), MB_ICONWARNING);
        return;
    }
    fmtw(pat, MAXP, L"%ls\\*", dst);
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) nonempty = 1; } while (!nonempty && FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (int i = 0; envs[i]; i++) {
        if (GetEnvironmentVariableW(envs[i], pf, MAXP) && pf[0] && is_inside(dst, pf)) {
            if (!ask(T(L"Unter dem Programme-Ordner von Windows darf das Spiel nicht in seinen eigenen Ordner schreiben (Spielstände, Einstellungen). Besser ist ein Ordner wie C:\\Spiele\\MM6-HD.\n\nTrotzdem dort einrichten?", L"Below the Windows Program Files folder the game is not allowed to write into its own folder (saved games, settings). A folder like C:\\Games\\MM6-HD is better.\n\nSet up there anyway?"))) return;
            break;
        }
    }
    /* Patch: schon im vorhandenen Spiel, sonst wird die Installationsdatei gebraucht */
    status(T(L"Prüfe das vorhandene Spiel ...", L"Checking the existing game ..."));
    st = patch_state(src);
    inst[0] = 0;
    if (st != PATCH_257) {
        HANDLE f;
        char mz[2] = { 0, 0 };
        DWORD got = 0;
        size_t n;
        GetDlgItemTextW(pg, IDC_R_PATCH, raw, MAXP);
        full_path(inst, raw);
        n = wcslen(inst);
        if (!inst[0] || !exists(inst) || is_dir(inst)) {
            tell(st == PATCH_NONE ? T(L"Das vorhandene Spiel hat noch keinen GrayFace-Patch. Bitte die Datei MM6.Patch ... v2.5.7.exe von https://grayface.github.io/mm/ herunterladen und bei Patch-Datei angeben.", L"The existing game has no GrayFace patch yet. Please download the file MM6.Patch ... v2.5.7.exe from https://grayface.github.io/mm/ and enter it at Patch file.")
                                  : T(L"Im vorhandenen Spiel steckt ein anderer Stand als der GrayFace MM6 Patch 2.5.7. Bitte die Datei MM6.Patch ... v2.5.7.exe von https://grayface.github.io/mm/ herunterladen und bei Patch-Datei angeben. Sie wird nur in die Kopie installiert.", L"The existing game contains something other than GrayFace MM6 Patch 2.5.7. Please download the file MM6.Patch ... v2.5.7.exe from https://grayface.github.io/mm/ and enter it at Patch file. It is only installed into the copy."), MB_ICONWARNING);
            status(T(L"Bereit.", L"Ready."));
            return;
        }
        f = CreateFileW(inst, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f != INVALID_HANDLE_VALUE) { ReadFile(f, mz, 2, &got, NULL); CloseHandle(f); }
        if (n < 5 || _wcsicmp(inst + n - 4, L".exe") || got != 2 || mz[0] != 'M' || mz[1] != 'Z') {
            tell(T(L"Die angegebene Patch-Datei ist kein Programm (erwartet wird MM6.Patch ... v2.5.7.exe). Es wurde nichts verändert.", L"The given patch file is not a program (MM6.Patch ... v2.5.7.exe is expected). Nothing was changed."), MB_ICONWARNING);
            status(T(L"Bereit.", L"Ready."));
            return;
        }
        if (sha256_file(inst, hex) != 1 || (strcmp(hex, SHA_INSTALLER_LOC) && strcmp(hex, SHA_INSTALLER_EN))) {
            if (!ask(T(L"Diese Datei ist keine der beiden bekannten Installationsdateien des GrayFace MM6 Patch 2.5.7 (die Prüfsumme weicht ab).\n\nTrotzdem ausführen? Nur mit Ja antworten, wenn die Datei sicher von der Seite von GrayFace stammt.", L"This file is neither of the two known installer files of GrayFace MM6 Patch 2.5.7 (the checksum differs).\n\nRun it anyway? Only answer Yes if the file certainly comes from the GrayFace site."))) { status(T(L"Bereit.", L"Ready.")); return; }
        }
    }
    stamp(ts);
    fmtw(g_job.bakdir, MAXP, L"%ls\\Sicherung\\Vor-Einrichten-%ls", dst, ts);
    if (nonempty) {   /* erst fragen, wenn alles andere geklaert ist */
        fmtw(q, 1800, T(L"Der neue Spielordner ist nicht leer. Trotzdem dort einrichten?\n\nDateien dort, die so heißen wie Dateien des Spiels, aber anders sind, würden ersetzt.\n\nMit Sicherung kommen die bisherigen Dateien vor dem Ersetzen nach:\n%ls",
                        L"The new game folder is not empty. Set up there anyway?\n\nFiles there that have the same name as files of the game but differ would be replaced.\n\nWith a backup, the current files are first moved to:\n%ls"), g_job.bakdir);
        g_job.policy = ask3(q);
        if (!g_job.policy) { status(T(L"Bereit.", L"Ready.")); return; }
    }
    lstrcpynW(g_job.src, src, MAXP);
    lstrcpynW(g_job.dst, dst, MAXP);
    lstrcpynW(g_job.inst, inst, MAXP);
    g_job.link = IsDlgButtonChecked(pg, IDC_R_LINK) == BST_CHECKED;
    SetDlgItemTextW(pg, IDC_R_SRC, src);
    SetDlgItemTextW(pg, IDC_R_DST, dst);
    fmtw(l, 2 * MAXP + 60, T(L"Einrichten aus %ls nach %ls", L"Setting up from %ls to %ls"), src, dst);
    log_line(l);
    start_job(JOB_SETUP, P_SETUP, IDC_R_RESULT);
}

static void copy_to_clipboard(HWND ed)
{
    int n = GetWindowTextLengthW(ed);
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (n + 1) * sizeof(wchar_t));
    if (!g) return;
    GetWindowTextW(ed, GlobalLock(g), n + 1);
    GlobalUnlock(g);
    if (OpenClipboard(g_main)) { EmptyClipboard(); SetClipboardData(CF_UNICODETEXT, g); CloseClipboard(); status(T(L"Protokoll in die Zwischenablage kopiert.", L"Log copied to the clipboard.")); }
    else GlobalFree(g);
}

static INT_PTR CALLBACK page_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    wchar_t p[MAXP], q[MAXP];
    int id = LOWORD(wp), code = HIWORD(wp);
    (void)lp;
    if (msg == WM_INITDIALOG) return TRUE;
    if (msg != WM_COMMAND || g_busy) return FALSE;
    switch (id) {
    case IDC_PLAY: case IDC_SELFTEST: case IDC_SHORTCUT: case IDC_OPENDIR: case IDC_OPENBAK: case IDC_VERIFY:
        cmd_over(id);
        return TRUE;
    case IDC_C_BROWSE:
        GetDlgItemTextW(h, IDC_C_DST, q, MAXP);
        if (pick_folder(T(L"Wohin soll der Spielordner kopiert werden?", L"Where should the game folder be copied to?"), NULL, p)) {
            /* wurde ein Ordner gewaehlt, der selbst kein MM6-HD ist, kommt das Spiel in einen Unterordner MM6-HD */
            if (!is_hd_folder(p) && _wcsicmp(wcsrchr(p, L'\\') ? wcsrchr(p, L'\\') + 1 : p, L"MM6-HD")) {
                size_t n = wcslen(p);
                if (n && p[n - 1] == L'\\') p[n - 1] = 0;
                wcsncat(p, L"\\MM6-HD", MAXP - wcslen(p) - 1);
            }
            SetDlgItemTextW(h, IDC_C_DST, p);
        }
        return TRUE;
    case IDC_C_SRC:
        if (code == EN_CHANGE) refresh_copy();
        return TRUE;
    case IDC_C_SRCBROWSE:
        GetDlgItemTextW(h, IDC_C_SRC, q, MAXP);
        if (pick_folder(T(L"Welcher Ordner MM6-HD soll kopiert werden?", L"Which folder MM6-HD is to be copied?"), q, p)) {
            SetDlgItemTextW(h, IDC_C_SRC, p);
            if (copy_source(q)) SetDlgItemTextW(h, IDC_C_SRC, q);
            else tell(has_game(q) ? T(L"In diesem Ordner liegt ein Might and Magic VI ohne die Erweiterung MM6HD, vermutlich das Original. Kopiert wird nur ein Ordner MM6-HD.", L"In this folder there is a Might and Magic VI without the MM6HD add-on, probably the original. Only a folder MM6-HD is copied.")
                                  : T(L"In diesem Ordner liegt kein MM6-HD (erwartet werden MM6.exe und ExeMods\\mm6hd.dll).", L"There is no MM6-HD in this folder (MM6.exe and ExeMods\\mm6hd.dll are expected)."), MB_ICONWARNING);
        }
        return TRUE;
    case IDC_C_GO:
        cmd_copy();
        return TRUE;
    case IDC_T_BROWSE:
        if (pick_folder(T(L"Wo liegt der Ordner MM6-HD-Texturpaket?", L"Where is the folder with the texture pack?"), NULL, p)) {
            SetDlgItemTextW(h, IDC_T_SRC, p);
            read_texsrc();
            SetDlgItemTextW(h, IDC_T_SRC, g_texsrc);
            if (!is_texpack(g_texsrc)) tell(T(L"In diesem Ordner liegt kein vollständiges Texturpaket (erwartet werden data\\hd.bitmaps.lod, data\\hd.sprites.lod, Scripts und ExeMods\\MMExtension.dll).", L"There is no complete texture pack in this folder (data\\hd.bitmaps.lod, data\\hd.sprites.lod, Scripts and ExeMods\\MMExtension.dll are expected)."), MB_ICONWARNING);
            refresh_light();
        }
        return TRUE;
    case IDC_T_ON: case IDC_T_OFF: case IDC_T_DEL:
        cmd_tex(id);
        return TRUE;
    case IDC_E_SAVE:
        if (need_dir()) { settings_save(); refresh_light(); }
        return TRUE;
    case IDC_E_DEFAULT: settings_defaults(); return TRUE;
    case IDC_E_EDIT1: open_in_editor(L"mm6hd.ini"); return TRUE;
    case IDC_E_EDIT2: open_in_editor(L"MM6.ini"); return TRUE;
    case IDC_L_FILE:
        if (code == CBN_SELCHANGE) refresh_log();
        return TRUE;
    case IDC_L_REFRESH: refresh_log(); status(T(L"Protokoll neu gelesen.", L"Log read again.")); return TRUE;
    case IDC_L_COPY: copy_to_clipboard(GetDlgItem(h, IDC_L_TEXT)); return TRUE;
    case IDC_L_EDIT: {
        int sel = (int)SendDlgItemMessageW(h, IDC_L_FILE, CB_GETCURSEL, 0, 0);
        open_in_editor(log_files[sel < 0 || sel > 2 ? 0 : sel]);
        return TRUE;
    }
    case IDC_D_REPLACE: case IDC_D_RESTORE:
        cmd_dll(id);
        return TRUE;
    case IDC_R_SRC:
        if (code == EN_CHANGE) refresh_setup();
        return TRUE;
    case IDC_R_SRCBROWSE:
        GetDlgItemTextW(h, IDC_R_SRC, q, MAXP);
        if (pick_folder(T(L"Wo liegt das vorhandene Might and Magic VI (der Ordner mit MM6.exe)?", L"Where is the existing Might and Magic VI (the folder with MM6.exe)?"), q, p)) SetDlgItemTextW(h, IDC_R_SRC, p);
        return TRUE;
    case IDC_R_DSTBROWSE:
        if (pick_folder(T(L"Wo soll der neue Spielordner entstehen?", L"Where should the new game folder be created?"), NULL, p)) {
            size_t n = wcslen(p);
            if (n && p[n - 1] == L'\\') p[n - 1] = 0;
            if (_wcsicmp(wcsrchr(p, L'\\') ? wcsrchr(p, L'\\') + 1 : p, L"MM6-HD")) wcsncat(p, L"\\MM6-HD", MAXP - wcslen(p) - 1);
            SetDlgItemTextW(h, IDC_R_DST, p);
        }
        return TRUE;
    case IDC_R_PATCHBROWSE:
        if (!g_auto) {
            OPENFILENAMEW of;
            wchar_t file[MAXP] = L"";
            memset(&of, 0, sizeof of);
            of.lStructSize = sizeof of;
            of.hwndOwner = g_main;
            of.lpstrFilter = T(L"GrayFace MM6 Patch (MM6*Patch*.exe)\0MM6*Patch*.exe\0Alle Programme\0*.exe\0", L"GrayFace MM6 Patch (MM6*Patch*.exe)\0MM6*Patch*.exe\0All programs\0*.exe\0");
            of.lpstrFile = file;
            of.nMaxFile = MAXP;
            of.lpstrTitle = T(L"Heruntergeladene Datei des GrayFace MM6 Patch 2.5.7 wählen", L"Choose the downloaded file of GrayFace MM6 Patch 2.5.7");
            of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&of)) SetDlgItemTextW(h, IDC_R_PATCH, file);
        }
        return TRUE;
    case IDC_R_PATCHWEB:
        if (!g_auto) ShellExecuteW(g_main, L"open", L"https://grayface.github.io/mm/", NULL, NULL, SW_SHOWNORMAL);
        return TRUE;
    case IDC_R_GO:
        cmd_setup();
        return TRUE;
    }
    return FALSE;
}

/* ------------------------------------------------------------------ Hauptfenster */

static void job_done(int rc)
{
    KillTimer(g_main, 1);
    g_busy = 0;
    enable_ui(TRUE);
    if (rc) g_exit_code = 1;
    if (g_job.kind == JOB_COPY && !rc && g_job.link) link_after_job(g_job.dst);
    if (g_job.kind == JOB_COPY && !rc)
        note(T(L"Fertig. Am Ziel wird das Spiel mit MM6.exe gestartet; das Werkzeug liegt dort ebenfalls.", L"Done. At the destination the game is started with MM6.exe; the tool is there as well."));
    if (g_job.kind == JOB_SETUP && !rc) {
        if (g_job.link) link_after_job(g_job.dst);
        note(T(L"Fertig. Das Spiel startet mit MM6.exe im neuen Ordner oder über den Reiter Übersicht. Empfohlen: dort einmal den Selbsttest starten.", L"Done. The game starts with MM6.exe in the new folder or from the tab Overview. Recommended: start the self-test there once."));
    }
    SetDlgItemTextW(g_page[g_job.page], g_job.ctrl, g_res);
    SendDlgItemMessageW(g_page[g_job.page], g_job.ctrl, EM_SETSEL, 0, 0);
    status(rc == 0 ? T(L"Fertig.", L"Done.") : rc == 2 ? T(L"Abgebrochen.", L"Cancelled.") : T(L"Mit Fehlern beendet, siehe Ergebnisfeld.", L"Finished with errors, see the result field."));
    if (g_job.kind == JOB_COPY && !rc && g_dir[0] && same_path(g_job.dst, g_dir)) {
        g_baks_dirty = 1;       /* der Spielordner selbst wurde aktualisiert */
        settings_load();
    } else if (g_job.kind == JOB_COPY && !rc && is_hd_folder(g_job.dst) && !g_stay &&
        ask(T(L"Das Kopieren ist fertig.\n\nSoll das Werkzeug jetzt mit dem neuen Spielordner weiterarbeiten?", L"Copying is finished.\n\nShould the tool continue with the new game folder now?"))) {
        wchar_t keep[12000];
        wcscpy(keep, g_res);
        set_dir(g_job.dst);
        SetDlgItemTextW(g_page[P_COPY], IDC_C_RESULT, keep);
    }
    if (g_job.kind == JOB_SETUP && !rc && is_hd_folder(g_job.dst) && !g_stay &&
        ask(T(L"Das Einrichten ist fertig.\n\nSoll das Werkzeug jetzt mit dem neuen Spielordner weiterarbeiten?", L"Setting up is finished.\n\nShould the tool continue with the new game folder now?"))) {
        wchar_t keep[12000];
        wcscpy(keep, g_res);
        set_dir(g_job.dst);
        SetDlgItemTextW(g_page[P_COPY], IDC_C_SRC, g_job.dst);
        SetDlgItemTextW(g_page[P_SETUP], IDC_R_RESULT, keep);
    }
    refresh_light();
    if (g_cur == P_LOG) refresh_log();
    run_steps();
}

static void pick_game_dir(void)
{
    wchar_t p[MAXP], c[MAXP];
    if (!pick_folder(T(L"Spielordner MM6-HD wählen", L"Choose the game folder MM6-HD"), g_dir, p)) return;
    pjoin(c, p, L"MM6-HD");
    if (!is_hd_folder(p) && is_hd_folder(c)) wcscpy(p, c);
    if (!is_hd_folder(p)) {
        tell(has_game(p) ? T(L"In diesem Ordner liegt ein Might and Magic VI ohne die Erweiterung MM6HD, vermutlich das Original. Das Werkzeug arbeitet nur mit dem Ordner MM6-HD und lässt das Original unangetastet. Eine Kopie mit hoher Auflösung macht daraus der Reiter Einrichten.", L"In this folder there is a Might and Magic VI without the MM6HD add-on, probably the original. The tool only works with the folder MM6-HD and leaves the original untouched. The tab Set up turns it into a high-resolution copy.")
                         : T(L"In diesem Ordner liegt kein MM6-HD (erwartet werden MM6.exe und ExeMods\\mm6hd.dll).", L"There is no MM6-HD in this folder (MM6.exe and ExeMods\\mm6hd.dll are expected)."), MB_ICONWARNING);
        return;
    }
    set_dir(p);
    SetDlgItemTextW(g_page[P_COPY], IDC_C_SRC, p);   /* die Quelle zum Kopieren folgt, bleibt aber aenderbar */
}

static INT_PTR CALLBACK main_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    const wchar_t *names[P_COUNT] = { T(L"Übersicht", L"Overview"), T(L"Kopieren", L"Copy"), T(L"Texturpaket", L"Texture pack"), T(L"Einstellungen", L"Settings"), T(L"Protokoll", L"Log"), T(L"Erweiterung", L"Add-on"), T(L"Einrichten", L"Set up") };
    switch (msg) {
    case WM_INITDIALOG: {
        RECT rc;
        TCITEMW ti;
        HDC dc;
        int dpi;
        g_main = h;
        g_tab = GetDlgItem(h, IDC_TAB);
        SendMessageW(h, WM_SETICON, ICON_BIG, (LPARAM)LoadIconW(g_inst, MAKEINTRESOURCEW(IDI_APP)));
        SendMessageW(h, WM_SETICON, ICON_SMALL, (LPARAM)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        memset(&ti, 0, sizeof ti);
        ti.mask = TCIF_TEXT;
        for (int i = 0; i < P_COUNT; i++) { ti.pszText = (wchar_t *)names[i]; SendMessageW(g_tab, TCM_INSERTITEMW, i, (LPARAM)&ti); }
        GetWindowRect(g_tab, &rc);
        MapWindowPoints(NULL, h, (POINT *)&rc, 2);
        SendMessageW(g_tab, TCM_ADJUSTRECT, FALSE, (LPARAM)&rc);
        for (int i = 0; i < P_COUNT; i++) {
            g_page[i] = CreateDialogParamW(g_inst, MAKEINTRESOURCEW(IDD_P0 + i + (g_en ? LANG_OFFSET : 0)), h, page_proc, i);
            SetWindowPos(g_page[i], HWND_TOP, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_HIDEWINDOW);
            EnableThemeDialogTexture(g_page[i], ETDT_ENABLETAB);
        }
        dc = GetDC(h);
        dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(h, dc);
        g_mono = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas");
        SendDlgItemMessageW(g_page[P_LOG], IDC_L_TEXT, WM_SETFONT, (WPARAM)g_mono, TRUE);
        SendDlgItemMessageW(g_main, IDC_PROGRESS, PBM_SETRANGE32, 0, 1000);
        ShowWindow(GetDlgItem(h, IDC_PROGRESS), SW_HIDE);
        for (int i = 0; i < 3; i++) {
            const wchar_t *lf[] = { T(L"mm6hd.log (Erweiterung MM6HD)", L"mm6hd.log (MM6HD add-on)"), T(L"ErrorLog.txt (Absturzberichte)", L"ErrorLog.txt (crash reports)"), T(L"werkzeug.log (dieses Programm)", L"werkzeug.log (this program)") };
            SendDlgItemMessageW(g_page[P_LOG], IDC_L_FILE, CB_ADDSTRING, 0, (LPARAM)lf[i]);
        }
        SendDlgItemMessageW(g_page[P_LOG], IDC_L_FILE, CB_SETCURSEL, 0, 0);
        CheckDlgButton(g_page[P_COPY], IDC_C_VERIFY, BST_CHECKED);
        CheckDlgButton(g_page[P_COPY], IDC_C_LINK, BST_CHECKED);
        CheckDlgButton(g_page[P_SETUP], IDC_R_LINK, BST_CHECKED);
        SetDlgItemTextW(g_page[P_SETUP], IDC_R_DST, T(L"C:\\Spiele\\MM6-HD", L"C:\\Games\\MM6-HD"));
        SetDlgItemTextW(g_page[P_COPY], IDC_C_DST, T(L"C:\\Spiele\\MM6-HD", L"C:\\Games\\MM6-HD"));
        return TRUE;
    }
    case WM_NOTIFY:
        if (((NMHDR *)lp)->idFrom == IDC_TAB && ((NMHDR *)lp)->code == TCN_SELCHANGE && !g_busy)
            show_page((int)SendMessageW(g_tab, TCM_GETCURSEL, 0, 0));
        return TRUE;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE && !g_busy && g_page[P_COUNT - 1]) refresh_light();
        return FALSE;
    case WM_TIMER:
        if (wp == 1) {
            unsigned long long t, d;
            wchar_t s[300];
            EnterCriticalSection(&g_cs);
            t = g_prog.total; d = g_prog.done; wcscpy(s, g_prog.text);
            LeaveCriticalSection(&g_cs);
            SendDlgItemMessageW(h, IDC_PROGRESS, PBM_SETPOS, t ? (WPARAM)(d * 1000 / t > 1000 ? 1000 : d * 1000 / t) : 0, 0);
            set_text(h, IDC_STATUS, L"%ls", s);
        } else if (wp == 2) {
            KillTimer(h, 2);
            DestroyWindow(h);
        } else if (wp == 4) {
            KillTimer(h, 4);
            if (g_busy) SendMessageW(h, WM_COMMAND, IDC_CANCEL, 0);
        } else if (wp == 5) {
            KillTimer(h, 5);
            write_marker();
        } else if (wp == 3) {
            KillTimer(h, 3);
            g_paused = 0;
            refresh_light();
            run_steps();
        }
        return TRUE;
    case WM_APP_DONE:
        job_done((int)wp);
        return TRUE;
    case WM_APP_AUTO:
        run_steps();
        return TRUE;
    case WM_APP_ASK:   /* Frage aus der laufenden Aufgabe; die Antwort geht als Ergebnis der Nachricht zurueck */
        SetWindowLongPtrW(h, DWLP_MSGRESULT, ask3((const wchar_t *)lp));
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_PICKDIR:
            if (!g_busy) pick_game_dir();
            return TRUE;
        case IDC_LANG:   /* Sprache wechseln: das Werkzeug startet sich in der anderen Sprache neu */
            if (!g_busy && !g_auto) {
                wchar_t par[MAXP + 60];
                fmtw(par, MAXP + 60, g_dir[0] ? L"/sprache %ls /ordner \"%ls\"" : L"/sprache %ls", g_en ? L"de" : L"en", g_dir);
                if ((INT_PTR)ShellExecuteW(NULL, L"open", g_selfexe, par, NULL, SW_SHOWNORMAL) > 32) DestroyWindow(h);
            }
            return TRUE;
        case IDC_CANCEL:
            if (g_busy) { g_cancel = 1; status(T(L"Wird abgebrochen ...", L"Cancelling ...")); }
            return TRUE;
        case IDCANCEL:
            if (g_busy) {
                if (!ask(T(L"Es läuft noch eine Aufgabe. Abbrechen und schließen?", L"A task is still running. Cancel and close?"))) return TRUE;
                g_cancel = 1;
            }
            DestroyWindow(h);
            return TRUE;
        }
        return FALSE;
    case WM_DESTROY:
        PostQuitMessage(0);
        return TRUE;
    }
    return FALSE;
}

/* Schalter (nur fuer automatische Tests gedacht, die Bedienung braucht keinen davon):
 *   /ordner <pfad>      Spielordner vorgeben
 *   /texquelle <pfad>   Ordner mit dem Texturpaket vorgeben
 *   /reiter <n>         Reiter n (0 bis 5) zeigen
 *   /text <id> <text>   Text in ein Feld des gezeigten Reiters schreiben
 *   /haken <id> <0|1>   Kaestchen setzen
 *   /wahl <id> <n>      Eintrag n einer Liste waehlen
 *   /klick <id>         Knopf druecken
 *   /pause <ms>         so lange warten, bevor der naechste Schritt folgt
 *   /abbruch <ms>       nach dieser Zeit auf Abbrechen druecken (fuer die danach gestartete Aufgabe)
 *   /datei <pfad>       Datei fuer den naechsten Dateidialog vorgeben
 *   /sprache <de|en>    Sprache der Oberflaeche vorgeben (sonst: deutsches Windows deutsch, alle anderen englisch)
 *   /auto               Rueckfragen mit Ja beantworten, Meldungen nur ins Protokoll schreiben
 *   /bleib              nach dem Kopieren oder Einrichten nicht in den neuen Spielordner wechseln
 *   /nein               Rueckfragen im Testlauf mit Nein statt mit Ja beantworten (Frage vor dem Ersetzen: Abbrechen)
 *   /ohnesicherung      die Frage vor dem Ersetzen im Testlauf mit "Ohne Sicherung ersetzen" beantworten
 *   /fragezeigen        die Frage vor dem Ersetzen im Testlauf wirklich anzeigen (fuer ein Bildschirmfoto)
 *   /einfachfrage       die Frage vor dem Ersetzen als einfaches Meldungsfenster zeigen (Ja, Nein, Abbrechen)
 *   /ende               nach dem letzten Schritt beenden
 *   /warte <ms>         so lange vor dem Beenden warten (fuer ein Bildschirmfoto)
 *   /marke <datei>      diese Datei anlegen, sobald alle Schritte erledigt sind
 */
int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_TAB_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    wchar_t start[MAXP] = L"", c[MAXP], **argv;
    int argc = 0, first = -1;
    MSG m;
    (void)prev; (void)cmdline;
    g_inst = inst;
    g_en = PRIMARYLANGID(GetUserDefaultUILanguage()) != LANG_GERMAN;   /* deutsches Windows: Deutsch, sonst Englisch */
    InitializeCriticalSection(&g_cs);
    InitCommonControlsEx(&icc);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    GetModuleFileNameW(NULL, g_selfexe, MAXP);
    parent_of(g_self, g_selfexe);
    argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; argv && i < argc; i++) {
        const wchar_t *a = argv[i], *v1 = i + 1 < argc ? argv[i + 1] : L"", *v2 = i + 2 < argc ? argv[i + 2] : L"";
        step_t *s = g_nsteps < 40 ? &g_steps[g_nsteps] : NULL;
        if (!_wcsicmp(a, L"/ordner")) { full_path(start, v1); i++; }
        else if (!_wcsicmp(a, L"/texquelle")) { full_path(g_texsrc, v1); i++; }
        else if (!_wcsicmp(a, L"/datei")) { full_path(g_preset_file, v1); i++; }
        else if (!_wcsicmp(a, L"/marke")) { full_path(g_marker, v1); i++; }
        else if (!_wcsicmp(a, L"/warte")) { g_wait_ms = _wtoi(v1); i++; }
        else if (!_wcsicmp(a, L"/sprache")) { g_en = (v1[0] == L'e' || v1[0] == L'E'); i++; }
        else if (!_wcsicmp(a, L"/auto")) g_auto = 1;
        else if (!_wcsicmp(a, L"/bleib")) g_stay = 1;
        else if (!_wcsicmp(a, L"/nein")) g_auto_no = 1;
        else if (!_wcsicmp(a, L"/ohnesicherung")) g_auto_nobak = 1;
        else if (!_wcsicmp(a, L"/fragezeigen")) g_show_ask = 1;
        else if (!_wcsicmp(a, L"/einfachfrage")) g_plain_ask = 1;
        else if (!_wcsicmp(a, L"/ende")) g_quit_when_idle = 1;
        else if (!s) continue;
        else if (!_wcsicmp(a, L"/reiter")) { s->type = 'r'; s->id = _wtoi(v1); if (!g_nsteps) first = s->id; g_nsteps++; i++; }
        else if (!_wcsicmp(a, L"/klick")) { s->type = 'k'; s->id = _wtoi(v1); g_nsteps++; i++; }
        else if (!_wcsicmp(a, L"/pause")) { s->type = 'p'; s->id = _wtoi(v1); g_nsteps++; i++; }
        else if (!_wcsicmp(a, L"/abbruch")) { s->type = 'a'; s->id = _wtoi(v1); g_nsteps++; i++; }
        else if (!_wcsicmp(a, L"/text")) { s->type = 't'; s->id = _wtoi(v1); lstrcpynW(s->text, v2, MAXP); g_nsteps++; i += 2; }
        else if (!_wcsicmp(a, L"/haken")) { s->type = 'h'; s->id = _wtoi(v1); lstrcpynW(s->text, v2, MAXP); g_nsteps++; i += 2; }
        else if (!_wcsicmp(a, L"/wahl")) { s->type = 'w'; s->id = _wtoi(v1); lstrcpynW(s->text, v2, MAXP); g_nsteps++; i += 2; }
    }

    if (!CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_MAIN + (g_en ? LANG_OFFSET : 0)), NULL, main_proc, 0)) return 1;
    if (!start[0]) {   /* ohne Vorgabe: der Ordner, in dem das Werkzeug liegt, oder ein Unterordner MM6-HD */
        pjoin(c, g_self, L"MM6-HD");
        if (is_hd_folder(g_self)) wcscpy(start, g_self);
        else if (is_hd_folder(c)) wcscpy(start, c);
    }
    set_dir(is_hd_folder(start) ? start : L"");
    SetDlgItemTextW(g_page[P_COPY], IDC_C_SRC, g_dir);   /* Vorgabe fuer die Quelle: der Spielordner */
    if (start[0] && !is_hd_folder(start)) status(T(L"Der vorgegebene Ordner ist kein MM6-HD.", L"The given folder is not an MM6-HD."));
    else if (!g_dir[0]) status(T(L"Bitte oben den Spielordner MM6-HD wählen.", L"Please choose the game folder MM6-HD at the top."));
    else status(T(L"Bereit.", L"Ready."));
    {   /* Vorschlag fuer das vorhandene Spiel: eine GOG-Installation, wenn es eine gibt */
        wchar_t gog[MAXP];
        if (find_gog(gog)) SetDlgItemTextW(g_page[P_SETUP], IDC_R_SRC, gog);
        refresh_setup();
    }
    if (first < 0 && !g_dir[0] && addon_present()) {   /* aus dem Paket gestartet: gleich zum Einrichten */
        first = P_SETUP;
        status(T(L"Bitte den Reiter Einrichten benutzen.", L"Please use the tab Set up."));
    }
    show_page(first >= 0 && first < P_COUNT ? first : 0);
    ShowWindow(g_main, show == SW_HIDE ? SW_SHOWNORMAL : show);
    PostMessageW(g_main, WM_APP_AUTO, 0, 0);

    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (!IsDialogMessageW(g_main, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    if (g_mono) DeleteObject(g_mono);
    CoUninitialize();
    return g_exit_code;
}

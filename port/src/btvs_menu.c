/* btvs_menu - the PC entries in the game's own menus (Menu area).
 *
 * The game's front end (docs/menu.md) is GUI::TManager showing one GUI::TMenu
 * at a time; a menu is a list of controls read from interfc\buffy.mbf, and
 * its lines are GUI::TTextButton controls. Nothing here draws: every PC line
 * is a real TTextButton made by the game's own constructor, with the fonts of
 * the lines beside it, added to the menu's own control list. The game then
 * draws it, highlights it, moves the selection over it and plays its sounds
 * exactly as for its own lines.
 *
 *   Main menu     Exit
 *   Options       Graphics, PC Audio, PC Controls, Memory, Report a Problem
 *   Pause menu    Report a Problem (opens Options on that page)
 *
 * A PC page is the Options menu itself with its lines swapped: the game's
 * lines are hidden (state 3) and a pool of our lines is shown, relabelled for
 * the page. Left / Right change a value, A steps it forward (or presses the
 * line), B goes back to the Options list.
 *
 * The menu classes are hooked where the game calls them through their
 * vtables: recomp_lookup_manual() asks btvs_menu_lookup() first, so no
 * regeneration of the translated code is needed.
 *
 * Pages only write settings (btvs_settings.h); the owning area applies them
 * from its change callback.
 */
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

#include "recomp_types.h"
#include "btvs.h"
#include "btvs_log.h"
#include "btvs_ports.h"

/* ── other areas (each falls back to a stand-in here until its owner's
 *    definition is linked; the prototypes are the owners') ─────────────── */

void btvs_log(const char *area, const char *fmt, ...);
void btvs_trail(const char *event, const char *fmt, ...);
void btvs_report_prepare(void);
int  btvs_report_create(const char *player_text);
const char *btvs_report_last_path(void);
int  btvs_input_action_count(void);
const char *btvs_input_action_label(int action);
const char *btvs_input_binding_text(int action, int slot, char *buf, int size);
void btvs_input_capture_begin(int action, int slot);
int  btvs_input_capture_state(void);
void btvs_input_capture_cancel(void);
void btvs_input_binding_clear(int action, int slot);
void btvs_input_bindings_reset(void);

void btvs_menu_no_log(const char *area, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "[%s] ", area);
    va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
    fputc('\n', stderr);
}
void btvs_menu_no_trail(const char *event, const char *fmt, ...) { (void)event; (void)fmt; }
void btvs_menu_no_report_prepare(void) {}
int  btvs_menu_no_report_create(const char *t) { (void)t; return 0; }
const char *btvs_menu_no_report_last_path(void) { return ""; }
int  btvs_menu_no_action_count(void) { return 0; }
const char *btvs_menu_no_action_label(int a) { (void)a; return ""; }
const char *btvs_menu_no_binding_text(int a, int s, char *buf, int size)
{ (void)a; (void)s; if (size > 0) buf[0] = '\0'; return buf; }
void btvs_menu_no_capture_begin(int a, int s) { (void)a; (void)s; }
int  btvs_menu_no_capture_state(void) { return -1; }
void btvs_menu_no_void(void) {}
void btvs_menu_no_binding_clear(int a, int s) { (void)a; (void)s; }
int  btvs_menu_no_gpu_info(struct btvs_gpu_info *o) { (void)o; return 0; }
void btvs_menu_no_quit(void) { btvs_settings_save(); exit(0); }

#pragma comment(linker, "/alternatename:btvs_log=btvs_menu_no_log")
#pragma comment(linker, "/alternatename:btvs_trail=btvs_menu_no_trail")
#pragma comment(linker, "/alternatename:btvs_report_prepare=btvs_menu_no_report_prepare")
#pragma comment(linker, "/alternatename:btvs_report_create=btvs_menu_no_report_create")
#pragma comment(linker, "/alternatename:btvs_report_last_path=btvs_menu_no_report_last_path")
#pragma comment(linker, "/alternatename:btvs_input_action_count=btvs_menu_no_action_count")
#pragma comment(linker, "/alternatename:btvs_input_action_label=btvs_menu_no_action_label")
#pragma comment(linker, "/alternatename:btvs_input_binding_text=btvs_menu_no_binding_text")
#pragma comment(linker, "/alternatename:btvs_input_capture_begin=btvs_menu_no_capture_begin")
#pragma comment(linker, "/alternatename:btvs_input_capture_state=btvs_menu_no_capture_state")
#pragma comment(linker, "/alternatename:btvs_input_capture_cancel=btvs_menu_no_void")
#pragma comment(linker, "/alternatename:btvs_input_binding_clear=btvs_menu_no_binding_clear")
#pragma comment(linker, "/alternatename:btvs_input_bindings_reset=btvs_menu_no_void")
#pragma comment(linker, "/alternatename:btvs_gpu_info=btvs_menu_no_gpu_info")
#pragma comment(linker, "/alternatename:btvs_quit=btvs_menu_no_quit")
#pragma comment(lib, "shell32.lib")

/* ── the game (guest addresses, XDK 4432 retail; names from final.map) ──── */

void GUI_TMenuOptions_OnLoad_00223230(void);
void GUI_TMenuOptions_OnMessage_002232E0(void);
void GUI_TMenuOptions_OnCommand_002233F0(void);
void GUI_TMenuMain_OnLoad_00222470(void);
void GUI_TMenuMain_OnMessage_002226B0(void);
void GUI_TMenuPause_OnLoad_00223760(void);
void GUI_TMenuPause_OnMessage_00223A60(void);
void GUI_TBuffyMenu_OnUpdate_00219480(void);
void GUI_TMenuNameSession_OnUpdate_00222F00(void);
void GUI_TMenuPause_OnUpdate_00223D70(void);
void GUI_TBuffyMenu_OnBuffyCommand_00218C20(void);
void GUI_TBuffyManager_DrawString_00218410(void);
void GUI_TCanvas_GotoControl_001EA460(void);
void GUI_TTextButton_SetText_001EE0A0(void);          /* SetText(char *) */
void GUI_UTControl_TLinkList_Add_001EB360(void);
void DefaultTTextButtonConstructor_001EE2A0(void);    /* (TControl **out, TControl *parent, ulong flags) */
void Z_YAPAXI_op2_002BC1A0(void);                     /* operator new(size) */

#define VA_OPTIONS_ONLOAD     0x00223230u
#define VA_OPTIONS_ONMESSAGE  0x002232E0u
#define VA_OPTIONS_ONCOMMAND  0x002233F0u
#define VA_MAIN_ONLOAD        0x00222470u
#define VA_MAIN_ONMESSAGE     0x002226B0u
#define VA_PAUSE_ONLOAD       0x00223760u
#define VA_PAUSE_ONMESSAGE    0x00223A60u
#define VA_DRAWSTRING         0x00218410u   /* GUI::TBuffyManager::DrawString */
#define VA_BUFFYMENU_ONUPDATE 0x00219480u
#define VA_NAMESESSION_ONUPDATE 0x00222F00u
#define VA_PAUSE_ONUPDATE     0x00223D70u

#define G_MANAGER        0x007E6BD0u    /* GUI::g_lpManager */
#define G_FADE_MODE      0x007F041Cu    /* TBuffyMenu::s_fadeMode: commands are ignored while it is set */
#define VT_TEXTBUTTON    0x00663C74u    /* GUI::TTextButton vtable */

/* TControl */
#define C_PARENT   0x04
#define C_X        0x08
#define C_Y        0x0C
#define C_W        0x10
#define C_H        0x14
#define C_STATE    0x18     /* 0 normal, 1 selected, 2 disabled, 3 hidden */
#define C_ID       0x1C
#define C_FLAGS    0x20     /* 4: the selection skips it */
/* TTextButton */
#define B_HALIGN   0x28
#define B_TEXT     0x34
#define B_FONT     0x38     /* the font drawn with: B_FONT_OFF or B_FONT_ON */
#define B_FONT_OFF 0x3C
#define B_FONT_ON  0x40
/* TMenu (TCanvas) */
#define M_LIST     0x2C     /* TLinkList<TControl>: +4 head; node: +0 control, +4 next */
#define M_HEAD     0x30
#define M_SELECTED 0x3C     /* node */
#define M_LOADED   0x48
/* vtable slots */
#define V_MENU_SOUNDS   0x98    /* TBuffyMenu::OnCommandSounds(COMMAND) */
#define V_MENU_FOCUSSND 0x9C    /* TBuffyMenu::PlayFocusedSound() */
#define V_MGR_SETMENU   0x38    /* TManager::SetMenu(id, bool rememberAsBack) */

enum { CMD_LEFT = 0x23, CMD_RIGHT = 0x24, CMD_UP = 0x25, CMD_DOWN = 0x26,
       CMD_SELECT = 0x27, CMD_DELETE = 0x28 /* the Y button */, CMD_BACK = 0x29 };
enum { MSG_FOCUS = 2, MSG_PRESSED = 5 };
enum { MENU_MAIN = 1, MENU_OPTIONS = 4, MENU_PAUSE = 9 };

/* the game's own control ids we copy the look of */
#define ID_MAIN_STARTGAME      1
#define ID_OPTIONS_CONTROLLER  41
#define ID_PAUSE_RESUME        85
#define ID_PAUSE_OPTIONS       86
#define ID_PAUSE_QUIT          87

/* our control ids (the game's stop at 215) */
#define ID_EXIT         0x7001
#define ID_CREDIT       0x7003
#define ID_PAUSE_REPORT 0x7002
#define ID_ENTRY0       0x7010      /* Options list: + page */
#define ID_HEADING      0x70FF
#define ID_ROW0         0x7100
#define NROWS           9

/* ── calling the game ────────────────────────────────────────────────── */

static uint32_t gcall(recomp_func_t f, uint32_t self, int n, ...)
{
    uint32_t args[8], esp0 = g_esp;
    va_list ap;
    int i;
    if (!f) return 0;
    va_start(ap, n);
    for (i = 0; i < n && i < 8; i++) args[i] = va_arg(ap, uint32_t);
    va_end(ap);
    for (i = n - 1; i >= 0; i--) { g_esp -= 4; MEM32(g_esp) = args[i]; }
    g_esp -= 4; MEM32(g_esp) = 0;       /* return address */
    g_ecx = self;
    f();
    g_esp = esp0;                       /* cdecl or callee-cleaned alike */
    return g_eax;
}

static recomp_func_t resolve(uint32_t va)
{
    recomp_func_t f = recomp_lookup_manual(va);
    if (!f) f = recomp_lookup(va);
    return f;
}
#define VFUNC(obj, slot) resolve(MEM32(MEM32(obj) + (slot)))

static uint32_t galloc(uint32_t size)
{
    return gcall(Z_YAPAXI_op2_002BC1A0, 0, 1, size);
}

/* ── state ───────────────────────────────────────────────────────────── */

enum { PG_NONE, PG_GRAPHICS, PG_AUDIO, PG_CONTROLS, PG_MEMORY, PG_REPORT,
       PG_BINDINGS, PG_REPORT_DONE, PG_COUNT };

static const char *const k_page_name[PG_COUNT] = {
    "options", "pc_graphics", "pc_audio", "pc_controls", "pc_memory", "pc_report",
    "pc_bindings", "pc_report_done" };
static const char *const k_page_title[PG_COUNT] = {
    "", "Graphics", "PC Audio", "PC Controls", "Memory", "Report a Problem",
    "Key Bindings", "Report a Problem" };

/* A line of a page. item < 0: not selectable. small: the game's small text
 * font (what it uses for descriptions); otherwise its menu font. */
typedef struct { char text[128]; int item, small; } row_t;

static uint32_t s_options;          /* the TMenuOptions the pool lives in */
static int      s_page;
static int      s_pending_page;     /* page to open when Options loads (from the pause menu) */
static row_t    s_row[NROWS];
static int      s_nrows;
static char     s_shown[NROWS + 1][128];    /* what each pool line says now */
static uint32_t s_saved_id[32], s_saved_state[32];
static int      s_nsaved;
static uint32_t s_scratch;          /* guest buffer for strings and out-pointers */
static DWORD    s_next_refresh;
static uint32_t s_font_menu, s_font_menu_on, s_font_text, s_font_text_on;   /* font resources */

/* bindings page */
static int s_bind_top, s_bind_slot, s_bind_capture = -1;
/* report page */
static int  s_rep_cat, s_rep_edit, s_rep_char;
static char s_rep_text[96];
static const char k_charset[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,!?-'";
/* Reports are made on a helper thread: the maker waits for a frame to be
 * shown (the screenshot) and looks at the game thread, so it must not run
 * on the game thread, where the menus do. */
static volatile LONG s_rep_busy;
static int s_rep_was_busy;
/* Sending it (btvs_ports.c): only after the player chose Send Report. */
enum { SEND_NO, SEND_BUSY, SEND_OK, SEND_FAILED };
static volatile LONG s_send;
static LONG s_send_shown;
static char s_send_err[300];
typedef struct { int send, cat; char text[96]; } send_t;    /* what Try Again sends once more */
static send_t s_send_last;
#define NCAT      7
#define CAT_IDEA  6
static const char *const k_category[NCAT] = {
    "Crash or freeze", "Graphics", "Sound", "Controls", "Stuck in the game", "Something else", "Suggestion" };

/* Sends the newest saved report, or an idea. Reads files only, never the game's memory. */
static DWORD WINAPI send_thread(LPVOID arg)
{
    send_t *j = (send_t *)arg;
    btvs_ports_report r;
    WCHAR game[MAX_PATH], folder[MAX_PATH];
    char title[64], err[300] = "";
    const char *dir = btvs_report_last_path();
    int ok;
    memset(&r, 0, sizeof r);
    MultiByteToWideChar(CP_ACP, 0, btvs_exe_dir(), -1, game, MAX_PATH);
    MultiByteToWideChar(CP_ACP, 0, dir, -1, folder, MAX_PATH);
    r.app = "game";
    r.version = BTVS_VERSION;
    r.suggestion = j->cat == CAT_IDEA;
    r.what = j->text;
    if (r.suggestion) {
        strncpy_s(title, sizeof title, j->text, _TRUNCATE);
        r.problem = title;
    } else {
        r.problem = k_category[j->cat];
        r.folder = dir[0] ? folder : NULL;
        r.own_picture = 1;
    }
    ok = btvs_ports_send(game, &r, err, sizeof err);
    strcpy_s(s_send_err, sizeof s_send_err, err);
    btvs_log("report", ok ? "sent to the developer%s%s" : "not sent%s%s", err[0] ? ": " : "", err);
    InterlockedExchange(&s_send, ok ? SEND_OK : SEND_FAILED);
    free(j);
    return 0;
}

static void send_start(const send_t *what)
{
    send_t *j = (send_t *)malloc(sizeof *j);
    HANDLE h;
    if (!j) { InterlockedExchange(&s_send, SEND_FAILED); return; }
    *j = *what;
    h = CreateThread(NULL, 0, send_thread, j, 0, NULL);
    if (h) CloseHandle(h);
    else { free(j); InterlockedExchange(&s_send, SEND_FAILED); }
}

static DWORD WINAPI report_thread(LPVOID text)
{
    int made = 1;
    if (text) { made = btvs_report_create((const char *)text); free(text); }
    else      btvs_report_prepare();
    if (text && s_send == SEND_BUSY) {      /* (the page set it: Send Report) */
        if (made) send_start(&s_send_last);
        else {
            strcpy_s(s_send_err, sizeof s_send_err, "The report could not be made.");
            InterlockedExchange(&s_send, SEND_FAILED);
        }
    }
    InterlockedExchange(&s_rep_busy, 0);
    return 0;
}

static void report_start(const char *text)     /* NULL: only the picture, for a report to come */
{
    HANDLE h;
    char *copy = text ? _strdup(text) : NULL;
    if (InterlockedExchange(&s_rep_busy, 1)) { free(copy); return; }
    h = CreateThread(NULL, 0, report_thread, copy, 0, NULL);
    if (h) CloseHandle(h);
    else { free(copy); InterlockedExchange(&s_rep_busy, 0); }
}

static void pc_wording(void);

/* ── controls ────────────────────────────────────────────────────────── */

static uint32_t find_control(uint32_t menu, uint32_t id)
{
    uint32_t node = MEM32(menu + M_HEAD);
    int guard = 0;
    for (; node && guard < 512; node = MEM32(node + 4), guard++) {
        uint32_t c = MEM32(node);
        if (c && MEM32(c + C_ID) == id) return c;
    }
    return 0;
}

/* A font the menu file names by number (resource type 2), or 0. */
static uint32_t font_resource(uint32_t handle)
{
    uint32_t mgr = MEM32(G_MANAGER);
    if (!mgr || handle == 0 || handle > MEM32(mgr + 2 * 4 + 0x2C)) return 0;
    return MEM32(MEM32(mgr + 2 * 4 + 0x20) + handle * 4 - 4);
}

static void set_text(uint32_t btn, const char *text)
{
    size_t n = strlen(text);
    if (!s_scratch) s_scratch = galloc(512);
    if (!s_scratch || !btn) return;
    if (n > 255) n = 255;
    memcpy((void *)XBOX_PTR(s_scratch + 16), text, n);
    MEM8(s_scratch + 16 + (uint32_t)n) = 0;
    gcall(GUI_TTextButton_SetText_001EE0A0, btn, 1, s_scratch + 16);
}

/* A new line in `menu`, looking like `like` (one of the menu's own lines). */
static uint32_t add_button(uint32_t menu, uint32_t like, uint32_t id, int x, int y, int w, int h,
                           uint32_t font_off, uint32_t font_on, const char *text)
{
    uint32_t btn;
    if (!s_scratch) s_scratch = galloc(512);
    if (!s_scratch) return 0;
    MEM32(s_scratch) = 0;
    gcall(DefaultTTextButtonConstructor_001EE2A0, 0, 3, s_scratch, menu, 0u);
    btn = MEM32(s_scratch);
    if (!btn) return 0;
    if (!font_off) font_off = like ? MEM32(like + B_FONT_OFF) : 0;
    if (!font_on)  font_on  = like ? MEM32(like + B_FONT_ON) : font_off;
    MEM32(btn + C_ID) = id;
    MEM32(btn + C_X) = (uint32_t)x;  MEM32(btn + C_Y) = (uint32_t)y;
    MEM32(btn + C_W) = (uint32_t)w;  MEM32(btn + C_H) = (uint32_t)h;
    MEM32(btn + B_HALIGN) = 0;
    MEM32(btn + B_FONT_OFF) = font_off;
    MEM32(btn + B_FONT_ON) = font_on;
    MEM32(btn + B_FONT) = font_off;
    set_text(btn, text);
    gcall(GUI_UTControl_TLinkList_Add_001EB360, menu + M_LIST, 1, btn);
    return btn;
}

static void show(uint32_t btn, int visible, int selectable)
{
    if (!btn) return;
    if (!visible) {
        MEM32(btn + C_STATE) = 3;
    } else if (MEM32(btn + C_STATE) == 3) {
        MEM32(btn + C_STATE) = 0;
        MEM32(btn + B_FONT) = MEM32(btn + B_FONT_OFF);
    }
    if (selectable) MEM32(btn + C_FLAGS) &= ~4u;
    else            MEM32(btn + C_FLAGS) |= 4u;
}

static uint32_t selected_id(uint32_t menu)
{
    uint32_t node = MEM32(menu + M_SELECTED);
    uint32_t c = node ? MEM32(node) : 0;
    return c ? MEM32(c + C_ID) : 0;
}

static void go_to(uint32_t menu, uint32_t id)
{
    gcall(GUI_TCanvas_GotoControl_001EA460, menu, 1, id);
}

/* ── settings tables ─────────────────────────────────────────────────── */

static const struct { int w, h; } k_res[] = {
    { 0, 0 }, { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 960 }, { 1600, 1200 },
    { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 } };
#define NRES ((int)(sizeof k_res / sizeof k_res[0]))
static const int k_fps[] = { 30, 60, 90, 120, 144, 165, 240, 0 };
#define NFPS ((int)(sizeof k_fps / sizeof k_fps[0]))
static const char *const k_mode[] = { "Windowed", "Borderless", "Fullscreen" };
static const char *const k_wide[] = { "Original 4:3", "Widescreen", "Stretched" };
static const char *const k_overlay[] = { "Off", "FPS", "Debug" };

static int wrap(int v, int n) { return ((v % n) + n) % n; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int res_index(void)
{
    int w = btvs_setting_int("display", "width", 0), h = btvs_setting_int("display", "height", 0), i;
    for (i = 0; i < NRES; i++)
        if (k_res[i].w == w && k_res[i].h == h) return i;
    return -1;
}

static int fps_index(void)
{
    int f = btvs_setting_int("display", "fps_limit", 60), i;
    for (i = 0; i < NFPS; i++)
        if (k_fps[i] == f) return i;
    return 1;
}

static void cycle(const char *sec, const char *key, int def, int n, int dir)
{
    btvs_setting_set_int(sec, key, wrap(btvs_setting_int(sec, key, def) + dir, n));
}

static void slide(const char *sec, const char *key, int def, int lo, int hi, int step, int dir)
{
    btvs_setting_set_int(sec, key, clampi(btvs_setting_int(sec, key, def) + dir * step, lo, hi));
}

static const char *onoff(const char *sec, const char *key, int def)
{
    return btvs_setting_int(sec, key, def) ? "On" : "Off";
}

/* ── pages ───────────────────────────────────────────────────────────── */

static void rowf(int item, const char *fmt, ...)
{
    va_list ap;
    if (s_nrows >= NROWS) return;
    va_start(ap, fmt);
    vsnprintf(s_row[s_nrows].text, sizeof s_row[0].text, fmt, ap);
    va_end(ap);
    s_row[s_nrows].small = 0;
    s_row[s_nrows++].item = item;
}

/* A line of description, in the small text font. */
static void notef(const char *fmt, ...)
{
    va_list ap;
    if (s_nrows >= NROWS) return;
    va_start(ap, fmt);
    vsnprintf(s_row[s_nrows].text, sizeof s_row[0].text, fmt, ap);
    va_end(ap);
    s_row[s_nrows].small = 1;
    s_row[s_nrows++].item = -1;
}

static void mb(char *out, size_t n, uint64_t bytes)
{
    double gb = (double)bytes / (double)(1ull << 30);
    if (gb >= 10.0)     snprintf(out, n, "%.0f GB", gb);
    else if (gb >= 1.0) snprintf(out, n, "%.1f GB", gb);
    else                       snprintf(out, n, "%u MB", (unsigned)(bytes >> 20));
}

static void build_memory(void)
{
    MEMORYSTATUSEX ms;
    PROCESS_MEMORY_COUNTERS_EX pm;
    char a[32], b[32];
    uint64_t ram_total = 0, ram_used = 0, proc = 0, vram_total = 0, vram_used = 0, vram_game = 0;

    memset(&ms, 0, sizeof ms); ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms)) { ram_total = ms.ullTotalPhys; ram_used = ms.ullTotalPhys - ms.ullAvailPhys; }
    memset(&pm, 0, sizeof pm); pm.cb = sizeof pm;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pm, sizeof pm))
        proc = pm.WorkingSetSize;
    {
        struct btvs_gpu_info g;
        memset(&g, 0, sizeof g);
        btvs_gpu_info(&g);
        vram_total = g.vram_total; vram_game = g.vram_used_by_game;
    }
#ifdef BTVS_HAVE_MEM_STATS      /* Logs: struct btvs_mem / btvs_mem_stats() in btvs.h */
    {
        struct btvs_mem m;
        memset(&m, 0, sizeof m);
        btvs_mem_stats(&m);
        if (m.ram_total) { ram_total = m.ram_total; ram_used = m.ram_total - m.ram_available; }
        if (m.proc_working_set) proc = m.proc_working_set;
        if (m.vram_total) { vram_total = m.vram_total; vram_used = m.vram_used_system; vram_game = m.vram_used; }
        mb(a, sizeof a, ram_used); mb(b, sizeof b, ram_total);
        rowf(-1, "PC Memory: %s of %s", a, b);
        mb(a, sizeof a, proc);
        rowf(-1, "Game's PC Memory: %s", a);
        if (vram_total) {
            mb(a, sizeof a, vram_used); mb(b, sizeof b, vram_total);
            if (vram_used) rowf(-1, "Video Memory: %s of %s", a, b);
            else           rowf(-1, "Video Memory: %s", b);
            mb(a, sizeof a, vram_game);
            rowf(-1, "Game's Video Memory: %s", a);
        } else {
            rowf(-1, "Video Memory: Not Known");
        }
        if (m.game_heap_valid) {
            mb(a, sizeof a, m.game_heap_used); mb(b, sizeof b, m.guest_ram_total);
            rowf(-1, "Game Heap: %s of %s", a, b);
            mb(a, sizeof a, m.game_heap_peak);
            rowf(-1, "Heap Peak: %s, %u Blocks", a, (unsigned)m.game_heap_allocs);
        } else {
            rowf(-1, "Game Heap: Not Known");
        }
    }
#else
    mb(a, sizeof a, ram_used); mb(b, sizeof b, ram_total);
    rowf(-1, "PC Memory: %s of %s", a, b);
    mb(a, sizeof a, proc);
    rowf(-1, "Game's PC Memory: %s", a);
    if (vram_total) {
        mb(b, sizeof b, vram_total); mb(a, sizeof a, vram_game);
        rowf(-1, "Video Memory: %s", b);
        rowf(-1, "Game's Video Memory: %s", a);
    } else {
        rowf(-1, "Video Memory: Not Known");
    }
    (void)vram_used;
    rowf(-1, "Game Heap: Not Known");
#endif
    rowf(0, "Back");
}

#define BIND_VIS 7      /* actions on screen at once (below one line of description) */

static void build_bindings(void)
{
    static const char *const k_slot[3] = { "Keyboard 1", "Keyboard 2", "Controller" };
    int n = btvs_input_action_count(), i;
    if (n <= 0) {
        rowf(-1, "No Bindings");
        rowf(1000, "Back");
        return;
    }
    s_bind_slot = wrap(s_bind_slot, 3);
    s_bind_top = clampi(s_bind_top, 0, n > BIND_VIS ? n - BIND_VIS : 0);
    notef("%s  -  Left/Right: other bindings   A: change   Y: clear", k_slot[s_bind_slot]);
    for (i = s_bind_top; i < n && i < s_bind_top + BIND_VIS; i++) {
        char raw[40];
        if (s_bind_capture == i) {
            rowf(i, "%s: Press a Key...", btvs_input_action_label(i));
            continue;
        }
        btvs_input_binding_text(i, s_bind_slot, raw, sizeof raw);
        rowf(i, "%s: %s", btvs_input_action_label(i), raw[0] ? raw : "-");
    }
}

/* The folder a report went to, as the player would say it: "reports\<name>". */
static const char *report_short(const char *path)
{
    const char *p = path + strlen(path), *cut = path;
    int seps = 0;
    while (p > path) {
        p--;
        if ((*p == '\\' || *p == '/') && ++seps == 2) { cut = p + 1; break; }
    }
    return cut;
}

/* A sentence of any length as lines that fit the page. */
static void note_long(const char *s)
{
    int lines = 0;
    while (*s && lines++ < 3) {
        size_t n = strlen(s), k;
        if (n > 60) {
            for (k = 60; k > 20 && s[k] != ' '; k--) ;
            n = k > 20 ? k : 60;
        }
        notef("%.*s", (int)n, s);
        s += n;
        while (*s == ' ') s++;
    }
}

static void build_rows(void)
{
    int i;
    s_nrows = 0;
    switch (s_page) {
    case PG_GRAPHICS:
        rowf(0, "Display Mode: %s", k_mode[wrap(btvs_setting_int("display", "mode", 1), 3)]);
        i = res_index();
        if (i == 0)      rowf(1, "Resolution: Desktop");
        else             rowf(1, "Resolution: %d x %d", btvs_setting_int("display", "width", 0),
                              btvs_setting_int("display", "height", 0));
        rowf(2, "VSync: %s", onoff("display", "vsync", 1));
        i = k_fps[fps_index()];
        if (i) rowf(3, "FPS Limit: %d", i); else rowf(3, "FPS Limit: Uncapped");
        rowf(4, "Picture: %s", k_wide[wrap(btvs_setting_int("display", "widescreen", 0), 3)]);
        rowf(5, "Overlay: %s", k_overlay[wrap(btvs_setting_int("display", "show_fps", 0), 3)]);
        rowf(6, "Menu Shadow: %s", btvs_setting_int("menu", "highlight_shadow", 0) ? "Original" : "Off");
        break;
    case PG_AUDIO:
        rowf(0, "Master Volume: %d", btvs_setting_int("audio", "master", 100));
        rowf(1, "Music: %d", btvs_setting_int("audio", "music", 100));
        rowf(2, "Effects: %d", btvs_setting_int("audio", "effects", 100));
        rowf(3, "Speech: %d", btvs_setting_int("audio", "speech", 100));
        break;
    case PG_CONTROLS:
        rowf(0, "Sensitivity: %d", btvs_setting_int("controls", "sensitivity", 5));
        rowf(1, "Invert Look: %s", onoff("controls", "invert_y", 0));
        rowf(2, "Rumble: %s", onoff("controls", "rumble", 1));
        rowf(3, "Key Bindings");
        rowf(4, "Reset Bindings");
        break;
    case PG_BINDINGS:
        build_bindings();
        break;
    case PG_MEMORY:
        build_memory();
        break;
    case PG_REPORT: {
        /* the menu font is wide: the end of a long text is what is shown */
        size_t n = strlen(s_rep_text);
        const char *tail = n > 16 ? s_rep_text + n - 14 : s_rep_text;
        rowf(0, "Problem: %s", k_category[wrap(s_rep_cat, NCAT)]);
        if (s_rep_edit)       rowf(1, "Details: %s%s[%c]", n > 16 ? ".." : "", tail, k_charset[s_rep_char]);
        else if (n)           rowf(1, "Details: %s%s", n > 16 ? ".." : "", tail);
        else                  rowf(1, "Details: None");
        rowf(2, s_rep_cat == CAT_IDEA ? "Send Suggestion" : "Send Report");
        if (s_rep_cat != CAT_IDEA) rowf(3, "Save Only");
        notef(s_rep_edit ? "Left/Right: letter   A: add   Y: delete   B: done"
                         : "A on Details to write with the controller, or type on the keyboard.");
        if (s_rep_cat == CAT_IDEA) {
            notef("Send: only these words go to the developer. In English, please.");
        } else {
            /* (the third line has to end before the button pictures, 40 letters) */
            notef("Send: your words, the logs, settings, buttons pressed, a picture.");
            notef("No names or saved games. In English.");
        }
        break;
    }
    case PG_REPORT_DONE: {
        const char *p = btvs_report_last_path();
        LONG sent = s_send;
        int idea = s_send_last.cat == CAT_IDEA;
        if (s_rep_busy) {
            rowf(-1, "Saving Report...");
        } else if (sent == SEND_BUSY) {
            rowf(-1, "Sending...");
            notef("You can go back and play on while it is sent.");
        } else if (sent == SEND_OK) {
            rowf(-1, idea ? "Suggestion Sent" : "Report Sent");
            notef("Thank you. The launcher shows the answer: Report / suggest.");
            if (s_send_err[0]) note_long(s_send_err);
        } else if (sent == SEND_FAILED) {
            rowf(-1, "Not Sent");
            note_long(s_send_err[0] ? s_send_err : "It could not be sent.");
            if (!idea && p && p[0]) notef("It is saved in the game's folder:  %.50s", report_short(p));
            rowf(2, "Try Again");
        } else if (p && p[0]) {
            rowf(-1, "Report Saved");
            notef("In the game's folder:  %.60s", report_short(p));
            notef("Nothing was sent.");
            rowf(2, "Send Report");
            rowf(1, "Open Folder");
        } else {
            rowf(-1, "Report Not Saved");
        }
        rowf(0, "Back");
        break;
    }
    default:
        break;
    }
}

/* Where a page's lines go (640x480): the heading where the game's own
 * Options list starts, lines in the menu font 38 apart, description lines 24. */
#define PAGE_X        121
#define PAGE_HEAD_Y   70
#define PAGE_ROWS_Y   112
#define PAGE_STEP     38
#define PAGE_STEP_TXT 27

/* Put the page's lines on screen (only the ones whose text changed). */
static void refresh(void)
{
    uint32_t menu = s_options, b;
    int i, y = PAGE_ROWS_Y;
    if (!menu || s_page == PG_NONE) return;
    build_rows();
    b = find_control(menu, ID_HEADING);
    if (b && strcmp(s_shown[NROWS], k_page_title[s_page]) != 0) {
        strcpy(s_shown[NROWS], k_page_title[s_page]);
        set_text(b, k_page_title[s_page]);
    }
    show(b, 1, 0);
    for (i = 0; i < NROWS; i++) {
        b = find_control(menu, ID_ROW0 + (uint32_t)i);
        if (!b) continue;
        if (i < s_nrows) {
            uint32_t off = s_row[i].small ? s_font_text : s_font_menu;
            uint32_t on  = s_row[i].small ? s_font_text_on : s_font_menu_on;
            if (strcmp(s_shown[i], s_row[i].text) != 0) {
                strcpy(s_shown[i], s_row[i].text);
                set_text(b, s_row[i].text);
            }
            show(b, 1, s_row[i].item >= 0);
            if (off && on) {
                MEM32(b + B_FONT_OFF) = off;
                MEM32(b + B_FONT_ON) = on;
                MEM32(b + B_FONT) = MEM32(b + C_STATE) == 1 ? on : off;
            }
            MEM32(b + C_Y) = (uint32_t)(s_row[i].small ? y + 4 : y);
            y += s_row[i].small ? PAGE_STEP_TXT : PAGE_STEP;
        } else {
            show(b, 0, 0);
        }
    }
}

static int first_selectable(void)
{
    int i;
    for (i = 0; i < s_nrows; i++)
        if (s_row[i].item >= 0) return i;
    return -1;
}

/* Swap the Options menu between its own list (PG_NONE) and a PC page.
 * The selection is always moved onto a line that stays before the others are
 * hidden: a control that loses the selection goes back to state 0, which
 * would un-hide it. */
static void set_page(int page)
{
    uint32_t menu = s_options, node;
    int was = s_page, i, guard = 0;
    if (!menu || was == page) return;

    s_page = page;
    if (page != PG_NONE) {
        refresh();
        i = first_selectable();
        if (i >= 0) go_to(menu, ID_ROW0 + (uint32_t)i);
        if (was == PG_NONE) {
            /* hide the list, remembering what each line was */
            s_nsaved = 0;
            for (node = MEM32(menu + M_HEAD); node && guard < 512; node = MEM32(node + 4), guard++) {
                uint32_t c = MEM32(node), id;
                if (!c || MEM32(c) != VT_TEXTBUTTON) continue;
                id = MEM32(c + C_ID);
                if (id == ID_HEADING || (id >= ID_ROW0 && id < ID_ROW0 + NROWS)) continue;
                if (s_nsaved < 32) {
                    s_saved_id[s_nsaved] = id;
                    s_saved_state[s_nsaved++] = MEM32(c + C_STATE);
                }
                MEM32(c + C_STATE) = 3;
            }
        }
    } else {
        int entry = (was == PG_BINDINGS) ? PG_CONTROLS : (was == PG_REPORT_DONE) ? PG_REPORT : was;
        for (i = 0; i < s_nsaved; i++) {
            uint32_t c = find_control(menu, s_saved_id[i]);
            if (!c) continue;
            MEM32(c + C_STATE) = s_saved_state[i] == 1 ? 0 : s_saved_state[i];
            MEM32(c + B_FONT) = MEM32(c + B_FONT_OFF);
        }
        s_nsaved = 0;
        go_to(menu, ID_ENTRY0 + (uint32_t)entry);
        show(find_control(menu, ID_HEADING), 0, 0);
        for (i = 0; i < NROWS; i++) show(find_control(menu, ID_ROW0 + (uint32_t)i), 0, 0);
        btvs_settings_save();
    }
    btvs_trail("menu", "screen=%s", k_page_name[page]);
}

/* One PC page straight to another (Controls <-> Key Bindings, Report -> saved). */
static void switch_page(int page)
{
    if (s_page == PG_NONE || page == PG_NONE) { set_page(page); return; }
    s_page = page;
    refresh();
    { int i = first_selectable(); if (i >= 0) go_to(s_options, ID_ROW0 + (uint32_t)i); }
    refresh();      /* lines past the new page's end, now that none of them is selected */
    btvs_trail("menu", "screen=%s", k_page_name[page]);
}

/* Left / Right (dir -1 / +1) or A (dir 0) on a line. Returns 1 if it changed the page. */
static int act(int item, int dir)
{
    int step = dir ? dir : 1, i;
    btvs_trail("menu", "page=%s line=%d %s", k_page_name[s_page], item, dir < 0 ? "left" : dir > 0 ? "right" : "press");
    switch (s_page) {
    case PG_GRAPHICS:
        switch (item) {
        case 0: cycle("display", "mode", 1, 3, step); break;
        case 1:
            i = wrap((res_index() < 0 ? 0 : res_index()) + step, NRES);
            btvs_setting_set_int("display", "width", k_res[i].w);
            btvs_setting_set_int("display", "height", k_res[i].h);
            break;
        case 2: cycle("display", "vsync", 1, 2, step); break;
        case 3: btvs_setting_set_int("display", "fps_limit", k_fps[wrap(fps_index() + step, NFPS)]); break;
        case 4: cycle("display", "widescreen", 0, 3, step); break;
        case 5: cycle("display", "show_fps", 0, 3, step); break;
        case 6: cycle("menu", "highlight_shadow", 0, 2, step); break;
        }
        break;
    case PG_AUDIO: {
        static const char *const k[] = { "master", "music", "effects", "speech" };
        if (item >= 0 && item < 4) {
            if (dir) slide("audio", k[item], 100, 0, 100, 5, dir);
            else     btvs_setting_set_int("audio", k[item], wrap(btvs_setting_int("audio", k[item], 100) + 5, 105));
        }
        break;
    }
    case PG_CONTROLS:
        switch (item) {
        case 0:
            if (dir) slide("controls", "sensitivity", 5, 1, 10, 1, dir);
            else     btvs_setting_set_int("controls", "sensitivity", 1 + wrap(btvs_setting_int("controls", "sensitivity", 5), 10));
            break;
        case 1: cycle("controls", "invert_y", 0, 2, step); break;
        case 2: cycle("controls", "rumble", 1, 2, step); break;
        case 3: if (!dir) { s_bind_top = 0; switch_page(PG_BINDINGS); return 1; } break;
        case 4: if (!dir) btvs_input_bindings_reset(); break;
        }
        break;
    case PG_BINDINGS:
        if (item == 1000) { if (!dir) { switch_page(PG_CONTROLS); return 1; } break; }
        if (dir) s_bind_slot = wrap(s_bind_slot + dir, 3);
        else { s_bind_capture = item; btvs_input_capture_begin(item, s_bind_slot); }
        break;
    case PG_MEMORY:
        if (!dir) { set_page(PG_NONE); return 1; }
        break;
    case PG_REPORT:
        if (item == 0) s_rep_cat = wrap(s_rep_cat + step, NCAT);
        else if (item == 1) {
            if (!s_rep_edit) { if (!dir) { s_rep_edit = 1; s_rep_char = 1; } }
            else if (dir) s_rep_char = wrap(s_rep_char + dir, (int)sizeof k_charset - 1);
            else {
                size_t n = strlen(s_rep_text);
                if (n + 1 < sizeof s_rep_text) { s_rep_text[n] = k_charset[s_rep_char]; s_rep_text[n + 1] = '\0'; }
            }
        } else if ((item == 2 || item == 3) && !dir) {
            char text[200];
            snprintf(text, sizeof text, "%s: %s", k_category[wrap(s_rep_cat, NCAT)], s_rep_text);
            btvs_log("menu", "report a problem (%s): %s", item == 2 ? "send" : "save only", text);
            if (s_send != SEND_BUSY && !s_rep_busy) {       /* (one at a time: else the page shows that one) */
                s_send_last.cat = wrap(s_rep_cat, NCAT);
                strcpy_s(s_send_last.text, sizeof s_send_last.text, s_rep_text);
                s_send_err[0] = '\0';
                InterlockedExchange(&s_send, item == 2 ? SEND_BUSY : SEND_NO);
                if (s_send_last.cat == CAT_IDEA) send_start(&s_send_last);
                else report_start(text);
            }
            s_rep_was_busy = 1;
            s_rep_edit = 0; s_rep_text[0] = '\0';
            switch_page(PG_REPORT_DONE);
            return 1;
        }
        break;
    case PG_REPORT_DONE:
        if (item == 2 && !dir) {        /* Send Report after Save Only, or Try Again */
            if (s_send != SEND_BUSY && !s_rep_busy) {
                s_send_err[0] = '\0';
                InterlockedExchange(&s_send, SEND_BUSY);
                send_start(&s_send_last);
                switch_page(PG_REPORT_DONE);
                return 1;
            }
            break;
        }
        if (item == 1 && !dir) {
            const char *p = btvs_report_last_path();
            const char *hidden = getenv("BTVS_NO_WINDOW");
            if (hidden && *hidden && *hidden != '0')
                btvs_log("menu", "open folder: %s (not opened: test run)", p);
            else if (p && p[0])
                ShellExecuteA(NULL, "open", p, NULL, NULL, SW_SHOWNORMAL);
            break;
        }
        if (!dir) { set_page(PG_NONE); return 1; }
        break;
    }
    refresh();
    return 0;
}

/* A character typed on the keyboard (the window's WM_CHAR): the report's details. */
void btvs_menu_char(unsigned ch)
{
    size_t n;
    if (s_page != PG_REPORT) return;
    n = strlen(s_rep_text);
    if (ch == 8) { if (n) s_rep_text[n - 1] = '\0'; }
    else if (ch >= 32 && ch < 127 && n + 1 < sizeof s_rep_text) { s_rep_text[n] = (char)ch; s_rep_text[n + 1] = '\0'; }
    s_next_refresh = 0;
}

/* 1 while a PC page is open (Controls: no mouse look; anyone: don't treat B as game input). */
int btvs_menu_page_open(void) { return s_page != PG_NONE; }

static int current_item(void)
{
    uint32_t id = selected_id(s_options);
    if (id < ID_ROW0 || id >= ID_ROW0 + NROWS) return -1;
    return (int)(id - ID_ROW0) < s_nrows ? s_row[id - ID_ROW0].item : -1;
}

/* ── hooks: Options ──────────────────────────────────────────────────── */

static void options_setup(uint32_t menu)
{
    static const struct { int page; const char *text; int col, line; } k_entry[] = {
        { PG_GRAPHICS, "Graphics", 1, 0 }, { PG_AUDIO, "PC Audio", 1, 1 },
        { PG_CONTROLS, "PC Controls", 1, 2 }, { PG_MEMORY, "Memory", 1, 3 },
        { PG_REPORT, "Report a Problem", 0, 5 } };
    /* the game's own lines are at x 121, y 117 163 210 261 312 */
    static const int k_line_y[] = { 117, 163, 210, 261, 312, 363 };
    uint32_t like = find_control(menu, ID_OPTIONS_CONTROLLER);
    uint32_t small_off = font_resource(4), small_on = font_resource(3);
    int i;

    if (find_control(menu, ID_HEADING)) { s_options = menu; return; }
    if (!like) { btvs_log("menu", "options: no line to copy, PC entries not added"); return; }
    s_options = menu;
    s_page = PG_NONE;
    memset(s_shown, 0, sizeof s_shown);
    for (i = 0; i < (int)(sizeof k_entry / sizeof k_entry[0]); i++)
        add_button(menu, like, ID_ENTRY0 + (uint32_t)k_entry[i].page,
                   k_entry[i].col ? 340 : (int)MEM32(like + C_X), k_line_y[k_entry[i].line],
                   (int)MEM32(like + C_W), (int)MEM32(like + C_H), 0, 0, k_entry[i].text);
    s_font_menu = MEM32(like + B_FONT_OFF);  s_font_menu_on = MEM32(like + B_FONT_ON);
    s_font_text = small_off ? small_off : s_font_menu;
    s_font_text_on = small_on ? small_on : s_font_menu_on;
    show(add_button(menu, like, ID_HEADING, PAGE_X, PAGE_HEAD_Y, 400, 30, s_font_menu, s_font_menu, ""), 0, 0);
    for (i = 0; i < NROWS; i++)
        show(add_button(menu, like, ID_ROW0 + (uint32_t)i, PAGE_X, PAGE_ROWS_Y + i * PAGE_STEP, 400, 29,
                        s_font_menu, s_font_menu_on, ""), 0, 0);
    btvs_log("menu", "options: PC entries added");
}

static void hook_options_onload(void)
{
    uint32_t menu = g_ecx;
    GUI_TMenuOptions_OnLoad_00223230();
    pc_wording();
    options_setup(menu);
    if (s_options != menu) return;
    if (s_page != PG_NONE) set_page(PG_NONE);
    if (s_pending_page) { int p = s_pending_page; s_pending_page = 0; set_page(p); }
}

static void hook_options_onmessage(void)
{
    uint32_t menu = g_ecx, msg = MEM32(g_esp + 8), id = MEM32(g_esp + 12);
    if (menu == s_options && MEM8(menu + M_LOADED) && msg == MSG_PRESSED) {
        if (id > ID_ENTRY0 && id < ID_ENTRY0 + PG_COUNT && s_page == PG_NONE) {
            set_page((int)(id - ID_ENTRY0));
            g_esp += 4 + 16;
            return;
        }
        if (id >= ID_ROW0 && id < ID_ROW0 + NROWS && s_page != PG_NONE) {
            int r = (int)(id - ID_ROW0);
            if (r < s_nrows && s_row[r].item >= 0) act(s_row[r].item, 0);
            g_esp += 4 + 16;
            return;
        }
    }
    GUI_TMenuOptions_OnMessage_002232E0();
}

static void hook_options_oncommand(void)
{
    uint32_t menu = g_ecx, cmd = MEM32(g_esp + 4);
    int n, sel;

    if (menu != s_options || s_page == PG_NONE || MEM32(G_FADE_MODE) != 0) {
        GUI_TMenuOptions_OnCommand_002233F0();
        return;
    }
    { static int dbg = -1;
      if (dbg < 0) dbg = getenv("BTVS_MENU_DEBUG") != NULL;
      if (dbg) btvs_log("menu", "page %s command 0x%X", k_page_name[s_page], cmd); }
    /* a binding is being captured: the next press belongs to Controls */
    if (s_bind_capture >= 0) { g_esp += 8; return; }

    if (s_page == PG_REPORT && s_rep_edit) {
        /* writing the details: Left/Right pick a letter, A adds it, Y deletes (the game's "delete" command, 0x28), B ends */
        if (cmd == CMD_LEFT || cmd == CMD_RIGHT) act(1, cmd == CMD_LEFT ? -1 : 1);
        else if (cmd == CMD_SELECT) act(1, 0);
        else if (cmd == CMD_DELETE) { size_t l = strlen(s_rep_text); if (l) s_rep_text[l - 1] = '\0'; refresh(); }
        else if (cmd == CMD_BACK) { s_rep_edit = 0; refresh(); }
        if (cmd == CMD_SELECT || cmd == CMD_BACK)
            gcall(VFUNC(menu, V_MENU_SOUNDS), menu, 1, cmd);
        g_esp += 8;
        return;
    }

    switch (cmd) {
    case CMD_BACK:
        /* the B button lights and sounds as usual, but it leaves the page, not Options */
        gcall(GUI_TBuffyMenu_OnBuffyCommand_00218C20, menu, 1, cmd);
        gcall(VFUNC(menu, V_MENU_SOUNDS), menu, 1, cmd);
        if (s_page == PG_BINDINGS) switch_page(PG_CONTROLS);
        else                       set_page(PG_NONE);
        g_esp += 8;
        return;
    case CMD_LEFT:
    case CMD_RIGHT:
        sel = current_item();
        if (sel >= 0) {
            act(sel, cmd == CMD_LEFT ? -1 : 1);
            gcall(VFUNC(menu, V_MENU_FOCUSSND), menu, 0);
        }
        g_esp += 8;
        return;
    case CMD_DELETE:
        if (s_page == PG_BINDINGS && (sel = current_item()) >= 0 && sel != 1000) {
            btvs_input_binding_clear(sel, s_bind_slot);
            refresh();
        }
        g_esp += 8;
        return;
    case CMD_UP:
    case CMD_DOWN:
        /* the bindings list is longer than the page: scroll at its ends */
        if (s_page == PG_BINDINGS && (n = btvs_input_action_count()) > BIND_VIS) {
            uint32_t id = selected_id(menu);
            if (cmd == CMD_DOWN && id == ID_ROW0 + BIND_VIS && s_bind_top + BIND_VIS < n) {
                s_bind_top++; refresh();
                gcall(VFUNC(menu, V_MENU_FOCUSSND), menu, 0);
                g_esp += 8;
                return;
            }
            if (cmd == CMD_UP && id == ID_ROW0 + 1 && s_bind_top > 0) {
                s_bind_top--; refresh();
                gcall(VFUNC(menu, V_MENU_FOCUSSND), menu, 0);
                g_esp += 8;
                return;
            }
        }
        break;
    }
    GUI_TMenuOptions_OnCommand_002233F0();
}

/* Every menu's per-frame update: keeps an open page's numbers current. */
static void hook_buffymenu_onupdate(void)
{
    uint32_t menu = g_ecx;
    GUI_TBuffyMenu_OnUpdate_00219480();
    if (menu != s_options || s_page == PG_NONE) return;
    if (s_bind_capture >= 0 && btvs_input_capture_state() != 0) {
        s_bind_capture = -1;
        s_next_refresh = 0;
    }
    if (s_page == PG_REPORT_DONE && ((s_rep_was_busy && !s_rep_busy) || s_send_shown != s_send)) {
        /* the report is saved: show where, with the selection on Back again */
        uint32_t eax0 = g_eax;
        int i;
        if (!s_rep_busy) s_rep_was_busy = 0;
        s_send_shown = s_send;
        if (s_send == SEND_FAILED && !s_rep_text[0])    /* (refused for its words, perhaps: to be changed) */
            strcpy_s(s_rep_text, sizeof s_rep_text, s_send_last.text);
        refresh();
        if ((i = first_selectable()) >= 0) go_to(menu, ID_ROW0 + (uint32_t)i);
        refresh();
        g_eax = eax0;
    }
    if (GetTickCount() >= s_next_refresh) {
        uint32_t eax0 = g_eax;
        s_next_refresh = GetTickCount() + (s_page == PG_MEMORY ? 500 : 200);
        refresh();
        g_eax = eax0;
    }
}

/* ── PC wording ──────────────────────────────────────────────────────────
 * The game's texts that name the Xbox, its hard disk or its "blocks" are
 * overwritten where they lie (the new text is never longer): the strings of
 * the menu file, the copies the menus' controls made of them, and the
 * messages in the game's own data. */

static const struct { const char *from, *to; int shift_x; } k_word[] = {
    { "Launch a New Game on your Xbox Hard Disk called", "Launch a New Game on this PC called", 0 },
    { "Hard Disk", "This PC", 0 },
    { "Total Blocks", "", 0 },
    { "Free Blocks", "", 0 },
    { "- 50,000+", "", 0 },
};
static const struct { uint32_t va; const char *from, *to; } k_message[] = {
    { 0x0061B278u, "There's a problem with the disc",
      "There's a problem with the game's files.  They may be missing or damaged." },
    { 0x0061B2C8u, "There's a problem with the disc",
      "There's a problem with the game's files.  They may be missing or damaged.  Press A to continue" },
    { 0x0068D4DCu, "Deleting saved game.  Please don't turn off",
      "Deleting saved game.  Please don't close the game." },
    { 0x0068D600u, "Your Xbox doesn't have enough free blocks to save options",
      "There isn't enough free disk space to save options. Press A to continue without saving." },
    { 0x0068D6E8u, "Buffy The Vampire Slayer only allows %i saved games on your Xbox",
      "Buffy The Vampire Slayer only allows %i saved games.  Please delete one to start a new game.  Press A to continue." },
    { 0x0068D778u, "Your Xbox Hard Disk has too many",
      "There are too many saved games.  Press A to continue." },
    { 0x0068D7C8u, "Your Xbox Hard Disk doesn't have enough",
      "There isn't enough free disk space to save games (%i blocks are required). Press A to continue without saving." },
    { 0x0068DD38u, "Your Xbox has too many Buffy",
      "There are too many Buffy saved games.\nPress A to continue." },
    { 0x0068DDCCu, "Your Xbox has too many saved",
      "There are too many saved games.\nPress A to continue." },
    { 0x0068DE58u, "Your Xbox doesn't have enough free blocks to save games",
      "There isn't enough free disk space to save games. Press A to continue without saving." },
};

/* Is guest memory [va, va+len) there to read and write? */
static int gok(uint32_t va, uint32_t len)
{
    MEMORY_BASIC_INFORMATION mi;
    const void *p;
    if (va < 0x10000u || va >= 0x10000000u) return 0;
    p = (const void *)XBOX_PTR(va);
    if (!VirtualQuery(p, &mi, sizeof mi) || mi.State != MEM_COMMIT) return 0;
    if (!(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY))) return 0;
    return (const char *)p + len <= (const char *)mi.BaseAddress + mi.RegionSize;
}

/* If `va` is one of the texts to reword, reword it; returns its shift_x + 1, else 0. */
static int reword_at(uint32_t va)
{
    int i;
    char *s;
    if (!gok(va, 64)) return 0;
    s = (char *)XBOX_PTR(va);
    for (i = 0; i < (int)(sizeof k_word / sizeof k_word[0]); i++)
        if (s[0] == k_word[i].from[0] && !strcmp(s, k_word[i].from)) {
            strcpy(s, k_word[i].to);
            return k_word[i].shift_x + 1;
        }
    return 0;
}

static int s_messages_done;      /* the game's own messages reworded (once per run of the game) */

static void pc_wording(void)
{
    uint32_t mgr = MEM32(G_MANAGER), arr, n, i, off;
    int strings = 0, controls = 0, messages = 0;

    if (!s_messages_done) {
        s_messages_done = 1;
        for (i = 0; i < sizeof k_message / sizeof k_message[0]; i++) {
            char *s;
            if (!gok(k_message[i].va, 160)) continue;
            s = (char *)XBOX_PTR(k_message[i].va);
            if (strncmp(s, k_message[i].from, strlen(k_message[i].from)) ||
                strlen(k_message[i].to) > strlen(s)) continue;
            strcpy(s, k_message[i].to);
            messages++;
        }
        btvs_log("menu", "PC wording: %d of %d game messages", messages, (int)(sizeof k_message / sizeof k_message[0]));
    }
    if (!mgr || !gok(mgr, 0x60)) return;
    /* the menu file's strings (resource type 0) */
    arr = MEM32(mgr + 0x20); n = MEM32(mgr + 0x2C);
    if (n <= 512 && gok(arr, n * 4))
        for (i = 0; i < n; i++) {
            uint32_t r = MEM32(arr + i * 4);
            if (!gok(r, 0x20)) continue;
            for (off = 0; off < 0x20; off += 4)
                if (reword_at(MEM32(r + off))) strings++;
        }
    /* the copies in the menus' controls */
    arr = MEM32(mgr + 0x48);
    if (gok(arr, 15 * 4))
        for (i = 0; i < 15; i++) {
            uint32_t menu = MEM32(arr + i * 4), node;
            int guard = 0;
            if (!gok(menu, 0x50)) continue;
            for (node = MEM32(menu + M_HEAD); gok(node, 12) && guard < 256; node = MEM32(node + 4), guard++) {
                uint32_t c = MEM32(node);
                if (!gok(c, 0x44)) continue;
                for (off = 0x24; off < 0x44; off += 4) {
                    int r = reword_at(MEM32(c + off));
                    if (r) { MEM32(c + C_X) += (uint32_t)(r - 1); controls++; }
                }
            }
        }
    if (strings || controls)
        btvs_log("menu", "PC wording: %d menu strings, %d control texts", strings, controls);
}

/* The "Start Game" page (TMenuNameSession): no count of free "blocks" on a
 * PC, and the reworded first line is shorter, so it is centred again. */
static void hook_namesession_onupdate(void)
{
    uint32_t menu = g_ecx, eax0, c;
    static const uint32_t k_blocks[] = { 267, 268, 269, 270 };
    int i;
    GUI_TMenuNameSession_OnUpdate_00222F00();
    eax0 = g_eax;
    for (i = 0; i < 4; i++)
        if ((c = find_control(menu, k_blocks[i])) != 0) MEM32(c + C_STATE) = 3;
    if ((c = find_control(menu, 115)) != 0 && MEM32(c + C_X) == 113) MEM32(c + C_X) = 165;
    /* the picture of the Xbox console: kept (the page's A press goes through it) but drawn off screen */
    if ((c = find_control(menu, 266)) != 0) MEM32(c + C_X) = 4000;
    g_eax = eax0;
}

/* ── hooks: main menu ────────────────────────────────────────────────── */

static void hook_main_onload(void)
{
    uint32_t menu = g_ecx, like;
    GUI_TMenuMain_OnLoad_00222470();
    pc_wording();
    if (find_control(menu, ID_EXIT)) return;
    like = find_control(menu, ID_MAIN_STARTGAME);
    if (!like) { btvs_log("menu", "main menu: no line to copy, Exit not added"); return; }
    /* the game's lines: Start 170, Load 230, Options 290, Extras 348 */
    add_button(menu, like, ID_EXIT, 69, 406, (int)MEM32(like + C_W), (int)MEM32(like + C_H), 0, 0, "Exit");
    btvs_log("menu", "main menu: Exit added");
    {   /* who made the port, small, bottom right; the selection passes over it */
        uint32_t small = font_resource(4);
        int x = atoi(getenv("BTVS_MENU_CREDIT_X") ? getenv("BTVS_MENU_CREDIT_X") : "448");
        int y = atoi(getenv("BTVS_MENU_CREDIT_Y") ? getenv("BTVS_MENU_CREDIT_Y") : "440");
        if (!small) small = MEM32(like + B_FONT_OFF);
        show(add_button(menu, like, ID_CREDIT, x, y, 180, 20, small, small, "By Kaiko Clanworth"), 1, 0);
    }
}

static void hook_main_onmessage(void)
{
    uint32_t menu = g_ecx, msg = MEM32(g_esp + 8), id = MEM32(g_esp + 12);
    if (MEM8(menu + M_LOADED) && msg == MSG_PRESSED && id == ID_EXIT) {
        btvs_log("menu", "Exit chosen on the main menu");
        btvs_trail("menu", "exit=1");
        btvs_settings_save();
        btvs_quit();        /* Graphics: closes the window and device in order, then ends the process */
        exit(0);
    }
    GUI_TMenuMain_OnMessage_002226B0();
}

/* ── hooks: pause menu ───────────────────────────────────────────────── */

/* The game's list is Resume 76, Options 128, Quit 180 at x 273, with the
 * objective text from y 233. The three move up a little and close up so a
 * fourth line fits above the objective. */
static void pause_layout(uint32_t menu)
{
    static const uint32_t k_id[] = { ID_PAUSE_RESUME, ID_PAUSE_OPTIONS, ID_PAUSE_QUIT, ID_PAUSE_REPORT };
    int i;
    for (i = 0; i < 4; i++) {
        uint32_t c = find_control(menu, k_id[i]);
        if (c) MEM32(c + C_Y) = (uint32_t)(70 + i * 40);
    }
}

static void hook_pause_onload(void)
{
    uint32_t menu = g_ecx, like;
    report_start(NULL);         /* the screenshot, while the game picture is still up */
    GUI_TMenuPause_OnLoad_00223760();
    pc_wording();
    like = find_control(menu, ID_PAUSE_RESUME);
    if (!like) { btvs_log("menu", "pause menu: no line to copy, Report a Problem not added"); return; }
    if (!find_control(menu, ID_PAUSE_REPORT)) {
        add_button(menu, like, ID_PAUSE_REPORT, (int)MEM32(like + C_X), 190,
                   (int)MEM32(like + C_W), 22, 0, 0, "Report a Problem");     /* a new line sits low in a tall box */
        btvs_log("menu", "pause menu: Report a Problem added");
    }
    pause_layout(menu);
}

/* "Are you sure you want to QUIT?" is drawn over the list where our line is: it goes while that is up. */
static void hook_pause_onupdate(void)
{
    uint32_t menu = g_ecx, eax0, ours, resume;
    GUI_TMenuPause_OnUpdate_00223D70();
    eax0 = g_eax;
    ours = find_control(menu, ID_PAUSE_REPORT);
    resume = find_control(menu, ID_PAUSE_RESUME);
    if (ours && resume) {
        uint32_t yes = find_control(menu, 91);      /* the "Yes" of the question, shown only then */
        int hidden = MEM32(resume + C_STATE) == 3 || (yes && MEM32(yes + C_STATE) != 3);
        if (hidden && MEM32(ours + C_STATE) != 3) show(ours, 0, 0);
        else if (!hidden && MEM32(ours + C_STATE) == 3) show(ours, 1, 1);
    }
    g_eax = eax0;
}

static void hook_pause_onmessage(void)
{
    uint32_t menu = g_ecx, msg = MEM32(g_esp + 8), id = MEM32(g_esp + 12);
    if (MEM8(menu + M_LOADED) && msg == MSG_PRESSED && id == ID_PAUSE_REPORT) {
        uint32_t mgr = MEM32(G_MANAGER);
        s_pending_page = PG_REPORT;
        if (mgr) gcall(VFUNC(mgr, V_MGR_SETMENU), mgr, 2, (uint32_t)MENU_OPTIONS, 1u);
        g_esp += 4 + 16;
        return;
    }
    GUI_TMenuPause_OnMessage_00223A60();
}

/* ── the highlighted line's shadow ───────────────────────────────────── */

/* The game draws the selected line of a menu twice (TBuffyManager::DrawString, 0x218729..):
 * every letter in black at the line's own place, then in its colour 5 right and 5 up. It does
 * so only while the manager's byte +0x474 is set; with +0x475 set and +0x474 clear the same
 * function draws the line once, at its own place. [menu] highlight_shadow=1 keeps the original. */
#define MGR_SHADOW   0x474
#define MGR_BUFFY    0x475

static void hook_drawstring(void)
{
    uint32_t mgr = g_ecx;
    uint8_t shadow = MEM8(mgr + MGR_SHADOW), buffy = MEM8(mgr + MGR_BUFFY);
    if (!shadow || btvs_setting_int("menu", "highlight_shadow", 0)) {
        GUI_TBuffyManager_DrawString_00218410();
        return;
    }
    MEM8(mgr + MGR_SHADOW) = 0;
    MEM8(mgr + MGR_BUFFY) = 1;
    GUI_TBuffyManager_DrawString_00218410();
    MEM8(mgr + MGR_SHADOW) = shadow;
    MEM8(mgr + MGR_BUFFY) = buffy;
}

/* ── the game restarts inside the process ────────────────────────────── */

/* Called by the restart (btvs_boot_restart.c) on the game thread when the game has asked to be
 * started again: its memory is still there and is wiped right after. Everything this file knows
 * about the game by address, or has done "once", is forgotten, as a new process used to do.
 * Settings are not touched: they live outside the game and hold across runs. */
void btvs_menu_reboot(void)
{
    int i;
    if (s_bind_capture >= 0) btvs_input_capture_cancel();
    /* a report being made reads the game's memory through Logs: let it finish while that is valid */
    for (i = 0; i < 300 && s_rep_busy; i++) Sleep(10);
    if (s_rep_busy) btvs_log("menu", "restart: a report was still being made after 3 s");
    btvs_settings_save();

    s_scratch = 0;              /* a block of the old run's heap */
    s_messages_done = 0;        /* the exe's messages are loaded fresh: reword them again */
    s_options = 0;
    s_page = PG_NONE;
    s_pending_page = PG_NONE;
    memset(s_row, 0, sizeof s_row);
    s_nrows = 0;
    memset(s_shown, 0, sizeof s_shown);
    memset(s_saved_id, 0, sizeof s_saved_id);
    memset(s_saved_state, 0, sizeof s_saved_state);
    s_nsaved = 0;
    s_next_refresh = 0;
    s_font_menu = s_font_menu_on = s_font_text = s_font_text_on = 0;
    s_bind_top = 0; s_bind_slot = 0; s_bind_capture = -1;
    s_rep_edit = 0;
    s_rep_was_busy = 0;
    btvs_log("menu", "restart: menu state cleared");
}

/* ── the hook table (recomp_lookup_manual asks this first) ───────────── */

recomp_func_t btvs_menu_lookup(uint32_t va)
{
    static int off = -1;
    if (va < VA_DRAWSTRING || va > VA_PAUSE_ONUPDATE) return 0;
    if (off < 0) off = btvs_setting_int("menu", "pc_entries", 1) ? 0 : 1;   /* BTVS_MENU_PC_ENTRIES=0: untouched menus */
    if (off) return 0;
    switch (va) {
    case VA_DRAWSTRING:         return hook_drawstring;
    case VA_OPTIONS_ONLOAD:     return hook_options_onload;
    case VA_OPTIONS_ONMESSAGE:  return hook_options_onmessage;
    case VA_OPTIONS_ONCOMMAND:  return hook_options_oncommand;
    case VA_BUFFYMENU_ONUPDATE: return hook_buffymenu_onupdate;
    case VA_MAIN_ONLOAD:        return hook_main_onload;
    case VA_NAMESESSION_ONUPDATE: return hook_namesession_onupdate;
    case VA_MAIN_ONMESSAGE:     return hook_main_onmessage;
    case VA_PAUSE_ONLOAD:       return hook_pause_onload;
    case VA_PAUSE_ONMESSAGE:    return hook_pause_onmessage;
    case VA_PAUSE_ONUPDATE:     return hook_pause_onupdate;
    }
    return 0;
}

/* host_win32.c - the macOS implementation behind win_compat.h. */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "win_compat.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <SDL2/SDL_syswm.h>
#ifdef __APPLE__
/* objc.h itself redefines BOOL and Class, colliding with win_compat.h, so
 * declare only the runtime entry points mac_make_key needs. */
typedef struct objc_class *ObjcClass;
typedef struct objc_object *ObjcId;
typedef struct objc_selector *ObjcSEL;
extern ObjcId objc_getClass(const char *name);
extern ObjcSEL sel_registerName(const char *name);
extern void objc_msgSend(ObjcId self, ObjcSEL _cmd, ...);
extern ObjcClass objc_allocateClassPair(ObjcClass superclass, const char *name, size_t extraBytes);
extern void objc_registerClassPair(ObjcClass cls);
extern BOOL class_addMethod(ObjcClass cls, ObjcSEL name, void *imp, const char *types);
#endif

/* The guest's screen is the PF Magic 640x480 virtual screen. */
#define SCREEN_W 640
#define SCREEN_H 480
#define MAX_HANDLES 8192
#define MAX_WINDOWS 256
#define MAX_DCS 4096
#define MAX_BITMAPS 8192
#define MAX_FONTS 512
#define MAX_MENUS 1024
#define MAX_CLASSES 64
#define MAX_TIMERS 128
#define MAX_PROPS 4096
#define MAX_PATH_ 1024

typedef struct {
    HWND h; int used, visible, enabled, iconic, zoomed;
    RECT rect;                          /* window rect in screen coords */
    RECT client;                        /* client rect in screen coords */
    char title[512], cls[64];
    LONG style, exstyle;
    HBRUSH bg;
    HDC dc;
    WNDPROC wndproc;
    int is_child;
    HWND parent;
    int id;
    HMENU menu;
    int paint_pending;
    unsigned long seq;
} Win;

static RECT win_screen_rect(Win *w);
static HWND mouse_target(int x, int y);
static HWND g_btn_hwnd;
static HWND g_focus;
int host_in_dialog_init;

typedef struct {
    int used; HDC h; int screen; HWND hwnd; int w, hh_px, pitch, bpp;
    uint8_t *px; int own_px; int is_dib;
    uint32_t bmp;
    HFONT font; HPALETTE pal; HBRUSH brush; HPEN pen;
    COLORREF text, bk; int bkmode, align, rop2, stretch;
    int wox, woy, vox, voy; int clip_on; RECT clip;
    int saved[16], nsave;
} DC;

typedef struct { int used; HBITMAP h; int w, hh_px, bpp, pitch; uint8_t *px; int own; int topdown; uint32_t *ctab; int ncol; } Bitmap;
typedef struct { int used; HFONT h; char face[64]; int ptsize, weight, italic, underline; TTF_Font *ttf; } Font;
typedef struct { uint16_t id; char text[256]; int flags; HMENU popup; } MenuItem;
typedef struct { int used; HMENU h; MenuItem items[64]; int nitems; } Menu;
typedef struct { int used; char name[64]; WNDCLASSA wc; } Class;
typedef struct { int used; HWND h; UINT_PTR id; UINT ms; void (*proc)(HWND, UINT, UINT_PTR, DWORD); uint32_t due; } Timer;
typedef struct { int used; HWND h; char name[128]; HANDLE val; } Prop;
typedef struct { HWND h; uint32_t msg; WPARAM wp; LPARAM lp; uint32_t time; int x, y; } PMsg;

static Win g_win[MAX_WINDOWS];
static DC g_dc[MAX_DCS];
static Bitmap g_bmp[MAX_BITMAPS];
static Font g_font[MAX_FONTS];
static Menu g_menu[MAX_MENUS];
static Class g_class[MAX_CLASSES];
static Timer g_timer[MAX_TIMERS];
static Prop g_prop[MAX_PROPS];
static PMsg g_queue[4096]; static int qhead, qtail;
/* The queue is written from the boot thread (timer pump, window procs) and from
 * the simulated-input thread once CreateThread is a real thread. Without this
 * lock the two interleave and messages are lost or duplicated, which showed up
 * as a rare Borland heap-check abort mid-dialog. */
static pthread_mutex_t g_queue_lock = PTHREAD_MUTEX_INITIALIZER;
/* Guards g_win/g_win_count. The guest thread creates and destroys windows
 * while the simulated-input thread walks them; without this the input thread
 * read a half-reaped record and the guest heap check later aborted. Recursive
 * because mouse_target calls helpers that also take it. */
static pthread_mutex_t g_win_lock;
static pthread_once_t g_win_lock_once = PTHREAD_ONCE_INIT;
static void win_lock_init(void) { pthread_mutexattr_t a; pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&g_win_lock, &a); }
static void win_lock(void) { pthread_once(&g_win_lock_once, win_lock_init); pthread_mutex_lock(&g_win_lock); }
static void win_unlock(void) { pthread_mutex_unlock(&g_win_lock); }
static HDC g_screen_dc;
static void host_init_screen_dc(void);
/* set by the macOS entry point: the copied Win16 backend's WNDPROC bridge */
extern LRESULT host_wndproc_guest(HWND, UINT, WPARAM, LPARAM);
static SDL_Window *g_sdlwin;
static SDL_Renderer *g_sdlren;
static SDL_Texture *g_sdltex;
static uint32_t g_fb[SCREEN_W * SCREEN_H];
static int g_sdl_ready, g_headless, g_running = 1;
static int g_quit_requested;
static uint64_t g_quit_ms;
static uint64_t now_ms(void);
static void queue_put(HWND h, UINT m, WPARAM w, LPARAM l);
/* The guest busy-polls input (GetAsyncKeyState/GetCursorPos) instead of
 * calling GetMessageA during play, so a queued WM_QUIT is never drained and
 * SDL_QUIT / window-close appear to do nothing. Request a graceful WM_CLOSE
 * first (the guest's shutdown chain saves the pet), then force exit if the
 * guest has not finished on its own within the grace period. */
static void request_host_quit(void) {
    if (g_quit_requested) return;
    g_quit_requested = 1; g_quit_ms = now_ms(); g_running = 0;
    extern HWND g_main_hwnd_of(void);
    HWND mh = g_main_hwnd_of();
    if (mh) queue_put(mh, WM_CLOSE, 0, 0);
    queue_put(0, WM_QUIT, 0, 0);
    if (getenv("RECOMP_LOG_GETMSG_QUIT")) fprintf(stderr, "[quit] requested\n");
}
static void check_quit_deadline(void) {
    if (g_quit_requested && now_ms() - g_quit_ms > 800) exit(0);
}
int host_modal;
static UINT_PTR g_next_timer = 0x1000;
static UINT g_next_atom = 0xC000;
static UINT g_last_error;
static int g_mouse_x = SCREEN_W / 2, g_mouse_y = SCREEN_H / 2;
static int g_key_state[256];
static uint64_t g_start_ms;
static char g_exe_path[PATH_MAX];
static uint32_t g_next_handle = 0x40000000u;

static uint64_t now_ms(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u; }
static uint32_t next_handle(void) { return g_next_handle++; }
static void set_error(UINT e) { g_last_error = e; }

static Win *win_get(HWND h) { for (int i = 0; i < MAX_WINDOWS; i++) if (g_win[i].used && g_win[i].h == h) return &g_win[i]; return NULL; }
static DC *dc_get(HDC h) { for (int i = 0; i < MAX_DCS; i++) if (g_dc[i].used && g_dc[i].h == h) return &g_dc[i]; return NULL; }
static Bitmap *bmp_get(HBITMAP h) { for (int i = 0; i < MAX_BITMAPS; i++) if (g_bmp[i].used && g_bmp[i].h == h) return &g_bmp[i]; return NULL; }
static Font *font_get(HFONT h) { for (int i = 0; i < MAX_FONTS; i++) if (g_font[i].used && g_font[i].h == h) return &g_font[i]; return NULL; }
static Menu *menu_get(HMENU h) { for (int i = 0; i < MAX_MENUS; i++) if (g_menu[i].used && g_menu[i].h == h) return &g_menu[i]; return NULL; }
static Class *class_get(LPCSTR name) {
    static Class builtin;          /* shared storage for a standard class */
    for (int i = 0; i < MAX_CLASSES; i++)
        if (g_class[i].used && strcasecmp(g_class[i].name, name) == 0) return &g_class[i];
    static const char *const std[] = {
        "button", "edit", "static", "combobox", "listbox", "scrollbar",
        "mdiclient", "comboboxex32", "systabcontrol32", "msctls_trackbar32",
        "msctls_updown32", "msctls_progress32", "msctls_statusbar32",
        "toolbarwindow32", "tooltips_class32", "richedit", "richedit20a",
        "richedit20w", "syslistview32", "systreeview32", "sysheader32",
        "sysdatetimepick32", "sysmonthcal32", "sysipaddress32", "systabcontrol32",
    };
    for (unsigned i = 0; i < sizeof std / sizeof std[0]; i++) {
        if (!strcasecmp(name, std[i])) {
            memset(&builtin, 0, sizeof builtin);
            builtin.used = 1;
            snprintf(builtin.name, sizeof builtin.name, "%s", name);
            builtin.wc.lpfnWndProc = DefWindowProc;
            builtin.wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
            return &builtin;
        }
    }
    return NULL;
}

static void queue_put(HWND h, UINT m, WPARAM w, LPARAM l) {
    pthread_mutex_lock(&g_queue_lock);
    int n = (qtail + 1) % (int)(sizeof g_queue / sizeof g_queue[0]);
    if (n == qhead) { pthread_mutex_unlock(&g_queue_lock); return; }
    g_queue[qtail].h = h; g_queue[qtail].msg = m; g_queue[qtail].wp = w; g_queue[qtail].lp = l;
    g_queue[qtail].time = (uint32_t)now_ms(); g_queue[qtail].x = g_mouse_x; g_queue[qtail].y = g_mouse_y;
    qtail = n;
    pthread_mutex_unlock(&g_queue_lock);
}
static int queue_pop(MSG *m) {
    pthread_mutex_lock(&g_queue_lock);
    if (qhead == qtail) { pthread_mutex_unlock(&g_queue_lock); return 0; }
    PMsg *p = &g_queue[qhead]; qhead = (qhead + 1) % (int)(sizeof g_queue / sizeof g_queue[0]);
    memset(m, 0, sizeof *m); m->hwnd = p->h; m->message = p->msg; m->wParam = p->wp; m->lParam = p->lp; m->time = p->time;
    m->pt.x = p->x; m->pt.y = p->y;
    pthread_mutex_unlock(&g_queue_lock);
    return 1;
}
static int queue_empty(void) { pthread_mutex_lock(&g_queue_lock); int e = qhead == qtail; pthread_mutex_unlock(&g_queue_lock); return e; }

/* Fire due timers into the message queue. The copied backend handles WM_TIMER
 * in host_wndproc: with a TIMERPROC it calls that proc, otherwise the guest
 * WNDPROC. The engine's entire frame pipeline is driven from here. */
static void timers_pump(void) {
    if (getenv("RECOMP_NO_TIMER")) return;
    uint32_t now = GetTickCount();
    for (int i = 0; i < MAX_TIMERS; i++) {
        if (!g_timer[i].used) continue;
        if (g_timer[i].due == 0) { g_timer[i].due = now + (g_timer[i].ms ? g_timer[i].ms : 100); continue; }
        if ((int32_t)(now - g_timer[i].due) < 0) continue;
        g_timer[i].due += (g_timer[i].ms ? g_timer[i].ms : 100);
        if (g_timer[i].due == 0 || (int32_t)(now - g_timer[i].due) >= 0)
            g_timer[i].due = now + (g_timer[i].ms ? g_timer[i].ms : 100);
        if (getenv("RECOMP_LOG_TIMER"))
            fprintf(stderr, "[timer] fire id=%u during_dialog_init=%d\n", g_timer[i].id, host_in_dialog_init);
        queue_put(g_timer[i].h, WM_TIMER, g_timer[i].id, 0);
    }
}

/* Mark a window dirty and post one WM_PAINT. InvalidateRect is called every
 * engine frame; without this no WM_PAINT is ever delivered and the framebuffer
 * stays black. */
static void request_paint(HWND h) {
    Win *w = win_get(h);
    if (!w || w->paint_pending) return;
    w->paint_pending = 1;
    queue_put(h, WM_PAINT, 0, 0);
}

static int pump_sdl(void) {
    if (!g_sdl_ready) return 1;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: request_host_quit();
            if (getenv("RECOMP_LOG_GETMSG_QUIT")) fprintf(stderr, "[sdl] SDL_QUIT\n");
            break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) { request_host_quit();
                if (getenv("RECOMP_LOG_GETMSG_QUIT")) fprintf(stderr, "[sdl] WINDOWEVENT_CLOSE\n"); }
            break;
        case SDL_KEYDOWN: case SDL_KEYUP: {
            SDL_Keycode k = e.key.keysym.sym; int vk = 0;
            if (e.type == SDL_KEYDOWN && (e.key.keysym.mod & KMOD_GUI) && k == SDLK_q) { request_host_quit(); break; }
            if (k >= SDLK_a && k <= SDLK_z) vk = 'A' + (int)(k - SDLK_a);
            else if (k >= SDLK_0 && k <= SDLK_9) vk = '0' + (int)(k - SDLK_0);
            else if (k == SDLK_ESCAPE) vk = VK_ESCAPE; else if (k == SDLK_RETURN) vk = VK_RETURN;
            else if (k == SDLK_TAB) vk = VK_TAB; else if (k == SDLK_BACKSPACE) vk = VK_BACK;
            else if (k == SDLK_SPACE) vk = VK_SPACE; else if (k == SDLK_LEFT) vk = VK_LEFT;
            else if (k == SDLK_RIGHT) vk = VK_RIGHT; else if (k == SDLK_UP) vk = VK_UP;
            else if (k == SDLK_DOWN) vk = VK_DOWN; else if (k == SDLK_LSHIFT || k == SDLK_RSHIFT) vk = VK_SHIFT;
            else if (k == SDLK_LCTRL || k == SDLK_RCTRL) vk = VK_CONTROL;
            else if (k == SDLK_F1) vk = VK_F1; else if (k == SDLK_F2) vk = VK_F2; else if (k == SDLK_F3) vk = VK_F3;
            if (vk) {
                int down = e.type == SDL_KEYDOWN;
                g_key_state[vk & 0xFF] = down;
                HWND h = 0; for (int i = 0; i < MAX_WINDOWS; i++) if (g_win[i].used && g_win[i].visible) { h = g_win[i].h; break; }
                uint16_t scan = (uint16_t)SDL_GetScancodeFromKey(k);
                queue_put(h, down ? WM_KEYDOWN : WM_KEYUP, vk | (scan << 16), 0);
                if (down) { char ch = 0; if (k >= 32 && k < 127) ch = (char)k; if (ch) queue_put(h, WM_CHAR, (WPARAM)ch, 1); }
            }
            break;
        }
        case SDL_MOUSEMOTION: g_mouse_x = e.motion.x; g_mouse_y = e.motion.y;
            { HWND t = mouse_target(g_mouse_x, g_mouse_y);
              POINT pt = { g_mouse_x, g_mouse_y };
              if (t) { Win *tw = win_get(t); RECT sr = tw ? win_screen_rect(tw) : (RECT){0,0,0,0};
                       pt.x -= sr.left; pt.y -= sr.top; }
              queue_put(t, WM_MOUSEMOVE, 0, MAKELPARAM(pt.x, pt.y)); }
            break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: {
            int down = e.type == SDL_MOUSEBUTTONDOWN;
            if (getenv("RECOMP_LOG_INPUT"))
                fprintf(stderr, "[sdl] mouse %s at %d,%d btn %d\n", down ? "DOWN" : "UP", e.button.x, e.button.y, e.button.button);
            g_mouse_x = e.button.x; g_mouse_y = e.button.y;
            HWND t = g_btn_hwnd;
            if (down || !t) { t = mouse_target(g_mouse_x, g_mouse_y); if (down) g_btn_hwnd = t; }
            { Win *tw = win_get(t); RECT sr = tw ? win_screen_rect(tw) : (RECT){0,0,0,0};
              LPARAM at = MAKELPARAM(g_mouse_x - sr.left, g_mouse_y - sr.top);
              if (e.button.button == SDL_BUTTON_LEFT) { g_key_state[VK_LBUTTON] = down; queue_put(t, down ? WM_LBUTTONDOWN : WM_LBUTTONUP, MK_LBUTTON, at); }
              else if (e.button.button == SDL_BUTTON_RIGHT) { g_key_state[VK_RBUTTON] = down; queue_put(t, down ? WM_RBUTTONDOWN : WM_RBUTTONUP, MK_RBUTTON, at); }
              if (!down) g_btn_hwnd = 0; }
            break;
        }
        default: break;
        }
    }
    check_quit_deadline();
    return 1;
}

#ifdef __APPLE__
static void request_host_quit(void);
static void mac_menu_item_clicked(ObjcId self, ObjcSEL _cmd, ObjcId item);
static ObjcId mac_nsstring(const char *s) {
    return ((ObjcId (*)(ObjcId, ObjcSEL, const char *))(objc_msgSend))((ObjcId)objc_getClass("NSString"),
            sel_registerName("stringWithUTF8String:"), s ? s : "");
}
static void mac_send(ObjcId self, const char *name, ...) {
    /* variadic send helper is not needed; callers use typed casts */
    (void)self; (void)name;
}
static void mac_strip_amp(const char *in, char *out, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; in && in[i] && j + 1 < cap; i++) if (in[i] != '&') out[j++] = in[i];
    out[j] = 0;
}
static ObjcId mac_menu_delegate(void) {
    static ObjcId d;
    if (d) return d;
    ObjcClass cls = objc_allocateClassPair((ObjcClass)objc_getClass("NSObject"), "OddballzMenuDelegate", 0);
    if (!cls) return 0;
    class_addMethod(cls, sel_registerName("menuItemClicked:"), (void *)mac_menu_item_clicked, "v@:@");
    objc_registerClassPair(cls);
    d = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)cls, sel_registerName("alloc"));
    if (d) ((void (*)(ObjcId, ObjcSEL))(objc_msgSend))(d, sel_registerName("init"));
    return d;
}
static ObjcId mac_build_popup(HMENU h, ObjcId target) {
    Menu *m = menu_get(h);
    ObjcId menu = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenu"), sel_registerName("alloc"));
    if (!menu) return 0;
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(menu, sel_registerName("initWithTitle:"), mac_nsstring(""));
    if (!m) return menu;
    for (int i = 0; i < m->nitems; i++) {
        MenuItem *it = &m->items[i];
        if (!it->text[0] && !it->id && !(it->flags & ~MF_END)) {
            ObjcId sep = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenuItem"), sel_registerName("separatorItem"));
            ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(menu, sel_registerName("addItem:"), sep);
            continue;
        }
        char clean[256]; mac_strip_amp(it->text, clean, sizeof clean);
        ObjcId item = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenuItem"), sel_registerName("alloc"));
        ((void (*)(ObjcId, ObjcSEL, ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("initWithTitle:action:keyEquivalent:"),
                mac_nsstring(clean), sel_registerName("menuItemClicked:"), mac_nsstring(""));
        ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("setTarget:"), target);
        if (it->flags & MF_POPUP) {
            ObjcId sub = mac_build_popup(it->popup, target);
            if (sub) ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("setSubmenu:"), sub);
        } else {
            ObjcId num = ((ObjcId (*)(ObjcId, ObjcSEL, int))(objc_msgSend))((ObjcId)objc_getClass("NSNumber"), sel_registerName("numberWithInt:"), (int)it->id);
            ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("setRepresentedObject:"), num);
        }
        ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(menu, sel_registerName("addItem:"), item);
    }
    return menu;
}
void mac_build_menu_bar(HMENU h) {
    if (g_headless || !g_sdl_ready) return;
    ObjcId target = mac_menu_delegate(); if (!target) return;
    ObjcId bar = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenu"), sel_registerName("alloc"));
    if (!bar) return;
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(bar, sel_registerName("initWithTitle:"), mac_nsstring("Oddballz"));
    /* Application menu (first item, required by Cocoa). */
    ObjcId app_menu = mac_build_popup(0, target);
    ObjcId about = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenuItem"), sel_registerName("alloc"));
    ((void (*)(ObjcId, ObjcSEL, ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(about, sel_registerName("initWithTitle:action:keyEquivalent:"),
            mac_nsstring("About Oddballz..."), sel_registerName("menuItemClicked:"), mac_nsstring(""));
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(about, sel_registerName("setTarget:"), target);
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(about, sel_registerName("setRepresentedObject:"),
            ((ObjcId (*)(ObjcId, ObjcSEL, int))(objc_msgSend))((ObjcId)objc_getClass("NSNumber"), sel_registerName("numberWithInt:"), 0x6B));
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(app_menu, sel_registerName("addItem:"), about);
    ObjcId quit = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenuItem"), sel_registerName("alloc"));
    ((void (*)(ObjcId, ObjcSEL, ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(quit, sel_registerName("initWithTitle:action:keyEquivalent:"),
            mac_nsstring("Quit Oddballz"), sel_registerName("menuItemClicked:"), mac_nsstring("q"));
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(quit, sel_registerName("setTarget:"), target);
    ((void (*)(ObjcId, ObjcSEL, unsigned long))(objc_msgSend))(quit, sel_registerName("setKeyEquivalentModifierMask:"), 0x100000UL);
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(quit, sel_registerName("setRepresentedObject:"),
            ((ObjcId (*)(ObjcId, ObjcSEL, int))(objc_msgSend))((ObjcId)objc_getClass("NSNumber"), sel_registerName("numberWithInt:"), 0x6D));
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(app_menu, sel_registerName("addItem:"), quit);
    ObjcId app_item = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenuItem"), sel_registerName("alloc"));
    ((void (*)(ObjcId, ObjcSEL, ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(app_item, sel_registerName("initWithTitle:action:keyEquivalent:"),
            mac_nsstring("Oddballz"), (ObjcSEL)0, mac_nsstring(""));
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(app_item, sel_registerName("setSubmenu:"), app_menu);
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(bar, sel_registerName("addItem:"), app_item);
    /* Guest top-level menus (File / Options / Help). */
    Menu *top = menu_get(h);
    if (top) {
        for (int i = 0; i < top->nitems; i++) {
            MenuItem *it = &top->items[i];
            char clean[256]; mac_strip_amp(it->text, clean, sizeof clean);
            ObjcId item = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSMenuItem"), sel_registerName("alloc"));
            ((void (*)(ObjcId, ObjcSEL, ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("initWithTitle:action:keyEquivalent:"),
                    mac_nsstring(clean), (ObjcSEL)0, mac_nsstring(""));
            if (it->flags & MF_POPUP) {
                ObjcId sub = mac_build_popup(it->popup, target);
                if (sub) ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("setSubmenu:"), sub);
            } else {
                ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("setTarget:"), target);
                ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(item, sel_registerName("setRepresentedObject:"),
                        ((ObjcId (*)(ObjcId, ObjcSEL, int))(objc_msgSend))((ObjcId)objc_getClass("NSNumber"), sel_registerName("numberWithInt:"), (int)it->id));
            }
            ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(bar, sel_registerName("addItem:"), item);
        }
    }
    ObjcId app = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
    if (app) ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(app, sel_registerName("setMainMenu:"), bar);
}
static void mac_menu_item_clicked(ObjcId self, ObjcSEL _cmd, ObjcId item) {
    (void)self; (void)_cmd;
    ObjcId rep = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))(item, sel_registerName("representedObject"));
    if (!rep) return;
    int id = (int)((long (*)(ObjcId, ObjcSEL))(objc_msgSend))(rep, sel_registerName("integerValue"));
    if (id == 0x6D) { request_host_quit(); return; }
    extern HWND g_main_hwnd_of(void);
    HWND mh = g_main_hwnd_of();
    if (mh) host_wndproc_guest(mh, WM_COMMAND, (WPARAM)id, 0);
}
/* SDL_RaiseWindow brings the app frontmost but leaves the window non-key
 * on macOS, and Cocoa then swallows mouse/key events (only window events
 * arrive) until the user clicks the title bar. Make the window key and
 * activate the app directly. */
static void mac_make_key(SDL_Window *w) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(w, &info) || !info.info.cocoa.window) return;
    ObjcId win = (ObjcId)info.info.cocoa.window;
    ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(win, sel_registerName("makeKeyAndOrderFront:"), (ObjcId)0);
    ObjcId app = ((ObjcId (*)(ObjcId, ObjcSEL))(objc_msgSend))((ObjcId)objc_getClass("NSApplication"),
                                               sel_registerName("sharedApplication"));
    if (app) ((void (*)(ObjcId, ObjcSEL, ObjcId))(objc_msgSend))(app, sel_registerName("activateIgnoringOtherApps:"), (ObjcId)1);
}
#endif

static void ensure_sdl(void) {
    if (g_sdl_ready) return;
    g_start_ms = now_ms();
    if (getenv("RECOMP_HEADLESS")) { g_headless = 1; SDL_SetHint(SDL_HINT_VIDEODRIVER, "dummy"); SDL_SetHint(SDL_HINT_AUDIODRIVER, "dummy"); }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) { fprintf(stderr, "[host] SDL_Init: %s\n", SDL_GetError()); g_sdl_ready = 1; return; }
    if (!g_headless) {
        g_sdlwin = SDL_CreateWindow("Oddballz", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCREEN_W, SCREEN_H, SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
        if (g_sdlwin) {
            if (getenv("RECOMP_LOG_INPUT")) fprintf(stderr, "[host] SDL window %p %dx%d\n", (void *)g_sdlwin, SCREEN_W, SCREEN_H);
            SDL_RaiseWindow(g_sdlwin);
#ifdef __APPLE__
            mac_make_key(g_sdlwin);
#endif
            g_sdlren = SDL_CreateRenderer(g_sdlwin, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
            if (g_sdlren) g_sdltex = SDL_CreateTexture(g_sdlren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCREEN_W, SCREEN_H);
        }
    }
    g_sdl_ready = 1;
#ifdef __APPLE__
    { extern HWND g_main_hwnd_of(void); HWND mh = g_main_hwnd_of(); Win *mw = win_get(mh); if (mw && mw->menu) mac_build_menu_bar(mw->menu); }
#endif
    host_init_screen_dc();
}
/* The engine polls the mouse and keyboard (GetCursorPos, GetAsyncKeyState) from
 * its own frame and drag loops instead of reading messages, and spins on them
 * until the button changes. SDL events were only drained from GetMessageA, so
 * while the guest sat in such a loop no real click or key could ever arrive. */
void host_pump_input(void) {
    if (!g_sdl_ready) ensure_sdl();
    pump_sdl();
    timers_pump();
}

static int draw_clip_r = 640;
static RECT win_screen_rect(Win *w);
static void fb_pixel(int x, int y, uint32_t c);
/* Which window a click lands on. Deeper wins (a control over its dialog), and
 * among equal depths the newest wins: the playpen's child (depth 2) used to
 * beat a modal dialog's own buttons (depth 1), so clicks meant for dialog 3001
 * went to the playpen behind it. A visible modal dialog additionally owns the
 * whole screen: nothing outside it may take the click. */
HWND host_mouse_target(int x, int y);
static HWND mouse_target(int x, int y) {
    HWND modal = 0;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        Win *w = &g_win[i];
        if (w->used && w->visible && GetPropA(w->h, "recomp.dlg")) modal = w->h;
    }
    HWND best = 0; int best_depth = -1; unsigned long best_seq = 0;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        Win *w = &g_win[i];
        if (!w->used || !w->visible) continue;
        /* A disabled control takes no clicks, and neither does a control inside
           a disabled window. The engine disables "Next" when the following
           page's template is absent, then depends on that click to do nothing;
           delivering it walked the engine to a template that does not exist. */
        if (!w->enabled) continue;
        if (modal && w->h != modal && w->parent != modal) continue;
        RECT r = win_screen_rect(w);
        if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) continue;
        int depth = 0; for (Win *q = w; q && q->parent; q = win_get(q->parent)) depth++;
        if (depth > best_depth || (depth == best_depth && w->seq > best_seq)) {
            best_depth = depth; best_seq = w->seq; best = w->h;
        }
    }
    return best;
}
HWND host_mouse_target(int x, int y) {
    win_lock();
    HWND r = mouse_target(x, y);
    win_unlock();
    if (getenv("ODD_TRACE_HIT")) {
        HWND modal = 0;
        for (int i = 0; i < MAX_WINDOWS; i++) { Win *w = &g_win[i];
            if (w->used && w->visible && GetPropA(w->h, "recomp.dlg")) modal = w->h; }
        fprintf(stderr, "[hit] (%d,%d) -> %p modal=%p\n", x, y, (void *)r, (void *)modal);
    }
    return r;
}

/* The top-level ancestor of a window. */
HWND host_root_window(HWND h) {
    win_lock();
    Win *w = win_get(h);
    while (w && w->parent) { w = win_get(w->parent); }
    HWND r = w ? w->h : h;
    win_unlock();
    return r;
}

/* Is a dialog with this template currently up? The scripted-input driver waits
 * on this rather than sleeping a guessed interval. */
HWND host_find_dialog(unsigned tmpl) {
    win_lock();
    HWND found = 0;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        Win *w = &g_win[i];
        if (!w->used) continue;
        HANDLE p = GetPropA(w->h, "recomp.dlg");
        if (getenv("ODD_TRACE_DLG")) fprintf(stderr, "[dlgscan] hwnd=%p used=%d vis=%d prop=%p tmpl=%u want=%u\n", (void*)w->h, w->used, w->visible, (void*)p, (unsigned)(uintptr_t)p, tmpl);
        if (!w->visible || !p) continue;
        if ((unsigned)(uintptr_t)p == tmpl) { found = w->h; break; }
    }
    win_unlock();
    return found;
}
static void draw_control(Win *w);

static void fb_clear(void) { for (size_t i = 0; i < (size_t)SCREEN_W * SCREEN_H; i++) g_fb[i] = 0xFF000000u; }
static int g_fb_cleared;

/* The screen DC's pixels ARE g_fb (host_init_screen_dc points d->px at it), so
 * the engine draws the playpen straight into this framebuffer through WinG and
 * GDI. Clearing here threw all of that away and left only the host-drawn dialog
 * controls, which is why every capture looked like a bare dialog on black.
 * Draw the dialog chrome over whatever the engine produced instead. */
static void draw_children(void) {
    if (getenv("ODD_SKIP_DLG_CHROME")) return;
    for (int i = 0; i < MAX_WINDOWS; i++)
        if (g_win[i].used && g_win[i].visible && GetPropA(g_win[i].h, "recomp.dlg")) {
            RECT r = win_screen_rect(&g_win[i]);
            for (int y = r.top; y < r.bottom; y++)
                for (int x = r.left; x < r.right; x++) fb_pixel(x, y, 0xC0C0C0);
        }
    for (int i = 0; i < MAX_WINDOWS; i++)
        if (g_win[i].used && g_win[i].visible && g_win[i].parent &&
            (g_win[i].style & WS_CHILD) && !(g_win[i].style & WS_POPUP) &&
            GetPropA(g_win[i].parent, "recomp.dlg"))
            draw_control(&g_win[i]);
}
static void present_frame(void);
int recomp_present_grab(uint8_t *dst, int dstw, int dsth, uint8_t pal[256 * 4]);
/* Dump every live window's id, rect and enabled state. The paint-time [ctl]
 * trace only runs when something invalidates, so a dialog that never repaints
 * is invisible to it; this walks the table directly. */
void host_dump_windows(void) {
    win_lock();
    for (int i = 0; i < MAX_WINDOWS; i++) if (g_win[i].used) {
        RECT r = win_screen_rect(&g_win[i]);
        fprintf(stderr, "[win] %p cls=%s id=%d parent=%p rect=%d,%d-%d,%d vis=%d en=%d '%s'\n",
                (void *)g_win[i].h, g_win[i].cls, g_win[i].id, (void *)g_win[i].parent,
                r.left, r.top, r.right, r.bottom, g_win[i].visible, g_win[i].enabled,
                g_win[i].title);
    }
    win_unlock();
}
void host_capture_now(void) {
    /* The engine's playpen lives in its own composited 8-bit frame (g_present)
       and is blitted to the screen DC; g_fb only ever receives host GDI. Grab
       the engine frame when there is one so a capture shows the playpen. */
    { uint8_t idx[SCREEN_W * SCREEN_H]; uint8_t pal[256 * 4];
      if (recomp_present_grab(idx, SCREEN_W, SCREEN_H, pal)) {
          for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
              int c = idx[i];
              g_fb[i] = 0xFF000000u | ((uint32_t)pal[c*4+2] << 16)
                      | ((uint32_t)pal[c*4+1] << 8) | pal[c*4+0];
          }
      } }
    draw_children();
    const char *cap = getenv("RECOMP_CAPTURE_DIR");
    if (!cap || !*cap) return;
    char path[PATH_MAX]; snprintf(path, sizeof path, "%s/frame000.bmp", cap);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    int w = SCREEN_W, h = SCREEN_H, row = w * 4;
    unsigned char head[54] = { 'B','M' };
    uint32_t fsz = 54 + (uint32_t)row * h;
    uint16_t one = 1;
    memcpy(head+2,&fsz,4); memcpy(head+10,&(uint32_t){54},4); memcpy(head+14,&(uint32_t){40},4);
    memcpy(head+18,&w,4); memcpy(head+22,&h,4); memcpy(head+26,&one,2); memcpy(head+28,&(uint16_t){32},2);
    fwrite(head,1,54,f);
    for (int y = h - 1; y >= 0; y--) fwrite(g_fb + (size_t)y * w, 4, (size_t)w, f);
    fclose(f);
}
static void present_frame(void) {
    if (!g_sdl_ready || !g_sdlren || !g_sdltex) {
        /* Headless: the engine's composited playpen frame (g_present) is the
           real output. Capture it so a headless run can be verified. */
        const char *cap = getenv("RECOMP_CAPTURE_DIR");
        if (g_sdl_ready && cap && *cap) {
            static int hn;
            if (hn % 120 == 0) host_capture_now();
            hn++;
        }
        return;
    }
    { const char *cap0 = getenv("RECOMP_CAPTURE_DIR");
      if (cap0 && *cap0) {
          static int caps;
          if (caps == 0) { char path[PATH_MAX]; snprintf(path, sizeof path, "%s/frame000.bmp", cap0);
              SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(g_fb, SCREEN_W, SCREEN_H, 32, SCREEN_W*4, SDL_PIXELFORMAT_ARGB8888);
              if (s) { SDL_SaveBMP(s, path); SDL_FreeSurface(s); } }
          caps++;
      } }
    { static uint64_t last; uint64_t now = now_ms();
      if (now - last < 16) return;
      last = now; }
    SDL_UpdateTexture(g_sdltex, NULL, g_fb, SCREEN_W * 4);
    SDL_RenderClear(g_sdlren); SDL_RenderCopy(g_sdlren, g_sdltex, NULL, NULL); SDL_RenderPresent(g_sdlren);
    const char *cap = getenv("RECOMP_CAPTURE_DIR");
    static int frame_no;
    if (cap && *cap) {
        /* Save an early frame (0) and one after the engine has painted, so a
           capture taken before the first WinG blit does not read black. */
        const char *cf = getenv("RECOMP_CAPTURE_FRAME");
        int want = cf ? atoi(cf) : 90;
        if (frame_no == 0 || frame_no == want) {
            char path[PATH_MAX]; snprintf(path, sizeof path, "%s/frame%03d.bmp", cap, frame_no);
            SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(g_fb, SCREEN_W, SCREEN_H, 32, SCREEN_W * 4, SDL_PIXELFORMAT_ARGB8888);
            if (s) { SDL_SaveBMP(s, path); SDL_FreeSurface(s); }
            if (getenv("RECOMP_CAPTURE_ENGINE")) {
                /* Also save the engine's own composited frame (g_present) so the
                   two can be compared: any difference is the host blit layer. */
                uint8_t idx[SCREEN_W * SCREEN_H]; uint8_t pal[256 * 4];
                extern int recomp_present_grab(uint8_t *, int, int, uint8_t *);
                if (recomp_present_grab(idx, SCREEN_W, SCREEN_H, pal)) {
                    static uint32_t eng[SCREEN_W * SCREEN_H];
                    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
                        int c = idx[i];
                        eng[i] = 0xFF000000u | ((uint32_t)pal[c*4+2] << 16)
                               | ((uint32_t)pal[c*4+1] << 8) | pal[c*4+0];
                    }
                    snprintf(path, sizeof path, "%s/engine%03d.bmp", cap, frame_no);
                    SDL_Surface *e = SDL_CreateRGBSurfaceWithFormatFrom(eng, SCREEN_W, SCREEN_H, 32, SCREEN_W * 4, SDL_PIXELFORMAT_ARGB8888);
                    if (e) { SDL_SaveBMP(e, path); SDL_FreeSurface(e); }
                }
            }
        }
        frame_no++;
    }
    const char *maxf = getenv("RECOMP_MAX_FRAMES");
    if (maxf) { static int n; if (++n >= atoi(maxf)) { fprintf(stderr, "[host] first frame presented / frame limit reached\n"); exit(0); } }
}

static void fb_pixel(int x, int y, uint32_t c) { if (x >= 0 && y >= 0 && x < SCREEN_W && y < SCREEN_H) g_fb[y * SCREEN_W + x] = 0xFF000000u | (c & 0xFFFFFFu); }
static void fb_rect(const RECT *r, uint32_t c) { if (!r) return; for (int y = r->top; y < r->bottom; y++) for (int x = r->left; x < r->right; x++) fb_pixel(x, y, c); }

static uint32_t dc_pixel(DC *d, int x, int y) {
    if (!d || !d->px) return 0;
    if (d->bpp == 8) return d->px[(size_t)y * d->pitch + x];
    if (d->bpp == 16) return ((uint16_t *)(d->px + (size_t)y * d->pitch))[x];
    if (d->bpp == 24) { uint8_t *p = d->px + (size_t)y * d->pitch + x * 3; return p[0] | p[1] << 8 | p[2] << 16; }
    return ((uint32_t *)(d->px + (size_t)y * d->pitch))[x];
}
static void dc_put(DC *d, int x, int y, uint32_t c) {
    if (!d || !d->px || x < 0 || y < 0 || x >= d->w || y >= d->hh_px) return;
    if (d->clip_on && (x < d->clip.left || x >= d->clip.right || y < d->clip.top || y >= d->clip.bottom)) return;
    if (d->bpp == 8) d->px[(size_t)y * d->pitch + x] = (uint8_t)c;
    else if (d->bpp == 16) ((uint16_t *)(d->px + (size_t)y * d->pitch))[x] = (uint16_t)c;
    else if (d->bpp == 24) { uint8_t *p = d->px + (size_t)y * d->pitch + x * 3; p[0] = (uint8_t)c; p[1] = (uint8_t)(c >> 8); p[2] = (uint8_t)(c >> 16); }
    else ((uint32_t *)(d->px + (size_t)y * d->pitch))[x] = c;
}

/* Minimal 8x8 font for host-drawn dialog controls. */
static const uint8_t g_font8[64][8] = {
 {0,0,0,0,0,0,0,0},{0x18,0x18,0x18,0x18,0x18,0,0x18,0},{0x6C,0x6C,0x24,0,0,0,0,0},
 {0x6C,0x6C,0xFE,0x6C,0xFE,0x6C,0x6C,0},{0x18,0x7E,0xC0,0x7C,0x06,0xFC,0x18,0},
 {0xC6,0xCC,0x18,0x30,0x60,0xCC,0x86,0},{0x38,0x6C,0x38,0x76,0xDC,0xCC,0x76,0},
 {0x30,0x30,0x60,0,0,0,0,0},{0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0},{0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0},
 {0,0x66,0x3C,0xFF,0x3C,0x66,0,0},{0,0x18,0x18,0x7E,0x18,0x18,0,0},{0,0,0,0,0,0x18,0x18,0x30},
 {0,0,0,0x7E,0,0,0,0},{0,0,0,0,0,0x18,0x18,0},{0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0},
 {0x7C,0xC6,0xCE,0xDE,0xF6,0xE6,0x7C,0},{0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0},
 {0x7C,0xC6,0x06,0x1C,0x30,0x66,0xFE,0},{0x7C,0xC6,0x06,0x3C,0x06,0xC6,0x7C,0},
 {0x1C,0x3C,0x6C,0xCC,0xFE,0x0C,0x0C,0},{0xFE,0xC0,0xFC,0x06,0x06,0xC6,0x7C,0},
 {0x3C,0x60,0xC0,0xFC,0xC6,0xC6,0x7C,0},{0xFE,0xC6,0x0C,0x18,0x30,0x30,0x30,0},
 {0x7C,0xC6,0xC6,0x7C,0xC6,0xC6,0x7C,0},{0x7C,0xC6,0xC6,0x7E,0x06,0x0C,0x78,0},
 {0,0x18,0x18,0,0,0x18,0x18,0},{0,0x18,0x18,0,0,0x18,0x18,0x30},
 {0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0},{0,0,0x7E,0,0x7E,0,0,0},
 {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0},{0x7C,0xC6,0x06,0x1C,0x30,0,0x30,0},
 {0x7C,0xC6,0xDE,0xFE,0xDE,0xC0,0x7C,0},{0x38,0x6C,0xC6,0xC6,0xFE,0xC6,0xC6,0},
 {0xFC,0xC6,0xC6,0xFC,0xC6,0xC6,0xFC,0},{0x3C,0x66,0xC0,0xC0,0xC0,0x66,0x3C,0},
 {0xF8,0xCC,0xC6,0xC6,0xC6,0xCC,0xF8,0},{0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xFE,0},
 {0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xC0,0},{0x3C,0x66,0xC0,0xCE,0xC6,0x66,0x3C,0},
 {0xC6,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0},{0x7E,0x18,0x18,0x18,0x18,0x18,0x7E,0},
 {0x1E,0x06,0x06,0x06,0x06,0xC6,0x7C,0},{0xC6,0xCC,0xD8,0xF0,0xD8,0xCC,0xC6,0},
 {0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xFE,0},{0xC6,0xEE,0xFE,0xFE,0xD6,0xC6,0xC6,0},
 {0xC6,0xE6,0xF6,0xDE,0xCE,0xC6,0xC6,0},{0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0},
 {0xFC,0xC6,0xC6,0xFC,0xC0,0xC0,0xC0,0},{0x7C,0xC6,0xC6,0xC6,0xD6,0xDE,0x7C,0},
 {0xFC,0xC6,0xC6,0xFC,0xD8,0xCC,0xC6,0},{0x7C,0xC6,0xC0,0x7C,0x06,0xC6,0x7C,0},
 {0xFE,0x18,0x18,0x18,0x18,0x18,0x18,0},{0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0},
 {0xC6,0xC6,0xC6,0xC6,0x6C,0x38,0x10,0},{0xC6,0xC6,0xC6,0xD6,0xFE,0xEE,0xC6,0},
 {0xC6,0x6C,0x38,0x10,0x38,0x6C,0xC6,0},{0xC6,0xC6,0x6C,0x38,0x10,0x10,0x10,0},
 {0xFE,0x06,0x0C,0x18,0x30,0x60,0xFE,0},{0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0},
 {0xC0,0x60,0x30,0x18,0x0C,0x06,0x02,0},{0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0},
 {0x10,0x38,0x6C,0xC6,0,0,0,0},{0,0,0,0,0,0,0,0xFF}
};
static void draw_text8(int x, int y, const char *s, uint32_t fg, uint32_t bg, int scale) {
    int x0 = x;
    for (; s && *s; s++, x += 8 * scale) {
        
        if (x + 8 * scale > draw_clip_r) break;
        unsigned c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z') c = c - 'a' + 'A';
        if (c < 32 || c > 95) c = 32;
        const uint8_t *g = g_font8[c - 32];
        for (int ry = 0; ry < 8; ry++)
            for (int rx = 0; rx < 8; rx++) {
                uint32_t col = (g[ry] & (0x80 >> rx)) ? fg : bg;
                for (int sy = 0; sy < scale; sy++)
                    for (int sx = 0; sx < scale; sx++)
                        fb_pixel(x + rx * scale + sx, y + ry * scale + sy, col);
            }
    }
}
static RECT win_screen_rect(Win *w) {
    RECT r = w->rect;
    for (Win *p = w; p && p->parent; ) { p = win_get(p->parent); if (!p) break; r.left += p->rect.left; r.top += p->rect.top; }
    return r;
}
static int g_shape_trace;
static void draw_control(Win *w) {
    if (!w) return;
    RECT r = win_screen_rect(w);
    if (getenv("ODD_TRACE_CTL")) { static int n; if (n++ < 400) fprintf(stderr, "[ctl] %s '%s' rect=%d,%d-%d,%d vis=%d id=%d enabled=%d\n", w->cls, w->title, r.left, r.top, r.right, r.bottom, w->visible, w->id, w->enabled); }
    uint32_t bg = 0xC0C0C0, fg = 0;
    for (int y = r.top; y < r.bottom; y++) for (int x = r.left; x < r.right; x++) fb_pixel(x, y, bg);
    if (!strcasecmp(w->cls, "Button")) {
        for (int x = r.left; x < r.right; x++) { fb_pixel(x, r.top, 0xFFFFFF); fb_pixel(x, r.bottom-1, 0x404040); }
        for (int y = r.top; y < r.bottom; y++) { fb_pixel(r.left, y, 0xFFFFFF); fb_pixel(r.right-1, y, 0x404040); }
    } else if (!strcasecmp(w->cls, "Edit")) {
        /* Sunken white field, the way Win16 drew one. */
        bg = 0xFFFFFF;
        for (int y = r.top; y < r.bottom; y++)
            for (int x = r.left; x < r.right; x++) fb_pixel(x, y, bg);
        for (int x = r.left; x < r.right; x++) { fb_pixel(x, r.top, 0x404040); fb_pixel(x, r.bottom-1, 0x404040); }
        for (int y = r.top; y < r.bottom; y++) { fb_pixel(r.left, y, 0x404040); fb_pixel(r.right-1, y, 0x404040); }
    }
    {  draw_clip_r = r.right - 1; }
    draw_text8(r.left + 6, r.top + (r.bottom - r.top - 8) / 2, w->title, fg, bg, 1);
    {  draw_clip_r = 640; }
}

static uint32_t dc_getbg(DC *d) { return d ? d->bk : 0; }

/* ---- windows ---- */
BOOL RegisterClassA(const WNDCLASSA *wc) {
    if (!wc || !wc->lpszClassName) { set_error(87); return FALSE; }
    Class *c = class_get(wc->lpszClassName);
    if (!c) { for (int i = 0; i < MAX_CLASSES; i++) if (!g_class[i].used) { c = &g_class[i]; c->used = 1; break; } }
    if (!c) { set_error(87); return FALSE; }
    snprintf(c->name, sizeof c->name, "%s", wc->lpszClassName); c->wc = *wc; return TRUE;
}
BOOL UnregisterClassA(LPCSTR name, HINSTANCE h) { (void)h; Class *c = class_get(name); if (c) c->used = 0; return TRUE; }
HWND CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR title, DWORD style, int x, int y, int w, int h, HWND parent, HMENU menu, HINSTANCE inst, LPVOID param) {
    (void)menu; (void)inst; (void)param;
    Class *c = class_get(cls);
    if (!c) { set_error(1407); return 0; }
    Win *win = NULL;
    for (int i = 0; i < MAX_WINDOWS; i++) if (!g_win[i].used) { win = &g_win[i]; memset(win, 0, sizeof *win); win->used = 1; break; }
    if (!win) { set_error(8); return 0; }
    win->h = next_handle(); win->visible = (style & WS_VISIBLE) != 0; win->enabled = 1; win->style = (LONG)style; win->exstyle = (LONG)ex;
    static unsigned long g_seq; win->seq = ++g_seq;
    win->is_child = parent != 0; win->parent = parent; win->id = (int)(uintptr_t)menu; win->menu = menu;
    if (!parent && menu) { extern void mac_build_menu_bar(HMENU); mac_build_menu_bar(menu); }
    win->wndproc = c->wc.lpfnWndProc;
    snprintf(win->title, sizeof win->title, "%s", title ? title : ""); snprintf(win->cls, sizeof win->cls, "%s", cls ? cls : "");
    if (x < 0 || x > 4096) x = 0;
    if (y < 0 || y > 4096) y = 0;
    if (w <= 0 || w > 4096) w = 640;
    if (h <= 0 || h > 4096) h = 480;
    win->rect.left = x; win->rect.top = y; win->rect.right = x + w; win->rect.bottom = y + h;
    win->client.left = win->client.top = 0; win->client.right = w; win->client.bottom = h;
    win->bg = c->wc.hbrBackground;
    /* the guest backend's window DC */
    for (int i = 0; i < MAX_DCS; i++) if (!g_dc[i].used) {
        DC *d = &g_dc[i]; memset(d, 0, sizeof *d); d->used = 1; d->h = next_handle(); d->hwnd = win->h;
        d->w = SCREEN_W; d->hh_px = SCREEN_H; d->bpp = 32; d->pitch = SCREEN_W * 4; d->px = (uint8_t *)g_fb; d->own_px = 0;
        d->bkmode = OPAQUE; d->text = 0; d->bk = 0xFFFFFF; d->rop2 = R2_COPYPEN; d->stretch = COLORONCOLOR; d->align = TA_LEFT | TA_TOP;
        win->dc = d->h; break;
    }
    /* WM_CREATE if the backend asks for it (recomp_game.create_message is set) */
    return win->h;
}
/* Visible top-level windows, most recently created first (Windows enumerates
 * top-down). Stops as soon as the callback returns FALSE. */
int host_enum_top(int (*fn)(HWND, LPARAM), LPARAM lp) {
    /* Newest first: EnumWindows goes top-down, and the simulation-input thread
       relies on it to pick the dialog rather than the game window behind it. */
    unsigned long seen[256]; int ns = 0;
    for (;;) {
        Win *best = NULL;
        for (int i = 0; i < MAX_WINDOWS; i++) {
            Win *w = &g_win[i];
            if (!w->used || !w->visible || w->parent) continue;
            int skip = 0;
            for (int k = 0; k < ns; k++) if (seen[k] == w->seq) { skip = 1; break; }
            if (skip) continue;
            if (!best || w->seq > best->seq) best = w;
        }
        if (!best) return 1;
        if (ns < (int)(sizeof seen / sizeof seen[0])) seen[ns++] = best->seq;
        if (!fn(best->h, lp)) return 0;
        if (ns >= (int)(sizeof seen / sizeof seen[0])) return 1;
    }
}

/* A dialog gives its first edit control the focus when it opens, which is how
 * the serial field receives typing. */
void host_focus_first_edit(HWND dlg) {
    for (int i = 0; i < MAX_WINDOWS; i++) {
        Win *w = &g_win[i];
        if (!w->used || !w->visible || w->parent != dlg) continue;
        if (!strcasecmp(w->cls, "Edit")) { g_focus = w->h; return; }
    }
}

void host_reap_dead(void) {
    for (int i = 0; i < MAX_WINDOWS; i++) if (!g_win[i].used) memset(&g_win[i], 0, sizeof g_win[i]);
}
BOOL DestroyWindow(HWND h) {
    Win *w = win_get(h); if (!w) return FALSE;
    /* Children die with their parent (Win32 semantics). Without this the
     * previous intro page's controls keep drawing over the next one. */
    for (int i = 0; i < MAX_WINDOWS; i++)
        if (g_win[i].used && g_win[i].parent == h) g_win[i].used = 0;
    queue_put(h, WM_DESTROY, 0, 0);
    win_lock(); w->used = 0; win_unlock();
    return TRUE;
}
BOOL InvalidateRect(HWND h, const RECT *r, BOOL e) { (void)r; (void)e; request_paint(h); return TRUE; }
BOOL ShowWindow(HWND h, int cmd) { Win *w = win_get(h); if (!w) return FALSE; if (cmd == SW_HIDE) w->visible = 0; else { w->visible = 1; request_paint(h); } if (cmd == SW_MAXIMIZE || cmd == SW_SHOWMAXIMIZED) w->zoomed = 1; return TRUE; }
BOOL IsWindow(HWND h) { return win_get(h) != NULL; }
BOOL IsWindowVisible(HWND h) { Win *w = win_get(h); return w && w->visible; }
BOOL IsIconic(HWND h) { Win *w = win_get(h); return w && w->iconic; }
BOOL IsZoomed(HWND h) { Win *w = win_get(h); return w && w->zoomed; }
BOOL IsChild(HWND p, HWND c) { Win *w = win_get(c); while (w && w->parent) { if (w->parent == p) return TRUE; w = win_get(w->parent); } return FALSE; }
HWND GetParent(HWND h) { Win *w = win_get(h); return w ? w->parent : 0; }
HWND GetAncestor(HWND h, UINT f) { (void)f; return h; }
HWND GetWindow(HWND h, UINT f) { (void)h; (void)f; return 0; }
HWND GetTopWindow(HWND h) { (void)h; for (int i = 0; i < MAX_WINDOWS; i++) if (g_win[i].used) return g_win[i].h; return 0; }
HWND ChildWindowFromPointEx(HWND h, POINT p, UINT f) {
    (void)f;
    Win *parent = win_get(h);
    if (!parent) return 0;
    HWND best = 0; int best_depth = -1;
    for (int i = 0; i < MAX_WINDOWS; i++) {
        Win *w = &g_win[i];
        if (!w->used || !w->visible) continue;
        /* direct or nested descendant of h */
        int depth = 0; Win *q = w;
        while (q && q->parent && q->parent != h) { q = win_get(q->parent); depth++; if (depth > 8) { q = NULL; break; } }
        if (!q || q->parent != h) continue;
        RECT r = win_screen_rect(w), pr = win_screen_rect(parent);
        int x = p.x + pr.left, y = p.y + pr.top;
        if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) continue;
        if (depth > best_depth) { best_depth = depth; best = w->h; }
    }
    return best;
}
BOOL GetClientRect(HWND h, RECT *r) { Win *w = win_get(h); if (!r) return FALSE; if (!w) { memset(r,0,sizeof *r); return FALSE; } *r = w->client; r->left = r->top = 0; return TRUE; }
BOOL GetWindowRect(HWND h, RECT *r) { Win *w = win_get(h); if (!r) return FALSE; if (!w) { memset(r,0,sizeof *r); return FALSE; } *r = w->rect; return TRUE; }
BOOL GetUpdateRect(HWND h, RECT *r, BOOL e) { (void)h; (void)e; if (r) memset(r, 0, sizeof *r); return FALSE; }
BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT *p) { Win *w = win_get(h); if (!w || !p) return FALSE; memset(p,0,sizeof *p); p->showCmd = w->visible ? SW_SHOWNORMAL : SW_HIDE; p->rcNormalPosition = w->rect; return TRUE; }
BOOL MoveWindow(HWND h, int x, int y, int ww, int hh, BOOL repaint) { (void)repaint; Win *w = win_get(h); if (!w) return FALSE; w->rect.left=x; w->rect.top=y; w->rect.right=x+ww; w->rect.bottom=y+hh; w->client=w->rect; w->client.left=w->client.top=0; return TRUE; }
BOOL SetWindowPos(HWND h, HWND after, int x, int y, int ww, int hh, UINT flags) { (void)after; Win *w = win_get(h); if (!w) return FALSE; if (!(flags & SWP_NOMOVE)) { w->rect.left=x; w->rect.top=y; w->rect.right=x+w->rect.right-w->rect.left; w->rect.bottom=y+w->rect.bottom-w->rect.top; } if (!(flags & SWP_NOSIZE)) { w->rect.right=w->rect.left+ww; w->rect.bottom=w->rect.top+hh; } return TRUE; }
BOOL ValidateRect(HWND h, const RECT *r) { (void)r; Win *w = win_get(h); if (w) w->paint_pending = 0; return TRUE; }
BOOL InvalidateRgn(HWND h, HRGN r, BOOL e) { (void)h; (void)r; (void)e; return TRUE; }
BOOL ValidateRgn(HWND h, HRGN r) { (void)h; (void)r; return TRUE; }
BOOL UpdateWindow(HWND h) { Win *w = win_get(h); if (w && w->paint_pending) { w->paint_pending = 0; queue_put(h, WM_PAINT, 0, 0); } return TRUE; }
int GetUpdateRgn(HWND h, HRGN r, BOOL e) { (void)h; (void)r; (void)e; return 0; }
int GetClassNameA(HWND h, char *out, int n) { Win *w = win_get(h); if (!w || !out || n <= 0) return 0; snprintf(out, n, "%s", w->cls); return (int)strlen(out); }
int GetWindowTextA(HWND h, char *out, int n) { Win *w = win_get(h); if (!w || !out || n <= 0) return 0; snprintf(out, n, "%s", w->title); return (int)strlen(out); }
BOOL SetWindowTextA(HWND h, LPCSTR s) { Win *w = win_get(h); if (!w) return FALSE; snprintf(w->title, sizeof w->title, "%s", s ? s : ""); return TRUE; }
LONG GetWindowLongA(HWND h, int idx) { Win *w = win_get(h); if (!w) return 0; switch (idx) { case GWL_STYLE: return w->style; case GWL_EXSTYLE: return w->exstyle; case GWL_WNDPROC: return (LONG)(uintptr_t)w->wndproc; case GWL_ID: return w->id; case GWL_HINSTANCE: return 0; default: return 0; } }
LONG SetWindowLongA(HWND h, int idx, LONG v) { Win *w = win_get(h); if (!w) return 0; if (idx == GWL_STYLE) { LONG old = w->style; w->style = v; return old; } if (idx == GWL_EXSTYLE) { LONG old = w->exstyle; w->exstyle = v; return old; } if (idx == GWL_WNDPROC) { WNDPROC old = w->wndproc; w->wndproc = (WNDPROC)(uintptr_t)v; return (LONG)(uintptr_t)old; } return 0; }
BOOL AdjustWindowRect(RECT *r, DWORD style, BOOL menu) { (void)style; (void)menu; if (r) { r->left -= 4; r->top -= 24; r->right += 4; r->bottom += 4; } return TRUE; }
BOOL AdjustWindowRectEx(RECT *r, DWORD style, BOOL menu, DWORD ex) { (void)ex; return AdjustWindowRect(r, style, menu); }
LRESULT DefWindowProcSetText(HWND h, UINT m, WPARAM w, LPARAM l);
LRESULT DefWindowProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    /* Typing into an edit control: what the serial dialog is for. The text
       lives in the window record, so appending and backspace are enough. */
    { Win *e = win_get(h);
      if (e && !strcasecmp(e->cls, "Edit")) {
          if (m == WM_CHAR) {
              size_t n = strlen(e->title);
              unsigned ch = (unsigned)w;
              if (ch == '\b') { if (n) e->title[n-1] = 0; }
              else if (ch >= 32 && ch < 127 && n + 1 < sizeof e->title) { e->title[n] = (char)ch; e->title[n+1] = 0; }
              return 0;
          }
          if (m == WM_SETTEXT || m == WM_GETTEXT) return DefWindowProcSetText(h, m, w, l);
          if (m == WM_KEYDOWN) {
              /* Typing arrives as WM_KEYDOWN from the scripted input thread and
                 from SDL for printable keys; accept both. */
              if (w == VK_BACK) { size_t n = strlen(e->title); if (n) e->title[n-1] = 0; return 0; }
              if (w >= 32 && w < 127) {
                  size_t n = strlen(e->title);
                  if (n + 1 < sizeof e->title) { e->title[n] = (char)w; e->title[n+1] = 0; }
                  return 0;
              }
          }
      } }
    (void)w;
    /* A standard button tells its parent it was pressed. Without this the
       engine's dialog procedure never sees a click on Next/OK/Exit. */
    if (m == WM_LBUTTONUP) {
        Win *b = win_get(h);
        if (b && b->enabled && b->parent && !strcasecmp(b->cls, "Button") && (b->style & BS_DEFPUSHBUTTON ||
            b->style & BS_PUSHBUTTON || !(b->style & 0x0F))) {
            SendMessageA(b->parent, WM_COMMAND, MAKEWPARAM((WORD)b->id, BN_CLICKED), (LPARAM)h);
        }
    }
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_NCCALCSIZE: return 0;
    case WM_GETMINMAXINFO: return 0;
    case WM_CLOSE: return 0;
    case WM_PAINT: return 0;
    default: (void)l; return 0;
    }
}
LRESULT DefWindowProcSetText(HWND h, UINT m, WPARAM w, LPARAM l) {
    Win *e = win_get(h);
    if (!e) return 0;
    if (m == WM_SETTEXT) { snprintf(e->title, sizeof e->title, "%s", l ? (const char *)l : ""); return 1; }
    if (m == WM_GETTEXT) {
        int n = (int)w; char *out = (char *)l;
        if (!out || n <= 0) return 0;
        for (int i = 0; i < n - 1 && e->title[i]; i++) out[i] = e->title[i];
        out[n-1 < (int)strlen(e->title) ? n-1 : (int)strlen(e->title)] = 0;
        return (LRESULT)strlen(out);
    }
    return 0;
}
UINT RegisterWindowMessageA(LPCSTR s) { if (!s) return 0; UINT a = 0xC000; for (const char *p = s; *p; p++) a = a * 31u + (uint8_t)*p; return 0xC000u | (a & 0x3FFFu); }
HANDLE GetPropA(HWND h, LPCSTR name) { for (int i = 0; i < MAX_PROPS; i++) if (g_prop[i].used && g_prop[i].h == h && name && strcasecmp(g_prop[i].name, name) == 0) return g_prop[i].val; return 0; }
BOOL SetPropA(HWND h, LPCSTR name, HANDLE v) { if (!name) return FALSE; for (int i = 0; i < MAX_PROPS; i++) if (g_prop[i].used && g_prop[i].h == h && strcasecmp(g_prop[i].name, name) == 0) { g_prop[i].val = v; return TRUE; } for (int i = 0; i < MAX_PROPS; i++) if (!g_prop[i].used) { g_prop[i].used = 1; g_prop[i].h = h; snprintf(g_prop[i].name, sizeof g_prop[i].name, "%s", name); g_prop[i].val = v; return TRUE; } return FALSE; }
HANDLE RemovePropA(HWND h, LPCSTR name) { for (int i = 0; i < MAX_PROPS; i++) if (g_prop[i].used && g_prop[i].h == h && name && strcasecmp(g_prop[i].name, name) == 0) { HANDLE v = g_prop[i].val; g_prop[i].used = 0; return v; } return 0; }

/* ---- input / messages ---- */
BOOL GetCursorPos(POINT *p) { if (!p) return FALSE; p->x = g_mouse_x; p->y = g_mouse_y; return TRUE; }
BOOL SetCursorPos(int x, int y) { g_mouse_x = x; g_mouse_y = y; return TRUE; }
BOOL ClientToScreen(HWND h, POINT *p) { Win *w = win_get(h); if (!w || !p) return FALSE; p->x += w->client.left; p->y += w->client.top; return TRUE; }
BOOL ScreenToClient(HWND h, POINT *p) { Win *w = win_get(h); if (!w || !p) return FALSE; p->x -= w->client.left; p->y -= w->client.top; return TRUE; }
BOOL MapWindowPoints(HWND a, HWND b, POINT *p, UINT n) { (void)a; (void)b; (void)p; (void)n; return TRUE; }
BOOL GetKeyState(int vk) { if (vk < 0 || vk > 255) return 0; return g_key_state[vk] ? 0x8000 : 0; }
BOOL GetAsyncKeyState(int vk) { return GetKeyState(vk); }
/* Real focus. The old version returned the first visible window, so a
 * keystroke always went to the main frame and never to the dialog's edit. */
HWND GetFocus(void) { if (g_focus && win_get(g_focus)) return g_focus; return 0; }
HWND SetFocus(HWND h) {
    HWND old = GetFocus();
    g_focus = win_get(h) ? h : 0;
    return old;
}
HWND GetActiveWindow(void) { return GetFocus(); }
HWND GetCapture(void) { return 0; }
HWND SetCapture(HWND h) { (void)h; return 0; }
BOOL ReleaseCapture(void) { return TRUE; }
HWND GetDesktopWindow(void) { return 0xFFFF; }
BOOL PostMessageA(HWND h, UINT m, WPARAM w, LPARAM l) { queue_put(h, m, w, l); return TRUE; }
LRESULT SendMessageA(HWND h, UINT m, WPARAM w, LPARAM l) {
    Win *win = win_get(h);
    if (win && win->wndproc && win->wndproc != DefWindowProc)
        return host_wndproc_guest(h, m, w, l);
    return DefWindowProc(h, m, w, l);
}
BOOL PeekMessageA(MSG *m, HWND h, UINT min, UINT max, UINT remove) {
    (void)h; (void)min; (void)max;
    ensure_sdl(); pump_sdl(); timers_pump();
    if (!queue_pop(m)) { present_frame(); return FALSE; }
    if (!remove) { qhead = (qhead + (int)(sizeof g_queue / sizeof g_queue[0]) - 1) % (int)(sizeof g_queue / sizeof g_queue[0]); }
    return TRUE;
}
BOOL GetMessageA(MSG *m, HWND h, UINT min, UINT max) {
    for (;;) {
        ensure_sdl(); pump_sdl(); timers_pump();
        if (queue_pop(m)) {
            /* A modal dialog must not consume the app's WM_QUIT: Win16's
             * DialogBox keeps pumping until EndDialog. */
            if (host_modal && m->message == WM_QUIT) continue;
            (void)h; (void)min; (void)max; return TRUE;
        }
        present_frame(); SDL_Delay(1);
        if (!g_running && queue_empty() && !host_modal) {
            if (getenv("RECOMP_LOG_GETMSG_QUIT")) {
                extern void dump_fn_ring(int);
                fprintf(stderr, "[getmsg] returning FALSE (g_running=%d modal=%d)\n",
                        g_running, host_modal);
                dump_fn_ring(40);
            }
            return FALSE;
        }
    }
}
BOOL TranslateMessage(const MSG *m) { (void)m; return TRUE; }
LRESULT DispatchMessageA(const MSG *m) {
    if (!m) return 0;
    Win *win = win_get(m->hwnd);
    if (win && m->message == WM_PAINT) win->paint_pending = 0;
    if (win && win->wndproc) return host_wndproc_guest(m->hwnd, m->message, m->wParam, m->lParam);
    return DefWindowProc(m->hwnd, m->message, m->wParam, m->lParam);
}
void PostQuitMessage(int code) { (void)code; queue_put(0, WM_QUIT, 0, 0); }
BOOL TranslateAcceleratorA(HWND h, HACCEL a, MSG *m) { (void)h; (void)a; (void)m; return FALSE; }
HACCEL CreateAcceleratorTableA(void *e, int n) { (void)e; (void)n; return 1; }
BOOL DestroyAcceleratorTable(HACCEL h) { (void)h; return TRUE; }

/* ---- timers ---- */
UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT ms, void (*proc)(HWND, UINT, UINT_PTR, DWORD)) {
    if (!id) id = g_next_timer++;
    for (int i = 0; i < MAX_TIMERS; i++) if (!g_timer[i].used) { g_timer[i].used = 1; g_timer[i].h = h; g_timer[i].id = id; g_timer[i].ms = ms; g_timer[i].proc = proc; g_timer[i].due = (uint32_t)now_ms() + ms; return id; }
    return 0;
}
BOOL KillTimer(HWND h, UINT_PTR id) { for (int i = 0; i < MAX_TIMERS; i++) if (g_timer[i].used && g_timer[i].h == h && g_timer[i].id == id) { g_timer[i].used = 0; return TRUE; } return FALSE; }
DWORD GetTickCount(void) { return (DWORD)now_ms(); }
void Sleep(DWORD ms) { SDL_Delay(ms); }

/* ---- menus ---- */
HMENU CreateMenu(void) { for (int i = 0; i < MAX_MENUS; i++) if (!g_menu[i].used) { memset(&g_menu[i],0,sizeof g_menu[i]); g_menu[i].used=1; g_menu[i].h=next_handle(); return g_menu[i].h; } return 0; }
HMENU CreatePopupMenu(void) { return CreateMenu(); }
static void menu_free_recursive(HMENU h) {
    Menu *m = menu_get(h); if (!m) return;
    for (int i = 0; i < m->nitems; i++) if (m->items[i].popup) menu_free_recursive(m->items[i].popup);
    m->used = 0;
}
BOOL DestroyMenu(HMENU h) { menu_free_recursive(h); return TRUE; }
HMENU GetMenu(HWND h) { Win *w = win_get(h); return w ? w->menu : 0; }
BOOL SetMenu(HWND h, HMENU m) { Win *w = win_get(h); if (w) { w->menu = m; if (!w->parent && m) { extern void mac_build_menu_bar(HMENU); mac_build_menu_bar(m); } } return TRUE; }
HMENU GetSystemMenu(HWND h, BOOL r) { (void)h; (void)r; return 0; }
HMENU GetSubMenu(HMENU h, int pos) { Menu *m = menu_get(h); return (m && pos >= 0 && pos < m->nitems) ? m->items[pos].popup : 0; }
int GetMenuItemCount(HMENU h) { Menu *m = menu_get(h); return m ? m->nitems : 0; }
UINT GetMenuItemID(HMENU h, int pos) { Menu *m = menu_get(h); return (m && pos >= 0 && pos < m->nitems) ? m->items[pos].id : (UINT)-1; }
UINT GetMenuState(HMENU h, UINT id, UINT f) { (void)h; (void)id; (void)f; return 0; }
BOOL AppendMenuA(HMENU h, UINT f, UINT_PTR id, LPCSTR s) {
    Menu *m = menu_get(h); if (!m || m->nitems >= 64) return FALSE;
    MenuItem *it = &m->items[m->nitems++];
    memset(it, 0, sizeof *it);
    it->id = (uint16_t)(uintptr_t)id; it->flags = (int)f;
    if (f & MF_POPUP) it->popup = (HMENU)(uintptr_t)id;
    snprintf(it->text, sizeof it->text, "%s", s ? s : "");
    return TRUE;
}
BOOL InsertMenuA(HMENU h, UINT p, UINT f, UINT_PTR id, LPCSTR s) {
    Menu *m = menu_get(h); if (!m || m->nitems >= 64) return FALSE;
    if (p >= (UINT)m->nitems) return AppendMenuA(h, f, id, s);
    memmove(&m->items[p + 1], &m->items[p], (m->nitems - p) * sizeof(MenuItem));
    MenuItem *it = &m->items[p]; memset(it, 0, sizeof *it);
    it->id = (uint16_t)(uintptr_t)id; it->flags = (int)f;
    if (f & MF_POPUP) it->popup = (HMENU)(uintptr_t)id;
    snprintf(it->text, sizeof it->text, "%s", s ? s : "");
    m->nitems++; return TRUE;
}
BOOL ModifyMenuA(HMENU h, UINT p, UINT f, UINT_PTR id, LPCSTR s) {
    Menu *m = menu_get(h); if (!m || p >= (UINT)m->nitems) return FALSE;
    MenuItem *it = &m->items[p]; it->id = (uint16_t)(uintptr_t)id; it->flags = (int)f;
    if (f & MF_POPUP) it->popup = (HMENU)(uintptr_t)id;
    snprintf(it->text, sizeof it->text, "%s", s ? s : ""); return TRUE;
}
BOOL RemoveMenu(HMENU h, UINT p, UINT f) {
    Menu *m = menu_get(h); if (!m || p >= (UINT)m->nitems) return FALSE;
    if ((f & MF_BYPOSITION) || f == 0) {
        memmove(&m->items[p], &m->items[p + 1], (m->nitems - p - 1) * sizeof(MenuItem)); m->nitems--;
    } return TRUE;
}
BOOL DeleteMenu(HMENU h, UINT p, UINT f) { return RemoveMenu(h, p, f); }
BOOL CheckMenuItem(HMENU h, UINT id, UINT f) { (void)h; (void)id; (void)f; return 0; }
BOOL EnableMenuItem(HMENU h, UINT id, UINT f) { (void)h; (void)id; (void)f; return 0; }
BOOL DrawMenuBar(HWND h) { (void)h; return TRUE; }

/* ---- colors/stock objects ---- */
COLORREF GetSysColor(int i) {
    switch (i) { case COLOR_WINDOW: case COLOR_BTNFACE: return 0xC0C0C0; case COLOR_WINDOWTEXT: case COLOR_BTNTEXT: case COLOR_MENUTEXT: return 0; case COLOR_HIGHLIGHT: return 0x000080; case COLOR_HIGHLIGHTTEXT: return 0xFFFFFF; case COLOR_GRAYTEXT: return 0x808080; default: return 0xC0C0C0; }
}
HBRUSH GetSysColorBrush(int i) { static HBRUSH stock[32]; int k = i & 31; if (!stock[k]) stock[k] = next_handle(); return stock[k]; }
BOOL SetSysColors(int n, const INT *idx, const COLORREF *c) { (void)n; (void)idx; (void)c; return TRUE; }
int GetSystemMetrics(int i) { if (i == SM_CXSCREEN) return SCREEN_W; if (i == SM_CYSCREEN) return SCREEN_H; if (i == SM_SWAPBUTTON) return 0; return 0; }
BOOL SystemParametersInfoA(UINT a, UINT b, void *p, UINT f) { (void)a; (void)b; (void)f; if (p) memset(p, 0, sizeof(RECT)); return TRUE; }
HCURSOR LoadCursorA(HINSTANCE i, LPCSTR n) { (void)i; (void)n; static HCURSOR c; if (!c) c = next_handle(); return c; }
BOOL SetCursor(HCURSOR c) { (void)c; return TRUE; }
int MessageBoxA(HWND h, LPCSTR t, LPCSTR c, UINT f) { (void)h; (void)f; fprintf(stderr, "[MessageBox] \"%s\" | \"%s\"\n", c ? c : "", t ? t : ""); return IDOK; }
UINT GlobalAddAtomA(LPCSTR s) { if (!s) return 0; UINT a = g_next_atom++; return a; }
UINT GlobalDeleteAtom(UINT a) { (void)a; return 0; }

/* ---- GDI ---- */
/* A window's DC: the main frame IS the screen, so its DC must wrap g_fb.
 * Without this the engine WinG-blitted the playpen into a private 32bpp buffer
 * that nothing ever presented or captured (the blits targeted 0x4000000d, not
 * the screen DC), so the playpen never appeared in a frame or on the display. */
HDC GetDC(HWND h) {
    Win *w = win_get(h);
    if (!w) return 0;
    /* A top-level window's DC IS the display surface, whatever private DC it
       was handed earlier. This game blits its whole frame to the playpen
       window's DC; when that was a private 32bpp buffer the output reached
       neither the screen nor the capture, and the playpen never appeared. */
    if (!w->parent && g_screen_dc) { w->dc = g_screen_dc; return g_screen_dc; }
    if (w->dc) return w->dc;
    return g_screen_dc;
}
HDC GetWindowDC(HWND h) { return GetDC(h); }
int ReleaseDC(HWND h, HDC d) { (void)h; (void)d; return 1; }
HDC CreateCompatibleDC(HDC base) {
    (void)base;
    for (int i = 0; i < MAX_DCS; i++) if (!g_dc[i].used) { DC *d=&g_dc[i]; memset(d,0,sizeof *d); d->used=1; d->h=next_handle(); d->bpp=32; d->bkmode=OPAQUE; d->text=0; d->bk=0xFFFFFF; d->rop2=R2_COPYPEN; d->stretch=COLORONCOLOR; d->align=TA_LEFT|TA_TOP; return d->h; } return 0;
}
HDC CreateDC(LPCSTR drv, LPCSTR dev, LPCSTR port, const void *dm) { (void)drv; (void)dev; (void)port; (void)dm; return CreateCompatibleDC(0); }
void host_dc_report(unsigned h);
void host_dc_report(unsigned h) {
    DC *d = dc_get((HDC)h);
    if (!d) { fprintf(stderr, "[dc] %04X <none>\n", h); return; }
    fprintf(stderr, "[dc] %04X px=%p is_fb=%d w=%d h=%d screen=%d\n",
        h, (void*)d->px, d->px == (uint8_t*)g_fb, d->w, d->hh_px, d->screen);
}
BOOL DeleteDC(HDC h) { DC *d = dc_get(h); if (!d) return FALSE; if (d->own_px) free(d->px); d->used = 0; return TRUE; }
BOOL DeleteObject(HGDIOBJ h) { Bitmap *b = bmp_get(h); if (b) { if (b->own) free(b->px); b->used = 0; return TRUE; } Font *f = font_get(h); if (f) { if (f->ttf) TTF_CloseFont(f->ttf); f->used = 0; return TRUE; } DC *d = dc_get(h); if (d) return DeleteDC(h); return TRUE; }
HGDIOBJ SelectObject(HDC h, HGDIOBJ o) {
    DC *d = dc_get(h); if (!d) return 0;
    Bitmap *b = bmp_get(o);
    if (b) { HGDIOBJ old = d->bmp; d->bmp = o; d->px = b->px; d->w = b->w; d->hh_px = b->hh_px; d->pitch = b->pitch; d->bpp = b->bpp; return old; }
    Font *f = font_get(o); if (f) { HFONT old = d->font; d->font = o; return old; }
    if (o <= 32) return 0;
    if (o == GetStockObject(NULL_BRUSH) || o == GetStockObject(BLACK_BRUSH)) { HBRUSH old = d->brush; d->brush = o; return old; }
    return 0;
}
int GetObjectA(HGDIOBJ h, int n, void *p) {
    Bitmap *b = bmp_get(h); if (b && p && n >= (int)sizeof(BITMAP)) { BITMAP *bm = p; bm->bmType=0; bm->bmWidth=b->w; bm->bmHeight=b->hh_px; bm->bmWidthBytes=(uint32_t)b->pitch; bm->bmPlanes=1; bm->bmBitsPixel=(uint16_t)b->bpp; bm->bmBits=b->px; return sizeof(BITMAP); }
    Font *f = font_get(h); if (f && p && n >= (int)sizeof(LOGFONTA)) { LOGFONTA *lf=p; memset(lf,0,sizeof *lf); lf->lfHeight = -f->ptsize; lf->lfWeight=f->weight; lf->lfItalic=f->italic; lf->lfUnderline=f->underline; snprintf(lf->lfFaceName,sizeof lf->lfFaceName,"%s",f->face); return sizeof(LOGFONTA); }
    return 0;
}
HBRUSH CreateSolidBrush(COLORREF c) { HBRUSH h = next_handle(); (void)c; return h; }
HPEN CreatePen(int s, int w, COLORREF c) { (void)s; (void)w; (void)c; return next_handle(); }
HBRUSH CreateBrushIndirect(const LOGBRUSH *lb) { (void)lb; return next_handle(); }
HBRUSH CreateDIBPatternBrushPt(const void *p, UINT t) { (void)p; (void)t; return next_handle(); }
HPALETTE CreatePalette(const LOGPALETTE *p) { (void)p; return next_handle(); }
HPALETTE SelectPalette(HDC h, HPALETTE p, BOOL f) { (void)h; (void)p; (void)f; return 0; }
UINT RealizePalette(HDC h) { (void)h; return 0; }
HBITMAP CreateBitmap(int w, int h, UINT planes, UINT bpp, const void *bits) { return CreateBitmapIndirect(&(BITMAP){0, w, h, (uint32_t)((w * bpp + 7) / 8), (uint16_t)planes, (uint16_t)bpp, (uint8_t *)bits}); }
HBITMAP CreateBitmapIndirect(const BITMAP *bm) {
    if (!bm) return 0;
    for (int i = 0; i < MAX_BITMAPS; i++) if (!g_bmp[i].used) {
        Bitmap *b=&g_bmp[i]; memset(b,0,sizeof *b); b->used=1; b->hh_px=next_handle(); b->w=bm->bmWidth; b->hh_px=bm->bmHeight; b->bpp=bm->bmBitsPixel ? bm->bmBitsPixel : 1; b->pitch=(int)bm->bmWidthBytes; b->px=(uint8_t*)calloc((size_t)(b->pitch ? b->pitch : (b->w * b->bpp + 7)/8) * b->hh_px, 1); b->own=1;
        if (bm->bmBits && b->px) memcpy(b->px, bm->bmBits, (size_t)(b->pitch ? b->pitch : (b->w * b->bpp + 7)/8) * b->hh_px);
        b->topdown = 0; return b->hh_px;
    }
    return 0;
}
HBITMAP CreateCompatibleBitmap(HDC h, int w, int hh) { (void)h; for (int i=0;i<MAX_BITMAPS;i++) if (!g_bmp[i].used) { Bitmap *b=&g_bmp[i]; memset(b,0,sizeof *b); b->used=1; b->hh_px=next_handle(); b->w=w; b->hh_px=hh; b->bpp=8; b->pitch=(w+3)&~3; b->px=(uint8_t*)calloc((size_t)b->pitch*hh,1); b->own=1; return b->hh_px; } return 0; }
HBITMAP CreateDIBitmap(HDC h, const BITMAPINFOHEADER *bi, DWORD init, const void *bits, const BITMAPINFO *bmi, UINT usage) { (void)h; (void)init; (void)bits; (void)bmi; (void)usage; if (!bi) return 0; BITMAP bm = {0, bi->biWidth, bi->biHeight, (uint32_t)((bi->biWidth * bi->biBitCount + 7) / 8), 1, (uint16_t)bi->biBitCount, NULL}; return CreateBitmapIndirect(&bm); }
HBITMAP CreateDIBSection(HDC h, const BITMAPINFO *bi, UINT usage, void **bits, HANDLE s, DWORD off) { (void)h; (void)usage; (void)s; (void)off; if (!bi) return 0; BITMAP bm = {0, bi->bmiHeader.biWidth, bi->bmiHeader.biHeight, (uint32_t)((bi->bmiHeader.biWidth * bi->bmiHeader.biBitCount + 7) / 8), 1, bi->bmiHeader.biBitCount, NULL}; HBITMAP r = CreateBitmapIndirect(&bm); if (bits) { Bitmap *b = bmp_get(r); *bits = b ? b->px : NULL; } return r; }
int GetBitmapBits(HBITMAP h, LONG n, void *p) { Bitmap *b = bmp_get(h); if (!b || !p || n <= 0) return 0; size_t m = (size_t)b->pitch * b->hh_px; if ((size_t)n < m) m = (size_t)n; memcpy(p, b->px, m); return (int)m; }
int SetBitmapBits(HBITMAP h, DWORD n, const void *p) { Bitmap *b = bmp_get(h); if (!b || !p) return 0; size_t m = (size_t)b->pitch * b->hh_px; if (n < m) m = n; memcpy(b->px, p, m); return (int)m; }
HDC CreateCompatibleDC(HDC);
static Bitmap *dc_ensure_bmp(DC *d, int w, int hh) {
    if (d->bmp) return bmp_get(d->bmp);
    for (int i = 0; i < MAX_BITMAPS; i++) if (!g_bmp[i].used) {
        Bitmap *b=&g_bmp[i]; memset(b,0,sizeof *b); b->used=1; b->hh_px=next_handle(); b->w=w; b->hh_px=hh; b->bpp=8; b->pitch=(w+3)&~3; b->px=(uint8_t*)calloc((size_t)b->pitch*hh,1); b->own=1;
        d->bmp = b->h; d->px = b->px; d->w = w; d->hh_px = hh; d->pitch = b->pitch; d->bpp = 8; return b;
    }
    return NULL;
}
static void blit(DC *dst, int xd, int yd, int wd, int hd, Bitmap *src, int xs, int ys, int ws, int hs) {
    if (!dst || !src) return;
    int sh = src->hh_px < 0 ? -src->hh_px : src->hh_px;
    for (int y = 0; y < hd; y++) for (int x = 0; x < wd; x++) {
        int sx = xs + (ws > 0 ? x * ws / (wd ? wd : 1) : 0), sy = ys + (hs > 0 ? y * hs / (hd ? hd : 1) : 0);
        if (sx < 0 || sy < 0 || sx >= src->w || sy >= sh) continue;
        int ry = src->topdown ? sy : sh - 1 - sy;
        uint32_t c;
        if (src->bpp == 8) {
            unsigned idx = src->px[(size_t)ry * src->pitch + sx];
            c = src->ctab ? src->ctab[idx & 0xFF] : idx;
        }
        else if (src->bpp == 16) c = ((uint16_t *)(src->px + (size_t)ry * src->pitch))[sx];
        else if (src->bpp == 24) { uint8_t *p = src->px + (size_t)ry * src->pitch + sx * 3; c = p[0] | p[1] << 8 | p[2] << 16; }
        else c = ((uint32_t *)(src->px + (size_t)ry * src->pitch))[sx];
        dc_put(dst, xd + x, yd + y, c);
    }
}
BOOL BitBlt(HDC hd, int xd, int yd, int w, int hh, HDC hs, int xs, int ys, DWORD rop) { (void)rop; DC *d = dc_get(hd), *s = dc_get(hs); Bitmap *sb = s ? bmp_get(s->bmp) : NULL; if (!d || !sb) return FALSE; blit(d, xd, yd, w, hh, sb, xs, ys, w, hh); return TRUE; }
BOOL StretchBlt(HDC hd, int xd, int yd, int wd, int hd_, HDC hs, int xs, int ys, int ws, int hs_, DWORD rop) { (void)rop; DC *d = dc_get(hd), *s = dc_get(hs); Bitmap *sb = s ? bmp_get(s->bmp) : NULL; if (!d || !sb) return FALSE; blit(d, xd, yd, wd, hd_, sb, xs, ys, ws, hs_); return TRUE; }
/* 8-bit DIBs (the engine's WinG surfaces) carry their colours in bmiColors;
   writing the raw index into the 32-bit screen framebuffer gave 0x00000000-
   0x000000FF, i.e. a black window. Expand through the table here. */
static void dib_table(uint32_t tab[256], const BITMAPINFO *bi, const void *bits, UINT usage, DC *d, int *ncol) {
    (void)bits; (void)d;
    int bpp = bi->bmiHeader.biBitCount, n = 1 << (bpp > 8 ? 8 : bpp);
    memset(tab, 0, 256 * sizeof *tab);
    if (usage == DIB_PAL_COLORS && bpp <= 8) {
        /* With DIB_PAL_COLORS bmiColors is a WORD index array, not colour
           entries; the host has no realized-palette table, so pass the index
           through rather than misread the array as RGBQUADs. */
        for (int c = 0; c < n && c < 256; c++) tab[c] = 0xFF000000u | (uint32_t)c;
    } else {
        for (int c = 0; c < n && c < 256; c++)
            tab[c] = 0xFF000000u | ((uint32_t)bi->bmiColors[c].rgbRed << 16) | ((uint32_t)bi->bmiColors[c].rgbGreen << 8) | bi->bmiColors[c].rgbBlue;
    }
    *ncol = n;
}
int StretchDIBits(HDC hd, int xd, int yd, int wd, int hd_, int xs, int ys, int ws, int hs_, const void *bits, const BITMAPINFO *bi, UINT usage, DWORD rop) {
    (void)rop;
    DC *d = dc_get(hd); if (!d || !bits || !bi) return 0;
    int bpp = bi->bmiHeader.biBitCount;
    Bitmap tmp = {0}; tmp.used=1; tmp.w=bi->bmiHeader.biWidth; tmp.hh_px=abs(bi->bmiHeader.biHeight); tmp.bpp=bpp; tmp.pitch=((tmp.w * bpp + 31)/32)*4; tmp.px=(uint8_t*)bits; tmp.topdown = bi->bmiHeader.biHeight < 0;
    uint32_t tab[256];
    if (bpp <= 8) { dib_table(tab, bi, bits, usage, d, &tmp.ncol); tmp.ctab = tab; }
    blit(d, xd, yd, wd, hd_, &tmp, xs, ys, ws, hs_);
    return abs(tmp.hh_px);
}
int SetDIBitsToDevice(HDC hd, int xd, int yd, DWORD wd, DWORD hh, int xs, int ys, UINT start, UINT lines, const void *bits, const BITMAPINFO *bi, UINT usage) {
    (void)start; (void)lines;
    DC *d = dc_get(hd); if (!d || !bits || !bi) return 0;
    int bpp = bi->bmiHeader.biBitCount;
    Bitmap tmp = {0}; tmp.used=1; tmp.w=bi->bmiHeader.biWidth; tmp.hh_px=abs(bi->bmiHeader.biHeight); tmp.bpp=bpp; tmp.pitch=((tmp.w * bpp + 31)/32)*4; tmp.px=(uint8_t*)bits; tmp.topdown = bi->bmiHeader.biHeight < 0;
    uint32_t tab[256];
    if (bpp <= 8) { dib_table(tab, bi, bits, usage, d, &tmp.ncol); tmp.ctab = tab; }
    blit(d, xd, yd, (int)wd, (int)hh, &tmp, xs, ys, (int)wd, (int)hh);
    return (int)hh;
}
int SetDIBits(HDC hd, HBITMAP hb, UINT start, UINT lines, const void *bits, const BITMAPINFO *bi, UINT usage) { (void)hd; (void)hb; (void)start; (void)lines; (void)bits; (void)bi; (void)usage; return (int)lines; }
int GetDIBits(HDC hd, HBITMAP hb, UINT start, UINT lines, void *bits, BITMAPINFO *bi, UINT usage) { (void)hd; (void)hb; (void)start; (void)lines; (void)bits; (void)bi; (void)usage; return 0; }
BOOL PatBlt(HDC h, int x, int y, int w, int hh, DWORD rop) { (void)rop; DC *d=dc_get(h); if (!d) return FALSE; for (int yy=y; yy<y+hh; yy++) for (int xx=x; xx<x+w; xx++) dc_put(d,xx,yy,d->bk); return TRUE; }
BOOL FillRect(HDC h, const RECT *r, HBRUSH b) { (void)b; DC *d=dc_get(h); if (!d || !r) return FALSE; for (int y=r->top;y<r->bottom;y++) for (int x=r->left;x<r->right;x++) dc_put(d,x,y,d->bk); return TRUE; }
BOOL FrameRect(HDC h, const RECT *r, HBRUSH b) { (void)h; (void)r; (void)b; return TRUE; }
BOOL InvertRect(HDC h, const RECT *r) { (void)h; (void)r; return TRUE; }
BOOL DrawFocusRect(HDC h, const RECT *r) { (void)h; (void)r; return TRUE; }
BOOL Rectangle(HDC h, int l, int t, int r, int b) { DC *d=dc_get(h); if (!d) return FALSE; for (int x=l;x<r;x++) { dc_put(d,x,t,d->text); dc_put(d,x,b-1,d->text); } for (int y=t;y<b;y++) { dc_put(d,l,y,d->text); dc_put(d,r-1,y,d->text); } return TRUE; }
BOOL Ellipse(HDC h, int l, int t, int r, int b) { if (getenv("ODD_TRACE_SHAPE")) fprintf(stderr,"[shape] ellipse hdc=%p %d,%d-%d,%d bk=%06X\n",(void*)h,l,t,r,b,dc_get(h)?dc_get(h)->bk:0); return TRUE; }
BOOL Polygon(HDC h, const POINT *p, int n) { if (getenv("ODD_TRACE_SHAPE")) { DC *d=dc_get(h); fprintf(stderr,"[shape] polygon hdc=%p n=%d bk=%06X pts",(void*)h,n,d?d->bk:0); for(int i=0;i<n&&i<8;i++) fprintf(stderr," %d,%d",p[i].x,p[i].y); fprintf(stderr,"\n"); } return TRUE; }
BOOL MoveToEx(HDC h, int x, int y, POINT *p) { (void)h; if (p) { p->x=x; p->y=y; } return TRUE; }
BOOL LineTo(HDC h, int x, int y) { if (getenv("ODD_TRACE_SHAPE")) fprintf(stderr,"[shape] lineto hdc=%p %d,%d bk=%06X\n",(void*)h,x,y,dc_get(h)?dc_get(h)->bk:0); return TRUE; }
COLORREF SetPixel(HDC h, int x, int y, COLORREF c) { DC *d=dc_get(h); if (!d) return CLR_INVALID; dc_put(d,x,y,c); return c; }
COLORREF GetPixel(HDC h, int x, int y) { DC *d=dc_get(h); return d ? dc_pixel(d,x,y) : CLR_INVALID; }
COLORREF SetBkColor(HDC h, COLORREF c) { DC *d=dc_get(h); if (!d) return 0; COLORREF o=d->bk; d->bk=c; return o; }
COLORREF GetBkColor(HDC h) { DC *d=dc_get(h); return d ? d->bk : 0; }
int SetBkMode(HDC h, int m) { DC *d=dc_get(h); if (!d) return 0; int o=d->bkmode; d->bkmode=m; return o; }
int GetBkMode(HDC h) { DC *d=dc_get(h); return d ? d->bkmode : 0; }
COLORREF SetTextColor(HDC h, COLORREF c) { DC *d=dc_get(h); if (!d) return 0; COLORREF o=d->text; d->text=c; return o; }
COLORREF GetTextColor(HDC h) { DC *d=dc_get(h); return d ? d->text : 0; }
int SetTextAlign(HDC h, UINT a) { DC *d=dc_get(h); if (!d) return 0; int o=d->align; d->align=(int)a; return o; }
UINT GetTextAlign(HDC h) { DC *d=dc_get(h); return d ? (UINT)d->align : 0; }
BOOL TextOutA(HDC h, int x, int y, LPCSTR s, int n) { (void)h; (void)x; (void)y; (void)s; (void)n; return TRUE; }
BOOL ExtTextOutA(HDC h, int x, int y, UINT o, const RECT *r, LPCSTR s, UINT n, const int *d) { (void)h; (void)x; (void)y; (void)o; (void)r; (void)s; (void)n; (void)d; return TRUE; }
int DrawTextA(HDC h, LPCSTR s, int n, RECT *r, UINT f) { (void)h; (void)s; (void)n; (void)r; (void)f; return 0; }
BOOL GetTextExtentPoint32A(HDC h, LPCSTR s, int n, SIZE *sz) { (void)h; if (sz) { sz->cx = n * 8; sz->cy = 14; } (void)s; return TRUE; }
BOOL GetTextMetricsA(HDC h, TEXTMETRICA *tm) { (void)h; if (!tm) return FALSE; memset(tm,0,sizeof *tm); tm->tmHeight=14; tm->tmAscent=11; tm->tmDescent=3; tm->tmAveCharWidth=8; tm->tmMaxCharWidth=16; return TRUE; }
int EnumFontFamiliesExA(HDC h, const LOGFONTA *lf, int (*cb)(const LOGFONTA *, const TEXTMETRICA *, DWORD, LPARAM), LPARAM p, DWORD f) { (void)h; (void)lf; (void)cb; (void)p; (void)f; return 1; }
int AddFontResourceExA(LPCSTR f, DWORD a, void *r) { (void)f; (void)a; (void)r; return 1; }
BOOL RemoveFontResourceExA(LPCSTR f, DWORD a, void *r) { (void)f; (void)a; (void)r; return TRUE; }
HFONT CreateFontA(int h, int w, int esc, int ori, int weight, DWORD italic, DWORD under, DWORD strike, DWORD set, DWORD outp, DWORD clipp, DWORD qual, DWORD pitch, LPCSTR face) {
    (void)w; (void)esc; (void)ori; (void)strike; (void)set; (void)outp; (void)clipp; (void)qual; (void)pitch;
    for (int i=0;i<MAX_FONTS;i++) if (!g_font[i].used) { Font *f=&g_font[i]; memset(f,0,sizeof *f); f->used=1; f->h=next_handle(); f->ptsize=h<0?-h:h; f->weight=weight; f->italic=italic!=0; f->underline=under!=0; snprintf(f->face,sizeof f->face,"%s",face?face:""); return f->h; } return 0;
}
HFONT CreateFontIndirectA(const LOGFONTA *lf) { if (!lf) return 0; return CreateFontA(lf->lfHeight, lf->lfWidth, lf->lfEscapement, lf->lfOrientation, lf->lfWeight, lf->lfItalic, lf->lfUnderline, lf->lfStrikeOut, lf->lfCharSet, lf->lfOutPrecision, lf->lfClipPrecision, lf->lfQuality, lf->lfPitchAndFamily, lf->lfFaceName); }
HGDIOBJ GetStockObject(int i) { static HGDIOBJ stock[32]; int k=i&31; if (!stock[k]) stock[k]=next_handle(); return stock[k]; }
int SaveDC(HDC h) { DC *d=dc_get(h); if (!d) return 0; int n=d->nsave; if (n<16) { d->saved[n]=1; d->nsave++; } return n+1; }
BOOL RestoreDC(HDC h, int n) { DC *d=dc_get(h); if (!d) return FALSE; if (n>0 && n<=d->nsave) d->nsave=n-1; return TRUE; }
int SetMapMode(HDC h, int m) { (void)h; return m; }
int GetMapMode(HDC h) { (void)h; return MM_TEXT; }
BOOL SetViewportOrgEx(HDC h, int x, int y, POINT *p) { (void)h; if (p) { p->x=x; p->y=y; } return TRUE; }
BOOL SetWindowOrgEx(HDC h, int x, int y, POINT *p) { (void)h; (void)x; (void)y; if (p) { p->x=0; p->y=0; } return TRUE; }
BOOL OffsetViewportOrgEx(HDC h, int x, int y, POINT *p) { (void)h; (void)x; (void)y; if (p) { p->x=0; p->y=0; } return TRUE; }
BOOL ScaleViewportExtEx(HDC h, int a, int b, int c, int d, SIZE *s) { (void)h; (void)a;(void)b;(void)c;(void)d; if (s) { s->cx=1; s->cy=1; } return TRUE; }
BOOL DPtoLP(HDC h, POINT *p, int n) { (void)h; (void)p; (void)n; return TRUE; }
BOOL LPtoDP(HDC h, POINT *p, int n) { (void)h; (void)p; (void)n; return TRUE; }
int GetDeviceCaps(HDC h, int i) { (void)h; if (i == 8) return SCREEN_W; if (i == 10) return SCREEN_H; if (i == 12) return 8; if (i == 14) return 1; if (i == 104) return 256; return 0; }
int SetStretchBltMode(HDC h, int m) { (void)h; return m; }
int SetROP2(HDC h, int m) { DC *d=dc_get(h); if (!d) return 0; int o=d->rop2; d->rop2=m; return o; }
int GetROP2(HDC h) { DC *d=dc_get(h); return d ? d->rop2 : 0; }
int SetPolyFillMode(HDC h, int m) { (void)h; return m; }
BOOL SelectClipRgn(HDC h, HRGN r) { (void)h; (void)r; return TRUE; }
int IntersectClipRect(HDC h, int l, int t, int r, int b) { DC *d=dc_get(h); if (!d) return 0; d->clip_on=1; d->clip=(RECT){l,t,r,b}; return 1; }
int ExcludeClipRect(HDC h, int l, int t, int r, int b) { (void)h; (void)l; (void)t; (void)r; (void)b; return 1; }
int OffsetClipRgn(HDC h, int x, int y) { (void)h; (void)x; (void)y; return 1; }
HRGN CreateRectRgn(int l, int t, int r, int b) { (void)l;(void)t;(void)r;(void)b; return next_handle(); }
HRGN CreateRectRgnIndirect(const RECT *r) { (void)r; return next_handle(); }
BOOL EqualRect(const RECT *a, const RECT *b) { return a && b && a->left==b->left && a->top==b->top && a->right==b->right && a->bottom==b->bottom; }
BOOL IntersectRect(RECT *d, const RECT *a, const RECT *b) { if (!d||!a||!b) return FALSE; d->left=a->left>b->left?a->left:b->left; d->top=a->top>b->top?a->top:b->top; d->right=a->right<b->right?a->right:b->right; d->bottom=a->bottom<b->bottom?a->bottom:b->bottom; return d->left<d->right && d->top<d->bottom; }
BOOL UnionRect(RECT *d, const RECT *a, const RECT *b) { if (!d||!a||!b) return FALSE; d->left=a->left<b->left?a->left:b->left; d->top=a->top<b->top?a->top:b->top; d->right=a->right>b->right?a->right:b->right; d->bottom=a->bottom>b->bottom?a->bottom:b->bottom; return TRUE; }
BOOL SubtractRect(RECT *d, const RECT *a, const RECT *b) { (void)b; if (d&&a) *d=*a; return TRUE; }
BOOL OffsetRect(RECT *r, int x, int y) { if (!r) return FALSE; r->left+=x; r->right+=x; r->top+=y; r->bottom+=y; return TRUE; }
BOOL InflateRect(RECT *r, int x, int y) { if (!r) return FALSE; r->left-=x; r->right+=x; r->top-=y; r->bottom+=y; return TRUE; }
BOOL SetRect(RECT *r, int l, int t, int rr, int b) { if (!r) return FALSE; r->left=l; r->top=t; r->right=rr; r->bottom=b; return TRUE; }
BOOL PtInRect(const RECT *r, POINT p) { return r && p.x>=r->left && p.x<r->right && p.y>=r->top && p.y<r->bottom; }
BOOL RectInRegion(HRGN r, const RECT *x) { (void)r; (void)x; return TRUE; }

/* ---- files, INI, time, modules ---- */
DWORD GetFileAttributesA(LPCSTR p) { struct stat st; if (!p || stat(p, &st) != 0) return INVALID_FILE_ATTRIBUTES; DWORD a=0; if (S_ISDIR(st.st_mode)) a|=FILE_ATTRIBUTE_DIRECTORY; return a; }
/* Real directory enumeration. It was a stub that always reported "no files",
 * so the engine's scan of EGGZ\*.* found no eggs and the incubator stayed
 * empty. A handle here carries the DIR* and the pattern; POSIX dirent gives the
 * same name/size/attr/date the Win32 structure wants. */
typedef struct { DIR *d; char pat[512]; char dir[1024]; } FindState;
static FindState g_findstate[32];
static int find_glob_match(const char *pat, const char *name) {
    /* DOS 8.3 wildcard match: * any run, ? one char; case-insensitive.
       DOS quirk: "*.*" matches every name, with or without an extension. */
    const char *p = pat, *n = name;
    if (!strcmp(pat, "*.*")) return 1;
    if (strlen(pat) > 2 && !strcmp(pat + strlen(pat) - 2, ".*") && !strchr(name, '.')) {
        char base[256]; size_t bl = (size_t)(pat - (pat + strlen(pat) - 2));
        if (bl >= sizeof base) bl = sizeof base - 1;
        memcpy(base, pat, bl); base[bl] = 0;
        return find_glob_match(base, name);
    }
    while (*p) {
        if (*p == '*') {
            p++; if (!*p) return 1;
            for (const char *q = n; *q; q++) if (find_glob_match(p, q)) return 1;
            return 0;
        }
        if (!*n) return 0;
        if (*p != '?' && toupper((unsigned char)*p) != toupper((unsigned char)*n)) return 0;
        p++; n++;
    }
    return *n == 0;
}
static void find_fill_fd(const char *path, const char *name, WIN32_FIND_DATAA *fd) {
    memset(fd, 0, sizeof *fd);
    snprintf(fd->cFileName, sizeof fd->cFileName, "%s", name);
    /* Win16 DOS paths are 8.3 upper case; give the guest that same form. */
    snprintf(fd->cAlternateFileName, sizeof fd->cAlternateFileName, "%s", name);
    for (char *q = fd->cAlternateFileName; *q; q++) *q = (char)toupper((unsigned char)*q);
    struct stat st;
    char full[1600];
    if (path && path[0] && strcmp(path, ".")) snprintf(full, sizeof full, "%s/%s", path, name);
    else snprintf(full, sizeof full, "%s", name);
    if (stat(full, &st) == 0) {
        fd->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0x80;
        fd->nFileSizeLow = (DWORD)(st.st_size & 0xFFFFFFFFu);
        fd->nFileSizeHigh = (DWORD)((uint64_t)st.st_size >> 32);
        FILETIME ft; uint64_t t = (uint64_t)st.st_mtime * 10000000ULL + 116444736000000000ULL;
        ft.dwLowDateTime = (DWORD)t; ft.dwHighDateTime = (DWORD)(t >> 32);
        fd->ftLastWriteTime = ft;
    }
}
HANDLE FindFirstFileA(LPCSTR pat, WIN32_FIND_DATAA *fd) {
    if (!pat || !fd) { set_error(2); return INVALID_HANDLE_VALUE; }
    if (getenv("RECOMP_LOG_FINDFIRST")) fprintf(stderr, "[findfirst] '%s'\n", pat);
    char dir[1024], leaf[256];
    const char *sep = strrchr(pat, '/');
    const char *bsep = strrchr(pat, '\\');
    if (bsep && (!sep || bsep > sep)) sep = bsep;
    if (sep) { snprintf(dir, sizeof dir, "%.*s", (int)(sep - pat), pat); snprintf(leaf, sizeof leaf, "%s", sep + 1); }
    else { snprintf(dir, sizeof dir, "."); snprintf(leaf, sizeof leaf, "%s", pat); }
    int slot = -1;
    for (int i = 0; i < 32; i++) if (!g_findstate[i].d) { slot = i; break; }
    if (slot < 0) { set_error(18); return INVALID_HANDLE_VALUE; }
    DIR *d = opendir(dir[0] ? dir : ".");
    if (!d) { set_error(2); return INVALID_HANDLE_VALUE; }
    g_findstate[slot].d = d;
    snprintf(g_findstate[slot].pat, sizeof g_findstate[slot].pat, "%s", leaf);
    snprintf(g_findstate[slot].dir, sizeof g_findstate[slot].dir, "%s", dir[0] ? dir : ".");
    /* First match: skip "." and ".." (DOS returns them only for *.*). */
    for (;;) {
        struct dirent *e = readdir(d);
        if (!e) { closedir(d); g_findstate[slot].d = NULL; set_error(18); return INVALID_HANDLE_VALUE; }
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (!find_glob_match(leaf, e->d_name)) continue;
        find_fill_fd(g_findstate[slot].dir, e->d_name, fd);
        return (HANDLE)(uintptr_t)(slot + 0x10001);
    }
}
BOOL FindNextFileA(HANDLE h, WIN32_FIND_DATAA *fd) {
    int slot = (int)((uintptr_t)h & 0xFFFF) - 1;
    if (slot < 0 || slot >= 32 || !g_findstate[slot].d) { set_error(18); return FALSE; }
    for (;;) {
        struct dirent *e = readdir(g_findstate[slot].d);
        if (!e) { set_error(18); return FALSE; }
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (!find_glob_match(g_findstate[slot].pat, e->d_name)) continue;
        find_fill_fd(g_findstate[slot].dir, e->d_name, fd);
        return TRUE;
    }
}
BOOL FindClose(HANDLE h) {
    int slot = (int)((uintptr_t)h & 0xFFFF) - 1;
    if (slot >= 0 && slot < 32 && g_findstate[slot].d) { closedir(g_findstate[slot].d); g_findstate[slot].d = NULL; }
    return TRUE;
}
UINT GetPrivateProfileIntA(LPCSTR app, LPCSTR key, INT def, LPCSTR file) {
    /* The engine reads its whole configuration through this; the stub
       returned the caller's default, so every setting looked unset. That is
       what made "First Time" read back as 1 on a registered install and
       replayed the intro wizard on every launch. */
    char buf[64];
    if (!GetPrivateProfileStringA(app, key, "\1", buf, sizeof buf, file) || buf[0] == '\1')
        return (UINT)def;
    return (UINT)atoi(buf);
}
/* Real profile reader: it was a stub that always answered the default, so no
 * INI setting (including the serial) was ever actually loaded. */
DWORD GetPrivateProfileStringA(LPCSTR app, LPCSTR key, LPCSTR def, LPSTR out, DWORD n, LPCSTR file) {
    if (!out || !n) return 0;
    out[0] = 0;
    FILE *f = (file && *file) ? fopen(file, "rb") : NULL;
    if (!f) { if (def) { snprintf(out, n, "%s", def); return (DWORD)strlen(out); } return 0; }
    /* No app name: list every section. No key: list every key in the app. */
    char line[1024];
    int in = 0; DWORD used = 0; int found = 0;
    while (fgets(line, sizeof line, f)) {
        char *p = line; while (*p == ' ' || *p == '\t') p++;
        size_t l = strlen(p); while (l && (p[l-1] == '\n' || p[l-1] == '\r')) p[--l] = 0;
        if (!*p || *p == ';') continue;
        if (*p == '[') {
            char *e = strchr(p, ']'); if (e) *e = 0;
            in = app && !strcasecmp(p + 1, app);
            if (!app) {   /* collect section names */
                size_t add = strlen(p + 1) + 1;
                if (used + add + 1 < n) { memcpy(out + used, p + 1, add); used += (DWORD)add; found = 1; }
            }
            continue;
        }
        if (!in) continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        char *v = eq + 1; *eq = 0;
        char *k = p; size_t kl = strlen(k);
        while (kl && (k[kl-1] == ' ' || k[kl-1] == '\t')) k[--kl] = 0;
        if (!key) {  /* collect key names */
            size_t add = kl + 1;
            if (used + add + 1 < n) { memcpy(out + used, k, add); used += (DWORD)add; found = 1; }
            continue;
        }
        if (strcasecmp(k, key)) continue;
        while (*v == ' ' || *v == '\t') v++;
        char *q = v;
        if (*q == '"' || *q == '\'') { char quote = *q++; char *e = strchr(q, quote); if (e) *e = 0; v = q; }
        snprintf(out, n, "%s", v);
        fclose(f);
        return (DWORD)strlen(out);
    }
    fclose(f);
    if (found) return used;
    if (def) { snprintf(out, n, "%s", def); return (DWORD)strlen(out); }
    return 0;
}
/* Real profile writer. It was a stub that returned TRUE and threw the value
 * away, so nothing the engine saved ever survived the process. Rewrite the file
 * preserving unrelated sections and keys, which is what Win16 does. */
BOOL WritePrivateProfileStringA(LPCSTR app, LPCSTR key, LPCSTR val, LPCSTR file) {
    if (!file || !*file) return FALSE;
    /* NULL app erases the whole file; NULL key erases the section. */
    FILE *f = fopen(file, "rb");
    char *buf = NULL; size_t len = 0, cap = 0;
    if (f) {
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        if (n > 0) { buf = malloc((size_t)n + 1); if (buf) { len = fread(buf, 1, (size_t)n, f); buf[len] = 0; } }
        fclose(f);
    }
    if (!buf) { buf = calloc(1, 1); len = 0; cap = 0; } else { cap = len; }

    /* Rebuild: copy everything except the target key (and section, if key is NULL). */
    size_t ocap = len + 512 + (val ? strlen(val) : 0);
    char *out = malloc(ocap); size_t o = 0;
    if (!out) { free(buf); return FALSE; }
    int in_target = 0, wrote = 0;
    for (char *line = buf; line && *line; ) {
        char *eol = strchr(line, '\n');
        size_t ll = eol ? (size_t)(eol - line) : strlen(line);
        char tmp[1024]; size_t c = ll < sizeof tmp - 1 ? ll : sizeof tmp - 1;
        memcpy(tmp, line, c); tmp[c] = 0;
        char *p = tmp; while (*p == ' ' || *p == '\t') p++;
        if (*p == '[') {
            int was = in_target;
            char *end = strchr(p, ']');
            if (end) *end = 0;
            in_target = app && !strcasecmp(p + 1, app);
            if (in_target && key && val && !wrote) {
                /* Entering the target section with a key to set: emit it right
                   after the header so it isn't duplicated at the end. */
                memcpy(out + o, line, ll); o += ll; out[o++] = '\n';
                int k = snprintf(out + o, ocap - o, "%s=%s\r\n", key, val);
                if (k > 0) o += (size_t)k;
                wrote = 1;
                was = in_target;
                goto next_line;
            }
            if (was && !in_target && !wrote && key && val) {
                int k = snprintf(out + o, ocap - o, "%s=%s\r\n", key, val);
                if (k > 0) o += (size_t)k; wrote = 1;
            }
            if (!(in_target && !key)) {   /* keep the header unless erasing the section */
                memcpy(out + o, line, ll); o += ll;
                out[o++] = '\n';
            }
        } else if (in_target && key) {
            char *eq = strchr(p, '=');
            int same = 0;
            if (eq) { char kb[256]; size_t kl = (size_t)(eq - p);
                      if (kl > sizeof kb - 1) kl = sizeof kb - 1;
                      memcpy(kb, p, kl); kb[kl] = 0;
                      while (kl && (kb[kl-1] == ' ' || kb[kl-1] == '\t')) kb[--kl] = 0;
                      same = !strcasecmp(kb, key); }
            if (same) {
                if (!wrote && val) { int k = snprintf(out + o, ocap - o, "%s=%s\r\n", key, val); if (k > 0) o += (size_t)k; wrote = 1; }
            } else { memcpy(out + o, line, ll); o += ll; out[o++] = '\n'; }
        } else {
            memcpy(out + o, line, ll); o += ll; out[o++] = '\n';
        }
    next_line:
        if (!eol) break;
        line = eol + 1;
    }
    if (key && val && !wrote) {
        int k = snprintf(out + o, ocap - o, "\r\n[%s]\r\n%s=%s\r\n", app ? app : "Default", key, val);
        if (k > 0) o += (size_t)k;
    }
    FILE *w = fopen(file, "wb");
    int ok = 0;
    if (w) { ok = fwrite(out, 1, o, w) == o; fclose(w); }
    free(buf); free(out);
    return ok ? TRUE : FALSE;
}
void GetLocalTime(SYSTEMTIME *t) { time_t now=time(NULL); struct tm tm; localtime_r(&now,&tm); if (!t) return; t->wYear=tm.tm_year+1900; t->wMonth=tm.tm_mon+1; t->wDayOfWeek=tm.tm_wday; t->wDay=tm.tm_mday; t->wHour=tm.tm_hour; t->wMinute=tm.tm_min; t->wSecond=tm.tm_sec; t->wMilliseconds=(uint16_t)(now_ms()%1000); }
void GetSystemTime(SYSTEMTIME *t) { time_t now=time(NULL); struct tm tm; gmtime_r(&now,&tm); if (!t) return; t->wYear=tm.tm_year+1900; t->wMonth=tm.tm_mon+1; t->wDayOfWeek=tm.tm_wday; t->wDay=tm.tm_mday; t->wHour=tm.tm_hour; t->wMinute=tm.tm_min; t->wSecond=tm.tm_sec; t->wMilliseconds=(uint16_t)(now_ms()%1000); }
BOOL FileTimeToLocalFileTime(const FILETIME *a, FILETIME *b) { if (a&&b) *b=*a; return TRUE; }
BOOL FileTimeToDosDateTime(const FILETIME *a, WORD *d, WORD *t) { (void)a; if (d) *d=0x0021; if (t) *t=0; return TRUE; }
void GetSystemTimeAsFileTime(FILETIME *f) { if (f) { uint64_t t=now_ms(); f->dwLowDateTime=(uint32_t)t; f->dwHighDateTime=(uint32_t)(t>>32); } }
DWORD GetModuleFileNameA(HMODULE h, LPSTR out, DWORD n) { (void)h; if (!g_exe_path[0]) { if (realpath("/proc/self/exe", g_exe_path) == NULL) snprintf(g_exe_path, sizeof g_exe_path, "%s", "oddballz"); } if (out && n) snprintf(out, n, "%s", g_exe_path); return (DWORD)strlen(g_exe_path); }
HMODULE GetModuleHandleA(LPCSTR n) { (void)n; return 0x1000; }
HMODULE LoadLibraryA(LPCSTR n) { (void)n; return 0; }
FARPROC GetProcAddress(HMODULE h, LPCSTR n) { (void)h; (void)n; return NULL; }
BOOL FreeLibrary(HMODULE h) { (void)h; return TRUE; }
DWORD GetLastError(void) { return g_last_error; }
DWORD GetCurrentProcessId(void) { return (DWORD)getpid(); }
DWORD GetCurrentThreadId(void) { return (DWORD)(uintptr_t)pthread_self(); }
void SetThreadStackGuarantee(ULONG *p) { (void)p; }
USHORT CaptureStackBackTrace(ULONG skip, ULONG n, void **frames, ULONG *hash) { (void)skip; (void)n; (void)frames; if (hash) *hash=0; return 0; }
void *AddVectoredExceptionHandler(ULONG first, LONG (*fn)(EXCEPTION_POINTERS *)) { (void)first; (void)fn; return NULL; }
ULONG RemoveVectoredExceptionHandler(void *h) { (void)h; return 1; }
/* A real OS thread. Calling the routine inline (the previous behaviour) meant
 * the caller never returned: the watchdog could not fire, the simulated input
 * script ran on the boot thread, and the dialog pump was blocked. */
typedef struct { DWORD (*fn)(LPVOID); LPVOID p; } ThreadStart;
static void *thread_trampoline(void *a) {
    ThreadStart t = *(ThreadStart *)a;
    free(a); t.fn(t.p); return NULL;
}
HANDLE CreateThread(void *attr, size_t stack, DWORD (*fn)(LPVOID), LPVOID p, DWORD flags, LPDWORD id) {
    (void)attr; (void)stack; (void)flags;
    ThreadStart *t = fn ? malloc(sizeof *t) : NULL;
    if (!t) { if (id) *id = 0; return 0; }
    t->fn = fn; t->p = p;
    pthread_t th;
    if (pthread_create(&th, NULL, thread_trampoline, t) != 0) { free(t); if (id) *id = 0; return 0; }
    pthread_detach(th);
    if (id) *id = 1;
    return (HANDLE)1;
}
BOOL CloseHandle(HANDLE h) { (void)h; return TRUE; }
DWORD WaitForSingleObject(HANDLE h, DWORD ms) { (void)h; (void)ms; return 0; }
void ExitThread(DWORD c) { (void)c; }
void ExitProcess(UINT c) { exit((int)c); }
/* ---- sound ----
 * PlaySoundA was `return TRUE` for the whole port: every "[sound] playing"
 * line in the log came from the caller trusting that return, and the machine
 * stayed silent. This is the real one, over SDL's audio queue: one device,
 * opened on first use, and each sound decoded and converted to the device's
 * format before queueing. sndPlaySound ever had one voice, so a new sound
 * cuts the last one off. */
static SDL_AudioDeviceID g_audio_dev;
static SDL_AudioSpec     g_audio_have;
static int audio_ensure(int hz, int channels) {
    if (g_audio_dev && g_audio_have.freq == hz && g_audio_have.channels == (Uint8)(channels ? channels : 1))
        return 1;
    if (g_audio_dev) { SDL_CloseAudioDevice(g_audio_dev); g_audio_dev = 0; }
    if (!g_sdl_ready) ensure_sdl();
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return 0;
    SDL_AudioSpec want; memset(&want, 0, sizeof want);
    want.freq = hz; want.format = AUDIO_S16SYS; want.channels = (Uint8)(channels ? channels : 1);
    want.samples = 2048; want.callback = NULL;
    memset(&g_audio_have, 0, sizeof g_audio_have);
    g_audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &g_audio_have, 0);
    if (!g_audio_dev) { fprintf(stderr, "[sound] SDL_OpenAudioDevice(%d Hz, %d ch): %s\n", hz, want.channels, SDL_GetError()); return 0; }
    SDL_PauseAudioDevice(g_audio_dev, 0);
    fprintf(stderr, "[sound] audio device open: %d Hz %d ch (wanted %d Hz %d ch)\n",
            g_audio_have.freq, g_audio_have.channels, hz, want.channels);
    return 1;
}
/* Decode a RIFF image and queue it for playback, converting to the device's
 * format. Returns 1 if something was queued. */
static int audio_queue_wav(const void *data, size_t len) {
    if (!data || len < 12) return 0;
    SDL_AudioSpec spec; Uint8 *buf = NULL; Uint32 blen = 0;
    if (!SDL_LoadWAV_RW(SDL_RWFromConstMem(data, (int)len), 1, &spec, &buf, &blen)) {
        fprintf(stderr, "[sound] SDL_LoadWAV failed on %u bytes (RIFF %c%c%c%c)\n", (unsigned)len,
                ((const char*)data)[0], ((const char*)data)[1], ((const char*)data)[2], ((const char*)data)[3]);
        return 0;
    }
    int ok = 0;
    if (audio_ensure(spec.freq, spec.channels)) {
        SDL_AudioCVT cvt;
        if (SDL_BuildAudioCVT(&cvt, spec.format, spec.channels, spec.freq,
                              g_audio_have.format, g_audio_have.channels, g_audio_have.freq) >= 0) {
            SDL_LockAudioDevice(g_audio_dev);
            SDL_ClearQueuedAudio(g_audio_dev);
            if (cvt.needed == 0) ok = SDL_QueueAudio(g_audio_dev, buf, blen) == 0;
            else {
                cvt.len = (int)blen;
                cvt.buf = (Uint8 *)malloc((size_t)cvt.len * (size_t)cvt.len_mult);
                if (cvt.buf) {
                    memcpy(cvt.buf, buf, blen);
                    if (SDL_ConvertAudio(&cvt) == 0)
                        ok = SDL_QueueAudio(g_audio_dev, cvt.buf, (Uint32)cvt.len_cvt) == 0;
                    free(cvt.buf);
                }
            }
            SDL_UnlockAudioDevice(g_audio_dev);
            if (ok) fprintf(stderr, "[sound] queued %u bytes @ %d Hz %d ch -> device %d Hz %d ch\n",
                            blen, spec.freq, spec.channels, g_audio_have.freq, g_audio_have.channels);
        }
    }
    SDL_FreeWAV(buf);
    return ok;
}
BOOL PlaySoundA(LPCSTR n, HMODULE m, DWORD f) {
    (void)m;
    if (getenv("PCRECOMP_MUTE") || getenv("RECOMP_HEADLESS")) return TRUE;
    if (!n || !*n) { if (g_audio_dev) SDL_ClearQueuedAudio(g_audio_dev); return TRUE; }
    if (f & SND_MEMORY) {
        /* Win32's SND_MEMORY has no length argument: the RIFF header carries it. */
        const uint8_t *p = (const uint8_t *)n;
        uint32_t sz = (uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24);
        if (sz < 4 || sz > 0x4000000u) return FALSE;
        return audio_queue_wav(p, (size_t)sz + 8) ? TRUE : FALSE;
    }
    { FILE *fp = fopen(n, "rb");
      if (!fp) return FALSE;
      fseek(fp, 0, SEEK_END); long sz = ftell(fp); fseek(fp, 0, SEEK_SET);
      if (sz < 12 || sz > 0x4000000l) { fclose(fp); return FALSE; }
      uint8_t *img = (uint8_t *)malloc((size_t)sz);
      int ok = 0;
      if (img && fread(img, 1, (size_t)sz, fp) == (size_t)sz) ok = audio_queue_wav(img, (size_t)sz);
      free(img); fclose(fp);
      return ok ? TRUE : FALSE;
    }
}
MCIERROR mciSendCommandA(MCIDEVICEID d, UINT m, DWORD f, DWORD_PTR p) { (void)d;(void)m;(void)f;(void)p; return 0; }
MCIERROR mciSendStringA(LPCSTR c, LPSTR r, UINT n, HWND h) { (void)c;(void)r;(void)n;(void)h; return 0; }
UINT timeGetTime(void) { return (UINT)now_ms(); }
UINT timeKillEvent(UINT u) { (void)u; return 0; }
UINT timeSetEvent(UINT d, UINT r, void (*fn)(UINT,UINT,DWORD_PTR,DWORD_PTR,DWORD_PTR), DWORD_PTR u, UINT f) { (void)d;(void)r;(void)fn;(void)u;(void)f; return 0; }
UINT timeBeginPeriod(UINT p) { (void)p; return 0; }
UINT timeEndPeriod(UINT p) { (void)p; return 0; }

/* called once by the macOS host before the lifted program starts */
void host_win32_init(void) {
    ensure_sdl();
}
static void host_init_screen_dc(void) {
    if (g_screen_dc) return;
    for (int i=0;i<MAX_DCS;i++) if (!g_dc[i].used) { DC *d=&g_dc[i]; memset(d,0,sizeof *d); d->used=1; d->h=next_handle(); d->bpp=32; d->w=SCREEN_W; d->hh_px=SCREEN_H; d->pitch=SCREEN_W*4; d->px=(uint8_t*)g_fb; d->bkmode=OPAQUE; d->bk=0; d->text=0xFFFFFF; d->rop2=R2_COPYPEN; d->stretch=COLORONCOLOR; d->align=TA_LEFT|TA_TOP; d->hwnd=0xFFFF; g_screen_dc=d->h; break; }
}

/* Dialog and paint helpers the copied backend still reaches. */
BOOL EnableWindow(HWND h, BOOL e) { Win *w = win_get(h); if (!w) return FALSE; int old = w->enabled; w->enabled = e != 0; return old; }
HWND GetDlgItem(HWND h, int id) {
    for (int i = 0; i < MAX_WINDOWS; i++)
        if (g_win[i].used && g_win[i].parent == h && g_win[i].id == id) return g_win[i].h;
    return 0;
}
int GetDlgCtrlID(HWND h) { Win *w = win_get(h); return w ? w->id : 0; }
LONG GetDialogBaseUnits(void) { return (8 << 16) | 16; }
HDC BeginPaint(HWND h, PAINTSTRUCT *ps) { if (ps) { memset(ps, 0, sizeof *ps); ps->hdc = GetDC(h); ps->fErase = FALSE; } return ps ? ps->hdc : GetDC(h); }
BOOL EndPaint(HWND h, const PAINTSTRUCT *ps) { (void)h; (void)ps; return TRUE; }
BOOL SetDlgItemTextA(HWND h, int id, LPCSTR s) { HWND c = GetDlgItem(h, id); return c ? SetWindowTextA(c, s) : FALSE; }
UINT GetDlgItemTextA(HWND h, int id, LPSTR s, int n) { HWND c = GetDlgItem(h, id); return c ? (UINT)GetWindowTextA(c, s, n) : 0; }
BOOL SetDlgItemInt(HWND h, int id, UINT v, BOOL s) { (void)s; char b[32]; snprintf(b, sizeof b, "%u", v); return SetDlgItemTextA(h, id, b); }
UINT GetDlgItemInt(HWND h, int id, BOOL *ok, BOOL s) { (void)s; char b[32] = ""; GetDlgItemTextA(h, id, b, sizeof b); char *e = NULL; unsigned long v = strtoul(b, &e, 10); if (ok) *ok = e && e != b; return (UINT)v; }
LRESULT SendDlgItemMessageA(HWND h, int id, UINT m, WPARAM w, LPARAM l) { HWND c = GetDlgItem(h, id); return c ? SendMessageA(c, m, w, l) : 0; }
BOOL CheckDlgButton(HWND h, int id, UINT c) { HWND x = GetDlgItem(h, id); return x ? (SendMessageA(x, BM_SETCHECK, c, 0), TRUE) : FALSE; }
UINT IsDlgButtonChecked(HWND h, int id) { HWND x = GetDlgItem(h, id); return x ? (UINT)SendMessageA(x, BM_GETCHECK, 0, 0) : 0; }
BOOL IsDialogMessageA(HWND h, MSG *m) { (void)h; (void)m; return FALSE; }

HWND WindowFromPoint(POINT p) { (void)p; for (int i=0;i<MAX_WINDOWS;i++) if (g_win[i].used && g_win[i].visible) return g_win[i].h; return 0; }
DWORD GetWindowThreadProcessId(HWND h, DWORD *pid) { (void)h; if (pid) *pid = (DWORD)getpid(); return (DWORD)(uintptr_t)pthread_self(); }
DWORD SetMapperFlags(HDC h, DWORD f) { (void)h; (void)f; return 0; }
int _stricmp(const char *a, const char *b) { return strcasecmp(a, b); }

UINT midiOutGetNumDevs(void) { return 0; }
DWORD GetFullPathNameA(LPCSTR p, DWORD n, LPSTR out, LPSTR *file) { (void)file; if (!p || !out || !n) return 0; if (p[0] == '/') snprintf(out, n, "%s", p); else if (!realpath(p, out)) snprintf(out, n, "%s", p); return (DWORD)strlen(out); }
DWORD GetFullPathNameA(LPCSTR, DWORD, LPSTR, LPSTR *);

HWND WindowFromDC(HDC h) { DC *d = dc_get(h); return d ? d->hwnd : 0; }
UINT mciGetDeviceIDA(LPCSTR n) { (void)n; return 1; }
BOOL mciGetErrorStringA(MCIERROR e, LPSTR out, UINT n) { if (out && n) snprintf(out, n, "MCI error %u", e); return TRUE; }

/* The copied backend's guest dispatch runs a whole frame per DispatchMessage.
 * Present once per host dispatch rather than per GDI primitive. */
void w16_present_after_dispatch(void) { if (g_sdl_ready) present_frame(); }

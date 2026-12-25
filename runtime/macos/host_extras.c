/* host_extras.c - the four symbols the copied backend expects from its old
 * Windows-only companions, plus the guest command line. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include "win_compat.h"
#include "cpu.h"

/* No screensaver mode yet: normal play only. */
int  recomp_scr_args(int argc, char **argv) { (void)argc; (void)argv; return 1; }
void recomp_scr_dc(HWND h, HDC dc) { (void)h; (void)dc; }
int  recomp_scr_filter(HWND h, UINT m) { (void)h; (void)m; return 0; }
int  recomp_scr_owns(HWND h) { (void)h; return 0; }
void recomp_scr_window(HWND h, uint32_t style) { (void)h; (void)style; }
int  recomp_scr_mode = 0;

/* INITASK copies this into the PSP command line. It must be an array: the
 * copied host declares `extern char recomp_guest_cmdline[]` and calls strlen on
 * it. An empty line is what a double-clicked Win16 program got. */
char recomp_guest_cmdline[128] = "";

/* Enumerate this process's visible top-level windows, newest first. The
 * simulation-input thread needs a real answer: with this returning nothing it
 * found no window and every scripted click was silently dropped. */
BOOL EnumWindows(BOOL (*cb)(HWND, LPARAM), LPARAM lp) {
    extern int host_enum_top(int (*fn)(HWND, LPARAM), LPARAM lp);
    if (!cb) return FALSE;
    return host_enum_top((int (*)(HWND, LPARAM))cb, lp) ? TRUE : FALSE;
}

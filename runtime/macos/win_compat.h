/* win_compat.h - the Win32 host surface that runtime/win16 needs on macOS.
 *
 * This is a host shim, not a Windows API clone: opaque handles, the GDI state
 * records the backend already uses, and POSIX/SDL2 implementations declared
 * here and provided by host_win32.c. The game guest still speaks only Win16. */
#ifndef ODD_WIN_COMPAT_H
#define ODD_WIN_COMPAT_H
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <strings.h>

typedef int32_t BOOL; typedef uint8_t BYTE; typedef uint16_t WORD;
typedef uint32_t DWORD; typedef uint32_t UINT; typedef uint32_t ULONG;
typedef int32_t LONG; typedef int32_t INT; typedef uint32_t COLORREF;
typedef uint32_t ULONG_PTR; typedef intptr_t INT_PTR; typedef uintptr_t UINT_PTR;
typedef intptr_t LRESULT; typedef uintptr_t WPARAM; typedef intptr_t LPARAM;
typedef uint16_t USHORT; typedef uint32_t HANDLE; typedef uint32_t HWND;
typedef uint32_t HDC; typedef uint32_t HGDIOBJ; typedef uint32_t HBITMAP;
typedef uint32_t HBRUSH; typedef uint32_t HPEN; typedef uint32_t HFONT;
typedef uint32_t HPALETTE; typedef uint32_t HRGN; typedef uint32_t HICON;
typedef uint32_t HCURSOR; typedef uint32_t HMENU; typedef uint32_t HINSTANCE;
typedef uint32_t HMODULE; typedef uint32_t HACCEL; typedef uint32_t MCIDEVICEID;
typedef uint32_t MCIERROR; typedef uint32_t DWORD_PTR;
typedef uint32_t *LPDWORD;
typedef void *LPVOID; typedef const char *LPCSTR; typedef char *LPSTR;
typedef const void *LPCVOID; typedef void (*FARPROC)(void);
typedef void (*DLGPROC)(HWND, UINT, WPARAM, LPARAM);
typedef void (*TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
typedef struct { DWORD ExceptionCode; void *ExceptionAddress; DWORD NumberParameters; ULONG_PTR ExceptionInformation[15]; } EXCEPTION_RECORD;
typedef struct { EXCEPTION_RECORD *ExceptionRecord; void *ContextRecord; } EXCEPTION_POINTERS;

typedef struct { DWORD_PTR dwCallback; DWORD dwReturn; UINT wDeviceID; } MCI_GENERIC_PARMS;
typedef struct { DWORD_PTR dwCallback; DWORD dwReturn; UINT wDeviceID; LPCSTR lpstrDeviceType; LPCSTR lpstrElementName, lpstrAlias; } MCI_OPEN_PARMSA;
typedef struct { DWORD_PTR dwCallback; DWORD dwFrom, dwTo; } MCI_PLAY_PARMS;
typedef struct { DWORD_PTR dwCallback; DWORD dwTo; } MCI_SEEK_PARMS;
typedef struct { DWORD_PTR dwCallback; DWORD dwReturn; DWORD dwItem; DWORD dwTrack; DWORD dwTimeFormat; } MCI_STATUS_PARMS;
typedef struct { DWORD_PTR dwCallback; DWORD dwTimeFormat; DWORD dwAudio; } MCI_SET_PARMS;
typedef struct { DWORD_PTR dwCallback; DWORD dwReturn; DWORD dwItem; } MCI_GETDEVCAPS_PARMS;
typedef struct { DWORD_PTR dwCallback; DWORD dwTimeFormat; DWORD dwAudio; DWORD dwPort; } MCI_SEQ_SET_PARMS;


typedef struct { int32_t left, top, right, bottom; } RECT;
typedef struct { int32_t x, y; } POINT;
typedef struct { int32_t cx, cy; } SIZE;
typedef struct { uint32_t dwLowDateTime, dwHighDateTime; } FILETIME;
typedef struct { uint16_t wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; } SYSTEMTIME;
typedef struct { uint32_t dwFileAttributes; FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime; uint32_t nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1; char cFileName[260], cAlternateFileName[14]; } WIN32_FIND_DATAA;
typedef struct { uint8_t peRed, peGreen, peBlue, peFlags; } PALETTEENTRY;
typedef struct { uint16_t palVersion, palNumEntries; PALETTEENTRY palPalEntry[256]; } LOGPALETTE;
typedef struct { uint32_t bmType; int32_t bmWidth, bmHeight; uint32_t bmWidthBytes; uint16_t bmPlanes, bmBitsPixel; uint8_t *bmBits; } BITMAP;
typedef struct { uint32_t lbStyle; uint32_t lbColor, lbHatch; } LOGBRUSH;
typedef struct { uint32_t biSize; int32_t biWidth, biHeight; uint16_t biPlanes, biBitCount; uint32_t biCompression, biSizeImage; int32_t biXPelsPerMeter, biYPelsPerMeter; uint32_t biClrUsed, biClrImportant; } BITMAPINFOHEADER;
typedef struct { uint8_t rgbBlue, rgbGreen, rgbRed, rgbReserved; } RGBQUAD;
typedef struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[256]; } BITMAPINFO;
typedef struct { int32_t lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight; uint8_t lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily; char lfFaceName[32]; } LOGFONTA;
typedef struct { int32_t tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight, tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY; uint8_t tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar, tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet; } TEXTMETRICA;
typedef struct { uint32_t hwnd, message; WPARAM wParam; LPARAM lParam; uint32_t time; POINT pt; } MSG;
typedef struct { HDC hdc; BOOL fErase; RECT rcPaint; BOOL fRestore, fIncUpdate; uint8_t rgbReserved[32]; } PAINTSTRUCT;
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef struct { UINT style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPCSTR lpszMenuName, lpszClassName; } WNDCLASSA;
typedef struct { uint32_t cbSize; uint32_t style; WNDPROC lpfnWndProc; int cbClsExtra, cbWndExtra; HINSTANCE hInstance; HICON hIcon; HCURSOR hCursor; HBRUSH hbrBackground; LPCSTR lpszMenuName, lpszClassName; HICON hIconSm; } WNDCLASSEX;
typedef struct { LPVOID lpCreateParams; HINSTANCE hInstance; HMENU hMenu; HWND hwndParent; int cy, cx, y, x; LONG style; LPCSTR lpszName, lpszClass; DWORD dwExStyle; } CREATESTRUCT;
typedef struct { UINT length, flags, showCmd; POINT ptMinPosition, ptMaxPosition; RECT rcNormalPosition; } WINDOWPLACEMENT;
typedef struct { UINT CtlType, CtlID, itemID, itemAction, itemState; HWND hwndItem, hwndParent; HDC hDC; RECT rcItem; ULONG_PTR itemData; } DRAWITEMSTRUCT;
typedef struct { UINT cbSize; UINT fMask; DWORD dwStyle; POINT ptMaxPosition; int iWidth, iHeight; } MINMAXINFO;

#define NULL 0
#define TRUE 1
#define FALSE 0
#define WINAPI
#define CALLBACK
#define APIENTRY
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE ((HANDLE)(uintptr_t)-1)
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define FILE_ATTRIBUTE_DIRECTORY 0x10u
#define FILE_ATTRIBUTE_HIDDEN 0x02u
#define FILE_ATTRIBUTE_SYSTEM 0x04u
#define DIB_RGB_COLORS 0
#define DIB_PAL_COLORS 1
#define BI_RGB 0
#define BI_BITFIELDS 3
#define CBM_INIT 4
#define SRCCOPY 0x00CC0020u
#define COLORONCOLOR 3
#define SND_SYNC 0u
#define SND_ASYNC 1u
#define SND_NODEFAULT 2u
#define SND_MEMORY 4u
#define SND_LOOP 8u
#define SND_NOSTOP 16u
#define SND_FILENAME 0x00020000u
#define GMEM_ZEROINIT 0x0040u
#define FR_PRIVATE 0x10
#define ERROR_SUCCESS 0u
#define GDI_ERROR 0xFFFFu
#define MMSYSERR_ALLOCATED 4u
#define MMSYSERR_INVALHANDLE 5u
#define MMSYSERR_INVALPARAM 11u
#define MMSYSERR_BADDEVICEID 2u
#define BN_CLICKED 0
#define BS_PUSHBUTTON 0x00000000L
#define BS_DEFPUSHBUTTON 0x00000001L
#ifndef MAKEWPARAM
#define MAKEWPARAM(a,b) ((WPARAM)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#endif

#define MCI_GETDEVCAPS 0x0200u
#define MCI_GETDEVCAPS_ITEM 0x00000100u
#define MCI_GETDEVCAPS_DEVICE_TYPE 4u
#define MCI_DEVTYPE_SEQUENCER 0x00000022u
#define MCI_DEVTYPE_CD_AUDIO 0x00000023u
#define MCI_DEVTYPE_WAVEFORM_AUDIO 0x00000024u
#define MCI_NOTIFY 0x00000001u
#define MCI_NOTIFY_SUCCESSFUL 0x00000001u
#define MCI_SET 0x00000800u
#define MCI_SET_AUDIO 0x00000200u
#define MCI_SEQ_SET_PORT 0x00000200u
#define MCI_SEQ_NONE 0xFFFFFFFFu
#define MCI_SET_OFF 0x00000004u
#define MCI_OPEN 0x00000803u
#define MCI_OPEN_TYPE 0x00002000u
#define MCI_OPEN_TYPE_ID 0x00001000u
#define MCI_OPEN_ELEMENT 0x00000200u
#define MCI_OPEN_ALIAS 0x00000400u
#define MCI_PLAY 0x00000806u
#define MCI_SEEK 0x00000807u
#define MCI_STATUS 0x00000814u
#define MCI_CLOSE 0x00000804u
#define MCI_STOP 0x00000808u
#define MCI_PAUSE 0x00000809u
#define MCI_RESUME 0x0000080Au
#define MCIERR_UNRECOGNIZED_COMMAND 0x00000105u
#define MM_MCINOTIFY 0x03B9u
#define TIME_PERIODIC 1u
#define MAX_MMTIMERS 64u
#define GDI_ERROR 0xFFFFu
#define CS_OWNDC 0x0020u
#define CS_VREDRAW 1u
#define CS_HREDRAW 2u
#define WS_CHILD 0x40000000u
#define WS_POPUP 0x80000000u
#define WS_CAPTION 0x00C00000u
#define WS_SYSMENU 0x00080000u
#define WS_VISIBLE 0x10000000u
#define WS_THICKFRAME 0x00040000u
#define WS_MAXIMIZEBOX 0x00010000u
#define WS_OVERLAPPEDWINDOW 0x00CF0000u
#define WS_CLIPCHILDREN 0x02000000u
#define WS_CLIPSIBLINGS 0x04000000u
#define GWL_STYLE (-16)
#define GWL_EXSTYLE (-20)
#define GWL_WNDPROC (-4)
#define GWL_HINSTANCE (-6)
#define GWL_HWNDPARENT (-8)
#define GWL_ID (-12)
#define GWL_USERDATA (-21)
#define CW_USEDEFAULT ((int)0x80000000)
#define SW_HIDE 0
#define SW_SHOWNORMAL 1
#define SW_SHOW 5
#define SW_SHOWNA 8
#define SW_SHOWMAXIMIZED 3
#define SW_MAXIMIZE 3
#define SWP_NOSIZE 1u
#define SWP_NOMOVE 2u
#define SWP_NOZORDER 4u
#define SWP_NOACTIVATE 16u
#define SWP_FRAMECHANGED 32u
#define HWND_TOP ((HWND)0)
#define HWND_BOTTOM ((HWND)1)
#define HWND_TOPMOST ((HWND)(uintptr_t)-1)
#define HWND_NOTOPMOST ((HWND)(uintptr_t)-2)
#define GW_HWNDFIRST 0
#define GW_HWNDLAST 1
#define GW_HWNDNEXT 2
#define GW_HWNDPREV 3
#define GW_OWNER 4
#define GW_CHILD 5
#define GA_ROOT 2
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_SWAPBUTTON 23
#define SPI_GETWORKAREA 0x0030u
#define COLOR_SCROLLBAR 0
#define COLOR_BACKGROUND 1
#define COLOR_ACTIVECAPTION 2
#define COLOR_INACTIVECAPTION 3
#define COLOR_MENU 4
#define COLOR_WINDOW 5
#define COLOR_WINDOWFRAME 6
#define COLOR_MENUTEXT 7
#define COLOR_WINDOWTEXT 8
#define COLOR_CAPTIONTEXT 9
#define COLOR_ACTIVEBORDER 10
#define COLOR_INACTIVEBORDER 11
#define COLOR_APPWORKSPACE 12
#define COLOR_HIGHLIGHT 13
#define COLOR_HIGHLIGHTTEXT 14
#define COLOR_BTNFACE 15
#define COLOR_BTNSHADOW 16
#define COLOR_GRAYTEXT 17
#define COLOR_BTNTEXT 18
#define COLOR_INACTIVECAPTIONTEXT 19
#define COLOR_BTNHIGHLIGHT 20
#define COLOR_3DDKSHADOW 21
#define COLOR_3DLIGHT 22
#define COLOR_INFOTEXT 23
#define COLOR_INFOBK 24
#define IDC_ARROW 32512
#define IDC_IBEAM 32513
#define IDC_WAIT 32514
#define IDC_CROSS 32515
#define IDC_UPARROW 32516
#define IDC_SIZENWSE 32642
#define IDC_SIZENESW 32643
#define IDC_SIZEWE 32644
#define IDC_SIZENS 32645
#define IDC_SIZEALL 32646
#define IDC_NO 32648
#define IDC_HAND 32649
#define WHITE_BRUSH 0
#define LTGRAY_BRUSH 1
#define GRAY_BRUSH 2
#define DKGRAY_BRUSH 3
#define BLACK_BRUSH 4
#define NULL_BRUSH 5
#define HOLLOW_BRUSH 5
#define WHITE_PEN 6
#define BLACK_PEN 7
#define NULL_PEN 8
#define ANSI_FIXED_FONT 11
#define ANSI_VAR_FONT 12
#define SYSTEM_FONT 13
#define DEVICE_DEFAULT_FONT 14
#define OEM_FIXED_FONT 10
#define DEFAULT_PALETTE 15
#define DEFAULT_GUI_FONT 17
#define DEFAULT_CHARSET 1
#define ANSI_CHARSET 0
#define OEM_CHARSET 255
#define FIXED_PITCH 1
#define VARIABLE_PITCH 2
#define FF_DONTCARE 0
#define FF_SWISS 0x20
#define FF_ROMAN 0x10
#define FF_MODERN 0x30
#define FF_SCRIPT 0x40
#define FF_DECORATIVE 0x50
#define FW_NORMAL 400
#define FW_BOLD 700
#define DEFAULT_QUALITY 0
#define LF_FACESIZE 32
#define TRANSPARENT 1
#define OPAQUE 2
#define R2_COPYPEN 13
#define R2_XORPEN 7
#define R2_NOT 6
#define MM_TEXT 1
#define MM_ANISOTROPIC 8
#define TA_LEFT 0
#define TA_RIGHT 2
#define TA_CENTER 6
#define TA_TOP 0
#define TA_BOTTOM 8
#define TA_BASELINE 24
#define BS_SOLID 0
#define BS_NULL 1
#define BS_HOLLOW 1
#define BS_HATCHED 2
#define BS_PATTERN 3
#define BS_INDEXED 4
#define BS_DIBPATTERN 5
#define BS_DIBPATTERNPT 6
#define PS_SOLID 0
#define PS_DASH 1
#define PS_DOT 2
#define PS_DASHDOT 3
#define PS_DASHDOTDOT 4
#define PS_NULL 5
#define PS_INSIDEFRAME 6
#define MK_LBUTTON 1u
#define MK_RBUTTON 2u
#define MK_SHIFT 4u
#define MK_CONTROL 8u
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define PM_NOREMOVE 0
#define PM_REMOVE 1
#define PM_NOYIELD 2
#define WM_NULL 0
#define WM_CREATE 1
#define WM_DESTROY 2
#define WM_MOVE 3
#define WM_SIZE 5
#define WM_ACTIVATE 6
#define WM_SETFOCUS 7
#define WM_KILLFOCUS 8
#define WM_ENABLE 10
#define WM_SETREDRAW 11
#define WM_SETTEXT 12
#define WM_GETTEXT 13
#define WM_GETTEXTLENGTH 14
#define WM_PAINT 15
#define WM_CLOSE 16
#define WM_QUERYENDSESSION 17
#define WM_QUIT 18
#define WM_ERASEBKGND 20
#define WM_SYSCOLORCHANGE 21
#define WM_SHOWWINDOW 24
#define WM_SETTINGCHANGE 26
#define WM_ACTIVATEAPP 28
#define WM_FONTCHANGE 29
#define WM_TIMECHANGE 30
#define WM_CANCELMODE 31
#define WM_SETCURSOR 32
#define WM_MOUSEACTIVATE 33
#define WM_CHILDACTIVATE 34
#define WM_GETMINMAXINFO 36
#define WM_NEXTDLGCTL 40
#define WM_DRAWITEM 43
#define WM_MEASUREITEM 44
#define WM_DELETEITEM 45
#define WM_SETFONT 48
#define WM_GETFONT 49
#define WM_COMPAREITEM 57
#define WM_WINDOWPOSCHANGING 70
#define WM_WINDOWPOSCHANGED 71
#define WM_CONTEXTMENU 123
#define WM_STYLECHANGING 124
#define WM_STYLECHANGED 125
#define WM_GETICON 127
#define WM_SETICON 128
#define WM_NCCREATE 129
#define WM_NCDESTROY 130
#define WM_NCCALCSIZE 131
#define WM_NCHITTEST 132
#define WM_NCPAINT 133
#define WM_NCACTIVATE 134
#define WM_GETDLGCODE 135
#define WM_KEYFIRST 256
#define WM_KEYDOWN 256
#define WM_KEYUP 257
#define WM_CHAR 258
#define WM_SYSKEYDOWN 260
#define WM_SYSKEYUP 261
#define WM_SYSCHAR 262
#define WM_KEYLAST 264
#define WM_INITDIALOG 272
#define WM_COMMAND 273
#define WM_SYSCOMMAND 274
#define WM_TIMER 275
#define WM_HSCROLL 276
#define WM_VSCROLL 277
#define WM_INITMENU 278
#define WM_INITMENUPOPUP 279
#define WM_MENUSELECT 287
#define WM_MENUCHAR 288
#define WM_ENTERIDLE 289
#define WM_CTLCOLORMSGBOX 306
#define WM_CTLCOLOREDIT 307
#define WM_CTLCOLORLISTBOX 308
#define WM_CTLCOLORBTN 309
#define WM_CTLCOLORDLG 310
#define WM_CTLCOLORSCROLLBAR 311
#define WM_CTLCOLORSTATIC 312
#define WM_MOUSEFIRST 512
#define WM_MOUSEMOVE 512
#define WM_LBUTTONDOWN 513
#define WM_LBUTTONUP 514
#define WM_LBUTTONDBLCLK 515
#define WM_RBUTTONDOWN 516
#define WM_RBUTTONUP 517
#define WM_RBUTTONDBLCLK 518
#define WM_MBUTTONDOWN 519
#define WM_MBUTTONUP 520
#define WM_MBUTTONDBLCLK 521
#define WM_MOUSEWHEEL 522
#define WM_MOUSELAST 522
#define WM_PARENTNOTIFY 528
#define WM_ENTERMENULOOP 529
#define WM_EXITMENULOOP 530
#define WM_SIZING 532
#define WM_CAPTURECHANGED 533
#define WM_MOVING 534
#define WM_USER 0x0400
#define WM_APP 0x8000
#define MF_INSERT 0
#define MF_CHANGE 128
#define MF_APPEND 256
#define MF_DELETE 512
#define MF_REMOVE 4096
#define MF_BYCOMMAND 0
#define MF_BYPOSITION 1024
#define MF_SEPARATOR 0x0800u
#define MF_ENABLED 0
#define MF_GRAYED 1
#define MF_DISABLED 2
#define MF_UNCHECKED 0
#define MF_CHECKED 8
#define MF_USECHECKBITMAPS 512
#define MF_STRING 0
#define MF_BITMAP 4
#define MF_OWNERDRAW 256
#define MF_POPUP 16
#define MF_MENUBARBREAK 32
#define MF_MENUBREAK 64
#define MF_UNHILITE 0
#define MF_HILITE 128
#define MF_END 128
#define BS_CHECKBOX 2
#define BS_AUTOCHECKBOX 3
#define BS_RADIOBUTTON 4
#define BS_3STATE 5
#define BS_AUTO3STATE 6
#define BS_GROUPBOX 7
#define BS_USERBUTTON 8
#define BS_AUTORADIOBUTTON 9
#define BS_OWNERDRAW 11
#define BS_LEFTTEXT 32
#define BM_GETCHECK 240
#define BM_SETCHECK 241
#define BM_GETSTATE 242
#define BM_SETSTATE 243
#define BM_SETSTYLE 244
#define BST_UNCHECKED 0
#define BST_CHECKED 1
#define BST_INDETERMINATE 2
#define DS_SETFONT 0x0040u
#define DS_MODALFRAME 0x0080u
#define DS_3DLOOK 0x0004u
#define DS_CENTER 0x0800u
#define DS_SYSMODAL 0x0002u
#define DS_NOIDLEMSG 0x0100u
#define DS_FIXEDSYS 0x0008u
#define DS_SETFONT_W16 0x0040u
#define MB_OK 0u
#define MB_OKCANCEL 1u
#define MB_ABORTRETRYIGNORE 2u
#define MB_YESNOCANCEL 3u
#define MB_YESNO 4u
#define MB_RETRYCANCEL 5u
#define MB_ICONHAND 0x10u
#define MB_ICONQUESTION 0x20u
#define MB_ICONEXCLAMATION 0x30u
#define MB_ICONASTERISK 0x40u
#define MB_DEFBUTTON1 0u
#define MB_DEFBUTTON2 0x100u
#define MB_APPLMODAL 0u
#define MB_SYSTEMMODAL 0x1000u
#define MB_TASKMODAL 0x2000u
#define IDOK 1
#define IDCANCEL 2
#define IDABORT 3
#define IDRETRY 4
#define IDIGNORE 5
#define IDYES 6
#define IDNO 7
#define IDCLOSE 8
#define IDHELP 9
#define CLR_INVALID 0xFFFFFFFFu
#define CWP_SKIPINVISIBLE 1u
#define CWP_SKIPDISABLED 2u
#define CWP_SKIPTRANSPARENT 4u
#define EXCEPTION_EXECUTE_HANDLER 1
#define EXCEPTION_CONTINUE_SEARCH 0
#define EXCEPTION_CONTINUE_EXECUTION (-1)
#define EXCEPTION_STACK_OVERFLOW 0xC00000FDu
#define EXCEPTION_ACCESS_VIOLATION 0xC0000005u
#define EXCEPTION_ILLEGAL_INSTRUCTION 0xC000001Du
#define EXCEPTION_INT_DIVIDE_BY_ZERO 0xC0000094u
#define EXCEPTION_PRIV_INSTRUCTION 0xC0000096u
#define EXCEPTION_IN_PAGE_ERROR 0xC0000006u
#define EXCEPTION_ARRAY_BOUNDS_EXCEEDED 0xC000008Cu

#define MAKELPARAM(l,h) ((LPARAM)(uintptr_t)(((uint32_t)(uint16_t)(l))|((uint32_t)(uint16_t)(h)<<16)))
#define MAKELONG(l,h) ((LONG)(uint32_t)(((uint32_t)(uint16_t)(l))|((uint32_t)(uint16_t)(h)<<16)))
#define LOWORD(l) ((WORD)(((uintptr_t)(l))&0xFFFF))
#define HIWORD(l) ((WORD)((((uintptr_t)(l))>>16)&0xFFFF))
#define LOBYTE(w) ((BYTE)(((uintptr_t)(w))&0xFF))
#define HIBYTE(w) ((BYTE)((((uintptr_t)(w))>>8)&0xFF))
#define RGB(r,g,b) ((COLORREF)(((uint8_t)(r))|((uint8_t)(g)<<8)|((uint8_t)(b)<<16)))
#define MAKEINTRESOURCEA(i) ((LPCSTR)(uintptr_t)((WORD)(i)))
#define MAKEINTRESOURCE(i) MAKEINTRESOURCEA(i)
#define GetRValue(c) ((uint8_t)(c))
#define GetGValue(c) ((uint8_t)(((c)>>8)&0xFF))
#define GetBValue(c) ((uint8_t)((((c)>>16)&0xFF)))
#define MulDiv(n,l,h) ((int)((int64_t)(n)*(l)/(h)))

/* host implementations (host_win32.c) */
BOOL GetClientRect(HWND, RECT *); BOOL GetWindowRect(HWND, RECT *);
BOOL GetUpdateRect(HWND, RECT *, BOOL); BOOL GetWindowPlacement(HWND, WINDOWPLACEMENT *);
BOOL IsWindow(HWND); BOOL IsWindowVisible(HWND); BOOL IsIconic(HWND); BOOL IsZoomed(HWND);
BOOL IsChild(HWND, HWND); BOOL ShowWindow(HWND, int); BOOL MoveWindow(HWND, int, int, int, int, BOOL);
BOOL SetWindowPos(HWND, HWND, int, int, int, int, UINT); BOOL InvalidateRect(HWND, const RECT *, BOOL);
BOOL ValidateRect(HWND, const RECT *); BOOL InvalidateRgn(HWND, HRGN, BOOL); BOOL ValidateRgn(HWND, HRGN);
BOOL UpdateWindow(HWND); BOOL DestroyWindow(HWND); BOOL GetCursorPos(POINT *); BOOL SetCursorPos(int,int);
BOOL ClientToScreen(HWND, POINT *); BOOL ScreenToClient(HWND, POINT *); BOOL GetKeyState(int);
BOOL GetAsyncKeyState(int); HWND GetFocus(void); HWND SetFocus(HWND); HWND GetActiveWindow(void); HWND GetCapture(void);
HWND SetCapture(HWND); BOOL ReleaseCapture(void); HWND GetDesktopWindow(void); HWND GetParent(HWND);
HWND GetAncestor(HWND, UINT); HWND GetWindow(HWND, UINT); HWND GetTopWindow(HWND);
HWND ChildWindowFromPointEx(HWND, POINT, UINT); int GetClassNameA(HWND, char *, int);
int GetWindowTextA(HWND, char *, int); BOOL SetWindowTextA(HWND, LPCSTR);
LONG GetWindowLongA(HWND, int); LONG SetWindowLongA(HWND, int, LONG);
BOOL EnumWindows(BOOL (*)(HWND, LPARAM), LPARAM); BOOL PostMessageA(HWND, UINT, WPARAM, LPARAM);
LRESULT SendMessageA(HWND, UINT, WPARAM, LPARAM); BOOL PeekMessageA(MSG *, HWND, UINT, UINT, UINT);
BOOL GetMessageA(MSG *, HWND, UINT, UINT); BOOL TranslateMessage(const MSG *);
LRESULT DispatchMessageA(const MSG *); void PostQuitMessage(int);
BOOL RegisterClassA(const WNDCLASSA *); BOOL UnregisterClassA(LPCSTR, HINSTANCE);
HWND CreateWindowExA(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
BOOL AdjustWindowRect(RECT *, DWORD, BOOL); BOOL AdjustWindowRectEx(RECT *, DWORD, BOOL, DWORD);
LRESULT DefWindowProc(HWND, UINT, WPARAM, LPARAM);
#define DefWindowProcA DefWindowProc
UINT RegisterWindowMessageA(LPCSTR);
#define lstrcmpiA(a,b) strcasecmp((a),(b))
HANDLE GetPropA(HWND, LPCSTR); BOOL SetPropA(HWND, LPCSTR, HANDLE); HANDLE RemovePropA(HWND, LPCSTR);
HBRUSH GetSysColorBrush(int); COLORREF GetSysColor(int); BOOL SetSysColors(int, const INT *, const COLORREF *);
UINT_PTR SetTimer(HWND, UINT_PTR, UINT, TIMERPROC); BOOL KillTimer(HWND, UINT_PTR);
DWORD GetTickCount(void); void Sleep(DWORD); BOOL SystemParametersInfoA(UINT, UINT, void *, UINT);
int GetSystemMetrics(int); HMENU GetSystemMenu(HWND, BOOL); HMENU GetMenu(HWND); BOOL SetMenu(HWND, HMENU);
HMENU GetSubMenu(HMENU, int); int GetMenuItemCount(HMENU); UINT GetMenuItemID(HMENU, int);
UINT GetMenuState(HMENU, UINT, UINT); BOOL AppendMenuA(HMENU, UINT, UINT_PTR, LPCSTR);
BOOL InsertMenuA(HMENU, UINT, UINT, UINT_PTR, LPCSTR); BOOL ModifyMenuA(HMENU, UINT, UINT, UINT_PTR, LPCSTR);
BOOL RemoveMenu(HMENU, UINT, UINT); BOOL DeleteMenu(HMENU, UINT, UINT); BOOL DestroyMenu(HMENU);
BOOL CheckMenuItem(HMENU, UINT, UINT); BOOL EnableMenuItem(HMENU, UINT, UINT); BOOL DrawMenuBar(HWND);
BOOL SetCursor(HCURSOR); HCURSOR LoadCursorA(HINSTANCE, LPCSTR);
#define MAKEINTRESOURCE_ID(i) ((LPCSTR)(uintptr_t)(WORD)(i))
#define LoadCursor LoadCursorA
int MessageBoxA(HWND, LPCSTR, LPCSTR, UINT);
HACCEL CreateAcceleratorTableA(void *, int); BOOL TranslateAcceleratorA(HWND, HACCEL, MSG *);
BOOL DestroyAcceleratorTable(HACCEL); UINT GlobalAddAtomA(LPCSTR); UINT GlobalDeleteAtom(UINT);
HGDIOBJ SelectObject(HDC, HGDIOBJ); HGDIOBJ GetStockObject(int); HBRUSH CreateSolidBrush(COLORREF);
HPEN CreatePen(int, int, COLORREF); HBRUSH CreateBrushIndirect(const LOGBRUSH *);
HPALETTE CreatePalette(const LOGPALETTE *); HPALETTE SelectPalette(HDC, HPALETTE, BOOL);
UINT RealizePalette(HDC); HBITMAP CreateBitmap(int, int, UINT, UINT, const void *);
HBITMAP CreateBitmapIndirect(const BITMAP *); HBITMAP CreateCompatibleBitmap(HDC, int, int);
HBITMAP CreateDIBitmap(HDC, const BITMAPINFOHEADER *, DWORD, const void *, const BITMAPINFO *, UINT);
HBITMAP CreateDIBSection(HDC, const BITMAPINFO *, UINT, void **, HANDLE, DWORD);
HBRUSH CreateDIBPatternBrushPt(const void *, UINT); HFONT CreateFontA(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPCSTR);
HFONT CreateFontIndirectA(const LOGFONTA *); HDC CreateCompatibleDC(HDC); HDC CreateDC(LPCSTR, LPCSTR, LPCSTR, const void *);
HDC GetDC(HWND); HDC GetWindowDC(HWND); int ReleaseDC(HWND, HDC); BOOL DeleteDC(HDC); BOOL DeleteObject(HGDIOBJ);
int GetObjectA(HGDIOBJ, int, void *);
#define GetObject GetObjectA
#define lstrcpynA(d,s,n) (strncpy((d),(s),(n)-1), (d)[(n)-1]=0, (d))
#define FONTENUMPROCA int (*)(const LOGFONTA *, const TEXTMETRICA *, DWORD, LPARAM)
int GetBitmapBits(HBITMAP, LONG, void *); int SetBitmapBits(HBITMAP, DWORD, const void *);
BOOL BitBlt(HDC, int, int, int, int, HDC, int, int, DWORD); BOOL StretchBlt(HDC, int, int, int, int, HDC, int, int, int, int, DWORD);
int StretchDIBits(HDC, int, int, int, int, int, int, int, int, const void *, const BITMAPINFO *, UINT, DWORD);
int SetDIBitsToDevice(HDC, int, int, DWORD, DWORD, int, int, UINT, UINT, const void *, const BITMAPINFO *, UINT);
int SetDIBits(HDC, HBITMAP, UINT, UINT, const void *, const BITMAPINFO *, UINT);
int GetDIBits(HDC, HBITMAP, UINT, UINT, void *, BITMAPINFO *, UINT);
BOOL PatBlt(HDC, int, int, int, int, DWORD); BOOL FillRect(HDC, const RECT *, HBRUSH);
BOOL FrameRect(HDC, const RECT *, HBRUSH); BOOL InvertRect(HDC, const RECT *); BOOL DrawFocusRect(HDC, const RECT *);
BOOL Rectangle(HDC, int, int, int, int); BOOL Ellipse(HDC, int, int, int, int); BOOL Polygon(HDC, const POINT *, int);
BOOL MoveToEx(HDC, int, int, POINT *); BOOL LineTo(HDC, int, int); COLORREF SetPixel(HDC, int, int, COLORREF);
COLORREF GetPixel(HDC, int, int); COLORREF SetBkColor(HDC, COLORREF); int SetBkMode(HDC, int); int GetBkMode(HDC);
COLORREF SetTextColor(HDC, COLORREF); int SetTextAlign(HDC, UINT); UINT GetTextAlign(HDC);
BOOL TextOutA(HDC, int, int, LPCSTR, int); BOOL ExtTextOutA(HDC, int, int, UINT, const RECT *, LPCSTR, UINT, const int *);
int DrawTextA(HDC, LPCSTR, int, RECT *, UINT); BOOL GetTextExtentPoint32A(HDC, LPCSTR, int, SIZE *);
BOOL GetTextMetricsA(HDC, TEXTMETRICA *); int EnumFontFamiliesExA(HDC, const LOGFONTA *, int (*)(const LOGFONTA *, const TEXTMETRICA *, DWORD, LPARAM), LPARAM, DWORD);
int AddFontResourceExA(LPCSTR, DWORD, void *); BOOL RemoveFontResourceExA(LPCSTR, DWORD, void *);
int SaveDC(HDC); BOOL RestoreDC(HDC, int); int SetMapMode(HDC, int); int GetMapMode(HDC);
BOOL SetViewportOrgEx(HDC, int, int, POINT *); BOOL SetWindowOrgEx(HDC, int, int, POINT *);
BOOL OffsetViewportOrgEx(HDC, int, int, POINT *); BOOL ScaleViewportExtEx(HDC, int, int, int, int, SIZE *);
BOOL DPtoLP(HDC, POINT *, int); BOOL LPtoDP(HDC, POINT *, int); int GetDeviceCaps(HDC, int);
int SetStretchBltMode(HDC, int); int SetROP2(HDC, int); int SetPolyFillMode(HDC, int);
BOOL SelectClipRgn(HDC, HRGN); int IntersectClipRect(HDC, int, int, int, int);
int ExcludeClipRect(HDC, int, int, int, int); int OffsetClipRgn(HDC, int, int);
HRGN CreateRectRgn(int, int, int, int); HRGN CreateRectRgnIndirect(const RECT *);
BOOL EqualRect(const RECT *, const RECT *); BOOL IntersectRect(RECT *, const RECT *, const RECT *);
BOOL UnionRect(RECT *, const RECT *, const RECT *); BOOL SubtractRect(RECT *, const RECT *, const RECT *);
BOOL OffsetRect(RECT *, int, int); BOOL InflateRect(RECT *, int, int); BOOL SetRect(RECT *, int, int, int, int);
BOOL PtInRect(const RECT *, POINT); BOOL RectInRegion(HRGN, const RECT *); int GetUpdateRgn(HWND, HRGN, BOOL);
BOOL MapWindowPoints(HWND, HWND, POINT *, UINT);
HWND WindowFromPoint(POINT);
DWORD GetWindowThreadProcessId(HWND, DWORD *);
HMENU CreateMenu(void);
HMENU CreatePopupMenu(void);
DWORD SetMapperFlags(HDC, DWORD);
int _stricmp(const char *, const char *);
typedef struct { BYTE fVirt; WORD key; WORD cmd; } ACCEL; DWORD GetLastError(void); DWORD GetCurrentProcessId(void);
DWORD GetCurrentThreadId(void);
BOOL EnableWindow(HWND, BOOL);
HWND GetDlgItem(HWND, int);
int GetDlgCtrlID(HWND);
LONG GetDialogBaseUnits(void);
HDC BeginPaint(HWND, PAINTSTRUCT *);
BOOL EndPaint(HWND, const PAINTSTRUCT *);
BOOL SetDlgItemTextA(HWND, int, LPCSTR);
UINT GetDlgItemTextA(HWND, int, LPSTR, int);
BOOL SetDlgItemTextA(HWND, int, LPCSTR);
UINT GetDlgItemTextA(HWND, int, LPSTR, int);
BOOL SetDlgItemInt(HWND, int, UINT, BOOL);
UINT GetDlgItemInt(HWND, int, BOOL *, BOOL);
LRESULT SendDlgItemMessageA(HWND, int, UINT, WPARAM, LPARAM);
BOOL CheckDlgButton(HWND, int, UINT);
UINT IsDlgButtonChecked(HWND, int);
BOOL ShowWindow(HWND, int);
BOOL EnableMenuItem(HMENU, UINT, UINT);
BOOL SetWindowTextA(HWND, LPCSTR);
BOOL IsDialogMessageA(HWND, MSG *);
int FillRect(HDC, const RECT *, HBRUSH);
BOOL InvalidateRect(HWND, const RECT *, BOOL); DWORD GetModuleFileNameA(HMODULE, LPSTR, DWORD); HMODULE GetModuleHandleA(LPCSTR);
#define GetModuleHandle GetModuleHandleA
HMODULE LoadLibraryA(LPCSTR); FARPROC GetProcAddress(HMODULE, LPCSTR); BOOL FreeLibrary(HMODULE);
DWORD GetFileAttributesA(LPCSTR); HANDLE FindFirstFileA(LPCSTR, WIN32_FIND_DATAA *);
BOOL FindNextFileA(HANDLE, WIN32_FIND_DATAA *); BOOL FindClose(HANDLE); UINT GetPrivateProfileIntA(LPCSTR, LPCSTR, INT, LPCSTR);
DWORD GetPrivateProfileStringA(LPCSTR, LPCSTR, LPCSTR, LPSTR, DWORD, LPCSTR);
BOOL WritePrivateProfileStringA(LPCSTR, LPCSTR, LPCSTR, LPCSTR); void GetLocalTime(SYSTEMTIME *);
void GetSystemTime(SYSTEMTIME *); BOOL FileTimeToLocalFileTime(const FILETIME *, FILETIME *);
BOOL FileTimeToDosDateTime(const FILETIME *, WORD *, WORD *); BOOL PlaySoundA(LPCSTR, HMODULE, DWORD);
void GetSystemTimeAsFileTime(FILETIME *); void SetThreadStackGuarantee(ULONG *);
DWORD GetFullPathNameA(LPCSTR, DWORD, LPSTR, LPSTR *);
USHORT CaptureStackBackTrace(ULONG, ULONG, void **, ULONG *); void *AddVectoredExceptionHandler(ULONG, LONG (*)(EXCEPTION_POINTERS *));
ULONG RemoveVectoredExceptionHandler(void *); HANDLE CreateThread(void *, size_t, DWORD (*)(LPVOID), LPVOID, DWORD, LPDWORD);
BOOL CloseHandle(HANDLE); DWORD WaitForSingleObject(HANDLE, DWORD); void ExitThread(DWORD); void ExitProcess(UINT);
MCIERROR mciSendCommandA(MCIDEVICEID, UINT, DWORD, DWORD_PTR); MCIERROR mciSendStringA(LPCSTR, LPSTR, UINT, HWND);
UINT midiOutGetNumDevs(void);
HWND WindowFromDC(HDC);
UINT mciGetDeviceIDA(LPCSTR);
BOOL mciGetErrorStringA(MCIERROR, LPSTR, UINT);
UINT timeGetTime(void); UINT timeKillEvent(UINT); UINT timeSetEvent(UINT, UINT, void (*)(UINT,UINT,DWORD_PTR,DWORD_PTR,DWORD_PTR), DWORD_PTR, UINT);
UINT timeBeginPeriod(UINT); UINT timeEndPeriod(UINT);
#endif

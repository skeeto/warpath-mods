/*
 * Warpath 21st Century - QoL mod
 *
 *   Features:
 *     - "Invest All"     button on the investment screen  (also hotkey F9)
 *     - "Auto-Investor"  toggle button beside Auto-Shopper (also hotkey F10);
 *                        when on, auto-invests all 6 industries on arrival.
 *
 * Drop-in winmm.dll next to Warpath21stCentury.exe. All 181/193 winmm exports
 * are forwarded statically (see forwarders.h) to a renamed real copy,
 * winmmreal.dll, which must sit in the same folder. This file is the mod
 * logic + DllMain. Everything runs on the game's UI thread (window subclass +
 * 150 ms timer), so calling game code is thread-safe.
 *
 * Build: 32-bit, MSVC x86 (see build.bat).
 */
#include <windows.h>
#include <commctrl.h>

/* Defined in the generated forwarders.c: loads the real winmm (from a temp copy
 * of the user's own system DLL) and resolves every forwarded export. */
void WpResolveWinmm(void);

/* ===========================================================================
 * Reverse-engineered game addresses (preferred image base 0x400000).
 * Accessed through G() so we stay correct even if the EXE is rebased.
 * ========================================================================= */
#define VA_investChecked   0x00414E52u  /* __cdecl investChecked(player, amount, category) */
#define VA_curPlayer       0x00472DB0u  /* int : current player index */
#define VA_statusMsg       0x004047B4u  /* __cdecl statusMsg(const char* text, int color) */
#define VA_showHelp        0x00419DA9u  /* __cdecl showHelp(const char* text) - flyby status bar */
#define PLAYER_STRIDE_DW   (0x120u/4u)
#define VA_playerLocBase   0x0049E220u  /* int planet = base[player*0x120] */
#define VA_playerStateBase 0x0049E210u  /* int state  = base[player*0x120]; ==2 means docked */
#define INVEST_AMOUNT      0x7530       /* 30000 = per-category cap; one tick maxes a category */

/* Game control IDs we key off of (NOT our buttons): */
#define ID_GAME_INVEST     0x7EA        /* pbInvest button -> identifies the invest dialog  */
#define ID_GAME_AUTOSHOP   0x801        /* pbAutoShop button -> identifies the cockpit panel */

/* Our injected control IDs (high, unused by the game): */
#define ID_MY_INVESTALL    0xBEEF
#define ID_MY_AUTOINVEST   0xBEF0

typedef void (__cdecl *investChecked_t)(int player, int amount, int category);
typedef void (__cdecl *statusMsg_t)(const char *text, int color);
typedef void (__cdecl *showHelp_t)(const char *text);

static BYTE *g_base;
static void *G(unsigned va) { return (void *)(g_base + (va - 0x400000u)); }

static int  CurPlayer(void)     { return *(int *)G(VA_curPlayer); }
static int  PlayerPlanet(int p) { return ((int *)G(VA_playerLocBase))[p * PLAYER_STRIDE_DW]; }
static int  PlayerState(int p)  { return ((int *)G(VA_playerStateBase))[p * PLAYER_STRIDE_DW]; }
static void Status(const char *s){ ((statusMsg_t)G(VA_statusMsg))(s, 0xFFFF); }

/* ===========================================================================
 * Feature actions (always called on the UI thread)
 * ========================================================================= */
static HWND         g_modWnd;        /* subclassed top-level game window */
static HWND         g_autoInvestBtn; /* our toggle button (for redraw on state change) */
static volatile int g_autoInvest;
static int          g_lastPlanet = -1;

/* Force a repaint so freshly-invested values show immediately (the native
 * Invest button does this via InvalidateRect; our direct call must too). */
static void RefreshUI(void)
{
    UINT flags = RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW;
    HWND fg = GetForegroundWindow();
    if (fg) {
        DWORD pid = 0;
        GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId())
            RedrawWindow(fg, NULL, NULL, flags);
    }
    if (g_modWnd && g_modWnd != fg)
        RedrawWindow(g_modWnd, NULL, NULL, flags);
}

static void InvestAll(void)
{
    int p = CurPlayer();
    investChecked_t invest = (investChecked_t)G(VA_investChecked);
    /* investChecked self-guards: no-ops unless player p is docked (state==2). */
    for (int cat = 0; cat < 6; cat++)
        invest(p, INVEST_AMOUNT, cat);
    RefreshUI();
}

static void ToggleAutoInvest(void)
{
    g_autoInvest = !g_autoInvest;
    Status(g_autoInvest ? "Auto-Investor Engaged." : "Auto-Investor Disengaged.");
    if (g_autoInvestBtn) InvalidateRect(g_autoInvestBtn, NULL, TRUE);
}

/* ===========================================================================
 * Owner-draw for our injected buttons (space-themed to blend with the game)
 * ========================================================================= */
static void DrawModButton(LPDRAWITEMSTRUCT d)
{
    int pressed = (d->itemState & ODS_SELECTED) != 0;
    int isToggle = (d->CtlID == ID_MY_AUTOINVEST);
    int on = isToggle && g_autoInvest;
    RECT rc = d->rcItem;
    HDC dc = d->hDC;

    COLORREF bg   = on ? RGB(0, 70, 0) : RGB(16, 24, 40);
    COLORREF edge = RGB(120, 140, 170);
    COLORREF text = on ? RGB(120, 255, 120) : RGB(210, 225, 245);
    if (pressed) { bg = RGB(8, 12, 22); }

    HBRUSH br = CreateSolidBrush(bg);
    FillRect(dc, &rc, br);
    DeleteObject(br);

    /* simple bevel */
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBr  = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(pen);

    /* The toggle lives in a ~40px slot, so keep its label short; ON/OFF is also
     * conveyed by colour (green when engaged) and the status-line message. */
    const char *label = isToggle ? (on ? "A-Inv*" : "A-Inv")
                                 : "Invest All";
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, text);
    HGDIOBJ oldFont = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    if (pressed) OffsetRect(&rc, 1, 1);
    DrawTextA(dc, label, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldFont);
}

/* ===========================================================================
 * Dialog subclass: hosts our buttons' draw + click on the game's dialogs
 * ========================================================================= */
static LRESULT CALLBACK DlgSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR idSub, DWORD_PTR ref)
{
    switch (msg) {
    case WM_DRAWITEM: {
        LPDRAWITEMSTRUCT d = (LPDRAWITEMSTRUCT)lp;
        if (d->CtlID == ID_MY_INVESTALL || d->CtlID == ID_MY_AUTOINVEST) {
            DrawModButton(d);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED) {
            if (LOWORD(wp) == ID_MY_INVESTALL) { InvestAll();        return 0; }
            if (LOWORD(wp) == ID_MY_AUTOINVEST){ ToggleAutoInvest(); return 0; }
        }
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, DlgSubclass, idSub);
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

/* Rect of a child control, in its parent's client coordinates. */
static BOOL CtrlRectInParent(HWND parent, int id, RECT *out)
{
    HWND c = GetDlgItem(parent, id);
    if (!c) return FALSE;
    GetWindowRect(c, out);
    MapWindowPoints(NULL, parent, (POINT *)out, 2);
    return TRUE;
}

/* Per-button subclass: show the game's native flyby help in the status bar on
 * hover (matching the stock buttons), clearing it on mouse-leave. The help
 * string pointer is carried as the subclass reference data. */
static const char *g_curHelp;   /* what we last pushed to the status bar */

static LRESULT CALLBACK BtnSubclass(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                                    UINT_PTR id, DWORD_PTR ref)
{
    showHelp_t showHelp = (showHelp_t)G(VA_showHelp);
    if (msg == WM_MOUSEMOVE) {
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);                  /* arm WM_MOUSELEAVE */
        if (g_curHelp != (const char *)ref) {   /* only on change */
            g_curHelp = (const char *)ref;
            showHelp(g_curHelp);
        }
    } else if (msg == WM_MOUSELEAVE) {
        if (g_curHelp) { g_curHelp = NULL; showHelp(""); }
    } else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, BtnSubclass, id);
    }
    return DefSubclassProc(h, msg, wp, lp);
}

/* Ensure our owner-draw button exists as a child of `dlg` at the given client
 * rect, creating it once and thereafter keeping it positioned there. The game
 * re-centers some dialogs vertically (e.g. when the chat pane is resized), so
 * the button must track its reference control every tick, not just on create. */
static void EnsureButtonAt(HWND dlg, int myId, int x, int y, int w, int h, const char *help)
{
    if (w < 8 || h < 6) return;                 /* no room */
    HWND b = GetDlgItem(dlg, myId);
    if (!b) {
        b = CreateWindowExA(0, "BUTTON", "",
                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                            x, y, w, h, dlg, (HMENU)(INT_PTR)myId,
                            (HINSTANCE)GetWindowLongPtrA(dlg, GWLP_HINSTANCE), NULL);
        if (!b) return;
        if (myId == ID_MY_AUTOINVEST) g_autoInvestBtn = b;
        SetWindowSubclass(dlg, DlgSubclass, 1, 0);          /* WM_DRAWITEM/WM_COMMAND */
        SetWindowSubclass(b, BtnSubclass, myId, (DWORD_PTR)help);  /* hover help */
        return;
    }
    /* Already exists: reposition only if the target moved (avoids needless
     * SetWindowPos churn / flicker). */
    RECT cur;
    GetWindowRect(b, &cur);
    MapWindowPoints(NULL, dlg, (POINT *)&cur, 2);
    if (cur.left != x || cur.top != y ||
        cur.right - cur.left != w || cur.bottom - cur.top != h)
        SetWindowPos(b, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
}

typedef struct { int ctrlId; HWND found; } DlgScan;

static BOOL CALLBACK ScanProc(HWND h, LPARAM lp)
{
    DlgScan *s = (DlgScan *)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == GetCurrentProcessId() && GetDlgItem(h, s->ctrlId)) {
        s->found = h;
        return FALSE;
    }
    return TRUE;
}

/* Find a window of our process that owns the given (game) control id. Searches
 * top-level windows and their descendants. */
static HWND FindDlgByCtrl(int ctrlId)
{
    DlgScan s = { ctrlId, NULL };
    EnumWindows(ScanProc, (LPARAM)&s);          /* top-level popups (MFC dialogs) */
    if (!s.found && g_modWnd)
        EnumChildWindows(g_modWnd, ScanProc, (LPARAM)&s);  /* child panels */
    return s.found;
}

static void ScanAndInjectButtons(void)
{
    HWND invest = FindDlgByCtrl(ID_GAME_INVEST);
    if (invest) {
        /* "Invest All": to the RIGHT of the native Invest button, same height,
         * compact width clamped to fit the dialog. */
        RECT ri, cr;
        if (CtrlRectInParent(invest, ID_GAME_INVEST, &ri)) {
            GetClientRect(invest, &cr);
            int h = ri.bottom - ri.top;
            int x = ri.right + 6;
            int avail = cr.right - x - 4;
            int w = avail < 92 ? avail : 92;
            EnsureButtonAt(invest, ID_MY_INVESTALL, x, ri.top, w, h,
                           "Invest in all 6 industries (F9)");
        }
    }

    HWND cockpit = FindDlgByCtrl(ID_GAME_AUTOSHOP);
    if (cockpit) {
        /* "Auto-Invest" toggle: directly ABOVE Auto-Shopper, matching its size. */
        RECT ra;
        if (CtrlRectInParent(cockpit, ID_GAME_AUTOSHOP, &ra)) {
            int w = ra.right - ra.left;
            int h = ra.bottom - ra.top;
            int y = ra.top - h - 4;
            if (y >= 0)
                EnsureButtonAt(cockpit, ID_MY_AUTOINVEST, ra.left, y, w, h,
                               "Auto-Investor: auto-invest all on arrival (F10)");
        }
    }
}

/* ===========================================================================
 * UI-thread window subclass + 150 ms poll timer (hotkeys, arrivals, injection)
 * ========================================================================= */
#define MOD_TIMER_ID  ((UINT_PTR)0x57415250)   /* 'WARP' */

static WNDPROC g_origProc;
static int     g_f9Down, g_f10Down;

static LRESULT CALLBACK ModWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_TIMER && wp == MOD_TIMER_ID) {
        int f9  = (GetAsyncKeyState(VK_F9)  & 0x8000) != 0;
        int f10 = (GetAsyncKeyState(VK_F10) & 0x8000) != 0;

        if (f9 && !g_f9Down)  InvestAll();
        g_f9Down = f9;
        if (f10 && !g_f10Down) ToggleAutoInvest();
        g_f10Down = f10;

        if (g_autoInvest) {
            int p = CurPlayer();
            int docked = (PlayerState(p) == 2);
            int planet = PlayerPlanet(p);
            if (docked && planet >= 0 && planet != g_lastPlanet) {
                g_lastPlanet = planet;
                InvestAll();
            } else if (!docked) {
                g_lastPlanet = -1;   /* re-arm after we leave the planet */
            }
        }

        ScanAndInjectButtons();   /* add our buttons whenever the dialogs appear */
        return 0;
    }
    return CallWindowProcA(g_origProc, hwnd, msg, wp, lp);
}

typedef struct { DWORD pid; HWND hwnd; } FindCtx;

static BOOL CALLBACK FindOurWindow(HWND h, LPARAM lp)
{
    FindCtx *c = (FindCtx *)lp;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == c->pid && GetWindow(h, GW_OWNER) == NULL && IsWindowVisible(h)) {
        c->hwnd = h;
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI InstallThread(LPVOID unused)
{
    (void)unused;
    HWND hwnd = NULL;
    for (int tries = 0; tries < 600 && !hwnd; tries++) {   /* up to ~60s */
        FindCtx c = { GetCurrentProcessId(), NULL };
        EnumWindows(FindOurWindow, (LPARAM)&c);
        hwnd = c.hwnd;
        if (!hwnd) Sleep(100);
    }
    if (hwnd) {
        g_modWnd = hwnd;
        g_origProc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)ModWndProc);
        SetTimer(hwnd, MOD_TIMER_ID, 150, NULL);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) {
        WpResolveWinmm();   /* MUST run before the game makes any winmm call */
        DisableThreadLibraryCalls(h);
        g_base = (BYTE *)GetModuleHandleA(NULL);
        CreateThread(NULL, 0, InstallThread, NULL, 0, NULL);
    }
    return TRUE;
}

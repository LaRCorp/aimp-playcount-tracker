/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Enable visual styles (Common Controls 6)
#ifdef _MSC_VER
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#endif

#include "PlayCountDialog.h"
#include "PlayCountPlugin.h"
#include "PlayCountDatabase.h"
#include "LierTagsClient.h"
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <oleauto.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

// Control IDs
enum
{
    IDC_COMBO_PERIOD = 3010,
    IDC_EDIT_SEARCH,
    IDC_BTN_CLEAR_SEARCH,
    IDC_DATE_FROM,
    IDC_DATE_TO,
    IDC_BTN_PLAYLIST,
    IDC_BTN_TOOLS,
    IDC_BTN_REFRESH,
    IDC_BTN_CLOSE,
    IDC_LISTVIEW,
    IDC_HEATMAP
};

#define WM_APP_HEATMAP_CLICK (WM_APP + 101)

// Context & Tools menu command IDs
enum
{
    IDM_CTX_PLAY = 4001,
    IDM_CTX_ADD_PLAYLIST,
    IDM_CTX_OPEN_FOLDER,
    IDM_CTX_LIERTAGS,
    IDM_CTX_EDIT_COUNT,
    IDM_CTX_DELETE_ENTRY,
    IDM_CTX_DRILL_DOWN,
    IDM_CTX_ARTIST_PLAYLIST,

    IDM_TOOL_SMART_PLAYLIST = 4101,
    IDM_TOOL_EXPORT_HTML,
    IDM_TOOL_EXPORT_CSV,
    IDM_TOOL_EXPORT_JSON,
    IDM_TOOL_SYNC_ML,
    IDM_TOOL_RELINK_AUTO,
    IDM_TOOL_RELINK_FOLDER,
    IDM_TOOL_CLEAN_MISSING,
    IDM_TOOL_BACKUP_NOW,
    IDM_TOOL_RESET_ALL
};

#define IDT_SEARCH_DEBOUNCE 501
#define IDT_TAB_ANIM        502

static const int TITLEBAR_H  = 38;
static const int CARDS_TOP   = 50;
static const int CARDS_H     = 84;
static const int TABS_TOP    = 146;
static const int TABS_H      = 30;
static const int RESIZE_EDGE = 6;

static void FormatDurationHMS(wchar_t* buf, int bufSize, double secs)
{
    if (secs < 0.0) secs = 0.0;
    long long totalSec = (long long)(secs + 0.5);
    long long h = totalSec / 3600;
    long long m = (totalSec % 3600) / 60;
    long long s = totalSec % 60;
    if (h > 0)
        swprintf(buf, bufSize, L"%lldh %02lldm", h, m);
    else if (m > 0)
        swprintf(buf, bufSize, L"%lldm %02llds", m, s);
    else
        swprintf(buf, bufSize, L"%llds", s);
}

static void FormatTrackLen(wchar_t* buf, int bufSize, double secs)
{
    if (secs <= 0.0)
    {
        wcscpy(buf, L"-");
        return;
    }
    int totalSec = (int)(secs + 0.5);
    int h = totalSec / 3600;
    int m = (totalSec % 3600) / 60;
    int s = totalSec % 60;
    if (h > 0)
        swprintf(buf, bufSize, L"%d:%02d:%02d", h, m, s);
    else
        swprintf(buf, bufSize, L"%d:%02d", m, s);
}

static void FormatOleDate(wchar_t* buf, int bufSize, double date)
{
    if (date <= 0.0)
    {
        wcscpy(buf, L"-");
        return;
    }
    SYSTEMTIME st = {0};
    if (VariantTimeToSystemTime(date, &st))
    {
        swprintf(buf, bufSize, L"%02d.%02d.%04d %02d:%02d",
            st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute);
    }
    else
    {
        wcscpy(buf, L"-");
    }
}

static void FormatOleDateShort(wchar_t* buf, int bufSize, double date)
{
    if (date <= 0.0)
    {
        wcscpy(buf, L"-");
        return;
    }
    SYSTEMTIME st = {0};
    if (VariantTimeToSystemTime(date, &st))
        swprintf(buf, bufSize, L"%02d.%02d.%04d", st.wDay, st.wMonth, st.wYear);
    else
        wcscpy(buf, L"-");
}

static bool ContainsIgnoreCase(const std::wstring& Haystack, const std::wstring& LowerNeedle)
{
    if (LowerNeedle.empty()) return true;
    if (Haystack.empty()) return false;
    std::wstring low = Haystack;
    CharLowerBuffW(&low[0], (DWORD)low.size());
    return low.find(LowerNeedle) != std::wstring::npos;
}

//---------------------------------------------------------------------
// Constructor / Destructor
//---------------------------------------------------------------------

TPlayCountDialog::TPlayCountDialog(TPlayCountPlugin* Plugin)
    : FHWnd(NULL)
    , FListView(NULL)
    , FHeatmapWnd(NULL)
    , FHeader(NULL)
    , FComboPeriod(NULL)
    , FEditSearch(NULL)
    , FBtnClearSearch(NULL)
    , FLblDateFrom(NULL)
    , FDateFrom(NULL)
    , FLblDateTo(NULL)
    , FDateTo(NULL)
    , FBtnPlaylist(NULL)
    , FBtnTools(NULL)
    , FBtnRefresh(NULL)
    , FBtnClose(NULL)
    , FStatFont(NULL)
    , FUIFont(NULL)
    , FBoldUIFont(NULL)
    , FBgBrush(NULL)
    , FAltBrush(NULL)
    , FHeaderBrush(NULL)
    , FCtrlBrush(NULL)
    , FRowHeightImgList(NULL)
    , FGdiplusToken(0)
    , FGdiplusInitialized(false)
    , FMainMemDC(NULL)
    , FMainDib(NULL)
    , FMainOldBmp(NULL)
    , FMainDibBits(NULL)
    , FMainBufW(0)
    , FMainBufH(0)
    , FHeatmapMemDC(NULL)
    , FHeatmapDib(NULL)
    , FHeatmapOldBmp(NULL)
    , FHeatmapDibBits(NULL)
    , FHeatmapBufW(0)
    , FHeatmapBufH(0)
    , FHeatmapNeedsRedraw(true)
    , FMouseTracking(false)
    , FHoveredTitleBtn(-1)
    , FPressedTitleBtn(-1)
    , FHoveredTab(-1)
    , FTabAnimX(14.0f)
    , FTabAnimW(86.0f)
    , FTabAnimInit(false)
    , FMainMouseTracking(false)
    , FHoverRow(-1)
    , FPlugin(Plugin)
    , FActiveTab(TAB_TRACKS)
    , FPeriodIndex(0)
    , FHeatmapDateYear(0)
    , FHeatmapDateMonth(0)
    , FHeatmapDateDay(0)
    , FSortColumn(3)
    , FSortAscending(false)
{
    SetRectEmpty(&FRcThemeBtn);
    SetRectEmpty(&FRcMinBtn);
    SetRectEmpty(&FRcMaxBtn);
    SetRectEmpty(&FRcCloseBtn);
    for (int i = 0; i < 5; i++) SetRectEmpty(&FRcTabs[i]);
    FDispBuf[0] = L'\0';
}

TPlayCountDialog::~TPlayCountDialog()
{
    if (FHWnd && IsWindow(FHWnd))
        DestroyWindow(FHWnd);
    UnregisterClassW(L"PlayCountHeatmapCtrl", g_hInst);
    UnregisterClassW(L"PlayCountStatsWnd", g_hInst);
}

int TPlayCountDialog::GetThemeMode() const
{
    return FPlugin ? FPlugin->GetSettings().ThemeMode : THEME_DARK;
}

void TPlayCountDialog::RecreateThemeBrushes()
{
    if (FBgBrush)     { DeleteObject(FBgBrush);     FBgBrush = NULL; }
    if (FAltBrush)    { DeleteObject(FAltBrush);    FAltBrush = NULL; }
    if (FHeaderBrush) { DeleteObject(FHeaderBrush); FHeaderBrush = NULL; }
    if (FCtrlBrush)   { DeleteObject(FCtrlBrush);   FCtrlBrush = NULL; }

    TThemePalette pal = GetThemePalette(GetThemeMode());
    FBgBrush     = CreateSolidBrush(pal.Bg);
    FAltBrush    = CreateSolidBrush(pal.BgAlt);
    FHeaderBrush = CreateSolidBrush(pal.HeaderBg);
    FCtrlBrush   = CreateSolidBrush(pal.CtrlBg);
}

void TPlayCountDialog::ApplyTheme()
{
    if (!FHWnd || !IsWindow(FHWnd)) return;

    TThemePalette pal = GetThemePalette(GetThemeMode());
    RecreateThemeBrushes();

    FHeatmapRenderer.SetDarkTheme(pal.IsDark);
    FHeatmapNeedsRedraw = true;

    if (FListView)
    {
        ListView_SetTextColor(FListView, pal.Text);
        ListView_SetTextBkColor(FListView, CLR_NONE);
        ListView_SetBkColor(FListView, pal.Bg);
        InvalidateRect(FListView, NULL, TRUE);
    }
    if (FHeader) InvalidateRect(FHeader, NULL, TRUE);
    if (FHeatmapWnd && IsWindowVisible(FHeatmapWnd)) InvalidateRect(FHeatmapWnd, NULL, FALSE);
    if (FBtnPlaylist) InvalidateRect(FBtnPlaylist, NULL, FALSE);
    if (FBtnTools)    InvalidateRect(FBtnTools, NULL, FALSE);
    if (FBtnRefresh)  InvalidateRect(FBtnRefresh, NULL, FALSE);
    if (FBtnClose)    InvalidateRect(FBtnClose, NULL, FALSE);
    if (FBtnClearSearch) InvalidateRect(FBtnClearSearch, NULL, FALSE);
    InvalidateRect(FHWnd, NULL, FALSE);
}

void TPlayCountDialog::Show(HWND ParentWindow, const wchar_t* InitialFilter)
{
    if (InitialFilter)
    {
        FSearchQuery = InitialFilter;
        FHeatmapDateYear = 0;
        FHeatmapDateMonth = 0;
        FHeatmapDateDay = 0;
    }

    if (FHWnd && IsWindow(FHWnd))
    {
        if (InitialFilter && FEditSearch)
        {
            SwitchTab(TAB_TRACKS, true);
            SetWindowTextW(FEditSearch, InitialFilter);
            PopulateData();
        }
        if (IsIconic(FHWnd))
            ShowWindow(FHWnd, SW_RESTORE);
        SetForegroundWindow(FHWnd);
        return;
    }

    if (!FGdiplusInitialized)
    {
        Gdiplus::GdiplusStartupInput gsi;
        if (Gdiplus::GdiplusStartup(&FGdiplusToken, &gsi, NULL) == Gdiplus::Ok)
            FGdiplusInitialized = true;
    }

    INITCOMMONCONTROLSEX icex = {
        sizeof(INITCOMMONCONTROLSEX),
        ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_DATE_CLASSES
    };
    InitCommonControlsEx(&icex);

    RecreateThemeBrushes();

    WNDCLASSEXW hwc = {0};
    hwc.cbSize        = sizeof(WNDCLASSEXW);
    hwc.style         = CS_HREDRAW | CS_VREDRAW;
    hwc.lpfnWndProc   = HeatmapWndProc;
    hwc.cbWndExtra    = sizeof(LONG_PTR);
    hwc.hInstance     = g_hInst;
    hwc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    hwc.hbrBackground = NULL;
    hwc.lpszClassName = L"PlayCountHeatmapCtrl";
    RegisterClassExW(&hwc);

    WNDCLASSEXW wc = {0};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc   = WndProc;
    wc.cbWndExtra    = sizeof(LONG_PTR);
    wc.hInstance     = g_hInst;
    wc.hIcon         = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL; // Custom GDI+ double-buffered paint
    wc.lpszClassName = L"PlayCountStatsWnd";

    if (!RegisterClassExW(&wc))
    {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            OnDestroy();
            return;
        }
    }

    // Center window on parent or primary work area
    int winW = 1040, winH = 680;
    RECT workArea = { 0, 0, 1280, 800 };
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    if (ParentWindow && IsWindow(ParentWindow))
    {
        HMONITOR mon = MonitorFromWindow(ParentWindow, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(mon, &mi))
            workArea = mi.rcWork;
    }
    int posX = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    int posY = workArea.top + ((workArea.bottom - workArea.top) - winH) / 2;

    // Borderless resizable popup window (no WS_CAPTION)
    FHWnd = CreateWindowExW(0, L"PlayCountStatsWnd", L"PlayCount Tracker",
        WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN,
        posX, posY, winW, winH,
        ParentWindow, NULL, g_hInst, this);

    if (!FHWnd)
    {
        OnDestroy();
        return;
    }

    if (InitialFilter && InitialFilter[0] && FEditSearch)
    {
        SetWindowTextW(FEditSearch, InitialFilter);
        FSearchQuery = InitialFilter;
        ApplyFilterAndSort();
    }

    ShowWindow(FHWnd, SW_SHOW);
    SetForegroundWindow(FHWnd);
}

void TPlayCountDialog::RefreshIfOpen()
{
    if (FHWnd && IsWindow(FHWnd))
        PopulateData();
}

//---------------------------------------------------------------------
// Subclass for ListView Row Hover Tracking
//---------------------------------------------------------------------

LRESULT CALLBACK TPlayCountDialog::ListViewSubclassProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam,
                                                        UINT_PTR uIdSubclass, DWORD_PTR dwRefData)
{
    (void)uIdSubclass;
    TPlayCountDialog* dlg = reinterpret_cast<TPlayCountDialog*>(dwRefData);
    if (dlg)
    {
        if (Msg == WM_MOUSEMOVE)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hWnd, 0 };
            TrackMouseEvent(&tme);

            LVHITTESTINFO ht = {};
            ht.pt.x = GET_X_LPARAM(lParam);
            ht.pt.y = GET_Y_LPARAM(lParam);
            int hit = ListView_HitTest(hWnd, &ht);
            if (hit != dlg->FHoverRow)
            {
                int prev = dlg->FHoverRow;
                dlg->FHoverRow = hit;
                RECT rc;
                if (prev >= 0 && ListView_GetItemRect(hWnd, prev, &rc, LVIR_BOUNDS))
                    InvalidateRect(hWnd, &rc, FALSE);
                if (hit >= 0 && ListView_GetItemRect(hWnd, hit, &rc, LVIR_BOUNDS))
                    InvalidateRect(hWnd, &rc, FALSE);
            }
        }
        else if (Msg == WM_MOUSELEAVE)
        {
            if (dlg->FHoverRow >= 0)
            {
                int prev = dlg->FHoverRow;
                dlg->FHoverRow = -1;
                RECT rc;
                if (ListView_GetItemRect(hWnd, prev, &rc, LVIR_BOUNDS))
                    InvalidateRect(hWnd, &rc, FALSE);
            }
        }
    }
    return DefSubclassProc(hWnd, Msg, wParam, lParam);
}

//---------------------------------------------------------------------
// Window Procedure & Borderless Chrome Handling
//---------------------------------------------------------------------

LRESULT CALLBACK TPlayCountDialog::WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    TPlayCountDialog* Dlg = NULL;
    if (Msg == WM_CREATE)
    {
        CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
        Dlg = (TPlayCountDialog*)cs->lpCreateParams;
        Dlg->FHWnd = hWnd;
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)Dlg);
    }
    else
    {
        Dlg = (TPlayCountDialog*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    }

    if (Dlg)
        return Dlg->HandleMessage(Msg, wParam, lParam);
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

LRESULT TPlayCountDialog::HandleMessage(UINT Msg, WPARAM wParam, LPARAM lParam)
{
    switch (Msg)
    {
    case WM_CREATE:
        OnCreate();
        return 0;

    case WM_NCCALCSIZE:
        if (wParam == TRUE)
        {
            if (IsZoomed(FHWnd))
            {
                NCCALCSIZE_PARAMS* ncp = (NCCALCSIZE_PARAMS*)lParam;
                HMONITOR mon = MonitorFromWindow(FHWnd, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi = { sizeof(mi) };
                if (GetMonitorInfoW(mon, &mi))
                    ncp->rgrc[0] = mi.rcWork;
            }
            return 0;
        }
        break;

    case WM_NCACTIVATE:
        return TRUE;

    case WM_NCHITTEST:
    {
        POINT screenPt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        POINT pt = screenPt;
        ScreenToClient(FHWnd, &pt);

        RECT rc;
        GetClientRect(FHWnd, &rc);

        if (!IsZoomed(FHWnd))
        {
            bool left   = (pt.x < RESIZE_EDGE);
            bool right  = (pt.x >= rc.right - RESIZE_EDGE);
            bool top    = (pt.y < RESIZE_EDGE);
            bool bottom = (pt.y >= rc.bottom - RESIZE_EDGE);

            if (top && left)     return HTTOPLEFT;
            if (top && right)    return HTTOPRIGHT;
            if (bottom && left)  return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left)   return HTLEFT;
            if (right)  return HTRIGHT;
            if (top)    return HTTOP;
            if (bottom) return HTBOTTOM;
        }

        if (pt.y >= 0 && pt.y < TITLEBAR_H)
        {
            if (PtInRect(&FRcThemeBtn, pt) || PtInRect(&FRcMinBtn, pt) ||
                PtInRect(&FRcMaxBtn, pt) || PtInRect(&FRcCloseBtn, pt))
            {
                return HTCLIENT;
            }
            return HTCAPTION;
        }
        return HTCLIENT;
    }

    case WM_GETMINMAXINFO:
    {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 860;
        mmi->ptMinTrackSize.y = 520;
        HMONITOR mon = MonitorFromWindow(FHWnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(mon, &mi))
        {
            mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
            mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
            mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
            mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
        }
        return 0;
    }

    case WM_SIZE:
        OnSize();
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        OnPaint();
        return 0;

    case WM_MOUSEMOVE:
    {
        if (!FMainMouseTracking)
        {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, FHWnd, 0 };
            if (TrackMouseEvent(&tme))
                FMainMouseTracking = true;
        }

        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        int newBtn = -1;
        if (PtInRect(&FRcThemeBtn, pt))      newBtn = 0;
        else if (PtInRect(&FRcMinBtn, pt))   newBtn = 1;
        else if (PtInRect(&FRcMaxBtn, pt))   newBtn = 2;
        else if (PtInRect(&FRcCloseBtn, pt)) newBtn = 3;

        int newTab = -1;
        for (int i = 0; i < 5; i++)
        {
            if (PtInRect(&FRcTabs[i], pt))
            {
                newTab = i;
                break;
            }
        }

        if (newBtn != FHoveredTitleBtn || newTab != FHoveredTab)
        {
            FHoveredTitleBtn = newBtn;
            FHoveredTab = newTab;
            RECT topBand = { 0, 0, 4096, TABS_TOP + TABS_H + 6 };
            InvalidateRect(FHWnd, &topBand, FALSE);
        }
        SetCursor(LoadCursor(NULL, (newBtn >= 0 || newTab >= 0) ? IDC_HAND : IDC_ARROW));
        return 0;
    }

    case WM_MOUSELEAVE:
        FMainMouseTracking = false;
        FPressedTitleBtn = -1;
        if (FHoveredTitleBtn != -1 || FHoveredTab != -1)
        {
            FHoveredTitleBtn = -1;
            FHoveredTab = -1;
            RECT topBand = { 0, 0, 4096, TABS_TOP + TABS_H + 6 };
            InvalidateRect(FHWnd, &topBand, FALSE);
        }
        return 0;

    case WM_LBUTTONDOWN:
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        FPressedTitleBtn = -1;
        if (PtInRect(&FRcThemeBtn, pt))      FPressedTitleBtn = 0;
        else if (PtInRect(&FRcMinBtn, pt))   FPressedTitleBtn = 1;
        else if (PtInRect(&FRcMaxBtn, pt))   FPressedTitleBtn = 2;
        else if (PtInRect(&FRcCloseBtn, pt)) FPressedTitleBtn = 3;

        if (FPressedTitleBtn >= 0)
            SetCapture(FHWnd);
        return 0;
    }

    case WM_LBUTTONUP:
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (GetCapture() == FHWnd)
            ReleaseCapture();

        int releasedBtn = -1;
        if (PtInRect(&FRcThemeBtn, pt))      releasedBtn = 0;
        else if (PtInRect(&FRcMinBtn, pt))   releasedBtn = 1;
        else if (PtInRect(&FRcMaxBtn, pt))   releasedBtn = 2;
        else if (PtInRect(&FRcCloseBtn, pt)) releasedBtn = 3;

        int pressed = FPressedTitleBtn;
        FPressedTitleBtn = -1;

        if (pressed >= 0 && pressed == releasedBtn)
        {
            if (pressed == 0)      OnToggleTheme();
            else if (pressed == 1) ShowWindow(FHWnd, SW_MINIMIZE);
            else if (pressed == 2) ShowWindow(FHWnd, IsZoomed(FHWnd) ? SW_RESTORE : SW_MAXIMIZE);
            else if (pressed == 3) DestroyWindow(FHWnd);
            return 0;
        }

        for (int i = 0; i < 5; i++)
        {
            if (PtInRect(&FRcTabs[i], pt))
            {
                SwitchTab((TStatsTab)i, true);
                return 0;
            }
        }
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    {
        TThemePalette pal = GetThemePalette(GetThemeMode());
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, pal.TextDim);
        SetBkColor(hdc, pal.Bg);
        return (LRESULT)FBgBrush;
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    {
        TThemePalette pal = GetThemePalette(GetThemeMode());
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, pal.Text);
        SetBkColor(hdc, pal.CtrlBg);
        return (LRESULT)FCtrlBrush;
    }

    case WM_CTLCOLORBTN:
    {
        TThemePalette pal = GetThemePalette(GetThemeMode());
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, pal.Text);
        SetBkColor(hdc, pal.Bg);
        return (LRESULT)FBgBrush;
    }

    case WM_DRAWITEM:
    {
        LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
        if (dis && dis->CtlType == ODT_BUTTON)
        {
            OnDrawButton(dis);
            return TRUE;
        }
        break;
    }

    case WM_TIMER:
        if (wParam == IDT_SEARCH_DEBOUNCE)
        {
            KillTimer(FHWnd, IDT_SEARCH_DEBOUNCE);
            wchar_t buf[256] = {0};
            if (FEditSearch)
                GetWindowTextW(FEditSearch, buf, 256);
            FSearchQuery = buf;
            if (FActiveTab == TAB_HEATMAP || (FActiveTab == TAB_TRACKS && FHeatmapDateYear > 0))
                PopulateData();
            else
                ApplyFilterAndSort();
            return 0;
        }
        else if (wParam == IDT_TAB_ANIM)
        {
            float targetX = (float)FRcTabs[(int)FActiveTab].left;
            float targetW = (float)(FRcTabs[(int)FActiveTab].right - FRcTabs[(int)FActiveTab].left);
            float dx = targetX - FTabAnimX;
            float dw = targetW - FTabAnimW;
            if (std::fabs(dx) < 0.8f && std::fabs(dw) < 0.8f)
            {
                FTabAnimX = targetX;
                FTabAnimW = targetW;
                KillTimer(FHWnd, IDT_TAB_ANIM);
            }
            else
            {
                FTabAnimX += dx * 0.35f;
                FTabAnimW += dw * 0.35f;
            }
            RECT tabBand = { 0, TABS_TOP - 2, 600, TABS_TOP + TABS_H + 2 };
            InvalidateRect(FHWnd, &tabBand, FALSE);
            return 0;
        }
        break;

    case WM_APP_HEATMAP_CLICK:
        OnHeatmapCellClick((int)wParam, (int)lParam);
        return 0;

    case WM_COMMAND:
        OnCommand(LOWORD(wParam), HIWORD(wParam), (HWND)lParam);
        return 0;

    case WM_CLOSE:
        DestroyWindow(FHWnd);
        return 0;

    case WM_DESTROY:
        OnDestroy();
        return 0;

    case WM_NOTIFY:
    {
        LPNMHDR nm = (LPNMHDR)lParam;
        if (!nm) break;

        if ((nm->hwndFrom == FDateFrom || nm->hwndFrom == FDateTo) && nm->code == DTN_DATETIMECHANGE)
        {
            if (FActiveTab == TAB_HISTORY)
            {
                if (FPeriodIndex != 5)
                {
                    FPeriodIndex = 5;
                    if (FComboPeriod)
                        SendMessageW(FComboPeriod, CB_SETCURSEL, 5, 0);
                }
                PopulateData();
            }
            return 0;
        }

        if (nm->hwndFrom == FHeader && nm->code == NM_CUSTOMDRAW)
        {
            LPNMCUSTOMDRAW cd = (LPNMCUSTOMDRAW)lParam;
            TThemePalette pal = GetThemePalette(GetThemeMode());
            switch (cd->dwDrawStage)
            {
            case CDDS_PREPAINT:
            {
                if (FGdiplusInitialized)
                {
                    Gdiplus::Graphics g(cd->hdc);
                    Gdiplus::SolidBrush hdrBr(pal.GpHeaderBg);
                    g.FillRectangle(&hdrBr, (INT)cd->rc.left, (INT)cd->rc.top,
                        (INT)(cd->rc.right - cd->rc.left), (INT)(cd->rc.bottom - cd->rc.top));
                    Gdiplus::Pen accentLine(pal.GpAccent, 1.5f);
                    g.DrawLine(&accentLine, (float)cd->rc.left, (float)cd->rc.bottom - 1.0f,
                        (float)cd->rc.right, (float)cd->rc.bottom - 1.0f);
                }
                else
                {
                    FillRect(cd->hdc, &cd->rc, FHeaderBrush);
                }
                return CDRF_NOTIFYITEMDRAW;
            }
            case CDDS_ITEMPREPAINT:
                DrawHeaderItem(cd);
                return CDRF_SKIPDEFAULT;
            }
            return CDRF_DODEFAULT;
        }

        if (nm->hwndFrom == FListView)
        {
            if (nm->code == LVN_GETDISPINFO)
            {
                NMLVDISPINFOW* di = (NMLVDISPINFOW*)lParam;
                int row = di->item.iItem;
                if (row < 0 || row >= (int)FViewIndices.size())
                    return 0;

                if (di->item.mask & LVIF_TEXT)
                {
                    FDispBuf[0] = L'\0';
                    int idx = FViewIndices[row];
                    int col = di->item.iSubItem;
                    bool ru = FPlugin && FPlugin->IsRussian();

                    if (FActiveTab == TAB_TRACKS && idx >= 0 && idx < (int)FAllTracks.size())
                    {
                        const TPlayEntry& e = FAllTracks[idx];
                        switch (col)
                        {
                        case 0: swprintf(FDispBuf, 512, L"%d", row + 1); break;
                        case 1:
                        {
                            std::wstring disp = FormatTrackDisplay(e);
                            wcsncpy(FDispBuf, disp.c_str(), 511);
                            FDispBuf[511] = L'\0';
                            break;
                        }
                        case 2:
                            wcsncpy(FDispBuf, e.Album.empty() ? L"-" : e.Album.c_str(), 511);
                            FDispBuf[511] = L'\0';
                            break;
                        case 3: swprintf(FDispBuf, 512, L"%d", e.Count); break;
                        case 4:
                        {
                            double pct = TPlayCountDatabase::ComputeListenPercent(e);
                            if (pct >= 0.0) swprintf(FDispBuf, 512, L"%d%%", (int)(pct + 0.5));
                            else wcscpy(FDispBuf, L"-");
                            break;
                        }
                        case 5: swprintf(FDispBuf, 512, L"%d", e.SkipCount); break;
                        case 6: FormatDurationHMS(FDispBuf, 512, e.TotalPlayTime); break;
                        case 7: FormatTrackLen(FDispBuf, 512, e.Duration); break;
                        case 8: FormatOleDateShort(FDispBuf, 512, e.LastPlayDate); break;
                        }
                    }
                    else if (FActiveTab == TAB_ARTISTS && idx >= 0 && idx < (int)FAllArtists.size())
                    {
                        const ArtistStat& a = FAllArtists[idx];
                        switch (col)
                        {
                        case 0: swprintf(FDispBuf, 512, L"%d", row + 1); break;
                        case 1:
                            wcsncpy(FDispBuf, a.Name.c_str(), 511);
                            FDispBuf[511] = L'\0';
                            break;
                        case 2: swprintf(FDispBuf, 512, L"%d", a.TrackCount); break;
                        case 3: swprintf(FDispBuf, 512, L"%d", a.PlayCount); break;
                        case 4: FormatDurationHMS(FDispBuf, 512, a.TotalPlayTime); break;
                        case 5:
                        {
                            double avg = (a.TrackCount > 0) ? ((double)a.PlayCount / a.TrackCount) : 0.0;
                            swprintf(FDispBuf, 512, L"%.1f", avg);
                            break;
                        }
                        case 6: FormatOleDateShort(FDispBuf, 512, a.LastPlayDate); break;
                        }
                    }
                    else if (FActiveTab == TAB_ALBUMS && idx >= 0 && idx < (int)FAllAlbums.size())
                    {
                        const AlbumStat& al = FAllAlbums[idx];
                        switch (col)
                        {
                        case 0: swprintf(FDispBuf, 512, L"%d", row + 1); break;
                        case 1:
                        {
                            std::wstring disp = al.Artist + L" — " + al.Album;
                            wcsncpy(FDispBuf, disp.c_str(), 511);
                            FDispBuf[511] = L'\0';
                            break;
                        }
                        case 2: swprintf(FDispBuf, 512, L"%d", al.TrackCount); break;
                        case 3: swprintf(FDispBuf, 512, L"%d", al.PlayCount); break;
                        case 4: FormatDurationHMS(FDispBuf, 512, al.TotalPlayTime); break;
                        case 5: FormatOleDateShort(FDispBuf, 512, al.LastPlayDate); break;
                        }
                    }
                    else if (FActiveTab == TAB_HISTORY && idx >= 0 && idx < (int)FAllHistory.size())
                    {
                        const TPlayHistoryEvent& ev = FAllHistory[idx];
                        auto it = FTrackLookup.find(ev.URI);
                        std::wstring disp = (it != FTrackLookup.end() && it->second < FAllTracks.size())
                            ? FormatTrackDisplay(FAllTracks[it->second])
                            : TPlayCountDatabase::ExtractFileName(ev.URI);

                        switch (col)
                        {
                        case 0: swprintf(FDispBuf, 512, L"%d", row + 1); break;
                        case 1: FormatOleDate(FDispBuf, 512, ev.Timestamp); break;
                        case 2:
                            wcscpy(FDispBuf, ev.EventType == 0
                                ? (ru ? L"Прослушан" : L"Play")
                                : (ru ? L"Пропущен" : L"Skip"));
                            break;
                        case 3:
                            wcsncpy(FDispBuf, disp.c_str(), 511);
                            FDispBuf[511] = L'\0';
                            break;
                        case 4: FormatDurationHMS(FDispBuf, 512, ev.ListenedSeconds); break;
                        case 5:
                            wcsncpy(FDispBuf, ev.URI.c_str(), 511);
                            FDispBuf[511] = L'\0';
                            break;
                        }
                    }
                    di->item.pszText = FDispBuf;
                }
                return 0;
            }

            if (nm->code == NM_CUSTOMDRAW)
            {
                NMLVCUSTOMDRAW* cd = (NMLVCUSTOMDRAW*)lParam;
                switch (cd->nmcd.dwDrawStage)
                {
                case CDDS_PREPAINT:
                    return CDRF_NOTIFYITEMDRAW;
                case CDDS_ITEMPREPAINT:
                    return CDRF_NOTIFYSUBITEMDRAW;
                case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
                    DrawListCell(cd);
                    return CDRF_SKIPDEFAULT;
                }
                return CDRF_DODEFAULT;
            }

            if (nm->code == LVN_COLUMNCLICK)
            {
                NMLISTVIEW* lv = (NMLISTVIEW*)lParam;
                if (lv->iSubItem == FSortColumn)
                    FSortAscending = !FSortAscending;
                else
                {
                    FSortColumn = lv->iSubItem;
                    FSortAscending = (lv->iSubItem == 0 || lv->iSubItem == 1 ||
                        (FActiveTab == TAB_TRACKS && lv->iSubItem == 2));
                }
                ApplyFilterAndSort();
                return 0;
            }

            if (nm->code == NM_DBLCLK)
            {
                OnListDoubleClick();
                return 0;
            }

            if (nm->code == NM_RCLICK)
            {
                POINT pt;
                GetCursorPos(&pt);
                OnListRightClick(pt);
                return 0;
            }
        }
        break;
    }
    }

    return DefWindowProcW(FHWnd, Msg, wParam, lParam);
}

//---------------------------------------------------------------------
// GDI+ Chrome, Titlebar, Dashboard Cards, Pill Tabs, Header & ListView
//---------------------------------------------------------------------

void TPlayCountDialog::FreeMainBuffer()
{
    if (FMainMemDC)
    {
        if (FMainOldBmp)
        {
            SelectObject(FMainMemDC, FMainOldBmp);
            FMainOldBmp = NULL;
        }
        DeleteDC(FMainMemDC);
        FMainMemDC = NULL;
    }
    if (FMainDib)
    {
        DeleteObject(FMainDib);
        FMainDib = NULL;
    }
    FMainDibBits = NULL;
    FMainBufW = 0;
    FMainBufH = 0;
}

void TPlayCountDialog::EnsureMainBuffer(int w, int h)
{
    if (w <= 0 || h <= 0) return;
    if (FMainMemDC && FMainDib && FMainBufW == w && FMainBufH == h)
        return;

    FreeMainBuffer();
    HDC screenDC = GetDC(FHWnd);
    if (!screenDC) return;

    FMainMemDC = CreateCompatibleDC(screenDC);
    if (FMainMemDC)
    {
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        FMainDib = CreateDIBSection(FMainMemDC, &bmi, DIB_RGB_COLORS, &FMainDibBits, NULL, 0);
        if (FMainDib && FMainDibBits)
        {
            FMainOldBmp = SelectObject(FMainMemDC, FMainDib);
            FMainBufW = w;
            FMainBufH = h;
        }
        else
        {
            FreeMainBuffer();
        }
    }
    ReleaseDC(FHWnd, screenDC);
}

void TPlayCountDialog::OnPaint()
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(FHWnd, &ps);
    RECT rc = {};
    GetClientRect(FHWnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    if (w > 0 && h > 0 && FGdiplusInitialized)
    {
        EnsureMainBuffer(w, h);
        if (FMainMemDC && FMainDibBits)
        {
            {
                Gdiplus::Bitmap buffer(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(FMainDibBits));
                Gdiplus::Graphics g(&buffer);
                DrawChromeAndDashboard(g, w, h);
            }
            GdiFlush();
            BitBlt(hdc, 0, 0, w, h, FMainMemDC, 0, 0, SRCCOPY);
        }
    }
    else if (FBgBrush)
    {
        FillRect(hdc, &rc, FBgBrush);
    }

    EndPaint(FHWnd, &ps);
}

void TPlayCountDialog::DrawChromeAndDashboard(Gdiplus::Graphics& g, int w, int h)
{
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    TThemePalette pal = GetThemePalette(GetThemeMode());
    g.Clear(pal.GpBg);

    DrawTitleBar(g, w);
    DrawDashboardCards(g, w);
    DrawPillTabs(g);

    // Subtle 1px outer border around borderless window
    Gdiplus::Pen framePen(pal.GpBorder, 1.0f);
    g.DrawRectangle(&framePen, 0.5f, 0.5f, (float)w - 1.5f, (float)h - 1.5f);
}

void TPlayCountDialog::DrawTitleBar(Gdiplus::Graphics& g, int w)
{
    TThemePalette pal = GetThemePalette(GetThemeMode());

    Gdiplus::SolidBrush titleBg(pal.GpTitleBg);
    g.FillRectangle(&titleBg, 0, 0, w, TITLEBAR_H);

    Gdiplus::Pen sepPen(pal.GpBorder, 1.0f);
    g.DrawLine(&sepPen, 0.0f, (float)TITLEBAR_H - 0.5f, (float)w, (float)TITLEBAR_H - 0.5f);

    // Left 16x16 plugin icon + title ("Segoe UI Semibold", 12pt)
    DrawPluginIcon16(g, 14.0f, (TITLEBAR_H - 16.0f) * 0.5f);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font titleFont(&ff, 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::SolidBrush titleBrush(pal.GpText);
    Gdiplus::StringFormat sf;
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    Gdiplus::RectF titleRc(38.0f, 0.0f, (float)(w - 220), (float)TITLEBAR_H);
    g.DrawString(L"PlayCount Tracker", -1, &titleFont, titleRc, &sf, &titleBrush);

    // Right-side buttons: Theme, Minimize, Maximize, Close
    auto drawBtnBg = [&](const RECT& r, int btnId, bool isClose) {
        if (FHoveredTitleBtn == btnId)
        {
            Gdiplus::SolidBrush hb(isClose ? pal.GpCloseHover : pal.GpBtnHover);
            g.FillRectangle(&hb, (INT)r.left, (INT)r.top,
                (INT)(r.right - r.left), (INT)(r.bottom - r.top));
        }
    };

    drawBtnBg(FRcThemeBtn, 0, false);
    drawBtnBg(FRcMinBtn,   1, false);
    drawBtnBg(FRcMaxBtn,   2, false);
    drawBtnBg(FRcCloseBtn, 3, true);

    Gdiplus::Color iconCol = pal.GpTextDim;
    Gdiplus::Color iconHoverCol = pal.GpText;

    // 0: Theme toggle icon (sun in dark mode -> switch to light, crescent in light mode -> switch to dark)
    {
        float cx = (FRcThemeBtn.left + FRcThemeBtn.right) * 0.5f;
        float cy = (FRcThemeBtn.top + FRcThemeBtn.bottom) * 0.5f;
        Gdiplus::Color c = (FHoveredTitleBtn == 0) ? iconHoverCol : iconCol;
        Gdiplus::Pen p(c, 1.4f);
        if (pal.IsDark)
        {
            g.DrawEllipse(&p, cx - 3.5f, cy - 3.5f, 7.0f, 7.0f);
            for (int k = 0; k < 8; k++)
            {
                float ang = (float)k * 3.14159265f / 4.0f;
                g.DrawLine(&p, cx + std::cos(ang) * 5.2f, cy + std::sin(ang) * 5.2f,
                               cx + std::cos(ang) * 6.8f, cy + std::sin(ang) * 6.8f);
            }
        }
        else
        {
            Gdiplus::SolidBrush mb(c);
            g.FillEllipse(&mb, cx - 5.0f, cy - 5.0f, 10.0f, 10.0f);
            Gdiplus::SolidBrush cut(FHoveredTitleBtn == 0 ? pal.GpBtnHover : pal.GpTitleBg);
            g.FillEllipse(&cut, cx - 1.5f, cy - 6.0f, 9.0f, 9.0f);
        }
    }

    // 1: Minimize
    {
        float cx = (FRcMinBtn.left + FRcMinBtn.right) * 0.5f;
        float cy = (FRcMinBtn.top + FRcMinBtn.bottom) * 0.5f;
        Gdiplus::Pen p((FHoveredTitleBtn == 1) ? iconHoverCol : iconCol, 1.4f);
        g.DrawLine(&p, cx - 5.0f, cy + 0.5f, cx + 5.0f, cy + 0.5f);
    }

    // 2: Maximize / Restore
    {
        float cx = (FRcMaxBtn.left + FRcMaxBtn.right) * 0.5f;
        float cy = (FRcMaxBtn.top + FRcMaxBtn.bottom) * 0.5f;
        Gdiplus::Pen p((FHoveredTitleBtn == 2) ? iconHoverCol : iconCol, 1.3f);
        if (IsZoomed(FHWnd))
        {
            g.DrawRectangle(&p, cx - 3.0f, cy - 5.0f, 8.0f, 8.0f);
            g.DrawRectangle(&p, cx - 5.0f, cy - 3.0f, 8.0f, 8.0f);
        }
        else
        {
            g.DrawRectangle(&p, cx - 4.5f, cy - 4.5f, 9.0f, 9.0f);
        }
    }

    // 3: Close
    {
        float cx = (FRcCloseBtn.left + FRcCloseBtn.right) * 0.5f;
        float cy = (FRcCloseBtn.top + FRcCloseBtn.bottom) * 0.5f;
        Gdiplus::Color c = (FHoveredTitleBtn == 3) ? Gdiplus::Color(255, 0xFF, 0xFF, 0xFF) : iconCol;
        Gdiplus::Pen p(c, 1.5f);
        g.DrawLine(&p, cx - 4.5f, cy - 4.5f, cx + 4.5f, cy + 4.5f);
        g.DrawLine(&p, cx + 4.5f, cy - 4.5f, cx - 4.5f, cy + 4.5f);
    }
}

void TPlayCountDialog::DrawDashboardCards(Gdiplus::Graphics& g, int w)
{
    TThemePalette pal = GetThemePalette(GetThemeMode());
    bool ru = FPlugin && FPlugin->IsRussian();

    const float margin = 14.0f;
    const float gap = 12.0f;
    float cardW = ((float)w - margin * 2.0f - gap * 3.0f) / 4.0f;
    if (cardW < 120.0f) cardW = 120.0f;

    struct CardInfo
    {
        std::wstring Label;
        std::wstring Value;
        std::wstring Sub;
        int IconType; // 0=plays, 1=clock, 2=avg, 3=artist
    };

    CardInfo cards[4];
    wchar_t vbuf[128], sbuf[128];

    // Card 1: Total Played
    cards[0].Label = ru ? L"Всего прослушано" : L"Total Played";
    swprintf(vbuf, 128, L"%d", FSummaryStats.TotalPlays);
    cards[0].Value = vbuf;
    swprintf(sbuf, 128, ru ? L"Треков в базе: %d" : L"Active tracks: %d", FSummaryStats.ActiveTrackCount);
    cards[0].Sub = sbuf;
    cards[0].IconType = 0;

    // Card 2: Total Time (hours)
    cards[1].Label = ru ? L"Общее время" : L"Total Time";
    double hours = FSummaryStats.TotalPlayTime / 3600.0;
    swprintf(vbuf, 128, ru ? L"%.1f ч" : L"%.1f h", hours);
    cards[1].Value = vbuf;
    wchar_t todayBuf[48];
    FormatDurationHMS(todayBuf, 48, FSummaryStats.TimeToday);
    swprintf(sbuf, 128, ru ? L"Сегодня: %s (%d)" : L"Today: %s (%d)", todayBuf, FSummaryStats.PlaysToday);
    cards[1].Sub = sbuf;
    cards[1].IconType = 1;

    // Card 3: Average Track (minutes)
    cards[2].Label = ru ? L"Средний трек" : L"Average Track";
    double avgMin = FSummaryStats.AvgTrackDurationSec / 60.0;
    swprintf(vbuf, 128, ru ? L"%.1f мин" : L"%.1f min", avgMin);
    cards[2].Value = vbuf;
    swprintf(sbuf, 128, ru ? L"Пропусков: %d" : L"Skips: %d", FSummaryStats.TotalSkips);
    cards[2].Sub = sbuf;
    cards[2].IconType = 2;

    // Card 4: Favorite Artist
    cards[3].Label = ru ? L"Любимый артист" : L"Favorite Artist";
    cards[3].Value = FSummaryStats.FavoriteArtist.empty() ? L"—" : FSummaryStats.FavoriteArtist;
    if (FSummaryStats.FavoriteArtistPlays > 0)
        swprintf(sbuf, 128, ru ? L"Прослушиваний: %d" : L"Plays: %d", FSummaryStats.FavoriteArtistPlays);
    else if (FActiveTab == TAB_TRACKS && FHeatmapDateYear > 0)
        swprintf(sbuf, 128, L"%02d.%02d.%04d", FHeatmapDateDay, FHeatmapDateMonth, FHeatmapDateYear);
    else
        swprintf(sbuf, 128, ru ? L"Нет данных" : L"No data yet");
    cards[3].Sub = sbuf;
    cards[3].IconType = 3;

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font lblFont(&ff, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font valFont(&ff, 21.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font subFont(&ff, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush cardBgBr(pal.GpCardBg);
    Gdiplus::Pen cardBorderPen(pal.GpCardBorder, 1.0f);
    Gdiplus::SolidBrush lblBr(pal.GpTextDim);
    Gdiplus::SolidBrush valBr(pal.GpText);
    Gdiplus::SolidBrush badgeBgBr(Gdiplus::Color(35, 0x8B, 0x00, 0x00));
    Gdiplus::Pen badgeAccentPen(pal.GpAccentLight, 1.6f);
    Gdiplus::SolidBrush badgeAccentBr(pal.GpAccentLight);

    Gdiplus::StringFormat sfClip;
    sfClip.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfClip.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    for (int i = 0; i < 4; i++)
    {
        float x = margin + (float)i * (cardW + gap);
        float y = (float)CARDS_TOP;
        Gdiplus::RectF cardRc(x, y, cardW, (float)CARDS_H);

        // Soft multi-layer shadow
        for (int sh = 2; sh >= 1; sh--)
        {
            Gdiplus::GraphicsPath sp;
            Gdiplus::RectF sr(x + (float)sh * 0.6f, y + (float)sh * 1.5f, cardW, (float)CARDS_H);
            AddRoundedRectPath(sp, sr, 8.0f);
            Gdiplus::SolidBrush sb(Gdiplus::Color(pal.GpCardShadow.GetA() / sh, 0, 0, 0));
            g.FillPath(&sb, &sp);
        }

        Gdiplus::GraphicsPath cp;
        AddRoundedRectPath(cp, cardRc, 8.0f);
        g.FillPath(&cardBgBr, &cp);
        g.DrawPath(&cardBorderPen, &cp);

        // Subtle left accent bar on top-left or icon pill on top-right
        float badgeSz = 28.0f;
        float bx = x + cardW - badgeSz - 12.0f;
        float by = y + 11.0f;
        Gdiplus::GraphicsPath bp;
        AddRoundedRectPath(bp, Gdiplus::RectF(bx, by, badgeSz, badgeSz), 7.0f);
        g.FillPath(&badgeBgBr, &bp);

        float icx = bx + badgeSz * 0.5f;
        float icy = by + badgeSz * 0.5f;
        if (cards[i].IconType == 0)
        {
            // Play triangle / bars
            Gdiplus::PointF pts[3] = {
                Gdiplus::PointF(icx - 3.5f, icy - 5.0f),
                Gdiplus::PointF(icx + 5.5f, icy),
                Gdiplus::PointF(icx - 3.5f, icy + 5.0f)
            };
            g.FillPolygon(&badgeAccentBr, pts, 3);
        }
        else if (cards[i].IconType == 1)
        {
            // Clock
            g.DrawEllipse(&badgeAccentPen, icx - 6.0f, icy - 6.0f, 12.0f, 12.0f);
            g.DrawLine(&badgeAccentPen, icx, icy, icx, icy - 3.5f);
            g.DrawLine(&badgeAccentPen, icx, icy, icx + 3.0f, icy + 1.5f);
        }
        else if (cards[i].IconType == 2)
        {
            // Equalizer waveform bars
            g.FillRectangle(&badgeAccentBr, icx - 5.5f, icy - 1.0f, 2.5f, 6.0f);
            g.FillRectangle(&badgeAccentBr, icx - 1.2f, icy - 5.0f, 2.5f, 10.0f);
            g.FillRectangle(&badgeAccentBr, icx + 3.1f, icy - 3.0f, 2.5f, 8.0f);
        }
        else
        {
            // Star
            Gdiplus::PointF pts[10];
            for (int k = 0; k < 10; k++)
            {
                float r = (k % 2 == 0) ? 6.5f : 2.8f;
                float ang = -3.14159265f / 2.0f + (float)k * 3.14159265f / 5.0f;
                pts[k] = Gdiplus::PointF(icx + std::cos(ang) * r, icy + std::sin(ang) * r);
            }
            g.FillPolygon(&badgeAccentBr, pts, 10);
        }

        Gdiplus::RectF lblRc(x + 14.0f, y + 11.0f, cardW - badgeSz - 30.0f, 16.0f);
        g.DrawString(cards[i].Label.c_str(), -1, &lblFont, lblRc, &sfClip, &lblBr);

        Gdiplus::RectF valRc(x + 14.0f, y + 30.0f, cardW - 28.0f, 28.0f);
        g.DrawString(cards[i].Value.c_str(), -1, &valFont, valRc, &sfClip, &valBr);

        Gdiplus::RectF subRc(x + 14.0f, y + 60.0f, cardW - 28.0f, 16.0f);
        g.DrawString(cards[i].Sub.c_str(), -1, &subFont, subRc, &sfClip, &lblBr);
    }
}

void TPlayCountDialog::DrawPillTabs(Gdiplus::Graphics& g)
{
    TThemePalette pal = GetThemePalette(GetThemeMode());
    bool ru = FPlugin && FPlugin->IsRussian();

    const wchar_t* labelsRu[5] = { L"Треки", L"Исполнители", L"Альбомы", L"История", L"Активность" };
    const wchar_t* labelsEn[5] = { L"Tracks", L"Artists", L"Albums", L"History", L"Activity" };

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font tabFont(&ff, 12.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font tabActiveFont(&ff, 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::StringFormat sfCenter;
    sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    // Draw hover backgrounds for inactive hovered tabs
    for (int i = 0; i < 5; i++)
    {
        if (i != (int)FActiveTab && i == FHoveredTab)
        {
            Gdiplus::RectF hr((float)FRcTabs[i].left, (float)FRcTabs[i].top,
                (float)(FRcTabs[i].right - FRcTabs[i].left), (float)(FRcTabs[i].bottom - FRcTabs[i].top));
            Gdiplus::GraphicsPath hp;
            AddRoundedRectPath(hp, hr, hr.Height * 0.5f);
            Gdiplus::SolidBrush hbr(pal.GpTabHoverBg);
            g.FillPath(&hbr, &hp);
        }
    }

    // Animated #8B0000 active pill
    if (!FTabAnimInit)
    {
        FTabAnimX = (float)FRcTabs[(int)FActiveTab].left;
        FTabAnimW = (float)(FRcTabs[(int)FActiveTab].right - FRcTabs[(int)FActiveTab].left);
        FTabAnimInit = true;
    }

    Gdiplus::RectF pillRc(FTabAnimX, (float)TABS_TOP, FTabAnimW, (float)TABS_H);
    Gdiplus::GraphicsPath pillPath;
    AddRoundedRectPath(pillPath, pillRc, pillRc.Height * 0.5f);
    Gdiplus::SolidBrush activeBr(pal.GpAccent); // #8B0000
    g.FillPath(&activeBr, &pillPath);

    // Tab labels
    Gdiplus::SolidBrush activeTextBr(Gdiplus::Color(255, 0xFF, 0xFF, 0xFF));
    Gdiplus::SolidBrush inactiveTextBr(pal.GpTabInactiveText);

    for (int i = 0; i < 5; i++)
    {
        Gdiplus::RectF tr((float)FRcTabs[i].left, (float)FRcTabs[i].top,
            (float)(FRcTabs[i].right - FRcTabs[i].left), (float)(FRcTabs[i].bottom - FRcTabs[i].top));
        bool active = (i == (int)FActiveTab);
        g.DrawString(ru ? labelsRu[i] : labelsEn[i], -1,
            active ? &tabActiveFont : &tabFont,
            tr, &sfCenter, active ? &activeTextBr : &inactiveTextBr);
    }
}

void TPlayCountDialog::DrawHeaderItem(NMCUSTOMDRAW* cd)
{
    if (!FGdiplusInitialized || !FHeader) return;
    TThemePalette pal = GetThemePalette(GetThemeMode());
    int col = (int)cd->dwItemSpec;

    Gdiplus::Graphics g(cd->hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::RectF rc((float)cd->rc.left, (float)cd->rc.top,
        (float)(cd->rc.right - cd->rc.left), (float)(cd->rc.bottom - cd->rc.top));

    Gdiplus::SolidBrush bgBr(pal.GpHeaderBg);
    g.FillRectangle(&bgBr, rc);

    // Subtle vertical divider & bottom accent line
    Gdiplus::Pen sepPen(pal.GpBorder, 1.0f);
    g.DrawLine(&sepPen, rc.GetRight() - 1.0f, rc.Y + 4.0f, rc.GetRight() - 1.0f, rc.GetBottom() - 4.0f);

    bool isSort = (col == FSortColumn);
    Gdiplus::Pen bottomPen(isSort ? pal.GpAccentLight : pal.GpAccent, isSort ? 2.0f : 1.0f);
    g.DrawLine(&bottomPen, rc.X, rc.GetBottom() - 1.0f, rc.GetRight(), rc.GetBottom() - 1.0f);

    wchar_t text[128] = {0};
    HDITEMW hdi = {0};
    hdi.mask = HDI_TEXT | HDI_FORMAT;
    hdi.pszText = text;
    hdi.cchTextMax = 127;
    Header_GetItem(FHeader, col, &hdi);

    std::wstring caption = text;
    if (isSort)
        caption += FSortAscending ? L" ▲" : L" ▼";

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font hdrFont(&ff, 10.0f, isSort ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::SolidBrush txtBr(isSort ? pal.GpText : pal.GpHeaderText);

    Gdiplus::StringFormat sf;
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sf.SetAlignment((hdi.fmt & HDF_RIGHT) ? Gdiplus::StringAlignmentFar : Gdiplus::StringAlignmentNear);

    Gdiplus::RectF textRc(rc.X + 8.0f, rc.Y, (std::max)(4.0f, rc.Width - 16.0f), rc.Height);
    g.DrawString(caption.c_str(), -1, &hdrFont, textRc, &sf, &txtBr);
}

void TPlayCountDialog::DrawListCell(NMLVCUSTOMDRAW* cd)
{
    int row = (int)cd->nmcd.dwItemSpec;
    int col = cd->iSubItem;
    if (row < 0 || row >= (int)FViewIndices.size()) return;

    TThemePalette pal = GetThemePalette(GetThemeMode());

    RECT cellRc = {};
    ListView_GetSubItemRect(FListView, row, col, LVIR_BOUNDS, &cellRc);
    if (col == 0)
        cellRc.right = cellRc.left + ListView_GetColumnWidth(FListView, 0);

    int cw = cellRc.right - cellRc.left;
    int ch = cellRc.bottom - cellRc.top;
    if (cw <= 0 || ch <= 0) return;

    bool selected = (ListView_GetItemState(FListView, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
    bool hovered = (row == FHoverRow);

    Gdiplus::Color rowBg = (row % 2 == 0) ? pal.GpRowEven : pal.GpRowOdd;
    if (hovered)
        rowBg = pal.GpRowHover;
    if (selected)
        rowBg = AlphaBlendColor(rowBg, pal.GpRowSelected);

    Gdiplus::Graphics g(cd->nmcd.hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::RectF r((float)cellRc.left, (float)cellRc.top, (float)cw, (float)ch);
    Gdiplus::SolidBrush bgBr(rowBg);
    g.FillRectangle(&bgBr, r);

    // Subtle row bottom divider
    Gdiplus::Pen rowSep(Gdiplus::Color(pal.IsDark ? 26 : 18, pal.IsDark ? 255 : 0, pal.IsDark ? 255 : 0, pal.IsDark ? 255 : 0), 1.0f);
    g.DrawLine(&rowSep, r.X, r.GetBottom() - 0.5f, r.GetRight(), r.GetBottom() - 0.5f);

    int idx = FViewIndices[row];
    bool ru = FPlugin && FPlugin->IsRussian();

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font cellFont(&ff, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font smallFont(&ff, 9.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font subPctFont(&ff, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::Color textCol = selected ? Gdiplus::Color(255, 0xFF, 0xFF, 0xFF) : pal.GpText;
    Gdiplus::Color dimCol = selected ? Gdiplus::Color(220, 0xEE, 0xEE, 0xEE) : pal.GpTextDim;
    Gdiplus::SolidBrush textBr(textCol);
    Gdiplus::SolidBrush dimBr(dimCol);

    LVCOLUMNW lvc = {0};
    lvc.mask = LVCF_FMT;
    ListView_GetColumn(FListView, col, &lvc);
    bool alignRight = ((lvc.fmt & LVCFMT_JUSTIFYMASK) == LVCFMT_RIGHT);

    Gdiplus::StringFormat sf;
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sf.SetAlignment(alignRight ? Gdiplus::StringAlignmentFar : Gdiplus::StringAlignmentNear);

    auto drawFormatIconAndRank = [&](const std::wstring& uri) {
        std::wstring fmt = DetectAudioFormatTag(uri);
        Gdiplus::Color badgeCol = GetFormatBadgeColor(fmt);
        float bw = 34.0f, bh = 16.0f;
        float bx = r.X + 6.0f;
        float by = r.Y + (r.Height - bh) * 0.5f;

        Gdiplus::GraphicsPath bp;
        AddRoundedRectPath(bp, Gdiplus::RectF(bx, by, bw, bh), 4.0f);
        Gdiplus::SolidBrush bbr(badgeCol);
        g.FillPath(&bbr, &bp);

        Gdiplus::StringFormat sfB;
        sfB.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfB.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 0xFF, 0xFF, 0xFF));
        g.DrawString(fmt.c_str(), -1, &smallFont, Gdiplus::RectF(bx, by, bw, bh), &sfB, &whiteBr);

        wchar_t numBuf[16];
        swprintf(numBuf, 16, L"%d", row + 1);
        Gdiplus::StringFormat sfR;
        sfR.SetAlignment(Gdiplus::StringAlignmentFar);
        sfR.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::RectF nrc(bx + bw + 4.0f, r.Y, (std::max)(8.0f, r.Width - (bw + 14.0f)), r.Height);
        g.DrawString(numBuf, -1, &cellFont, nrc, &sfR, &dimBr);
    };

    if (FActiveTab == TAB_TRACKS && idx >= 0 && idx < (int)FAllTracks.size())
    {
        const TPlayEntry& e = FAllTracks[idx];
        const std::wstring& uri = e.DisplayURI.empty() ? e.URI : e.DisplayURI;
        double pct = TPlayCountDatabase::ComputeListenPercent(e);

        if (col == 0)
        {
            drawFormatIconAndRank(uri);
            return;
        }
        if (col == 1)
        {
            std::wstring disp = FormatTrackDisplay(e);
            float textH = (pct >= 0.0) ? (r.Height - 6.0f) : r.Height;
            Gdiplus::RectF trc(r.X + 8.0f, r.Y + 1.0f, (std::max)(8.0f, r.Width - 16.0f), textH);
            g.DrawString(disp.c_str(), -1, &cellFont, trc, &sf, &textBr);

            if (pct >= 0.0)
            {
                float barX = r.X + 8.0f;
                float barW = (std::max)(16.0f, r.Width - 16.0f);
                float barY = r.GetBottom() - 4.5f;
                Gdiplus::SolidBrush trackBr(pal.GpProgressBg);
                g.FillRectangle(&trackBr, barX, barY, barW, 2.0f);
                float fillW = barW * (float)(pct / 100.0);
                if (fillW > 0.5f)
                {
                    Gdiplus::SolidBrush fillBr(selected ? Gdiplus::Color(255, 0xFF, 0x8A, 0x80) : pal.GpAccentLight);
                    g.FillRectangle(&fillBr, barX, barY, fillW, 2.0f);
                }
            }
            return;
        }
        if (col == 4) // % прослушано progress bar
        {
            float padX = 8.0f;
            float pctTxtW = 36.0f;
            float barW = (std::max)(16.0f, r.Width - padX * 2.0f - pctTxtW - 6.0f);
            float barH = 7.0f;
            float barX = r.X + padX;
            float barY = r.Y + (r.Height - barH) * 0.5f;

            Gdiplus::GraphicsPath trackP;
            AddRoundedRectPath(trackP, Gdiplus::RectF(barX, barY, barW, barH), 3.5f);
            Gdiplus::SolidBrush trackBr(pal.GpProgressBg);
            g.FillPath(&trackBr, &trackP);

            if (pct > 0.0)
            {
                float fw = barW * (float)(pct / 100.0);
                if (fw < 4.0f) fw = 4.0f;
                Gdiplus::GraphicsPath fillP;
                AddRoundedRectPath(fillP, Gdiplus::RectF(barX, barY, fw, barH), 3.5f);
                Gdiplus::SolidBrush fillBr(selected ? Gdiplus::Color(255, 0xFF, 0x8A, 0x80) : pal.GpAccentLight);
                g.FillPath(&fillBr, &fillP);
            }

            wchar_t pbuf[16];
            if (pct >= 0.0) swprintf(pbuf, 16, L"%d%%", (int)(pct + 0.5));
            else wcscpy(pbuf, L"-");
            Gdiplus::StringFormat sfP;
            sfP.SetAlignment(Gdiplus::StringAlignmentFar);
            sfP.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            g.DrawString(pbuf, -1, &subPctFont,
                Gdiplus::RectF(r.GetRight() - padX - pctTxtW, r.Y, pctTxtW, r.Height), &sfP, &textBr);
            return;
        }

        wchar_t buf[512] = {0};
        switch (col)
        {
        case 2: wcsncpy(buf, e.Album.empty() ? L"-" : e.Album.c_str(), 511); break;
        case 3: swprintf(buf, 512, L"%d", e.Count); break;
        case 5: swprintf(buf, 512, L"%d", e.SkipCount); break;
        case 6: FormatDurationHMS(buf, 512, e.TotalPlayTime); break;
        case 7: FormatTrackLen(buf, 512, e.Duration); break;
        case 8: FormatOleDateShort(buf, 512, e.LastPlayDate); break;
        }
        Gdiplus::RectF trc(r.X + 8.0f, r.Y, (std::max)(8.0f, r.Width - 16.0f), r.Height);
        g.DrawString(buf, -1, &cellFont, trc, &sf, (col == 2 || col == 5 || col == 7 || col == 8) ? &dimBr : &textBr);
        return;
    }

    if (FActiveTab == TAB_HISTORY && idx >= 0 && idx < (int)FAllHistory.size())
    {
        const TPlayHistoryEvent& ev = FAllHistory[idx];
        auto it = FTrackLookup.find(ev.URI);
        if (col == 0)
        {
            std::wstring uri = (it != FTrackLookup.end() && it->second < FAllTracks.size())
                ? (FAllTracks[it->second].DisplayURI.empty() ? FAllTracks[it->second].URI : FAllTracks[it->second].DisplayURI)
                : ev.URI;
            drawFormatIconAndRank(uri);
            return;
        }
        if (col == 2)
        {
            bool isPlay = (ev.EventType == 0);
            const wchar_t* label = isPlay ? (ru ? L"Прослушан" : L"Play") : (ru ? L"Пропущен" : L"Skip");
            Gdiplus::Color pillCol = isPlay
                ? Gdiplus::Color(255, 0x8B, 0x00, 0x00)
                : (pal.IsDark ? Gdiplus::Color(255, 0x45, 0x45, 0x4C) : Gdiplus::Color(255, 0x90, 0x95, 0xA0));
            Gdiplus::GraphicsPath pp;
            Gdiplus::RectF pr(r.X + 8.0f, r.Y + (r.Height - 18.0f) * 0.5f, (std::min)(78.0f, r.Width - 16.0f), 18.0f);
            AddRoundedRectPath(pp, pr, 9.0f);
            Gdiplus::SolidBrush pbr(pillCol);
            g.FillPath(&pbr, &pp);
            Gdiplus::StringFormat sfC;
            sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            Gdiplus::SolidBrush wb(Gdiplus::Color(255, 0xFF, 0xFF, 0xFF));
            g.DrawString(label, -1, &subPctFont, pr, &sfC, &wb);
            return;
        }

        wchar_t buf[512] = {0};
        switch (col)
        {
        case 1: FormatOleDate(buf, 512, ev.Timestamp); break;
        case 3:
        {
            std::wstring disp = (it != FTrackLookup.end() && it->second < FAllTracks.size())
                ? FormatTrackDisplay(FAllTracks[it->second])
                : TPlayCountDatabase::ExtractFileName(ev.URI);
            wcsncpy(buf, disp.c_str(), 511);
            break;
        }
        case 4: FormatDurationHMS(buf, 512, ev.ListenedSeconds); break;
        case 5: wcsncpy(buf, ev.URI.c_str(), 511); break;
        }
        Gdiplus::RectF trc(r.X + 8.0f, r.Y, (std::max)(8.0f, r.Width - 16.0f), r.Height);
        g.DrawString(buf, -1, &cellFont, trc, &sf, (ev.EventType == 1 || col == 5) ? &dimBr : &textBr);
        return;
    }

    // TAB_ARTISTS / TAB_ALBUMS fallback using LVN_GETDISPINFO buffer logic
    wchar_t buf[512] = {0};
    if (FActiveTab == TAB_ARTISTS && idx >= 0 && idx < (int)FAllArtists.size())
    {
        const ArtistStat& a = FAllArtists[idx];
        switch (col)
        {
        case 0: swprintf(buf, 512, L"%d", row + 1); break;
        case 1: wcsncpy(buf, a.Name.c_str(), 511); break;
        case 2: swprintf(buf, 512, L"%d", a.TrackCount); break;
        case 3: swprintf(buf, 512, L"%d", a.PlayCount); break;
        case 4: FormatDurationHMS(buf, 512, a.TotalPlayTime); break;
        case 5:
        {
            double avg = (a.TrackCount > 0) ? ((double)a.PlayCount / a.TrackCount) : 0.0;
            swprintf(buf, 512, L"%.1f", avg);
            break;
        }
        case 6: FormatOleDateShort(buf, 512, a.LastPlayDate); break;
        }
    }
    else if (FActiveTab == TAB_ALBUMS && idx >= 0 && idx < (int)FAllAlbums.size())
    {
        const AlbumStat& al = FAllAlbums[idx];
        switch (col)
        {
        case 0: swprintf(buf, 512, L"%d", row + 1); break;
        case 1:
        {
            std::wstring disp = al.Artist + L" — " + al.Album;
            wcsncpy(buf, disp.c_str(), 511);
            break;
        }
        case 2: swprintf(buf, 512, L"%d", al.TrackCount); break;
        case 3: swprintf(buf, 512, L"%d", al.PlayCount); break;
        case 4: FormatDurationHMS(buf, 512, al.TotalPlayTime); break;
        case 5: FormatOleDateShort(buf, 512, al.LastPlayDate); break;
        }
    }

    Gdiplus::RectF trc(r.X + 8.0f, r.Y, (std::max)(8.0f, r.Width - 16.0f), r.Height);
    g.DrawString(buf, -1, &cellFont, trc, &sf, (col == 0) ? &dimBr : &textBr);
}

void TPlayCountDialog::OnDrawButton(LPDRAWITEMSTRUCT dis)
{
    if (!dis) return;
    TThemePalette pal = GetThemePalette(GetThemeMode());

    if (FGdiplusInitialized)
    {
        Gdiplus::Graphics g(dis->hDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        Gdiplus::SolidBrush parentBg(pal.GpBg);
        g.FillRectangle(&parentBg, (INT)dis->rcItem.left, (INT)dis->rcItem.top,
            (INT)(dis->rcItem.right - dis->rcItem.left), (INT)(dis->rcItem.bottom - dis->rcItem.top));

        Gdiplus::RectF br((float)dis->rcItem.left + 0.5f, (float)dis->rcItem.top + 0.5f,
            (float)(dis->rcItem.right - dis->rcItem.left) - 1.5f,
            (float)(dis->rcItem.bottom - dis->rcItem.top) - 1.5f);

        bool pressed = (dis->itemState & ODS_SELECTED) != 0;
        bool isPrimary = (dis->CtlID == IDC_BTN_PLAYLIST);
        Gdiplus::Color bg = isPrimary
            ? (pressed ? Gdiplus::Color(255, 0x6A, 0x00, 0x00) : pal.GpAccent)
            : (pressed ? pal.GpBtnHover : pal.GpBtnBg);

        Gdiplus::GraphicsPath path;
        AddRoundedRectPath(path, br, 6.0f);
        Gdiplus::SolidBrush fill(bg);
        g.FillPath(&fill, &path);

        if (!isPrimary)
        {
            Gdiplus::Pen border(pal.GpBorder, 1.0f);
            g.DrawPath(&border, &path);
        }

        wchar_t text[64] = {0};
        GetWindowTextW(dis->hwndItem, text, 64);

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font font(&ff, 12.0f, isPrimary ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush txtBr(isPrimary ? Gdiplus::Color(255, 0xFF, 0xFF, 0xFF) : pal.GpText);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(text, -1, &font, br, &sf, &txtBr);
    }
}

//---------------------------------------------------------------------
// Creation & Layout
//---------------------------------------------------------------------

void TPlayCountDialog::OnCreate()
{
    RECT rc;
    GetClientRect(FHWnd, &rc);

    FStatFont = CreateFontW(-16, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    FUIFont = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    FBoldUIFont = CreateFontW(-12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    auto setUI = [this](HWND h, bool bold = false) {
        if (h) SendMessageW(h, WM_SETFONT, (WPARAM)(bold ? FBoldUIFont : FUIFont), TRUE);
    };

    FComboPeriod = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
        520, TABS_TOP + 2, 136, 180, FHWnd, (HMENU)IDC_COMBO_PERIOD, g_hInst, NULL);
    setUI(FComboPeriod);

    FEditSearch = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        664, TABS_TOP + 3, 220, 24, FHWnd, (HMENU)IDC_EDIT_SEARCH, g_hInst, NULL);
    setUI(FEditSearch);

    FBtnClearSearch = CreateWindowW(L"BUTTON", L"×",
        WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
        888, TABS_TOP + 3, 26, 24, FHWnd, (HMENU)IDC_BTN_CLEAR_SEARCH, g_hInst, NULL);

    // Inline Date Range Pickers for History tab (initially hidden)
    FLblDateFrom = CreateWindowW(L"STATIC", L"", WS_CHILD | SS_LEFT | SS_CENTERIMAGE,
        14, TABS_TOP + 36, 48, 24, FHWnd, NULL, g_hInst, NULL);
    setUI(FLblDateFrom);

    FDateFrom = CreateWindowExW(0, DATETIMEPICK_CLASSW, L"",
        WS_CHILD | WS_TABSTOP | DTS_SHORTDATEFORMAT,
        64, TABS_TOP + 36, 112, 24, FHWnd, (HMENU)IDC_DATE_FROM, g_hInst, NULL);
    setUI(FDateFrom);

    FLblDateTo = CreateWindowW(L"STATIC", L"—", WS_CHILD | SS_CENTER | SS_CENTERIMAGE,
        180, TABS_TOP + 36, 18, 24, FHWnd, NULL, g_hInst, NULL);
    setUI(FLblDateTo);

    FDateTo = CreateWindowExW(0, DATETIMEPICK_CLASSW, L"",
        WS_CHILD | WS_TABSTOP | DTS_SHORTDATEFORMAT,
        200, TABS_TOP + 36, 112, 24, FHWnd, (HMENU)IDC_DATE_TO, g_hInst, NULL);
    setUI(FDateTo);

    // Initialize From = 7 days ago, To = today
    {
        SYSTEMTIME stTo = {0};
        GetLocalTime(&stTo);
        double dNow = 0.0;
        SystemTimeToVariantTime(&stTo, &dNow);
        SYSTEMTIME stFrom = {0};
        VariantTimeToSystemTime(dNow - 7.0, &stFrom);
        SendMessageW(FDateFrom, DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&stFrom);
        SendMessageW(FDateTo,   DTM_SETSYSTEMTIME, GDT_VALID, (LPARAM)&stTo);
    }

    FListView = CreateWindowW(WC_LISTVIEWW, NULL,
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_OWNERDATA | LVS_SHOWSELALWAYS,
        14, 186, rc.right - 28, rc.bottom - 234,
        FHWnd, (HMENU)IDC_LISTVIEW, g_hInst, NULL);

    FHeatmapWnd = CreateWindowW(L"PlayCountHeatmapCtrl", NULL,
        WS_CHILD,
        14, 186, rc.right - 28, rc.bottom - 234,
        FHWnd, (HMENU)IDC_HEATMAP, g_hInst, this);

    if (FListView)
    {
        TThemePalette pal = GetThemePalette(GetThemeMode());
        SendMessageW(FListView, WM_SETFONT, (WPARAM)FUIFont, TRUE);
        ListView_SetExtendedListViewStyle(FListView,
            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP);
        ListView_SetTextColor(FListView, pal.Text);
        ListView_SetTextBkColor(FListView, CLR_NONE);
        ListView_SetBkColor(FListView, pal.Bg);

        FRowHeightImgList = ImageList_Create(1, 30, ILC_COLOR32, 1, 1);
        if (FRowHeightImgList)
            ListView_SetImageList(FListView, FRowHeightImgList, LVSIL_SMALL);

        FHeader = ListView_GetHeader(FListView);
        SetWindowSubclass(FListView, ListViewSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
    }

    FBtnPlaylist = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        14, rc.bottom - 38, 168, 28, FHWnd, (HMENU)IDC_BTN_PLAYLIST, g_hInst, NULL);
    FBtnTools = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        190, rc.bottom - 38, 134, 28, FHWnd, (HMENU)IDC_BTN_TOOLS, g_hInst, NULL);
    FBtnRefresh = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        332, rc.bottom - 38, 96, 28, FHWnd, (HMENU)IDC_BTN_REFRESH, g_hInst, NULL);
    FBtnClose = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        rc.right - 108, rc.bottom - 38, 94, 28, FHWnd, (HMENU)IDC_BTN_CLOSE, g_hInst, NULL);

    FHeatmapRenderer.SetDarkTheme(GetThemeMode() == THEME_DARK);
    ApplyLocalization();
    SetupColumnsForTab();
    PopulateData();
    OnSize();
}

void TPlayCountDialog::OnSize()
{
    if (!FHWnd) return;
    RECT rc;
    GetClientRect(FHWnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    // Titlebar buttons (right-aligned)
    int btnW = 40;
    FRcCloseBtn = { w - btnW, 0, w, TITLEBAR_H - 1 };
    FRcMaxBtn   = { w - btnW * 2, 0, w - btnW, TITLEBAR_H - 1 };
    FRcMinBtn   = { w - btnW * 3, 0, w - btnW * 2, TITLEBAR_H - 1 };
    FRcThemeBtn = { w - btnW * 4, 0, w - btnW * 3, TITLEBAR_H - 1 };

    // 5 Pill tab rects
    int tx = 14;
    const int tabWidths[5] = { 82, 108, 92, 86, 98 };
    for (int i = 0; i < 5; i++)
    {
        FRcTabs[i] = { tx, TABS_TOP, tx + tabWidths[i], TABS_TOP + TABS_H };
        tx += tabWidths[i] + 6;
    }
    if (!FTabAnimInit || !IsWindowVisible(FHWnd))
    {
        FTabAnimX = (float)FRcTabs[(int)FActiveTab].left;
        FTabAnimW = (float)(FRcTabs[(int)FActiveTab].right - FRcTabs[(int)FActiveTab].left);
        FTabAnimInit = true;
    }

    int rightEdge = w - 14;
    int clearW = 26;
    int periodW = 136;
    int searchX = tx + 8;
    int searchW = rightEdge - clearW - 4 - periodW - 8 - searchX;
    if (searchW < 100) searchW = 100;

    int pX = rightEdge - clearW - 4 - searchW - 8 - periodW;
    if (pX < tx + 8)
    {
        pX = tx + 8;
        searchW = rightEdge - clearW - 4 - (pX + periodW + 8);
        if (searchW < 80) searchW = 80;
    }

    if (FComboPeriod)    MoveWindow(FComboPeriod, pX, TABS_TOP + 3, periodW, 180, TRUE);
    if (FEditSearch)     MoveWindow(FEditSearch, pX + periodW + 8, TABS_TOP + 4, searchW, 24, TRUE);
    if (FBtnClearSearch) MoveWindow(FBtnClearSearch, rightEdge - clearW, TABS_TOP + 4, clearW, 24, TRUE);

    bool showDateFilter = (FActiveTab == TAB_HISTORY);
    int contentTop = TABS_TOP + TABS_H + (showDateFilter ? 40 : 12);

    if (FLblDateFrom)
    {
        ShowWindow(FLblDateFrom, showDateFilter ? SW_SHOW : SW_HIDE);
        MoveWindow(FLblDateFrom, 14, TABS_TOP + TABS_H + 8, 76, 24, TRUE);
    }
    if (FDateFrom)
    {
        ShowWindow(FDateFrom, showDateFilter ? SW_SHOW : SW_HIDE);
        MoveWindow(FDateFrom, 94, TABS_TOP + TABS_H + 8, 114, 24, TRUE);
    }
    if (FLblDateTo)
    {
        ShowWindow(FLblDateTo, showDateFilter ? SW_SHOW : SW_HIDE);
        MoveWindow(FLblDateTo, 212, TABS_TOP + TABS_H + 8, 18, 24, TRUE);
    }
    if (FDateTo)
    {
        ShowWindow(FDateTo, showDateFilter ? SW_SHOW : SW_HIDE);
        MoveWindow(FDateTo, 234, TABS_TOP + TABS_H + 8, 114, 24, TRUE);
    }

    int contentH = h - contentTop - 48;
    if (contentH < 100) contentH = 100;
    if (FListView)   MoveWindow(FListView, 14, contentTop, w - 28, contentH, TRUE);
    if (FHeatmapWnd) MoveWindow(FHeatmapWnd, 14, contentTop, w - 28, contentH, TRUE);

    int btnY = h - 38;
    if (FBtnPlaylist) MoveWindow(FBtnPlaylist, 14, btnY, 168, 28, TRUE);
    if (FBtnTools)    MoveWindow(FBtnTools, 190, btnY, 134, 28, TRUE);
    if (FBtnRefresh)  MoveWindow(FBtnRefresh, 332, btnY, 96, 28, TRUE);
    if (FBtnClose)    MoveWindow(FBtnClose, w - 108, btnY, 94, 28, TRUE);

    InvalidateRect(FHWnd, NULL, FALSE);
}

void TPlayCountDialog::OnDestroy()
{
    if (FHWnd)
    {
        KillTimer(FHWnd, IDT_SEARCH_DEBOUNCE);
        KillTimer(FHWnd, IDT_TAB_ANIM);
    }
    if (FListView)
        RemoveWindowSubclass(FListView, ListViewSubclassProc, 1);

    FreeMainBuffer();
    FreeHeatmapBuffer();

    if (FRowHeightImgList)
    {
        ImageList_Destroy(FRowHeightImgList);
        FRowHeightImgList = NULL;
    }

    if (FGdiplusInitialized)
    {
        Gdiplus::GdiplusShutdown(FGdiplusToken);
        FGdiplusToken = 0;
        FGdiplusInitialized = false;
    }
    if (FStatFont)    { DeleteObject(FStatFont);    FStatFont = NULL; }
    if (FUIFont)      { DeleteObject(FUIFont);      FUIFont = NULL; }
    if (FBoldUIFont)  { DeleteObject(FBoldUIFont);  FBoldUIFont = NULL; }
    if (FBgBrush)     { DeleteObject(FBgBrush);     FBgBrush = NULL; }
    if (FAltBrush)    { DeleteObject(FAltBrush);    FAltBrush = NULL; }
    if (FHeaderBrush) { DeleteObject(FHeaderBrush); FHeaderBrush = NULL; }
    if (FCtrlBrush)   { DeleteObject(FCtrlBrush);   FCtrlBrush = NULL; }

    FHWnd = NULL;
    FListView = NULL;
    FHeatmapWnd = NULL;
    FHeader = NULL;
    FComboPeriod = NULL;
    FEditSearch = NULL;
    FBtnClearSearch = NULL;
    FLblDateFrom = NULL;
    FDateFrom = NULL;
    FLblDateTo = NULL;
    FDateTo = NULL;
    FBtnPlaylist = NULL;
    FBtnTools = NULL;
    FBtnRefresh = NULL;
    FBtnClose = NULL;
    FMouseTracking = false;
    FMainMouseTracking = false;
    FHoveredTitleBtn = -1;
    FPressedTitleBtn = -1;
    FHoveredTab = -1;
    FTabAnimInit = false;
    FHoverRow = -1;

    FAllTracks.clear();
    FAllArtists.clear();
    FAllAlbums.clear();
    FAllHistory.clear();
    FTrackLookup.clear();
    FViewIndices.clear();
}

void TPlayCountDialog::ApplyLocalization()
{
    if (!FHWnd || !FPlugin) return;
    bool ru = FPlugin->IsRussian();

    SetWindowTextW(FHWnd, ru ? L"PlayCount Tracker — Статистика прослушиваний" : L"PlayCount Tracker — Listening Statistics");

    FHeatmapRenderer.SetRussian(ru);
    FHeatmapNeedsRedraw = true;
    if (FHeatmapWnd && IsWindowVisible(FHeatmapWnd))
        InvalidateRect(FHeatmapWnd, NULL, FALSE);

    int curP = FPeriodIndex;
    SendMessageW(FComboPeriod, CB_RESETCONTENT, 0, 0);
    SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За всё время" : L"All Time"));
    SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"Сегодня" : L"Today"));
    SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За 7 дней" : L"Last 7 Days"));
    SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За 30 дней" : L"Last 30 Days"));
    SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За год" : L"Last Year"));
    if (FActiveTab == TAB_HISTORY)
        SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"Диапазон дат" : L"Custom Range"));
    else if (curP == 5)
        curP = 0;
    FPeriodIndex = curP;
    SendMessageW(FComboPeriod, CB_SETCURSEL, curP, 0);

    SendMessageW(FEditSearch, EM_SETCUEBANNER, FALSE,
        (LPARAM)(ru ? L"Поиск: исполнитель, трек, альбом..." : L"Search artist, title, album..."));

    if (FLblDateFrom) SetWindowTextW(FLblDateFrom, ru ? L"Диапазон:" : L"Date range:");

    SetWindowTextW(FBtnPlaylist, ru ? L"Плейлист Топ-50" : L"Create Top-50 Playlist");
    SetWindowTextW(FBtnTools,    ru ? L"Инструменты ▾" : L"Tools ▾");
    SetWindowTextW(FBtnRefresh,  ru ? L"Обновить" : L"Refresh");
    SetWindowTextW(FBtnClose,    ru ? L"Закрыть" : L"Close");

    SetupColumnsForTab();
    UpdateSummaryLabels();
    InvalidateRect(FHWnd, NULL, FALSE);
}

//---------------------------------------------------------------------
// Tabs, Columns & Data Population
//---------------------------------------------------------------------

void TPlayCountDialog::SwitchTab(TStatsTab Tab, bool ClearHeatmapSlot)
{
    bool slotWasActive = (FHeatmapDateYear > 0);
    if (ClearHeatmapSlot)
    {
        FHeatmapDateYear = 0;
        FHeatmapDateMonth = 0;
        FHeatmapDateDay = 0;
    }

    if (FActiveTab == Tab)
    {
        if (ClearHeatmapSlot && slotWasActive)
            PopulateData();
        return;
    }

    TStatsTab prevTab = FActiveTab;
    FActiveTab = Tab;

    // Update period dropdown for History custom range option
    if ((prevTab == TAB_HISTORY) != (Tab == TAB_HISTORY))
    {
        bool ru = FPlugin && FPlugin->IsRussian();
        int curP = FPeriodIndex;
        SendMessageW(FComboPeriod, CB_RESETCONTENT, 0, 0);
        SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За всё время" : L"All Time"));
        SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"Сегодня" : L"Today"));
        SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За 7 дней" : L"Last 7 Days"));
        SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За 30 дней" : L"Last 30 Days"));
        SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"За год" : L"Last Year"));
        if (Tab == TAB_HISTORY)
            SendMessageW(FComboPeriod, CB_ADDSTRING, 0, (LPARAM)(ru ? L"Диапазон дат" : L"Custom Range"));
        else if (curP == 5)
            curP = 0;
        FPeriodIndex = curP;
        SendMessageW(FComboPeriod, CB_SETCURSEL, curP, 0);
    }

    if (FListView)   ShowWindow(FListView, (FActiveTab == TAB_HEATMAP) ? SW_HIDE : SW_SHOW);
    if (FHeatmapWnd) ShowWindow(FHeatmapWnd, (FActiveTab == TAB_HEATMAP) ? SW_SHOW : SW_HIDE);

    if (FActiveTab == TAB_TRACKS)       { FSortColumn = 3; FSortAscending = false; }
    else if (FActiveTab == TAB_ARTISTS) { FSortColumn = 3; FSortAscending = false; }
    else if (FActiveTab == TAB_ALBUMS)  { FSortColumn = 3; FSortAscending = false; }
    else if (FActiveTab == TAB_HISTORY) { FSortColumn = 1; FSortAscending = false; }

    FHoverRow = -1;
    OnSize();
    SetupColumnsForTab();
    PopulateData();
    SetTimer(FHWnd, IDT_TAB_ANIM, 16, NULL);
}

void TPlayCountDialog::SetupColumnsForTab()
{
    if (!FListView || FActiveTab == TAB_HEATMAP) return;
    while (ListView_DeleteColumn(FListView, 0)) {}

    bool ru = FPlugin && FPlugin->IsRussian();
    LVCOLUMNW lvc = {0};
    lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;

    auto addCol = [&](int idx, const wchar_t* text, int width, int fmt = LVCFMT_LEFT) {
        lvc.fmt = fmt;
        lvc.cx = width;
        lvc.pszText = const_cast<LPWSTR>(text);
        ListView_InsertColumn(FListView, idx, &lvc);
    };

    if (FActiveTab == TAB_TRACKS)
    {
        addCol(0, L"#", 84, LVCFMT_LEFT);
        addCol(1, ru ? L"Исполнитель — Название" : L"Artist - Title", 250, LVCFMT_LEFT);
        addCol(2, ru ? L"Альбом" : L"Album", 145, LVCFMT_LEFT);
        addCol(3, ru ? L"Просл." : L"Plays", 60, LVCFMT_RIGHT);
        addCol(4, ru ? L"% прослушано" : L"Listened %", 112, LVCFMT_LEFT);
        addCol(5, ru ? L"Проп." : L"Skips", 54, LVCFMT_RIGHT);
        addCol(6, ru ? L"Время" : L"Listen Time", 84, LVCFMT_RIGHT);
        addCol(7, ru ? L"Длит." : L"Length", 58, LVCFMT_RIGHT);
        addCol(8, ru ? L"Последний раз" : L"Last Played", 96, LVCFMT_LEFT);
    }
    else if (FActiveTab == TAB_ARTISTS)
    {
        addCol(0, L"#", 48, LVCFMT_LEFT);
        addCol(1, ru ? L"Исполнитель" : L"Artist", 320, LVCFMT_LEFT);
        addCol(2, ru ? L"Треков" : L"Tracks", 80, LVCFMT_RIGHT);
        addCol(3, ru ? L"Просл." : L"Plays", 90, LVCFMT_RIGHT);
        addCol(4, ru ? L"Общее время" : L"Total Time", 120, LVCFMT_RIGHT);
        addCol(5, ru ? L"Ср./трек" : L"Avg/Track", 85, LVCFMT_RIGHT);
        addCol(6, ru ? L"Последний раз" : L"Last Played", 130, LVCFMT_LEFT);
    }
    else if (FActiveTab == TAB_ALBUMS)
    {
        addCol(0, L"#", 48, LVCFMT_LEFT);
        addCol(1, ru ? L"Исполнитель — Альбом" : L"Artist - Album", 400, LVCFMT_LEFT);
        addCol(2, ru ? L"Треков" : L"Tracks", 80, LVCFMT_RIGHT);
        addCol(3, ru ? L"Просл." : L"Plays", 90, LVCFMT_RIGHT);
        addCol(4, ru ? L"Общее время" : L"Total Time", 120, LVCFMT_RIGHT);
        addCol(5, ru ? L"Последний раз" : L"Last Played", 130, LVCFMT_LEFT);
    }
    else // TAB_HISTORY
    {
        addCol(0, L"#", 84, LVCFMT_LEFT);
        addCol(1, ru ? L"Дата и время" : L"Date / Time", 132, LVCFMT_LEFT);
        addCol(2, ru ? L"Событие" : L"Event", 96, LVCFMT_LEFT);
        addCol(3, ru ? L"Трек" : L"Track", 310, LVCFMT_LEFT);
        addCol(4, ru ? L"Слушали" : L"Listened", 84, LVCFMT_RIGHT);
        addCol(5, ru ? L"Путь" : L"Path", 200, LVCFMT_LEFT);
    }
}

int TPlayCountDialog::GetPeriodDays() const
{
    switch (FPeriodIndex)
    {
    case 1: return 1;
    case 2: return 7;
    case 3: return 30;
    case 4: return 365;
    default: return 0;
    }
}

std::wstring TPlayCountDialog::FormatTrackDisplay(const TPlayEntry& e) const
{
    std::wstring fname = TPlayCountDatabase::ExtractFileName(e.DisplayURI.empty() ? e.URI : e.DisplayURI);
    bool hasArtist = !e.Artist.empty() && e.Artist != L"Unknown";
    bool hasTitle = !e.Title.empty();

    if (hasArtist && hasTitle)
        return e.Artist + L" - " + e.Title;
    if (hasTitle)
        return e.Title;
    if (hasArtist && !fname.empty())
        return e.Artist + L" - " + fname;
    return !fname.empty() ? fname : e.URI;
}

void TPlayCountDialog::PopulateData()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    TPlayCountDatabase* DB = FPlugin->GetDB();
    int days = GetPeriodDays();

    FAllTracks.clear();
    FAllArtists.clear();
    FAllAlbums.clear();
    FAllHistory.clear();
    FTrackLookup.clear();

    if (FActiveTab == TAB_TRACKS)
    {
        if (FHeatmapDateYear > 0)
        {
            DB->GetTracksForDate(FHeatmapDateYear, FHeatmapDateMonth, FHeatmapDateDay, FSearchQuery.c_str(), FAllTracks);
        }
        else
        {
            std::vector<TPlayEntry> raw;
            DB->GetPeriodEntries(days, raw);
            FAllTracks.reserve(raw.size());
            for (size_t i = 0; i < raw.size(); i++)
            {
                if (raw[i].Count > 0 || raw[i].SkipCount > 0)
                    FAllTracks.push_back(raw[i]);
            }
        }
    }
    else if (FActiveTab == TAB_ARTISTS)
    {
        DB->GetTopArtists(0, FAllArtists, days);
    }
    else if (FActiveTab == TAB_ALBUMS)
    {
        DB->GetTopAlbums(0, FAllAlbums, days);
    }
    else if (FActiveTab == TAB_HISTORY)
    {
        DB->CopyEntries(FAllTracks);
        for (size_t i = 0; i < FAllTracks.size(); i++)
            FTrackLookup[FAllTracks[i].URI] = i;

        std::vector<TPlayHistoryEvent> hist;
        DB->CopyHistory(hist);

        if (FPeriodIndex == 5 && FDateFrom && FDateTo)
        {
            SYSTEMTIME stFrom = {0}, stTo = {0};
            double fromDate = 0.0, toDate = 0.0;
            if (SendMessageW(FDateFrom, DTM_GETSYSTEMTIME, 0, (LPARAM)&stFrom) == GDT_VALID &&
                SendMessageW(FDateTo, DTM_GETSYSTEMTIME, 0, (LPARAM)&stTo) == GDT_VALID)
            {
                stFrom.wHour = 0; stFrom.wMinute = 0; stFrom.wSecond = 0; stFrom.wMilliseconds = 0;
                stTo.wHour = 23; stTo.wMinute = 59; stTo.wSecond = 59; stTo.wMilliseconds = 999;
                SystemTimeToVariantTime(&stFrom, &fromDate);
                SystemTimeToVariantTime(&stTo, &toDate);
                if (fromDate > toDate) std::swap(fromDate, toDate);
                for (size_t i = 0; i < hist.size(); i++)
                {
                    if (hist[i].Timestamp >= fromDate && hist[i].Timestamp <= toDate + (1.0 / 86400.0))
                        FAllHistory.push_back(hist[i]);
                }
            }
            else
            {
                FAllHistory = hist;
            }
        }
        else
        {
            double cutoff = 0.0;
            if (days > 0)
            {
                SYSTEMTIME st;
                GetLocalTime(&st);
                if (days == 1) { st.wHour = 0; st.wMinute = 0; st.wSecond = 0; st.wMilliseconds = 0; }
                SystemTimeToVariantTime(&st, &cutoff);
                if (days > 1) cutoff -= (double)days;
            }
            for (size_t i = 0; i < hist.size(); i++)
            {
                if (days == 0 || hist[i].Timestamp >= cutoff)
                    FAllHistory.push_back(hist[i]);
            }
        }
    }
    else // TAB_HEATMAP
    {
        DB->GetActivityCalendar(days, FSearchQuery.c_str(), FHeatmapData);
        FHeatmapNeedsRedraw = true;
        if (FHeatmapWnd && IsWindowVisible(FHeatmapWnd))
            InvalidateRect(FHeatmapWnd, NULL, FALSE);
    }

    ApplyFilterAndSort();
    UpdateSummaryLabels();
}

void TPlayCountDialog::ApplyFilterAndSort()
{
    if (!FListView) return;

    std::wstring needle = FSearchQuery;
    if (!needle.empty())
        CharLowerBuffW(&needle[0], (DWORD)needle.size());

    FViewIndices.clear();
    if (FActiveTab == TAB_HEATMAP)
    {
        UpdateSummaryLabels();
        return;
    }
    if (FActiveTab == TAB_TRACKS)
    {
        FViewIndices.reserve(FAllTracks.size());
        for (size_t i = 0; i < FAllTracks.size(); i++)
        {
            const TPlayEntry& e = FAllTracks[i];
            if (needle.empty() ||
                ContainsIgnoreCase(e.Artist, needle) ||
                ContainsIgnoreCase(e.Title, needle) ||
                ContainsIgnoreCase(e.Album, needle) ||
                ContainsIgnoreCase(e.URI, needle))
            {
                FViewIndices.push_back((int)i);
            }
        }

        std::sort(FViewIndices.begin(), FViewIndices.end(), [this](int a, int b) {
            const TPlayEntry& ea = FAllTracks[a];
            const TPlayEntry& eb = FAllTracks[b];
            int cmp = 0;
            switch (FSortColumn)
            {
            case 0: cmp = a - b; break;
            case 1: cmp = _wcsicmp(FormatTrackDisplay(ea).c_str(), FormatTrackDisplay(eb).c_str()); break;
            case 2: cmp = _wcsicmp(ea.Album.c_str(), eb.Album.c_str()); break;
            case 3: cmp = ea.Count - eb.Count; break;
            case 4:
            {
                double pa = TPlayCountDatabase::ComputeListenPercent(ea);
                double pb = TPlayCountDatabase::ComputeListenPercent(eb);
                cmp = (pa < pb) ? -1 : (pa > pb ? 1 : 0);
                break;
            }
            case 5: cmp = ea.SkipCount - eb.SkipCount; break;
            case 6: cmp = (ea.TotalPlayTime < eb.TotalPlayTime) ? -1 : (ea.TotalPlayTime > eb.TotalPlayTime ? 1 : 0); break;
            case 7: cmp = (ea.Duration < eb.Duration) ? -1 : (ea.Duration > eb.Duration ? 1 : 0); break;
            case 8: cmp = (ea.LastPlayDate < eb.LastPlayDate) ? -1 : (ea.LastPlayDate > eb.LastPlayDate ? 1 : 0); break;
            }
            if (!FSortAscending) cmp = -cmp;
            if (cmp == 0) cmp = a - b;
            return cmp < 0;
        });
    }
    else if (FActiveTab == TAB_ARTISTS)
    {
        FViewIndices.reserve(FAllArtists.size());
        for (size_t i = 0; i < FAllArtists.size(); i++)
        {
            if (needle.empty() || ContainsIgnoreCase(FAllArtists[i].Name, needle))
                FViewIndices.push_back((int)i);
        }

        std::sort(FViewIndices.begin(), FViewIndices.end(), [this](int a, int b) {
            const ArtistStat& aa = FAllArtists[a];
            const ArtistStat& ab = FAllArtists[b];
            int cmp = 0;
            switch (FSortColumn)
            {
            case 0: cmp = a - b; break;
            case 1: cmp = _wcsicmp(aa.Name.c_str(), ab.Name.c_str()); break;
            case 2: cmp = aa.TrackCount - ab.TrackCount; break;
            case 3: cmp = aa.PlayCount - ab.PlayCount; break;
            case 4: cmp = (aa.TotalPlayTime < ab.TotalPlayTime) ? -1 : (aa.TotalPlayTime > ab.TotalPlayTime ? 1 : 0); break;
            case 5:
            {
                double avA = (aa.TrackCount > 0) ? ((double)aa.PlayCount / aa.TrackCount) : 0.0;
                double avB = (ab.TrackCount > 0) ? ((double)ab.PlayCount / ab.TrackCount) : 0.0;
                cmp = (avA < avB) ? -1 : (avA > avB ? 1 : 0);
                break;
            }
            case 6: cmp = (aa.LastPlayDate < ab.LastPlayDate) ? -1 : (aa.LastPlayDate > ab.LastPlayDate ? 1 : 0); break;
            }
            if (!FSortAscending) cmp = -cmp;
            if (cmp == 0) cmp = a - b;
            return cmp < 0;
        });
    }
    else if (FActiveTab == TAB_ALBUMS)
    {
        FViewIndices.reserve(FAllAlbums.size());
        for (size_t i = 0; i < FAllAlbums.size(); i++)
        {
            if (needle.empty() ||
                ContainsIgnoreCase(FAllAlbums[i].Artist, needle) ||
                ContainsIgnoreCase(FAllAlbums[i].Album, needle))
            {
                FViewIndices.push_back((int)i);
            }
        }

        std::sort(FViewIndices.begin(), FViewIndices.end(), [this](int a, int b) {
            const AlbumStat& aa = FAllAlbums[a];
            const AlbumStat& ab = FAllAlbums[b];
            int cmp = 0;
            switch (FSortColumn)
            {
            case 0: cmp = a - b; break;
            case 1: cmp = _wcsicmp((aa.Artist + L" - " + aa.Album).c_str(), (ab.Artist + L" - " + ab.Album).c_str()); break;
            case 2: cmp = aa.TrackCount - ab.TrackCount; break;
            case 3: cmp = aa.PlayCount - ab.PlayCount; break;
            case 4: cmp = (aa.TotalPlayTime < ab.TotalPlayTime) ? -1 : (aa.TotalPlayTime > ab.TotalPlayTime ? 1 : 0); break;
            case 5: cmp = (aa.LastPlayDate < ab.LastPlayDate) ? -1 : (aa.LastPlayDate > ab.LastPlayDate ? 1 : 0); break;
            }
            if (!FSortAscending) cmp = -cmp;
            if (cmp == 0) cmp = a - b;
            return cmp < 0;
        });
    }
    else // TAB_HISTORY
    {
        FViewIndices.reserve(FAllHistory.size());
        for (size_t i = 0; i < FAllHistory.size(); i++)
        {
            const TPlayHistoryEvent& ev = FAllHistory[i];
            if (needle.empty())
            {
                FViewIndices.push_back((int)i);
                continue;
            }
            auto it = FTrackLookup.find(ev.URI);
            bool match = ContainsIgnoreCase(ev.URI, needle);
            if (!match && it != FTrackLookup.end() && it->second < FAllTracks.size())
            {
                const TPlayEntry& e = FAllTracks[it->second];
                match = ContainsIgnoreCase(e.Artist, needle) ||
                        ContainsIgnoreCase(e.Title, needle) ||
                        ContainsIgnoreCase(e.Album, needle);
            }
            if (match)
                FViewIndices.push_back((int)i);
        }

        std::sort(FViewIndices.begin(), FViewIndices.end(), [this](int a, int b) {
            const TPlayHistoryEvent& ea = FAllHistory[a];
            const TPlayHistoryEvent& eb = FAllHistory[b];
            int cmp = 0;
            switch (FSortColumn)
            {
            case 0: cmp = a - b; break;
            case 1: cmp = (ea.Timestamp < eb.Timestamp) ? -1 : (ea.Timestamp > eb.Timestamp ? 1 : 0); break;
            case 2: cmp = ea.EventType - eb.EventType; break;
            case 3: cmp = _wcsicmp(ea.URI.c_str(), eb.URI.c_str()); break;
            case 4: cmp = (ea.ListenedSeconds < eb.ListenedSeconds) ? -1 : (ea.ListenedSeconds > eb.ListenedSeconds ? 1 : 0); break;
            case 5: cmp = _wcsicmp(ea.URI.c_str(), eb.URI.c_str()); break;
            }
            if (!FSortAscending) cmp = -cmp;
            if (cmp == 0) cmp = b - a;
            return cmp < 0;
        });
    }

    FHoverRow = -1;
    ListView_DeleteAllItems(FListView);
    ListView_SetItemCount(FListView, (int)FViewIndices.size());
    UpdateSortArrow();
    InvalidateRect(FListView, NULL, TRUE);
}

void TPlayCountDialog::UpdateSortArrow()
{
    if (!FHeader) return;
    int colCount = Header_GetItemCount(FHeader);
    for (int i = 0; i < colCount; i++)
    {
        HDITEMW hdi = { HDI_FORMAT };
        Header_GetItem(FHeader, i, &hdi);
        hdi.fmt &= ~(HDF_SORTDOWN | HDF_SORTUP);
        if (i == FSortColumn)
            hdi.fmt |= FSortAscending ? HDF_SORTUP : HDF_SORTDOWN;
        Header_SetItem(FHeader, i, &hdi);
    }
    InvalidateRect(FHeader, NULL, TRUE);
}

void TPlayCountDialog::UpdateSummaryLabels()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    FPlugin->GetDB()->GetSummaryStats(FSummaryStats);
    if (FHWnd)
    {
        RECT dashRc = { 0, CARDS_TOP, 4096, CARDS_TOP + CARDS_H + 8 };
        InvalidateRect(FHWnd, &dashRc, FALSE);
    }
}

//---------------------------------------------------------------------
// Commands & Interactions
//---------------------------------------------------------------------

bool TPlayCountDialog::GetSelectedTrackInfo(TPlayEntry& OutEntry) const
{
    if (!FListView) return false;
    int sel = ListView_GetNextItem(FListView, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)FViewIndices.size()) return false;
    int idx = FViewIndices[sel];

    if (FActiveTab == TAB_TRACKS && idx >= 0 && idx < (int)FAllTracks.size())
    {
        OutEntry = FAllTracks[idx];
        return true;
    }
    if (FActiveTab == TAB_HISTORY && idx >= 0 && idx < (int)FAllHistory.size())
    {
        auto it = FTrackLookup.find(FAllHistory[idx].URI);
        if (it != FTrackLookup.end() && it->second < FAllTracks.size())
        {
            OutEntry = FAllTracks[it->second];
            return true;
        }
        OutEntry = TPlayEntry();
        OutEntry.URI = FAllHistory[idx].URI;
        OutEntry.DisplayURI = FAllHistory[idx].URI;
        OutEntry.Title = TPlayCountDatabase::ExtractFileName(FAllHistory[idx].URI);
        return true;
    }
    return false;
}

std::wstring TPlayCountDialog::GetSelectedTrackURI() const
{
    TPlayEntry e;
    if (!GetSelectedTrackInfo(e)) return L"";
    return e.DisplayURI.empty() ? e.URI : e.DisplayURI;
}

void TPlayCountDialog::OnListDoubleClick()
{
    int sel = ListView_GetNextItem(FListView, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)FViewIndices.size()) return;
    int idx = FViewIndices[sel];

    if (FActiveTab == TAB_TRACKS || FActiveTab == TAB_HISTORY)
    {
        std::wstring uri = GetSelectedTrackURI();
        if (!uri.empty() && FPlugin)
            FPlugin->PlayTrack(uri.c_str());
    }
    else if (FActiveTab == TAB_ARTISTS && idx >= 0 && idx < (int)FAllArtists.size())
    {
        FSearchQuery = FAllArtists[idx].Name;
        if (FEditSearch) SetWindowTextW(FEditSearch, FSearchQuery.c_str());
        SwitchTab(TAB_TRACKS);
    }
    else if (FActiveTab == TAB_ALBUMS && idx >= 0 && idx < (int)FAllAlbums.size())
    {
        FSearchQuery = FAllAlbums[idx].Album;
        if (FEditSearch) SetWindowTextW(FEditSearch, FSearchQuery.c_str());
        SwitchTab(TAB_TRACKS);
    }
}

void TPlayCountDialog::OnListRightClick(POINT screenPt)
{
    int sel = ListView_GetNextItem(FListView, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)FViewIndices.size()) return;
    int idx = FViewIndices[sel];
    bool ru = FPlugin && FPlugin->IsRussian();

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    if (FActiveTab == TAB_TRACKS || FActiveTab == TAB_HISTORY)
    {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_PLAY,         ru ? L"Воспроизвести в AIMP" : L"Play in AIMP");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_ADD_PLAYLIST, ru ? L"Добавить в активный плейлист" : L"Add to Active Playlist");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_OPEN_FOLDER,  ru ? L"Открыть папку с файлом" : L"Open File Location");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_LIERTAGS,     ru ? L"Отправить в LierTags" : L"Send to LierTags");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_EDIT_COUNT,   ru ? L"Изменить счётчик..." : L"Edit Play Count...");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_DELETE_ENTRY, ru ? L"Удалить из статистики" : L"Remove from Statistics");
    }
    else
    {
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_DRILL_DOWN,      ru ? L"Показать треки" : L"Show Tracks");
        AppendMenuW(hMenu, MF_STRING, IDM_CTX_ARTIST_PLAYLIST, ru ? L"Создать плейлист в AIMP" : L"Create Playlist in AIMP");
    }

    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenPt.x, screenPt.y, 0, FHWnd, NULL);
    DestroyMenu(hMenu);

    if (cmd == IDM_CTX_PLAY)
    {
        std::wstring uri = GetSelectedTrackURI();
        if (!uri.empty() && FPlugin) FPlugin->PlayTrack(uri.c_str());
    }
    else if (cmd == IDM_CTX_ADD_PLAYLIST)
    {
        std::wstring uri = GetSelectedTrackURI();
        if (!uri.empty() && FPlugin) FPlugin->AddTrackToActivePlaylist(uri.c_str());
    }
    else if (cmd == IDM_CTX_OPEN_FOLDER)
    {
        std::wstring uri = GetSelectedTrackURI();
        std::wstring file = TPlayCountDatabase::ExtractContainerPath(uri);
        if (!file.empty())
        {
            std::wstring param = L"/select,\"" + file + L"\"";
            ShellExecuteW(FHWnd, L"open", L"explorer.exe", param.c_str(), NULL, SW_SHOWNORMAL);
        }
    }
    else if (cmd == IDM_CTX_LIERTAGS)
    {
        TPlayEntry track;
        if (GetSelectedTrackInfo(track))
        {
            std::wstring rawPath = track.DisplayURI.empty() ? track.URI : track.DisplayURI;
            std::wstring container = TPlayCountDatabase::ExtractContainerPath(rawPath);
            if (!container.empty()) rawPath = container;

            HCURSOR oldCur = SetCursor(LoadCursor(NULL, IDC_WAIT));
            TLierTagsResponse res = SendTrackToLierTags(track.Title, track.Artist, track.Album, rawPath);
            SetCursor(oldCur);

            if (res.Status == LIERTAGS_OK)
            {
                MessageBoxW(FHWnd,
                    ru ? L"Трек успешно отправлен в LierTags." : L"Track sent to LierTags successfully.",
                    L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
            }
            else if (res.Status == LIERTAGS_NOT_RUNNING)
            {
                MessageBoxW(FHWnd,
                    ru ? L"Запустите LierTags для редактирования тегов" : L"Launch LierTags to edit tags",
                    L"PlayCount Tracker", MB_OK | MB_ICONWARNING);
            }
            else
            {
                wchar_t msg[160];
                if (ru) swprintf(msg, 160, L"LierTags вернул ошибку HTTP %lu.", res.HttpCode);
                else    swprintf(msg, 160, L"LierTags returned HTTP error %lu.", res.HttpCode);
                MessageBoxW(FHWnd, msg, L"PlayCount Tracker", MB_OK | MB_ICONERROR);
            }
        }
    }
    else if (cmd == IDM_CTX_EDIT_COUNT)
    {
        std::wstring uri = GetSelectedTrackURI();
        if (!uri.empty() && FPlugin && FPlugin->GetDB())
        {
            TPlayEntry entry;
            if (FPlugin->GetDB()->GetEntry(uri.c_str(), entry))
            {
                int newCnt = entry.Count;
                if (PromptForInt(
                    ru ? L"Изменить счётчик" : L"Edit Play Count",
                    ru ? L"Новое количество прослушиваний:" : L"Enter new play count:",
                    entry.Count, newCnt))
                {
                    if (newCnt < 0) newCnt = 0;
                    FPlugin->GetDB()->SetCount(uri.c_str(), newCnt, entry.LastPlayDate);
                    FPlugin->SaveDatabaseNow();
                    PopulateData();
                }
            }
        }
    }
    else if (cmd == IDM_CTX_DELETE_ENTRY)
    {
        std::wstring uri = GetSelectedTrackURI();
        if (!uri.empty() && FPlugin && FPlugin->GetDB())
        {
            if (MessageBoxW(FHWnd,
                ru ? L"Удалить выбранный трек и его историю из базы статистики?" : L"Remove selected track and its history from the database?",
                ru ? L"Подтверждение" : L"Confirm", MB_YESNO | MB_ICONQUESTION) == IDYES)
            {
                FPlugin->GetDB()->DeleteEntry(uri.c_str());
                FPlugin->SaveDatabaseNow();
                PopulateData();
            }
        }
    }
    else if (cmd == IDM_CTX_DRILL_DOWN)
    {
        OnListDoubleClick();
    }
    else if (cmd == IDM_CTX_ARTIST_PLAYLIST && FPlugin && FPlugin->GetDB())
    {
        std::vector<TPlayEntry> entries;
        FPlugin->GetDB()->GetPeriodEntries(GetPeriodDays(), entries);
        std::vector<std::wstring> uris;
        std::wstring plName;

        if (FActiveTab == TAB_ARTISTS && idx >= 0 && idx < (int)FAllArtists.size())
        {
            plName = FAllArtists[idx].Name;
            for (size_t i = 0; i < entries.size(); i++)
            {
                if (entries[i].Count > 0 && _wcsicmp(entries[i].Artist.c_str(), plName.c_str()) == 0)
                    uris.push_back(entries[i].DisplayURI.empty() ? entries[i].URI : entries[i].DisplayURI);
            }
        }
        else if (FActiveTab == TAB_ALBUMS && idx >= 0 && idx < (int)FAllAlbums.size())
        {
            plName = FAllAlbums[idx].Artist + L" - " + FAllAlbums[idx].Album;
            for (size_t i = 0; i < entries.size(); i++)
            {
                if (entries[i].Count > 0 &&
                    _wcsicmp(entries[i].Artist.c_str(), FAllAlbums[idx].Artist.c_str()) == 0 &&
                    _wcsicmp(entries[i].Album.c_str(), FAllAlbums[idx].Album.c_str()) == 0)
                {
                    uris.push_back(entries[i].DisplayURI.empty() ? entries[i].URI : entries[i].DisplayURI);
                }
            }
        }
        if (!uris.empty())
            FPlugin->CreateTopPlaylist(plName.c_str(), uris);
    }
}

void TPlayCountDialog::OnCommand(int id, int code, HWND hwndCtrl)
{
    (void)hwndCtrl;
    if (id == IDC_COMBO_PERIOD && code == CBN_SELCHANGE)
    {
        int sel = (int)SendMessageW(FComboPeriod, CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel != FPeriodIndex)
        {
            FPeriodIndex = sel;
            PopulateData();
        }
    }
    else if (id == IDC_EDIT_SEARCH && code == EN_CHANGE)
    {
        SetTimer(FHWnd, IDT_SEARCH_DEBOUNCE, 150, NULL);
    }
    else if (id == IDC_BTN_CLEAR_SEARCH && code == BN_CLICKED)
    {
        bool hadSlot = (FHeatmapDateYear > 0);
        FHeatmapDateYear = 0;
        FHeatmapDateMonth = 0;
        FHeatmapDateDay = 0;
        if (FEditSearch) SetWindowTextW(FEditSearch, L"");
        FSearchQuery.clear();
        if (hadSlot || FActiveTab == TAB_HEATMAP)
            PopulateData();
        else
            ApplyFilterAndSort();
    }
    else if (id == IDC_BTN_PLAYLIST && code == BN_CLICKED)
    {
        OnCreateTopPlaylist();
    }
    else if (id == IDC_BTN_TOOLS && code == BN_CLICKED)
    {
        OnToolsMenu();
    }
    else if (id == IDC_BTN_REFRESH && code == BN_CLICKED)
    {
        PopulateData();
    }
    else if (id == IDC_BTN_CLOSE || id == IDCLOSE || id == IDCANCEL)
    {
        DestroyWindow(FHWnd);
    }
}

void TPlayCountDialog::OnToggleTheme()
{
    if (!FPlugin) return;
    TPluginSettings s = FPlugin->GetSettings();
    s.ThemeMode = (s.ThemeMode == THEME_DARK) ? THEME_LIGHT : THEME_DARK;
    FPlugin->UpdateSettings(s);
}

void TPlayCountDialog::OnCreateTopPlaylist()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();

    std::vector<TPlayEntry> entries;
    FPlugin->GetDB()->GetPeriodEntries(GetPeriodDays(), entries);
    std::sort(entries.begin(), entries.end(), [](const TPlayEntry& a, const TPlayEntry& b) {
        if (a.Count != b.Count) return a.Count > b.Count;
        return a.TotalPlayTime > b.TotalPlayTime;
    });

    std::vector<std::wstring> uris;
    for (size_t i = 0; i < entries.size() && uris.size() < 50; i++)
    {
        if (entries[i].Count <= 0) continue;
        std::wstring u = entries[i].DisplayURI.empty() ? entries[i].URI : entries[i].DisplayURI;
        if (!TPlayCountDatabase::IsLocalFileMissing(u))
            uris.push_back(u);
    }

    if (uris.empty())
    {
        MessageBoxW(FHWnd,
            ru ? L"Нет доступных треков для создания плейлиста." : L"No playable tracks found to build playlist.",
            L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
        return;
    }

    const wchar_t* title = ru ? L"Топ-50 прослушиваемых" : L"Top 50 Most Played";
    int added = FPlugin->CreateTopPlaylist(title, uris);
    wchar_t msg[128];
    if (ru)
        swprintf(msg, 128, L"Создан плейлист \"%s\" (%d треков).", title, added);
    else
        swprintf(msg, 128, L"Created playlist \"%s\" (%d tracks).", title, added);
    MessageBoxW(FHWnd, msg, L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
}

void TPlayCountDialog::OnCreateSmartPlaylist()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();

    TSmartPlaylistMode mode = SMART_TOP_MONTH;
    if (!PromptSmartPlaylist(mode))
        return;

    std::vector<std::wstring> uris;
    FPlugin->GetDB()->GetSmartPlaylistURIs(mode, uris, 100);

    if (uris.empty())
    {
        MessageBoxW(FHWnd,
            ru ? L"Не найдено треков, подходящих под выбранный критерий." : L"No playable tracks matched the selected smart playlist rule.",
            L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
        return;
    }

    const wchar_t* name = NULL;
    if (mode == SMART_FORGOTTEN_HITS)
        name = ru ? L"Забытые хиты" : L"Forgotten Hits";
    else if (mode == SMART_TOP_MONTH)
        name = ru ? L"Топ за месяц" : L"Top of the Month";
    else
        name = ru ? L"Новинки" : L"New Additions";

    int added = FPlugin->CreateTopPlaylist(name, uris);
    wchar_t msg[160];
    if (ru)
        swprintf(msg, 160, L"Создан умный плейлист \"%s\" (%d треков).", name, added);
    else
        swprintf(msg, 160, L"Created smart playlist \"%s\" (%d tracks).", name, added);
    MessageBoxW(FHWnd, msg, L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
}

void TPlayCountDialog::OnToolsMenu()
{
    bool ru = FPlugin && FPlugin->IsRussian();
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_SMART_PLAYLIST, ru ? L"Создать умный плейлист..." : L"Create Smart Playlist...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_EXPORT_HTML,    ru ? L"Экспорт в HTML..." : L"Export to HTML...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_EXPORT_CSV,     ru ? L"Экспорт в CSV (Excel)..." : L"Export to CSV...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_EXPORT_JSON,    ru ? L"Экспорт в JSON..." : L"Export to JSON...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_SYNC_ML,        ru ? L"Синхронизация с фонотекой AIMP..." : L"Sync with AIMP Music Library...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_RELINK_AUTO,    ru ? L"Объединить перемещённые дубликаты" : L"Merge Moved Duplicates (Auto)");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_RELINK_FOLDER,  ru ? L"Найти перенесённые треки в папке..." : L"Scan Folder to Relink Missing Tracks...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_CLEAN_MISSING,  ru ? L"Удалить несуществующие локальные файлы..." : L"Remove Missing Local Files...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_BACKUP_NOW,     ru ? L"Создать резервную копию базы..." : L"Backup Database Now...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_RESET_ALL,      ru ? L"Сбросить всю статистику..." : L"Reset All Statistics...");

    RECT rc;
    GetWindowRect(FBtnTools, &rc);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTBUTTON, rc.left, rc.bottom, 0, FHWnd, NULL);
    DestroyMenu(hMenu);

    switch (cmd)
    {
    case IDM_TOOL_SMART_PLAYLIST: OnCreateSmartPlaylist(); break;
    case IDM_TOOL_EXPORT_HTML:    OnExportHTML(); break;
    case IDM_TOOL_EXPORT_CSV:     OnExportCSV(); break;
    case IDM_TOOL_EXPORT_JSON:    OnExportJSON(); break;
    case IDM_TOOL_SYNC_ML:        OnSyncMusicLibrary(); break;
    case IDM_TOOL_RELINK_AUTO:    OnRelinkAuto(); break;
    case IDM_TOOL_RELINK_FOLDER:  OnRelinkFolder(); break;
    case IDM_TOOL_CLEAN_MISSING:  OnCleanMissing(); break;
    case IDM_TOOL_BACKUP_NOW:     OnBackupNow(); break;
    case IDM_TOOL_RESET_ALL:      OnReset(); break;
    }
}

void TPlayCountDialog::OnExportHTML()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    bool isDark = (GetThemeMode() == THEME_DARK);
    wchar_t path[MAX_PATH] = L"PlayCountReport.html";

    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = FHWnd;
    ofn.lpstrFilter = L"HTML Files (*.html;*.htm)\0*.html;*.htm\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"html";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (GetSaveFileNameW(&ofn))
    {
        bool ok = FPlugin->GetDB()->ExportHTML(path, ru, isDark);
        if (ok)
        {
            ShellExecuteW(FHWnd, L"open", path, NULL, NULL, SW_SHOWNORMAL);
        }
        else
        {
            MessageBoxW(FHWnd,
                ru ? L"Ошибка записи HTML отчёта." : L"Failed to write HTML report.",
                L"PlayCount Tracker", MB_OK | MB_ICONERROR);
        }
    }
}

void TPlayCountDialog::OnExportCSV()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    wchar_t path[MAX_PATH] = L"PlayCountStats.csv";

    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = FHWnd;
    ofn.lpstrFilter = L"CSV Files (*.csv)\0*.csv\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"csv";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (GetSaveFileNameW(&ofn))
    {
        bool ok = FPlugin->GetDB()->ExportCSV(path);
        MessageBoxW(FHWnd,
            ok ? (ru ? L"Экспорт в CSV успешно выполнен." : L"Exported to CSV successfully.")
               : (ru ? L"Ошибка записи CSV файла." : L"Failed to write CSV file."),
            L"PlayCount Tracker", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    }
}

void TPlayCountDialog::OnExportJSON()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    wchar_t path[MAX_PATH] = L"PlayCountStats.json";

    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = FHWnd;
    ofn.lpstrFilter = L"JSON Files (*.json)\0*.json\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"json";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (GetSaveFileNameW(&ofn))
    {
        bool ok = FPlugin->GetDB()->ExportJSON(path);
        MessageBoxW(FHWnd,
            ok ? (ru ? L"Экспорт в JSON успешно выполнен." : L"Exported to JSON successfully.")
               : (ru ? L"Ошибка записи JSON файла." : L"Failed to write JSON file."),
            L"PlayCount Tracker", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    }
}

void TPlayCountDialog::OnSyncMusicLibrary()
{
    if (!FPlugin) return;
    bool ru = FPlugin->IsRussian();
    HCURSOR oldCur = SetCursor(LoadCursor(NULL, IDC_WAIT));
    int updatedMeta = 0, importedPlays = 0;
    bool ok = FPlugin->SyncFromMusicLibrary(updatedMeta, importedPlays);
    SetCursor(oldCur);

    if (!ok)
    {
        MessageBoxW(FHWnd,
            ru ? L"Локальная фонотека AIMP недоступна или пуста." : L"AIMP local Music Library is unavailable or empty.",
            L"PlayCount Tracker", MB_OK | MB_ICONWARNING);
        return;
    }

    FPlugin->SaveDatabaseNow();
    PopulateData();

    wchar_t msg[256];
    if (ru)
        swprintf(msg, 256, L"Синхронизация завершена.\nОбновлено/дополнено записей из фонотеки: %d", updatedMeta);
    else
        swprintf(msg, 256, L"Sync completed.\nUpdated/imported library records: %d", updatedMeta);
    MessageBoxW(FHWnd, msg, L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
}

void TPlayCountDialog::OnRelinkAuto()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    HCURSOR oldCur = SetCursor(LoadCursor(NULL, IDC_WAIT));
    TRelinkReport rep = FPlugin->GetDB()->RelinkMissingFiles(NULL);
    SetCursor(oldCur);

    if (rep.MergedDuplicates > 0)
        FPlugin->SaveDatabaseNow();
    PopulateData();

    wchar_t msg[512];
    if (ru)
    {
        swprintf(msg, 512, L"Проверка по сигнатурам завершена:\n• Отсутствующих файлов в базе: %d\n• Объединено дубликатов по сигнатурам: %d",
            rep.MissingCount, rep.MergedDuplicates);
    }
    else
    {
        swprintf(msg, 512, L"Signature check completed:\n• Missing local files: %d\n• Duplicates merged by signatures: %d",
            rep.MissingCount, rep.MergedDuplicates);
    }
    MessageBoxW(FHWnd, msg, L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
}

void TPlayCountDialog::OnRelinkFolder()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    std::wstring folder;
    if (!BrowseForFolder(folder))
        return;

    HCURSOR oldCur = SetCursor(LoadCursor(NULL, IDC_WAIT));
    TRelinkReport rep = FPlugin->GetDB()->RelinkMissingFiles(folder.c_str());
    SetCursor(oldCur);

    if (rep.MergedDuplicates > 0 || rep.RelinkedFromFolder > 0)
        FPlugin->SaveDatabaseNow();
    PopulateData();

    wchar_t msg[256];
    if (ru)
    {
        swprintf(msg, 256, L"Найдено отсутствующих: %d\nОбъединено дубликатов: %d\nПривязано из папки: %d",
            rep.MissingCount, rep.MergedDuplicates, rep.RelinkedFromFolder);
    }
    else
    {
        swprintf(msg, 256, L"Missing files: %d\nMerged duplicates: %d\nRelinked from folder: %d",
            rep.MissingCount, rep.MergedDuplicates, rep.RelinkedFromFolder);
    }
    MessageBoxW(FHWnd, msg, L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
}

void TPlayCountDialog::OnCleanMissing()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    if (MessageBoxW(FHWnd,
        ru ? L"Удалить из статистики все локальные треки, файлы которых больше не существуют на диске?\n(Радио и сетевые потоки сохраняются.)"
           : L"Remove all local tracks whose files no longer exist on disk?\n(Radio and network streams are kept.)",
        ru ? L"Очистка базы" : L"Clean Missing Files", MB_YESNO | MB_ICONWARNING) != IDYES)
    {
        return;
    }

    HCURSOR oldCur = SetCursor(LoadCursor(NULL, IDC_WAIT));
    int removed = FPlugin->GetDB()->RemoveMissingFiles();
    SetCursor(oldCur);

    if (removed > 0)
        FPlugin->SaveDatabaseNow();
    PopulateData();

    wchar_t msg[128];
    if (ru) swprintf(msg, 128, L"Удалено несуществующих записей: %d", removed);
    else    swprintf(msg, 128, L"Removed missing entries: %d", removed);
    MessageBoxW(FHWnd, msg, L"PlayCount Tracker", MB_OK | MB_ICONINFORMATION);
}

void TPlayCountDialog::OnBackupNow()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    wchar_t path[MAX_PATH] = L"PlayCount.backup.dat";

    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = FHWnd;
    ofn.lpstrFilter = L"PlayCount Database (*.dat)\0*.dat\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"dat";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (GetSaveFileNameW(&ofn))
    {
        std::wstring dbPath = FPlugin->GetDatabasePath();
        bool ok = FPlugin->GetDB()->CreateManualBackup(dbPath.c_str(), path);
        MessageBoxW(FHWnd,
            ok ? (ru ? L"Резервная копия успешно создана." : L"Database backup saved successfully.")
               : (ru ? L"Не удалось сохранить резервную копию." : L"Failed to save backup."),
            L"PlayCount Tracker", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    }
}

void TPlayCountDialog::OnReset()
{
    if (!FPlugin || !FPlugin->GetDB()) return;
    bool ru = FPlugin->IsRussian();
    if (MessageBoxW(FHWnd,
        ru ? L"Вы уверены, что хотите полностью сбросить всю статистику и историю прослушиваний?"
           : L"Are you sure you want to reset all play count statistics and history?",
        ru ? L"Подтверждение сброса" : L"Confirm Reset",
        MB_YESNO | MB_ICONWARNING) == IDYES)
    {
        FPlugin->GetDB()->ResetAll();
        FPlugin->SaveDatabaseNow();
        PopulateData();
    }
}

//---------------------------------------------------------------------
// Win32 Helpers (Folder Browser, Integer Prompt, Smart Playlist Dialog)
//---------------------------------------------------------------------

bool TPlayCountDialog::BrowseForFolder(std::wstring& OutFolder)
{
    bool ru = FPlugin && FPlugin->IsRussian();
    BROWSEINFOW bi = {0};
    bi.hwndOwner = FHWnd;
    bi.lpszTitle = ru ? L"Выберите папку с музыкой для поиска перенесённых треков:" : L"Select music folder to scan for moved tracks:";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return false;

    wchar_t buf[MAX_PATH] = {0};
    bool ok = (SHGetPathFromIDListW(pidl, buf) == TRUE && buf[0] != L'\0');
    CoTaskMemFree(pidl);
    if (ok) OutFolder = buf;
    return ok;
}

struct TPromptState
{
    bool Done;
    bool Accepted;
    int  Value;
    HWND Edit;
};

static LRESULT CALLBACK PromptWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    TPromptState* st = (TPromptState*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    switch (Msg)
    {
    case WM_CREATE:
        st = (TPromptState*)((CREATESTRUCT*)lParam)->lpCreateParams;
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)st);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
        {
            wchar_t buf[32] = {0};
            if (st && st->Edit) GetWindowTextW(st->Edit, buf, 32);
            if (st) { st->Value = _wtoi(buf); st->Accepted = true; st->Done = true; }
            DestroyWindow(hWnd);
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL)
        {
            if (st) { st->Accepted = false; st->Done = true; }
            DestroyWindow(hWnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (st) { st->Accepted = false; st->Done = true; }
        DestroyWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

bool TPlayCountDialog::PromptForInt(const wchar_t* Title, const wchar_t* Prompt, int InitialVal, int& OutVal)
{
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = PromptWndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"PlayCountPromptWnd";
    RegisterClassExW(&wc);

    TPromptState st = { false, false, InitialVal, NULL };
    RECT prc = {0};
    GetWindowRect(FHWnd, &prc);
    int w = 320, h = 140;
    int x = prc.left + ((prc.right - prc.left) - w) / 2;
    int y = prc.top + ((prc.bottom - prc.top) - h) / 2;

    HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PlayCountPromptWnd", Title,
        WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, h, FHWnd, NULL, g_hInst, &st);
    if (!hDlg) return false;

    HWND hLbl = CreateWindowW(L"STATIC", Prompt, WS_CHILD | WS_VISIBLE, 14, 14, 280, 18, hDlg, NULL, g_hInst, NULL);
    wchar_t valBuf[32];
    swprintf(valBuf, 32, L"%d", InitialVal);
    st.Edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", valBuf,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER, 14, 38, 280, 24, hDlg, NULL, g_hInst, NULL);
    HWND hOk = CreateWindowW(L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        130, 74, 78, 26, hDlg, (HMENU)IDOK, g_hInst, NULL);
    HWND hCan = CreateWindowW(L"BUTTON", (FPlugin && FPlugin->IsRussian()) ? L"Отмена" : L"Cancel",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        216, 74, 78, 26, hDlg, (HMENU)IDCANCEL, g_hInst, NULL);

    if (FUIFont)
    {
        SendMessageW(hLbl, WM_SETFONT, (WPARAM)FUIFont, TRUE);
        SendMessageW(st.Edit, WM_SETFONT, (WPARAM)FUIFont, TRUE);
        SendMessageW(hOk, WM_SETFONT, (WPARAM)FUIFont, TRUE);
        SendMessageW(hCan, WM_SETFONT, (WPARAM)FUIFont, TRUE);
    }

    EnableWindow(FHWnd, FALSE);
    ShowWindow(hDlg, SW_SHOW);
    SetFocus(st.Edit);
    SendMessageW(st.Edit, EM_SETSEL, 0, -1);

    MSG msg;
    while (!st.Done && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN)
        {
            SendMessageW(hDlg, WM_COMMAND, IDOK, 0);
            continue;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)
        {
            SendMessageW(hDlg, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        if (!IsDialogMessageW(hDlg, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(FHWnd, TRUE);
    SetActiveWindow(FHWnd);

    if (st.Accepted)
        OutVal = st.Value;
    return st.Accepted;
}

struct TSmartPromptState
{
    bool Done;
    bool Accepted;
    int  SelectedMode;
    HWND Radios[3];
};

static LRESULT CALLBACK SmartPromptWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    TSmartPromptState* st = (TSmartPromptState*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    switch (Msg)
    {
    case WM_CREATE:
        st = (TSmartPromptState*)((CREATESTRUCT*)lParam)->lpCreateParams;
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)st);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK)
        {
            if (st)
            {
                for (int i = 0; i < 3; i++)
                {
                    if (st->Radios[i] && SendMessageW(st->Radios[i], BM_GETCHECK, 0, 0) == BST_CHECKED)
                        st->SelectedMode = i;
                }
                st->Accepted = true;
                st->Done = true;
            }
            DestroyWindow(hWnd);
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL)
        {
            if (st) { st->Accepted = false; st->Done = true; }
            DestroyWindow(hWnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (st) { st->Accepted = false; st->Done = true; }
        DestroyWindow(hWnd);
        return 0;
    }
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

bool TPlayCountDialog::PromptSmartPlaylist(TSmartPlaylistMode& OutMode)
{
    bool ru = FPlugin && FPlugin->IsRussian();

    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SmartPromptWndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"PlayCountSmartPlWnd";
    RegisterClassExW(&wc);

    TSmartPromptState st = { false, false, 1, { NULL, NULL, NULL } };
    RECT prc = {0};
    GetWindowRect(FHWnd, &prc);
    int w = 440, h = 225;
    int x = prc.left + ((prc.right - prc.left) - w) / 2;
    int y = prc.top + ((prc.bottom - prc.top) - h) / 2;

    HWND hDlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"PlayCountSmartPlWnd",
        ru ? L"Создать умный плейлист" : L"Create Smart Playlist",
        WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, h, FHWnd, NULL, g_hInst, &st);
    if (!hDlg) return false;

    HWND hLbl = CreateWindowW(L"STATIC",
        ru ? L"Выберите критерий для формирования плейлиста в AIMP:" : L"Select smart playlist criterion:",
        WS_CHILD | WS_VISIBLE, 16, 14, 400, 20, hDlg, NULL, g_hInst, NULL);

    st.Radios[0] = CreateWindowW(L"BUTTON",
        ru ? L"Забытые хиты (не слушались > 30 дней, > 10 прослушиваний)"
           : L"Forgotten Hits (not played > 30 days, > 10 plays)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON | WS_GROUP,
        16, 46, 400, 22, hDlg, (HMENU)101, g_hInst, NULL);

    st.Radios[1] = CreateWindowW(L"BUTTON",
        ru ? L"Топ за месяц (лидеры прослушиваний за 30 дней)"
           : L"Top of the Month (most played in last 30 days)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON,
        16, 76, 400, 22, hDlg, (HMENU)102, g_hInst, NULL);

    st.Radios[2] = CreateWindowW(L"BUTTON",
        ru ? L"Новинки (добавлены в статистику за последнюю неделю)"
           : L"New Additions (first played in last 7 days)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTORADIOBUTTON,
        16, 106, 400, 22, hDlg, (HMENU)103, g_hInst, NULL);

    SendMessageW(st.Radios[1], BM_SETCHECK, BST_CHECKED, 0);

    HWND hOk = CreateWindowW(L"BUTTON", ru ? L"Создать" : L"Create",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        226, 146, 92, 28, hDlg, (HMENU)IDOK, g_hInst, NULL);
    HWND hCan = CreateWindowW(L"BUTTON", ru ? L"Отмена" : L"Cancel",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        326, 146, 90, 28, hDlg, (HMENU)IDCANCEL, g_hInst, NULL);

    if (FUIFont)
    {
        SendMessageW(hLbl, WM_SETFONT, (WPARAM)(FBoldUIFont ? FBoldUIFont : FUIFont), TRUE);
        for (int i = 0; i < 3; i++) SendMessageW(st.Radios[i], WM_SETFONT, (WPARAM)FUIFont, TRUE);
        SendMessageW(hOk, WM_SETFONT, (WPARAM)FUIFont, TRUE);
        SendMessageW(hCan, WM_SETFONT, (WPARAM)FUIFont, TRUE);
    }

    EnableWindow(FHWnd, FALSE);
    ShowWindow(hDlg, SW_SHOW);
    SetFocus(st.Radios[1]);

    MSG msg;
    while (!st.Done && GetMessageW(&msg, NULL, 0, 0) > 0)
    {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)
        {
            SendMessageW(hDlg, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        if (!IsDialogMessageW(hDlg, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    EnableWindow(FHWnd, TRUE);
    SetActiveWindow(FHWnd);

    if (st.Accepted)
        OutMode = (TSmartPlaylistMode)st.SelectedMode;
    return st.Accepted;
}

//---------------------------------------------------------------------
// Native GDI+ Double-Buffered Heatmap Child Control
//---------------------------------------------------------------------

void TPlayCountDialog::FreeHeatmapBuffer()
{
    if (FHeatmapMemDC)
    {
        if (FHeatmapOldBmp)
        {
            SelectObject(FHeatmapMemDC, FHeatmapOldBmp);
            FHeatmapOldBmp = NULL;
        }
        DeleteDC(FHeatmapMemDC);
        FHeatmapMemDC = NULL;
    }
    if (FHeatmapDib)
    {
        DeleteObject(FHeatmapDib);
        FHeatmapDib = NULL;
    }
    FHeatmapDibBits = NULL;
    FHeatmapBufW = 0;
    FHeatmapBufH = 0;
    FHeatmapNeedsRedraw = true;
}

void TPlayCountDialog::EnsureHeatmapBuffer(int w, int h)
{
    if (w <= 0 || h <= 0) return;
    if (FHeatmapMemDC && FHeatmapDib && FHeatmapBufW == w && FHeatmapBufH == h)
        return;

    FreeHeatmapBuffer();

    HDC screenDC = GetDC(FHeatmapWnd);
    if (!screenDC) return;

    FHeatmapMemDC = CreateCompatibleDC(screenDC);
    if (FHeatmapMemDC)
    {
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        FHeatmapDib = CreateDIBSection(FHeatmapMemDC, &bmi, DIB_RGB_COLORS, &FHeatmapDibBits, NULL, 0);
        if (FHeatmapDib && FHeatmapDibBits)
        {
            FHeatmapOldBmp = SelectObject(FHeatmapMemDC, FHeatmapDib);
            FHeatmapBufW = w;
            FHeatmapBufH = h;
            FHeatmapNeedsRedraw = true;
        }
        else
        {
            FreeHeatmapBuffer();
        }
    }
    ReleaseDC(FHeatmapWnd, screenDC);
}

LRESULT CALLBACK TPlayCountDialog::HeatmapWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    TPlayCountDialog* Dlg = NULL;
    if (Msg == WM_CREATE)
    {
        CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
        Dlg = (TPlayCountDialog*)cs->lpCreateParams;
        if (Dlg) Dlg->FHeatmapWnd = hWnd;
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)Dlg);
    }
    else
    {
        Dlg = (TPlayCountDialog*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    }

    if (Dlg)
        return Dlg->HandleHeatmapMessage(Msg, wParam, lParam);
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

LRESULT TPlayCountDialog::HandleHeatmapMessage(UINT Msg, WPARAM wParam, LPARAM lParam)
{
    switch (Msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_SIZE:
        FHeatmapNeedsRedraw = true;
        InvalidateRect(FHeatmapWnd, NULL, FALSE);
        return 0;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(FHeatmapWnd, &ps);
        RECT rc = {};
        GetClientRect(FHeatmapWnd, &rc);
        int w = rc.right - rc.left;
        int h = rc.bottom - rc.top;

        if (w > 0 && h > 0 && FGdiplusInitialized)
        {
            EnsureHeatmapBuffer(w, h);
            if (FHeatmapMemDC && FHeatmapDibBits)
            {
                if (FHeatmapNeedsRedraw)
                {
                    {
                        Gdiplus::Bitmap buffer(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(FHeatmapDibBits));
                        Gdiplus::Graphics graphics(&buffer);
                        FHeatmapRenderer.Draw(graphics, rc, FHeatmapData);
                    }
                    GdiFlush();
                    FHeatmapNeedsRedraw = false;
                }
                BitBlt(hdc, 0, 0, w, h, FHeatmapMemDC, 0, 0, SRCCOPY);
            }
        }
        else if (FBgBrush)
        {
            FillRect(hdc, &rc, FBgBrush);
        }
        EndPaint(FHeatmapWnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE:
    {
        if (!FMouseTracking)
        {
            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = FHeatmapWnd;
            if (TrackMouseEvent(&tme))
                FMouseTracking = true;
        }

        POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
        RECT rc = {};
        GetClientRect(FHeatmapWnd, &rc);

        int newWeek = -1, newDay = -1;
        FHeatmapRenderer.HitTest(rc, pt, FHeatmapData, newWeek, newDay);

        if (newWeek != FHeatmapRenderer.GetHoverWeek() || newDay != FHeatmapRenderer.GetHoverDay())
        {
            FHeatmapRenderer.SetHover(newWeek, newDay);
            FHeatmapNeedsRedraw = true;
            InvalidateRect(FHeatmapWnd, NULL, FALSE);
        }

        bool clickable = (newWeek >= 0 && newWeek < TActivityCalendar::NUM_WEEKS &&
                          newDay >= 0 && newDay < 7 &&
                          FHeatmapData.Cells[newWeek][newDay].InRange &&
                          FHeatmapData.Cells[newWeek][newDay].Count > 0);
        SetCursor(LoadCursor(NULL, clickable ? IDC_HAND : IDC_ARROW));
        return 0;
    }

    case WM_MOUSELEAVE:
        FMouseTracking = false;
        if (FHeatmapRenderer.GetHoverWeek() != -1 || FHeatmapRenderer.GetHoverDay() != -1)
        {
            FHeatmapRenderer.SetHover(-1, -1);
            FHeatmapNeedsRedraw = true;
            InvalidateRect(FHeatmapWnd, NULL, FALSE);
        }
        return 0;

    case WM_LBUTTONUP:
    {
        POINT pt = { (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam) };
        RECT rc = {};
        GetClientRect(FHeatmapWnd, &rc);
        int weekCol = -1, dayRow = -1;
        if (FHeatmapRenderer.HitTest(rc, pt, FHeatmapData, weekCol, dayRow) &&
            weekCol >= 0 && weekCol < TActivityCalendar::NUM_WEEKS &&
            dayRow >= 0 && dayRow < 7 &&
            FHeatmapData.Cells[weekCol][dayRow].InRange &&
            FHeatmapData.Cells[weekCol][dayRow].Count > 0)
        {
            PostMessageW(FHWnd, WM_APP_HEATMAP_CLICK, (WPARAM)weekCol, (LPARAM)dayRow);
        }
        return 0;
    }

    case WM_DESTROY:
        FreeHeatmapBuffer();
        FMouseTracking = false;
        return 0;
    }

    return DefWindowProcW(FHeatmapWnd, Msg, wParam, lParam);
}

void TPlayCountDialog::OnHeatmapCellClick(int weekCol, int dayRow)
{
    if (weekCol < 0 || weekCol >= TActivityCalendar::NUM_WEEKS || dayRow < 0 || dayRow >= 7)
        return;
    const THeatmapDayCell& cell = FHeatmapData.Cells[weekCol][dayRow];
    if (!cell.InRange || cell.Count <= 0)
        return;
    FHeatmapDateYear = cell.Year;
    FHeatmapDateMonth = cell.Month;
    FHeatmapDateDay = cell.Day;
    SwitchTab(TAB_TRACKS, false);
}

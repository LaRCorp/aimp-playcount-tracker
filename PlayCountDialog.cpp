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
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <oleauto.h>
#include <algorithm>
#include <cstdio>

// Control IDs
enum
{
    IDC_TAB_TRACKS = 3001,
    IDC_TAB_ARTISTS,
    IDC_TAB_ALBUMS,
    IDC_TAB_HISTORY,
    IDC_TAB_HEATMAP,
    IDC_COMBO_PERIOD,
    IDC_EDIT_SEARCH,
    IDC_BTN_CLEAR_SEARCH,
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
    IDM_CTX_EDIT_COUNT,
    IDM_CTX_DELETE_ENTRY,
    IDM_CTX_DRILL_DOWN,
    IDM_CTX_ARTIST_PLAYLIST,

    IDM_TOOL_EXPORT_CSV = 4101,
    IDM_TOOL_EXPORT_JSON,
    IDM_TOOL_SYNC_ML,
    IDM_TOOL_RELINK_AUTO,
    IDM_TOOL_RELINK_FOLDER,
    IDM_TOOL_CLEAN_MISSING,
    IDM_TOOL_BACKUP_NOW,
    IDM_TOOL_RESET_ALL
};

#define IDT_SEARCH_DEBOUNCE 501

// Dark theme palette
static const COLORREF C_BG          = RGB(0x1E, 0x1E, 0x1E);
static const COLORREF C_BG_ALT      = RGB(0x25, 0x25, 0x26);
static const COLORREF C_CTRL_BG     = RGB(0x2D, 0x2D, 0x30);
static const COLORREF C_HEADER_BG   = RGB(0x2A, 0x2A, 0x2D);
static const COLORREF C_TEXT        = RGB(0xE0, 0xE0, 0xE0);
static const COLORREF C_TEXT_DIM    = RGB(0x90, 0x90, 0x90);
static const COLORREF C_HIGHLIGHT   = RGB(0x2E, 0x62, 0x9E);
static const COLORREF C_ACCENT      = RGB(0x3D, 0x7A, 0xBE);
static const COLORREF C_BORDER      = RGB(0x45, 0x45, 0x48);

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
    , FStaticTotal(NULL)
    , FStaticSub(NULL)
    , FComboPeriod(NULL)
    , FEditSearch(NULL)
    , FBtnClearSearch(NULL)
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
    , FGdiplusToken(0)
    , FGdiplusInitialized(false)
    , FHeatmapMemDC(NULL)
    , FHeatmapDib(NULL)
    , FHeatmapOldBmp(NULL)
    , FHeatmapDibBits(NULL)
    , FHeatmapBufW(0)
    , FHeatmapBufH(0)
    , FHeatmapNeedsRedraw(true)
    , FMouseTracking(false)
    , FPlugin(Plugin)
    , FActiveTab(TAB_TRACKS)
    , FPeriodIndex(0)
    , FHeatmapDateYear(0)
    , FHeatmapDateMonth(0)
    , FHeatmapDateDay(0)
    , FSortColumn(3) // Plays column by default
    , FSortAscending(false)
{
    for (int i = 0; i < 5; i++) FTabBtns[i] = NULL;
    FDispBuf[0] = L'\0';
}

TPlayCountDialog::~TPlayCountDialog()
{
    if (FHWnd && IsWindow(FHWnd))
        DestroyWindow(FHWnd);
    UnregisterClassW(L"PlayCountHeatmapCtrl", g_hInst);
    UnregisterClassW(L"PlayCountStatsWnd", g_hInst);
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

    INITCOMMONCONTROLSEX icex = { sizeof(INITCOMMONCONTROLSEX), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icex);

    FBgBrush     = CreateSolidBrush(C_BG);
    FAltBrush    = CreateSolidBrush(C_BG_ALT);
    FHeaderBrush = CreateSolidBrush(C_HEADER_BG);
    FCtrlBrush   = CreateSolidBrush(C_CTRL_BG);

    WNDCLASSEXW hwc = {0};
    hwc.cbSize        = sizeof(WNDCLASSEXW);
    hwc.style         = CS_HREDRAW | CS_VREDRAW;
    hwc.lpfnWndProc   = HeatmapWndProc;
    hwc.cbWndExtra    = sizeof(LONG_PTR);
    hwc.hInstance     = g_hInst;
    hwc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    hwc.hbrBackground = NULL; // Double-buffered in WM_PAINT
    hwc.lpszClassName = L"PlayCountHeatmapCtrl";
    RegisterClassExW(&hwc);

    WNDCLASSEXW wc = {0};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.cbWndExtra    = sizeof(LONG_PTR);
    wc.hInstance     = g_hInst;
    wc.hIcon         = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = FBgBrush;
    wc.lpszClassName = L"PlayCountStatsWnd";

    if (!RegisterClassExW(&wc))
    {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            OnDestroy();
            return;
        }
    }

    FHWnd = CreateWindowExW(0, L"PlayCountStatsWnd", L"PlayCount Tracker",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 960, 620,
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
// Window Procedure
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

    case WM_SIZE:
        OnSize();
        return 0;

    case WM_GETMINMAXINFO:
    {
        MINMAXINFO* mmi = (MINMAXINFO*)lParam;
        mmi->ptMinTrackSize.x = 760;
        mmi->ptMinTrackSize.y = 440;
        return 0;
    }

    case WM_CTLCOLORSTATIC:
    {
        HDC hdc = (HDC)wParam;
        HWND hCtrl = (HWND)lParam;
        SetTextColor(hdc, (hCtrl == FStaticSub) ? C_TEXT_DIM : C_TEXT);
        SetBkColor(hdc, C_BG);
        return (LRESULT)FBgBrush;
    }

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, C_TEXT);
        SetBkColor(hdc, C_CTRL_BG);
        return (LRESULT)FCtrlBrush;
    }

    case WM_CTLCOLORBTN:
    {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, C_TEXT);
        SetBkColor(hdc, C_BG);
        return (LRESULT)FBgBrush;
    }

    case WM_DRAWITEM:
    {
        LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
        if (dis && dis->CtlID >= IDC_TAB_TRACKS && dis->CtlID <= IDC_TAB_HEATMAP)
        {
            OnDrawTabButton(dis);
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

        // Custom draw SysHeader32 for dark header styling
        if (nm->hwndFrom == FHeader && nm->code == NM_CUSTOMDRAW)
        {
            LPNMCUSTOMDRAW cd = (LPNMCUSTOMDRAW)lParam;
            switch (cd->dwDrawStage)
            {
            case CDDS_PREPAINT:
                FillRect(cd->hdc, &cd->rc, FHeaderBrush);
                return CDRF_NOTIFYITEMDRAW;

            case CDDS_ITEMPREPAINT:
            {
                FillRect(cd->hdc, &cd->rc, FHeaderBrush);
                HPEN pen = CreatePen(PS_SOLID, 1, C_BORDER);
                HPEN oldPen = (HPEN)SelectObject(cd->hdc, pen);
                MoveToEx(cd->hdc, cd->rc.right - 1, cd->rc.top + 3, NULL);
                LineTo(cd->hdc, cd->rc.right - 1, cd->rc.bottom - 3);
                MoveToEx(cd->hdc, cd->rc.left, cd->rc.bottom - 1, NULL);
                LineTo(cd->hdc, cd->rc.right, cd->rc.bottom - 1);
                SelectObject(cd->hdc, oldPen);
                DeleteObject(pen);

                wchar_t text[128] = {0};
                HDITEMW hdi = {0};
                hdi.mask = HDI_TEXT | HDI_FORMAT;
                hdi.pszText = text;
                hdi.cchTextMax = 127;
                Header_GetItem(FHeader, (int)cd->dwItemSpec, &hdi);

                std::wstring caption = text;
                if ((int)cd->dwItemSpec == FSortColumn)
                    caption += FSortAscending ? L" ▲" : L" ▼";

                RECT trc = cd->rc;
                trc.left += 6;
                trc.right -= 6;
                SetBkMode(cd->hdc, TRANSPARENT);
                SetTextColor(cd->hdc, ((int)cd->dwItemSpec == FSortColumn) ? RGB(0xFF, 0xFF, 0xFF) : C_TEXT);
                HFONT oldF = (HFONT)SelectObject(cd->hdc, FBoldUIFont ? FBoldUIFont : FUIFont);
                UINT fmt = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
                if (hdi.fmt & HDF_RIGHT) fmt |= DT_RIGHT;
                else fmt |= DT_LEFT;
                DrawTextW(cd->hdc, caption.c_str(), (int)caption.size(), &trc, fmt);
                SelectObject(cd->hdc, oldF);
                return CDRF_SKIPDEFAULT;
            }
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
                        case 4: swprintf(FDispBuf, 512, L"%d", e.SkipCount); break;
                        case 5: FormatDurationHMS(FDispBuf, 512, e.TotalPlayTime); break;
                        case 6: FormatTrackLen(FDispBuf, 512, e.Duration); break;
                        case 7: FormatOleDate(FDispBuf, 512, e.LastPlayDate); break;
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
                        case 6: FormatOleDate(FDispBuf, 512, a.LastPlayDate); break;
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
                        case 5: FormatOleDate(FDispBuf, 512, al.LastPlayDate); break;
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
                {
                    int row = (int)cd->nmcd.dwItemSpec;
                    cd->clrText = C_TEXT;
                    cd->clrTextBk = (row % 2 == 0) ? C_BG : C_BG_ALT;

                    if (row >= 0 && row < (int)FViewIndices.size() && FActiveTab == TAB_HISTORY)
                    {
                        int idx = FViewIndices[row];
                        if (idx >= 0 && idx < (int)FAllHistory.size() && FAllHistory[idx].EventType == 1)
                            cd->clrText = C_TEXT_DIM;
                    }

                    if (cd->nmcd.uItemState & CDIS_SELECTED)
                    {
                        cd->clrTextBk = C_HIGHLIGHT;
                        cd->clrText = RGB(0xFF, 0xFF, 0xFF);
                    }
                    return CDRF_NEWFONT;
                }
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

    FStaticTotal = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
        10, 8, rc.right - 20, 22, FHWnd, NULL, g_hInst, NULL);
    if (FStaticTotal && FStatFont)
        SendMessageW(FStaticTotal, WM_SETFONT, (WPARAM)FStatFont, TRUE);

    FStaticSub = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT,
        10, 32, rc.right - 20, 18, FHWnd, NULL, g_hInst, NULL);
    setUI(FStaticSub);

    for (int i = 0; i < 5; i++)
    {
        FTabBtns[i] = CreateWindowW(L"BUTTON", L"",
            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
            10 + i * 94, 56, 90, 26,
            FHWnd, (HMENU)(INT_PTR)(IDC_TAB_TRACKS + i), g_hInst, NULL);
    }

    FComboPeriod = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
        490, 56, 130, 160, FHWnd, (HMENU)IDC_COMBO_PERIOD, g_hInst, NULL);
    setUI(FComboPeriod);

    FEditSearch = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        628, 57, 220, 24, FHWnd, (HMENU)IDC_EDIT_SEARCH, g_hInst, NULL);
    setUI(FEditSearch);

    FBtnClearSearch = CreateWindowW(L"BUTTON", L"×",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        852, 57, 24, 24, FHWnd, (HMENU)IDC_BTN_CLEAR_SEARCH, g_hInst, NULL);
    setUI(FBtnClearSearch);

    FListView = CreateWindowW(WC_LISTVIEWW, NULL,
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | LVS_OWNERDATA | LVS_SHOWSELALWAYS,
        10, 88, rc.right - 20, rc.bottom - 132,
        FHWnd, (HMENU)IDC_LISTVIEW, g_hInst, NULL);

    FHeatmapWnd = CreateWindowW(L"PlayCountHeatmapCtrl", NULL,
        WS_CHILD, // Initially hidden until Activity tab selected
        10, 88, rc.right - 20, rc.bottom - 132,
        FHWnd, (HMENU)IDC_HEATMAP, g_hInst, this);

    if (FListView)
    {
        SendMessageW(FListView, WM_SETFONT, (WPARAM)FUIFont, TRUE);
        ListView_SetExtendedListViewStyle(FListView,
            LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_HEADERDRAGDROP);
        ListView_SetTextColor(FListView, C_TEXT);
        ListView_SetTextBkColor(FListView, CLR_NONE);
        ListView_SetBkColor(FListView, C_BG);
        FHeader = ListView_GetHeader(FListView);
    }

    FBtnPlaylist = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        10, rc.bottom - 34, 155, 26, FHWnd, (HMENU)IDC_BTN_PLAYLIST, g_hInst, NULL);
    setUI(FBtnPlaylist);

    FBtnTools = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        172, rc.bottom - 34, 130, 26, FHWnd, (HMENU)IDC_BTN_TOOLS, g_hInst, NULL);
    setUI(FBtnTools);

    FBtnRefresh = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        310, rc.bottom - 34, 90, 26, FHWnd, (HMENU)IDC_BTN_REFRESH, g_hInst, NULL);
    setUI(FBtnRefresh);

    FBtnClose = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        rc.right - 100, rc.bottom - 34, 90, 26, FHWnd, (HMENU)IDC_BTN_CLOSE, g_hInst, NULL);
    setUI(FBtnClose);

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

    if (FStaticTotal) MoveWindow(FStaticTotal, 10, 8, w - 20, 22, TRUE);
    if (FStaticSub)   MoveWindow(FStaticSub, 10, 32, w - 20, 18, TRUE);

    int x = 10;
    for (int i = 0; i < 5; i++)
    {
        if (FTabBtns[i]) MoveWindow(FTabBtns[i], x, 56, 90, 26, TRUE);
        x += 94;
    }

    int rightEdge = w - 10;
    int clearW = 24;
    int periodW = 124;
    int searchX = x + 6;
    int searchW = rightEdge - clearW - 4 - periodW - 8 - searchX;
    if (searchW < 90) searchW = 90;

    int pX = rightEdge - clearW - 4 - searchW - 8 - periodW;
    if (pX < x + 6)
    {
        pX = x + 6;
        searchW = rightEdge - clearW - 4 - (pX + periodW + 8);
        if (searchW < 80) searchW = 80;
    }
    if (FComboPeriod)    MoveWindow(FComboPeriod, pX, 56, periodW, 160, TRUE);
    if (FEditSearch)     MoveWindow(FEditSearch, pX + periodW + 8, 57, searchW, 24, TRUE);
    if (FBtnClearSearch) MoveWindow(FBtnClearSearch, rightEdge - clearW, 57, clearW, 24, TRUE);

    if (FListView)   MoveWindow(FListView, 10, 88, w - 20, h - 132, TRUE);
    if (FHeatmapWnd) MoveWindow(FHeatmapWnd, 10, 88, w - 20, h - 132, TRUE);

    int btnY = h - 34;
    if (FBtnPlaylist) MoveWindow(FBtnPlaylist, 10, btnY, 155, 26, TRUE);
    if (FBtnTools)    MoveWindow(FBtnTools, 172, btnY, 130, 26, TRUE);
    if (FBtnRefresh)  MoveWindow(FBtnRefresh, 310, btnY, 95, 26, TRUE);
    if (FBtnClose)    MoveWindow(FBtnClose, w - 100, btnY, 90, 26, TRUE);
}

void TPlayCountDialog::OnDestroy()
{
    if (FHWnd)
        KillTimer(FHWnd, IDT_SEARCH_DEBOUNCE);
    FreeHeatmapBuffer();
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
    FStaticTotal = NULL;
    FStaticSub = NULL;
    for (int i = 0; i < 5; i++) FTabBtns[i] = NULL;
    FComboPeriod = NULL;
    FEditSearch = NULL;
    FBtnClearSearch = NULL;
    FBtnPlaylist = NULL;
    FBtnTools = NULL;
    FBtnRefresh = NULL;
    FBtnClose = NULL;
    FMouseTracking = false;

    FAllTracks.clear();
    FAllArtists.clear();
    FAllAlbums.clear();
    FAllHistory.clear();
    FTrackLookup.clear();
    FViewIndices.clear();
}

void TPlayCountDialog::OnDrawTabButton(LPDRAWITEMSTRUCT dis)
{
    int idx = dis->CtlID - IDC_TAB_TRACKS;
    bool active = (idx == (int)FActiveTab);

    HBRUSH br = CreateSolidBrush(active ? C_ACCENT : C_CTRL_BG);
    FillRect(dis->hDC, &dis->rcItem, br);
    DeleteObject(br);

    HPEN pen = CreatePen(PS_SOLID, 1, active ? C_ACCENT : C_BORDER);
    HPEN oldPen = (HPEN)SelectObject(dis->hDC, pen);
    HBRUSH oldBr = (HBRUSH)SelectObject(dis->hDC, GetStockObject(NULL_BRUSH));
    Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
    SelectObject(dis->hDC, oldBr);
    SelectObject(dis->hDC, oldPen);
    DeleteObject(pen);

    wchar_t text[64] = {0};
    GetWindowTextW(dis->hwndItem, text, 64);
    SetBkMode(dis->hDC, TRANSPARENT);
    SetTextColor(dis->hDC, active ? RGB(0xFF, 0xFF, 0xFF) : C_TEXT);
    HFONT oldF = (HFONT)SelectObject(dis->hDC, active ? FBoldUIFont : FUIFont);
    DrawTextW(dis->hDC, text, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dis->hDC, oldF);
}

void TPlayCountDialog::ApplyLocalization()
{
    if (!FHWnd || !FPlugin) return;
    bool ru = FPlugin->IsRussian();

    SetWindowTextW(FHWnd, ru ? L"PlayCount Tracker — Статистика прослушиваний" : L"PlayCount Tracker — Listening Statistics");

    SetWindowTextW(FTabBtns[0], ru ? L"Треки" : L"Tracks");
    SetWindowTextW(FTabBtns[1], ru ? L"Исполнители" : L"Artists");
    SetWindowTextW(FTabBtns[2], ru ? L"Альбомы" : L"Albums");
    SetWindowTextW(FTabBtns[3], ru ? L"История" : L"History");
    SetWindowTextW(FTabBtns[4], ru ? L"Активность" : L"Activity");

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
    SendMessageW(FComboPeriod, CB_SETCURSEL, curP, 0);

    SendMessageW(FEditSearch, EM_SETCUEBANNER, FALSE,
        (LPARAM)(ru ? L"Поиск: исполнитель, трек, альбом..." : L"Search artist, title, album..."));

    SetWindowTextW(FBtnPlaylist, ru ? L"Плейлист Топ-50" : L"Create Top-50 Playlist");
    SetWindowTextW(FBtnTools,    ru ? L"Инструменты ▾" : L"Tools ▾");
    SetWindowTextW(FBtnRefresh,  ru ? L"Обновить" : L"Refresh");
    SetWindowTextW(FBtnClose,    ru ? L"Закрыть" : L"Close");

    SetupColumnsForTab();
    UpdateSummaryLabels();
    for (int i = 0; i < 5; i++)
        if (FTabBtns[i]) InvalidateRect(FTabBtns[i], NULL, FALSE);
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
    FActiveTab = Tab;
    for (int i = 0; i < 5; i++)
        if (FTabBtns[i]) InvalidateRect(FTabBtns[i], NULL, FALSE);

    if (FListView)   ShowWindow(FListView, (FActiveTab == TAB_HEATMAP) ? SW_HIDE : SW_SHOW);
    if (FHeatmapWnd) ShowWindow(FHeatmapWnd, (FActiveTab == TAB_HEATMAP) ? SW_SHOW : SW_HIDE);

    if (FActiveTab == TAB_TRACKS)       { FSortColumn = 3; FSortAscending = false; }
    else if (FActiveTab == TAB_ARTISTS) { FSortColumn = 3; FSortAscending = false; }
    else if (FActiveTab == TAB_ALBUMS)  { FSortColumn = 3; FSortAscending = false; }
    else if (FActiveTab == TAB_HISTORY) { FSortColumn = 1; FSortAscending = false; }

    SetupColumnsForTab();
    PopulateData();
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
        addCol(0, L"#", 44, LVCFMT_LEFT);
        addCol(1, ru ? L"Исполнитель — Название" : L"Artist - Title", 290, LVCFMT_LEFT);
        addCol(2, ru ? L"Альбом" : L"Album", 160, LVCFMT_LEFT);
        addCol(3, ru ? L"Просл." : L"Plays", 66, LVCFMT_RIGHT);
        addCol(4, ru ? L"Проп." : L"Skips", 58, LVCFMT_RIGHT);
        addCol(5, ru ? L"Время" : L"Listen Time", 90, LVCFMT_RIGHT);
        addCol(6, ru ? L"Длит." : L"Length", 60, LVCFMT_RIGHT);
        addCol(7, ru ? L"Последний раз" : L"Last Played", 125, LVCFMT_LEFT);
    }
    else if (FActiveTab == TAB_ARTISTS)
    {
        addCol(0, L"#", 44, LVCFMT_LEFT);
        addCol(1, ru ? L"Исполнитель" : L"Artist", 310, LVCFMT_LEFT);
        addCol(2, ru ? L"Треков" : L"Tracks", 75, LVCFMT_RIGHT);
        addCol(3, ru ? L"Просл." : L"Plays", 85, LVCFMT_RIGHT);
        addCol(4, ru ? L"Общее время" : L"Total Time", 110, LVCFMT_RIGHT);
        addCol(5, ru ? L"Ср./трек" : L"Avg/Track", 80, LVCFMT_RIGHT);
        addCol(6, ru ? L"Последний раз" : L"Last Played", 140, LVCFMT_LEFT);
    }
    else if (FActiveTab == TAB_ALBUMS)
    {
        addCol(0, L"#", 44, LVCFMT_LEFT);
        addCol(1, ru ? L"Исполнитель — Альбом" : L"Artist - Album", 380, LVCFMT_LEFT);
        addCol(2, ru ? L"Треков" : L"Tracks", 75, LVCFMT_RIGHT);
        addCol(3, ru ? L"Просл." : L"Plays", 85, LVCFMT_RIGHT);
        addCol(4, ru ? L"Общее время" : L"Total Time", 110, LVCFMT_RIGHT);
        addCol(5, ru ? L"Последний раз" : L"Last Played", 140, LVCFMT_LEFT);
    }
    else // TAB_HISTORY
    {
        addCol(0, L"#", 44, LVCFMT_LEFT);
        addCol(1, ru ? L"Дата и время" : L"Date / Time", 130, LVCFMT_LEFT);
        addCol(2, ru ? L"Событие" : L"Event", 90, LVCFMT_LEFT);
        addCol(3, ru ? L"Трек" : L"Track", 320, LVCFMT_LEFT);
        addCol(4, ru ? L"Слушали" : L"Listened", 85, LVCFMT_RIGHT);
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
            case 4: cmp = ea.SkipCount - eb.SkipCount; break;
            case 5: cmp = (ea.TotalPlayTime < eb.TotalPlayTime) ? -1 : (ea.TotalPlayTime > eb.TotalPlayTime ? 1 : 0); break;
            case 6: cmp = (ea.Duration < eb.Duration) ? -1 : (ea.Duration > eb.Duration ? 1 : 0); break;
            case 7: cmp = (ea.LastPlayDate < eb.LastPlayDate) ? -1 : (ea.LastPlayDate > eb.LastPlayDate ? 1 : 0); break;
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
    TSummaryStats st;
    FPlugin->GetDB()->GetSummaryStats(st);
    bool ru = FPlugin->IsRussian();

    wchar_t totalTimeBuf[64], todayTimeBuf[64];
    FormatDurationHMS(totalTimeBuf, 64, st.TotalPlayTime);
    FormatDurationHMS(todayTimeBuf, 64, st.TimeToday);

    wchar_t line1[256];
    if (ru)
        swprintf(line1, 256, L"Всего прослушано: %s   |   Сегодня: %s (%d)", totalTimeBuf, todayTimeBuf, st.PlaysToday);
    else
        swprintf(line1, 256, L"Total Listening Time: %s   |   Today: %s (%d)", totalTimeBuf, todayTimeBuf, st.PlaysToday);
    SetWindowTextW(FStaticTotal, line1);

    int shownCount = (int)FViewIndices.size();
    if (FActiveTab == TAB_HEATMAP)
        shownCount = FHeatmapData.TotalPlays;

    wchar_t line2[320];
    if (ru)
    {
        swprintf(line2, 320, L"Треков: %d   |   Прослушиваний: %d   |   Пропусков: %d   |   7 дн: %d   |   30 дн: %d   |   Показано: %d",
            st.ActiveTrackCount, st.TotalPlays, st.TotalSkips, st.Plays7Days, st.Plays30Days, shownCount);
        if (FActiveTab == TAB_TRACKS && FHeatmapDateYear > 0)
        {
            wchar_t slotBuf[96];
            swprintf(slotBuf, 96, L"   |   Дата: %02d.%02d.%04d (× сброс)", FHeatmapDateDay, FHeatmapDateMonth, FHeatmapDateYear);
            wcsncat(line2, slotBuf, 320 - wcslen(line2) - 1);
        }
    }
    else
    {
        swprintf(line2, 320, L"Tracks: %d   |   Plays: %d   |   Skips: %d   |   7d: %d   |   30d: %d   |   Shown: %d",
            st.ActiveTrackCount, st.TotalPlays, st.TotalSkips, st.Plays7Days, st.Plays30Days, shownCount);
        if (FActiveTab == TAB_TRACKS && FHeatmapDateYear > 0)
        {
            wchar_t slotBuf[96];
            swprintf(slotBuf, 96, L"   |   Date: %04d-%02d-%02d (× clear)", FHeatmapDateYear, FHeatmapDateMonth, FHeatmapDateDay);
            wcsncat(line2, slotBuf, 320 - wcslen(line2) - 1);
        }
    }
    SetWindowTextW(FStaticSub, line2);
}

//---------------------------------------------------------------------
// Commands & Interactions
//---------------------------------------------------------------------

std::wstring TPlayCountDialog::GetSelectedTrackURI() const
{
    if (!FListView) return L"";
    int sel = ListView_GetNextItem(FListView, -1, LVNI_SELECTED);
    if (sel < 0 || sel >= (int)FViewIndices.size()) return L"";
    int idx = FViewIndices[sel];

    if (FActiveTab == TAB_TRACKS && idx >= 0 && idx < (int)FAllTracks.size())
        return FAllTracks[idx].DisplayURI.empty() ? FAllTracks[idx].URI : FAllTracks[idx].DisplayURI;

    if (FActiveTab == TAB_HISTORY && idx >= 0 && idx < (int)FAllHistory.size())
    {
        auto it = FTrackLookup.find(FAllHistory[idx].URI);
        if (it != FTrackLookup.end() && it->second < FAllTracks.size())
            return FAllTracks[it->second].DisplayURI.empty() ? FAllTracks[it->second].URI : FAllTracks[it->second].DisplayURI;
        return FAllHistory[idx].URI;
    }
    return L"";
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
    if (id >= IDC_TAB_TRACKS && id <= IDC_TAB_HEATMAP && code == BN_CLICKED)
    {
        SwitchTab((TStatsTab)(id - IDC_TAB_TRACKS), true);
    }
    else if (id == IDC_COMBO_PERIOD && code == CBN_SELCHANGE)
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

void TPlayCountDialog::OnToolsMenu()
{
    bool ru = FPlugin && FPlugin->IsRussian();
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_EXPORT_CSV,    ru ? L"Экспорт в CSV (Excel)..." : L"Export to CSV...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_EXPORT_JSON,   ru ? L"Экспорт в JSON..." : L"Export to JSON...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_SYNC_ML,       ru ? L"Синхронизация с фонотекой AIMP..." : L"Sync with AIMP Music Library...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_RELINK_AUTO,   ru ? L"Объединить перемещённые дубликаты" : L"Merge Moved Duplicates (Auto)");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_RELINK_FOLDER, ru ? L"Найти перенесённые треки в папке..." : L"Scan Folder to Relink Missing Tracks...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_CLEAN_MISSING, ru ? L"Удалить несуществующие локальные файлы..." : L"Remove Missing Local Files...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_BACKUP_NOW,    ru ? L"Создать резервную копию базы..." : L"Backup Database Now...");
    AppendMenuW(hMenu, MF_STRING, IDM_TOOL_RESET_ALL,     ru ? L"Сбросить всю статистику..." : L"Reset All Statistics...");

    RECT rc;
    GetWindowRect(FBtnTools, &rc);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTBUTTON, rc.left, rc.bottom, 0, FHWnd, NULL);
    DestroyMenu(hMenu);

    switch (cmd)
    {
    case IDM_TOOL_EXPORT_CSV:    OnExportCSV(); break;
    case IDM_TOOL_EXPORT_JSON:   OnExportJSON(); break;
    case IDM_TOOL_SYNC_ML:       OnSyncMusicLibrary(); break;
    case IDM_TOOL_RELINK_AUTO:   OnRelinkAuto(); break;
    case IDM_TOOL_RELINK_FOLDER: OnRelinkFolder(); break;
    case IDM_TOOL_CLEAN_MISSING: OnCleanMissing(); break;
    case IDM_TOOL_BACKUP_NOW:    OnBackupNow(); break;
    case IDM_TOOL_RESET_ALL:     OnReset(); break;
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
// Small Win32 Helpers (Folder Browser + Inline Integer Prompt)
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
        bmi.bmiHeader.biHeight = -h; // Top-down DIB matches GDI+ row order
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
        return 1; // Prevent flicker; WM_PAINT blits complete frame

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

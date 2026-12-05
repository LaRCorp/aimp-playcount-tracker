/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PlayCountDialogH
#define PlayCountDialogH

#include <windows.h>
#include <commctrl.h>
#include <array>
#include <vector>
#include <string>
#include <unordered_map>
#include "PlayCountDatabase.h"
#include "HeatmapRenderer.h"
#include "PlayCountTheme.h"

class TPlayCountPlugin;

enum TStatsTab
{
    TAB_TRACKS = 0,
    TAB_ARTISTS = 1,
    TAB_ALBUMS = 2,
    TAB_HISTORY = 3,
    TAB_HEATMAP = 4
};

class TPlayCountDialog
{
public:
    explicit TPlayCountDialog(TPlayCountPlugin* Plugin);
    ~TPlayCountDialog();

    void Show(HWND ParentWindow, const wchar_t* InitialFilter = NULL);
    void RefreshIfOpen();
    void ApplyLocalization();
    void ApplyTheme();

private:
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK HeatmapWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK ListViewSubclassProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
    LRESULT HandleMessage(UINT Msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleHeatmapMessage(UINT Msg, WPARAM wParam, LPARAM lParam);

    void OnCreate();
    void OnSize();
    void OnPaint();
    void OnDestroy();
    void OnCommand(int id, int code, HWND hwndCtrl);
    void OnDrawButton(LPDRAWITEMSTRUCT dis);
    void OnListDoubleClick();
    void OnListRightClick(POINT screenPt);
    void OnHeatmapCellClick(int weekCol, int dayRow);
    void OnCreateTopPlaylist();
    void OnCreateSmartPlaylist();
    void OnToolsMenu();
    void OnExportCSV();
    void OnExportJSON();
    void OnExportHTML();
    void OnSyncMusicLibrary();
    void OnRelinkAuto();
    void OnRelinkFolder();
    void OnCleanMissing();
    void OnBackupNow();
    void OnReset();
    void OnToggleTheme();

    void SwitchTab(TStatsTab Tab, bool ClearHeatmapSlot = true);
    void SetupColumnsForTab();
    void PopulateData();
    void ApplyFilterAndSort();
    void UpdateSortArrow();
    void UpdateSummaryLabels();

    void DrawChromeAndDashboard(Gdiplus::Graphics& g, int w, int h);
    void DrawTitleBar(Gdiplus::Graphics& g, int w);
    void DrawDashboardCards(Gdiplus::Graphics& g, int w);
    void DrawPillTabs(Gdiplus::Graphics& g);
    void DrawListCell(NMLVCUSTOMDRAW* cd);
    void DrawHeaderItem(NMCUSTOMDRAW* cd);

    void EnsureMainBuffer(int w, int h);
    void FreeMainBuffer();
    void EnsureHeatmapBuffer(int w, int h);
    void FreeHeatmapBuffer();
    void RecreateThemeBrushes();

    int  GetPeriodDays() const;
    int  GetThemeMode() const;
    bool GetSelectedTrackInfo(TPlayEntry& OutEntry) const;
    std::wstring GetSelectedTrackURI() const;
    std::wstring FormatTrackDisplay(const TPlayEntry& e) const;
    bool PromptForInt(const wchar_t* Title, const wchar_t* Prompt, int InitialVal, int& OutVal);
    bool PromptSmartPlaylist(TSmartPlaylistMode& OutMode);
    bool BrowseForFolder(std::wstring& OutFolder);

private:
    HWND FHWnd;
    HWND FListView;
    HWND FHeatmapWnd;
    HWND FHeader;
    HWND FComboPeriod;
    HWND FEditSearch;
    HWND FBtnClearSearch;
    HWND FLblDateFrom;
    HWND FDateFrom;
    HWND FLblDateTo;
    HWND FDateTo;
    HWND FBtnPlaylist;
    HWND FBtnTools;
    HWND FBtnRefresh;
    HWND FBtnClose;

    HFONT FStatFont;
    HFONT FUIFont;
    HFONT FBoldUIFont;
    HBRUSH FBgBrush;
    HBRUSH FAltBrush;
    HBRUSH FHeaderBrush;
    HBRUSH FCtrlBrush;
    HIMAGELIST FRowHeightImgList;

    ULONG_PTR FGdiplusToken;
    bool      FGdiplusInitialized;

    // Main window double-buffer for chrome + dashboard + pill tabs
    HDC       FMainMemDC;
    HBITMAP   FMainDib;
    HGDIOBJ   FMainOldBmp;
    void*     FMainDibBits;
    int       FMainBufW;
    int       FMainBufH;

    // Heatmap double-buffer
    HDC       FHeatmapMemDC;
    HBITMAP   FHeatmapDib;
    HGDIOBJ   FHeatmapOldBmp;
    void*     FHeatmapDibBits;
    int       FHeatmapBufW;
    int       FHeatmapBufH;
    bool      FHeatmapNeedsRedraw;
    bool      FMouseTracking;

    // Custom titlebar, pill tabs, & hover state
    RECT      FRcThemeBtn;
    RECT      FRcMinBtn;
    RECT      FRcMaxBtn;
    RECT      FRcCloseBtn;
    RECT      FRcTabs[5];
    int       FHoveredTitleBtn;  // -1 none, 0 theme, 1 min, 2 max, 3 close
    int       FPressedTitleBtn;
    int       FHoveredTab;
    float     FTabAnimX;
    float     FTabAnimW;
    bool      FTabAnimInit;
    bool      FMainMouseTracking;
    int       FHoverRow;         // Hovered ListView row

    TPlayCountPlugin* FPlugin;
    TStatsTab FActiveTab;
    int FPeriodIndex; // 0=All, 1=Today, 2=7d, 3=30d, 4=365d, 5=CustomRange (History)
    std::wstring FSearchQuery;
    int FHeatmapDateYear;
    int FHeatmapDateMonth;
    int FHeatmapDateDay;

    // Backing datasets per view
    TSummaryStats                      FSummaryStats;
    std::vector<TPlayEntry>            FAllTracks;
    std::vector<ArtistStat>            FAllArtists;
    std::vector<AlbumStat>             FAllAlbums;
    std::vector<TPlayHistoryEvent>     FAllHistory;
    std::unordered_map<std::wstring, size_t> FTrackLookup;
    TActivityCalendar                  FHeatmapData;
    HeatmapRenderer                    FHeatmapRenderer;

    std::vector<int> FViewIndices;
    int  FSortColumn;
    bool FSortAscending;
    wchar_t FDispBuf[512];
};

#endif

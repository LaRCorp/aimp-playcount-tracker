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

private:
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK HeatmapWndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT Msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleHeatmapMessage(UINT Msg, WPARAM wParam, LPARAM lParam);

    void OnCreate();
    void OnSize();
    void OnDestroy();
    void OnCommand(int id, int code, HWND hwndCtrl);
    void OnDrawTabButton(LPDRAWITEMSTRUCT dis);
    void OnListDoubleClick();
    void OnListRightClick(POINT screenPt);
    void OnHeatmapCellClick(int weekCol, int dayRow);
    void OnCreateTopPlaylist();
    void OnToolsMenu();
    void OnExportCSV();
    void OnExportJSON();
    void OnSyncMusicLibrary();
    void OnRelinkAuto();
    void OnRelinkFolder();
    void OnCleanMissing();
    void OnBackupNow();
    void OnReset();

    void SwitchTab(TStatsTab Tab, bool ClearHeatmapSlot = true);
    void SetupColumnsForTab();
    void PopulateData();
    void ApplyFilterAndSort();
    void UpdateSortArrow();
    void UpdateSummaryLabels();

    void EnsureHeatmapBuffer(int w, int h);
    void FreeHeatmapBuffer();

    int  GetPeriodDays() const;
    std::wstring GetSelectedTrackURI() const;
    std::wstring FormatTrackDisplay(const TPlayEntry& e) const;
    bool PromptForInt(const wchar_t* Title, const wchar_t* Prompt, int InitialVal, int& OutVal);
    bool BrowseForFolder(std::wstring& OutFolder);

private:
    HWND FHWnd;
    HWND FListView;
    HWND FHeatmapWnd;
    HWND FHeader;
    HWND FStaticTotal;
    HWND FStaticSub;
    HWND FTabBtns[5];
    HWND FComboPeriod;
    HWND FEditSearch;
    HWND FBtnClearSearch;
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

    ULONG_PTR FGdiplusToken;
    bool      FGdiplusInitialized;
    HDC       FHeatmapMemDC;
    HBITMAP   FHeatmapDib;
    HGDIOBJ   FHeatmapOldBmp;
    void*     FHeatmapDibBits;
    int       FHeatmapBufW;
    int       FHeatmapBufH;
    bool      FHeatmapNeedsRedraw;
    bool      FMouseTracking;

    TPlayCountPlugin* FPlugin;
    TStatsTab FActiveTab;
    int FPeriodIndex; // 0=All, 1=Today, 2=7d, 3=30d, 4=365d
    std::wstring FSearchQuery;
    int FHeatmapDateYear;
    int FHeatmapDateMonth;
    int FHeatmapDateDay;

    // Backing datasets per view
    std::vector<TPlayEntry>            FAllTracks;
    std::vector<ArtistStat>            FAllArtists;
    std::vector<AlbumStat>             FAllAlbums;
    std::vector<TPlayHistoryEvent>     FAllHistory;
    std::unordered_map<std::wstring, size_t> FTrackLookup; // For history -> metadata lookup
    TActivityCalendar                  FHeatmapData;
    HeatmapRenderer                    FHeatmapRenderer;

    std::vector<int> FViewIndices; // Filtered & sorted row indices into active backing vector
    int  FSortColumn;
    bool FSortAscending;
    wchar_t FDispBuf[512];
};

#endif

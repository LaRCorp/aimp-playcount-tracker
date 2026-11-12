/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PlayCountPluginH
#define PlayCountPluginH

#include <windows.h>
#include <string>
#include <vector>
#include <unknwn.h>
#include "apiPlugin.h"
#include "apiCore.h"
#include "apiFileManager.h"
#include "apiPlayer.h"
#include "apiMessages.h"
#include "apiTagEditor.h"
#include "apiMenu.h"
#include "apiActions.h"
#include "apiOptions.h"
#include "apiPlaylists.h"
#include "apiMusicLibrary.h"
#include "apiMUI.h"
#include "PlayCountSettings.h"

// RAII helper for COM Release
template <class T>
class TScopedCOMRelease
{
public:
    T* Ptr;
    TScopedCOMRelease(T* p = NULL) : Ptr(p) {}
    ~TScopedCOMRelease() { if (Ptr) Ptr->Release(); }
    T** operator&() { return &Ptr; }
    T* operator->() { return Ptr; }
    operator T*() const { return Ptr; }
    T** ReleaseAndAddress()
    {
        if (Ptr) { Ptr->Release(); Ptr = NULL; }
        return &Ptr;
    }
private:
    TScopedCOMRelease(const TScopedCOMRelease&);
    TScopedCOMRelease& operator=(const TScopedCOMRelease&);
};

// RAII helper for CRITICAL_SECTION
class TCSLock
{
private:
    CRITICAL_SECTION* CS;
    TCSLock(const TCSLock&);
    TCSLock& operator=(const TCSLock&);
public:
    explicit TCSLock(CRITICAL_SECTION* cs) : CS(cs) { EnterCriticalSection(CS); }
    ~TCSLock() { LeaveCriticalSection(CS); }
};

class TPlayCountDatabase;
class TPlayCountDialog;
class TPlayCountOptionsFrame;
class TActionEventHandler;

class TPlayCountPlugin : public IAIMPPlugin,
                         public IAIMPMessageHook,
                         public IAIMPExternalSettingsDialog
{
public:
    TPlayCountPlugin();
    virtual ~TPlayCountPlugin();

    // IUnknown
    virtual HRESULT WINAPI QueryInterface(REFIID IID, void** Ptr);
    virtual ULONG WINAPI AddRef();
    virtual ULONG WINAPI Release();

    // IAIMPPlugin
    virtual TChar* WINAPI InfoGet(int Index);
    virtual DWORD WINAPI InfoGetCategories();
    virtual HRESULT WINAPI Initialize(IAIMPCore* ACore);
    virtual HRESULT WINAPI Finalize();
    virtual void WINAPI SystemNotification(int NotifyID, IUnknown* Data);

    // IAIMPMessageHook
    virtual void WINAPI CoreMessage(DWORD AMessage, INT32 AParam1, void* AParam2, HRESULT* AResult);

    // IAIMPExternalSettingsDialog
    virtual void WINAPI Show(HWND ParentWindow);

    // Public services for UI / Options / Actions
    IAIMPCore* GetCore() { return FCore; }
    TPlayCountDatabase* GetDB() { return FDB; }
    const TPluginSettings& GetSettings() const { return FSettings; }
    void UpdateSettings(const TPluginSettings& NewSettings);
    void ResetSettingsToDefault();
    bool IsRussian() const;

    void ShowStatsWindow(HWND ParentWindow = NULL, const wchar_t* InitialFilter = NULL);
    void OnPlaylistContextCommand();
    bool PlayTrack(const wchar_t* URI);
    bool AddTrackToActivePlaylist(const wchar_t* URI);
    int  CreateTopPlaylist(const wchar_t* Name, const std::vector<std::wstring>& URIs);
    bool SyncFromMusicLibrary(int& OutUpdatedMeta, int& OutImportedPlays);
    bool SaveDatabaseNow();
    std::wstring GetDatabasePath();

private:
    void CreateProfilePath(IAIMPString** Path);
    IAIMPString* MakeAIMPString(const wchar_t* Text);
    void LoadSettings();
    void SaveSettings();
    void DetectLanguage();
    void RegisterMenusAndActions();
    void UpdateLocalizedMenus();

    void OnStreamStart(bool IsSubtrack);
    void OnPlayingFileInfo();
    void OnUpdatePosition();
    void OnStreamEnd(bool SaveImmediately);
    void FlushActiveSegment();
    void CheckPlayThresholdAndRecord(bool ForceFlushTime, bool IsEnding);
    void ExtractCurrentTrackMeta(IAIMPFileInfo* FileInfo, const wchar_t* FallbackURI);
    bool MeetsPlayThreshold(double ActiveSecs, double DurationSecs) const;
    void ShowMilestoneNotification(const std::wstring& Artist, const std::wstring& Title, int NewCount);
    void WriteLegacyFileTags(const wchar_t* RawURI, double NowDate);

private:
    ULONG FRefCount;
    CRITICAL_SECTION FCSCore;
    volatile LONG FInitialized;

    IAIMPCore* FCore;
    IAIMPServicePlayer* FPlayer;
    IAIMPServiceMessageDispatcher* FMsgDispatcher;
    IAIMPServiceFileTagEditor* FTagEditor;
    IAIMPServiceConfig* FConfig;
    IAIMPMenuItem* FMenuUtilities;
    IAIMPMenuItem* FMenuPlaylistCtx;
    IAIMPAction* FActionShowStats;
    TPlayCountOptionsFrame* FOptionsFrame;

    TPlayCountDatabase* FDB;
    TPlayCountDialog* FDialog;
    TPluginSettings FSettings;
    bool FIsRussianUI;

    // Active playback session state
    bool         FSessionActive;
    bool         FSessionIsRadio;
    bool         FSessionCounted;
    std::wstring FCurrentURI;       // Normalized key
    std::wstring FCurrentRawURI;    // Original case URI
    std::wstring FLastFinishedURI;  // For CountRepeats == false check
    std::wstring FCurrentArtist;
    std::wstring FCurrentTitle;
    std::wstring FCurrentAlbum;
    std::wstring FCurrentGenre;
    double       FCurrentDuration;
    ULONGLONG    FActiveListenMs;
    ULONGLONG    FSegmentStartTicks;
    ULONGLONG    FLastFlushedMs;
    ULONGLONG    FLastDiskSaveTicks;
};

extern HINSTANCE g_hInst;

#endif

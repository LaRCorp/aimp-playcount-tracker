/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "PlayCountPlugin.h"
#include "PlayCountDatabase.h"
#include "PlayCountDialog.h"
#include "PlayCountOptionsFrame.h"
#include <ole2.h>
#include <oleauto.h>
#include <cstdio>

#ifdef _MSC_VER
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#endif

HINSTANCE g_hInst = NULL;

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID)
{
    if (fdwReason == DLL_PROCESS_ATTACH)
        g_hInst = hinstDLL;
    return TRUE;
}

//------------------------------------------------------------------------------
// Helper COM Action Event Handler for AIMP Menus & Hotkey Actions
//------------------------------------------------------------------------------

class TPluginActionEvent : public IAIMPActionEvent
{
public:
    TPluginActionEvent(TPlayCountPlugin* Plugin, int CommandID)
        : FRefCount(1)
        , FPlugin(Plugin)
        , FCommandID(CommandID)
    {
    }

    void Detach() { FPlugin = NULL; }

    virtual HRESULT WINAPI QueryInterface(REFIID IID, void** Ptr)
    {
        if (!Ptr) return E_POINTER;
        *Ptr = NULL;
        if (IID == IID_IUnknown || IID == IID_IAIMPActionEvent)
            *Ptr = static_cast<IAIMPActionEvent*>(this);
        else
            return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    virtual ULONG WINAPI AddRef()  { return InterlockedIncrement(&FRefCount); }
    virtual ULONG WINAPI Release()
    {
        ULONG c = InterlockedDecrement(&FRefCount);
        if (c == 0) delete this;
        return c;
    }

    virtual void WINAPI OnExecute(IUnknown* Data)
    {
        (void)Data;
        if (!FPlugin) return;
        if (FCommandID == 0)
            FPlugin->ShowStatsWindow(NULL, NULL);
        else if (FCommandID == 1)
            FPlugin->OnPlaylistContextCommand();
    }

private:
    ULONG FRefCount;
    TPlayCountPlugin* FPlugin;
    int FCommandID;
};

static bool IsMilestoneCount(int Count)
{
    if (Count == 10 || Count == 25 || Count == 50 || Count == 100 || Count == 250)
        return true;
    if (Count >= 500 && (Count % 250 == 0))
        return true;
    return false;
}

static std::wstring ReadPropString(IAIMPPropertyList* Props, INT32 PropID)
{
    if (!Props) return L"";
    TScopedCOMRelease<IAIMPString> Str;
    if (SUCCEEDED(Props->GetValueAsObject(PropID, IID_IAIMPString, (void**)&Str)) && Str)
    {
        const wchar_t* data = Str->GetData();
        if (data && data[0])
            return std::wstring(data);
    }
    return L"";
}

//------------------------------------------------------------------------------
// TPlayCountPlugin
//------------------------------------------------------------------------------

TPlayCountPlugin::TPlayCountPlugin()
    : FRefCount(1)
    , FInitialized(FALSE)
    , FCore(NULL)
    , FPlayer(NULL)
    , FMsgDispatcher(NULL)
    , FTagEditor(NULL)
    , FConfig(NULL)
    , FMenuUtilities(NULL)
    , FMenuPlaylistCtx(NULL)
    , FActionShowStats(NULL)
    , FOptionsFrame(NULL)
    , FDB(NULL)
    , FDialog(NULL)
    , FIsRussianUI(false)
    , FSessionActive(false)
    , FSessionIsRadio(false)
    , FSessionCounted(false)
    , FCurrentDuration(0.0)
    , FActiveListenMs(0)
    , FSegmentStartTicks(0)
    , FLastFlushedMs(0)
    , FLastDiskSaveTicks(0)
{
    InitializeCriticalSection(&FCSCore);
}

TPlayCountPlugin::~TPlayCountPlugin()
{
    delete FDialog;
    delete FDB;
    DeleteCriticalSection(&FCSCore);
}

// IUnknown

HRESULT WINAPI TPlayCountPlugin::QueryInterface(REFIID IID, void** Ptr)
{
    if (!Ptr) return E_POINTER;
    *Ptr = NULL;

    if (IID == IID_IUnknown)
        *Ptr = static_cast<IAIMPPlugin*>(this);
    else if (IID == IID_IAIMPMessageHook)
        *Ptr = static_cast<IAIMPMessageHook*>(this);
    else if (IID == IID_IAIMPExternalSettingsDialog)
        *Ptr = static_cast<IAIMPExternalSettingsDialog*>(this);
    else
        return E_NOINTERFACE;

    AddRef();
    return S_OK;
}

ULONG WINAPI TPlayCountPlugin::AddRef()
{
    return InterlockedIncrement(&FRefCount);
}

ULONG WINAPI TPlayCountPlugin::Release()
{
    ULONG c = InterlockedDecrement(&FRefCount);
    if (c == 0)
        delete this;
    return c;
}

// IAIMPPlugin

TChar* WINAPI TPlayCountPlugin::InfoGet(int Index)
{
    switch (Index)
    {
    case AIMP_PLUGIN_INFO_NAME:
        return const_cast<TChar*>(L"PlayCount Tracker");
    case AIMP_PLUGIN_INFO_AUTHOR:
        return const_cast<TChar*>(L"LaRevole");
    case AIMP_PLUGIN_INFO_SHORT_DESCRIPTION:
        return const_cast<TChar*>(L"Tracks listening counts, duration, skips, history and analytics");
    case AIMP_PLUGIN_INFO_FULL_DESCRIPTION:
        return const_cast<TChar*>(
            L"Tracks play counts, listening time, skips and chronological history with full backward compatibility.\n"
            L"Features: Tracks / Artists / Albums / History / Activity Heatmap tabs, period filters, live search, Top-50 playlists, "
            L"Music Library sync, CSV/JSON export, moved file relinking and AIMP Options integration.");
    }
    return const_cast<TChar*>(L"");
}

DWORD WINAPI TPlayCountPlugin::InfoGetCategories()
{
    return AIMP_PLUGIN_CATEGORY_ADDONS;
}

HRESULT WINAPI TPlayCountPlugin::Initialize(IAIMPCore* ACore)
{
    if (!ACore) return E_POINTER;
    FCore = ACore;
    FCore->AddRef();

    FCore->QueryInterface(IID_IAIMPServicePlayer, (void**)&FPlayer);
    FCore->QueryInterface(IID_IAIMPServiceMessageDispatcher, (void**)&FMsgDispatcher);
    FCore->QueryInterface(IID_IAIMPServiceFileTagEditor, (void**)&FTagEditor);
    FCore->QueryInterface(IID_IAIMPServiceConfig, (void**)&FConfig);

    LoadSettings();
    DetectLanguage();

    FDB = new TPlayCountDatabase();
    std::wstring dbPath = GetDatabasePath();
    if (!dbPath.empty())
        FDB->Load(dbPath.c_str());

    FDialog = new TPlayCountDialog(this);

    FOptionsFrame = new TPlayCountOptionsFrame(this);
    FCore->RegisterExtension(IID_IAIMPServiceOptionsDialog, FOptionsFrame);

    RegisterMenusAndActions();

    if (FMsgDispatcher)
        FMsgDispatcher->Hook(this);

    FLastDiskSaveTicks = GetTickCount64();
    InterlockedExchange(&FInitialized, TRUE);
    return S_OK;
}

HRESULT WINAPI TPlayCountPlugin::Finalize()
{
    EnterCriticalSection(&FCSCore);
    // Finalize any currently playing track before marking uninitialized
    if (FSessionActive)
        OnStreamEnd(true);
    InterlockedExchange(&FInitialized, FALSE);

    if (FDB)
    {
        std::wstring dbPath = GetDatabasePath();
        if (!dbPath.empty())
            FDB->SaveIfDirty(dbPath.c_str());
    }

    if (FMsgDispatcher)
        FMsgDispatcher->Unhook(this);
    LeaveCriticalSection(&FCSCore);

    if (FMenuUtilities)   { FMenuUtilities->Release();   FMenuUtilities = NULL; }
    if (FMenuPlaylistCtx) { FMenuPlaylistCtx->Release(); FMenuPlaylistCtx = NULL; }
    if (FActionShowStats) { FActionShowStats->Release(); FActionShowStats = NULL; }
    if (FOptionsFrame)    { FOptionsFrame->Release();    FOptionsFrame = NULL; }

    if (FMsgDispatcher) { FMsgDispatcher->Release(); FMsgDispatcher = NULL; }
    if (FTagEditor)     { FTagEditor->Release();     FTagEditor = NULL; }
    if (FPlayer)        { FPlayer->Release();        FPlayer = NULL; }
    if (FConfig)        { FConfig->Release();        FConfig = NULL; }
    if (FCore)          { FCore->Release();          FCore = NULL; }

    delete FDialog;
    FDialog = NULL;

    delete FDB;
    FDB = NULL;

    return S_OK;
}

void WINAPI TPlayCountPlugin::SystemNotification(int NotifyID, IUnknown* Data)
{
    (void)NotifyID;
    (void)Data;
}

// IAIMPMessageHook

void WINAPI TPlayCountPlugin::CoreMessage(DWORD AMessage, INT32 AParam1, void* AParam2, HRESULT* AResult)
{
    (void)AParam2;
    (void)AResult;
    if (!InterlockedExchangeAdd(&FInitialized, 0))
        return;

    bool shouldRefreshUI = false;
    bool milestoneToast = false;
    std::wstring toastArtist, toastTitle;
    int toastCount = 0;

    {
        TCSLock lock(&FCSCore);
        if (!InterlockedExchangeAdd(&FInitialized, 0))
            return;

        if (AMessage == AIMP_MSG_EVENT_STREAM_START)
        {
            if (FSessionActive)
                OnStreamEnd(true);
            OnStreamStart(false);
        }
        else if (AMessage == AIMP_MSG_EVENT_STREAM_START_SUBTRACK)
        {
            if (FSettings.TrackRadio)
            {
                if (FSessionActive)
                    OnStreamEnd(true);
                OnStreamStart(true);
            }
        }
        else if (AMessage == AIMP_MSG_EVENT_PLAYING_FILE_INFO)
        {
            OnPlayingFileInfo();
        }
        else if (AMessage == AIMP_MSG_EVENT_STREAM_END)
        {
            OnStreamEnd(true);
            shouldRefreshUI = true;
        }
        else if (AMessage == AIMP_MSG_EVENT_TERMINATING)
        {
            if (FSessionActive)
                OnStreamEnd(true);
            SaveDatabaseNow();
        }
        else if (AMessage == AIMP_MSG_EVENT_PLAYER_STATE)
        {
            if (AParam1 == AIMP_PLAYER_STATE_PLAYING)
            {
                if (FSessionActive && FSegmentStartTicks == 0)
                    FSegmentStartTicks = GetTickCount64();
            }
            else if (AParam1 == AIMP_PLAYER_STATE_PAUSED || AParam1 == AIMP_PLAYER_STATE_STOPPED)
            {
                FlushActiveSegment();
            }
        }
        else if (AMessage == AIMP_MSG_EVENT_PLAYER_UPDATE_POSITION)
        {
            if (FSessionActive)
            {
                bool prevCounted = FSessionCounted;
                OnUpdatePosition();
                if (!prevCounted && FSessionCounted)
                {
                    shouldRefreshUI = true;
                    if (FSettings.ShowMilestoneToast)
                    {
                        int c = FDB ? FDB->GetCount(FCurrentURI.c_str()) : 0;
                        if (IsMilestoneCount(c))
                        {
                            milestoneToast = true;
                            toastArtist = FCurrentArtist;
                            toastTitle = FCurrentTitle.empty() ? TPlayCountDatabase::ExtractFileName(FCurrentRawURI) : FCurrentTitle;
                            toastCount = c;
                        }
                    }
                }
            }
        }
        else if (AMessage == AIMP_MSG_EVENT_LANGUAGE)
        {
            DetectLanguage();
            UpdateLocalizedMenus();
            if (FDialog)
                FDialog->ApplyLocalization();
        }
    }

    if (milestoneToast)
        ShowMilestoneNotification(toastArtist, toastTitle, toastCount);
    if (shouldRefreshUI && FDialog)
        FDialog->RefreshIfOpen();
}

// IAIMPExternalSettingsDialog

void WINAPI TPlayCountPlugin::Show(HWND ParentWindow)
{
    ShowStatsWindow(ParentWindow, NULL);
}

//------------------------------------------------------------------------------
// Settings & Localization
//------------------------------------------------------------------------------

IAIMPString* TPlayCountPlugin::MakeAIMPString(const wchar_t* Text)
{
    if (!FCore || !Text) return NULL;
    IAIMPString* str = NULL;
    if (SUCCEEDED(FCore->CreateObject(IID_IAIMPString, (void**)&str)) && str)
        str->SetData(const_cast<wchar_t*>(Text), (int)wcslen(Text));
    return str;
}

void TPlayCountPlugin::LoadSettings()
{
    FSettings = TPluginSettings();
    if (!FConfig) return;

    auto readInt = [this](const wchar_t* key, int& val) {
        TScopedCOMRelease<IAIMPString> k(MakeAIMPString(key));
        INT32 v = 0;
        if (k && SUCCEEDED(FConfig->GetValueAsInt32(k, &v)))
            val = (int)v;
    };
    auto readBool = [this](const wchar_t* key, bool& val) {
        TScopedCOMRelease<IAIMPString> k(MakeAIMPString(key));
        INT32 v = 0;
        if (k && SUCCEEDED(FConfig->GetValueAsInt32(k, &v)))
            val = (v != 0);
    };

    readInt(L"PlayCountTracker\\MinSeconds", FSettings.MinSeconds);
    readInt(L"PlayCountTracker\\MinPercent", FSettings.MinPercent);
    readInt(L"PlayCountTracker\\RuleMode", FSettings.RuleMode);
    readBool(L"PlayCountTracker\\CountPartialTime", FSettings.CountPartialTime);
    readBool(L"PlayCountTracker\\TrackSkips", FSettings.TrackSkips);
    readBool(L"PlayCountTracker\\CountRepeats", FSettings.CountRepeats);
    readBool(L"PlayCountTracker\\TrackRadio", FSettings.TrackRadio);
    readBool(L"PlayCountTracker\\AutoSaveAfterPlay", FSettings.AutoSaveAfterPlay);
    readBool(L"PlayCountTracker\\ShowMilestoneToast", FSettings.ShowMilestoneToast);
    readBool(L"PlayCountTracker\\WriteFileTags", FSettings.WriteFileTags);
    readBool(L"PlayCountTracker\\MatchMovedBySignature", FSettings.MatchMovedBySignature);
    readInt(L"PlayCountTracker\\LanguageMode", FSettings.LanguageMode);
    readInt(L"PlayCountTracker\\ThemeMode", FSettings.ThemeMode);
    FSettings.Clamp();
}

void TPlayCountPlugin::SaveSettings()
{
    if (!FConfig) return;

    auto writeInt = [this](const wchar_t* key, int val) {
        TScopedCOMRelease<IAIMPString> k(MakeAIMPString(key));
        if (k) FConfig->SetValueAsInt32(k, (INT32)val);
    };

    writeInt(L"PlayCountTracker\\MinSeconds", FSettings.MinSeconds);
    writeInt(L"PlayCountTracker\\MinPercent", FSettings.MinPercent);
    writeInt(L"PlayCountTracker\\RuleMode", FSettings.RuleMode);
    writeInt(L"PlayCountTracker\\CountPartialTime", FSettings.CountPartialTime ? 1 : 0);
    writeInt(L"PlayCountTracker\\TrackSkips", FSettings.TrackSkips ? 1 : 0);
    writeInt(L"PlayCountTracker\\CountRepeats", FSettings.CountRepeats ? 1 : 0);
    writeInt(L"PlayCountTracker\\TrackRadio", FSettings.TrackRadio ? 1 : 0);
    writeInt(L"PlayCountTracker\\AutoSaveAfterPlay", FSettings.AutoSaveAfterPlay ? 1 : 0);
    writeInt(L"PlayCountTracker\\ShowMilestoneToast", FSettings.ShowMilestoneToast ? 1 : 0);
    writeInt(L"PlayCountTracker\\WriteFileTags", FSettings.WriteFileTags ? 1 : 0);
    writeInt(L"PlayCountTracker\\MatchMovedBySignature", FSettings.MatchMovedBySignature ? 1 : 0);
    writeInt(L"PlayCountTracker\\LanguageMode", FSettings.LanguageMode);
    writeInt(L"PlayCountTracker\\ThemeMode", FSettings.ThemeMode);
    FConfig->FlushCache();
}

void TPlayCountPlugin::UpdateSettings(const TPluginSettings& NewSettings)
{
    {
        TCSLock lock(&FCSCore);
        FSettings = NewSettings;
        FSettings.Clamp();
        SaveSettings();
        DetectLanguage();
        UpdateLocalizedMenus();
    }
    if (FDialog)
    {
        FDialog->ApplyTheme();
        FDialog->ApplyLocalization();
    }
}

void TPlayCountPlugin::ResetSettingsToDefault()
{
    UpdateSettings(TPluginSettings());
}

void TPlayCountPlugin::DetectLanguage()
{
    if (FSettings.LanguageMode == LANG_EN) { FIsRussianUI = false; return; }
    if (FSettings.LanguageMode == LANG_RU) { FIsRussianUI = true;  return; }

    FIsRussianUI = false;
    if (!FCore) return;

    TScopedCOMRelease<IAIMPServiceMUI> mui;
    if (SUCCEEDED(FCore->QueryInterface(IID_IAIMPServiceMUI, (void**)&mui)) && mui)
    {
        TScopedCOMRelease<IAIMPString> langName;
        if (SUCCEEDED(mui->GetName(&langName)) && langName)
        {
            const wchar_t* s = langName->GetData();
            if (s && (_wcsnicmp(s, L"russian", 7) == 0 || _wcsnicmp(s, L"русск", 5) == 0))
            {
                FIsRussianUI = true;
                return;
            }
        }
    }

    LANGID lid = GetUserDefaultUILanguage();
    if (PRIMARYLANGID(lid) == LANG_RUSSIAN)
        FIsRussianUI = true;
}

bool TPlayCountPlugin::IsRussian() const
{
    return FIsRussianUI;
}

//------------------------------------------------------------------------------
// Menus & Hotkey Actions
//------------------------------------------------------------------------------

void TPlayCountPlugin::RegisterMenusAndActions()
{
    if (!FCore) return;

    // 1. Register Action for AIMP Hotkeys
    TScopedCOMRelease<IAIMPServiceActionManager> actMgr;
    if (SUCCEEDED(FCore->QueryInterface(IID_IAIMPServiceActionManager, (void**)&actMgr)) && actMgr)
    {
        if (SUCCEEDED(FCore->CreateObject(IID_IAIMPAction, (void**)&FActionShowStats)) && FActionShowStats)
        {
            TScopedCOMRelease<IAIMPString> id(MakeAIMPString(L"aimp.playcounttracker.action.showstats"));
            TScopedCOMRelease<IAIMPString> name(MakeAIMPString(FIsRussianUI ? L"Открыть статистику прослушиваний" : L"Open PlayCount Statistics"));
            TScopedCOMRelease<IAIMPString> grp(MakeAIMPString(L"PlayCount Tracker"));
            TScopedCOMRelease<TPluginActionEvent> ev(new TPluginActionEvent(this, 0));

            FActionShowStats->SetValueAsObject(AIMP_ACTION_PROPID_ID, id);
            FActionShowStats->SetValueAsObject(AIMP_ACTION_PROPID_NAME, name);
            FActionShowStats->SetValueAsObject(AIMP_ACTION_PROPID_GROUPNAME, grp);
            FActionShowStats->SetValueAsObject(AIMP_ACTION_PROPID_EVENT, ev);

            DWORD defHotkey = actMgr->MakeHotkey(AIMP_ACTION_HOTKEY_MODIFIER_CTRL | AIMP_ACTION_HOTKEY_MODIFIER_SHIFT, 'P');
            FActionShowStats->SetValueAsInt32(AIMP_ACTION_PROPID_DEFAULTLOCALHOTKEY, (INT32)defHotkey);

            FCore->RegisterExtension(IID_IAIMPServiceActionManager, FActionShowStats);
        }
    }

    // 2. Register Menu Items
    TScopedCOMRelease<IAIMPServiceMenuManager> menuMgr;
    if (SUCCEEDED(FCore->QueryInterface(IID_IAIMPServiceMenuManager, (void**)&menuMgr)) && menuMgr)
    {
        // Utilities menu item
        TScopedCOMRelease<IAIMPMenuItem> parentUtil;
        if (SUCCEEDED(menuMgr->GetBuiltIn(AIMP_MENUID_COMMON_UTILITIES, &parentUtil)) && parentUtil)
        {
            if (SUCCEEDED(FCore->CreateObject(IID_IAIMPMenuItem, (void**)&FMenuUtilities)) && FMenuUtilities)
            {
                TScopedCOMRelease<IAIMPString> id(MakeAIMPString(L"aimp.playcounttracker.menu.utilities"));
                TScopedCOMRelease<IAIMPString> cap(MakeAIMPString(FIsRussianUI ? L"PlayCount Tracker — Статистика" : L"PlayCount Tracker — Statistics"));
                FMenuUtilities->SetValueAsObject(AIMP_MENUITEM_PROPID_ID, id);
                FMenuUtilities->SetValueAsObject(AIMP_MENUITEM_PROPID_CAPTION, cap);
                FMenuUtilities->SetValueAsObject(AIMP_MENUITEM_PROPID_PARENT, parentUtil);
                if (FActionShowStats)
                    FMenuUtilities->SetValueAsObject(AIMP_MENUITEM_PROPID_ACTION, FActionShowStats);
                else
                {
                    TScopedCOMRelease<TPluginActionEvent> ev(new TPluginActionEvent(this, 0));
                    FMenuUtilities->SetValueAsObject(AIMP_MENUITEM_PROPID_EVENT, ev);
                }
                FCore->RegisterExtension(IID_IAIMPServiceMenuManager, FMenuUtilities);
            }
        }

        // Playlist context menu item
        TScopedCOMRelease<IAIMPMenuItem> parentPlsCtx;
        if (SUCCEEDED(menuMgr->GetBuiltIn(AIMP_MENUID_PLAYER_PLAYLIST_CONTEXT_FUNCTIONS, &parentPlsCtx)) && parentPlsCtx)
        {
            if (SUCCEEDED(FCore->CreateObject(IID_IAIMPMenuItem, (void**)&FMenuPlaylistCtx)) && FMenuPlaylistCtx)
            {
                TScopedCOMRelease<IAIMPString> id(MakeAIMPString(L"aimp.playcounttracker.menu.playlistctx"));
                TScopedCOMRelease<IAIMPString> cap(MakeAIMPString(FIsRussianUI ? L"Статистика прослушиваний трека" : L"Show Track PlayCount Stats"));
                TScopedCOMRelease<TPluginActionEvent> ev(new TPluginActionEvent(this, 1));
                FMenuPlaylistCtx->SetValueAsObject(AIMP_MENUITEM_PROPID_ID, id);
                FMenuPlaylistCtx->SetValueAsObject(AIMP_MENUITEM_PROPID_CAPTION, cap);
                FMenuPlaylistCtx->SetValueAsObject(AIMP_MENUITEM_PROPID_PARENT, parentPlsCtx);
                FMenuPlaylistCtx->SetValueAsObject(AIMP_MENUITEM_PROPID_EVENT, ev);
                FCore->RegisterExtension(IID_IAIMPServiceMenuManager, FMenuPlaylistCtx);
            }
        }
    }
}

void TPlayCountPlugin::UpdateLocalizedMenus()
{
    if (FActionShowStats)
    {
        TScopedCOMRelease<IAIMPString> name(MakeAIMPString(FIsRussianUI ? L"Открыть статистику прослушиваний" : L"Open PlayCount Statistics"));
        if (name) FActionShowStats->SetValueAsObject(AIMP_ACTION_PROPID_NAME, name);
    }
    if (FMenuUtilities)
    {
        TScopedCOMRelease<IAIMPString> cap(MakeAIMPString(FIsRussianUI ? L"PlayCount Tracker — Статистика" : L"PlayCount Tracker — Statistics"));
        if (cap) FMenuUtilities->SetValueAsObject(AIMP_MENUITEM_PROPID_CAPTION, cap);
    }
    if (FMenuPlaylistCtx)
    {
        TScopedCOMRelease<IAIMPString> cap(MakeAIMPString(FIsRussianUI ? L"Статистика прослушиваний трека" : L"Show Track PlayCount Stats"));
        if (cap) FMenuPlaylistCtx->SetValueAsObject(AIMP_MENUITEM_PROPID_CAPTION, cap);
    }
}

//------------------------------------------------------------------------------
// Public Actions for UI & Menus
//------------------------------------------------------------------------------

void TPlayCountPlugin::CreateProfilePath(IAIMPString** Path)
{
    if (!FCore || !Path) return;
    *Path = NULL;
    IAIMPString* profileDir = NULL;
    if (FAILED(FCore->GetPath(AIMP_CORE_PATH_PROFILE, &profileDir)) || !profileDir)
        return;

    wchar_t sep[] = L"\\PlayCount.dat";
    if (FAILED(profileDir->Add2(sep, 14)))
    {
        profileDir->Release();
        return;
    }
    *Path = profileDir;
}

std::wstring TPlayCountPlugin::GetDatabasePath()
{
    TScopedCOMRelease<IAIMPString> path;
    CreateProfilePath(&path);
    if (path && path->GetData())
        return std::wstring(path->GetData());
    return L"";
}

bool TPlayCountPlugin::SaveDatabaseNow()
{
    if (!FDB) return false;
    std::wstring dbPath = GetDatabasePath();
    if (dbPath.empty()) return false;
    return FDB->Save(dbPath.c_str());
}

void TPlayCountPlugin::ShowStatsWindow(HWND ParentWindow, const wchar_t* InitialFilter)
{
    if (!InterlockedExchangeAdd(&FInitialized, 0)) return;
    if (!FDialog || !FDB) return;

    std::wstring dbPath = GetDatabasePath();
    if (!dbPath.empty())
        FDB->SaveIfDirty(dbPath.c_str());

    FDialog->Show(ParentWindow, InitialFilter);
}

void TPlayCountPlugin::OnPlaylistContextCommand()
{
    if (!FCore || !FDialog) return;
    std::wstring filter;

    TScopedCOMRelease<IAIMPServicePlaylistManager> plsMgr;
    if (SUCCEEDED(FCore->QueryInterface(IID_IAIMPServicePlaylistManager, (void**)&plsMgr)) && plsMgr)
    {
        TScopedCOMRelease<IAIMPPlaylist> pls;
        if (SUCCEEDED(plsMgr->GetActivePlaylist(&pls)) && pls)
        {
            TScopedCOMRelease<IAIMPPropertyList> props;
            if (SUCCEEDED(pls->QueryInterface(IID_IAIMPPropertyList, (void**)&props)) && props)
            {
                INT32 focusIdx = -1;
                if (SUCCEEDED(props->GetValueAsInt32(AIMP_PLAYLIST_PROPID_FOCUSINDEX, &focusIdx)) && focusIdx >= 0)
                {
                    TScopedCOMRelease<IAIMPPlaylistItem> item;
                    if (SUCCEEDED(pls->GetItem(focusIdx, IID_IAIMPPlaylistItem, (void**)&item)) && item)
                    {
                        std::wstring uri = ReadPropString(item, AIMP_PLAYLISTITEM_PROPID_FILENAME);
                        filter = TPlayCountDatabase::ExtractFileName(uri);
                    }
                }
            }
        }
    }

    ShowStatsWindow(NULL, filter.empty() ? NULL : filter.c_str());
}

bool TPlayCountPlugin::PlayTrack(const wchar_t* URI)
{
    if (!FCore || !URI || !URI[0]) return false;
    TScopedCOMRelease<IAIMPString> str(MakeAIMPString(URI));
    if (!str) return false;

    DWORD flags = AIMP_SERVICE_PLAYER_FLAGS_PLAY_FROM_PLAYLIST | AIMP_SERVICE_PLAYER_FLAGS_PLAY_FROM_PLAYLIST_CAN_ADD;

    TScopedCOMRelease<IAIMPServicePlayer2> p2;
    if (SUCCEEDED(FCore->QueryInterface(IID_IAIMPServicePlayer2, (void**)&p2)) && p2)
        return SUCCEEDED(p2->Play4(str, -1.0f, flags));

    if (FPlayer)
        return SUCCEEDED(FPlayer->Play4(str, flags));
    return false;
}

bool TPlayCountPlugin::AddTrackToActivePlaylist(const wchar_t* URI)
{
    if (!FCore || !URI || !URI[0]) return false;
    TScopedCOMRelease<IAIMPServicePlaylistManager> plsMgr;
    if (FAILED(FCore->QueryInterface(IID_IAIMPServicePlaylistManager, (void**)&plsMgr)) || !plsMgr)
        return false;

    TScopedCOMRelease<IAIMPPlaylist> pls;
    if (FAILED(plsMgr->GetActivePlaylist(&pls)) || !pls)
        return false;

    TScopedCOMRelease<IAIMPString> str(MakeAIMPString(URI));
    if (!str) return false;
    return SUCCEEDED(pls->Add(str, 0, -1));
}

int TPlayCountPlugin::CreateTopPlaylist(const wchar_t* Name, const std::vector<std::wstring>& URIs)
{
    if (!FCore || !Name || URIs.empty()) return 0;

    TScopedCOMRelease<IAIMPServicePlaylistManager> plsMgr;
    if (FAILED(FCore->QueryInterface(IID_IAIMPServicePlaylistManager, (void**)&plsMgr)) || !plsMgr)
        return 0;

    TScopedCOMRelease<IAIMPString> plName(MakeAIMPString(Name));
    TScopedCOMRelease<IAIMPPlaylist> pls;
    if (FAILED(plsMgr->CreatePlaylist(plName, TRUE, &pls)) || !pls)
        return 0;

    TScopedCOMRelease<IAIMPObjectList> list;
    if (FAILED(FCore->CreateObject(IID_IAIMPObjectList, (void**)&list)) || !list)
        return 0;

    int count = 0;
    for (size_t i = 0; i < URIs.size(); i++)
    {
        if (URIs[i].empty()) continue;
        TScopedCOMRelease<IAIMPString> s(MakeAIMPString(URIs[i].c_str()));
        if (s && SUCCEEDED(list->Add(s)))
            count++;
    }

    if (count > 0)
        pls->AddList(list, 0, -1);

    return count;
}

bool TPlayCountPlugin::SyncFromMusicLibrary(int& OutUpdatedMeta, int& OutImportedPlays)
{
    OutUpdatedMeta = 0;
    OutImportedPlays = 0;
    if (!FCore || !FDB) return false;

    TScopedCOMRelease<IAIMPServiceMusicLibrary> ml;
    if (FAILED(FCore->QueryInterface(IID_IAIMPServiceMusicLibrary, (void**)&ml)) || !ml)
        return false;

    TScopedCOMRelease<IAIMPString> storageId(MakeAIMPString(AIMPML_LOCALDATASTORAGE_ID));
    TScopedCOMRelease<IAIMPMLDataProvider> provider;
    if (FAILED(ml->GetStorageByID(storageId, IID_IAIMPMLDataProvider, (void**)&provider)) || !provider)
        return false;

    TScopedCOMRelease<IAIMPObjectList> fields;
    if (FAILED(FCore->CreateObject(IID_IAIMPObjectList, (void**)&fields)) || !fields)
        return false;

    const wchar_t* fieldNames[8] = {
        AIMPML_LOCALDATASTORAGE_FIELD_FILENAME,
        AIMPML_LOCALDATASTORAGE_FIELD_ARTIST,
        AIMPML_LOCALDATASTORAGE_FIELD_TITLE,
        AIMPML_LOCALDATASTORAGE_FIELD_ALBUM,
        AIMPML_LOCALDATASTORAGE_FIELD_GENRE,
        AIMPML_LOCALDATASTORAGE_FIELD_DURATION,
        AIMPML_LOCALDATASTORAGE_FIELD_PLAYBACKCOUNT,
        AIMPML_LOCALDATASTORAGE_FIELD_LASTPLAYBACK
    };

    for (int i = 0; i < 8; i++)
    {
        TScopedCOMRelease<IAIMPString> fn(MakeAIMPString(fieldNames[i]));
        if (fn) fields->Add(fn);
    }

    TScopedCOMRelease<IUnknown> dataObj;
    if (FAILED(provider->GetData(fields, NULL, &dataObj)) || !dataObj)
        return false;

    TScopedCOMRelease<IAIMPMLDataProviderSelection> sel;
    if (FAILED(dataObj->QueryInterface(IID_IAIMPMLDataProviderSelection, (void**)&sel)) || !sel)
        return false;

    auto readStrField = [&](int col) -> std::wstring {
        INT32 len = 0;
        const wchar_t* p = sel->GetValueAsString(col, &len);
        if (!p || len <= 0) return L"";
        return std::wstring(p, (size_t)len);
    };

    do
    {
        std::wstring uri = readStrField(0);
        if (uri.empty()) continue;

        std::wstring artist = readStrField(1);
        std::wstring title  = readStrField(2);
        std::wstring album  = readStrField(3);
        std::wstring genre  = readStrField(4);
        double duration     = sel->GetValueAsFloat(5);
        int mlCount         = sel->GetValueAsInt32(6);
        double mlLastPlay   = sel->GetValueAsFloat(7);

        if (FDB->MergeLibraryTrack(uri.c_str(), artist.c_str(), title.c_str(),
                album.c_str(), genre.c_str(), duration, mlCount, mlLastPlay))
        {
            OutUpdatedMeta++;
            if (mlCount > 0) OutImportedPlays++;
        }
    } while (sel->NextRow());

    return true;
}

//------------------------------------------------------------------------------
// Playback Tracking Logic
//------------------------------------------------------------------------------

void TPlayCountPlugin::ExtractCurrentTrackMeta(IAIMPFileInfo* FileInfo, const wchar_t* FallbackURI)
{
    if (FileInfo)
    {
        std::wstring a = ReadPropString(FileInfo, AIMP_FILEINFO_PROPID_ARTIST);
        std::wstring t = ReadPropString(FileInfo, AIMP_FILEINFO_PROPID_TITLE);
        std::wstring al = ReadPropString(FileInfo, AIMP_FILEINFO_PROPID_ALBUM);
        std::wstring g = ReadPropString(FileInfo, AIMP_FILEINFO_PROPID_GENRE);
        double dur = 0.0;
        if (SUCCEEDED(FileInfo->GetValueAsFloat(AIMP_FILEINFO_PROPID_DURATION, &dur)) && dur > 0.0)
            FCurrentDuration = dur;

        if (!a.empty())  FCurrentArtist = a;
        if (!t.empty())  FCurrentTitle = t;
        if (!al.empty()) FCurrentAlbum = al;
        if (!g.empty())  FCurrentGenre = g;
    }

    if (FCurrentArtist.empty())
        FCurrentArtist = L"Unknown";
    if (FCurrentTitle.empty() && FallbackURI && FallbackURI[0])
        FCurrentTitle = TPlayCountDatabase::ExtractFileName(FallbackURI);
}

void TPlayCountPlugin::OnStreamStart(bool IsSubtrack)
{
    if (!FPlayer || !FDB || !FCore) return;

    FSessionActive = false;
    FSessionIsRadio = false;
    FSessionCounted = false;
    FCurrentURI.clear();
    FCurrentRawURI.clear();
    FCurrentArtist.clear();
    FCurrentTitle.clear();
    FCurrentAlbum.clear();
    FCurrentGenre.clear();
    FCurrentDuration = 0.0;
    FActiveListenMs = 0;
    FSegmentStartTicks = 0;
    FLastFlushedMs = 0;

    if (FAILED(FPlayer->GetDuration(&FCurrentDuration)))
        FCurrentDuration = 0.0;

    bool isRadio = (FCurrentDuration <= 0.0) || IsSubtrack;
    if (isRadio && !FSettings.TrackRadio)
        return;

    TScopedCOMRelease<IAIMPPlaylistItem> item;
    TScopedCOMRelease<IAIMPFileInfo> itemInfo;
    std::wstring rawURI;

    if (SUCCEEDED(FPlayer->GetPlaylistItem(&item)) && item)
    {
        rawURI = ReadPropString(item, AIMP_PLAYLISTITEM_PROPID_FILENAME);
        item->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_FILEINFO, IID_IAIMPFileInfo, (void**)&itemInfo);
    }

    TScopedCOMRelease<IAIMPFileInfo> playerInfo;
    FPlayer->GetInfo(&playerInfo);

    ExtractCurrentTrackMeta(playerInfo ? (IAIMPFileInfo*)playerInfo : (IAIMPFileInfo*)itemInfo, rawURI.c_str());

    if (isRadio)
    {
        // Build unique virtual key per radio track title so individual radio songs can be counted
        if (FCurrentTitle.empty() && FCurrentArtist == L"Unknown")
            return;
        rawURI = L"radio://" + FCurrentArtist + L" - " + FCurrentTitle;
    }

    if (rawURI.empty())
        return;

    FCurrentRawURI = rawURI;
    FCurrentURI = TPlayCountDatabase::NormalizeURI(rawURI.c_str());

    if (FSettings.MatchMovedBySignature && FDB && !FCurrentURI.empty())
    {
        FDB->ResolveTrackSignature(FCurrentURI.c_str(), FCurrentRawURI.c_str(),
                                   FCurrentArtist.c_str(), FCurrentTitle.c_str(),
                                   FCurrentAlbum.c_str(), FCurrentGenre.c_str(),
                                   FCurrentDuration);
    }

    FSessionIsRadio = isRadio;
    FSessionActive = true;
    FSegmentStartTicks = GetTickCount64();
    FLastDiskSaveTicks = FSegmentStartTicks;
}

void TPlayCountPlugin::OnPlayingFileInfo()
{
    if (!FSessionActive || !FPlayer) return;

    TScopedCOMRelease<IAIMPFileInfo> playerInfo;
    if (SUCCEEDED(FPlayer->GetInfo(&playerInfo)) && playerInfo)
    {
        ExtractCurrentTrackMeta(playerInfo, FCurrentRawURI.c_str());
        if (FDB && !FCurrentURI.empty())
        {
            FDB->UpdateMetadata(FCurrentURI.c_str(), FCurrentRawURI.c_str(),
                FCurrentArtist.c_str(), FCurrentTitle.c_str(),
                FCurrentAlbum.c_str(), FCurrentGenre.c_str(), FCurrentDuration);
        }
    }
}

void TPlayCountPlugin::FlushActiveSegment()
{
    if (FSegmentStartTicks != 0)
    {
        ULONGLONG now = GetTickCount64();
        if (now > FSegmentStartTicks)
            FActiveListenMs += (now - FSegmentStartTicks);
        FSegmentStartTicks = 0;
    }
}

bool TPlayCountPlugin::MeetsPlayThreshold(double ActiveSecs, double DurationSecs) const
{
    // Safety floor: at least min(5.0, DurationSecs) seconds (or 5.0 if duration unknown)
    double floorSec = (DurationSecs > 0.0 && DurationSecs < 5.0) ? (DurationSecs * 0.8) : 5.0;
    if (ActiveSecs < floorSec)
        return false;

    bool secOk = (ActiveSecs >= (double)FSettings.MinSeconds);
    bool pctOk = false;
    if (DurationSecs > 0.0)
        pctOk = ((ActiveSecs / DurationSecs) * 100.0 >= (double)FSettings.MinPercent);
    else
        pctOk = secOk; // Radio/unknown length falls back to MinSeconds

    if (FSettings.RuleMode == RULE_AND)
        return secOk && pctOk;
    return secOk || pctOk;
}

void TPlayCountPlugin::CheckPlayThresholdAndRecord(bool ForceFlushTime, bool IsEnding)
{
    (void)IsEnding;
    if (!FSessionActive || !FDB || FCurrentURI.empty())
        return;

    double activeSecs = (double)FActiveListenMs / 1000.0;

    if (!FSessionCounted && MeetsPlayThreshold(activeSecs, FCurrentDuration))
    {
        bool repeatBlocked = (!FSettings.CountRepeats && FCurrentURI == FLastFinishedURI);
        if (!repeatBlocked)
        {
            double now = 0.0;
            SYSTEMTIME st;
            GetLocalTime(&st);
            SystemTimeToVariantTime(&st, &now);

            double deltaSecs = (FActiveListenMs > FLastFlushedMs)
                ? ((double)(FActiveListenMs - FLastFlushedMs) / 1000.0)
                : 0.0;

            FDB->Increment(FCurrentURI.c_str(), now,
                FCurrentArtist.c_str(), FCurrentTitle.c_str(),
                FCurrentAlbum.c_str(), FCurrentGenre.c_str(),
                FCurrentDuration, FCurrentRawURI.c_str(),
                true, 0.0);

            if (deltaSecs > 0.0)
            {
                FDB->AddPlayTime(FCurrentURI.c_str(), deltaSecs,
                    FCurrentArtist.c_str(), FCurrentTitle.c_str(),
                    FCurrentAlbum.c_str(), FCurrentGenre.c_str(),
                    FCurrentDuration, FCurrentRawURI.c_str(), true);
                FLastFlushedMs = FActiveListenMs;
            }

            FSessionCounted = true;

            if (FSettings.WriteFileTags && !FSessionIsRadio)
                WriteLegacyFileTags(FCurrentRawURI.c_str(), now);

            if (FSettings.AutoSaveAfterPlay)
                SaveDatabaseNow();
        }
    }
    else if (ForceFlushTime || (FSessionCounted && (FActiveListenMs - FLastFlushedMs >= 15000)))
    {
        if (FActiveListenMs > FLastFlushedMs && (FSessionCounted || FSettings.CountPartialTime))
        {
            double deltaSecs = (double)(FActiveListenMs - FLastFlushedMs) / 1000.0;
            FDB->AddPlayTime(FCurrentURI.c_str(), deltaSecs,
                FCurrentArtist.c_str(), FCurrentTitle.c_str(),
                FCurrentAlbum.c_str(), FCurrentGenre.c_str(),
                FCurrentDuration, FCurrentRawURI.c_str(), FSessionCounted);
            FLastFlushedMs = FActiveListenMs;
        }
    }
}

void TPlayCountPlugin::OnUpdatePosition()
{
    if (!FSessionActive || !FPlayer) return;

    INT32 state = FPlayer->GetState();
    if (state == AIMP_PLAYER_STATE_PLAYING)
    {
        FlushActiveSegment();
        FSegmentStartTicks = GetTickCount64();
    }
    else
    {
        FlushActiveSegment();
    }

    CheckPlayThresholdAndRecord(false, false);

    ULONGLONG now = GetTickCount64();
    if (now - FLastDiskSaveTicks >= 60000)
    {
        FLastDiskSaveTicks = now;
        if (FDB && FDB->IsDirty())
        {
            std::wstring dbPath = GetDatabasePath();
            if (!dbPath.empty())
                FDB->SaveIfDirty(dbPath.c_str());
        }
    }
}

void TPlayCountPlugin::OnStreamEnd(bool SaveImmediately)
{
    if (!FSessionActive) return;

    FlushActiveSegment();
    CheckPlayThresholdAndRecord(true, true);

    double activeSecs = (double)FActiveListenMs / 1000.0;
    if (!FSessionCounted && FSettings.TrackSkips && activeSecs >= 3.0 && FDB && !FCurrentURI.empty())
    {
        double now = 0.0;
        SYSTEMTIME st;
        GetLocalTime(&st);
        SystemTimeToVariantTime(&st, &now);

        FDB->RecordSkip(FCurrentURI.c_str(), now, activeSecs,
            FCurrentArtist.c_str(), FCurrentTitle.c_str(),
            FCurrentAlbum.c_str(), FCurrentGenre.c_str(),
            FCurrentDuration, FCurrentRawURI.c_str());
    }

    if (FActiveListenMs > FLastFlushedMs && FDB && !FCurrentURI.empty() &&
        (FSessionCounted || FSettings.CountPartialTime))
    {
        double deltaSecs = (double)(FActiveListenMs - FLastFlushedMs) / 1000.0;
        FDB->AddPlayTime(FCurrentURI.c_str(), deltaSecs,
            FCurrentArtist.c_str(), FCurrentTitle.c_str(),
            FCurrentAlbum.c_str(), FCurrentGenre.c_str(),
            FCurrentDuration, FCurrentRawURI.c_str(), FSessionCounted);
        FLastFlushedMs = FActiveListenMs;
    }

    FLastFinishedURI = FCurrentURI;
    FSessionActive = false;
    FSessionIsRadio = false;
    FSessionCounted = false;
    FCurrentURI.clear();
    FCurrentRawURI.clear();
    FCurrentArtist.clear();
    FCurrentTitle.clear();
    FCurrentAlbum.clear();
    FCurrentGenre.clear();
    FCurrentDuration = 0.0;
    FActiveListenMs = 0;
    FSegmentStartTicks = 0;
    FLastFlushedMs = 0;

    if (SaveImmediately && FDB && FDB->IsDirty())
    {
        std::wstring dbPath = GetDatabasePath();
        if (!dbPath.empty())
            FDB->SaveIfDirty(dbPath.c_str());
    }
}

void TPlayCountPlugin::ShowMilestoneNotification(const std::wstring& Artist, const std::wstring& Title, int NewCount)
{
    if (!FMsgDispatcher) return;
    wchar_t buf[512];
    if (FIsRussianUI)
        swprintf(buf, 512, L"★ %d-е прослушивание: %s - %s", NewCount, Artist.c_str(), Title.c_str());
    else
        swprintf(buf, 512, L"★ Milestone #%d: %s - %s", NewCount, Artist.c_str(), Title.c_str());
    FMsgDispatcher->Send(AIMP_MSG_CMD_SHOW_NOTIFICATION, 0, (void*)buf);
}

void TPlayCountPlugin::WriteLegacyFileTags(const wchar_t* RawURI, double NowDate)
{
    if (!FTagEditor || !FCore || !RawURI || !RawURI[0]) return;
    TScopedCOMRelease<IAIMPString> str(MakeAIMPString(RawURI));
    if (!str) return;

    TScopedCOMRelease<IAIMPFileTagEditor> editor;
    if (SUCCEEDED(FTagEditor->EditFile(str, IID_IAIMPFileTagEditor, (void**)&editor)) && editor)
    {
        TScopedCOMRelease<IAIMPFileInfo> info;
        if (SUCCEEDED(editor->GetMixedInfo(&info)) && info)
        {
            INT32 playCount = 0;
            info->GetValueAsInt32(AIMP_FILEINFO_PROPID_ML_PLAYCOUNT, &playCount);
            playCount++;
            info->SetValueAsInt32(AIMP_FILEINFO_PROPID_ML_PLAYCOUNT, playCount);
            info->SetValueAsFloat(AIMP_FILEINFO_PROPID_ML_LASTPLAYDATE, NowDate);
            editor->SetToAll(info);
            editor->Save();
        }
    }
}

//------------------------------------------------------------------------------
// Export
//------------------------------------------------------------------------------

extern "C" __declspec(dllexport) HRESULT WINAPI AIMPPluginGetHeader(IAIMPPlugin** Header)
{
    if (!Header)
        return E_POINTER;

    *Header = new TPlayCountPlugin();
    return S_OK;
}

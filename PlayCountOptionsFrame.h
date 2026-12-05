/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PlayCountOptionsFrameH
#define PlayCountOptionsFrameH

#include <windows.h>
#include "apiOptions.h"
#include "apiCore.h"

class TPlayCountPlugin;

class TPlayCountOptionsFrame : public IAIMPOptionsDialogFrame
{
public:
    explicit TPlayCountOptionsFrame(TPlayCountPlugin* Plugin);
    virtual ~TPlayCountOptionsFrame();

    // IUnknown
    virtual HRESULT WINAPI QueryInterface(REFIID IID, void** Ptr);
    virtual ULONG WINAPI AddRef();
    virtual ULONG WINAPI Release();

    // IAIMPOptionsDialogFrame
    virtual HRESULT WINAPI GetName(IAIMPString** S);
    virtual HWND WINAPI CreateFrame(HWND ParentWnd);
    virtual void WINAPI DestroyFrame();
    virtual void WINAPI Notification(INT32 ID);

private:
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT Msg, WPARAM wParam, LPARAM lParam);

    void CreateControls();
    void LayoutControls();
    void ApplyLocalization();
    void ConfigLoad();
    void ConfigSave();
    void ConfigReset();
    void NotifyModified();

private:
    ULONG FRefCount;
    TPlayCountPlugin* FPlugin;
    HWND FHWnd;
    HFONT FFont;
    HFONT FBoldFont;
    bool FUpdating;

    HWND FLblTitle;
    HWND FLblMinSec;
    HWND FEditMinSec;
    HWND FLblMinPct;
    HWND FEditMinPct;
    HWND FLblRuleMode;
    HWND FComboRuleMode;

    HWND FChkPartialTime;
    HWND FChkTrackSkips;
    HWND FChkCountRepeats;
    HWND FChkTrackRadio;
    HWND FChkAutoSave;
    HWND FChkMilestones;
    HWND FChkWriteTags;

    HWND FLblLanguage;
    HWND FComboLanguage;
    HWND FLblTheme;
    HWND FComboTheme;
    HWND FBtnOpenStats;
};

#endif


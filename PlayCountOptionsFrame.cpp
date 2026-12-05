/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "PlayCountOptionsFrame.h"
#include "PlayCountPlugin.h"
#include "PlayCountSettings.h"
#include <commctrl.h>
#include <cstdio>

enum
{
    IDC_OPT_MIN_SEC = 2001,
    IDC_OPT_MIN_PCT,
    IDC_OPT_RULE_MODE,
    IDC_OPT_PARTIAL_TIME,
    IDC_OPT_TRACK_SKIPS,
    IDC_OPT_COUNT_REPEATS,
    IDC_OPT_TRACK_RADIO,
    IDC_OPT_AUTO_SAVE,
    IDC_OPT_MILESTONES,
    IDC_OPT_WRITE_TAGS,
    IDC_OPT_LANGUAGE,
    IDC_OPT_THEME,
    IDC_OPT_OPEN_STATS
};

TPlayCountOptionsFrame::TPlayCountOptionsFrame(TPlayCountPlugin* Plugin)
    : FRefCount(1)
    , FPlugin(Plugin)
    , FHWnd(NULL)
    , FFont(NULL)
    , FBoldFont(NULL)
    , FUpdating(false)
    , FLblTitle(NULL)
    , FLblMinSec(NULL)
    , FEditMinSec(NULL)
    , FLblMinPct(NULL)
    , FEditMinPct(NULL)
    , FLblRuleMode(NULL)
    , FComboRuleMode(NULL)
    , FChkPartialTime(NULL)
    , FChkTrackSkips(NULL)
    , FChkCountRepeats(NULL)
    , FChkTrackRadio(NULL)
    , FChkAutoSave(NULL)
    , FChkMilestones(NULL)
    , FChkWriteTags(NULL)
    , FLblLanguage(NULL)
    , FComboLanguage(NULL)
    , FLblTheme(NULL)
    , FComboTheme(NULL)
    , FBtnOpenStats(NULL)
{
}

TPlayCountOptionsFrame::~TPlayCountOptionsFrame()
{
    DestroyFrame();
}

HRESULT WINAPI TPlayCountOptionsFrame::QueryInterface(REFIID IID, void** Ptr)
{
    if (!Ptr) return E_POINTER;
    *Ptr = NULL;
    if (IID == IID_IUnknown || IID == IID_IAIMPOptionsDialogFrame)
        *Ptr = static_cast<IAIMPOptionsDialogFrame*>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

ULONG WINAPI TPlayCountOptionsFrame::AddRef()
{
    return InterlockedIncrement(&FRefCount);
}

ULONG WINAPI TPlayCountOptionsFrame::Release()
{
    ULONG c = InterlockedDecrement(&FRefCount);
    if (c == 0)
        delete this;
    return c;
}

HRESULT WINAPI TPlayCountOptionsFrame::GetName(IAIMPString** S)
{
    if (!S || !FPlugin || !FPlugin->GetCore())
        return E_POINTER;
    *S = NULL;
    IAIMPString* str = NULL;
    if (FAILED(FPlugin->GetCore()->CreateObject(IID_IAIMPString, (void**)&str)) || !str)
        return E_FAIL;
    const wchar_t* name = L"PlayCount Tracker";
    str->SetData(const_cast<wchar_t*>(name), (int)wcslen(name));
    *S = str;
    return S_OK;
}

HWND WINAPI TPlayCountOptionsFrame::CreateFrame(HWND ParentWnd)
{
    if (FHWnd && IsWindow(FHWnd))
        return FHWnd;

    WNDCLASSEXW wc = {0};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = g_hInst;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"PlayCountOptFrameWnd";

    if (!RegisterClassExW(&wc))
    {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return NULL;
    }

    RECT prc = {0, 0, 480, 380};
    if (ParentWnd)
        GetClientRect(ParentWnd, &prc);

    FHWnd = CreateWindowExW(0, L"PlayCountOptFrameWnd", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        0, 0, prc.right - prc.left, prc.bottom - prc.top,
        ParentWnd, NULL, g_hInst, this);

    if (FHWnd)
    {
        ConfigLoad();
        ApplyLocalization();
    }
    return FHWnd;
}

void WINAPI TPlayCountOptionsFrame::DestroyFrame()
{
    if (FHWnd && IsWindow(FHWnd))
        DestroyWindow(FHWnd);
    FHWnd = NULL;

    if (FFont)     { DeleteObject(FFont);     FFont = NULL; }
    if (FBoldFont) { DeleteObject(FBoldFont); FBoldFont = NULL; }
}

void WINAPI TPlayCountOptionsFrame::Notification(INT32 ID)
{
    if (!FHWnd) return;
    switch (ID)
    {
    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_LOAD:
        ConfigLoad();
        break;
    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_LOCALIZATION:
        ApplyLocalization();
        break;
    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_SAVE:
        ConfigSave();
        break;
    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_RESET:
        ConfigReset();
        break;
    case AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_CAN_SAVE:
        break;
    }
}

LRESULT CALLBACK TPlayCountOptionsFrame::WndProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    TPlayCountOptionsFrame* self = NULL;
    if (Msg == WM_CREATE)
    {
        CREATESTRUCT* cs = (CREATESTRUCT*)lParam;
        self = (TPlayCountOptionsFrame*)cs->lpCreateParams;
        self->FHWnd = hWnd;
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)self);
    }
    else
    {
        self = (TPlayCountOptionsFrame*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
    }

    if (self)
        return self->HandleMessage(Msg, wParam, lParam);
    return DefWindowProcW(hWnd, Msg, wParam, lParam);
}

LRESULT TPlayCountOptionsFrame::HandleMessage(UINT Msg, WPARAM wParam, LPARAM lParam)
{
    switch (Msg)
    {
    case WM_CREATE:
        CreateControls();
        LayoutControls();
        return 0;

    case WM_SIZE:
        LayoutControls();
        return 0;

    case WM_CTLCOLORSTATIC:
    {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }

    case WM_COMMAND:
    {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);
        if (id == IDC_OPT_OPEN_STATS && code == BN_CLICKED)
        {
            if (FPlugin)
                FPlugin->ShowStatsWindow(GetAncestor(FHWnd, GA_ROOT));
            return 0;
        }
        if (!FUpdating)
        {
            if ((id >= IDC_OPT_PARTIAL_TIME && id <= IDC_OPT_WRITE_TAGS && code == BN_CLICKED) ||
                ((id == IDC_OPT_MIN_SEC || id == IDC_OPT_MIN_PCT) && code == EN_CHANGE) ||
                ((id == IDC_OPT_RULE_MODE || id == IDC_OPT_LANGUAGE || id == IDC_OPT_THEME) && code == CBN_SELCHANGE))
            {
                NotifyModified();
            }
        }
        return 0;
    }

    case WM_DESTROY:
        FHWnd = NULL;
        return 0;
    }
    return DefWindowProcW(FHWnd, Msg, wParam, lParam);
}

void TPlayCountOptionsFrame::CreateControls()
{
    FFont = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    FBoldFont = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

    auto setFont = [this](HWND h, bool bold = false) {
        if (h) SendMessageW(h, WM_SETFONT, (WPARAM)(bold ? FBoldFont : FFont), TRUE);
    };

    FLblTitle = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        12, 10, 420, 20, FHWnd, NULL, g_hInst, NULL);
    setFont(FLblTitle, true);

    FLblMinSec = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        12, 42, 220, 18, FHWnd, NULL, g_hInst, NULL);
    setFont(FLblMinSec);

    FEditMinSec = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"15",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_RIGHT,
        240, 39, 64, 22, FHWnd, (HMENU)IDC_OPT_MIN_SEC, g_hInst, NULL);
    setFont(FEditMinSec);

    FLblMinPct = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        12, 70, 220, 18, FHWnd, NULL, g_hInst, NULL);
    setFont(FLblMinPct);

    FEditMinPct = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"50",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_RIGHT,
        240, 67, 64, 22, FHWnd, (HMENU)IDC_OPT_MIN_PCT, g_hInst, NULL);
    setFont(FEditMinPct);

    FLblRuleMode = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        12, 100, 160, 18, FHWnd, NULL, g_hInst, NULL);
    setFont(FLblRuleMode);

    FComboRuleMode = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
        180, 96, 260, 100, FHWnd, (HMENU)IDC_OPT_RULE_MODE, g_hInst, NULL);
    setFont(FComboRuleMode);

    FChkPartialTime = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, 134, 440, 20, FHWnd, (HMENU)IDC_OPT_PARTIAL_TIME, g_hInst, NULL);
    setFont(FChkPartialTime);

    FChkTrackSkips = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, 160, 440, 20, FHWnd, (HMENU)IDC_OPT_TRACK_SKIPS, g_hInst, NULL);
    setFont(FChkTrackSkips);

    FChkCountRepeats = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, 186, 440, 20, FHWnd, (HMENU)IDC_OPT_COUNT_REPEATS, g_hInst, NULL);
    setFont(FChkCountRepeats);

    FChkTrackRadio = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, 212, 440, 20, FHWnd, (HMENU)IDC_OPT_TRACK_RADIO, g_hInst, NULL);
    setFont(FChkTrackRadio);

    FChkAutoSave = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, 238, 440, 20, FHWnd, (HMENU)IDC_OPT_AUTO_SAVE, g_hInst, NULL);
    setFont(FChkAutoSave);

    FChkMilestones = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, 264, 440, 20, FHWnd, (HMENU)IDC_OPT_MILESTONES, g_hInst, NULL);
    setFont(FChkMilestones);

    FChkWriteTags = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        12, 290, 440, 20, FHWnd, (HMENU)IDC_OPT_WRITE_TAGS, g_hInst, NULL);
    setFont(FChkWriteTags);

    FLblLanguage = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        12, 322, 160, 18, FHWnd, NULL, g_hInst, NULL);
    setFont(FLblLanguage);

    FComboLanguage = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
        180, 318, 180, 100, FHWnd, (HMENU)IDC_OPT_LANGUAGE, g_hInst, NULL);
    setFont(FComboLanguage);

    FLblTheme = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        12, 352, 160, 18, FHWnd, NULL, g_hInst, NULL);
    setFont(FLblTheme);

    FComboTheme = CreateWindowW(L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
        180, 348, 180, 100, FHWnd, (HMENU)IDC_OPT_THEME, g_hInst, NULL);
    setFont(FComboTheme);

    FBtnOpenStats = CreateWindowW(L"BUTTON", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        12, 386, 220, 28, FHWnd, (HMENU)IDC_OPT_OPEN_STATS, g_hInst, NULL);
    setFont(FBtnOpenStats);
}

void TPlayCountOptionsFrame::LayoutControls()
{
    if (!FHWnd) return;
    RECT rc;
    GetClientRect(FHWnd, &rc);
    int w = rc.right - rc.left;
    if (w < 300) w = 300;
    int fullW = w - 24;

    if (FLblTitle)        MoveWindow(FLblTitle, 12, 10, fullW, 20, TRUE);
    if (FComboRuleMode)   MoveWindow(FComboRuleMode, 180, 96, (fullW - 168 > 140) ? (fullW - 168) : 140, 100, TRUE);
    if (FChkPartialTime)  MoveWindow(FChkPartialTime, 12, 134, fullW, 20, TRUE);
    if (FChkTrackSkips)   MoveWindow(FChkTrackSkips, 12, 160, fullW, 20, TRUE);
    if (FChkCountRepeats) MoveWindow(FChkCountRepeats, 12, 186, fullW, 20, TRUE);
    if (FChkTrackRadio)   MoveWindow(FChkTrackRadio, 12, 212, fullW, 20, TRUE);
    if (FChkAutoSave)     MoveWindow(FChkAutoSave, 12, 238, fullW, 20, TRUE);
    if (FChkMilestones)   MoveWindow(FChkMilestones, 12, 264, fullW, 20, TRUE);
    if (FChkWriteTags)    MoveWindow(FChkWriteTags, 12, 290, fullW, 20, TRUE);
}

void TPlayCountOptionsFrame::ApplyLocalization()
{
    if (!FHWnd || !FPlugin) return;
    bool ru = FPlugin->IsRussian();
    bool prevUpdating = FUpdating;
    FUpdating = true;

    SetWindowTextW(FLblTitle,       ru ? L"Правила учёта прослушиваний (PlayCount Tracker)" : L"Play Count Tracking Rules (PlayCount Tracker)");
    SetWindowTextW(FLblMinSec,      ru ? L"Минимум секунд для зачёта:" : L"Minimum seconds to count play:");
    SetWindowTextW(FLblMinPct,      ru ? L"Минимум % длительности трека:" : L"Minimum track duration (%):");
    SetWindowTextW(FLblRuleMode,    ru ? L"Логика порога:" : L"Threshold rule:");

    int curRule = (int)SendMessageW(FComboRuleMode, CB_GETCURSEL, 0, 0);
    SendMessageW(FComboRuleMode, CB_RESETCONTENT, 0, 0);
    SendMessageW(FComboRuleMode, CB_ADDSTRING, 0, (LPARAM)(ru ? L"ИЛИ (что наступит раньше)" : L"OR (whichever comes first)"));
    SendMessageW(FComboRuleMode, CB_ADDSTRING, 0, (LPARAM)(ru ? L"И (выполнены оба условия)" : L"AND (both conditions required)"));
    SendMessageW(FComboRuleMode, CB_SETCURSEL, (curRule >= 0 && curRule <= 1) ? curRule : FPlugin->GetSettings().RuleMode, 0);

    SetWindowTextW(FChkPartialTime,  ru ? L"Учитывать время прослушивания даже при раннем пропуске" : L"Accumulate listen time even if skipped early");
    SetWindowTextW(FChkTrackSkips,   ru ? L"Считать пропуски (если переключили до порога после >= 3 сек)" : L"Track skips (stopped after >= 3s before play threshold)");
    SetWindowTextW(FChkCountRepeats, ru ? L"Засчитывать подряд идущие повторы одного трека" : L"Count consecutive repeats of the same track");
    SetWindowTextW(FChkTrackRadio,   ru ? L"Учитывать треки интернет-радио (смена названия потока)" : L"Track Internet Radio subtracks (stream title changes)");
    SetWindowTextW(FChkAutoSave,     ru ? L"Автосохранение базы сразу после зачёта трека (защита от сбоя)" : L"Auto-save database immediately after each counted play");
    SetWindowTextW(FChkMilestones,   ru ? L"Показывать уведомление в AIMP на юбилейных прослушиваниях" : L"Show AIMP notification on milestone play counts");
    SetWindowTextW(FChkWriteTags,    ru ? L"Писать счётчик в теги файлов (не рекомендуется — перезапись диска)" : L"Write legacy ML tags to audio files (not recommended)");

    SetWindowTextW(FLblLanguage,     ru ? L"Язык интерфейса плагина:" : L"Plugin UI language:");
    int curLang = (int)SendMessageW(FComboLanguage, CB_GETCURSEL, 0, 0);
    SendMessageW(FComboLanguage, CB_RESETCONTENT, 0, 0);
    SendMessageW(FComboLanguage, CB_ADDSTRING, 0, (LPARAM)(ru ? L"Авто (как в AIMP)" : L"Auto (match AIMP)"));
    SendMessageW(FComboLanguage, CB_ADDSTRING, 0, (LPARAM)L"English");
    SendMessageW(FComboLanguage, CB_ADDSTRING, 0, (LPARAM)L"Русский");
    SendMessageW(FComboLanguage, CB_SETCURSEL, (curLang >= 0 && curLang <= 2) ? curLang : FPlugin->GetSettings().LanguageMode, 0);

    SetWindowTextW(FLblTheme,        ru ? L"Тема окна статистики:" : L"Statistics window theme:");
    int curTheme = (int)SendMessageW(FComboTheme, CB_GETCURSEL, 0, 0);
    SendMessageW(FComboTheme, CB_RESETCONTENT, 0, 0);
    SendMessageW(FComboTheme, CB_ADDSTRING, 0, (LPARAM)(ru ? L"Тёмная (Dark)" : L"Dark"));
    SendMessageW(FComboTheme, CB_ADDSTRING, 0, (LPARAM)(ru ? L"Светлая (Light)" : L"Light"));
    SendMessageW(FComboTheme, CB_SETCURSEL, (curTheme >= 0 && curTheme <= 1) ? curTheme : FPlugin->GetSettings().ThemeMode, 0);

    SetWindowTextW(FBtnOpenStats,    ru ? L"Открыть окно статистики..." : L"Open Statistics Window...");

    FUpdating = prevUpdating;
}

void TPlayCountOptionsFrame::ConfigLoad()
{
    if (!FHWnd || !FPlugin) return;
    FUpdating = true;

    const TPluginSettings& s = FPlugin->GetSettings();
    wchar_t buf[32];
    swprintf(buf, 32, L"%d", s.MinSeconds);
    SetWindowTextW(FEditMinSec, buf);
    swprintf(buf, 32, L"%d", s.MinPercent);
    SetWindowTextW(FEditMinPct, buf);

    SendMessageW(FComboRuleMode, CB_SETCURSEL, s.RuleMode, 0);
    SendMessageW(FChkPartialTime,  BM_SETCHECK, s.CountPartialTime ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(FChkTrackSkips,   BM_SETCHECK, s.TrackSkips ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(FChkCountRepeats, BM_SETCHECK, s.CountRepeats ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(FChkTrackRadio,   BM_SETCHECK, s.TrackRadio ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(FChkAutoSave,     BM_SETCHECK, s.AutoSaveAfterPlay ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(FChkMilestones,   BM_SETCHECK, s.ShowMilestoneToast ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(FChkWriteTags,    BM_SETCHECK, s.WriteFileTags ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(FComboLanguage,   CB_SETCURSEL, s.LanguageMode, 0);
    SendMessageW(FComboTheme,      CB_SETCURSEL, s.ThemeMode, 0);

    FUpdating = false;
}

void TPlayCountOptionsFrame::ConfigSave()
{
    if (!FHWnd || !FPlugin) return;
    TPluginSettings s = FPlugin->GetSettings();

    wchar_t buf[32] = {0};
    GetWindowTextW(FEditMinSec, buf, 32);
    s.MinSeconds = _wtoi(buf);
    GetWindowTextW(FEditMinPct, buf, 32);
    s.MinPercent = _wtoi(buf);

    int rule = (int)SendMessageW(FComboRuleMode, CB_GETCURSEL, 0, 0);
    if (rule >= 0) s.RuleMode = rule;

    s.CountPartialTime   = (SendMessageW(FChkPartialTime,  BM_GETCHECK, 0, 0) == BST_CHECKED);
    s.TrackSkips         = (SendMessageW(FChkTrackSkips,   BM_GETCHECK, 0, 0) == BST_CHECKED);
    s.CountRepeats       = (SendMessageW(FChkCountRepeats, BM_GETCHECK, 0, 0) == BST_CHECKED);
    s.TrackRadio         = (SendMessageW(FChkTrackRadio,   BM_GETCHECK, 0, 0) == BST_CHECKED);
    s.AutoSaveAfterPlay  = (SendMessageW(FChkAutoSave,     BM_GETCHECK, 0, 0) == BST_CHECKED);
    s.ShowMilestoneToast = (SendMessageW(FChkMilestones,   BM_GETCHECK, 0, 0) == BST_CHECKED);
    s.WriteFileTags      = (SendMessageW(FChkWriteTags,    BM_GETCHECK, 0, 0) == BST_CHECKED);

    int lang = (int)SendMessageW(FComboLanguage, CB_GETCURSEL, 0, 0);
    if (lang >= 0) s.LanguageMode = lang;

    int theme = (int)SendMessageW(FComboTheme, CB_GETCURSEL, 0, 0);
    if (theme >= 0) s.ThemeMode = theme;

    s.Clamp();
    FPlugin->UpdateSettings(s);
    ApplyLocalization();
}

void TPlayCountOptionsFrame::ConfigReset()
{
    if (!FPlugin) return;
    FPlugin->ResetSettingsToDefault();
    ConfigLoad();
    ApplyLocalization();
}

void TPlayCountOptionsFrame::NotifyModified()
{
    if (!FPlugin || !FPlugin->GetCore()) return;
    IAIMPServiceOptionsDialog* opt = NULL;
    if (SUCCEEDED(FPlugin->GetCore()->QueryInterface(IID_IAIMPServiceOptionsDialog, (void**)&opt)) && opt)
    {
        opt->FrameModified(this);
        opt->Release();
    }
}


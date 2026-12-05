/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PlayCountThemeH
#define PlayCountThemeH

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <string>
#include "PlayCountSettings.h"

struct TThemePalette
{
    bool IsDark;

    // GDI COLORREF values for standard controls / brushes
    COLORREF Bg;
    COLORREF BgAlt;
    COLORREF CtrlBg;
    COLORREF HeaderBg;
    COLORREF Border;
    COLORREF Text;
    COLORREF TextDim;
    COLORREF Accent;
    COLORREF HoverRow;
    COLORREF SelectBlend;

    // GDI+ ARGB colors
    Gdiplus::Color GpBg;
    Gdiplus::Color GpTitleBg;
    Gdiplus::Color GpCardBg;
    Gdiplus::Color GpCardBorder;
    Gdiplus::Color GpCardShadow;
    Gdiplus::Color GpHeaderBg;
    Gdiplus::Color GpHeaderText;
    Gdiplus::Color GpBorder;
    Gdiplus::Color GpText;
    Gdiplus::Color GpTextDim;
    Gdiplus::Color GpTabInactiveText;
    Gdiplus::Color GpTabHoverBg;
    Gdiplus::Color GpAccent;       // #8B0000
    Gdiplus::Color GpAccentLight;  // #B71C1C / #D32F2F
    Gdiplus::Color GpRowEven;
    Gdiplus::Color GpRowOdd;
    Gdiplus::Color GpRowHover;
    Gdiplus::Color GpRowSelected;  // 50% alpha #8B0000
    Gdiplus::Color GpProgressBg;
    Gdiplus::Color GpBtnBg;
    Gdiplus::Color GpBtnHover;
    Gdiplus::Color GpCloseHover;
};

inline TThemePalette GetThemePalette(int ThemeMode)
{
    TThemePalette p = {};
    if (ThemeMode == THEME_LIGHT)
    {
        p.IsDark = false;
        p.Bg          = RGB(0xF5, 0xF6, 0xF8);
        p.BgAlt       = RGB(0xEE, 0xF0, 0xF4);
        p.CtrlBg      = RGB(0xFF, 0xFF, 0xFF);
        p.HeaderBg    = RGB(0xEB, 0xED, 0xF0);
        p.Border      = RGB(0xD0, 0xD4, 0xDC);
        p.Text        = RGB(0x1E, 0x1E, 0x22);
        p.TextDim     = RGB(0x66, 0x6A, 0x73);
        p.Accent      = RGB(0x8B, 0x00, 0x00);
        p.HoverRow    = RGB(0xE4, 0xE7, 0xEC);
        p.SelectBlend = RGB(0xC5, 0x7B, 0x7D);

        p.GpBg              = Gdiplus::Color(255, 0xF5, 0xF6, 0xF8);
        p.GpTitleBg         = Gdiplus::Color(255, 0xEB, 0xED, 0xF0);
        p.GpCardBg          = Gdiplus::Color(255, 0xFF, 0xFF, 0xFF);
        p.GpCardBorder      = Gdiplus::Color(255, 0xDD, 0xE1, 0xE8);
        p.GpCardShadow      = Gdiplus::Color(22,  0x00, 0x00, 0x00);
        p.GpHeaderBg        = Gdiplus::Color(255, 0xEB, 0xED, 0xF0);
        p.GpHeaderText      = Gdiplus::Color(255, 0x3A, 0x3D, 0x45);
        p.GpBorder          = Gdiplus::Color(255, 0xD0, 0xD4, 0xDC);
        p.GpText            = Gdiplus::Color(255, 0x1E, 0x1E, 0x22);
        p.GpTextDim         = Gdiplus::Color(255, 0x66, 0x6A, 0x73);
        p.GpTabInactiveText = Gdiplus::Color(255, 0x55, 0x58, 0x60);
        p.GpTabHoverBg      = Gdiplus::Color(255, 0xE2, 0xE5, 0xEC);
        p.GpAccent          = Gdiplus::Color(255, 0x8B, 0x00, 0x00);
        p.GpAccentLight     = Gdiplus::Color(255, 0xC6, 0x28, 0x28);
        p.GpRowEven         = Gdiplus::Color(255, 0xFF, 0xFF, 0xFF);
        p.GpRowOdd          = Gdiplus::Color(255, 0xF4, 0xF5, 0xF8);
        p.GpRowHover        = Gdiplus::Color(255, 0xE4, 0xE7, 0xEC);
        p.GpRowSelected     = Gdiplus::Color(128, 0x8B, 0x00, 0x00);
        p.GpProgressBg      = Gdiplus::Color(255, 0xDC, 0xDF, 0xE6);
        p.GpBtnBg           = Gdiplus::Color(255, 0xE8, 0xEA, 0xEF);
        p.GpBtnHover        = Gdiplus::Color(255, 0xD8, 0xDC, 0xE4);
        p.GpCloseHover      = Gdiplus::Color(255, 0xC4, 0x2B, 0x1C);
    }
    else
    {
        p.IsDark = true;
        p.Bg          = RGB(0x1E, 0x1E, 0x1E);
        p.BgAlt       = RGB(0x25, 0x25, 0x26);
        p.CtrlBg      = RGB(0x2D, 0x2D, 0x30);
        p.HeaderBg    = RGB(0x25, 0x25, 0x26);
        p.Border      = RGB(0x3D, 0x3D, 0x42);
        p.Text        = RGB(0xE8, 0xE8, 0xE8);
        p.TextDim     = RGB(0xAA, 0xAA, 0xAA);
        p.Accent      = RGB(0x8B, 0x00, 0x00);
        p.HoverRow    = RGB(0x3A, 0x3A, 0x3A);
        p.SelectBlend = RGB(0x55, 0x0F, 0x0F);

        p.GpBg              = Gdiplus::Color(255, 0x1E, 0x1E, 0x1E);
        p.GpTitleBg         = Gdiplus::Color(255, 0x25, 0x25, 0x26);
        p.GpCardBg          = Gdiplus::Color(255, 0x25, 0x25, 0x26);
        p.GpCardBorder      = Gdiplus::Color(255, 0x38, 0x38, 0x3D);
        p.GpCardShadow      = Gdiplus::Color(70,  0x00, 0x00, 0x00);
        p.GpHeaderBg        = Gdiplus::Color(255, 0x25, 0x25, 0x26);
        p.GpHeaderText      = Gdiplus::Color(255, 0xCC, 0xCC, 0xCC);
        p.GpBorder          = Gdiplus::Color(255, 0x3D, 0x3D, 0x42);
        p.GpText            = Gdiplus::Color(255, 0xEE, 0xEE, 0xEE);
        p.GpTextDim         = Gdiplus::Color(255, 0x9E, 0x9E, 0xA4);
        p.GpTabInactiveText = Gdiplus::Color(255, 0xAA, 0xAA, 0xAA);
        p.GpTabHoverBg      = Gdiplus::Color(255, 0x30, 0x30, 0x34);
        p.GpAccent          = Gdiplus::Color(255, 0x8B, 0x00, 0x00);
        p.GpAccentLight     = Gdiplus::Color(255, 0xD3, 0x2F, 0x2F);
        p.GpRowEven         = Gdiplus::Color(255, 0x1E, 0x1E, 0x1E);
        p.GpRowOdd          = Gdiplus::Color(255, 0x25, 0x25, 0x26);
        p.GpRowHover        = Gdiplus::Color(255, 0x3A, 0x3A, 0x3A);
        p.GpRowSelected     = Gdiplus::Color(128, 0x8B, 0x00, 0x00);
        p.GpProgressBg      = Gdiplus::Color(255, 0x33, 0x33, 0x38);
        p.GpBtnBg           = Gdiplus::Color(255, 0x2D, 0x2D, 0x30);
        p.GpBtnHover        = Gdiplus::Color(255, 0x3A, 0x3A, 0x3F);
        p.GpCloseHover      = Gdiplus::Color(255, 0xC4, 0x2B, 0x1C);
    }
    return p;
}

inline void AddRoundedRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius)
{
    path.Reset();
    float d = radius * 2.0f;
    if (d > r.Width)  d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.5f)
    {
        path.AddRectangle(r);
        return;
    }
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

inline Gdiplus::Color AlphaBlendColor(const Gdiplus::Color& bg, const Gdiplus::Color& fg)
{
    float a = (float)fg.GetA() / 255.0f;
    BYTE r = (BYTE)(bg.GetR() * (1.0f - a) + fg.GetR() * a);
    BYTE g = (BYTE)(bg.GetG() * (1.0f - a) + fg.GetG() * a);
    BYTE b = (BYTE)(bg.GetB() * (1.0f - a) + fg.GetB() * a);
    return Gdiplus::Color(255, r, g, b);
}

inline void DrawPluginIcon16(Gdiplus::Graphics& g, float x, float y)
{
    Gdiplus::GraphicsPath bgPath;
    AddRoundedRectPath(bgPath, Gdiplus::RectF(x, y, 16.0f, 16.0f), 4.0f);
    Gdiplus::SolidBrush bgBr(Gdiplus::Color(255, 0x8B, 0x00, 0x00));
    g.FillPath(&bgBr, &bgPath);

    Gdiplus::Pen rim(Gdiplus::Color(120, 0xFF, 0x7A, 0x7A), 1.0f);
    g.DrawPath(&rim, &bgPath);

    // Mini equalizer / play glyph inside 16x16 icon
    Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 0xFF, 0xFF, 0xFF));
    g.FillRectangle(&whiteBr, x + 3.5f, y + 8.5f, 2.0f, 4.0f);
    g.FillRectangle(&whiteBr, x + 7.0f, y + 4.5f, 2.0f, 8.0f);
    g.FillRectangle(&whiteBr, x + 10.5f, y + 6.5f, 2.0f, 6.0f);
}

inline std::wstring DetectAudioFormatTag(const std::wstring& URI)
{
    if (URI.empty()) return L"TRK";
    if (_wcsnicmp(URI.c_str(), L"radio://", 8) == 0 ||
        _wcsnicmp(URI.c_str(), L"http://", 7) == 0 ||
        _wcsnicmp(URI.c_str(), L"https://", 8) == 0)
        return L"NET";

    size_t dot = URI.rfind(L'.');
    size_t slash = URI.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash))
        return L"AUD";

    std::wstring ext = URI.substr(dot + 1);
    if (ext.size() > 5)
    {
        size_t q = ext.find_first_of(L":?#|");
        if (q != std::wstring::npos) ext.resize(q);
    }
    for (size_t i = 0; i < ext.size(); i++)
        ext[i] = (wchar_t)towupper(ext[i]);

    if (ext == L"FLAC") return L"FLAC";
    if (ext == L"ALAC") return L"ALAC";
    if (ext == L"OPUS") return L"OPUS";
    if (ext == L"WAVE") return L"WAV";
    if (ext.size() > 4) ext.resize(4);
    return ext.empty() ? L"AUD" : ext;
}

inline Gdiplus::Color GetFormatBadgeColor(const std::wstring& tag)
{
    if (tag == L"FLAC" || tag == L"ALAC" || tag == L"APE" || tag == L"WV")
        return Gdiplus::Color(255, 0x1E, 0x6F, 0x9F); // Lossless blue
    if (tag == L"WAV" || tag == L"AIFF" || tag == L"DSD")
        return Gdiplus::Color(255, 0x2E, 0x7D, 0x5B); // PCM green
    if (tag == L"MP3")
        return Gdiplus::Color(255, 0x8B, 0x00, 0x00); // Classic LaRCorp dark red
    if (tag == L"OGG" || tag == L"OPUS")
        return Gdiplus::Color(255, 0x8E, 0x44, 0xAD); // Vorbis/Opus purple
    if (tag == L"M4A" || tag == L"AAC" || tag == L"MP4")
        return Gdiplus::Color(255, 0xB8, 0x64, 0x14); // AAC amber
    if (tag == L"NET")
        return Gdiplus::Color(255, 0x00, 0x7A, 0x78); // Radio teal
    return Gdiplus::Color(255, 0x52, 0x56, 0x5E);     // Neutral slate
}

#endif

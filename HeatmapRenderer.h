/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HeatmapRendererH
#define HeatmapRendererH

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include "PlayCountDatabase.h"

class HeatmapRenderer
{
public:
    HeatmapRenderer();

    void SetRussian(bool IsRussian);
    void SetDarkTheme(bool IsDark);
    void SetHover(int WeekCol, int DayRow);

    int GetHoverWeek() const { return FHoverWeek; }
    int GetHoverDay() const { return FHoverDay; }

    void Draw(Gdiplus::Graphics& graphics, const RECT& rect, const TActivityCalendar& data);
    bool HitTest(const RECT& rect, POINT pt, const TActivityCalendar& data, int& OutWeek, int& OutDay) const;

private:
    struct LayoutMetrics
    {
        Gdiplus::RectF CardRect;
        float GridLeft;
        float GridTop;
        float CellSize;
        float CellGap;
        bool  Valid;
    };

    LayoutMetrics ComputeLayout(const RECT& rect) const;
    static void AddRoundedRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius);
    Gdiplus::Color GetIntensityColor(int count, int maxCount) const;

private:
    bool FIsRussian;
    bool FIsDark;
    int  FHoverWeek;
    int  FHoverDay;
};

#endif

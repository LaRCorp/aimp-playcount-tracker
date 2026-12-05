/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "HeatmapRenderer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#ifdef _MSC_VER
#pragma comment(lib, "gdiplus.lib")
#endif

static const wchar_t* const DAYS_RU[7] = { L"Пн", L"Вт", L"Ср", L"Чт", L"Пт", L"Сб", L"Вс" };
static const wchar_t* const DAYS_EN[7] = { L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat", L"Sun" };

static const wchar_t* const MONTHS_SHORT_RU[12] = {
    L"Янв", L"Фев", L"Мар", L"Апр", L"Май", L"Июн",
    L"Июл", L"Авг", L"Сен", L"Окт", L"Ноя", L"Дек"
};
static const wchar_t* const MONTHS_SHORT_EN[12] = {
    L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun",
    L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"
};

static const wchar_t* const MONTHS_GEN_RU[12] = {
    L"января", L"февраля", L"марта", L"апреля", L"мая", L"июня",
    L"июля", L"августа", L"сентября", L"октября", L"ноября", L"декабря"
};

static std::wstring FormatPlaysRu(int n)
{
    wchar_t buf[64];
    int mod100 = n % 100;
    int mod10 = n % 10;
    const wchar_t* word = L"прослушиваний";
    if (mod100 < 11 || mod100 > 14)
    {
        if (mod10 == 1) word = L"прослушивание";
        else if (mod10 >= 2 && mod10 <= 4) word = L"прослушивания";
    }
    swprintf(buf, 64, L"%d %s", n, word);
    return buf;
}

static std::wstring FormatPlaysEn(int n)
{
    wchar_t buf[64];
    swprintf(buf, 64, L"%d %s", n, (n == 1) ? L"play" : L"plays");
    return buf;
}

HeatmapRenderer::HeatmapRenderer()
    : FIsRussian(false)
    , FIsDark(true)
    , FHoverWeek(-1)
    , FHoverDay(-1)
{
}

void HeatmapRenderer::SetRussian(bool IsRussian)
{
    FIsRussian = IsRussian;
}

void HeatmapRenderer::SetDarkTheme(bool IsDark)
{
    FIsDark = IsDark;
}

void HeatmapRenderer::SetHover(int WeekCol, int DayRow)
{
    FHoverWeek = WeekCol;
    FHoverDay = DayRow;
}

void HeatmapRenderer::AddRoundedRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& r, float radius)
{
    float d = radius * 2.0f;
    if (d > r.Width)  d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.5f)
    {
        path.AddRectangle(r);
        return;
    }

    path.Reset();
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

Gdiplus::Color HeatmapRenderer::GetIntensityColor(int count, int maxCount) const
{
    if (count <= 0)
        return FIsDark ? Gdiplus::Color(255, 0x2D, 0x2D, 0x2D)
                       : Gdiplus::Color(255, 0xEB, 0xED, 0xF0);

    if (maxCount <= 1)
        return FIsDark ? Gdiplus::Color(255, 0xD3, 0x2F, 0x2F)
                       : Gdiplus::Color(255, 0x8B, 0x00, 0x00);

    double ratio = (double)count / (double)maxCount;
    if (FIsDark)
    {
        if (ratio <= 0.25) return Gdiplus::Color(255, 0x4A, 0x1A, 0x1A);
        if (ratio <= 0.50) return Gdiplus::Color(255, 0x6E, 0x12, 0x12);
        if (ratio <= 0.75) return Gdiplus::Color(255, 0x8B, 0x00, 0x00);
        return Gdiplus::Color(255, 0xD3, 0x2F, 0x2F);
    }
    else
    {
        if (ratio <= 0.25) return Gdiplus::Color(255, 0xF5, 0xC6, 0xC6);
        if (ratio <= 0.50) return Gdiplus::Color(255, 0xE5, 0x73, 0x73);
        if (ratio <= 0.75) return Gdiplus::Color(255, 0xC6, 0x28, 0x28);
        return Gdiplus::Color(255, 0x8B, 0x00, 0x00);
    }
}

HeatmapRenderer::LayoutMetrics HeatmapRenderer::ComputeLayout(const RECT& rect) const
{
    LayoutMetrics m = {};
    float w = (float)(rect.right - rect.left);
    float h = (float)(rect.bottom - rect.top);
    if (w < 160.0f || h < 120.0f)
    {
        m.Valid = false;
        return m;
    }

    const float padX = 4.0f;
    const float padY = 4.0f;
    m.CardRect = Gdiplus::RectF((float)rect.left + padX, (float)rect.top + padY, w - padX * 2.0f, h - padY * 2.0f);

    const float innerLeft = m.CardRect.X + 16.0f;
    const float innerRight = m.CardRect.GetRight() - 16.0f;
    const float innerTop = m.CardRect.Y + 66.0f; // Header + subtitle space
    const float innerBottom = m.CardRect.GetBottom() - 20.0f;

    const float dayLabelW = 34.0f;
    const float monthHeaderH = 24.0f;

    float availW = (innerRight - innerLeft) - dayLabelW;
    float availH = (innerBottom - innerTop) - monthHeaderH;
    if (availW < 120.0f || availH < 40.0f)
    {
        m.Valid = false;
        return m;
    }

    const int cols = TActivityCalendar::NUM_WEEKS;
    m.CellGap = (availW > 650.0f) ? 3.0f : 2.0f;
    float cellW = (availW - (float)(cols - 1) * m.CellGap) / (float)cols;
    float cellH = (availH - 6.0f * m.CellGap) / 7.0f;
    m.CellSize = std::floor((std::min)(cellW, cellH));
    if (m.CellSize < 7.0f) m.CellSize = 7.0f;
    if (m.CellSize > 28.0f) m.CellSize = 28.0f;

    float gridW = (float)cols * m.CellSize + (float)(cols - 1) * m.CellGap;
    float gridH = 7.0f * m.CellSize + 6.0f * m.CellGap;

    float totalBlockW = dayLabelW + gridW;
    float totalBlockH = monthHeaderH + gridH;
    float startX = innerLeft + (std::max)(0.0f, ((innerRight - innerLeft) - totalBlockW) * 0.5f);
    float startY = innerTop + (std::max)(0.0f, ((innerBottom - innerTop) - totalBlockH) * 0.5f);

    m.GridLeft = startX + dayLabelW;
    m.GridTop = startY + monthHeaderH;
    m.Valid = true;
    return m;
}

bool HeatmapRenderer::HitTest(const RECT& rect, POINT pt, const TActivityCalendar& data, int& OutWeek, int& OutDay) const
{
    OutWeek = -1;
    OutDay = -1;

    LayoutMetrics m = ComputeLayout(rect);
    if (!m.Valid)
        return false;

    float fx = (float)pt.x;
    float fy = (float)pt.y;
    float step = m.CellSize + m.CellGap;

    float relX = fx - m.GridLeft;
    float relY = fy - m.GridTop;
    if (relX < 0.0f || relY < 0.0f)
        return false;

    int col = (int)(relX / step);
    int row = (int)(relY / step);
    if (col < 0 || col >= TActivityCalendar::NUM_WEEKS || row < 0 || row >= 7)
        return false;

    float inCellX = relX - (float)col * step;
    float inCellY = relY - (float)row * step;
    if (inCellX <= m.CellSize && inCellY <= m.CellSize && data.Cells[col][row].InRange)
    {
        OutWeek = col;
        OutDay = row;
        return true;
    }
    return false;
}

void HeatmapRenderer::Draw(Gdiplus::Graphics& graphics, const RECT& rect, const TActivityCalendar& data)
{
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    graphics.Clear(FIsDark ? Gdiplus::Color(255, 0x1E, 0x1E, 0x1E) : Gdiplus::Color(255, 0xF5, 0xF6, 0xF8));

    LayoutMetrics m = ComputeLayout(rect);
    if (!m.Valid)
        return;

    // Card surface + border
    Gdiplus::GraphicsPath cardPath;
    AddRoundedRectPath(cardPath, m.CardRect, 8.0f);
    Gdiplus::SolidBrush cardBrush(FIsDark ? Gdiplus::Color(255, 0x25, 0x25, 0x26) : Gdiplus::Color(255, 0xFF, 0xFF, 0xFF));
    Gdiplus::Pen cardBorder(FIsDark ? Gdiplus::Color(255, 0x38, 0x38, 0x3C) : Gdiplus::Color(255, 0xDD, 0xE1, 0xE8), 1.0f);
    graphics.FillPath(&cardBrush, &cardPath);
    graphics.DrawPath(&cardBorder, &cardPath);

    Gdiplus::FontFamily fontFam(L"Segoe UI");
    Gdiplus::Font titleFont(&fontFam, 13.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font subFont(&fontFam, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font axisFont(&fontFam, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font axisBoldFont(&fontFam, 11.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font tipTitleFont(&fontFam, 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font tipSubFont(&fontFam, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush textBrush(FIsDark ? Gdiplus::Color(255, 0xE6, 0xE6, 0xE6) : Gdiplus::Color(255, 0x1E, 0x1E, 0x22));
    Gdiplus::SolidBrush dimBrush(FIsDark ? Gdiplus::Color(255, 0x98, 0x98, 0x9E) : Gdiplus::Color(255, 0x66, 0x6A, 0x73));
    Gdiplus::SolidBrush accentTextBrush(FIsDark ? Gdiplus::Color(255, 0xF2, 0x8B, 0x82) : Gdiplus::Color(255, 0x8B, 0x00, 0x00));

    // Title
    const wchar_t* titleStr = FIsRussian
        ? L"Календарь активности прослушиваний (53 недели)"
        : L"Listening Activity Calendar (53 Weeks)";
    graphics.DrawString(titleStr, -1, &titleFont,
        Gdiplus::PointF(m.CardRect.X + 18.0f, m.CardRect.Y + 14.0f), &textBrush);

    // Subtitle with active days & peak date
    wchar_t subBuf[256];
    if (data.TotalPlays > 0 && data.PeakWeek >= 0 && data.PeakDay >= 0)
    {
        const THeatmapDayCell& pk = data.Cells[data.PeakWeek][data.PeakDay];
        const wchar_t* pkMon = (pk.Month >= 1 && pk.Month <= 12)
            ? (FIsRussian ? MONTHS_SHORT_RU[pk.Month - 1] : MONTHS_SHORT_EN[pk.Month - 1])
            : L"";
        if (FIsRussian)
        {
            swprintf(subBuf, 256, L"За 53 нед.: %d просл.   •   Активных дней: %d   •   Макс. за день: %d %s %04d (%d)",
                data.TotalPlays, data.ActiveDays, pk.Day, pkMon, pk.Year, data.MaxDayPlays);
        }
        else
        {
            swprintf(subBuf, 256, L"53-week plays: %d   •   Active days: %d   •   Best day: %d %s %04d (%d)",
                data.TotalPlays, data.ActiveDays, pk.Day, pkMon, pk.Year, data.MaxDayPlays);
        }
    }
    else
    {
        swprintf(subBuf, 256, L"%s", FIsRussian
            ? L"Нет прослушиваний за последние 53 недели для выбранного фильтра"
            : L"No plays in the last 53 weeks for the selected filter");
    }
    graphics.DrawString(subBuf, -1, &subFont,
        Gdiplus::PointF(m.CardRect.X + 18.0f, m.CardRect.Y + 34.0f), &dimBrush);

    // Intensity legend (top right inside card)
    {
        const Gdiplus::Color legendColsDark[5] = {
            Gdiplus::Color(255, 0x2D, 0x2D, 0x2D),
            Gdiplus::Color(255, 0x4A, 0x1A, 0x1A),
            Gdiplus::Color(255, 0x6E, 0x12, 0x12),
            Gdiplus::Color(255, 0x8B, 0x00, 0x00),
            Gdiplus::Color(255, 0xD3, 0x2F, 0x2F)
        };
        const Gdiplus::Color legendColsLight[5] = {
            Gdiplus::Color(255, 0xEB, 0xED, 0xF0),
            Gdiplus::Color(255, 0xF5, 0xC6, 0xC6),
            Gdiplus::Color(255, 0xE5, 0x73, 0x73),
            Gdiplus::Color(255, 0xC6, 0x28, 0x28),
            Gdiplus::Color(255, 0x8B, 0x00, 0x00)
        };
        const Gdiplus::Color* legendCols = FIsDark ? legendColsDark : legendColsLight;
        const wchar_t* lessStr = FIsRussian ? L"Меньше" : L"Less";
        const wchar_t* moreStr = FIsRussian ? L"Больше" : L"More";

        float sq = 12.0f;
        float gap = 3.0f;
        float legY = m.CardRect.Y + 16.0f;
        float rightX = m.CardRect.GetRight() - 18.0f;

        Gdiplus::StringFormat sfRight;
        sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
        sfRight.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        Gdiplus::RectF moreRc(rightX - 54.0f, legY - 2.0f, 54.0f, sq + 4.0f);
        graphics.DrawString(moreStr, -1, &axisFont, moreRc, &sfRight, &dimBrush);

        float boxesRight = rightX - (FIsRussian ? 52.0f : 38.0f);
        float boxesLeft = boxesRight - (5.0f * sq + 4.0f * gap);

        Gdiplus::Pen legBorder(FIsDark ? Gdiplus::Color(255, 0x44, 0x44, 0x48) : Gdiplus::Color(255, 0xD0, 0xD4, 0xDC), 1.0f);
        for (int i = 0; i < 5; i++)
        {
            Gdiplus::RectF br(boxesLeft + i * (sq + gap), legY, sq, sq);
            Gdiplus::GraphicsPath bp;
            AddRoundedRectPath(bp, br, 2.5f);
            Gdiplus::SolidBrush bb(legendCols[i]);
            graphics.FillPath(&bb, &bp);
            graphics.DrawPath(&legBorder, &bp);
        }

        Gdiplus::RectF lessRc(boxesLeft - 62.0f, legY - 2.0f, 56.0f, sq + 4.0f);
        graphics.DrawString(lessStr, -1, &axisFont, lessRc, &sfRight, &dimBrush);
    }

    float step = m.CellSize + m.CellGap;
    int hoveredMonth = -1;
    int hoveredYear = -1;
    if (FHoverWeek >= 0 && FHoverWeek < TActivityCalendar::NUM_WEEKS && FHoverDay >= 0 && FHoverDay < 7)
    {
        hoveredMonth = data.Cells[FHoverWeek][FHoverDay].Month;
        hoveredYear = data.Cells[FHoverWeek][FHoverDay].Year;
    }

    // Top Month labels + subtle column ticks where each new month begins
    Gdiplus::Pen monthTickPen(FIsDark ? Gdiplus::Color(255, 0x44, 0x44, 0x4A) : Gdiplus::Color(255, 0xD0, 0xD4, 0xDC), 1.0f);
    float lastMonthLabelRight = -1000.0f;
    for (int w = 0; w < TActivityCalendar::NUM_WEEKS; w++)
    {
        int monthStart = 0;
        int yearStart = 0;
        bool hasFirstOfMonth = false;
        for (int d = 0; d < 7; d++)
        {
            const THeatmapDayCell& c = data.Cells[w][d];
            if (c.InRange && c.Day == 1)
            {
                monthStart = c.Month;
                yearStart = c.Year;
                hasFirstOfMonth = true;
                break;
            }
        }
        if (w == 0 && !hasFirstOfMonth && data.Cells[0][0].InRange)
        {
            monthStart = data.Cells[0][0].Month;
            yearStart = data.Cells[0][0].Year;
            hasFirstOfMonth = true;
        }

        if (hasFirstOfMonth && monthStart >= 1 && monthStart <= 12)
        {
            float colX = m.GridLeft + (float)w * step;
            if (w > 0)
                graphics.DrawLine(&monthTickPen, colX - m.CellGap * 0.5f, m.GridTop - 18.0f, colX - m.CellGap * 0.5f, m.GridTop - 4.0f);

            // Avoid cramped label on column 0 if the very next month starts <= 2 weeks later
            bool skipCrowdedFirst = false;
            if (w == 0)
            {
                for (int nw = 1; nw <= 2; nw++)
                {
                    for (int nd = 0; nd < 7; nd++)
                    {
                        if (data.Cells[nw][nd].InRange && data.Cells[nw][nd].Day == 1)
                            skipCrowdedFirst = true;
                    }
                }
            }

            if (!skipCrowdedFirst && colX >= lastMonthLabelRight)
            {
                const wchar_t* mStr = FIsRussian ? MONTHS_SHORT_RU[monthStart - 1] : MONTHS_SHORT_EN[monthStart - 1];
                wchar_t labelBuf[24];
                if (monthStart == 1 || w == 0)
                    swprintf(labelBuf, 24, L"%s '%02d", mStr, yearStart % 100);
                else
                    swprintf(labelBuf, 24, L"%s", mStr);

                bool isHoverMonth = (monthStart == hoveredMonth && yearStart == hoveredYear);
                graphics.DrawString(labelBuf, -1, isHoverMonth ? &axisBoldFont : &axisFont,
                    Gdiplus::PointF(colX, m.GridTop - 20.0f),
                    isHoverMonth ? &textBrush : &dimBrush);
                lastMonthLabelRight = colX + ((monthStart == 1 || w == 0) ? 46.0f : 30.0f);
            }
        }
    }

    // Left Weekday labels (Mon..Sun)
    Gdiplus::StringFormat sfDay;
    sfDay.SetAlignment(Gdiplus::StringAlignmentFar);
    sfDay.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    for (int d = 0; d < 7; d++)
    {
        bool isHoverDay = (d == FHoverDay);
        const wchar_t* dlabel = FIsRussian ? DAYS_RU[d] : DAYS_EN[d];
        Gdiplus::RectF dr(m.GridLeft - 36.0f, m.GridTop + d * step, 28.0f, m.CellSize);
        graphics.DrawString(dlabel, -1, isHoverDay ? &axisBoldFont : &axisFont,
            dr, &sfDay, isHoverDay ? &textBrush : &dimBrush);
    }

    // Calendar cells (53 weeks x 7 days)
    float cornerRadius = (m.CellSize >= 16.0f) ? 3.0f : 2.0f;
    Gdiplus::Pen subtlePen(FIsDark ? Gdiplus::Color(255, 0x3A, 0x3A, 0x3F) : Gdiplus::Color(255, 0xDC, 0xDF, 0xE6), 1.0f);
    Gdiplus::Pen todayPen(FIsDark ? Gdiplus::Color(255, 0x90, 0x90, 0x9A) : Gdiplus::Color(255, 0x55, 0x55, 0x60), 1.3f);
    Gdiplus::Pen hoverPen(FIsDark ? Gdiplus::Color(255, 0xFF, 0xFF, 0xFF) : Gdiplus::Color(255, 0x1E, 0x1E, 0x22), 1.8f);
    Gdiplus::GraphicsPath cellPath;

    for (int w = 0; w < TActivityCalendar::NUM_WEEKS; w++)
    {
        for (int d = 0; d < 7; d++)
        {
            const THeatmapDayCell& cell = data.Cells[w][d];
            if (!cell.InRange)
                continue;

            Gdiplus::RectF cr(m.GridLeft + w * step, m.GridTop + d * step, m.CellSize, m.CellSize);
            AddRoundedRectPath(cellPath, cr, cornerRadius);

            Gdiplus::SolidBrush cellBrush(GetIntensityColor(cell.Count, data.MaxDayPlays));
            graphics.FillPath(&cellBrush, &cellPath);

            if (w == FHoverWeek && d == FHoverDay)
                graphics.DrawPath(&hoverPen, &cellPath);
            else if (cell.IsToday)
                graphics.DrawPath(&todayPen, &cellPath);
            else if (cell.Count == 0)
                graphics.DrawPath(&subtlePen, &cellPath);
        }
    }

    // Custom dark GDI+ Tooltip when hovering a valid day cell
    if (FHoverWeek >= 0 && FHoverWeek < TActivityCalendar::NUM_WEEKS && FHoverDay >= 0 && FHoverDay < 7)
    {
        const THeatmapDayCell& cell = data.Cells[FHoverWeek][FHoverDay];
        if (cell.InRange && cell.Month >= 1 && cell.Month <= 12)
        {
            const wchar_t* dayName = FIsRussian ? DAYS_RU[FHoverDay] : DAYS_EN[FHoverDay];
            const wchar_t* monthName = FIsRussian ? MONTHS_GEN_RU[cell.Month - 1] : MONTHS_SHORT_EN[cell.Month - 1];

            wchar_t line1[96];
            if (FIsRussian)
            {
                swprintf(line1, 96, L"%s, %d %s %04d%s", dayName, cell.Day, monthName, cell.Year,
                    cell.IsToday ? L" (сегодня)" : L"");
            }
            else
            {
                swprintf(line1, 96, L"%s, %d %s %04d%s", dayName, cell.Day, monthName, cell.Year,
                    cell.IsToday ? L" (today)" : L"");
            }

            std::wstring line2 = (cell.Count > 0)
                ? (FIsRussian ? FormatPlaysRu(cell.Count) : FormatPlaysEn(cell.Count))
                : (FIsRussian ? L"Нет прослушиваний" : L"No plays");

            const wchar_t* line3 = (cell.Count > 0)
                ? (FIsRussian ? L"Клик — показать треки" : L"Click to view tracks")
                : NULL;

            float tipW = cell.IsToday ? 210.0f : 186.0f;
            float tipH = line3 ? 58.0f : 44.0f;

            float cellX = m.GridLeft + FHoverWeek * step;
            float cellY = m.GridTop + FHoverDay * step;

            float tipX = cellX + m.CellSize * 0.5f - tipW * 0.5f;
            float tipY = cellY - tipH - 8.0f;

            float boundL = (float)rect.left + 8.0f;
            float boundT = (float)rect.top + 8.0f;
            float boundR = (float)rect.right - 8.0f;
            float boundB = (float)rect.bottom - 8.0f;

            if (tipY < boundT)
                tipY = cellY + m.CellSize + 8.0f;
            if (tipY + tipH > boundB)
                tipY = boundB - tipH;
            if (tipX < boundL)
                tipX = boundL;
            if (tipX + tipW > boundR)
                tipX = boundR - tipW;

            Gdiplus::RectF tipRect(tipX, tipY, tipW, tipH);
            Gdiplus::RectF shadowRect(tipX + 2.0f, tipY + 3.0f, tipW, tipH);

            Gdiplus::GraphicsPath shadowPath;
            AddRoundedRectPath(shadowPath, shadowRect, 5.0f);
            Gdiplus::SolidBrush shadowBrush(Gdiplus::Color(115, 0, 0, 0));
            graphics.FillPath(&shadowBrush, &shadowPath);

            Gdiplus::GraphicsPath tipPath;
            AddRoundedRectPath(tipPath, tipRect, 5.0f);
            Gdiplus::SolidBrush tipBg(FIsDark ? Gdiplus::Color(245, 0x16, 0x16, 0x18) : Gdiplus::Color(248, 0xFF, 0xFF, 0xFF));
            Gdiplus::Pen tipBorder(FIsDark ? Gdiplus::Color(255, 0x58, 0x58, 0x60) : Gdiplus::Color(255, 0xC8, 0xCC, 0xD4), 1.0f);
            graphics.FillPath(&tipBg, &tipPath);
            graphics.DrawPath(&tipBorder, &tipPath);

            graphics.DrawString(line1, -1, &tipTitleFont, Gdiplus::PointF(tipX + 10.0f, tipY + 7.0f), &textBrush);
            graphics.DrawString(line2.c_str(), -1, &tipSubFont, Gdiplus::PointF(tipX + 10.0f, tipY + 24.0f),
                (cell.Count > 0) ? &textBrush : &dimBrush);
            if (line3)
                graphics.DrawString(line3, -1, &tipSubFont, Gdiplus::PointF(tipX + 10.0f, tipY + 40.0f), &accentTextBrush);
        }
    }
}

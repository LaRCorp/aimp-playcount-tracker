/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PlayCountSettingsH
#define PlayCountSettingsH

#include <windows.h>

enum TCountRuleMode
{
    RULE_OR  = 0, // Count if listened >= MinSeconds OR >= MinPercent% of duration
    RULE_AND = 1  // Count if listened >= MinSeconds AND >= MinPercent% of duration
};

enum TLanguageMode
{
    LANG_AUTO = 0,
    LANG_EN   = 1,
    LANG_RU   = 2
};

enum TThemeMode
{
    THEME_DARK  = 0,
    THEME_LIGHT = 1
};

struct TPluginSettings
{
    int  MinSeconds;          // Minimum seconds to count a play (default: 15)
    int  MinPercent;          // Minimum percentage of duration to count (default: 50)
    int  RuleMode;            // TCountRuleMode (default: RULE_OR)
    bool CountPartialTime;    // Accumulate listen time even if skipped before threshold
    bool TrackSkips;          // Count skips (listened >= 3s, stopped before play threshold)
    bool CountRepeats;        // Count consecutive replays of the same track
    bool TrackRadio;          // Track internet radio subtracks
    bool AutoSaveAfterPlay;   // Atomic save immediately after counting a play
    bool ShowMilestoneToast;  // Show AIMP notification on milestone play counts
    bool WriteFileTags;       // Legacy: write back ML props via TagEditor (off by default)
    int  LanguageMode;        // TLanguageMode (default: LANG_AUTO)
    bool MatchMovedBySignature; // Auto-match moved/renamed tracks by signature (tags/filename+duration)
    int  ThemeMode;           // TThemeMode (default: THEME_DARK)

    TPluginSettings()
        : MinSeconds(15)
        , MinPercent(50)
        , RuleMode(RULE_OR)
        , CountPartialTime(true)
        , TrackSkips(true)
        , CountRepeats(true)
        , TrackRadio(false)
        , AutoSaveAfterPlay(true)
        , ShowMilestoneToast(true)
        , WriteFileTags(false)
        , LanguageMode(LANG_AUTO)
        , MatchMovedBySignature(true)
        , ThemeMode(THEME_DARK)
    {
    }

    void Clamp()
    {
        if (MinSeconds < 1) MinSeconds = 1;
        if (MinSeconds > 3600) MinSeconds = 3600;
        if (MinPercent < 0) MinPercent = 0;
        if (MinPercent > 100) MinPercent = 100;
        if (RuleMode != RULE_OR && RuleMode != RULE_AND) RuleMode = RULE_OR;
        if (LanguageMode < LANG_AUTO || LanguageMode > LANG_RU) LanguageMode = LANG_AUTO;
        if (ThemeMode != THEME_DARK && ThemeMode != THEME_LIGHT) ThemeMode = THEME_DARK;
    }
};

#endif


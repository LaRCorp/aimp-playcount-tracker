/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PlayCountDatabaseH
#define PlayCountDatabaseH

#include <windows.h>
#include <array>
#include <vector>
#include <string>
#include <unordered_map>

struct TPlayEntry
{
    std::wstring URI;           // Normalized lowercase URI (key)
    std::wstring DisplayURI;    // Original-case URI for display / playback
    std::wstring Artist;
    std::wstring Title;
    std::wstring Album;
    std::wstring Genre;
    double Duration;            // Track duration in seconds (0 if unknown)
    int    Count;               // Completed play count
    int    SkipCount;           // Skip count (stopped before play threshold)
    double TotalPlayTime;       // Total listened time in seconds
    double FirstPlayDate;       // OLE Automation DATE
    double LastPlayDate;        // OLE Automation DATE

    TPlayEntry()
        : Duration(0.0)
        , Count(0)
        , SkipCount(0)
        , TotalPlayTime(0.0)
        , FirstPlayDate(0.0)
        , LastPlayDate(0.0)
    {
    }
};

struct TPlayHistoryEvent
{
    double Timestamp;           // OLE Automation DATE
    std::wstring URI;           // Normalized URI
    double ListenedSeconds;
    int    EventType;           // 0 = Play, 1 = Skip

    TPlayHistoryEvent()
        : Timestamp(0.0)
        , ListenedSeconds(0.0)
        , EventType(0)
    {
    }
};

struct ArtistStat
{
    std::wstring Name;
    int    TrackCount;
    int    PlayCount;
    double TotalPlayTime;
    double LastPlayDate;

    ArtistStat()
        : TrackCount(0)
        , PlayCount(0)
        , TotalPlayTime(0.0)
        , LastPlayDate(0.0)
    {
    }
};

struct AlbumStat
{
    std::wstring Artist;
    std::wstring Album;
    int    TrackCount;
    int    PlayCount;
    double TotalPlayTime;
    double LastPlayDate;

    AlbumStat()
        : TrackCount(0)
        , PlayCount(0)
        , TotalPlayTime(0.0)
        , LastPlayDate(0.0)
    {
    }
};

struct TSummaryStats
{
    int    ActiveTrackCount;    // Entries with Count > 0
    int    TotalEntries;        // All entries in DB
    int    TotalPlays;
    int    TotalSkips;
    double TotalPlayTime;
    int    PlaysToday;
    int    Plays7Days;
    int    Plays30Days;
    double TimeToday;
    double Time7Days;
    double Time30Days;
    double AvgTrackDurationSec;
    std::wstring FavoriteArtist;
    int    FavoriteArtistPlays;

    TSummaryStats()
        : ActiveTrackCount(0)
        , TotalEntries(0)
        , TotalPlays(0)
        , TotalSkips(0)
        , TotalPlayTime(0.0)
        , PlaysToday(0)
        , Plays7Days(0)
        , Plays30Days(0)
        , TimeToday(0.0)
        , Time7Days(0.0)
        , Time30Days(0.0)
        , AvgTrackDurationSec(0.0)
        , FavoriteArtistPlays(0)
    {
    }
};

enum TSmartPlaylistMode
{
    SMART_FORGOTTEN_HITS = 0, // Count > 10 and not played in > 30 days
    SMART_TOP_MONTH      = 1, // Most plays in last 30 days
    SMART_NEW_ADDITIONS  = 2  // First played in last 7 days
};

struct TRelinkReport
{
    int MissingCount;
    int MergedDuplicates;
    int RelinkedFromFolder;

    TRelinkReport()
        : MissingCount(0)
        , MergedDuplicates(0)
        , RelinkedFromFolder(0)
    {
    }
};

struct THeatmapDayCell
{
    int  Year;
    int  Month;      // 1..12
    int  Day;        // 1..31
    int  DayOfWeek;  // 0 = Mon .. 6 = Sun
    int  Count;
    bool InRange;    // false for future days after today in the last week column
    bool IsToday;

    THeatmapDayCell()
        : Year(0), Month(0), Day(0), DayOfWeek(0), Count(0), InRange(false), IsToday(false)
    {
    }
};

struct TActivityCalendar
{
    static const int NUM_WEEKS = 53;
    std::array<std::array<THeatmapDayCell, 7>, NUM_WEEKS> Cells; // [weekCol 0..52][monSunDay 0..6]
    int TotalPlays;
    int ActiveDays;
    int MaxDayPlays;
    int PeakWeek;
    int PeakDay;

    TActivityCalendar()
        : TotalPlays(0), ActiveDays(0), MaxDayPlays(0), PeakWeek(-1), PeakDay(-1)
    {
    }
};

class TPlayCountDatabase
{
public:
    TPlayCountDatabase();
    ~TPlayCountDatabase();

    // Shared URI & path helpers
    static std::wstring NormalizeURI(const wchar_t* URI);
    static std::wstring ExtractFileName(const std::wstring& URI);
    static std::wstring ExtractContainerPath(const std::wstring& URI);
    static bool IsRemoteOrVirtualScheme(const std::wstring& URI);
    static bool IsLocalFileMissing(const std::wstring& URI);

    // Canonical signature helpers
    static std::wstring CanonicalizeTag(const std::wstring& s);
    static std::wstring CanonicalizeFileName(const std::wstring& URI);
    static bool IsGenericFileName(const std::wstring& s);
    static bool DurationsMatch(double d1, double d2, double maxDiff = 2.5);
    static double ComputeListenPercent(const TPlayEntry& e);

    // Persistence (supports PLDB v1, PLD2 v2, PLD3 v3 + atomic write & .bak fallback)
    bool Load(const wchar_t* FilePath);
    bool Save(const wchar_t* FilePath);
    bool SaveIfDirty(const wchar_t* FilePath);
    bool CreateManualBackup(const wchar_t* FilePath, const wchar_t* BackupPath);
    bool IsDirty() const { return FDirty; }

    // Recording & reading
    int  GetCount(const wchar_t* URI);
    bool GetEntry(const wchar_t* URI, TPlayEntry& Out);
    void SetCount(const wchar_t* URI, int Count, double LastPlayDate);

    int  Increment(const wchar_t* URI, double LastPlayDate,
                   const wchar_t* Artist = NULL,
                   const wchar_t* Title = NULL,
                   const wchar_t* Album = NULL,
                   const wchar_t* Genre = NULL,
                   double Duration = 0.0,
                   const wchar_t* DisplayURI = NULL,
                   bool AddHistory = true,
                   double SessionSeconds = 0.0);

    void AddPlayTime(const wchar_t* URI, double Seconds,
                     const wchar_t* Artist = NULL,
                     const wchar_t* Title = NULL,
                     const wchar_t* Album = NULL,
                     const wchar_t* Genre = NULL,
                     double Duration = 0.0,
                     const wchar_t* DisplayURI = NULL,
                     bool UpdateLastHistory = false);

    void RecordSkip(const wchar_t* URI, double SkipDate, double ListenedSeconds,
                    const wchar_t* Artist = NULL,
                    const wchar_t* Title = NULL,
                    const wchar_t* Album = NULL,
                    const wchar_t* Genre = NULL,
                    double Duration = 0.0,
                    const wchar_t* DisplayURI = NULL);

    void UpdateMetadata(const wchar_t* URI,
                        const wchar_t* DisplayURI,
                        const wchar_t* Artist,
                        const wchar_t* Title,
                        const wchar_t* Album,
                        const wchar_t* Genre,
                        double Duration);

    bool DeleteEntry(const wchar_t* URI);

    // Music library merge (takes max(dbCount, mlCount))
    bool MergeLibraryTrack(const wchar_t* URI,
                           const wchar_t* Artist,
                           const wchar_t* Title,
                           const wchar_t* Album,
                           const wchar_t* Genre,
                           double Duration,
                           int MLPlayCount,
                           double MLLastPlayDate);

    // Maintenance & Signature Matching
    TRelinkReport RelinkMissingFiles(const wchar_t* ScanFolder = NULL);
    int  RemoveMissingFiles();
    int  ConsolidateDuplicates();
    int  ResolveTrackSignature(const wchar_t* URI, const wchar_t* DisplayURI,
                               const wchar_t* Artist, const wchar_t* Title,
                               const wchar_t* Album, const wchar_t* Genre,
                               double Duration);
    int  FindEntryBySignature(const wchar_t* URI, const wchar_t* Artist,
                              const wchar_t* Title, double Duration,
                              bool PreferMissing = true);
    bool RelinkEntry(int EntryIdx, const std::wstring& NewNormURI, const wchar_t* NewDisplayURI);
    void MergeAndRemoveEntry(int TargetIdx, int SourceIdx);
    void RemapHistory(const std::wstring& FromNormURI, const std::wstring& ToNormURI);

    // Exports
    bool ExportCSV(const wchar_t* FilePath);
    bool ExportJSON(const wchar_t* FilePath);
    bool ExportHTML(const wchar_t* FilePath, bool IsRussian, bool IsDarkTheme);

    // Smart playlists (returns playable URIs)
    void GetSmartPlaylistURIs(TSmartPlaylistMode Mode, std::vector<std::wstring>& OutURIs, int MaxTracks = 100);

    // Aggregates & queries
    int    GetTotalPlays();
    int    GetTrackCount();
    int    GetActiveTrackCount();
    double GetTotalPlayTime();
    void   ResetAll();
    void   CopyEntries(std::vector<TPlayEntry>& Out);
    void   CopyHistory(std::vector<TPlayHistoryEvent>& Out);
    void   GetPeriodEntries(int DaysBack, std::vector<TPlayEntry>& Out);
    void   GetSummaryStats(TSummaryStats& Out);
    void   GetTopTracks(int N, std::vector<TPlayEntry>& Out);
    void   GetTopArtists(int N, std::vector<ArtistStat>& Out, int DaysBack = 0);
    void   GetTopAlbums(int N, std::vector<AlbumStat>& Out, int DaysBack = 0);

    // 53-week x 7-day daily activity calendar (FACEIT/GitHub style) ending today
    void   GetActivityCalendar(int DaysBack, const wchar_t* SearchQuery, TActivityCalendar& Out);
    void   GetTracksForDate(int Year, int Month, int Day,
                            const wchar_t* SearchQuery,
                            std::vector<TPlayEntry>& Out);

private:
    int  FindEntry(const wchar_t* URI);
    int  FindEntryNormalized(const std::wstring& NormURI);
    int  EnsureEntry(const std::wstring& NormURI,
                     const wchar_t* DisplayURI,
                     const wchar_t* Artist,
                     const wchar_t* Title,
                     const wchar_t* Album,
                     const wchar_t* Genre,
                     double Duration);
    void RebuildIndex();
    void MergeIntoEntry(int TargetIdx, const TPlayEntry& Src);
    bool LoadFromFileInternal(const wchar_t* FilePath, unsigned int& OutSig);
    bool WriteToFileInternal(const wchar_t* FilePath);
    double ComputePeriodCutoff(int DaysBack) const;

private:
    std::vector<TPlayEntry> FEntries;
    std::vector<TPlayHistoryEvent> FHistory;
    std::unordered_map<std::wstring, size_t> FIndexMap;
    CRITICAL_SECTION FLock;
    bool FDirty;
    unsigned int FLoadedSig;
};

#endif

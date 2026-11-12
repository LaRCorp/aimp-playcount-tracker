/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "PlayCountDatabase.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <unordered_set>

//---------------------------------------------------------------------
// RAII lock & Win32 file helpers
//---------------------------------------------------------------------

class TDBLock
{
private:
    CRITICAL_SECTION* CS;
    TDBLock(const TDBLock&);
    TDBLock& operator=(const TDBLock&);
public:
    explicit TDBLock(CRITICAL_SECTION* cs) : CS(cs) { EnterCriticalSection(CS); }
    ~TDBLock() { LeaveCriticalSection(CS); }
};

class TScopedHandle
{
public:
    HANDLE Handle;
    explicit TScopedHandle(HANDLE h = INVALID_HANDLE_VALUE) : Handle(h) {}
    ~TScopedHandle() { if (Handle != INVALID_HANDLE_VALUE && Handle != NULL) CloseHandle(Handle); }
    bool IsValid() const { return Handle != INVALID_HANDLE_VALUE && Handle != NULL; }
private:
    TScopedHandle(const TScopedHandle&);
    TScopedHandle& operator=(const TScopedHandle&);
};

static bool ReadBytes(HANDLE h, void* buf, DWORD size)
{
    if (size == 0) return true;
    BYTE* ptr = (BYTE*)buf;
    DWORD remaining = size;
    while (remaining > 0)
    {
        DWORD read = 0;
        if (!ReadFile(h, ptr, remaining, &read, NULL) || read == 0)
            return false;
        ptr += read;
        remaining -= read;
    }
    return true;
}

static bool WriteBytes(HANDLE h, const void* buf, DWORD size)
{
    if (size == 0) return true;
    const BYTE* ptr = (const BYTE*)buf;
    DWORD remaining = size;
    while (remaining > 0)
    {
        DWORD written = 0;
        if (!WriteFile(h, ptr, remaining, &written, NULL) || written == 0)
            return false;
        ptr += written;
        remaining -= written;
    }
    return true;
}

static bool ReadWString16(HANDLE h, std::wstring& out)
{
    unsigned short len = 0;
    if (!ReadBytes(h, &len, sizeof(len)))
        return false;
    out.resize(len);
    if (len > 0)
    {
        if (!ReadBytes(h, &out[0], (DWORD)len * sizeof(wchar_t)))
            return false;
    }
    return true;
}

static bool ReadWString32(HANDLE h, std::wstring& out)
{
    unsigned int len = 0;
    if (!ReadBytes(h, &len, sizeof(len)))
        return false;
    if (len > 65536) // Sanity cap against corrupt files
        return false;
    out.resize(len);
    if (len > 0)
    {
        if (!ReadBytes(h, &out[0], (DWORD)len * sizeof(wchar_t)))
            return false;
    }
    return true;
}

static bool WriteWString32(HANDLE h, const std::wstring& s)
{
    unsigned int len = (unsigned int)s.size();
    if (len > 65536) len = 65536;
    if (!WriteBytes(h, &len, sizeof(len)))
        return false;
    if (len > 0)
    {
        if (!WriteBytes(h, s.c_str(), (DWORD)len * sizeof(wchar_t)))
            return false;
    }
    return true;
}

static std::wstring LowercaseUnicode(const std::wstring& s)
{
    if (s.empty()) return s;
    std::wstring res = s;
    CharLowerBuffW(&res[0], (DWORD)res.size());
    return res;
}

static std::wstring ExtractArtistFromPath(const std::wstring& URI)
{
    if (URI.empty()) return L"Unknown";
    std::wstring s = URI;
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] == L'/') s[i] = L'\\';

    while (!s.empty() && s.back() == L'\\')
        s.pop_back();

    size_t last = s.rfind(L'\\');
    if (last == std::wstring::npos)
        return L"Unknown";
    s.resize(last);

    while (!s.empty() && s.back() == L'\\')
        s.pop_back();

    last = s.rfind(L'\\');
    if (last == std::wstring::npos)
        return s.empty() ? L"Unknown" : s;

    return s.substr(last + 1);
}

static std::string WideToUtf8(const std::wstring& w)
{
    if (w.empty()) return std::string();
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    if (needed <= 0) return std::string();
    std::string out(needed, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &out[0], needed, NULL, NULL);
    return out;
}

static std::wstring FormatOleDateISO(double oleDate)
{
    if (oleDate <= 0.0) return L"";
    SYSTEMTIME st = {0};
    if (!VariantTimeToSystemTime(oleDate, &st))
        return L"";
    wchar_t buf[32];
    swprintf(buf, 32, L"%04d-%02d-%02d %02d:%02d:%02d",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

static std::wstring EscapeCSV(const std::wstring& s)
{
    bool needQuotes = false;
    for (size_t i = 0; i < s.size(); i++)
    {
        if (s[i] == L'"' || s[i] == L',' || s[i] == L';' || s[i] == L'\n' || s[i] == L'\r')
        {
            needQuotes = true;
            break;
        }
    }
    if (!needQuotes) return s;
    std::wstring out = L"\"";
    for (size_t i = 0; i < s.size(); i++)
    {
        if (s[i] == L'"') out += L"\"\"";
        else out.push_back(s[i]);
    }
    out.push_back(L'"');
    return out;
}

static std::string EscapeJSON(const std::string& s)
{
    std::string out;
    out.reserve(s.size() + 8);
    for (size_t i = 0; i < s.size(); i++)
    {
        unsigned char c = (unsigned char)s[i];
        switch (c)
        {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b";  break;
        case '\f': out += "\\f";  break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:
            if (c < 0x20)
            {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", (unsigned int)c);
                out += buf;
            }
            else
            {
                out.push_back((char)c);
            }
            break;
        }
    }
    return out;
}

//---------------------------------------------------------------------
// DB format signatures
//---------------------------------------------------------------------

#define DB_SIGNATURE_V1      0x42444C50 // "PLDB"
#define DB_SIGNATURE_V2      0x32444C50 // "PLD2"
#define DB_SIGNATURE_V3      0x33444C50 // "PLD3"
#define DB_HISTORY_SIG_V1    0x31484C50 // "PLH1"

//---------------------------------------------------------------------
// Static URI helpers
//---------------------------------------------------------------------

std::wstring TPlayCountDatabase::NormalizeURI(const wchar_t* URI)
{
    if (!URI || !URI[0]) return L"";
    std::wstring result(URI);
    for (size_t i = 0; i < result.size(); i++)
    {
        if (result[i] == L'/')
            result[i] = L'\\';
    }
    CharLowerBuffW(&result[0], (DWORD)result.size());
    return result;
}

std::wstring TPlayCountDatabase::ExtractFileName(const std::wstring& URI)
{
    if (URI.empty()) return L"";
    size_t p1 = URI.rfind(L'\\');
    size_t p2 = URI.rfind(L'/');
    size_t pos = std::wstring::npos;
    if (p1 != std::wstring::npos && p2 != std::wstring::npos)
        pos = (p1 > p2) ? p1 : p2;
    else if (p1 != std::wstring::npos)
        pos = p1;
    else
        pos = p2;

    std::wstring name = (pos == std::wstring::npos) ? URI : URI.substr(pos + 1);
    // Strip CUE/archive track suffix like ":01" if present
    size_t colon = name.rfind(L':');
    if (colon != std::wstring::npos && colon > 0)
    {
        bool allDigits = true;
        for (size_t i = colon + 1; i < name.size(); i++)
        {
            if (name[i] < L'0' || name[i] > L'9') { allDigits = false; break; }
        }
        if (allDigits && colon + 1 < name.size())
            name.resize(colon);
    }
    return name;
}

bool TPlayCountDatabase::IsRemoteOrVirtualScheme(const std::wstring& URI)
{
    if (URI.empty()) return false;
    // Detect schemes like http://, https://, radio::, zip://, etc.
    if (URI.find(L":\\\\") != std::wstring::npos ||
        URI.find(L"://") != std::wstring::npos ||
        URI.find(L"::") != std::wstring::npos)
        return true;
    return false;
}

std::wstring TPlayCountDatabase::ExtractContainerPath(const std::wstring& URI)
{
    if (URI.empty() || IsRemoteOrVirtualScheme(URI))
        return L"";

    std::wstring path = URI;
    for (size_t i = 0; i < path.size(); i++)
        if (path[i] == L'/') path[i] = L'\\';

    // Handle CUE/subtrack suffix like "C:\Music\Album.flac:01"
    size_t colon = path.rfind(L':');
    if (colon != std::wstring::npos && colon > 2)
    {
        bool allDigits = true;
        for (size_t i = colon + 1; i < path.size(); i++)
        {
            if (path[i] < L'0' || path[i] > L'9') { allDigits = false; break; }
        }
        if (allDigits && colon + 1 < path.size())
            path.resize(colon);
    }
    return path;
}

bool TPlayCountDatabase::IsLocalFileMissing(const std::wstring& URI)
{
    if (URI.empty() || IsRemoteOrVirtualScheme(URI))
        return false;

    std::wstring path = ExtractContainerPath(URI);
    if (path.empty())
        return false;

    DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs == INVALID_FILE_ATTRIBUTES);
}

//---------------------------------------------------------------------
// TPlayCountDatabase
//---------------------------------------------------------------------

TPlayCountDatabase::TPlayCountDatabase()
    : FDirty(false)
    , FLoadedSig(0)
{
    InitializeCriticalSection(&FLock);
}

TPlayCountDatabase::~TPlayCountDatabase()
{
    DeleteCriticalSection(&FLock);
}

void TPlayCountDatabase::RebuildIndex()
{
    FIndexMap.clear();
    FIndexMap.reserve(FEntries.size());
    for (size_t i = 0; i < FEntries.size(); i++)
    {
        FIndexMap[FEntries[i].URI] = i;
    }
}

int TPlayCountDatabase::FindEntryNormalized(const std::wstring& NormURI)
{
    if (NormURI.empty()) return -1;
    std::unordered_map<std::wstring, size_t>::const_iterator it = FIndexMap.find(NormURI);
    if (it != FIndexMap.end() && it->second < FEntries.size())
        return (int)it->second;
    return -1;
}

int TPlayCountDatabase::FindEntry(const wchar_t* URI)
{
    return FindEntryNormalized(NormalizeURI(URI));
}

void TPlayCountDatabase::MergeIntoEntry(int TargetIdx, const TPlayEntry& Src)
{
    TPlayEntry& dst = FEntries[TargetIdx];
    dst.Count += Src.Count;
    dst.SkipCount += Src.SkipCount;
    dst.TotalPlayTime += Src.TotalPlayTime;

    if (Src.LastPlayDate > dst.LastPlayDate)
        dst.LastPlayDate = Src.LastPlayDate;

    if (Src.FirstPlayDate > 0.0 && (dst.FirstPlayDate <= 0.0 || Src.FirstPlayDate < dst.FirstPlayDate))
        dst.FirstPlayDate = Src.FirstPlayDate;

    if (dst.DisplayURI.empty() && !Src.DisplayURI.empty())
        dst.DisplayURI = Src.DisplayURI;
    if ((dst.Artist.empty() || dst.Artist == L"Unknown") && !Src.Artist.empty() && Src.Artist != L"Unknown")
        dst.Artist = Src.Artist;
    if (dst.Title.empty() && !Src.Title.empty())
        dst.Title = Src.Title;
    if (dst.Album.empty() && !Src.Album.empty())
        dst.Album = Src.Album;
    if (dst.Genre.empty() && !Src.Genre.empty())
        dst.Genre = Src.Genre;
    if (dst.Duration <= 0.0 && Src.Duration > 0.0)
        dst.Duration = Src.Duration;
}

int TPlayCountDatabase::EnsureEntry(const std::wstring& NormURI,
                                    const wchar_t* DisplayURI,
                                    const wchar_t* Artist,
                                    const wchar_t* Title,
                                    const wchar_t* Album,
                                    const wchar_t* Genre,
                                    double Duration)
{
    int idx = FindEntryNormalized(NormURI);
    if (idx >= 0)
    {
        TPlayEntry& e = FEntries[idx];
        if (DisplayURI && DisplayURI[0])
            e.DisplayURI = DisplayURI;
        if (Artist && Artist[0] && (e.Artist.empty() || e.Artist == L"Unknown"))
            e.Artist = Artist;
        if (Title && Title[0] && e.Title.empty())
            e.Title = Title;
        if (Album && Album[0] && e.Album.empty())
            e.Album = Album;
        if (Genre && Genre[0] && e.Genre.empty())
            e.Genre = Genre;
        if (Duration > 0.0 && e.Duration <= 0.0)
            e.Duration = Duration;
        return idx;
    }

    TPlayEntry e;
    e.URI = NormURI;
    e.DisplayURI = (DisplayURI && DisplayURI[0]) ? DisplayURI : NormURI;
    e.Artist = (Artist && Artist[0]) ? Artist : L"Unknown";
    if (Title && Title[0]) e.Title = Title;
    if (Album && Album[0]) e.Album = Album;
    if (Genre && Genre[0]) e.Genre = Genre;
    e.Duration = (Duration > 0.0) ? Duration : 0.0;

    size_t newIdx = FEntries.size();
    FEntries.push_back(e);
    FIndexMap[NormURI] = newIdx;
    return (int)newIdx;
}

//---------------------------------------------------------------------
// Load / Save
//---------------------------------------------------------------------

bool TPlayCountDatabase::LoadFromFileInternal(const wchar_t* FilePath, unsigned int& OutSig)
{
    OutSig = 0;
    FEntries.clear();
    FHistory.clear();
    FIndexMap.clear();

    TScopedHandle hFile(CreateFileW(FilePath, GENERIC_READ, FILE_SHARE_READ,
        NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL));
    if (!hFile.IsValid())
        return false;

    unsigned int sig = 0;
    if (!ReadBytes(hFile.Handle, &sig, 4))
        return false;
    OutSig = sig;

    if (sig == DB_SIGNATURE_V3)
    {
        unsigned int version = 0;
        int count = 0;
        if (!ReadBytes(hFile.Handle, &version, 4)) return false;
        if (!ReadBytes(hFile.Handle, &count, 4)) return false;
        if (count < 0 || count > 5000000) return false;

        FEntries.reserve((size_t)count);
        for (int i = 0; i < count; i++)
        {
            TPlayEntry entry;
            std::wstring rawURI;
            if (!ReadWString32(hFile.Handle, rawURI)) break;
            if (!ReadWString32(hFile.Handle, entry.DisplayURI)) break;
            if (!ReadWString32(hFile.Handle, entry.Artist)) break;
            if (!ReadWString32(hFile.Handle, entry.Title)) break;
            if (!ReadWString32(hFile.Handle, entry.Album)) break;
            if (!ReadWString32(hFile.Handle, entry.Genre)) break;
            if (!ReadBytes(hFile.Handle, &entry.Duration, 8)) break;
            if (!ReadBytes(hFile.Handle, &entry.Count, 4)) break;
            if (!ReadBytes(hFile.Handle, &entry.SkipCount, 4)) break;
            if (!ReadBytes(hFile.Handle, &entry.TotalPlayTime, 8)) break;
            if (!ReadBytes(hFile.Handle, &entry.FirstPlayDate, 8)) break;
            if (!ReadBytes(hFile.Handle, &entry.LastPlayDate, 8)) break;

            entry.URI = NormalizeURI(rawURI.c_str());
            if (entry.URI.empty()) continue;
            if (entry.DisplayURI.empty()) entry.DisplayURI = rawURI;

            int existing = FindEntryNormalized(entry.URI);
            if (existing >= 0)
                MergeIntoEntry(existing, entry);
            else
            {
                FIndexMap[entry.URI] = FEntries.size();
                FEntries.push_back(entry);
            }
        }

        // Optional trailing history section
        unsigned int histSig = 0;
        if (ReadBytes(hFile.Handle, &histSig, 4) && histSig == DB_HISTORY_SIG_V1)
        {
            unsigned int eventCount = 0;
            if (ReadBytes(hFile.Handle, &eventCount, 4) && eventCount <= 5000000)
            {
                FHistory.reserve(eventCount);
                for (unsigned int i = 0; i < eventCount; i++)
                {
                    double ts = 0.0;
                    unsigned int entryIdx = 0;
                    double secs = 0.0;
                    unsigned char evType = 0;

                    if (!ReadBytes(hFile.Handle, &ts, 8)) break;
                    if (!ReadBytes(hFile.Handle, &entryIdx, 4)) break;
                    if (!ReadBytes(hFile.Handle, &secs, 8)) break;
                    if (!ReadBytes(hFile.Handle, &evType, 1)) break;

                    if (entryIdx < FEntries.size())
                    {
                        TPlayHistoryEvent ev;
                        ev.Timestamp = ts;
                        ev.URI = FEntries[entryIdx].URI;
                        ev.ListenedSeconds = secs;
                        ev.EventType = (int)evType;
                        FHistory.push_back(ev);
                    }
                }
            }
        }
        return true;
    }
    else if (sig == DB_SIGNATURE_V2)
    {
        int count = 0;
        if (!ReadBytes(hFile.Handle, &count, 4)) return false;
        if (count < 0 || count > 5000000) return false;

        FEntries.reserve((size_t)count);
        for (int i = 0; i < count; i++)
        {
            std::wstring rawURI;
            if (!ReadWString16(hFile.Handle, rawURI)) break;

            TPlayEntry entry;
            entry.URI = NormalizeURI(rawURI.c_str());
            entry.DisplayURI = rawURI;

            if (!ReadWString16(hFile.Handle, entry.Artist)) break;
            if (!ReadBytes(hFile.Handle, &entry.Count, 4)) break;
            if (!ReadBytes(hFile.Handle, &entry.TotalPlayTime, 8)) break;
            if (!ReadBytes(hFile.Handle, &entry.LastPlayDate, 8)) break;
            entry.FirstPlayDate = entry.LastPlayDate;

            if (entry.URI.empty()) continue;

            int existing = FindEntryNormalized(entry.URI);
            if (existing >= 0)
            {
                MergeIntoEntry(existing, entry);
                FDirty = true; // Merged Unicode-case duplicates
            }
            else
            {
                FIndexMap[entry.URI] = FEntries.size();
                FEntries.push_back(entry);
            }
        }
        return true;
    }
    else if (sig == DB_SIGNATURE_V1)
    {
        int count = 0;
        if (!ReadBytes(hFile.Handle, &count, 4)) return false;
        if (count < 0 || count > 5000000) return false;

        FEntries.reserve((size_t)count);
        for (int i = 0; i < count; i++)
        {
            std::wstring rawURI;
            if (!ReadWString16(hFile.Handle, rawURI)) break;

            TPlayEntry entry;
            entry.URI = NormalizeURI(rawURI.c_str());
            entry.DisplayURI = rawURI;
            entry.Artist = ExtractArtistFromPath(rawURI);

            if (!ReadBytes(hFile.Handle, &entry.Count, 4)) break;
            entry.TotalPlayTime = 0.0;
            if (!ReadBytes(hFile.Handle, &entry.LastPlayDate, 8)) break;
            entry.FirstPlayDate = entry.LastPlayDate;

            if (entry.URI.empty()) continue;

            int existing = FindEntryNormalized(entry.URI);
            if (existing >= 0)
            {
                MergeIntoEntry(existing, entry);
                FDirty = true;
            }
            else
            {
                FIndexMap[entry.URI] = FEntries.size();
                FEntries.push_back(entry);
            }
        }
        return true;
    }

    return false;
}

bool TPlayCountDatabase::Load(const wchar_t* FilePath)
{
    if (!FilePath || !FilePath[0]) return false;
    TDBLock lock(&FLock);

    FDirty = false;
    FLoadedSig = 0;

    unsigned int sig = 0;
    if (LoadFromFileInternal(FilePath, sig))
    {
        FLoadedSig = sig;
        return true;
    }

    // Attempt recovery from .bak if primary failed or was corrupted
    std::wstring bakPath = std::wstring(FilePath) + L".bak";
    if (GetFileAttributesW(bakPath.c_str()) != INVALID_FILE_ATTRIBUTES)
    {
        if (LoadFromFileInternal(bakPath.c_str(), sig))
        {
            FLoadedSig = sig;
            FDirty = true;
            return true;
        }
    }

    FEntries.clear();
    FHistory.clear();
    FIndexMap.clear();
    return false;
}

bool TPlayCountDatabase::WriteToFileInternal(const wchar_t* FilePath)
{
    TScopedHandle hFile(CreateFileW(FilePath, GENERIC_WRITE, 0,
        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
    if (!hFile.IsValid())
        return false;

    unsigned int sig = DB_SIGNATURE_V3;
    unsigned int version = 3;
    int count = (int)FEntries.size();

    if (!WriteBytes(hFile.Handle, &sig, 4)) return false;
    if (!WriteBytes(hFile.Handle, &version, 4)) return false;
    if (!WriteBytes(hFile.Handle, &count, 4)) return false;

    for (int i = 0; i < count; i++)
    {
        const TPlayEntry& e = FEntries[i];
        if (!WriteWString32(hFile.Handle, e.URI)) return false;
        if (!WriteWString32(hFile.Handle, e.DisplayURI)) return false;
        if (!WriteWString32(hFile.Handle, e.Artist)) return false;
        if (!WriteWString32(hFile.Handle, e.Title)) return false;
        if (!WriteWString32(hFile.Handle, e.Album)) return false;
        if (!WriteWString32(hFile.Handle, e.Genre)) return false;
        if (!WriteBytes(hFile.Handle, &e.Duration, 8)) return false;
        if (!WriteBytes(hFile.Handle, &e.Count, 4)) return false;
        if (!WriteBytes(hFile.Handle, &e.SkipCount, 4)) return false;
        if (!WriteBytes(hFile.Handle, &e.TotalPlayTime, 8)) return false;
        if (!WriteBytes(hFile.Handle, &e.FirstPlayDate, 8)) return false;
        if (!WriteBytes(hFile.Handle, &e.LastPlayDate, 8)) return false;
    }

    // Write history events mapped to entry indices
    std::vector<size_t> validIndices;
    validIndices.reserve(FHistory.size());
    for (size_t i = 0; i < FHistory.size(); i++)
    {
        if (FindEntryNormalized(FHistory[i].URI) >= 0)
            validIndices.push_back(i);
    }

    unsigned int histSig = DB_HISTORY_SIG_V1;
    unsigned int evCount = (unsigned int)validIndices.size();
    if (!WriteBytes(hFile.Handle, &histSig, 4)) return false;
    if (!WriteBytes(hFile.Handle, &evCount, 4)) return false;

    for (size_t k = 0; k < validIndices.size(); k++)
    {
        const TPlayHistoryEvent& ev = FHistory[validIndices[k]];
        unsigned int entryIdx = (unsigned int)FindEntryNormalized(ev.URI);
        unsigned char evType = (unsigned char)ev.EventType;
        if (!WriteBytes(hFile.Handle, &ev.Timestamp, 8)) return false;
        if (!WriteBytes(hFile.Handle, &entryIdx, 4)) return false;
        if (!WriteBytes(hFile.Handle, &ev.ListenedSeconds, 8)) return false;
        if (!WriteBytes(hFile.Handle, &evType, 1)) return false;
    }

    FlushFileBuffers(hFile.Handle);
    return true;
}

bool TPlayCountDatabase::Save(const wchar_t* FilePath)
{
    if (!FilePath || !FilePath[0]) return false;
    TDBLock lock(&FLock);

    std::wstring target(FilePath);
    std::wstring tmpPath = target + L".tmp";
    std::wstring bakPath = target + L".bak";

    // One-time legacy backup before upgrading PLDB/PLD2 -> PLD3
    if (FLoadedSig == DB_SIGNATURE_V1 || FLoadedSig == DB_SIGNATURE_V2)
    {
        std::wstring legacyBak = target + (FLoadedSig == DB_SIGNATURE_V1 ? L".v1.bak" : L".v2.bak");
        if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW(legacyBak.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            CopyFileW(target.c_str(), legacyBak.c_str(), TRUE);
        }
    }

    if (!WriteToFileInternal(tmpPath.c_str()))
    {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    // Keep rolling .bak of the previous valid DB
    if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES)
        CopyFileW(target.c_str(), bakPath.c_str(), FALSE);

    if (!MoveFileExW(tmpPath.c_str(), target.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileW(tmpPath.c_str());
        return false;
    }

    FLoadedSig = DB_SIGNATURE_V3;
    FDirty = false;
    return true;
}

bool TPlayCountDatabase::SaveIfDirty(const wchar_t* FilePath)
{
    TDBLock lock(&FLock);
    if (!FDirty) return true;
    return Save(FilePath);
}

bool TPlayCountDatabase::CreateManualBackup(const wchar_t* FilePath, const wchar_t* BackupPath)
{
    if (!BackupPath || !BackupPath[0]) return false;
    TDBLock lock(&FLock);
    if (FilePath && FilePath[0])
        SaveIfDirty(FilePath);
    return WriteToFileInternal(BackupPath);
}

//---------------------------------------------------------------------
// Read / Write
//---------------------------------------------------------------------

int TPlayCountDatabase::GetCount(const wchar_t* URI)
{
    TDBLock lock(&FLock);
    int idx = FindEntry(URI);
    return (idx >= 0) ? FEntries[idx].Count : 0;
}

bool TPlayCountDatabase::GetEntry(const wchar_t* URI, TPlayEntry& Out)
{
    TDBLock lock(&FLock);
    int idx = FindEntry(URI);
    if (idx < 0) return false;
    Out = FEntries[idx];
    return true;
}

void TPlayCountDatabase::SetCount(const wchar_t* URI, int Count, double LastPlayDate)
{
    if (!URI || !URI[0]) return;
    if (Count < 0) Count = 0;

    TDBLock lock(&FLock);
    std::wstring norm = NormalizeURI(URI);
    int idx = FindEntryNormalized(norm);
    if (idx >= 0)
    {
        FEntries[idx].Count = Count;
        if (LastPlayDate > 0.0)
        {
            FEntries[idx].LastPlayDate = LastPlayDate;
            if (FEntries[idx].FirstPlayDate <= 0.0)
                FEntries[idx].FirstPlayDate = LastPlayDate;
        }
    }
    else
    {
        std::wstring artist = ExtractArtistFromPath(URI);
        idx = EnsureEntry(norm, URI, artist.c_str(), NULL, NULL, NULL, 0.0);
        FEntries[idx].Count = Count;
        FEntries[idx].LastPlayDate = LastPlayDate;
        FEntries[idx].FirstPlayDate = LastPlayDate;
    }
    FDirty = true;
}

int TPlayCountDatabase::Increment(const wchar_t* URI, double LastPlayDate,
                                  const wchar_t* Artist,
                                  const wchar_t* Title,
                                  const wchar_t* Album,
                                  const wchar_t* Genre,
                                  double Duration,
                                  const wchar_t* DisplayURI,
                                  bool AddHistory,
                                  double SessionSeconds)
{
    if (!URI || !URI[0]) return 0;
    TDBLock lock(&FLock);

    std::wstring norm = NormalizeURI(URI);
    int idx = EnsureEntry(norm, DisplayURI ? DisplayURI : URI,
                          Artist, Title, Album, Genre, Duration);

    // Update fresher metadata when available
    if (Artist && Artist[0]) FEntries[idx].Artist = Artist;
    if (Title && Title[0])   FEntries[idx].Title = Title;
    if (Album && Album[0])   FEntries[idx].Album = Album;
    if (Genre && Genre[0])   FEntries[idx].Genre = Genre;
    if (Duration > 0.0)      FEntries[idx].Duration = Duration;
    if (DisplayURI && DisplayURI[0]) FEntries[idx].DisplayURI = DisplayURI;

    FEntries[idx].Count++;
    if (LastPlayDate > 0.0)
    {
        if (FEntries[idx].FirstPlayDate <= 0.0 || LastPlayDate < FEntries[idx].FirstPlayDate)
            FEntries[idx].FirstPlayDate = LastPlayDate;
        if (LastPlayDate > FEntries[idx].LastPlayDate)
            FEntries[idx].LastPlayDate = LastPlayDate;
    }

    if (AddHistory)
    {
        TPlayHistoryEvent ev;
        ev.Timestamp = LastPlayDate;
        ev.URI = norm;
        ev.ListenedSeconds = (SessionSeconds > 0.0) ? SessionSeconds : 0.0;
        ev.EventType = 0; // Play
        FHistory.push_back(ev);
    }

    FDirty = true;
    return FEntries[idx].Count;
}

void TPlayCountDatabase::AddPlayTime(const wchar_t* URI, double Seconds,
                                     const wchar_t* Artist,
                                     const wchar_t* Title,
                                     const wchar_t* Album,
                                     const wchar_t* Genre,
                                     double Duration,
                                     const wchar_t* DisplayURI,
                                     bool UpdateLastHistory)
{
    if (!URI || !URI[0] || Seconds <= 0.0) return;
    TDBLock lock(&FLock);

    std::wstring norm = NormalizeURI(URI);
    int idx = EnsureEntry(norm, DisplayURI ? DisplayURI : URI,
                          Artist, Title, Album, Genre, Duration);
    FEntries[idx].TotalPlayTime += Seconds;

    // Also update matching latest Play history event duration if from active counted session
    if (UpdateLastHistory && !FHistory.empty() && FHistory.back().EventType == 0 && FHistory.back().URI == norm)
    {
        FHistory.back().ListenedSeconds += Seconds;
    }

    FDirty = true;
}

void TPlayCountDatabase::RecordSkip(const wchar_t* URI, double SkipDate, double ListenedSeconds,
                                    const wchar_t* Artist,
                                    const wchar_t* Title,
                                    const wchar_t* Album,
                                    const wchar_t* Genre,
                                    double Duration,
                                    const wchar_t* DisplayURI)
{
    if (!URI || !URI[0]) return;
    TDBLock lock(&FLock);

    std::wstring norm = NormalizeURI(URI);
    int idx = EnsureEntry(norm, DisplayURI ? DisplayURI : URI,
                          Artist, Title, Album, Genre, Duration);
    FEntries[idx].SkipCount++;

    TPlayHistoryEvent ev;
    ev.Timestamp = SkipDate;
    ev.URI = norm;
    ev.ListenedSeconds = (ListenedSeconds > 0.0) ? ListenedSeconds : 0.0;
    ev.EventType = 1; // Skip
    FHistory.push_back(ev);

    FDirty = true;
}

void TPlayCountDatabase::UpdateMetadata(const wchar_t* URI,
                                        const wchar_t* DisplayURI,
                                        const wchar_t* Artist,
                                        const wchar_t* Title,
                                        const wchar_t* Album,
                                        const wchar_t* Genre,
                                        double Duration)
{
    if (!URI || !URI[0]) return;
    TDBLock lock(&FLock);
    int idx = FindEntry(URI);
    if (idx < 0) return;

    TPlayEntry& e = FEntries[idx];
    bool changed = false;
    if (DisplayURI && DisplayURI[0] && e.DisplayURI != DisplayURI) { e.DisplayURI = DisplayURI; changed = true; }
    if (Artist && Artist[0] && e.Artist != Artist) { e.Artist = Artist; changed = true; }
    if (Title && Title[0] && e.Title != Title) { e.Title = Title; changed = true; }
    if (Album && Album[0] && e.Album != Album) { e.Album = Album; changed = true; }
    if (Genre && Genre[0] && e.Genre != Genre) { e.Genre = Genre; changed = true; }
    if (Duration > 0.0 && e.Duration <= 0.0) { e.Duration = Duration; changed = true; }
    if (changed) FDirty = true;
}

bool TPlayCountDatabase::DeleteEntry(const wchar_t* URI)
{
    if (!URI || !URI[0]) return false;
    TDBLock lock(&FLock);
    std::wstring norm = NormalizeURI(URI);
    int idx = FindEntryNormalized(norm);
    if (idx < 0) return false;

    FEntries.erase(FEntries.begin() + idx);
    RebuildIndex();

    FHistory.erase(
        std::remove_if(FHistory.begin(), FHistory.end(),
            [&norm](const TPlayHistoryEvent& ev) { return ev.URI == norm; }),
        FHistory.end());

    FDirty = true;
    return true;
}

bool TPlayCountDatabase::MergeLibraryTrack(const wchar_t* URI,
                                           const wchar_t* Artist,
                                           const wchar_t* Title,
                                           const wchar_t* Album,
                                           const wchar_t* Genre,
                                           double Duration,
                                           int MLPlayCount,
                                           double MLLastPlayDate)
{
    if (!URI || !URI[0]) return false;
    TDBLock lock(&FLock);

    std::wstring norm = NormalizeURI(URI);
    int idx = FindEntryNormalized(norm);
    if (idx < 0 && MLPlayCount <= 0)
        return false; // Don't bloat DB with unplayed ML files

    bool changed = false;
    if (idx < 0)
    {
        idx = EnsureEntry(norm, URI, Artist, Title, Album, Genre, Duration);
        changed = true;
    }
    else
    {
        TPlayEntry& e = FEntries[idx];
        if (Artist && Artist[0] && (e.Artist.empty() || e.Artist == L"Unknown")) { e.Artist = Artist; changed = true; }
        if (Title && Title[0] && e.Title.empty()) { e.Title = Title; changed = true; }
        if (Album && Album[0] && e.Album.empty()) { e.Album = Album; changed = true; }
        if (Genre && Genre[0] && e.Genre.empty()) { e.Genre = Genre; changed = true; }
        if (Duration > 0.0 && e.Duration <= 0.0) { e.Duration = Duration; changed = true; }
        if (e.DisplayURI == e.URI && URI[0]) { e.DisplayURI = URI; changed = true; }
    }

    TPlayEntry& e = FEntries[idx];
    if (MLPlayCount > e.Count)
    {
        e.Count = MLPlayCount;
        changed = true;
    }
    if (MLLastPlayDate > e.LastPlayDate)
    {
        e.LastPlayDate = MLLastPlayDate;
        changed = true;
    }
    if (MLLastPlayDate > 0.0 && (e.FirstPlayDate <= 0.0 || MLLastPlayDate < e.FirstPlayDate))
    {
        e.FirstPlayDate = MLLastPlayDate;
        changed = true;
    }

    if (changed) FDirty = true;
    return changed;
}

//---------------------------------------------------------------------
// Maintenance (Relink & Cleanup)
//---------------------------------------------------------------------

static void CollectFolderFiles(const std::wstring& dir,
                               std::unordered_map<std::wstring, std::wstring>& fileMap,
                               std::unordered_set<std::wstring>& ambiguousNames)
{
    std::wstring pattern = dir;
    if (!pattern.empty() && pattern.back() != L'\\')
        pattern.push_back(L'\\');
    std::wstring base = pattern;
    pattern += L"*";

    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE)
        return;

    do
    {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0)
            continue;

        std::wstring full = base + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                CollectFolderFiles(full, fileMap, ambiguousNames);
        }
        else
        {
            std::wstring key = LowercaseUnicode(fd.cFileName);
            if (ambiguousNames.count(key) == 0)
            {
                if (fileMap.count(key))
                {
                    fileMap.erase(key);
                    ambiguousNames.insert(key);
                }
                else
                {
                    fileMap[key] = full;
                }
            }
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

TRelinkReport TPlayCountDatabase::RelinkMissingFiles(const wchar_t* ScanFolder)
{
    TRelinkReport report;
    TDBLock lock(&FLock);

    std::vector<bool> missing(FEntries.size(), false);
    std::unordered_map<std::wstring, int> liveByTagKey;
    std::unordered_map<std::wstring, int> liveByNameKey;
    std::unordered_set<std::wstring> ambiguousTagKeys;
    std::unordered_set<std::wstring> ambiguousNameKeys;

    for (size_t i = 0; i < FEntries.size(); i++)
    {
        if (IsLocalFileMissing(FEntries[i].DisplayURI))
        {
            missing[i] = true;
            report.MissingCount++;
        }
        else
        {
            const TPlayEntry& e = FEntries[i];
            if (!e.Title.empty() && !e.Artist.empty() && e.Artist != L"Unknown")
            {
                int durSec = (int)(e.Duration + 0.5);
                wchar_t durBuf[32];
                swprintf(durBuf, 32, L"|%d", durSec);
                std::wstring tagKey = LowercaseUnicode(e.Artist + L"|" + e.Title) + durBuf;
                if (ambiguousTagKeys.count(tagKey) == 0)
                {
                    if (liveByTagKey.count(tagKey))
                    {
                        liveByTagKey.erase(tagKey);
                        ambiguousTagKeys.insert(tagKey);
                    }
                    else
                    {
                        liveByTagKey[tagKey] = (int)i;
                    }
                }
            }

            std::wstring fname = LowercaseUnicode(ExtractFileName(e.URI));
            if (!fname.empty() && ambiguousNameKeys.count(fname) == 0)
            {
                if (liveByNameKey.count(fname))
                {
                    liveByNameKey.erase(fname);
                    ambiguousNameKeys.insert(fname);
                }
                else
                {
                    liveByNameKey[fname] = (int)i;
                }
            }
        }
    }

    // Step 1: Merge dead entries into matching live entries already in DB
    std::unordered_map<std::wstring, std::wstring> uriRemap;
    std::vector<bool> toRemove(FEntries.size(), false);

    for (size_t i = 0; i < FEntries.size(); i++)
    {
        if (!missing[i]) continue;
        const TPlayEntry& dead = FEntries[i];
        int matchIdx = -1;

        if (!dead.Title.empty() && !dead.Artist.empty() && dead.Artist != L"Unknown")
        {
            int durSec = (int)(dead.Duration + 0.5);
            wchar_t durBuf[32];
            swprintf(durBuf, 32, L"|%d", durSec);
            std::wstring tagKey = LowercaseUnicode(dead.Artist + L"|" + dead.Title) + durBuf;
            auto it = liveByTagKey.find(tagKey);
            if (it != liveByTagKey.end())
                matchIdx = it->second;
        }

        if (matchIdx < 0)
        {
            std::wstring fname = LowercaseUnicode(ExtractFileName(dead.URI));
            auto it = liveByNameKey.find(fname);
            if (it != liveByNameKey.end())
            {
                // Verify duration matches if both known
                const TPlayEntry& cand = FEntries[it->second];
                if (dead.Duration <= 0.0 || cand.Duration <= 0.0 ||
                    std::fabs(dead.Duration - cand.Duration) <= 2.0)
                {
                    matchIdx = it->second;
                }
            }
        }

        if (matchIdx >= 0)
        {
            MergeIntoEntry(matchIdx, dead);
            uriRemap[dead.URI] = FEntries[matchIdx].URI;
            toRemove[i] = true;
            missing[i] = false;
            report.MergedDuplicates++;
        }
    }

    // Step 2: Optional folder scan for remaining missing entries
    if (ScanFolder && ScanFolder[0])
    {
        std::unordered_map<std::wstring, std::wstring> folderFiles;
        std::unordered_set<std::wstring> ambiguousFolderNames;
        CollectFolderFiles(ScanFolder, folderFiles, ambiguousFolderNames);

        for (size_t i = 0; i < FEntries.size(); i++)
        {
            if (!missing[i] || toRemove[i]) continue;
            // Skip CUE/archive compound paths during simple filename relink
            if (FEntries[i].DisplayURI != ExtractContainerPath(FEntries[i].DisplayURI))
                continue;

            std::wstring fname = LowercaseUnicode(ExtractFileName(FEntries[i].URI));
            auto it = folderFiles.find(fname);
            if (it != folderFiles.end())
            {
                std::wstring newDisplay = it->second;
                std::wstring newNorm = NormalizeURI(newDisplay.c_str());
                std::wstring oldNorm = FEntries[i].URI;

                int targetIdx = FindEntryNormalized(newNorm);
                if (targetIdx >= 0 && targetIdx != (int)i)
                {
                    MergeIntoEntry(targetIdx, FEntries[i]);
                    uriRemap[oldNorm] = newNorm;
                    toRemove[i] = true;
                    report.MergedDuplicates++;
                }
                else
                {
                    FEntries[i].URI = newNorm;
                    FEntries[i].DisplayURI = newDisplay;
                    uriRemap[oldNorm] = newNorm;
                    report.RelinkedFromFolder++;
                }
            }
        }
    }

    if (report.MergedDuplicates > 0 || report.RelinkedFromFolder > 0)
    {
        if (report.MergedDuplicates > 0)
        {
            std::vector<TPlayEntry> kept;
            kept.reserve(FEntries.size());
            for (size_t i = 0; i < FEntries.size(); i++)
            {
                if (!toRemove[i])
                    kept.push_back(FEntries[i]);
            }
            FEntries.swap(kept);
        }

        RebuildIndex();

        for (size_t i = 0; i < FHistory.size(); i++)
        {
            auto it = uriRemap.find(FHistory[i].URI);
            if (it != uriRemap.end())
                FHistory[i].URI = it->second;
        }
        FDirty = true;
    }

    return report;
}

int TPlayCountDatabase::RemoveMissingFiles()
{
    TDBLock lock(&FLock);
    std::unordered_set<std::wstring> removedURIs;
    std::vector<TPlayEntry> kept;
    kept.reserve(FEntries.size());

    for (size_t i = 0; i < FEntries.size(); i++)
    {
        if (IsLocalFileMissing(FEntries[i].DisplayURI))
            removedURIs.insert(FEntries[i].URI);
        else
            kept.push_back(FEntries[i]);
    }

    int removed = (int)removedURIs.size();
    if (removed > 0)
    {
        FEntries.swap(kept);
        RebuildIndex();
        FHistory.erase(
            std::remove_if(FHistory.begin(), FHistory.end(),
                [&removedURIs](const TPlayHistoryEvent& ev) {
                    return removedURIs.count(ev.URI) > 0;
                }),
            FHistory.end());
        FDirty = true;
    }
    return removed;
}

//---------------------------------------------------------------------
// Exports (UTF-8)
//---------------------------------------------------------------------

bool TPlayCountDatabase::ExportCSV(const wchar_t* FilePath)
{
    if (!FilePath || !FilePath[0]) return false;
    std::vector<TPlayEntry> snapshot;
    CopyEntries(snapshot);

    TScopedHandle hFile(CreateFileW(FilePath, GENERIC_WRITE, 0,
        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
    if (!hFile.IsValid()) return false;

    // UTF-8 BOM for seamless Excel Cyrillic compatibility
    const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
    if (!WriteBytes(hFile.Handle, bom, 3)) return false;

    std::string header = "Artist,Title,Album,Genre,DurationSec,PlayCount,SkipCount,TotalPlayTimeSec,FirstPlayDate,LastPlayDate,URI\r\n";
    if (!WriteBytes(hFile.Handle, header.data(), (DWORD)header.size())) return false;

    for (size_t i = 0; i < snapshot.size(); i++)
    {
        const TPlayEntry& e = snapshot[i];
        wchar_t numBuf[128];
        swprintf(numBuf, 128, L"%.1f,%d,%d,%.1f,",
            e.Duration, e.Count, e.SkipCount, e.TotalPlayTime);

        std::wstring line =
            EscapeCSV(e.Artist) + L"," +
            EscapeCSV(e.Title) + L"," +
            EscapeCSV(e.Album) + L"," +
            EscapeCSV(e.Genre) + L"," +
            numBuf +
            EscapeCSV(FormatOleDateISO(e.FirstPlayDate)) + L"," +
            EscapeCSV(FormatOleDateISO(e.LastPlayDate)) + L"," +
            EscapeCSV(e.DisplayURI.empty() ? e.URI : e.DisplayURI) + L"\r\n";

        std::string utf8 = WideToUtf8(line);
        if (!WriteBytes(hFile.Handle, utf8.data(), (DWORD)utf8.size())) return false;
    }

    FlushFileBuffers(hFile.Handle);
    return true;
}

bool TPlayCountDatabase::ExportJSON(const wchar_t* FilePath)
{
    if (!FilePath || !FilePath[0]) return false;
    std::vector<TPlayEntry> snapshot;
    std::vector<TPlayHistoryEvent> histSnapshot;
    CopyEntries(snapshot);
    CopyHistory(histSnapshot);

    TScopedHandle hFile(CreateFileW(FilePath, GENERIC_WRITE, 0,
        NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL));
    if (!hFile.IsValid()) return false;

    std::string buf = "{\n  \"version\": 3,\n  \"tracks\": [\n";
    if (!WriteBytes(hFile.Handle, buf.data(), (DWORD)buf.size())) return false;

    for (size_t i = 0; i < snapshot.size(); i++)
    {
        const TPlayEntry& e = snapshot[i];
        char numBuf[256];
        std::snprintf(numBuf, sizeof(numBuf),
            "\"duration\": %.2f, \"playCount\": %d, \"skipCount\": %d, \"totalPlayTime\": %.2f",
            e.Duration, e.Count, e.SkipCount, e.TotalPlayTime);

        std::string line = "    {";
        line += "\"uri\": \"" + EscapeJSON(WideToUtf8(e.DisplayURI.empty() ? e.URI : e.DisplayURI)) + "\", ";
        line += "\"artist\": \"" + EscapeJSON(WideToUtf8(e.Artist)) + "\", ";
        line += "\"title\": \"" + EscapeJSON(WideToUtf8(e.Title)) + "\", ";
        line += "\"album\": \"" + EscapeJSON(WideToUtf8(e.Album)) + "\", ";
        line += "\"genre\": \"" + EscapeJSON(WideToUtf8(e.Genre)) + "\", ";
        line += numBuf;
        line += ", \"firstPlayDate\": \"" + EscapeJSON(WideToUtf8(FormatOleDateISO(e.FirstPlayDate))) + "\"";
        line += ", \"lastPlayDate\": \"" + EscapeJSON(WideToUtf8(FormatOleDateISO(e.LastPlayDate))) + "\"}";
        if (i + 1 < snapshot.size()) line += ",";
        line += "\n";

        if (!WriteBytes(hFile.Handle, line.data(), (DWORD)line.size())) return false;
    }

    buf = "  ],\n  \"historyCount\": " + std::to_string(histSnapshot.size()) + "\n}\n";
    if (!WriteBytes(hFile.Handle, buf.data(), (DWORD)buf.size())) return false;

    FlushFileBuffers(hFile.Handle);
    return true;
}

//---------------------------------------------------------------------
// Aggregates & Period Queries
//---------------------------------------------------------------------

double TPlayCountDatabase::ComputePeriodCutoff(int DaysBack) const
{
    if (DaysBack <= 0) return 0.0;
    SYSTEMTIME st;
    GetLocalTime(&st);
    if (DaysBack == 1)
    {
        // Start of today (00:00:00 local)
        st.wHour = 0;
        st.wMinute = 0;
        st.wSecond = 0;
        st.wMilliseconds = 0;
        double todayStart = 0.0;
        SystemTimeToVariantTime(&st, &todayStart);
        return todayStart;
    }
    double now = 0.0;
    SystemTimeToVariantTime(&st, &now);
    return now - (double)DaysBack;
}

int TPlayCountDatabase::GetTotalPlays()
{
    int total = 0;
    TDBLock lock(&FLock);
    for (size_t i = 0; i < FEntries.size(); i++)
        total += FEntries[i].Count;
    return total;
}

int TPlayCountDatabase::GetTrackCount()
{
    TDBLock lock(&FLock);
    return (int)FEntries.size();
}

int TPlayCountDatabase::GetActiveTrackCount()
{
    int active = 0;
    TDBLock lock(&FLock);
    for (size_t i = 0; i < FEntries.size(); i++)
    {
        if (FEntries[i].Count > 0)
            active++;
    }
    return active;
}

double TPlayCountDatabase::GetTotalPlayTime()
{
    double total = 0.0;
    TDBLock lock(&FLock);
    for (size_t i = 0; i < FEntries.size(); i++)
        total += FEntries[i].TotalPlayTime;
    return total;
}

void TPlayCountDatabase::ResetAll()
{
    TDBLock lock(&FLock);
    FEntries.clear();
    FHistory.clear();
    FIndexMap.clear();
    FDirty = true;
}

void TPlayCountDatabase::CopyEntries(std::vector<TPlayEntry>& Out)
{
    TDBLock lock(&FLock);
    Out = FEntries;
}

void TPlayCountDatabase::CopyHistory(std::vector<TPlayHistoryEvent>& Out)
{
    TDBLock lock(&FLock);
    Out = FHistory;
}

void TPlayCountDatabase::GetPeriodEntries(int DaysBack, std::vector<TPlayEntry>& Out)
{
    Out.clear();
    if (DaysBack <= 0)
    {
        CopyEntries(Out);
        return;
    }

    double cutoff = ComputePeriodCutoff(DaysBack);
    TDBLock lock(&FLock);

    std::unordered_map<std::wstring, size_t> aggIndex;
    for (size_t i = 0; i < FHistory.size(); i++)
    {
        const TPlayHistoryEvent& ev = FHistory[i];
        if (ev.Timestamp < cutoff) continue;

        int dbIdx = FindEntryNormalized(ev.URI);
        if (dbIdx < 0) continue;

        auto it = aggIndex.find(ev.URI);
        size_t outIdx;
        if (it == aggIndex.end())
        {
            TPlayEntry item = FEntries[dbIdx];
            item.Count = 0;
            item.SkipCount = 0;
            item.TotalPlayTime = 0.0;
            item.LastPlayDate = 0.0;
            outIdx = Out.size();
            Out.push_back(item);
            aggIndex[ev.URI] = outIdx;
        }
        else
        {
            outIdx = it->second;
        }

        if (ev.EventType == 0)
            Out[outIdx].Count++;
        else
            Out[outIdx].SkipCount++;

        Out[outIdx].TotalPlayTime += ev.ListenedSeconds;
        if (ev.Timestamp > Out[outIdx].LastPlayDate)
            Out[outIdx].LastPlayDate = ev.Timestamp;
    }
}

void TPlayCountDatabase::GetSummaryStats(TSummaryStats& Out)
{
    Out = TSummaryStats();
    double todayCut = ComputePeriodCutoff(1);
    double cut7  = ComputePeriodCutoff(7);
    double cut30 = ComputePeriodCutoff(30);

    TDBLock lock(&FLock);
    Out.TotalEntries = (int)FEntries.size();
    for (size_t i = 0; i < FEntries.size(); i++)
    {
        if (FEntries[i].Count > 0) Out.ActiveTrackCount++;
        Out.TotalPlays += FEntries[i].Count;
        Out.TotalSkips += FEntries[i].SkipCount;
        Out.TotalPlayTime += FEntries[i].TotalPlayTime;
    }

    for (size_t i = 0; i < FHistory.size(); i++)
    {
        const TPlayHistoryEvent& ev = FHistory[i];
        if (ev.Timestamp >= cut30)
        {
            if (ev.EventType == 0) Out.Plays30Days++;
            Out.Time30Days += ev.ListenedSeconds;
            if (ev.Timestamp >= cut7)
            {
                if (ev.EventType == 0) Out.Plays7Days++;
                Out.Time7Days += ev.ListenedSeconds;
                if (ev.Timestamp >= todayCut)
                {
                    if (ev.EventType == 0) Out.PlaysToday++;
                    Out.TimeToday += ev.ListenedSeconds;
                }
            }
        }
    }
}

void TPlayCountDatabase::GetTopTracks(int N, std::vector<TPlayEntry>& Out)
{
    CopyEntries(Out);
    std::sort(Out.begin(), Out.end(), [](const TPlayEntry& a, const TPlayEntry& b) {
        if (a.Count != b.Count) return a.Count > b.Count;
        return a.TotalPlayTime > b.TotalPlayTime;
    });
    if (N > 0 && (int)Out.size() > N)
        Out.resize(N);
}

void TPlayCountDatabase::GetTopArtists(int N, std::vector<ArtistStat>& Out, int DaysBack)
{
    Out.clear();
    std::vector<TPlayEntry> entries;
    GetPeriodEntries(DaysBack, entries);

    std::map<std::wstring, ArtistStat> artistMap;
    for (size_t i = 0; i < entries.size(); i++)
    {
        if (entries[i].Count <= 0 && entries[i].TotalPlayTime <= 0.0)
            continue;
        std::wstring name = entries[i].Artist.empty() ? L"Unknown" : entries[i].Artist;
        ArtistStat& a = artistMap[name];
        a.Name = name;
        a.TrackCount++;
        a.PlayCount += entries[i].Count;
        a.TotalPlayTime += entries[i].TotalPlayTime;
        if (entries[i].LastPlayDate > a.LastPlayDate)
            a.LastPlayDate = entries[i].LastPlayDate;
    }

    Out.reserve(artistMap.size());
    for (auto& kv : artistMap)
        Out.push_back(kv.second);

    std::sort(Out.begin(), Out.end(), [](const ArtistStat& a, const ArtistStat& b) {
        if (a.PlayCount != b.PlayCount) return a.PlayCount > b.PlayCount;
        return a.TotalPlayTime > b.TotalPlayTime;
    });

    if (N > 0 && (int)Out.size() > N)
        Out.resize(N);
}

void TPlayCountDatabase::GetTopAlbums(int N, std::vector<AlbumStat>& Out, int DaysBack)
{
    Out.clear();
    std::vector<TPlayEntry> entries;
    GetPeriodEntries(DaysBack, entries);

    std::map<std::wstring, AlbumStat> albumMap;
    for (size_t i = 0; i < entries.size(); i++)
    {
        if (entries[i].Count <= 0 && entries[i].TotalPlayTime <= 0.0)
            continue;
        std::wstring artist = entries[i].Artist.empty() ? L"Unknown" : entries[i].Artist;
        std::wstring album = entries[i].Album.empty() ? L"(No Album)" : entries[i].Album;
        std::wstring key = LowercaseUnicode(artist + L"\x01" + album);

        AlbumStat& st = albumMap[key];
        if (st.Album.empty())
        {
            st.Artist = artist;
            st.Album = album;
        }
        st.TrackCount++;
        st.PlayCount += entries[i].Count;
        st.TotalPlayTime += entries[i].TotalPlayTime;
        if (entries[i].LastPlayDate > st.LastPlayDate)
            st.LastPlayDate = entries[i].LastPlayDate;
    }

    Out.reserve(albumMap.size());
    for (auto& kv : albumMap)
        Out.push_back(kv.second);

    std::sort(Out.begin(), Out.end(), [](const AlbumStat& a, const AlbumStat& b) {
        if (a.PlayCount != b.PlayCount) return a.PlayCount > b.PlayCount;
        return a.TotalPlayTime > b.TotalPlayTime;
    });

    if (N > 0 && (int)Out.size() > N)
        Out.resize(N);
}

static bool OleDateToLocalDaySerial(double OleDate, long long& OutSerial, int& OutMonSunDay)
{
    if (OleDate <= 0.0) return false;
    SYSTEMTIME st = {0};
    if (!VariantTimeToSystemTime(OleDate, &st)) return false;
    OutMonSunDay = (st.wDayOfWeek + 6) % 7; // Convert Sun=0..Sat=6 -> Mon=0..Sun=6
    st.wHour = 0;
    st.wMinute = 0;
    st.wSecond = 0;
    st.wMilliseconds = 0;
    double dayOnly = 0.0;
    if (!SystemTimeToVariantTime(&st, &dayOnly)) return false;
    OutSerial = std::llround(dayOnly);
    return true;
}

static bool EntryMatchesNeedle(const TPlayEntry& e, const std::wstring& LowerNeedle)
{
    if (LowerNeedle.empty()) return true;
    auto contains = [&LowerNeedle](const std::wstring& s) -> bool {
        if (s.empty()) return false;
        std::wstring low = s;
        CharLowerBuffW(&low[0], (DWORD)low.size());
        return low.find(LowerNeedle) != std::wstring::npos;
    };
    return contains(e.Artist) || contains(e.Title) || contains(e.Album) || contains(e.URI);
}

template <typename Callback>
static void IterateCalendarPlays(const std::vector<TPlayEntry>& Entries,
                                 const std::vector<TPlayHistoryEvent>& History,
                                 const std::unordered_map<std::wstring, size_t>& IndexMap,
                                 double Cutoff,
                                 const std::wstring& LowerNeedle,
                                 Callback&& OnPlay)
{
    std::unordered_set<std::wstring> tracksWithHistory;
    tracksWithHistory.reserve(History.size());

    for (size_t i = 0; i < History.size(); i++)
    {
        const TPlayHistoryEvent& ev = History[i];
        if (ev.EventType != 0 || ev.Timestamp <= 0.0)
            continue;
        tracksWithHistory.insert(ev.URI);
        if (Cutoff > 0.0 && ev.Timestamp < Cutoff)
            continue;

        auto it = IndexMap.find(ev.URI);
        if (it == IndexMap.end())
            continue;

        int dbIdx = (int)it->second;
        if (!EntryMatchesNeedle(Entries[dbIdx], LowerNeedle))
            continue;

        long long daySerial = 0;
        int dow = 0;
        if (OleDateToLocalDaySerial(ev.Timestamp, daySerial, dow))
            OnPlay(daySerial, dbIdx, ev.Timestamp, ev.ListenedSeconds);
    }

    // Fallback for legacy PLDB/PLD2-migrated tracks that have LastPlayDate but no PLH1 history yet
    for (size_t i = 0; i < Entries.size(); i++)
    {
        const TPlayEntry& e = Entries[i];
        if (e.Count <= 0 || e.LastPlayDate <= 0.0)
            continue;
        if (Cutoff > 0.0 && e.LastPlayDate < Cutoff)
            continue;
        if (tracksWithHistory.find(e.URI) != tracksWithHistory.end())
            continue;
        if (!EntryMatchesNeedle(e, LowerNeedle))
            continue;

        long long daySerial = 0;
        int dow = 0;
        if (OleDateToLocalDaySerial(e.LastPlayDate, daySerial, dow))
            OnPlay(daySerial, (int)i, e.LastPlayDate, e.TotalPlayTime);
    }
}

void TPlayCountDatabase::GetActivityCalendar(int DaysBack, const wchar_t* SearchQuery, TActivityCalendar& Out)
{
    Out = TActivityCalendar();

    SYSTEMTIME stToday = {0};
    GetLocalTime(&stToday);
    stToday.wHour = 0;
    stToday.wMinute = 0;
    stToday.wSecond = 0;
    stToday.wMilliseconds = 0;
    double todayDate = 0.0;
    if (!SystemTimeToVariantTime(&stToday, &todayDate))
        return;

    long long todaySerial = std::llround(todayDate);
    int todayDow = (stToday.wDayOfWeek + 6) % 7; // 0 = Mon .. 6 = Sun
    long long endWeekMonSerial = todaySerial - (long long)todayDow;
    long long startMonSerial = endWeekMonSerial - (long long)(TActivityCalendar::NUM_WEEKS - 1) * 7LL;

    for (int w = 0; w < TActivityCalendar::NUM_WEEKS; w++)
    {
        for (int d = 0; d < 7; d++)
        {
            long long serial = startMonSerial + (long long)w * 7LL + (long long)d;
            THeatmapDayCell& cell = Out.Cells[w][d];
            cell.DayOfWeek = d;
            cell.InRange = (serial <= todaySerial);
            cell.IsToday = (serial == todaySerial);
            SYSTEMTIME stCell = {0};
            if (VariantTimeToSystemTime((double)serial, &stCell))
            {
                cell.Year = stCell.wYear;
                cell.Month = stCell.wMonth;
                cell.Day = stCell.wDay;
            }
        }
    }

    double cutoff = (DaysBack > 0) ? ComputePeriodCutoff(DaysBack) : 0.0;
    std::wstring needle = (SearchQuery && SearchQuery[0]) ? std::wstring(SearchQuery) : std::wstring();
    if (!needle.empty())
        CharLowerBuffW(&needle[0], (DWORD)needle.size());

    {
        TDBLock lock(&FLock);
        IterateCalendarPlays(FEntries, FHistory, FIndexMap, cutoff, needle,
            [&](long long daySerial, int, double, double) {
                if (daySerial < startMonSerial || daySerial > todaySerial)
                    return;
                long long offset = daySerial - startMonSerial;
                int w = (int)(offset / 7LL);
                int d = (int)(offset % 7LL);
                if (w >= 0 && w < TActivityCalendar::NUM_WEEKS && d >= 0 && d < 7)
                    Out.Cells[w][d].Count++;
            });
    }

    for (int w = 0; w < TActivityCalendar::NUM_WEEKS; w++)
    {
        for (int d = 0; d < 7; d++)
        {
            const THeatmapDayCell& cell = Out.Cells[w][d];
            if (!cell.InRange || cell.Count <= 0)
                continue;
            Out.TotalPlays += cell.Count;
            Out.ActiveDays++;
            if (cell.Count >= Out.MaxDayPlays)
            {
                Out.MaxDayPlays = cell.Count;
                Out.PeakWeek = w;
                Out.PeakDay = d;
            }
        }
    }
}

void TPlayCountDatabase::GetTracksForDate(int Year, int Month, int Day,
                                          const wchar_t* SearchQuery,
                                          std::vector<TPlayEntry>& Out)
{
    Out.clear();
    if (Year < 1900 || Month < 1 || Month > 12 || Day < 1 || Day > 31)
        return;

    SYSTEMTIME stTarget = {0};
    stTarget.wYear = (WORD)Year;
    stTarget.wMonth = (WORD)Month;
    stTarget.wDay = (WORD)Day;
    double targetDate = 0.0;
    if (!SystemTimeToVariantTime(&stTarget, &targetDate))
        return;
    long long targetSerial = std::llround(targetDate);

    std::wstring needle = (SearchQuery && SearchQuery[0]) ? std::wstring(SearchQuery) : std::wstring();
    if (!needle.empty())
        CharLowerBuffW(&needle[0], (DWORD)needle.size());

    TDBLock lock(&FLock);
    std::unordered_map<int, size_t> slotMap;
    IterateCalendarPlays(FEntries, FHistory, FIndexMap, 0.0, needle,
        [&](long long daySerial, int dbIdx, double ts, double secs) {
            if (daySerial != targetSerial)
                return;
            auto it = slotMap.find(dbIdx);
            if (it == slotMap.end())
            {
                TPlayEntry item = FEntries[dbIdx];
                item.Count = 1;
                item.TotalPlayTime = secs;
                item.LastPlayDate = ts;
                slotMap[dbIdx] = Out.size();
                Out.push_back(item);
            }
            else
            {
                TPlayEntry& item = Out[it->second];
                item.Count++;
                item.TotalPlayTime += secs;
                if (ts > item.LastPlayDate)
                    item.LastPlayDate = ts;
            }
        });

    std::sort(Out.begin(), Out.end(), [](const TPlayEntry& a, const TPlayEntry& b) {
        if (a.Count != b.Count) return a.Count > b.Count;
        return a.LastPlayDate > b.LastPlayDate;
    });
}

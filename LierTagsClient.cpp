/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "LierTagsClient.h"
#include <winhttp.h>
#include <cstdio>

#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#endif

static std::string WideToUtf8Local(const std::wstring& w)
{
    if (w.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    if (len <= 0) return std::string();
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &out[0], len, NULL, NULL);
    return out;
}

static std::string EscapeJsonUtf8(const std::string& s)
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

namespace
{
class ScopedWinHttp
{
public:
    HINTERNET Handle;
    explicit ScopedWinHttp(HINTERNET h = NULL) : Handle(h) {}
    ~ScopedWinHttp() { if (Handle) WinHttpCloseHandle(Handle); }
    operator HINTERNET() const { return Handle; }
private:
    ScopedWinHttp(const ScopedWinHttp&);
    ScopedWinHttp& operator=(const ScopedWinHttp&);
};
}

TLierTagsResponse SendTrackToLierTags(const std::wstring& Title,
                                      const std::wstring& Artist,
                                      const std::wstring& Album,
                                      const std::wstring& FilePath)
{
    TLierTagsResponse res;

    std::string body = "{";
    body += "\"title\":\"" + EscapeJsonUtf8(WideToUtf8Local(Title)) + "\",";
    body += "\"artist\":\"" + EscapeJsonUtf8(WideToUtf8Local(Artist)) + "\",";
    body += "\"album\":\"" + EscapeJsonUtf8(WideToUtf8Local(Album)) + "\",";
    body += "\"path\":\"" + EscapeJsonUtf8(WideToUtf8Local(FilePath)) + "\"";
    body += "}";

    ScopedWinHttp session(WinHttpOpen(L"PlayCountTracker/5.0",
        WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session)
    {
        res.Win32Error = GetLastError();
        res.Status = LIERTAGS_NOT_RUNNING;
        return res;
    }

    WinHttpSetTimeouts(session, 1500, 1500, 2000, 2000);

    ScopedWinHttp connect(WinHttpConnect(session, L"127.0.0.1", 8766, 0));
    if (!connect)
    {
        res.Win32Error = GetLastError();
        res.Status = LIERTAGS_NOT_RUNNING;
        return res;
    }

    ScopedWinHttp request(WinHttpOpenRequest(connect, L"POST", L"/api/import",
        NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, 0));
    if (!request)
    {
        res.Win32Error = GetLastError();
        res.Status = LIERTAGS_NOT_RUNNING;
        return res;
    }

    const wchar_t* headers = L"Content-Type: application/json; charset=utf-8\r\n";
    BOOL sent = WinHttpSendRequest(request, headers, (DWORD)wcslen(headers),
        (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0);
    if (!sent)
    {
        res.Win32Error = GetLastError();
        res.Status = LIERTAGS_NOT_RUNNING;
        return res;
    }

    if (!WinHttpReceiveResponse(request, NULL))
    {
        res.Win32Error = GetLastError();
        res.Status = LIERTAGS_NOT_RUNNING;
        return res;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX))
    {
        res.HttpCode = statusCode;
    }

    res.Status = (statusCode >= 200 && statusCode < 300) ? LIERTAGS_OK : LIERTAGS_HTTP_ERROR;
    return res;
}

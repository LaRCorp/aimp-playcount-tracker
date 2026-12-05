/*
 * PlayCount Tracker - Play count and listening analytics plugin for AIMP
 * Copyright (C) 2026 LaRevole
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LierTagsClientH
#define LierTagsClientH

#include <windows.h>
#include <string>

enum TLierTagsResult
{
    LIERTAGS_OK = 0,
    LIERTAGS_NOT_RUNNING = 1,
    LIERTAGS_HTTP_ERROR = 2
};

struct TLierTagsResponse
{
    TLierTagsResult Status;
    DWORD HttpCode;
    DWORD Win32Error;

    TLierTagsResponse()
        : Status(LIERTAGS_NOT_RUNNING)
        , HttpCode(0)
        , Win32Error(0)
    {
    }
};

TLierTagsResponse SendTrackToLierTags(const std::wstring& Title,
                                      const std::wstring& Artist,
                                      const std::wstring& Album,
                                      const std::wstring& FilePath);

#endif

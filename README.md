# PlayCount Tracker for AIMP

> **[Читать на русском](README.ru.md)**

**PlayCount Tracker** is a native C++ / Win32 plugin for **AIMP** (x86 & x64) that tracks accurate track play counts, real listening duration, skips, and chronological playback history, with full backward compatibility with earlier `PlayCount.dat` databases (`PLDB` v1 & `PLD2` v2).

- **Author:** LaRevole
- **License:** [GNU General Public License v3.0 (GPL-3.0-or-later)](LICENSE)
- **Target API:** AIMP SDK v6.00 (compatible with AIMP 5.40+ / 6.x, 32-bit & 64-bit)

---

## Key Features

### Accurate Playback Tracking
- **Pause- & Seek-Immune Timer:** Measures actual time spent in `PLAYING` state (`GetTickCount64`), avoiding false counts when paused or scrubbing through a track.
- **Flexible Counting Rules:** Configurable minimum listening threshold in seconds (`MinSeconds`, default `15s`) and/or percentage (`MinPercent`, default `50%`) combined via `OR` or `AND` mode, with a safety floor (`5s`, or `80%` of duration for short tracks under 5s).
- **Skip & Partial Time Tracking:** Optionally tracks skips (`>= 3s` listened before stopping/switching) and accumulates partial listening duration even for unfinished tracks.
- **Consecutive Repeats & Internet Radio:** Toggleable repeat counting (`CountRepeats`) and optional internet radio subtrack tracking (`TrackRadio`, stored under `radio://Artist - Title`).
- **Milestone Toast Notifications:** Optional AIMP notification toast at milestone play counts (`10`, `25`, `50`, `100`, `250`, `500`, `750`, ...).
- **Optional File Tag Sync:** Legacy write-back of play count / last-played properties to AIMP's file tag editor (`WriteFileTags`, disabled by default so audio files stay untouched).

### Modern GDI+ Statistics & Analytics Window (`Ctrl+Shift+P`)
- **Custom Borderless GDI+ Chrome:** Frameless resizable window (`WM_NCHITTEST` / `WM_NCCALCSIZE`) with a flat GDI+ title bar, vector 16×16 plugin icon, custom theme toggle, minimize, maximize/restore, and close buttons.
- **Dashboard Summary Cards:** 4 rounded GDI+ KPI cards with soft shadows and vector icons at the top of the window: **Total Played**, **Total Time** (hours), **Average Track** (minutes), and **Favorite Artist**.
- **Dark & Light Themes:** Switch seamlessly between **Dark** (`#1E1E1E` / `#252526` / `#8B0000`) and **Light** themes via the title bar button or AIMP Options; all GDI+ cards, tabs, `ListView`, and heatmap calendar redraw dynamically.
- **Animated Pill-Shaped Tabs (`5` Views):**
  - **Tracks:** Ranked list with audio format badges (`MP3`, `FLAC`, `WAV`, `OGG`, `OPUS`, `M4A`, `NET`), Artist — Title with subtle bottom progress strip, Album, Plays, **Listened %** (`%` progress bar computed on the fly from `TotalPlayTime / Duration`), Skips, Listen Time, Length, and Last Played (`DD.MM.YYYY`).
  - **Artists:** Aggregated tracks count, total plays, total listening time, average plays per track, and last played date.
  - **Albums:** Artist — Album aggregation with track counts, plays, listening time, and last played date.
  - **History:** Chronological log of play and skip events (`PLH1`) with **Custom Date Range** pickers (`From` / `To`) in addition to period presets.
  - **Activity (GDI+ Calendar):** Flicker-free double-buffered FACEIT / GitHub-style 53-week × 7-day (`Mon–Sun`) daily contribution calendar in Dark and Light palettes with clear month headers (`Jan`–`Dec`), weekday axis, today marker, `PLH1` + legacy `LastPlayDate` fallback, custom GDI+ hover tooltip with full date & play count, and click-to-filter tracks played on that exact date.
- **Styled Virtual `ListView`:** Custom GDI+ column headers (`Segoe UI`, 10pt), zebra-striped rows, hover row highlight (`#3A3A3A` in dark mode), and 50% `#8B0000` selection blend.
- **Period Filter:** `All Time`, `Today`, `Last 7 Days`, `Last 30 Days`, `Last Year` (+ `Custom Range` in History).
- **Live Debounced Search & Sorting:** Filter by artist, title, album, genre, or path across tabs; click column headers to sort; double-click tracks to play or double-click artists/albums to drill down.
- **Context Menu Actions:** Play track directly in AIMP, add to active playlist, open containing folder in Explorer, **Send to LierTags** (`POST http://127.0.0.1:8766/api/import` via WinHTTP), edit play count manually, or remove an entry.
- **Top-50 & Smart Playlists:** Generate a **Top-50** playlist, an artist/album playlist, or a **Smart Playlist** (*Forgotten Hits*, *Top of the Month*, *New Additions*) directly inside AIMP via `IAIMPServicePlaylistManager`.
- **Tools & Data Maintenance:**
  - Export **HTML Report** (self-contained dark/light report with summary cards, inline SVG Top-10 chart, and Top-50 tracks table, opened automatically in the browser)
  - Export full database to **CSV (UTF-8 with BOM)** or **JSON**
  - **Sync from AIMP Music Library** (`IAIMPServiceMusicLibrary`) to import missing metadata and existing ML play counts (keeps `max(local, ML)`)
  - **Signature-Based Relinking & Deduplication:** Automatically tracks moved or modified files (renamed, retagged, download site tags stripped) using canonical tag & filename + duration signatures, counting them together seamlessly during playback, load, or via Tools -> Merge Moved Duplicates
  - **Relink Moved Files** (automatic smart relink by folder/filename + duration, or manual folder scan)
  - **Clean Missing Files** (removes dead local entries while preserving remote/radio schemes)
  - Manual backup & full reset

### Native AIMP Integration
- **AIMP Options Dialog (`Settings -> Plugins -> PlayCount Tracker`):** All settings live natively in AIMP Options and persist in AIMP's config service (`PlayCountTracker\*`).
- **Bilingual UI (English & Russian):** Automatically follows AIMP UI language (`IAIMPServiceMUI`) or Windows UI language, with manual override (`Auto` / `English` / `Russian`).
- **Menus & Hotkeys:** Accessible from AIMP `Utilities -> PlayCount Tracker — Statistics`, playlist item context menu (`Show Track PlayCount Stats`), Plugins settings button, and customizable hotkey (`Ctrl+Shift+P` by default).

---

## Database & Backward Compatibility

The database is stored in AIMP's profile directory:
```text
%APPDATA%\AIMP\PlayCount.dat
```

- **Zero-Loss Upgrade Migration:**
  - Reads legacy `PLDB` (v1) and `PLD2` (v2) files transparently and migrates them to **`PLD3` (v3)** + trailing `PLH1` history block.
  - Before writing the first converted `PLD3` file, automatically preserves a one-time legacy backup (`PlayCount.dat.v1.bak` or `PlayCount.dat.v2.bak`).
  - Performs **atomic writes** (temp file + `FlushFileBuffers` + `MoveFileExW` with write-through) and keeps a rolling `PlayCount.dat.bak` fallback that recovers automatically if the primary file is ever damaged.
  - Unicode-safe path normalization (`CharLowerBuffW`) prevents duplicate entries when file paths differ only by slash direction or Cyrillic/Unicode casing (merging duplicate counts cleanly on load).

---

## Installation

### Recommended: AIMP Add-on Package (`.aimppack`)
1. Download `PlayCountPlugin.aimppack` from [GitHub Releases](https://github.com/LaRCorp/aimp-playcount-tracker/releases).
2. Open AIMP -> **Preferences (`Ctrl+P`) -> Plugins -> Install...**.
3. Select `PlayCountPlugin.aimppack` and restart AIMP if prompted.

> **Upgrading from an older manual install (`Plugins\PlayCountPlugin\PlayCountPlugin.dll` without `x64\`):**  
> On 64-bit AIMP, if an older 64-bit `PlayCountPlugin.dll` was manually placed directly in the plugin root folder and is currently loaded by AIMP, Windows locks it while AIMP is running. In that case, close AIMP completely and either install after closing/removing the old DLL or extract the matching architecture DLL directly into `Plugins\PlayCountPlugin\PlayCountPlugin.dll`.

Your existing `%APPDATA%\AIMP\PlayCount.dat` is preserved and automatically backed up on first save.

---

## Building from Source

### Prerequisites
- **AIMP SDK** (v6.00+ C++ headers, available from [aimp.ru](https://www.aimp.ru/))
- **Compiler (choose one):**
  - Visual Studio 2022 / 2026 (or VS Build Tools) with C++ x86/x64 toolset & Windows SDK (for MSVC `build_msvc.bat`)
  - MinGW-w64 / MSYS2 `g++` + `windres` (for `Makefile`)

### SDK Placement
Place the downloaded AIMP SDK directory in one of these locations (or point `AIMP_SDK` to it):
- `../SDK` (alongside the cloned repository folder)
- `./SDK` (inside the repository root, ignored by `.gitignore`)
- Or set environment variable `AIMP_SDK=C:\Path\To\AIMP_SDK`

### Build with MSVC (x64 + x86 + `.aimppack`)
```bat
build_msvc.bat
```
Outputs:
- `PlayCountPlugin.dll` & `build\x64\PlayCountPlugin.dll` (64-bit)
- `build\x86\PlayCountPlugin.dll` (32-bit)
- `PlayCountPlugin.aimppack` (installable AIMP package containing both architectures)

### Build with MinGW (`Makefile`)
```sh
make
# or with explicit SDK path:
make AIMP_SDK=/path/to/AIMP_SDK
```

---

## Project Structure
- `PlayCountPlugin.h/.cpp` — AIMP plugin lifecycle, message hook, player/config/MUI/menu/action/ML/playlist integration
- `PlayCountDatabase.h/.cpp` — Thread-safe database (`PLDB`/`PLD2`/`PLD3` + `PLH1`), atomic persistence, relink, analytics, smart playlists, CSV/JSON/HTML export
- `PlayCountDialog.h/.cpp` — Custom borderless GDI+ statistics window with dashboard cards, animated pill tabs, custom-drawn virtual `ListView` & header, date-range filter, smart playlist dialog, context & tools menus, and double-buffered heatmap host
- `PlayCountTheme.h` — Dark & Light theme palettes, GDI+ rounded rect/icon helpers, and audio format badge styling
- `HeatmapRenderer.h/.cpp` — Native GDI+ 53-week × 7-day daily activity calendar renderer (Dark & Light themes) with month/weekday axes, tooltip, and hit-testing
- `LierTagsClient.h/.cpp` — WinHTTP local API client (`http://127.0.0.1:8766/api/import`) for LierTags integration
- `PlayCountOptionsFrame.h/.cpp` — Native AIMP `IAIMPOptionsDialogFrame` settings page (including UI language and Dark/Light theme)
- `PlayCountSettings.h` — Settings structure and bounds validation
- `PlayCountPlugin.def` / `PlayCountPlugin.rc` — DLL export (`AIMPPluginGetHeader`) and Win32 `VERSIONINFO` resource
- `build_msvc.bat` / `Makefile` — Multi-arch MSVC packager and MinGW build script

---

## License

This plugin is free software: you can redistribute it and/or modify it under the terms of the **GNU General Public License v3.0 or later** — see the [LICENSE](LICENSE) file for details.

> **Note on AIMP SDK:** The AIMP SDK headers are copyrighted by Artem Izmaylov ([aimp.ru](https://www.aimp.ru/)) and are not redistributed in this repository; fetch the SDK separately when building from source.


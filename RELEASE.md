# PlayCount Tracker v3.1.0

## English

### New in v3.1.0
- **Native GDI+ Daily Activity Calendar (`Activity` tab):**
  - FACEIT / GitHub-style 53-week × 7-day (`Mon–Sun`) daily contribution calendar rendered via Windows GDI+ (`HeatmapRenderer` + DIB back buffer + `BitBlt`) with zero flicker and zero 16ms polling timers (redraws only on resize, data update, or hovered cell change).
  - Clear calendar orientation: labeled month headers (`Jan`–`Dec` + `'YY` year marker), full `Mon–Sun` weekday axis with subtle hover/month boundary cues, highlighted today cell border, legend, and peak-day summary.
  - Dark `#252526` card on `#1E1E1E` background with 5-level dark-red intensity scale (`#2D2D2D`, `#4A1A1A`, `#6E1212`, `#8B0000`, `#D32F2F`) and rounded square corners (`GraphicsPath::AddArc`).
  - **Backward-compatible data aggregation:** combines timestamped `PLH1` play events with `LastPlayDate` fallback for tracks migrated from `PLDB`/`PLD2` without prior history logs, and dynamically obeys the top **Period** and **Search** filters.
  - **Custom Dark GDI+ Tooltip & Click-through:** hovering any square shows the exact date (weekday, day, month, year, and `(today)` tag) and play count; clicking any recorded day opens the **Tracks** tab filtered to tracks listened on that exact date.
- **C++20 Build Support:** Both `build_msvc.bat` (`/std:c++20`) and `Makefile` (`-std=c++20`) updated with `gdiplus` linkage, plus `VERSIONINFO` bumped to `3.1.0.0`.

### Highlights & Backward Compatibility (from v3.0.0)
- Transparent migration of `PLDB` (v1) and `PLD2` (v2) `PlayCount.dat` databases to `PLD3` + `PLH1` with automatic `.v1.bak`/`.v2.bak` backups, atomic writes (`FlushFileBuffers` + `MoveFileExW`), rolling `.bak` recovery, and Unicode path deduplication.
- Configurable counting rules, skip & partial listen tracking, AIMP Options page integration, Music Library sync, moved-file relink, CSV/JSON export, and multi-arch `.aimppack` (`x86` + `x64`).

---

## Русский

### Новое в v3.1.0
- **Нативный дневной календарь активности на GDI+ (вкладка «Активность»):**
  - Сетка в стиле FACEIT / GitHub на 53 недели × 7 дней (`Пн–Вс`) с двойной буферизацией в память (`Gdiplus::Bitmap` / DIB + `BitBlt`) без мерцания и без опроса каждые 16 мс (перерисовка происходит только при изменении данных, размера окна или наведении на другую ячейку).
  - Понятная навигация по времени: подписи месяцев сверху (`Янв`–`Дек` с годом при смене года), все дни недели (`Пн–Вс`) слева, разделители границ месяцев, выделенная рамка для сегодняшнего дня, легенда и сводка самого активного дня.
  - Современный тёмный стиль (`#1E1E1E` / `#252526`), скруглённые ячейки (`GraphicsPath::AddArc`), 5 уровней интенсивности в тёмно-красной палитре (`#2D2D2D`, `#4A1A1A`, `#6E1212`, `#8B0000`, `#D32F2F`).
  - **Совместимость со старыми базами:** учитывает события из истории `PLH1` и использует `LastPlayDate` в качестве фоллбэка для треков, перенесённых из `PLDB`/`PLD2`; реагирует на верхние фильтры **Период** и **Поиск**.
  - **Собственный тёмный GDI+ тултип и клик по дню:** при наведении показывает полную дату (день недели, число, месяц, год) и количество прослушиваний; клик по дню открывает вкладку «Треки», отфильтрованную по этой дате.
- **Поддержка C++20:** `build_msvc.bat` (`/std:c++20`) и `Makefile` (`-std=c++20`) переведены на C++20 с линковкой `gdiplus`, версия в ресурсах DLL обновлена до `3.1.0.0`.

### Установка
- **Через пакет AIMP:** в `Настройки -> Плагины -> «Установить...»` выберите **`PlayCountPlugin.aimppack`** (содержит x86 и x64).
- **При обновлении вручную:** предварительно закройте AIMP, затем замените `Plugins\PlayCountPlugin\PlayCountPlugin.dll` (или удалите старый root-файл при переходе на `.aimppack`).

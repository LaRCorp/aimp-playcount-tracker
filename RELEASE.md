# PlayCount Tracker v4.0

## English

### New in v4.0
- **Signature-Based Track Matching & Deduplication:**
  - **Canonical Metadata Signatures:** Normalizes Artist and Title using Unicode-aware lowercase (`CharLowerBuffW` + `IsCharAlphaNumericW`), Cyrillic `ё` -> `е`, quote elision (`l'amour` -> `lamour`, `don't` -> `dont`), dash/hyphen normalization (`‐`, `–`, `—` -> `-`), stripping website watermark tags (`(hitmo.net)`, `(hitmos.fm)`, `[soundvor.ru]`, `[drivemusic.me]`, etc.), `(feat. ...)` variations, and leading track numbers.
  - **Canonical Filename Signatures:** Extracts clean song basenames, strips trailing download IDs (e.g. `_66802973`), and copy numbers (` (1)`, ` (2)`), matching moved or retagged tracks.
  - **Duration Verification:** Combines signatures with duration matching ($\pm 2.0$s tolerance) to guarantee zero false positives.
  - **Seamless Runtime Relinking on Playback:** When a moved or renamed track starts playing (`OnStreamStart`), the plugin detects its existing database entry by signature, relinking it to the new URI and preserving all previous play counts, skips, listening time, and history events without resetting to 1.
  - **Automatic Duplicate Merging (`EnsureEntry` & `ConsolidateDuplicates`):** Consolidates fragmented duplicate entries (both missing and live) into unified primary records upon database load (`Load()`), playback, or via **Tools -> Merge Moved Duplicates (Auto)**.
  - **History Remapping:** Automatically remaps chronological playback history events (`PLH1`) from merged or relinked URIs to the primary URI, keeping activity calendars and analytics 100% accurate.

### Previous Highlights
- **Native GDI+ Daily Activity Calendar (`Activity` tab):** FACEIT / GitHub-style 53-week × 7-day daily activity calendar with 5-level dark red theme, dark tooltip, and click-to-filter.
- **Zero-loss migration:** Full backward compatibility with earlier `PLDB` (v1) and `PLD2` (v2) databases, atomic saves with `.bak` recovery.
- Multi-arch support (`x86` & `x64`) packaged in installable `.aimppack`.

---

## Русский

### Новое в v4.0
- **Сигнатурная деривация и объединение изменённых/перемещённых треков:**
  - **Канонические сигнатуры метаданных:** Полная нормализация исполнителя и названия с Юникод-поддержкой (`CharLowerBuffW` + `IsCharAlphaNumericW`), заменой `ё` $\rightarrow$ `е`, элизией апострофов (`l'amour` $\rightarrow$ `lamour`, `don't` $\rightarrow$ `dont`), нормализацией всех видов тире и кавычек, очисткой меток сайтов (`(hitmo.net)`, `(hitmos.fm)`, `[soundvor.ru]`, `[drivemusic.me]`), вариаций `(feat. ...)` и начальных номеров треков.
  - **Канонические сигнатуры файлов:** Очистка подчеркиваний, удаление хэшей скачивания в конце имен (например, `_66802973`) и суффиксов копий (` (1)`, ` (2)`).
  - **Проверка длительности:** Сигнатуры сверяются с длительностью трека с допуском $\pm 2.0$ сек для исключения ложных срабатываний.
  - **Автоматическая перепривязка при воспроизведении:** При запуске перемещённого или переименованного файла (`OnStreamStart`) плагин мгновенно находит существующую запись в базе по сигнатуре, связывает её с новым путём и продолжает счёт, не сбрасывая прослушивания на 1.
  - **Автоматическое слияние дубликатов:** При запуске базы (`Load()`), во время воспроизведения (`EnsureEntry`) или через меню **«Инструменты ▾ -> Объединить перемещённые дубликаты»** все разрозненные дубликаты трека объединяются в одну запись (суммируются прослушивания, скипы, время и обновляются даты).
  - **Перепривязка истории:** Детальная история прослушиваний (`PLH1`) автоматически перенаправляется на актуальный путь, благодаря чему график активности и календарь полностью сохраняют данные.

### Установка и обновление
- **Через пакет AIMP:** в `Настройки -> Плагины -> «Установить...»` выберите **`PlayCountPlugin.aimppack`** (содержит x86 и x64).
- **Вручную:** закройте AIMP и замените `Plugins\PlayCountPlugin\PlayCountPlugin.dll` на актуальную версию из `build\x64\PlayCountPlugin.dll`.

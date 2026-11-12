# PlayCount Tracker v3.0.0

## English

Major upgrade to **PlayCount Tracker** with full backward compatibility for existing `PlayCount.dat` (`PLDB` v1 & `PLD2` v2) databases.

### Highlights
- **Zero-Loss Migration & Reliability:** Reads legacy `PLDB` (v1) and `PLD2` (v2) databases transparently, preserves one-time `.v1.bak` / `.v2.bak` backups before converting to `PLD3` + `PLH1` history, writes atomically via temp file + `FlushFileBuffers` + `MoveFileExW`, and recovers automatically from rolling `.bak` backups.
- **Unicode Path Normalization:** Fixes Cyrillic/Unicode case deduplication via `CharLowerBuffW` and merges duplicate entries on load.
- **Accurate Listen Tracking:** Measures real `PLAYING` time only (pause/seek immune), supports partial listen accumulation, skips (`>= 3s`), consecutive repeat toggle, internet radio subtracks, and milestone toast notifications (`10`, `25`, `50`, `100`, `250`, `500`...).
- **Redesigned Dark Statistics Window (`Ctrl+Shift+P`):** Virtual `ListView` with **Tracks**, **Artists**, **Albums**, and **History** tabs, period filters (`All Time`, `Today`, `Last 7 Days`, `Last 30 Days`, `Last Year`), debounced search, column sorting, double-click play/drill-down, and **Create Top-50 Playlist**.
- **Maintenance & Export Tools:** UTF-8 BOM CSV & JSON export, AIMP Music Library sync, moved-file relinking (smart auto + folder scan), missing-file cleanup, manual backup, and reset.
- **Native AIMP Integration:** Options page inside `Settings -> Plugins -> PlayCount Tracker` (`IAIMPServiceConfig`), auto RU/EN MUI detection, Utilities & Playlist context menus, and Win32 `VERSIONINFO` metadata (`Author: LaRevole`, `GPL-3.0-or-later`).
- **Multi-Arch Package:** `PlayCountPlugin.aimppack` includes both **32-bit (x86)** and **64-bit (x64)** binaries.

### Installation
- **Recommended:** In AIMP, go to `Preferences -> Plugins -> Install...` and select **`PlayCountPlugin.aimppack`**.
- **Updating an older manual install:** Close AIMP completely first if an older `Plugins\PlayCountPlugin\PlayCountPlugin.dll` is already present in the plugin root folder, then install `.aimppack` (or replace `PlayCountPlugin.dll` directly).

---

## Русский

Крупное обновление **PlayCount Tracker** с полной обратной совместимостью существующих баз `PlayCount.dat` (`PLDB` v1 и `PLD2` v2).

### Что нового
- **Безопасная миграция и надёжность:** прозрачное чтение старых баз `PLDB` (v1) и `PLD2` (v2), однократный авто-бэкап `.v1.bak` / `.v2.bak` перед обновлением до `PLD3` + истории `PLH1`, атомарная запись (`FlushFileBuffers` + `MoveFileExW`), скользящий бэкап `.bak` с автовосстановлением при повреждении.
- **Корректная нормализация путей:** нормализация регистра Unicode/кириллицы (`CharLowerBuffW`) и объединение дубликатов при загрузке.
- **Точный подсчёт:** таймер активного воспроизведения (устойчив к паузам и перемотке), настраиваемый порог (`MinSeconds` / `MinPercent`, режим `OR` / `AND`), учёт пропусков (`>= 3` сек) и неполного времени, настройка повторов, подтреков интернет-радио и юбилейные уведомления (`10`, `25`, `50`, `100`, `250`, `500`...).
- **Обновлённое тёмное окно статистики (`Ctrl+Shift+P`):** 4 вкладки (**Треки**, **Исполнители**, **Альбомы**, **История**), фильтр по периоду (`За всё время`, `Сегодня`, `За 7 дней`, `За 30 дней`, `За год`), мгновенный поиск, сортировка, двойной клик для запуска/фильтрации, кнопка **Плейлист Топ-50**.
- **Инструменты и экспорт:** экспорт в CSV (UTF-8 BOM) и JSON, синхронизация с фонотекой AIMP, перепривязка перемещённых файлов (авто и по папке), очистка отсутствующих записей.
- **Интеграция с AIMP:** страница настроек в `Настройки -> Плагины -> PlayCount Tracker` (`IAIMPServiceConfig`), автоопределение языка (RU/EN), пункты меню в Утилитах и контекстном меню плейлиста, ресурсы `VERSIONINFO` (`LaRevole`, `GPL-3.0-or-later`).
- **Мультиархитектурный пакет:** `PlayCountPlugin.aimppack` содержит сборки **x86** и **x64**.

### Установка
- **Обычная установка:** в AIMP откройте `Настройки -> Плагины -> «Установить...»` и выберите **`PlayCountPlugin.aimppack`**.
- **Если плагин уже был установлен вручную старой DLL:** предварительно полностью закройте AIMP перед заменой файла `Plugins\PlayCountPlugin\PlayCountPlugin.dll` (или удалите старый root-файл при переходе на `.aimppack`).


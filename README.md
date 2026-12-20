# Burnout Paradise Remastered — Android Native Port (`v2.0.0`)

[![Telegram](https://img.shields.io/badge/Telegram-@lshkports-26A5E4?style=for-the-badge&logo=telegram&logoColor=white)](https://t.me/lshkports)

[English](#english) | [Русский](#русский)

---

## English

A fork of [nx2android](https://github.com/shirai91/nx2android) (MIT License) with a custom Android launcher, adaptive touch HUD, and automatic GPU/CPU detection (Snapdragon Adreno / MediaTek Mali) for **Burnout Paradise Remastered** (`0100DBF01000A000`).

> [!IMPORTANT]
> **No game files or decryption keys are included.** You must dump `RomFS` from your own legally owned copy of the game. `prod.keys` does **not** need to be placed on your phone — it is only required once on PC when extracting `RomFS`.

### System Requirements
- **OS:** Android 12+ (`arm64-v8a` / 64-bit only; APK `minSdkVersion` is 29, native `libdmhost.so` is built against NDK API 31).
- **RAM:** 6 GB+ (8 GB+ recommended).
- **GPU:** Vulkan 1.1+ (Adreno 6xx/7xx/8xx or MediaTek Mali with PanVK / System Vulkan).
- **Verified Performance:** **60 FPS** at `720p` max settings on **Snapdragon 870 (Adreno 650)** with clean audio (no crackling).

### Installation (Prebuilt APK from Releases)
1. Download `BPR_v2.0.2_ZeroFG.apk` from **Releases** on this repository (`v2.0.2-zerofg`).
   - If you already have the upstream `org.nx2a.bpr` port installed, uninstall it first: this build uses its own signing key, so Android will reject it as an in-place update.
2. Extract `RomFS` from your `.nsp` dump and copy it to your device at:
   `/sdcard/Games/BPR/RomFS`
3. Install the APK, grant storage permission, and launch the game from the launcher.

### What's New in `v2.0.2-zerofg`
- **ZeroFG 1.2.2 frame generation:** configurable in the launcher's **Graphics** tab (Off / 2x / 3x / 4x / Auto).
- **Upstream v2.0.2 base:** based on the public upstream `v2.0.2` native port (save-mirroring, texture/memory-lifetime and stability fixes).

### Frame Generation (ZeroFG)
- Optional **ZeroFG 1.2.2** frame generation in the Vulkan backend, configured in the launcher's **Graphics** tab: preset **Off** (default) / **2x** / **3x** / **4x** / **Auto**, engine **Balanced** (`ReallyZero`) or **Quality** (`Zero`), and cost tier **Low** / **Medium** / **High**.
- Generated pictures are presented before each real frame through the normal swapchain / FSR / overlay / rotation path. The host checks the device's Vulkan 1.1+ formats and enabled features at setup, and a cost guard lowers the multiplier or turns generation off when frames are too slow; unsupported drivers keep frame generation off and log why. `DM_VK_FG`, `DM_VK_FG_MODE`, `DM_VK_FG_TIER`, `DM_VK_FG_BACKEND` and `DM_VK_FG_GUARD` can also be set in `env.txt`.
- ZeroFG is vendored under `nx2android/nxnative/dm/android/third_party/zerofg` from [Orion](https://github.com/GunaCharanTeja/Orion)'s ZeroFG 1.2.2 fork ([ZeroFG upstream](https://github.com/hy300leosquizz-ctrl/ZeroFG), commit `7f77749`), used under **Apache-2.0**; its `LICENSE`, `LICENSE-GPL-2.0`, `ATTRIBUTION.md` and local `NOTICE.md` are kept there. The host's frame-generation glue, snapshot/output rings and pacing are original to this port.

### Building the APK (GitHub Actions)
- The workflow `.github/workflows/build-apk.yml` builds the Vulkan host library (`libdmhost.so`, with ZeroFG) using Android NDK r27c and assembles the launcher APK. Each run uploads the `libdmhost` and `BPR_Unified` artifacts.
- The base APK `BurnoutParadiseRemastered.apk` is not committed. The workflow currently downloads the public upstream base APK (`BPR_v2.0.2_full.apk`) via the repository variable `BASE_APK_URL`. To use a different base APK, override that variable/secret, pass `base_apk_url` when running the workflow manually, or publish a release asset named `BurnoutParadiseRemastered.apk` on this repository. Without a reachable base APK, the host library is still built and the APK step is skipped with a warning.
- The workflow signs with the key stored in the `SIGNING_KEY_JSON` repository secret, so every CI-built APK has the same signature and can update earlier builds.

### Hardware Auto-Detection
- **Snapdragon (Adreno 6xx/7xx):** Turnip (`libvulkan_freedreno.so` / `libvulkan.purple.so`), `GMEM ON`.
- **MediaTek (Dimensity / Mali / Immortalis):** Bundled **PanVK 1.4.363** (`libvulkan_panfrost_jm.so` / `libvulkan_panfrost.so`) with automatic fallback to System Vulkan, plus native Mali fixes (`spv_no_clip`, `dualSrcBlend` fallback, `gralloc_extra`).
- **Adreno 8xx / Others:** System Vulkan / Purple.

### Repository Structure
- `nx2android/` — native host & Vulkan backend (HUD, FSR, shader baker, native render optimizations, Mali/PanVK & Turnip support)
- `launcher/` — Android launcher source code (`org.nx2a.bpr.launcher`)
- `LICENSE` — MIT License (`Copyright (c) 2026 seedds`)

### Credits & Acknowledgements
- **Original port author & engine:** [nx2android](https://github.com/shirai91/nx2android) (`seedds`)
- **MediaTek (Mali) renderer:** huge thanks to **lesad** ([https://github.com/lesad710](https://github.com/lesad710)) for implementing the MTK Vulkan renderer fixes.
- **Frame generation:** [ZeroFG](https://github.com/hy300leosquizz-ctrl/ZeroFG) by hy300leosquizz-ctrl and contributors, via [Orion](https://github.com/GunaCharanTeja/Orion)'s ZeroFG 1.2.2 fork (Apache-2.0; attribution and license files under `nx2android/nxnative/dm/android/third_party/zerofg`).

### Status & Bug Reports
The port is actively developed with AI-assisted engineering. On Snapdragon 870, `720p` max settings run at 60 FPS with clean audio; device-specific quirks may still occur on other SoCs.

When reporting bugs via GitHub Issues or Telegram, please include your **phone model / SoC** and attach the **log** (or use the built-in **Extra Logs** mode in the launcher).

### Community & Updates
- **Telegram:** [@lshkports](https://t.me/lshkports) — releases, devlogs, and test builds.

---

## Русский

Форк [nx2android](https://github.com/shirai91/nx2android) (MIT License) с кастомным Android-лаунчером, адаптивным сенсорным HUD и автоопределением GPU/CPU (Snapdragon Adreno / MediaTek Mali) для **Burnout Paradise Remastered** (`0100DBF01000A000`).

> [!IMPORTANT]
> **Игровые файлы и ключи в репозиторий не включены.** Для запуска требуется `RomFS` из вашей собственной легальной копии игры. `prod.keys` на телефон копировать не нужно — он нужен только один раз при извлечении `RomFS` на ПК.

### Системные требования
- **ОС:** Android 12+ (только `arm64-v8a` / 64-bit; в APK указан `minSdkVersion 29`, но нативный `libdmhost.so` собран под NDK API 31).
- **ОЗУ:** от 6 GB (рекомендуется 8 GB+).
- **GPU:** Vulkan 1.1+ (Adreno 6xx/7xx/8xx через Turnip / Purple / системный Vulkan; MediaTek Mali через встроенный PanVK 1.4.363 или системный Vulkan).
- **Проверено на практике:** на **Snapdragon 870 (Adreno 650)** в `720p` на максимальных настройках стабильные **60 FPS**, звук чистый без хрипов.

### Установка (готовый APK из Releases)
1. Скачайте `BPR_v2.0.2_ZeroFG.apk` в разделе **Releases** этого репозитория (`v2.0.2-zerofg`).
   - Если у вас уже установлен оригинальный порт `org.nx2a.bpr`, сначала удалите его: эта сборка подписана собственным ключом, поэтому Android не установит её поверх старой версии.
2. Извлеките `RomFS` из вашего `.nsp` и поместите на устройство по пути:
   `/sdcard/Games/BPR/RomFS`
3. Установите APK, выдайте доступ к хранилищу и запустите игру через лаунчер.

### Что нового в `v2.0.2-zerofg`
- **Генерация кадров ZeroFG 1.2.2:** настраивается во вкладке **Графика** лаунчера (Выкл / 2x / 3x / 4x / Авто).
- **База upstream v2.0.2:** основано на публичной версии нативного порта `v2.0.2` (зеркалирование сохранений, исправления времени жизни текстур/памяти и стабильности).

### Генерация кадров (ZeroFG)
- Опциональная генерация кадров **ZeroFG 1.2.2** в Vulkan-бэкенде, настраивается во вкладке **Графика** лаунчера: пресет **Выкл** (по умолчанию) / **2x** / **3x** / **4x** / **Авто**, движок **Баланс** (`ReallyZero`) или **Качество** (`Zero`) и уровень нагрузки **Низкий** / **Средний** / **Высокий**.
- Сгенерированные кадры выводятся перед каждым реальным кадром через обычный путь swapchain / FSR / оверлей / поворот. При настройке хост проверяет форматы и включённые возможности Vulkan 1.1+, а при слишком медленных кадрах защита снижает множитель или отключает генерацию; на неподходящих драйверах генерация остаётся выключенной с записью причины в лог. Переменные `DM_VK_FG`, `DM_VK_FG_MODE`, `DM_VK_FG_TIER`, `DM_VK_FG_BACKEND` и `DM_VK_FG_GUARD` также можно задать в `env.txt`.
- ZeroFG добавлен в `nx2android/nxnative/dm/android/third_party/zerofg` из форка ZeroFG 1.2.2 проекта [Orion](https://github.com/GunaCharanTeja/Orion) ([оригинальный ZeroFG](https://github.com/hy300leosquizz-ctrl/ZeroFG), коммит `7f77749`) по лицензии **Apache-2.0**; файлы `LICENSE`, `LICENSE-GPL-2.0`, `ATTRIBUTION.md` и локальный `NOTICE.md` сохранены рядом. Обвязка генерации кадров, кольца снимков/выходов и пейсинг в хосте написаны специально для этого порта.

### Сборка APK (GitHub Actions)
- Workflow `.github/workflows/build-apk.yml` собирает Vulkan-хост (`libdmhost.so`, с ZeroFG) через Android NDK r27c и упаковывает APK лаунчера. Каждый запуск прикрепляет артефакты `libdmhost` и `BPR_Unified`.
- Базовый APK `BurnoutParadiseRemastered.apk` не хранится в репозитории. Сейчас workflow скачивает публичный upstream-APK (`BPR_v2.0.2_full.apk`) через переменную репозитория `BASE_APK_URL`. Чтобы взять другой базовый APK, переопределите эту переменную/секрет, укажите `base_apk_url` при ручном запуске или добавьте релизный ассет `BurnoutParadiseRemastered.apk` в этот репозиторий. Если базовый APK недоступен, всё равно собирается `libdmhost.so`, а шаг сборки APK пропускается с предупреждением.
- Workflow подписывает APK ключом из секрета `SIGNING_KEY_JSON`, поэтому все CI-сборки имеют одинаковую подпись и могут обновлять друг друга.

### Автоопределение железа
- **Snapdragon (Adreno 6xx/7xx):** Turnip (`libvulkan_freedreno.so` / `libvulkan.purple.so`), `GMEM ON`.
- **MediaTek (Dimensity / Mali / Immortalis):** Встроенный **PanVK 1.4.363** (`libvulkan_panfrost_jm.so` / `libvulkan_panfrost.so`) с автофоллбэком на системный Vulkan и нативными Mali-фиксами (`spv_no_clip`, фоллбэк `dualSrcBlend`, `gralloc_extra`).
- **Adreno 8xx / прочие:** Системный Vulkan / Purple.

### Структура
- `nx2android/` — нативный хост и Vulkan-бэкенд (HUD, FSR, бейкер шейдеров, нативные оптимизации и поддержка Mali/PanVK и Turnip)
- `launcher/` — исходники Android-лаунчера (`org.nx2a.bpr.launcher`)
- `LICENSE` — MIT License (`Copyright (c) 2026 seedds`)

### Авторы и благодарности
- **Базовый проект и движок порта:** [nx2android](https://github.com/shirai91/nx2android) (`seedds`)
- **Рендер под MediaTek (Mali):** огромная благодарность **lesad** ([https://github.com/lesad710](https://github.com/lesad710)) за доработку Vulkan-рендера под MTK.
- **Генерация кадров:** [ZeroFG](https://github.com/hy300leosquizz-ctrl/ZeroFG) от hy300leosquizz-ctrl и участников, в составе форка ZeroFG 1.2.2 из [Orion](https://github.com/GunaCharanTeja/Orion) (Apache-2.0; файлы лицензий и атрибуции лежат в `nx2android/nxnative/dm/android/third_party/zerofg`).

### Баг-репорты и обратная связь
При баг-репортах в GitHub Issues или Telegram указывайте **модель телефона / процессор** и прикладывайте **лог** (можно снять через встроенный режим **Extra Logs** в лаунчере).

### Telegram-канал
- **Новости, обновления и тестовые сборки:** [@lshkports](https://t.me/lshkports)

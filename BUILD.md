# Build and test the R36S installer

[Українська](#українська) · [Download and install](README.md)

## English

For normal use, [download the complete installer](README.md). The following commands reproduce it from the repository on Linux or WSL using Bash and Python 3.

```bash
python3 -IBS tests/test_setup.py
python3 -IBS package.py
sha256sum dist/*.sh
```

The build fetches the pinned PortMaster MV archive, verifies its SHA-256 and checks each selected member. To build without networking, pass `--archive /path/to/gtavc.zip` using the matching developer input listed in [THIRD_PARTY.md](THIRD_PARTY.md). The tool never reads Steam files. It writes `dist/GTA-Vice-City-R36S.sh` and `dist/SHA256SUMS.txt`. Use `--output another_directory` to keep a previous build.

The shell header reads only the installer ZIP at launch. The engine and additional files follow it in manifest order and are checked individually on first installation. The handheld does not need the network or another archive.

### Browser download

The page in `docs` constructs the same file from a small installer section and the pinned PortMaster MV files. To reproduce the public manifest separately, use `python3 -IBS package.py --site dist/site`. Check the JSON against `docs/v1.2.0.json`. The release page pins its hash, the script length and the final SHA-256 in `docs/index.html`. For a new release, update these values and the version in the page, links and tests. Keep the generated `.sh` local. Only the manifest, page code and published checksums are needed for the download.

Run `node --test tests/test_download.cjs` with Node 22 or newer for the browser assembly tests. To also check the live pinned files, run `R36S_COMPARE_SCRIPT=dist/GTA-Vice-City-R36S.sh node --test tests/test_download.cjs`.

### Rebuild the modules

The reference build used Ubuntu 24.04 under WSL, Python 3.12.3, GCC 13.3.0 for AArch64 and GNU Binutils 2.42. Host tests also need GCC with AddressSanitizer and UndefinedBehaviorSanitizer. The [included headers](src/include) cover SDL2, EGL and OpenGL ES. See [third-party notices](THIRD_PARTY.md).

The Vulkan build needs headers from `libvulkan-dev`, `libshaderc-dev` and `libdrm-dev` plus the corresponding ARM64 shared libraries. The reference build used separate extracted packages.

| Component | Ubuntu headers | Debian ARM64 runtime |
|---|---|---|
| Vulkan | 1.3.275.0-1build1 | `libvulkan1` 1.4.309.0-1 |
| shaderc | 2023.8-1build1 | `libshaderc1` 2025.2-1 |
| DRM | 2.4.125-1ubuntu0.1~24.04.2 | `libdrm2` 2.4.124-2 |

Point `VK_DEV_INCLUDE` at the relevant `usr/include` tree. `VK_ARM64_LIB` must contain `libvulkan.so.1`, `libshaderc.so.1` and `libdrm.so.2`. These are the default paths.

```bash
export VK_DEV_INCLUDE=/usr/include
export VK_ARM64_LIB=/usr/lib/aarch64-linux-gnu
bash test-renderer.sh
bash build.sh --verify
bash build-vulkan.sh --verify
bash build-check.sh --verify
python3 -IBS package.py --base out --output dist/rebuilt
```

Each `--verify` compares the result in `out` byte for byte with the corresponding file in `payload`. Different headers or compilers can change these bytes. For a modified module omit `--verify` from the relevant build command, package using `--base out` and test on the handheld.

### Verification

- The 22 installer tests use synthetic data. They cover language choice and persistence, the EN / УКР indicator, button labels, the FPS hints, rejection of the remaster, both layouts, fallback to OpenGL ES, preservation of user files and exiting the selected game. They also check corrupted and missing components, interrupted setup, ignored external archives, the real shell wrapper and an installation without network access.
- The renderer suite exercises queues, geometry, buffer lifetimes, texture and state caches, data preparation, thermal limits and left-stick centering. Its FPS tests cover 120,000 deadlines, 165 rates, 1,001 counter labels, the three caps, saved state, the Select + X/Y shortcuts, ordinary button actions and avoiding conflicts with exit. Host tests require no GPU.
- For the real data use `--check` before setup and `--verify` afterwards. For device results and the limits of older firmware testing see the [README](README.md).

---

## Українська

Для звичайного встановлення достатньо [готового скрипта й файлів Steam](README.md). Збирати проєкт на консолі не потрібно.

### Пакування з готових модулів

Потрібні Bash і Python 3 у Linux або WSL. Працюй із кореня репозиторію.

```bash
python3 -IBS tests/test_setup.py
python3 -IBS package.py
sha256sum dist/*.sh
```

Збирач на ПК отримує зафіксований архів PortMaster MV, перевіряє SHA-256 і звіряє кожен потрібний файл. Для збірки без мережі вкажи `--archive /шлях/до/gtavc.zip` зі збіркою для розробника з [THIRD_PARTY.md](THIRD_PARTY.md). Збирач не читає файли Steam. У `dist` з’являться `GTA-Vice-City-R36S.sh` і `SHA256SUMS.txt`. Щоб зберегти попередню збірку, вкажи `--output інша_папка`.

Під час запуску скрипт читає лише невеликий блок інсталятора. Рушій і додаткові файли зберігаються в кінці скрипта у визначеній послідовності. Інсталятор перевіряє їх під час першого встановлення. На консолі не потрібні мережа чи окремий архів.

### Завантаження в браузері

Сторінка в `docs` формує такий самий скрипт із коду інсталятора та компонентів PortMaster MV. Команда `python3 -IBS package.py --site dist/site` створить опис для сторінки. Звір його з `docs/v1.2.0.json`. У `docs/index.html` записано SHA-256 опису, розмір і SHA-256 готового файла. У наступному випуску онови ці дані й версію на сторінці, у посиланнях і тестах. Зібраний `.sh` залишається на ПК.

Команда `node --test tests/test_download.cjs` перевіряє збірку в браузері за допомогою Node 22 або новішої версії. Для звірки з поточними файлами на сервері виконай `R36S_COMPARE_SCRIPT=dist/GTA-Vice-City-R36S.sh node --test tests/test_download.cjs`.

### Збірка модулів із коду

Контрольну збірку виконано в Ubuntu 24.04 під WSL. Використано Python 3.12.3, GCC 13.3.0 для AArch64 та GNU Binutils 2.42. Для тестів потрібен також GCC для самого ПК з підтримкою AddressSanitizer і UndefinedBehaviorSanitizer. Заголовки SDL2, EGL і OpenGL ES уже є в [src/include](src/include). Дивись [умови сторонніх компонентів](THIRD_PARTY.md).

Для Vulkan потрібні заголовки `libvulkan-dev`, `libshaderc-dev` і `libdrm-dev`, а також відповідні бібліотеки **для ARM64**. У контрольній збірці використано окремо розпаковані пакети. Їхні файли не входять до релізу.

| Компонент | Заголовки Ubuntu | Бібліотека Debian arm64 |
|---|---|---|
| Vulkan | 1.3.275.0-1build1 | `libvulkan1` 1.4.309.0-1 |
| shaderc | 2023.8-1build1 | `libshaderc1` 2025.2-1 |
| DRM | 2.4.125-1ubuntu0.1~24.04.2 | `libdrm2` 2.4.124-2 |

Задай `VK_DEV_INCLUDE` як шлях до каталогу `usr/include` із цими заголовками. У `VK_ARM64_LIB` вкажи теку з `libvulkan.so.1`, `libshaderc.so.1` і `libdrm.so.2`. Типові шляхи наведено нижче. Якщо вони підходять, змінні можна не задавати.

```bash
export VK_DEV_INCLUDE=/usr/include
export VK_ARM64_LIB=/usr/lib/aarch64-linux-gnu
bash test-renderer.sh
bash build.sh --verify
bash build-vulkan.sh --verify
bash build-check.sh --verify
python3 -IBS package.py --base out --output dist/rebuilt
```

`--verify` порівнює створені файли в `out` з перевіреними файлами в `payload` байт у байт. Інший компілятор чи інші заголовки можуть дати іншу контрольну суму. Для власної модифікації запускай відповідну команду збірки без `--verify` та пакуй з `--base out`. Після зміни коду окремо перевір запуск на R36S.

### Що покривають тести

- `tests/test_setup.py` перевіряє 22 сценарії на штучних файлах. Серед них вибір і збереження мови, індикатор EN / УКР, кнопки підтвердження та скасування, підказки про Select + X, Select + Y і вимкнений Frame Limiter, відхилення ремастера, обидві схеми ярликів, повернення до OpenGL ES, захист даних і вихід лише із запущеної гри. Додатково покриті пошкоджені компоненти, перерване встановлення, сторонні архіви, запуск справжнього скрипта та робота без мережі.
- `test-renderer.sh` перевіряє черги команд, відсікання геометрії, час життя буферів, кеш текстур і параметрів, підготовку даних, термозахист та обробку стіка. Окремий тест перевіряє розрахунок часу для 120 000 кадрів, переходи 60 → UNLIM → 30, 165 значень FPS, 1 001 варіант напису, захист звичайних дій X, Y і Select від випадкового запуску, збереження ліміту й межі індикатора на екрані. Відеочип для цих тестів не потрібен.
- Для перевірки власних даних на консолі перед встановленням запусти скрипт із `--check`, а після встановлення з `--verify`. Ігрові збереження й налаштування не перезаписуються. Виміряні результати на консолі наведено в [README](README.md).

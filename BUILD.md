# Build and test the R36S installer

[Українська](#українська) · [Download and install](README.md)

## English

For a regular installation use the [release script and your own Steam copy](README.md). To package the checked-in modules, use Bash and Python 3 from the repository root in Linux or WSL.

```bash
python3 -IBS tests/test_setup.py
python3 -IBS package.py
sha256sum dist/*.sh
```

The script in `dist` contains setup, controller handling, both renderers, a Vulkan capability probe, launch settings and checksums. The Steam manifest stores only the required paths, sizes and SHA-256 values. Packaging needs neither network access nor game data. To keep a different build in `dist`, use `--output another_directory`.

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

- The 17 installer tests use synthetic data. They cover language choice and persistence, the EN / УКР indicator, button labels, the FPS hints, rejection of the remaster, both layouts, fallback to OpenGL ES, preservation of user files and exiting the selected game.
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

У `dist` з’явиться один файл запуску. У ZIP усередині нього є програми встановлення й керування, два модулі, перевірка Vulkan, параметри запуску та список контрольних сум. У списку Steam збережено лише імена, розміри та SHA-256 потрібних файлів. Пакування працює без гри й без мережі. Скрипт не замінює іншу збірку в `dist`. Для нового варіанта можна вказати `--output інша_папка`.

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

- `tests/test_setup.py` перевіряє 17 сценаріїв на штучних файлах. Серед них вибір і збереження мови, індикатор EN / УКР, кнопки підтвердження та скасування, підказки про Select + X, Select + Y і вимкнений Frame Limiter, відхилення ремастера, обидві схеми ярликів, повернення до OpenGL ES, захист даних і вихід лише із запущеної гри.
- `test-renderer.sh` перевіряє черги команд, відсікання геометрії, час життя буферів, кеш текстур і параметрів, підготовку даних, термозахист та обробку стіка. Окремий тест перевіряє розрахунок часу для 120 000 кадрів, переходи 60 → UNLIM → 30, 165 значень FPS, 1 001 варіант напису, захист звичайних дій X, Y і Select від випадкового запуску, збереження ліміту й межі індикатора на екрані. Відеочип для цих тестів не потрібен.
- Для перевірки власних даних на консолі перед встановленням запусти скрипт із `--check`, а після встановлення з `--verify`. Ігрові збереження й налаштування не перезаписуються. Виміряні результати на консолі наведено в [README](README.md).

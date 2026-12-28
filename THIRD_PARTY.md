# Third-party components

[Українська](#українська)

## English

### Game, engine and handheld port

[Rockstar North](https://ir.take2games.com/static-files/63b50ea9-bc60-4cc8-9cb6-1b7a3718507b#page=1) made the original Grand Theft Auto: Vice City, published by [Rockstar Games](https://store.steampowered.com/app/12110/). The player supplies the classic PC files. The [re3 project and its reVC contributors](https://github.com/nosro1/re3) provide the engine. Its renderer uses [librw by aap and contributors](https://github.com/aap/librw).

The [PortMaster MV source tree](https://github.com/PortsMaster-MV/PortMaster-MV-New/tree/6b01f95ab00cda379192cef71230ad75a044d3c5/ports/gtavc) corresponds to [release 2025-10-07_1242](https://github.com/PortsMaster-MV/PortMaster-MV-New/releases/tag/2025-10-07_1242). The credits below follow the original `gtavc.zip` package.

| Source inside the archive | Credit |
|---|---|
| `gtavc/port.json` | **Orson** is listed as the porter. |
| `gtavc/gtavc.md` | Thanks **halpz**, the **re3** project and **[Nosro1](https://github.com/nosro1/re3)** for porting. |
| `Grand Theft Auto Vice City.sh` | Identifies `nosro1/re3`, branch `miami-sdl2`, as the source of the `reVC` build. |

Archive SHA-256 — `1aeeffbabac1bbe4dab9315c7dc56fdd666159c9f42ec7775576ec8f478ec63d`. The [installer manifest](setup/gtavc.json) lists the 27 selected files with sizes and hashes. The download page fetches the 27 selected files directly from the pinned source into the user's browser. It checks each SHA-256 and the assembled script. The resulting `.sh` includes the engine, initial configuration, supporting data and OpenGL dispatch libraries. The repository stores the assembly instructions, checksums and installer code. It does not mirror the port archive or engine binary. You supply the original Steam game and its audio.

### Libraries and tools

- The PortMaster package supplies `libOpenGL.so.0` and `libGLdispatch.so.0` from [libglvnd](https://github.com/NVIDIA/libglvnd). The engines use SDL2, OpenAL and mpg123.
- The installer uses SDL2 and [SDL_ttf](https://github.com/libsdl-org/SDL_ttf) with the device’s [DejaVu Sans](https://github.com/dejavu-fonts/dejavu-fonts). The launcher reads the SDL controller mapping from the device, including the PortMaster database when available.
- The R36S modules use Khronos OpenGL ES, EGL and Vulkan interfaces. The Vulkan path uses [Shaderc](https://github.com/google/shaderc) and libdrm. The firmware supplies the Mali driver. See [build requirements](BUILD.md#english).

### Included headers

The `src/include` directory contains 58 unmodified headers from the DavOS 12202026 build environment. Each file retains its original notices and license terms.

- [SDL2](src/include/SDL2/SDL.h) by Sam Lantinga and the SDL authors. The headers include the zlib license.
- [KHR/khrplatform.h](src/include/KHR/khrplatform.h) by The Khronos Group Inc. The permission notice is in the file.
- [EGL](src/include/EGL/egl.h), [eglext.h](src/include/EGL/eglext.h), [eglplatform.h](src/include/EGL/eglplatform.h) and [gl3platform.h](src/include/GLES3/gl3platform.h) by The Khronos Group Inc. [Apache License 2.0](src/include/Apache-2.0.txt).
- [GLES3/gl32.h](src/include/GLES3/gl32.h) by The Khronos Group Inc. [MIT license](src/include/MIT-gl32.txt).

This repository excludes game assets and third-party game engine source. Game names indicate compatibility with the respective ports.

---

## Українська

### Оригінальна гра, рушій та порт для консолі

Гру Grand Theft Auto: Vice City створила студія [Rockstar North](https://ir.take2games.com/static-files/63b50ea9-bc60-4cc8-9cb6-1b7a3718507b#page=1), видавець — [Rockstar Games](https://store.steampowered.com/app/12110/). Гравець надає власні класичні файли для ПК. Рушій створили [учасники проєкту re3 та команди reVC](https://github.com/nosro1/re3). Для графіки він використовує [librw від aap та співавторів](https://github.com/aap/librw).

[Вихідні файли PortMaster MV](https://github.com/PortsMaster-MV/PortMaster-MV-New/tree/6b01f95ab00cda379192cef71230ad75a044d3c5/ports/gtavc) відповідають [випуску 2025-10-07_1242](https://github.com/PortsMaster-MV/PortMaster-MV-New/releases/tag/2025-10-07_1242). Авторство наведено за оригінальним пакетом `gtavc.zip`.

| Файл в архіві | Згадка про авторство |
|---|---|
| `gtavc/port.json` | Автором порту вказано **Orson**. |
| `gtavc/gtavc.md` | Зазначено подяку **halpz**, проєкту **re3** та **[Nosro1](https://github.com/nosro1/re3)** за перенесення гри. |
| `Grand Theft Auto Vice City.sh` | Для збірки `reVC` вказано гілку `miami-sdl2` проєкту `nosro1/re3`. |

Контрольна сума SHA-256 архіву — `1aeeffbabac1bbe4dab9315c7dc56fdd666159c9f42ec7775576ec8f478ec63d`. У [списку інсталятора](setup/gtavc.json) наведено перелік потрібних файлів (27), їхні розміри й контрольні суми. Браузер напряму отримує потрібні файли з цієї версії PortMaster MV, перевіряє SHA-256 кожного компонента й готового скрипта. У сформованому `.sh` є рушій, початкові налаштування, допоміжні дані й бібліотеки OpenGL. Репозиторій містить код інсталятора, перелік компонентів і контрольні суми. Сам архів порту та готовий рушій у цьому репозиторії не зберігаються. Оригінальні файли гри та звук користувач бере зі своєї копії Steam.

### Бібліотеки та інструменти

- Пакет порту містить `libOpenGL.so.0` та `libGLdispatch.so.0` з [libglvnd](https://github.com/NVIDIA/libglvnd). Рушії використовують SDL2, OpenAL і mpg123.
- Меню інсталятора використовує SDL2, [SDL_ttf](https://github.com/libsdl-org/SDL_ttf) і доступний на пристрої шрифт [DejaVu Sans](https://github.com/dejavu-fonts/dejavu-fonts). Скрипт запуску читає схему кнопок SDL на консолі, зокрема з бази PortMaster, якщо вона доступна.
- Модулі R36S використовують інтерфейси OpenGL ES, EGL і Vulkan від Khronos. Для Vulkan також потрібні [Shaderc](https://github.com/google/shaderc) і libdrm. Драйвер Mali постачається з прошивкою. Дивись [вимоги для збірки](BUILD.md#українська).

### Стандартні заголовки

Папка `src/include` містить 58 незмінених заголовків із перевіреного середовища збірки для DavOS 12202026. Початкові повідомлення про авторство та умови залишено всередині кожного файла.

- [SDL2](src/include/SDL2/SDL.h), Sam Lantinga та автори SDL. Умови zlib наведені у заголовках.
- [KHR/khrplatform.h](src/include/KHR/khrplatform.h), The Khronos Group Inc. Текст дозволу є у файлі.
- [EGL](src/include/EGL/egl.h), [eglext.h](src/include/EGL/eglext.h), [eglplatform.h](src/include/EGL/eglplatform.h) і [gl3platform.h](src/include/GLES3/gl3platform.h), The Khronos Group Inc. [Apache License 2.0](src/include/Apache-2.0.txt).
- [GLES3/gl32.h](src/include/GLES3/gl32.h), The Khronos Group Inc. [MIT](src/include/MIT-gl32.txt).

Вихідні файли сторонніх рушіїв та ігрові матеріали в репозиторії відсутні. Назви ігор позначають сумісність із відповідними портами.

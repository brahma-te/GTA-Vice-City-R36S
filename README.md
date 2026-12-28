# GTA Vice City for R36S

**[Download GTA-Vice-City-R36S.sh · 19.0 MB](https://brahma-te.github.io/GTA-Vice-City-R36S/?get=1.2.0&lang=en)** · [SHA-256](https://github.com/brahma-te/GTA-Vice-City-R36S/releases/download/v1.2.0/SHA256SUMS.txt) · [Українська](#українська)

## English

**Copy just two items to `ports` on your SD card** — the downloaded `GTA-Vice-City-R36S.sh` and your complete `Grand Theft Auto Vice City` Steam folder. On the R36S, open **Ports** and run the installer. **No internet, separate ZIP or preinstalled game port is needed on the handheld.**

Run classic **GTA Vice City** on a 64-bit R36S using the native **reVC** port and your own PC game files. One shortcut picks Vulkan when it works and falls back to OpenGL ES. You can also install two shortcuts to pick the renderer yourself.

### Credits and acknowledgements

**[brahma-te](https://github.com/brahma-te)** proposed this R36S setup. **ChatGPT (Codex)** implemented the installer, graphics optimizations and hotkeys. 😉

- **Original game** — [Rockstar North](https://ir.take2games.com/static-files/63b50ea9-bc60-4cc8-9cb6-1b7a3718507b#page=1) developed Grand Theft Auto: Vice City. [Rockstar Games](https://store.steampowered.com/app/12110/) published it.
- **Engine and graphics** — the reVC and re3 contributors and [aap and the librw contributors](https://github.com/aap/librw). The port notes also thank **halpz** and the re3 project.
- **Handheld port** — the [PortMaster MV package](https://github.com/PortsMaster-MV/PortMaster-MV-New/releases/tag/2025-10-07_1242) lists **Orson** as porter. Its notes credit **[Nosro1](https://github.com/nosro1/re3)** for porting. Its launcher names the `miami-sdl2` branch of `nosro1/re3` as the build source.

See [the exact package, libraries and credits](THIRD_PARTY.md#english). This is an unofficial R36S project.

### Which copy works?

Use the [classic Steam edition, App ID 12110](https://store.steampowered.com/app/12110/), tested with build **2745**. [The Definitive Edition](https://store.steampowered.com/app/1546990/) uses different data and **will not work**, even if you rename the folder. You supply the original Steam files, including the audio.

### Install on the R36S

1. On your computer, [download the offline installer](https://brahma-te.github.io/GTA-Vice-City-R36S/?get=1.2.0&lang=en). The page fetches and checks the port components in your browser and saves **one `.sh` file**. Wait for 100%. If the browser blocks automatic saving, select **Save .sh**. Your Steam files stay on your device.
2. In Steam, open **Properties → Installed Files → Browse**. Use a clean copy with the original audio. Allow **3.5 GB free** on the games partition before copying. Copy `Grand Theft Auto Vice City` and `GTA-Vice-City-R36S.sh` side by side into `ports`, as shown below. Keep the original file names and copy the entire folder.
3. On the handheld, open **Ports** and launch the installer. Refresh the list if it does not appear. You can do this with Wi-Fi off.
4. Use **← →** for the language and **↑ ↓** for one or two shortcuts. The highlight in **EN | УКР** shows the active installer language. Press **A** or **Start** to confirm, **B** to cancel. After 25 seconds without a direction change, setup accepts the current choice. It starts with one shortcut selected. The game language is separate.
5. Wait a few minutes for copying and verification. With **one shortcut** the game opens immediately. With **two shortcuts** refresh Ports to see `GTA Vice City - Vulkan` and `GTA Vice City - OpenGL ES`. They share saves, settings and the FPS limit. The installer moves inside the game folder.

**Verified offline.** We installed version 1.2.0 in isolated Linux with networking disabled. Both shortcut layouts passed with the unmodified Steam build 2745. The second run preserved the test save, edited controls and FPS limit. The renderer modules are unchanged from 1.1.0. The performance measurements below were recorded on the R36S with DavOS.

```text
ports/
├── GTA-Vice-City-R36S.sh
└── Grand Theft Auto Vice City/
    ├── audio/
    ├── data/
    ├── models/
    └── …
```

| English · two shortcuts | Українська · один ярлик |
|:---:|:---:|
| ![English installer on an R36S](docs/installer-en.png) | ![Український інсталятор на R36S](docs/installer-uk.png) |

### Controls on the R36S

These are the printed buttons on the tested handheld with the supplied profile. **L3 / R3** mean pressing the left / right stick. In menus, **A** confirms and **B** goes back.

| Button | On foot | In a vehicle |
|---|---|---|
| Left stick / D-pad | Move | Steer |
| Right stick | Look or aim where supported | Look where supported |
| A | Sprint / zoom out | Accelerate |
| B | Attack / fire | Fire when available |
| X | Enter vehicle | Get out |
| Y | Jump / zoom in | Brake or reverse |
| L1 | Answer phone | Next radio station |
| R1 | Lock on | Handbrake |
| L2 / R2 | Previous / next weapon | Look left / right |
| L3 | Crouch | Horn |
| R3 | Look behind | Toggle vehicle missions |
| Select | Change camera | Change camera |
| Start | Pause / menu | Pause / menu |

**To remap a button**, open **Options → Controller Setup → Redefine Controls**. Use the D-pad to select an action under **On Foot** or **In Car**. Press **A**, wait for `???` and press the new button. The game saves the change in `reVC.ini`. If you move Fire to a button used for targeting, also assign Target to the old Fire button. The game can remove a conflicting binding. The three launcher shortcuts below stay fixed.

### FPS and exit shortcuts

**Keep the game's own Frame Limiter OFF.** It can hold the game at 30 FPS even in UNLIM. On the built-in controller, hold **Select first**.

| Buttons | What happens |
|---|---|
| **Select + Y** | Toggle the live FPS readout in the upper left. It starts hidden each launch. The first number appears after about half a second, then updates twice a second using roughly the last second of displayed frames. |
| **Select + X** | Cycle **60 → UNLIM → 30 → 60** without restarting. The upper-right label shows the selected limit for two seconds. The default is 60. |
| **Select + Start** | Hold for about one second to quit. Save your progress first. |

UNLIM removes the module's cap. The display still refreshes at about 60 Hz. The limit is saved per game in `fps.mode`. Toggling the readout leaves that file alone. A tap of Select changes the camera on release. The profile filters small vertical drift near the center of the built-in left stick.

### Which renderer should I use?

- **Vulkan** is the first choice on the tested DavOS handheld, especially when driving. It prepares shaders before gameplay and sends frames directly to the display via KMS. Vice City supports both shader creation orders seen in testing.
- **OpenGL ES** works independently of Vulkan. It queues drawing on a separate thread, skips repeated state changes and prepares vehicle and sound data in advance. It is the compatibility option for older firmware.
- **Auto** checks Vulkan at every launch. If required files, the driver or libraries are missing, or a recognized Vulkan startup failure occurs, it switches to OpenGL ES. A manual Vulkan shortcut reports incompatibility. A crash during play does not trigger a restart.

### Performance on a real R36S

**All figures use the maximum graphics profile with two effects disabled, anti-aliasing and motion blur.** Fullscreen 640 × 480, 32-bit color, draw distance 1.8, pedestrian and traffic density 3.4 each, Neo effects, rim lighting, light maps, road gloss and VSync on. In-game Frame Limiter off.

RK3326, Mali-G31, DavOS 12202026, g29p1 driver, classic Steam build 2745, fresh game. Both renderers used the R36S module set to 60 FPS. Measurements count frames shown on the display. The same input sequence can lead to different traffic and routes.

**Version 1.1.0 with the meter on.** A 10-second drive in the Admiral from 49 to 59 s.

| Renderer | Average FPS | Longest frame | Intervals ≥ 50 ms |
|---|---:|---:|---:|
| Vulkan | **58.3** | 50.06 ms | 1 |
| OpenGL ES | **30.8** | 83.43 ms | 33 |

The longer recording (49–91 s) includes a fall into the water and the hospital respawn. The longest gaps were **166.95 ms** on Vulkan and **250.23 ms** on OpenGL ES. Brief stalls can still occur, especially at speed or during transitions. Expect variation across scenes, including dips below 60 FPS.

**Meter overhead.** After the drive, only the meter was toggled. Four 3-second samples per state, shown as hidden → visible, gave Vulkan **59.83 → 59.75**, OpenGL ES **56.92 → 57.33 FPS**. The difference stayed within 1 FPS. The scene was still animated, so this does not establish zero overhead.

**Earlier 1.0.0 measurements** over 10 seconds on the same profile (Vulkan / OpenGL ES) averaged **59.8 / 59.8 FPS** on foot and **57.8 / 28.0 FPS** driving. The meter comparison used only 1.1.0.

**Older firmware.** Both installer layouts were tested on Linux. With 21 libraries from [dArkOSen R36 11112026](https://github.com/djparentx/dArkOSen-R36S/releases) under ARM64 emulation, the engine dependencies resolved and the new OpenGL ES module loaded without Vulkan. Gameplay on that older firmware has not been verified on a physical handheld. OpenGL ES needs ARM64, glibc 2.34 or newer, a compatible Mali driver, SDL2 with KMSDRM and the port’s normal libraries. Setup needs Bash, Python 3, SDL2_ttf and a font with Cyrillic support. The Vulkan probe also checks Mali-G31, Vulkan 1.3, shaderc and shared buffers. Keep the drivers supplied with your firmware.

### Saves, updates and troubleshooting

- Setup creates `ports/r36s_gtavc/`. Saves go in `userfiles/`, settings in `reVC.ini`. Setup applies the profile once, so later changes stick. The original Steam folder and an older `ports/gtavc/` installation stay separate. After verification, you can move the Steam folder off the card and keep it on your PC.
- **Updating from 1.0 or 1.1** — back up `r36s_gtavc/` and its shortcuts on your PC. Move that installation and its old shortcuts out of `ports` before a fresh install. After quitting the new copy, restore only `userfiles/`, `reVC.ini` and, if present, `fps.mode`. Keep the new modules. A single script cannot replace an earlier set of modules in place.
- We verified all **1432 files** in the source Steam copy. Setup checks the **1410 required files**. These include this build’s sound effects, dialogue and radio files. If verification fails, verify the original copy in Steam and recopy the entire folder.
- Check `r36s_gtavc/r36s/launch.log` for the selected renderer and `r36s_gtavc/log.txt` for game errors. If the script was truncated, copy it again. The complete file has **18,991,052 bytes**.
- Optional terminal checks from `ports` are `bash "GTA-Vice-City-R36S.sh" --check` before setup, `--verify` after setup, and `--detect` to show Auto's selection without launching. Add `--lang en` or `--lang uk`. With two shortcuts use, for example, `bash "GTA Vice City - OpenGL ES.sh" --verify`.

[Building and testing](BUILD.md) · [Third-party components](THIRD_PARTY.md)

---

## Українська

**[Завантажити GTA-Vice-City-R36S.sh · 19,0 МБ](https://brahma-te.github.io/GTA-Vice-City-R36S/?get=1.2.0&lang=uk)** · [SHA-256](https://github.com/brahma-te/GTA-Vice-City-R36S/releases/download/v1.2.0/SHA256SUMS.txt) · [English](#english)

**Скопіюй у `ports` на картці лише два елементи** — завантажений `GTA-Vice-City-R36S.sh` і всю папку `Grand Theft Auto Vice City` зі Steam. На R36S відкрий **Ports** та запусти інсталятор. **Консолі не потрібні інтернет, окремий ZIP або попередньо встановлений порт гри.**

Класична **GTA Vice City** для 64-бітної R36S працює на рушії **reVC** з твоїми файлами гри для ПК. Один ярлик сам вибирає Vulkan, а якщо він недоступний, переходить на OpenGL ES. Якщо хочеш вибирати сам, можна встановити два окремі ярлики.

### Автори та подяки

**[brahma-te](https://github.com/brahma-te)** запропонував ідею цього проєкту для R36S. **ChatGPT (Codex)** реалізував інсталятор, графічні оптимізації та комбінації кнопок. 😉

- **Оригінальна гра** — студія [Rockstar North](https://ir.take2games.com/static-files/63b50ea9-bc60-4cc8-9cb6-1b7a3718507b#page=1) розробила Grand Theft Auto: Vice City. Видавець — [Rockstar Games](https://store.steampowered.com/app/12110/).
- **Рушій і графіка** — команда reVC та re3, [aap і співавтори librw](https://github.com/aap/librw). В описі порту також є подяка **halpz** і проєкту re3.
- **Порт для консолі** — у [пакеті PortMaster MV](https://github.com/PortsMaster-MV/PortMaster-MV-New/releases/tag/2025-10-07_1242) автором порту вказано **Orson**. У нотатках за перенесення гри дякують **[Nosro1](https://github.com/nosro1/re3)**. У початковому скрипті запуску вказано гілку `miami-sdl2` проєкту `nosro1/re3`, з якої зібрано рушій.

[Точний випуск, бібліотеки й автори](THIRD_PARTY.md#українська). Це неофіційний проєкт для R36S.

### Яка версія підійде

Бери [класичне видання Steam, App ID 12110](https://store.steampowered.com/app/12110/). Перевірена збірка **2745**. [The Definitive Edition](https://store.steampowered.com/app/1546990/) використовує інші дані й **не підходить**. Перейменування папки не допоможе. Використовуй власну копію зі Steam з оригінальним звуком.

### Встановлення на R36S

1. На комп’ютері [завантаж автономний інсталятор](https://brahma-te.github.io/GTA-Vice-City-R36S/?get=1.2.0&lang=uk). Сторінка отримає та перевірить компоненти порту в браузері й збереже **один файл `.sh`**. Дочекайся 100%. Якщо браузер блокує автоматичне збереження, натисни **Зберегти .sh**. Файли Steam залишаються на твоєму пристрої.
2. У Steam відкрий **Властивості → Встановлені файли → Огляд**. Потрібна чиста копія з оригінальним аудіо. Перед копіюванням залиш на ігровому розділі картки **3,5 ГБ вільного місця**. Поклади `Grand Theft Auto Vice City` і `GTA-Vice-City-R36S.sh` поруч у `ports`, як на схемі нижче. Скопіюй папку цілком і збережи початкові назви файлів.
3. На консолі відкрий **Ports** і запусти інсталятор. Якщо його немає в меню, онови список ігор. Wi-Fi можна залишити вимкненим.
4. **← →** перемикають мову, **↑ ↓** вибирають кількість ярликів. Індикатор **EN | УКР** підсвічує активну мову інсталятора. **A** або **Start** підтверджує вибір, **B** скасовує. Через 25 секунд без натискання стрілок спрацює поточний вибір. Початковий варіант — один ярлик. Мова гри налаштовується окремо.
5. Копіювання та перевірка займають кілька хвилин. З **одним ярликом** гра одразу запуститься. З **двома ярликами** онови список ігор у Ports. З’являться `GTA Vice City - Vulkan` і `GTA Vice City - OpenGL ES`. Обидва використовують спільні збереження, налаштування та ліміт FPS. Інсталятор переміститься всередину папки гри.

**Перевірено без мережі.** Інсталятор 1.2.0 пройшов чисте встановлення в ізольованому Linux без доступу до інтернету в обох режимах ярликів. Для тесту взято оригінальну збірку Steam 2745. Повторний запуск зберіг тестовий сейв, змінені кнопки й ліміт FPS. Графічні модулі залишилися такими самими, як у 1.1.0. Наведені нижче показники швидкодії виміряно на R36S із DavOS.

```text
ports/
├── GTA-Vice-City-R36S.sh
└── Grand Theft Auto Vice City/
    ├── audio/
    ├── data/
    ├── models/
    └── …
```

[Екран інсталятора українською](docs/installer-uk.png) · [Англійською](docs/installer-en.png)

### Керування на R36S

У таблиці наведено написи на кнопках перевіреної консолі та початкові дії в цьому профілі. **L3 / R3** означають натискання лівого або правого стіка. У меню **A** підтверджує, **B** повертає назад.

| Кнопка | Пішки | У машині |
|---|---|---|
| Лівий стік / хрестовина | Рухатися | Кермувати |
| Правий стік | Огляд або прицілювання, залежно від камери | Огляд, якщо дозволяє камера |
| A | Бігти / віддалити приціл | Газ |
| B | Удар / стрільба | Стріляти, коли це можливо |
| X | Сісти в машину | Вийти з машини |
| Y | Стрибнути / наблизити приціл | Гальмувати або їхати назад |
| L1 | Відповісти на дзвінок | Змінити радіостанцію |
| R1 | Взяти ціль | Ручне гальмо |
| L2 / R2 | Попередня / наступна зброя | Глянути ліворуч / праворуч |
| L3 | Присісти | Сигнал |
| R3 | Озирнутися | Почати або завершити місію на транспорті |
| Select | Змінити камеру | Змінити камеру |
| Start | Пауза / меню | Пауза / меню |

**Щоб змінити кнопку**, відкрий **Options → Controller Setup → Redefine Controls**. Хрестовиною вибери дію у стовпчику **On Foot** (пішки) або **In Car** (у машині). Натисни **A**, дочекайся `???` й натисни потрібну кнопку. Гра збереже зміну в `reVC.ini`. Якщо перенесеш стрільбу на кнопку прицілювання, признач прицілювання на попередню кнопку стрільби. Гра може зняти попереднє призначення із зайнятої кнопки. Три комбінації нижче через меню гри не змінюються.

### Кадри за секунду та вихід

**Залиш Frame Limiter у самій грі вимкненим.** Він може втримувати гру на 30 FPS навіть у режимі UNLIM. На вбудованому контролері спочатку затисни **Select**.

| Кнопки | Дія |
|---|---|
| **Select + Y** | Показати або сховати фактичний FPS угорі ліворуч. На початку кожного запуску лічильник прихований. Перше число з’явиться приблизно через пів секунди. Далі показник оновлюється двічі на секунду за кадрами, показаними приблизно за останню секунду. |
| **Select + X** | Перемкнути ліміт **60 → UNLIM → 30 → 60** без перезапуску. Угорі праворуч на дві секунди з’являється вибраний режим. Початковий ліміт — 60 FPS. |
| **Select + Start** | Утримуй приблизно секунду для виходу. Спочатку збережи гру. |

UNLIM знімає обмеження модуля. Сам екран оновлюється приблизно 60 разів за секунду. Ліміт зберігається окремо для кожної гри у `fps.mode`. Перемикання лічильника не змінює цей файл. Якщо натиснути лише Select, камера перемкнеться після відпускання кнопки. Для вбудованого лівого стіка діє мала мертва зона по вертикалі, щоб персонаж не рухався сам.

### Який режим вибрати

- **Vulkan** дає вищу швидкодію на перевіреній DavOS, особливо за кермом. Він завчасно готує графічні програми й передає готові кадри на дисплей через KMS. Для Vice City підтримуються обидва перевірені порядки створення графічних програм.
- **OpenGL ES** працює незалежно від Vulkan. Він обробляє команди в окремому потоці, пропускає повторні зміни параметрів і завчасно готує дані машин та звукових ефектів. Це варіант для старих прошивок.
- **Автовибір** перевіряє Vulkan під час кожного запуску. Якщо бракує файлів, драйвера чи бібліотек або виникла відома помилка запуску Vulkan, скрипт переходить на OpenGL ES. Окремий ярлик Vulkan попередить про несумісність. Збій посеред гри не перезапускає її автоматично.

### Швидкодія на справжній R36S

**Усі заміри зроблені на максимальних налаштуваннях із двома вимкненими ефектами — згладжуванням і розмиттям руху.** Повний екран 640 × 480, 32 біти, дальність 1,8, щільність пішоходів і транспорту по 3,4. Увімкнені Neo, контурне освітлення, карти світла, блиск дороги та вертикальна синхронізація. Внутрішній Frame Limiter вимкнений.

RK3326, Mali-G31, DavOS 12202026, драйвер g29p1, класична Steam-збірка 2745, нова гра. У двох графічних режимах працював модуль R36S з лімітом 60 FPS. Рахували кадри, які дисплей фактично показав. Навіть за однакових команд трафік і траєкторія відрізняються.

**Версія 1.1.0 з увімкненим лічильником.** Контрольний заїзд на Admiral від 49 до 59 с.

| Режим | Середній FPS | Найдовший кадр | Інтервалів від 50 мс |
|---|---:|---:|---:|
| Vulkan | **58,3** | 50,06 мс | 1 |
| OpenGL ES | **30,8** | 83,43 мс | 33 |

Довший запис (49–91 с) включає падіння авто у воду й повернення героя до лікарні. Найбільша пауза у Vulkan — **166,95 мс**, в OpenGL ES — **250,23 мс**. Короткі зависання можливі, особливо під час швидкої їзди та зміни сцени. Стабільні 60 FPS у кожній сцені не гарантовані.

**Вплив лічильника.** Після заїзду в кожному режимі перемикали лише індикатор. Для кожного стану взяли чотири відрізки по 3 с. Середній FPS із прихованим і видимим лічильником відповідно — Vulkan **59,83 → 59,75**, OpenGL ES **56,92 → 57,33 FPS**. Різниця не перевищила 1 FPS. Рух об’єктів у сцені продовжувався, тож абсолютної відсутності витрат цей тест не доводить.

**Попередні заміри 1.0.0** за 10 с на тому самому профілі (Vulkan / OpenGL ES) — пішки **59,8 / 59,8 FPS**, за кермом **57,8 / 28,0 FPS**. Для порівняння індикатора використано тільки 1.1.0.

**Старі прошивки.** Перевірив обидві схеми встановлення з цією версією скрипта у Linux. В емуляторі ARM64 з 21 бібліотекою [dArkOSen R36 11112026](https://github.com/djparentx/dArkOSen-R36S/releases) завантажувач знайшов залежності рушія, а новий модуль OpenGL ES завантажився без Vulkan. Ігровий процес на фізичній консолі зі старою прошивкою не перевірено. Потрібні ARM64, glibc від 2.34, сумісний драйвер Mali, SDL2 з KMSDRM і штатні бібліотеки порту. Для інсталятора потрібні Bash, Python 3, SDL2_ttf і шрифт із кирилицею. Перевірка Vulkan додатково потребує сумісних Mali-G31, Vulkan 1.3, shaderc та спільних буферів. Залиш драйвери своєї прошивки.

### Збереження, оновлення та допомога

- Скрипт створює `ports/r36s_gtavc/`. Збереження лежать у `userfiles/`, налаштування у `reVC.ini`. Профіль застосовується під час встановлення один раз. Вихідна папка Steam та старий порт у `ports/gtavc/` залишаються окремо. Після перевірки можна забрати вихідну папку Steam із картки й зберігати її на ПК.
- **Оновлення з 1.0 або 1.1.** Зроби на ПК резервну копію `r36s_gtavc/` і відповідних ярликів. Перед чистим встановленням прибери з `ports` попередню копію та її ярлики. Після виходу з нової гри поверни лише `userfiles/`, `reVC.ini` та `fps.mode`, якщо він є. Залиш нові модулі. Проста заміна скрипта не оновлює попередню збірку.
- У вихідній Steam-копії ми перевірили всі **1432 файли**. Скрипт звіряє **1410 потрібних файлів**. До перевірки входять звуки, діалоги й радіостанції цієї версії. Якщо перевірка не проходить, віднови файли у Steam і скопіюй папку заново.
- Обраний графічний режим записано в `r36s_gtavc/r36s/launch.log`, помилки гри шукай у `r36s_gtavc/log.txt`. Якщо файл скопіювався неповністю, перенеси його ще раз. Правильний розмір — **18 991 052 байт**.
- У терміналі з папки `ports` можна виконати `bash "GTA-Vice-City-R36S.sh" --check` до встановлення. Після встановлення параметр `--verify` перевіряє файли, а `--detect` показує вибір автоматичного ярлика без запуску гри. Для вибору мови додай `--lang uk` або `--lang en`. Для двох ярликів підійде `bash "GTA Vice City - OpenGL ES.sh" --verify`.

[Збірка й тести](BUILD.md) · [Сторонні компоненти](THIRD_PARTY.md)

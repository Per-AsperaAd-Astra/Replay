# Replay

A lightweight instant-replay recorder for Windows. It keeps the last few minutes of your screen and sound in a buffer on disk and saves them to an MP4 file when you press a hotkey.

## Features

- Saves the last 5 minutes (1 to 60, configurable) with **Ctrl+Alt+R**
- MP4 output: H.264 (or H.265 for very high resolution and FPS) video and AAC audio
- Up to 8192×4320 and 240 FPS, if the graphics card can handle it
- Records system sound, plus the microphone if enabled
- Hardware video encoding, so CPU and GPU load stays low
- Low RAM use: the buffer is kept on disk, not in memory
- Settings window, no configuration files
- English and Russian interface
- Dark and light themes for the settings window and tray menu
- No third-party libraries, only the Windows API

## Requirements

- Windows 10 or 11
- A graphics card with a hardware H.264 encoder (NVIDIA, AMD or Intel)
- Windows N editions also need the Media Feature Pack
- To build: MinGW-w64 g++ available in `PATH`

## Build

1. Put `replay.cpp`, `settings.h` and `build.bat` in one folder.
2. Exit Replay if it is running.
3. Run `build.bat`. It creates `Replay.exe`.

If the build fails, see `build.log`.

`Replay.exe` is statically linked and can be copied to another PC on its own. A 64-bit compiler produces a 64-bit program.

## Usage

Run `Replay.exe`. Recording starts immediately and an icon appears in the system tray. The settings window opens on the first run.

| Action | How |
|---|---|
| Save the replay | **Ctrl+Alt+R**, or the tray menu |
| Exit without saving | **Ctrl+Alt+Q**, or the tray menu |
| Open the tray menu | Right-click the icon |
| Open settings | Double-click the icon, use the tray menu, or run `Replay.exe` again |
| Toggle the microphone | Tray menu or settings |

Saved files are named `replay_YYYY-MM-DD_HH-MM-SS.mp4`.

To start Replay with Windows, press **Win+R**, enter `shell:startup` and place a shortcut to `Replay.exe` there.

## Settings

| Setting | Default | Range |
|---|---|---|
| Output folder | `Videos\Replays` | any writable folder |
| Temporary files folder | `%TEMP%` | any writable folder; a `ReplayBuffer` subfolder is created inside |
| Save hotkey | Ctrl+Alt+R | a key with Ctrl, Alt or Shift, or F1–F24 |
| Exit hotkey | Ctrl+Alt+Q | same |
| Width, height | 0 (screen size) | 0, or width 320–8192 and height 240–4320 |
| Frames per second | 30 | 10–240 |
| Bitrate, kbit/s | 8000 | 1000–150000 |
| Duration, minutes | 5 | 1–60 |
| Monitor | 0 (primary) | 0–16 |
| Microphone | off | on / off |
| Language | follows Windows (Russian or English) | Русский / English |
| Theme | dark | dark / light |

To disable a hotkey, click its field and press Backspace.

If only one of width or height is set, the other follows the screen's aspect ratio. If both are set and the aspect ratio differs from the screen, black bars are added.

Changing the resolution, FPS, bitrate, monitor or temporary folder clears the buffer.

Settings are stored in the registry under `HKEY_CURRENT_USER\Software\ReplayBuffer`.

## High resolution and FPS

H.264 is used up to 4096×2304 and about 4K at 60 FPS (1440p at 144 FPS). Above that the recording is H.265, which needs hardware support; playing it in Windows may require the HEVC Video Extensions. Raise the bitrate together with resolution and FPS. FPS above the monitor's refresh rate only adds duplicate frames.

## Disk usage

With default settings, a 5-minute buffer takes up to about 400 MB, and continuous writing is up to about 1.2 MB/s. A lower bitrate reduces both. The buffer is deleted when you exit.

## Limitations

- One monitor at a time
- DRM-protected video may be recorded as a black picture
- Rotated screens and HDR are not specifically handled
- Virtual machines and remote desktop sessions are unlikely to work

## Uninstall

Exit Replay, delete `Replay.exe`, then run:

```
reg delete HKCU\Software\ReplayBuffer /f
```


# Replay

Лёгкая программа для Windows, которая сохраняет повтор записи экрана. Она держит на диске последние несколько минут экрана и звука и по горячей клавише сохраняет их в MP4.

## Возможности

- Сохранение последних 5 минут (настраивается от 1 до 60) по **Ctrl+Alt+R**
- Формат MP4: видео H.264 (для очень больших разрешений и FPS H.265), звук AAC
- До 8192×4320 и 240 FPS, если справляется видеокарта
- Запись звука компьютера и, по желанию, микрофона
- Аппаратное кодирование видео, поэтому нагрузка на CPU и GPU небольшая
- Малый расход RAM: буфер хранится на диске, а не в памяти
- Окно настроек, без файлов конфигурации
- Интерфейс на русском и английском
- Тёмная и светлая темы окна настроек и меню в трее
- Никаких сторонних библиотек, только Windows API

## Требования

- Windows 10 или 11
- Видеокарта с аппаратным кодировщиком H.264 (NVIDIA, AMD или Intel)
- Для редакций Windows N нужен Media Feature Pack
- Для сборки: MinGW-w64 g++, доступный через `PATH`

## Сборка

1. Положите `replay.cpp`, `settings.h` и `build.bat` в одну папку.
2. Выйдите из Replay, если он запущен.
3. Запустите `build.bat`. Появится `Replay.exe`.

Если сборка не прошла, смотрите `build.log`.

`Replay.exe` собирается статически, поэтому на другой компьютер можно скопировать только его. 64-битный компилятор создаёт 64-битную программу.

## Использование

Запустите `Replay.exe`. Запись начнётся сразу, а в трее появится значок. При первом запуске откроется окно настроек.

| Действие | Как |
|---|---|
| Сохранить повтор | **Ctrl+Alt+R** или меню значка |
| Выйти без сохранения | **Ctrl+Alt+Q** или меню значка |
| Открыть меню | Правый щелчок по значку |
| Открыть настройки | Двойной щелчок по значку, меню значка или повторный запуск `Replay.exe` |
| Включить или выключить микрофон | Меню значка или настройки |

Файлы получают имена вида `replay_ГГГГ-ММ-ДД_ЧЧ-ММ-СС.mp4`.

Чтобы Replay запускался вместе с Windows, нажмите **Win+R**, введите `shell:startup` и положите туда ярлык на `Replay.exe`.

## Настройки

| Параметр | По умолчанию | Допустимые значения |
|---|---|---|
| Папка готовых записей | `Видео\Replays` | любая папка с доступом на запись |
| Папка временных файлов | `%TEMP%` | любая папка с доступом на запись; внутри создаётся `ReplayBuffer` |
| Клавиша сохранения | Ctrl+Alt+R | клавиша вместе с Ctrl, Alt или Shift либо F1–F24 |
| Клавиша выхода | Ctrl+Alt+Q | так же |
| Ширина, высота | 0 (как у экрана) | 0 либо ширина 320–8192 и высота 240–4320 |
| Кадров в секунду | 30 | 10–240 |
| Битрейт, кбит/с | 8000 | 1000–150000 |
| Длительность, минут | 5 | 1–60 |
| Монитор | 0 (основной) | 0–16 |
| Микрофон | выключен | вкл. / выкл. |
| Язык | как в Windows (русский или английский) | Русский / English |
| Тема | тёмная | тёмная / светлая |

Чтобы отключить горячую клавишу, щёлкните по её полю и нажмите Backspace.

Если задана только ширина или только высота, вторая сторона считается по пропорциям экрана. Если заданы обе и пропорции не совпадают с экраном, добавляются чёрные полосы.

Изменение разрешения, FPS, битрейта, монитора или папки временных файлов очищает буфер.

Настройки хранятся в реестре: `HKEY_CURRENT_USER\Software\ReplayBuffer`.

## Большие разрешения и FPS

H.264 используется до 4096×2304 и примерно до 4K при 60 FPS (1440p при 144 FPS). Выше запись идёт в H.265: для этого нужна поддержка видеокартой, а для просмотра в Windows может понадобиться расширение HEVC. Повышайте битрейт вместе с разрешением и FPS. FPS выше частоты монитора добавляет только повторяющиеся кадры.

## Использование диска

При настройках по умолчанию буфер на 5 минут занимает примерно до 400 МБ, а постоянная запись идёт со скоростью примерно до 1,2 МБ/с. Меньший битрейт снижает оба значения. При выходе буфер удаляется.

## Ограничения

- Одновременно записывается один монитор
- Видео с защитой DRM может записаться чёрным
- Повёрнутые экраны и HDR отдельно не обрабатываются
- В виртуальных машинах и сеансах удалённого рабочего стола программа, скорее всего, не заработает

## Удаление

Выйдите из Replay, удалите `Replay.exe` и выполните:

```
reg delete HKCU\Software\ReplayBuffer /f
```

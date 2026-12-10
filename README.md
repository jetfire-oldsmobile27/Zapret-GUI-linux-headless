# Zapret GUI 3.1.2 (C++20 + Qt 6)

Нативная переработка Zapret GUI: вместо Python/PyQt используется **C++20** и
**Qt 6**. На Linux обход работает через системный `nfqws`/`nftables`, на
Windows — через `winws.exe`/WinDivert. Проект умеет работать как с обычным
графическим интерфейсом, так и полностью без UI — в headless-режиме для
серверов, роутеров и systemd-служб.

> Репозиторий содержит две ключевые возможности:
> 1. запуск готовых профилей (`general`, `ALT`, `ALT2`, …) через `nfqws`;
> 2. адаптивный автоподбор параметров: проверка целей без обхода, перебор
>    стратегий из каталога, подтверждение победителя и сохранение профиля.

---

## Что изменилось по сравнению с Python-версией

| Было | Стало |
| --- | --- |
| Python + PyQt6, ~33 000 строк | C++20 + Qt 6, компактное ядро |
| Большой GUI со всеми второстепенными разделами | Минимальный GUI: профиль, цели, таймаут, автоподбор, журнал |
| Windows-only `winws.exe` | Linux `nfqws` + Windows `winws` + WinDivert |
| Логика автоподбора в Python | Портирована в C++ (`AdaptiveEngine`) |
| Python-скрипты сборки/тестов | Классический CMake + C++/Qt Test |
| Профили `.bat` исполнялись | Профили `.sh`/`.bat` разбираются статически, без запуска shell |

Старые Python-модули, PyInstaller-спека и `requirements*.txt` удалены.
Остались ресурсы, нужные Linux- и Windows-рантайму: `nfqws`, `winws.exe`,
WinDivert/Cygwin, профили, списки и бинарные payload-файлы.

---

## Требования

- Linux с `nftables`, `iproute2` и поддержкой `NFQUEUE` в ядре;
- GCC 11+ или Clang 14+ с поддержкой C++20 (проверено на GCC 16);
- CMake 3.21+;
- Qt 6.2+ с модулями `Core`, `Network`, `Gui`, `Widgets` (для GUI);
- `curl` — клиент для независимых HTTPS/HTTP3-проверок;
- `libnetfilter_queue`, `libnfnetlink`, `libmnl` — системные библиотеки,
  от которых зависит `nfqws` (в Arch/Manjaro: `sudo pacman -S
  libnetfilter_queue libnfnetlink libmnl`);
- OpenSSL development headers — для MTProto-прокси и AES-CTR
  (в Arch: `openssl`, в Debian/Ubuntu: `libssl-dev`);
- `pkexec`/Polkit — если программа запускается не от root.

Qt берётся из системы. Если установлен собственный Qt, укажите его через
`CMAKE_PREFIX_PATH`, например:

```bash
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/home/user/qt_location/6.9.0/gcc_64
```

`conanfile.txt` в корне намеренно не содержит зависимостей: Qt поставляется
системой, остальное покрывает стандартная библиотека C++20 и Qt Network.
Файл оставлен для явной политики зависимостей и совместимости с
`conan install`/`CMakeToolchain`.

---

## Сборка

### Быстрая сборка с автоустановкой зависимостей

```bash
./build.sh
```

Скрипт:

1. определяет семейство дистрибутива;
2. устанавливает недостающие пакеты через `pacman` или `apt-get`;
3. конфигурирует и собирает проект;
4. запускает C++-тесты;
5. проверяет `nfqws`, payload-файлы и shared libraries;
6. при `--install` устанавливает бинарник и ресурсы.

Полезные варианты:

```bash
./build.sh --headless-only          # без Qt Widgets, только CLI/headless
./build.sh --debug                  # Debug-сборка
./build.sh --install --prefix /usr  # установка после сборки
./build.sh --no-deps                # не ставить пакеты (только собрать)
./build.sh --skip-runtime-check     # пропустить проверку nfqws/библиотек
./build.sh --help                   # все параметры
```

> [!IMPORTANT]
> Автоустановка зависимостей реализована **только для Arch-based**
> (Arch, Manjaro, EndeavourOS, Garuda, Artix) и **Debian-based**
> (Debian, Ubuntu, Linux Mint, Pop!_OS, elementary, Zorin) дистрибутивов.
> На других семействах `build.sh` всё равно попытается собрать проект, но
> пакеты и пути к Qt придётся подготовить вручную — гарантированной
> автосборки там нет.
>
> Для Debian/Ubuntu используется Qt из репозитория (обычно 6.2–6.4+),
> поэтому минимальная версия Qt снижена до 6.2. Если нужен более новый Qt,
> передайте `CMAKE_PREFIX_PATH` вручную.

### Ручная сборка

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

Сборка без GUI (например, для сервера):

```bash
cmake -S . -B build-headless \
  -DCMAKE_BUILD_TYPE=Release \
  -DZAPRETGUI_BUILD_GUI=OFF \
  -DZAPRETGUI_BUILD_TESTS=OFF
cmake --build build-headless -j"$(nproc)"
```

Бинарник: `build/zapret-gui`.

### Сборка под Windows (MSYS2/UCRT64)

Используйте окружение **UCRT64** (MINGW64 в MSYS2 объявлен устаревшим):

```bash
pacman -S --needed \
  mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-qt6-base \
  mingw-w64-ucrt-x86_64-openssl

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Для упаковки:

```bash
windeployqt --release --no-translations build/zapret-gui.exe
```

`windeployqt` входит в `mingw-w64-ucrt-x86_64-qt6-base`; отдельный
`qt6-tools` не требуется.

Windows-сборка использует `winws.exe` из `resources/core/bin`, `.bat`-профили
из `resources/core` и не требует Python. Telegram MTProto-прокси в Windows-
сборке пока отключён.

### Автоматический Release в GitHub Actions

Файл [`.github/workflows/release.yml`](.github/workflows/release.yml)
собирает Linux и Windows и публикует архивы во вкладке **Releases**.

Запуск:

```bash
git push origin main
git tag v3.1.2
git push origin v3.1.2
```

или вручную через `Actions → Release → Run workflow` с указанием версии.
Артефакты:

- `zapret-gui-v3.1.2-linux-x86_64.tar.gz`;
- `zapret-gui-v3.1.2-windows-x64.zip`.

Установка:

```bash
sudo cmake --install build --prefix /usr
# или:
./build.sh --install --prefix /usr
```

Устанавливаются бинарник, `resources/core`, desktop-файл и unit для systemd
(если соответствующие файлы есть в `packaging/`).

---

## Быстрый старт

### GUI

```bash
./build/zapret-gui
```

В окне доступны:

- выбор профиля (`general`, `ALT`, `ALT2`, …);
- запуск и остановка `nfqws`;
- цели автоподбора (по умолчанию YouTube, Discord, Telegram и Xbox);
- таймаут одной проверки;
- опция проверки QUIC/HTTP3;
- автоподбор с прогрессом и журналом;
- автоматический запуск найденного профиля.

Интерфейс намеренно минимальный: вся сложная логика находится в ядре и
доступна из CLI.

GUI запоминает последние настройки в `settings.ini` (по умолчанию
`~/.local/share/zapret-gui/settings.ini`, для root — `/var/lib/zapret-gui`):

- выбранный профиль, включая сгенерированные adaptive-профили;
- список целей автоподбора, в том числе пользовательские URL;
- таймаут проверки;
- флаги «Проверять QUIC/HTTP3» и «Запустить после подбора»;
- геометрию окна.

Настройки сохраняются автоматически с небольшой задержкой и при закрытии окна.
При обновлении с версии без Telegram/Xbox старый дефолтный список целей
автоматически заменяется на новый; пользовательские URL при этом не трогаются.

> Адаптивный автоподбор запускает `nfqws` для десятков кандидатов, поэтому
> требует root. Запустите GUI через `sudo ./build/zapret-gui` или используйте
> headless-режим. Обычный запуск/остановка выбранного профиля может работать
> через `pkexec` с одним запросом Polkit.

### Headless: запуск готового профиля

```bash
sudo ./build/zapret-gui --headless --profile general
```

Или без root, если установлен Polkit-агент:

```bash
./build/zapret-gui --headless --profile general
```

Программа:

1. разбирает профиль из `resources/core/linux/profiles/*.sh`;
2. поднимает временную таблицу `nftables`;
3. запускает `nfqws` с параметрами профиля;
4. ждёт `SIGINT`/`SIGTERM`;
5. удаляет правила `nftables` и останавливает `nfqws`.

### Telegram MTProto

В GUI есть кнопка **Telegram MTProto**. Она открывает окно с адресом,
портом и secret локального MTProto-прокси. Прокси:

- слушает `127.0.0.1:1443`;
- генерирует secret автоматически (его можно заменить кнопкой «Новый ключ»);
- даёт ссылку `tg://proxy?...` и кнопку «Открыть в Telegram»;
- умеет автоматически запускать Telegram Desktop и открывать ссылку;
- сохраняет настройки и восстанавливает прокси при следующем запуске.

Это обычный MTProto-прокси без `dd`/fake TLS: Telegram Desktop подключается
к localhost по obfuscated2, а наружу прокси идёт через Telegram WebSocket
(`kws{DC}.web.telegram.org` и Cloudflare-домены). Он не требует
`nfqws` и работает без root.

Headless-вариант:

```bash
sudo ./build/zapret-gui --headless --telegram-proxy \
  --telegram-host 127.0.0.1 --telegram-port 1443
```

На экран выводится готовая `tg://proxy`-ссылка. Остановка — `SIGINT`/`SIGTERM`.
Secret можно задать через `--telegram-secret` (32 hex-символа), иначе он
генерируется автоматически.

### Headless: список и проверка профилей

```bash
./build/zapret-gui --list-profiles
./build/zapret-gui --print-profile ALT
./build/zapret-gui --check
./build/zapret-gui --status
```

`--print-profile` выводит разобранные аргументы `nfqws` в JSON. Профили
ищутся без учёта регистра: `general`, `GENERAL`, `ALT`, `alt2`,
`general (ALT)` — всё работает. Точное имя файла имеет приоритет над
нечётким совпадением.

---

## Адаптивный автоподбор

По умолчанию проверяются:

- `https://www.youtube.com/generate_204`;
- `https://discord.com/api/v10/gateway` и связанные Discord-цели
  (API, WebSocket, CDN, updater);
- `https://web.telegram.org/k/`, Telegram Web и WebSocket-узлы;
- `https://www.xbox.com/en-US/` и CDN `xboxlive.com`.

Для Telegram и Xbox автоматически подставляются сервисные группы доменов
(`telegram-domains`, `xboxlive.com`, `assets1.xboxlive.com` и т. д.), поэтому
в итоговый hostlist попадают не только явно указанные адреса.

Запуск:

```bash
sudo ./build/zapret-gui --headless --autotune
```

С сохранением и немедленным запуском:

```bash
sudo ./build/zapret-gui --headless --autotune --apply --name "MyHome"
```

Свои цели и QUIC:

```bash
sudo ./build/zapret-gui --headless --autotune \
  --target https://www.youtube.com/generate_204 \
  --target https://discord.com/api/v10/gateway \
  --target https://web.telegram.org/k/ \
  --target https://www.xbox.com/en-US/ \
  --include-quic \
  --timeout 6
```

Как это работает:

1. **Baseline** — цели проверяются без `nfqws`. Если всё уже доступно,
   вмешивающаяся стратегия не создаётся.
2. **Поиск** — для каждой заблокированной группы профилей
   (`youtube`, `discord_app`, `discord_update`, `telegram`, `xbox`, `custom`)
   перебираются стратегии из каталога. Приоритет отдаётся быстрым
   стратегиям, затем идут более рискованные.
3. **Подтверждение** — победитель перепроверяется несколькими независимыми
   клиентами (`native` Qt TLS и `curl`), для HTTPS/QUIC — с учётом
   протокола. Discord WebSocket и updater проверяются отдельно.
4. **Финальный профиль** — объединённое правило прогоняется в трёх
   независимых раундах; для успеха нужно не менее двух.
5. **Сохранение** — JSON-профиль и его hostlist-файлы сохраняются в
   `~/.local/share/zapret-gui/adaptive-strategies/`. Профиль сразу доступен
   через `--profile <имя>` и в GUI.

Если для одной из групп (например, Xbox) не нашлось ни одной рабочей
стратегии, поиск **не прерывается**: остальные группы продолжают проверяться,
итоговый профиль создаётся для доступных сервисов, а проблемные группы
перечисляются в сообщении и отчёте. Группы проверяются в порядке
`youtube → discord_app → discord_update → telegram → xbox → custom`.

Отчёт последнего поиска:
`~/.local/share/zapret-gui/adaptive-search-last.json`.

### Глубокий поиск и fallback для проблемных адресов

В GUI работает двухфазная схема:

1. Обычный автоподбор проходит по всем целям.
2. Адреса/группы, для которых стратегия не найдена, запоминаются.
3. Появляется диалог со списком проблемных адресов и вопросом, пробовать ли
   для них глубокий fallback.
4. При подтверждении запускается второй проход с дополнительными вариантами
   (до 24 комбинаций вокруг быстрых семейств).

Флажок **«Предлагать fallback»** включает/выключает этот вопрос. Первый проход
всегда обычный; глубокий поиск запускается только после подтверждения.

В headless можно сразу попросить глубокий проход:

```bash
sudo ./build/zapret-gui --headless --autotune --deep --target https://example.org
```

Это не запуск официального `blockcheck.sh`, а встроенный fallback на основе
того же каталога стратегий; официальные `blockcheck.sh`/`blockcheck2.sh`
можно использовать отдельно для ручного исследования конкретного домена.

Каталог стратегий портирован из Python-версии и включает TCP/HTTPS- и
QUIC-наборы, разбитые по семействам (`fake`, `split`, `timestamp-overlap`,
`badseq`, `hostfakesplit`, `autottl` и т. д.).

---

## Systemd

Установленный unit:

```bash
sudo systemctl daemon-reload
sudo systemctl enable --now zapret-gui.service
```

По умолчанию он запускает:

```ini
ExecStart=/usr/bin/zapret-gui --headless --profile general
```

Для автоподбора при старте:

```ini
ExecStart=/usr/bin/zapret-gui --headless --autotune --apply --name server
```

`nfqws` и `nftables` требуют root. Helper открывает NFQUEUE и после этого
сбрасывает привилегии `nfqws` до владельца каталога `resources/core`
(аналогично `run.sh` из Linux-ветки Python-версии).

---

## Переменные окружения

| Переменная | Назначение | По умолчанию |
| --- | --- | --- |
| `ZAPRET_GUI_ROOT` | корень с `resources/core/linux` | автоопределение |
| `ZAPRET_GUI_STATE_DIR` | каталог профилей/отчётов | `~/.local/share/zapret-gui` (root: `/var/lib/zapret-gui`; при read-only home — `<project>/user`) |
| `ZAPRET_INTERFACE` | WAN-интерфейс | автоопределение по `ip route` |
| `ZAPRET_QUEUE_NUM` | номер NFQUEUE | `200` |
| `ZAPRET_NFT_TABLE` | имя таблицы `nftables` | `zapret_gui` |
| `ZAPRET_DESYNC_MARK` | fwmark для обхода повторной обработки | `0x40000000` |
| `ZAPRET_GAME_FILTER_TCP` | TCP-порты игрового фильтра | `12` |
| `ZAPRET_GAME_FILTER_UDP` | UDP-порты игрового фильтра | `12` |

---

## Структура проекта

```text
.
├── build.sh                    # сборка + автоустановка пакетов (Arch/Debian)
├── CMakeLists.txt              # классическая CMake-сборка
├── conanfile.txt               # явная политика зависимостей (без requires)
├── README.md
├── packaging/
│   ├── zapret-gui.desktop
│   └── zapret-gui.service
├── resources/
│   └── core/
│       ├── bin/                # payload-файлы (.bin), списки и справочники
│       ├── linux/
│       │   ├── nfqws           # Linux-бинарник zapret
│       │   └── profiles/*.sh   # готовые профили
│       └── lists/              # доменные и IP-списки
├── src/
│   ├── main.cpp                # выбор QCoreApplication/QApplication
│   ├── cli.cpp/.hpp            # разбор аргументов
│   ├── headless.cpp/.hpp       # headless-режимы
│   ├── version.hpp
│   ├── telegram/
│   │   ├── aes_ctr.*           # AES-CTR для obfuscated2
│   │   ├── websocket_client.*  # TLS WebSocket к Telegram/CF
│   │   └── mtproto_proxy.*     # локальный MTProto-прокси
│   ├── core/
│   │   ├── adaptive_engine.*   # автоподбор и финальная проверка
│   │   ├── strategy_catalog.*  # каталог стратегий
│   │   ├── probe.*             # HTTPS/HTTP3/WebSocket-проверки
│   │   ├── runner.*            # nfqws + nftables + root-helper
│   │   ├── profile.*           # разбор профилей и поиск по имени
│   │   ├── hostlist.*          # доменные группы и hostlist-файлы
│   │   ├── targets.*           # цели и расширение сервисов
│   │   ├── paths.*             # runtime/state-пути
│   │   ├── process.*           # запуск коротких процессов
│   │   ├── log.*               # журнал
│   │   └── types.*             # модели данных и JSON
│   └── ui/
│       ├── main_window.*       # минимальное окно
│       ├── adaptive_worker.*   # автоподбор в отдельном QThread
│       └── telegram_dialog.*   # настройки Telegram MTProto
└── tests/
    └── test_main.cpp           # Qt Test: профили, каталог, цели, CLI
```

---

## Архитектура и безопасность

- **Без Python в рантайме и сборке.** Все ключевые компоненты — C++.
- **Профили не исполняются как shell.** Парсер `splitShellWords()` читает
  `run_profile` и аргументы, подставляет `${BIN_DIR}`, `${LISTS_DIR}`,
  `${GAME_FILTER_TCP}`/`${GAME_FILTER_UDP}`. Никакие команды из `.sh` не
  запускаются.
- **`nftables`-правила строятся в C++** с проверкой имён таблицы,
  интерфейса, портов и fwmark; helper удаляет таблицу при выходе.
- **Root-операции изолированы.** GUI/headless запускает скрытый
  `--internal-helper` (напрямую от root или через `pkexec`). Helper получает
  JSON-запрос по stdin, владеет жизненным циклом `nfqws` и завершает работу
  при закрытии stdin — даже если родительский процесс упал.
- **Сгенерированный профиль самодостаточен.** Hostlist-файлы копируются в
  `adaptive-strategies/<name>.d/`, поэтому временный каталог поиска можно
  безопасно удалить.
- **Проверки независимы.** HTTPS проверяется через Qt TLS (`native`) и
  `curl`; QUIC — через `curl --http3-only`; Discord/Telegram WebSocket —
  через `QSslSocket` с проверкой `Sec-WebSocket-Accept`.

---

## Стиль C++

- C++20, без исключений в горячем пути (исключение используется только для
  отмены поиска).
- Члены классов имеют суффикс `_` и инициализируются фигурными скобками.
- Классы, от которых не планируется наследование, помечены `final`.
- `constexpr`, `consteval` и шаблоны применяются точечно, без искусственного
  усложнения.
- `-Wall -Wextra -Wpedantic -Wshadow` для ядра.

---

## Ограничения

Это переработка ядра Linux-версии, а не полный перенос всех
Windows-специфичных функций. Намеренно не переносились:

- Windows-служба `ZapretGUI.Service.exe` (используется прямой запуск `winws`);
- полноценный Windows MTProto-прокси (на Linux он есть);
- AI DNS и управление `/etc/hosts`;
- установка обновлений Core/GUI и PyInstaller-упаковка;
- проверка Discord через headless-браузер;
- вызов официального `blockcheck.sh`/`blockcheck2.sh` (вместо него есть
  встроенный `--deep`, а официальные скрипты можно запускать отдельно).

Эти функции не нужны для основной задачи headless-сервера: выбрать профиль
или подобрать параметры и запустить `nfqws`.

---

## Проверка

```bash
ctest --test-dir build --output-on-failure
./build/zapret-gui --check
./build/zapret-gui --list-profiles
./build/zapret-gui --print-profile general
```

`--check` проверяет наличие `nfqws`, его shared libraries (через `ldd`),
payload-файлов, списков, `curl`, `nft` и `ip`. Код возврата `0` — runtime
готов, `1` — чего-то не хватает.

Для диагностики зависаний или медленных проверок можно включить трассировку
каждого probe-запроса:

```bash
ZAPRET_GUI_TRACE_PROBES=1 sudo ./build/zapret-gui
```

В stderr будут строки `start`/`done` с валидатором, URL и временем
выполнения. Это помогает понять, какой именно валидатор (`curl`, `native`,
`websocket`, `discord_update`) тормозит.

Пример вывода при отсутствующей библиотеке:

```text
runtime_ok=false
missing_libraries=libnetfilter_queue.so.1 => not found
```

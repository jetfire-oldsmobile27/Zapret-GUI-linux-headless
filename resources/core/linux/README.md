# Linux runtime для Zapret GUI

Здесь лежит всё, что нужно C++-версии для работы через `nfqws`:

- `nfqws` — Linux-бинарник zapret;
- `profiles/*.sh` — готовые профили (`general`, `ALT`, …). C++-парсер читает
  из них вызов `run_profile` и аргументы `nfqws`; сами shell-скрипты не
  исполняются;
- `common.sh`, `run.sh`, `stop.sh` — сохранены для ручной отладки из
  терминала. Основное приложение их не вызывает.

## Требования

- Linux с `nftables`, `iproute2` и поддержкой `NFQUEUE` в ядре;
- `libnetfilter_queue`, `libnfnetlink`, `libmnl` (например,
  `sudo pacman -S libnetfilter_queue libnfnetlink libmnl`);
- root или Polkit (`pkexec`) для управления NFQUEUE/nftables;
- `curl` для независимых HTTPS/HTTP3-проверок автоподбора.

## Ручной запуск

```bash
sudo bash resources/core/linux/profiles/general.sh
```

Остановка:

```bash
sudo bash resources/core/linux/stop.sh
```

Эти скрипты — вспомогательные. Штатный способ:

```bash
sudo ./build/zapret-gui --headless --profile general
```

## Переменные окружения

- `ZAPRET_INTERFACE` — WAN-интерфейс; по умолчанию определяется по маршруту;
- `ZAPRET_QUEUE_NUM` — номер NFQUEUE, по умолчанию `200`;
- `ZAPRET_NFT_TABLE` — имя временной таблицы, по умолчанию `zapret_gui`;
- `ZAPRET_DESYNC_MARK` — fwmark, по умолчанию `0x40000000`;
- `ZAPRET_NFQWS_UID` — UID:GID, до которых `nfqws` сбрасывает root (в C++
  helper используется владелец каталога `core`);
- `GAME_FILTER_TCP` и `GAME_FILTER_UDP` — игровые порты, по умолчанию `12`.

Подробности — в корневом `README.md`.

# Tiny RAGE MP Direct Launcher

Лёгкий лаунчер для быстрого прямого подключения к серверу **RAGE MP** с графическим интерфейсом на базе **Dear ImGui + DirectX 11**.

> **За основу взят проект:** [winnerchester/tiny-ragemp-launcher](https://github.com/winnerchester/tiny-ragemp-launcher)[cite: 1]

---

## Возможности

* **Прямое подключение по IPv4 и порту** с базовой валидацией адреса (`1–65535` для порта) и записью параметров в реестр Windows (`HKCU\Software\RAGE-MP` → `launch2.ip`, `launch2.port`).
* **Режим «Без обновлений» (`useOffline`)**: запуск `updater.patched.exe` вместо стандартного `updater.exe`.
* **Сохранение настроек**: путь к папке RAGE MP, последний IP, порт и выбранные режимы сохраняются в `HKCU\Software\TinyRageLauncher`.
* **Автопоиск папки клиента**: при первом запуске лаунчер проверяет свою директорию и подпапку `\RAGEMP` на наличие `updater.exe` и `ragemp_v.exe` (по умолчанию подставляется `D:\RAGEMP`).
* **Минималистичный интерфейс**: безрамочное окно 640×505 со скруглёнными углами (Windows 11 DWM), тёмной темой, шрифтами Segoe UI и поддержкой кириллицы.

## Использование

1. Запустите лаунчер.
2. Укажите папку с клиентом RAGE MP (кнопка **«Выбрать»**), в которой находятся `ragemp_v.exe` и `updater.exe` (или `updater.patched.exe`).
3. Введите **IP сервера** (IPv4) и **порт** (например, `192.168.0.32` и `22005`).
4. При необходимости отметьте чекбоксы:
   * **Без обновлений** — запускает `updater.patched.exe` (должен лежать в папке клиента).
5. Нажмите **«Подключиться»** (или клавишу `Enter`).

> При запуске `updater.exe` Windows может запросить права администратора (через `ShellExecuteExW` и манифест самого апдейтера).

---

## Сборка

Проект предназначен для сборки под **Windows** (MSVC / Visual Studio) с поддержкой C++17 (используется `std::filesystem`).

### Зависимости
* **Dear ImGui** (включая бэкенды `imgui_impl_win32` и `imgui_impl_dx11`)
* **Windows SDK** (Direct3D 11, DXGI, DWM, WinSock2, Shell32, Ole32, Advapi32)

### Подключаемые библиотеки (указаны через `#pragma comment`)
* `d3d11.lib`
* `dxgi.lib`
* `dwmapi.lib`
* `ws2_32.lib`
* `ole32.lib`
* `advapi32.lib`
* `shell32.lib`

---

## Возможные проблемы

* **«Проверь права, версию index.rui и резервную копию»** — возникает, если:
  * в папке `rui\` уже остался старый файл `index.rui.direct-original`;
  * структура `index.rui` изменилась после обновления RAGE MP (не совпадает с ожидаемым макетом из 265 записей или не найдена сигнатура `async mounted()...`);
  * недостаточно прав на запись в папку с игрой.
* **«Не удалось вернуть index.rui. Закрой RAGE MP.»** — процесс игры всё ещё удерживает файл. Закройте RAGE MP и при необходимости вручную переименуйте `rui\index.rui.direct-original` обратно в `rui\index.rui`.
* **Шрифты** — используются системные шрифты `C:\Windows\Fonts\segoeui.ttf` и `segoeuib.ttf`.

---

## Благодарности

* Оригинальная идея и база: [winnerchester/tiny-ragemp-launcher](https://github.com/winnerchester/tiny-ragemp-launcher)[cite: 1, 2]
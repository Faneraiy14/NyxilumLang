NyxBattery — заряд бездротової периферії біля батареї ноута
=============================================================
Створено 28.11.2026. Nyxilum Tools. Дві незалежні частини, спільного коду немає.

ФАЙЛИ .arch
  README.txt     — цей огляд
  changelog.txt  — датовані зміни

GNOME (gnome/nyx-battery@sviat/, GNOME Shell 50, JS/ESM)
  extension.js   — Indicator (SystemIndicator) + DeviceItem (іконка+відсоток) на кожен пристрій.
                   Джерело — UPowerGlib.Client (async), сигнали device-added/removed,
                   'notify' на пристрої. Показує лише типи з KIND_ICONS (мишка, клава,
                   навушники, колонки, геймпад...), батарею ноута/БЖ пропускає.
  stylesheet.css — відступи, червоний при ≤15%.
  Місце на панелі: одразу ліворуч від qs._system (батарея). Значки GNOME додає
  асинхронно ПІСЛЯ enable, тому переставляємось на 'child-added' рядка _indicators.
  SystemIndicator прихований за замовчуванням — видимість синхронізуємо вручну.
  Встановлено на Lenovo: ~/.local/share/gnome-shell/extensions/nyx-battery@sviat
  (копія, не симлінк — після змін копіювати знову; на Wayland діє після перезаходу).

  Як перевіряти без вікон на екрані (мама/гра): headless gnome-shell в ізольованому
  HOME через dbus-run-session + допоміжне розширення, що робить скріншот панелі.
  Деталі — nyxilum-memory запис 20261128-1646-e55.

WINDOWS (windows/, C# .NET 10, WinForms, net10.0-windows10.0.19041.0)
  Program.cs       — один екземпляр (mutex), запуск TrayApp.
  TrayApp.cs       — NotifyIcon на кожен пристрій, число намальоване на значку,
                     таймер 60 с, сповіщення ≤15%, автозапуск через HKCU\...\Run.
  BatteryReader.cs — 1) DEVPKEY_Bluetooth_Battery {104EA319-...} 2 на вузлах пристроїв
                     (те, що показують Параметри); 2) fallback: GATT Battery 0x180F
                     у спарених підключених BLE. Дублікати відсіюються за назвою.
  Збирається з Linux (EnableWindowsTargeting). НЕ ПЕРЕВІРЕНО на реальному Windows —
  уперше перевірить друг Святослава.

СТАН
  Локальний git, без remote. Публічного репо/релізу ще немає (назву обирає Святослав).

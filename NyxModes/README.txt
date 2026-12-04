NyxModes — режими ноутбука в Quick Settings GNOME 50
====================================================
Створено 28.11.2026 (Lenovo LOQ 15ARP10E). Nyxilum Tools. Один файл extension.js.

БУДОВА
  Indicator (SystemIndicator) — значок режиму на панелі (схований у «Звичайному»)
    + ModesToggle (QuickMenuToggle) — меню режимів + перемикач ліміту заряду.
  Режим = power (UPower.PowerProfiles ActiveProfile через DBus Properties.Set),
          dnd (gsettings org.gnome.desktop.notifications show-banners),
          apps (Shell.AppSystem, launch з AppLaunchGpu.APP_PREF -> PrefersNonDefaultGPU,
                лише якщо програма STOPPED і лише при ручному перемиканні).
  Ліміт заряду: UPower Device.EnableChargeThreshold(b) на battery_* — на цьому ноуті
    ChargeThresholdSettingsSupported=4 (лише charge_types Long_Life = ideapad
    conservation_mode, на LOQ ~80%). Polkit дозволяє активному користувачу без пароля.
  Стан: ~/.config/nyx-modes/state.json {mode, lastSpecial}; свої режими — modes.json.

ВЗАЄМОДІЯ
  ~/.local/bin/cs2-performance (user-служба) сама тримає «Швидкодію», поки йде CS2,
  і повертає попередній профіль — з режимами не конфліктує.

ПЕРЕВІРКА
  headless gnome-shell з допоміжним tester@local (як у NyxBattery, запис пам'яті
  20261128-1646-e55). УВАГА: профіль живлення і ліміт заряду — системні (system bus),
  у тесті їх реально змінено б; тест перемикав лише між режимами з power=balanced.

ВСТАНОВЛЕНО
  ~/.local/share/gnome-shell/extensions/nyx-modes@sviat (копія). Діє після перезаходу.

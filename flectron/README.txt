FLECTRON

Опис
----
Власна бібліотека автора — "Electron без Chromium": дозволяє писати
десктопні GUI-застосунки на чистому JavaScript, але замість того, щоб
рендерити HTML/CSS у вбудованому браузері (як робить Electron), керує
напряму справжніми нативними GTK-віджетами через node-gtk (GObject
Introspection). Через це немає ні браузерного рушія, ні поділу на
main/renderer процеси з IPC (contextBridge/ipcMain/ipcRenderer) — весь
код виконується в одному Node.js-процесі. Плата за це: інтерфейс
описується деревом об'єктів (Window → Box → Button/Label...), а не
HTML-тегами, тому готову HTML/CSS-верстку сюди перенести не можна.
Бібліотека вже "бойова" — на ній побудований fl-launcher-native.

Технології
----------
- Node.js
- node-gtk (біндинг до GTK 3 через GObject Introspection) — єдина
  залежність
- Системні пакети Ubuntu/Debian: libgtk-3-dev, pkg-config,
  build-essential, gir1.2-girepository-2.0

Архітектура
-----------
Уся бібліотека — один файл `src/index.js` (~500 рядків), що експортує
набір класів-обгорток над GTK-об'єктами:

- App.run(onReady) / App.quit()  — життєвий цикл застосунку (аналог
  app.whenReady()/app.quit() в Electron); ensureInit() гарантує
  одноразову ініціалізацію Gtk.init()
- Window        — вікно (аналог BrowserWindow, але контейнер під
  GTK-віджети, а не під HTML-сторінку)
- Box           — контейнер (вертикальний/горизонтальний, відступи,
  add(widget, {expand, fill, padding}), clear() для оновлення "на місці")
- Label, Button, Entry, CheckButton, Dropdown, ProgressBar, ScrollView,
  ListBox — базові віджети
- Dialog.confirm()/Dialog.alert() — модальні діалоги (аналог
  браузерних confirm()/alert())
- applyCss(cssString) — стилізація через GTK CSS на весь застосунок

`examples/hello-world.js` — мінімальний приклад використання
(запускається через `npm run hello`).

Помітні рішення
----------------
- README прямо документує знайдений на практиці баг парсера GTK3 CSS: при
  завантаженні кількох ВАЛІДНИХ CSS-правил одним рядком через один
  loadFromData() парсер іноді падає з "Expected a valid selector" на
  випадковій позиції, хоча кожне правило окремо парситься нормально.
  Рішення — applyCss() сам розбиває вхідний рядок на окремі правила і
  завантажує кожне через окремий CssProvider; воркараунд повністю
  прихований усередині функції.
- Свідомий дизайн без main/renderer розділення — спрощує модель
  програмування (немає IPC), але прив'язує UI-код до того самого
  процесу, що й бекенд-логіка.
- Пакет поки не опубліковано в npm — підключається тільки локально
  (`file:../flectron`), як і зроблено в fl-launcher-native.

ДОДАНО (05.09.2026): Notebook (вкладки)
------------------------------------------
Клас Notebook — обгортка над Gtk.Notebook: addTab(content, label)/
removeTab(index)/setCurrentPage/getCurrentPage/onSwitch(cb). Основа під
"instanceViewMode: 'tabs'" з fl-launcher-code (кілька відкритих панелей
збірок зверху). На відміну від Box/Dialog, конструктор без аргументів -
не потребує обхідного маневру з property-конструкторами GObject, який
знадобився тим двом. examples/notebook-test.js — ручний тестовий приклад
з двома вкладками.

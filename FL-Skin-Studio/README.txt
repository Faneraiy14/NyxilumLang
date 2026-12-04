FL Skin Studio — редактор скінів Minecraft (Windows + Linux)
=======================================================

Створено 10.10.2026 для Нікіти (друг, малює скіни в Blockbench). Локальний git, гілка main, НЕ запушено (GitHub/реліз - лише з явного "так").
Стек: Electron 43 (CommonJS main.cjs/preload.cjs) + ванільний JS (ES-модулі) + three.js 0.160 (вендорено в src/vendor/three). Без фреймворків.
Чому не NyxilumLang: його GUI/графіка лише Windows Forms (немає Linux, GL, PNG) - див. NyxilumLang/.arch/ "Відомі обмеження".

Структура:
- main.cjs - вікно, діалоги відкрити/зберегти (білий список IPC: file:open/read/save, ліміт файлу 20 МБ), підтвердження закриття.
- preload.cjs - window.studio (openFile/readPath/pathOf/saveFile/onBeforeClose/closeNow/debug). FLS_DEBUG=1 -> window.__app у рендерері (для CDP-перевірки).
- src/core/ (без DOM, тести node --test, test/core.test.js, 11 тестів):
  skinmap.js - ЄДИНЕ джерело істини розкладки скіна 1.8+ (64x64): частини, грані (rect на текстурі + 3D-кути TL,TR,BR,BL + нормаль),
    faceIdMap (які пікселі використані: Steve 3264, Alex 3136), mirrorTable (симетрія X=0 через 3D-центри пікселів - працює і для Alex).
  document.js - SkinDocument: шари (макс. 32), штрихи (setPixel/brush/line/rect/fill), undo/redo (дельти пікселів; операції шарів - знімки),
    composite() (alpha-over з видимістю/непрозорістю), loadRGBA (64x64 і легасі 64x32 з апгрейдом лівих кінцівок). Заливка обмежена ОДНІЄЮ гранню.
  project.js - формат .flskin (JSON, шари як base64 RGBA) - зберігає шари; PNG їх втрачає.
- src/ui/ (index.html, style.css, app.js) - 2D-розгортка (зум/панорама, сітка, маска невикористаних пікселів), інструменти B/E/G/I/L/R/Shift+R,
  симетрія M, X обмін кольорів, [ ] розмір кисті, палітра+історія 24, шари (приховати/перейменувати dblclick/непрозорість/порядок), теми світла/темна
  (токени як у FL Launcher ui.css), drag&drop файлів. CSP жорстка; importmap дозволено sha256-хешем (ПРИ ЗМІНІ importmap перерахувати хеш в index.html!).
- src/view3d/view3d.js - three.js: модель з skinmap (база + накладка + сіра "підкладка", щоб порожній скін було видно), NearestFilter, OrbitControls,
  малювання по моделі через raycast (ціль авто/база/накладка; авто пропускає порожні пікселі накладки). Малювання в 3D і 2D іде через ОДИН painter (app.js).
- Збірка: electron-builder (package.json "build"), .github/workflows/build.yml (Linux+Windows по тегу v*/вручну; Windows локально НЕ перевірено).
  УВАГА: electron-builder не пакує node_modules/**/examples -> three і OrbitControls вендорено в src/vendor/three.

Перевірено живцем (Electron + CDP, порт 9457; НЕ 9333 - там живий FL Launcher): orientation усіх 6 граней (тестовий скін з маркерами),
raycast->піксель для всіх видимих граней Steve/Alex (53 збігів, 0 помилок), справжні події миші в 2D і 3D, симетрія, undo/redo, відкриття реального PNG,
запакована Linux-версія (dist/linux-unpacked) запускається і рендерить 3D, світла тема. Самоаудит: 1500-точковий штрих 12мс (перемальовка через rAF),
кисть 16 на краях, undo/redo до кінця, ліміт шарів, малювання на прихованому шарі блокується, повторна заливка без змін, undo посеред штриха ігнорується.

НЕ зроблено (чесно): виділення+переміщення; Blockbench .bbmodel сумісність (етап 4); відкриття скіна за ніком; перевірка Windows-збірки (потрібен CI);
жодного розгортання; 3D-модельер (задум: view3d/skinmap приймають опис боксів - зробити окремо). Файлові діалоги ОС не автоматизовано (лише логіка loadBytes).

=== 10.10.2026 (друга частина): виділення, Blockbench, скін за ніком ===
- Інструмент виділення (S): drag - виділити, drag усередині - перемістити (один крок історії, прозорі пікселі джерела приймач не стирають), Del, Ctrl+C/X/V, Esc. Лише 2D; у 3D інструмент не малює. Ядро: SkinDocument.moveRegion/clearRegion/readRegion/pasteRegion. Undo/redo скидає виділення.
- src/core/bbmodel.js: buildBbmodel (модель гравця: 6 груп + 6 кубів накладки з inflate, box_uv, текстура вбудована data-URL; координати дзеркаляться X і Z, бо в Blockbench гравець дивиться в -Z) і extractBbmodelTexture (перший PNG проєкту). Кнопка "→ Blockbench"; .bbmodel відкривається як скін. Структура ВІДТВОРЕНА за fl-cosmetics-models/lib/formats.js (звірене там зі справжнім Blockbench); сам експорт FL Skin Studio у справжньому Blockbench НЕ відкривали - перевірити з Нікітою.
- "За ніком": main.cjs ipc skin:nick -> api.mojang.com + sessionserver + textures.minecraft.net (лише ці хости, регекс ніка, таймаут 10с, ліміт 1 МБ, slim -> Alex). Перевірено живцем на Notch і неіснуючому ніку. Потрібен інтернет.
- Фікс (знайдено на справжньому скіні Notch): легасі 64x32 мають непрозорий фон на місці накладки голови -> як у грі ("Notch transparency hack") очищаємо y<16 в області x32..63, якщо там немає напівпрозорих пікселів.
- Тести: 14 (node --test). Збірку Linux/Windows після цих змін не перезбирали (CI).- 10.10.2026: ПЕРЕЙМЕНОВАНО FL Studio -> FL Skin Studio (збіг з музичною програмою Image-Line); репо Faneraiy14/FL-Skin-Studio (приватне); розширення проєкту .flskin; є кнопка 'У лаунчер' (<BASE>/skins/<id>.png, BASE = C:\fl-launcher або ~/.fl-launcher, без індексу).

=== 10.10.2026 (вечір): перейменування, інтеграція з лаунчером, реліз ===
- ПЕРЕЙМЕНОВАНО FL Studio -> FL Skin Studio (збіг з музичною програмою Image-Line). Папка ~/Projects/FL-Skin-Studio, приватний репо Faneraiy14/FL-Skin-Studio (перейменований через gh), публічні збірки - Faneraiy14/FL-Skin-Studio-releases. Розширення проєкту .flstudio -> .flskin, маркер у файлі "FL Skin Studio".
- Кнопка "У лаунчер": IPC launcher:save пише <BASE>/skins/<назва>.png, BASE як у fl-launcher-code/src/main/base-dir.js (Windows C:\fl-launcher, Linux ~/.fl-launcher; для тестів env FLS_LAUNCHER_BASE). Індексу немає - лаунчер сам читає теку (getAllSkins). Назва: до 40 символів, літери/цифри/пробіл/_/-; PNG до 1 МБ; BASE не створюється (нема - "лаунчер не знайдено"); існуючий файл - лише після підтвердження. Перевірено на ізольованій теці.
- npm start = electron . --no-sandbox (SUID-пісочниця Electron на Linux користувача). Зібраний AppImage запускається без прапорця.
- CI (build.yml, workflow_dispatch/теги v*) зібрав Windows + Linux успішно; Linux AppImage з CI запущено локально - 3D рендериться. Windows .exe НЕ запускали.
- Реліз v0.1.0 (pre-release) у публічному FL-Skin-Studio-releases: windows-setup.exe, linux.AppImage, linux-amd64.deb.
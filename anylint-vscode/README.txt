anylint-vscode
==============

VS Code-розширення поверх anylint: inline-підказки прямо в редакторі при
збереженні файлу, плюс Quick Fix для правил, що його підтримують. Це саме
той "плагін для VS Code" з обговорення про полегшення життя програмістам
(і, можливо, дяді Вові) — але з'ясувалось, що для PhpStorm (там, де
реально працює Вова) він не підходить: PhpStorm/JetBrains — цілком інша
платформа плагінів (IntelliJ Platform, Java/Kotlin), VS Code API там не
працює взагалі. Дядя Вова міг би підключити сам `anylint` (звичайний CLI)
через External Tools/File Watcher PhpStorm, але не це розширення.

Тех. стек: чистий Node.js CommonJS (без TypeScript-збірки), VS Code
Extension API. Тестується без повного запуску редактора через
@vscode/test-electron — мінімальний мок test/vscode-mock/ (devDependency
"vscode": "file:test/vscode-mock", npm install сам symlink'ає його в
node_modules/vscode) плюс справжні прогони anylint на test/fixtures/*.php.

Архітектура:
- extension.js — все в одному файлі: spawns `php bin/anylint <файл>
  --json`, мапить Finding[] на vscode.Diagnostic[], реєструє
  CodeActionProvider. Ключове рішення: CodeActionProvider застосовує
  Finding.fix УЗАГАЛЬНЕНО (байтові зсуви + текст заміни, конвертовані в
  document.positionAt()) - будь-яке anylint-правило, яке колись почне
  нести fix, одразу отримує робочий Quick Fix тут безкоштовно, без змін
  у цьому репозиторії. resolveBinPath() автовизначає bin/anylint: спершу
  налаштування anylint.binPath, тоді сусідня тека "anylint" відносно
  workspace-кореня (типовий сценарій - клони репо в одній батьківській
  теці).
- SUPPORTED_EXTENSIONS — продубльований client-side список розширень
  файлів з усіх 16 LanguageProvider'ів anylint, щоб не ганяти процес на
  файлах, які anylint однаково не підтримує.
- test/smoke.mjs — 6 тестів: виявлення підтримуваних файлів, реальний
  прогін anylint на чистому файлі й на файлі з promotable-return-type
  (перевіряє точний текст fix.replacement), зіставлення Finding<->
  Diagnostic за рядком+правилом.

Наразі підтримує лише правило promotable-return-type з fix (додане цього
ж дня в самому anylint). Публікація в Marketplace ще не робилась - лише
локальне пакування через `vsce package` + `code --install-extension`.

ДОДАНО (28.08.2026): бічна панель (Activity Bar) і власна іконка
------------------------------------------------------------------
Прямий запит Сviatoslav'а: "я хотів в бічній панелі і своє віконце" —
після встановлення розширення в живий VS Code з'ясувалось, що у ньому
взагалі немає UI (лише вбудована панель Problems, без нічого свого), і
іконка в списку Extensions — типовий пазл-заглушка VS Code, а не щось
своє.

- AnyLintTreeProvider (extension.js) — TreeDataProvider для нового view
  "anylintFindings" (контейнер "AnyLint" в Activity Bar). Ключове
  архітектурне рішення: дерево читає НАПРЯМУ той самий
  vscode.DiagnosticCollection, яким користується вбудована панель
  Problems - жодної другої паралельної структури даних, жодного ризику
  розсинхронізації. AnyLintFileItem (корінь дерева, по одному на файл із
  findings>0, дочірні AnyLintFindingItem відсортовані за номером рядка,
  клік = vscode.open з selection на потрібний Range).
- Кнопка "оновити" в заголовку панелі (contributes.menus["view/title"])
  -> команда anylint.refreshAll -> прогін по всіх зараз відкритих
  файлах - раніше цей самий код жив inline в activate(), винесено в
  analyzeAllOpenDocuments() і перевикористано і при активації, і тут.
- viewsWelcome: коли findings немає взагалі, замість порожньої панелі -
  повідомлення з кнопкою "Перевірити всі відкриті файли".
- media/icon.png (128x128, PNG - Marketplace/список Extensions вимагає
  саме растр, не SVG) - згенеровано напряму через Pillow (немає
  rsvg-convert/imagemagick/inkscape в оточенні): щит з галочкою на
  індиго-фоні, супersample 4x + LANCZOS-даунскейл для згладжування.
  media/activitybar-icon.svg - ОКРЕМА монохромна версія (контур на
  currentColor) для Activity Bar - той слот вимагає саме однокольоровий
  SVG, VS Code сам перефарбовує його під активну тему.
- node_modules/vscode/index.js (тестовий мок) розширено: TreeItem,
  ThemeIcon, EventEmitter, DiagnosticCollection.forEach(),
  window.registerTreeDataProvider - без цього extension.js впав би на
  завантаженні в тестах (класи AnyLintFileItem/AnyLintFindingItem
  розширюють vscode.TreeItem на рівні модуля).
- test/smoke.mjs: +2 тести (групування по файлу й сортування за рядком;
  файл із порожнім diags[] не потрапляє в дерево) - разом 8/8.

Встановлено Sviatoslav'у живцем через `vsce package --no-dependencies` +
`code --install-extension` (той самий процес, яким я вперше ставив
розширення того ж вечора раніше - тоді плутанина була в тому, що він
намагався запустити `code --install-extension` не з тієї теки, де лежав
.vsix).

ДОДАНО (28.08.2026, того ж вечора): сканування всього workspace + фікс тестового мока
------------------------------------------------------------------------------------------
Sviatoslav після першого живого запуску: "прикольно... але трохи
малувато" - панель показувала знахідки лише для файлів, вже відкритих
у редакторі (analyzeDocument() запускається на save/open), тож щойно
після встановлення дерево завжди порожнє.

- analyzeWorkspace() (extension.js) - один виклик
  `bin/anylint <корінь-workspace> --json` на весь проєкт одразу
  (Analyzer::analyzePath() у самому anylint і так рекурсивно обходить
  теку - цикл по файлах на боці розширення не потрібен), тоді відкриває
  ЛИШЕ файли, що повернулись зі знахідками (через openTextDocument(),
  без показу в редакторі) - щоб побудувати справжній vscode.Range із
  реального тексту рядка. Findings групуються по f.file.
- Диференціальне очищення: перед додаванням нових diagnostics хук
  збирає всі УЖЕ відстежувані uri в межах цього ж workspace-кореня, яких
  немає серед нових знахідок, і прибирає їх (diagnostics.delete +
  findingsByDocUri.delete) - інакше файл, полагоджений з часу
  попереднього сканування, назавжди лишався б "брудним" у панелі, бо
  наступний прогін лише ДОДАЄ записи для файлів з ПОТОЧНИМИ знахідками.
- Нова команда anylint.scanWorkspace + друга кнопка в заголовку панелі
  (🔍, поруч із 🔄 "оновити відкриті файли"); viewsWelcome тепер
  пропонує обидві дії.
- Спільна findingsToDiagnostics(findings, document) винесена з
  analyzeDocument(), щоб не дублювати логіку побудови Diagnostic між
  "по одному файлу" і "по всьому workspace".

Окремо, реальний баг інфраструктури, знайдений при спробі відтворити
тести з нуля: node_modules/ - у .gitignore (правильно), але мок модуля
"vscode" (критичний для запуску test/smoke.mjs) жив ТІЛЬКИ там - отже
`git clone` цього репо давав робочий extension.js, але тести падали б
з "Cannot find module 'vscode'". Мок перенесено в test/vscode-mock/
(відстежується git) і підключений як звичайна npm-залежність
(`"vscode": "file:test/vscode-mock"` у devDependencies) - `npm install`
сам symlink'ає його в node_modules/vscode, стандартний механізм
file:-залежностей npm.

test/smoke.mjs: +2 тести (analyzeWorkspace сканує весь корінь, не лише
відкриті вкладки; полагоджений файл зникає з diagnostics після
повторного сканування). Разом 10/10.

ДОДАНО (05.09.2026): вибір bin/anylint вручну, якщо автовизначення не спрацювало
------------------------------------------------------------------------------------
Раніше команда "Analyze Workspace" просто падала з попередженням, якщо
resolveBinPath() не знаходив anylint поруч (працює лише коли обидва
репо клоновані в одній батьківській теці). Тепер showWarningMessage()
пропонує кнопку "Обрати файл..." -> системний діалог вибору файлу
(promptForBinPath()) -> зберігає шлях у User-налаштування -> одразу
продовжує аналіз без повторного виклику команди. Автоматичний аналіз
на save (analyzeDocument) свідомо лишився тихим - спливаюче вікно на
кожен автозберіг було б значно нав'язливішим, ніж просто не лінтити,
доки binPath не налаштовано.

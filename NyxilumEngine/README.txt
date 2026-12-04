NyxilumEngine

Власний ігровий рушій, як Unity, на NyxilumLang («зробити свій рушій просто так»); MCP до нього — nyxilum-engine-mcp.

(Перший абзац «що це» дописано 2026-11-25, щоб README одразу казав, що за проєкт; далі — як було, без змін.)

NyxilumEngine
=============

СТАН (22.09.2026): УСІ КРОКИ A-D ЗАВЕРШЕНО. Два публічні репозиторії -
https://github.com/Faneraiy14/NyxilumEngine (рушій, той самий статус,
що nyxilum-assert) і https://github.com/Faneraiy14/nyxilum-engine-mcp
(MCP-сервер, той самий статус, що NyxilumMcp). Обидва в портфоліо.

Ідея: ігровий рушій, написаний і скриптований самою NyxilumLang (не
вбудовувати чужу мову скриптів) - GameObject/Component-стиль,
"віддалено схоже на Unity за структурою", 2D, через VM (не нативний
компілятор - у того взагалі немає графіки).

Повний, уже узгоджений план (архітектура, кроки A-D, що свідомо НЕ
входить у v1) лежить тут:
/home/sviat/.claude/plans/sparkling-soaring-pine.md

Sviatoslav попросив відкласти й спочатку довести NyxilumLang до стану
"повністю замінює/краще за асемблер" за ОКРЕМИМ планом - див.
NyxilumLang/.arch/ і NATIVE_ROADMAP.md у самому репозиторії
для прогресу тієї роботи. Повертатись сюди після завершення тієї фази.

Технічна передумова (перевірено живцем 22.09.2026, не здогадка):
2D-графіка (createCanvas/drawRect/drawCircle/drawLine/drawText) і ввід
вже є в GraphicsModule.cs (NyxilumLang), лише через VM, лише Windows.
Зображення/звук (loadImage/drawImage/playSound) - ДОДАНО (Крок A,
коміт 0b2c39e) - синтаксично перевірено (nx check) і зібрано з
EnableWindowsTargeting=true на Linux (0 нових помилок від нового
коду), АЛЕ реальний живий запуск (вікно/зображення/звук на екрані)
ЩЕ НЕ побачено власними очима - потребує Windows-машини
Sviatoslav'а для підтвердження.

Крок B результат: lib/engine.nx (GameObject, Scene, Renderer -
tagged-union через поле "kind" замість окремих ShapeRenderer/
SpriteRenderer типів, оскільки мова не дає typeOf()-подібної
диференціації struct-типів; BoxCollider; Engine), examples/dodge.nx
(робоча гра "Ухилення"), tests/headless_logic_test.nx (логіка
перевірена ЖИВЦЕМ на Linux - GameObject/Scene/AABB/self.go-посилання
на власника/notifyCollision). Два реальні баги знайдено й виправлено
під час написання: (1) addScript() спочатку не проставляв self.go
(посилання скрипта на власника-GameObject) - без нього скрипт не міг
рухати СВІЙ об'єкт узагалі; (2) selective import без явного імпорту
самих struct-типів (не лише конструктор-функцій) не давав доступу до
їхніх методів. examples/dodge.nx (реальне вікно/рух/колізії на
екрані) ЩЕ НЕ побачено власними очима - потребує Windows-машини
Sviatoslav'а.

Крок C результат: .github/workflows/ci.yml - checkout NyxilumLang +
NyxilumDb (сестринський репозиторій, ProjectReference) + anylint,
збирає nx CLI, ганяє anylint проти всього репозиторію. Реально
ЗЕЛЕНИЙ CI-запуск підтверджено через gh run view/gh run list (не
припущення) - "Проблем не знайдено." у логах. По дорозі знайдено й
виправлено 3 реальні проблеми: (1) bin/anylint знайшов 6 справжніх
findings у щойно написаному коді (deep-nesting/empty-catch/empty-
function) - виправлено рефакторингом (updateAllScripts/checkCollisions/
drawAll винесені в окремі функції з guard-continue замість вкладених
if, дублювання коду examples/dodge.nx прибрано); (2) NyxilumLang.csproj
багатоцільовий (net10.0-windows;net10.0) - "dotnet build ... -f
net10.0" САМ по собі недостатній на Linux-раннері без
"-p:EnableWindowsTargeting=true"; (3) зібраний бінарник зветься "Nx"
(з великої), не "nx" - через NX_EXE, не PATH. Окрема знахідка - РЕАЛЬНИЙ
баг у самому anylint (не тут виправлено) - EmptyFunctionRule хибно
спрацьовує на рядку 0 для методів СТРУКТУР NyxilumLang (NyxilumProvider
віддає невірний line), через що коментар-виняток ніколи не рятує такі
методи - винесено окремою задачею (task_e255ba6e).

Крок D результат: новий репозиторій nyxilum-engine-mcp (той самий
патерн, що NyxilumMcp/nyxilum-cms-mcp) - 2 інструменти:
engine_run(path) (запускає ІСНУЮЧИЙ .nx-файл із репозиторію
NyxilumEngine, НЕ довільний код-рядок - потрібно для реального
резолву relative-import "../lib/engine.nx", з захистом від виходу за
межі репозиторію через realpath()) і engine_docs(section?)
(docs/API.md, кешований за mtime, той самий патерн, що GUIDE.md у
NyxilumMcp). "Скріншот вікна гри" - свідомо поза обсягом v1.
Перевірено живцем: 7 тестів (включно з РЕАЛЬНИМ запуском
tests/headless_logic_test.nx ЧЕРЕЗ сервер, підтверджує, що
relative-import реально резолвиться) і справжній MCP-handshake
(initialize) через stdio-транспорт.

ВЕСЬ план NyxilumEngine (Кроки A-D) завершено за один сесійний день
(22.09.2026), одразу після завершення мовного плану N12-N16.

23.09.2026: на прохання "запусти рушій" - жива headless-симуляція
(падаючий блок, зіткнення з гравцем) виявила РЕАЛЬНИЙ баг:
examples/dodge.nx не імпортував aabbOverlap/notifyCollision, хоча
checkCollisions() викликає їх усередині себе (NyxilumLang's selective
import вимагає явного переліку навіть опосередковано використаних
імен) - гра впала б у першу реальну колізію на екрані. Виправлено
(коміт 98660a1), додано реальний регресійний тест
testFrameStepFunctions() у tests/headless_logic_test.nx (перевірено
санітарно - тимчасове прибирання імпорту відтворило ту саму помилку),
main() розбито на testBasics()/testFrameStepFunctions() (закрило й
anylint's long-function). CI підтверджено зеленим після фіксу.

Також README.md уточнено: НЕ "Windows-only" суцільно - логіка рушія
(GameObject/Scene/AABB-колізії) кросплатформна й перевірена живцем на
Linux, лише реальне вікно гри (createCanvas/малювання) потребує
Windows Forms.

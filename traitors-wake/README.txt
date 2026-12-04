ПРОЄКТ: traitors-wake

ОПИС
Roblox-гра "Traitors Wake" — соціальна дедукційна гра (у стилі "The Traitors"/Among Us): гравці отримують ролі Traitor/Innocent, виконують завдання на карті, голосують за вигнання підозрюваних. Код синхронізується в Roblox Studio через Rojo — живе в git як звичайні .lua файли, а не всередині бінарного .rbxl. Це РАННІЙ РОБОЧИЙ ПРОТОТИП (фази 0-2 і частина фази 3 плану розробки), не готова гра — сам README прямо перелічує, які модулі є лише заглушками.

ТЕХ-СТЕК
- Roblox Lua (Luau), Rojo для синхронізації файлів з Roblox Studio (default.project.json мапить src/ на ServerScriptService/ReplicatedStorage/StarterPlayerScripts)
- Архітектура на RemoteEvent'ах (src/shared/Remotes.lua) для клієнт-серверної комунікації

АРХІТЕКТУРА
- default.project.json — конфігурація Rojo, визначає розкладку DataModel
- src/server/ (ServerScriptService.Server):
  - RoundManager.lua — центральний координатор: стан лоббі/раунд/голосування/кінець раунду, телепорт гравців по спавнах, застосування бонусів скілів (WalkSpeed/MaxHealth через Attributes), запускає й координує всі інші менеджери
  - RoleManager.lua — ЗАГЛУШКА: усі гравці отримують роль Innocent, Traitor не призначається
  - VoteManager.lua — ЗАГЛУШКА: чекає задану тривалість і завершує голосування без реального підрахунку голосів чи вигнання
  - MapGenerator.lua — ЗАГЛУШКА: повертає фіксований набір точок (спавни/вороги/завдання), не процедурну карту
  - EnemyManager.lua — ЗАГЛУШКА: не спавнить ворогів, лише задовольняє інтерфейс
  - EquipmentManager.lua — робоча реалізація: меч для Виживших (проти ворогів), прихована здібність "Shadow Strike" для Зрадника (вбиває найближчого не-зрадника з відкатом)
  - TaskManager.lua — робоча реалізація: точки завдань на карті, зникають при наближенні гравця, дають вибір скілу
  - SkillManager.lua — робоча реалізація: вибір 1 з 3 скілів у стилі Hades (швидкість/здоров'я/урон мечем/лайфстіл), зберігається як Attribute гравця
  - ProgressionManager.lua — ЗАГЛУШКА: тимчасове збереження через сирий DataStore, планується заміна на ProfileService
  - ShopManager.lua — ЗАГЛУШКА магазину без реального контенту
  - init.server.lua — точка входу серверної частини
- src/client/ (StarterPlayerScripts.Client): HUD.lua (стан гри/роль), VoteUI.lua (індикатор голосування), SkillSelectUI.lua (вибір скілу, 3 картки), init.client.lua — точка входу; HUD і VoteUI за README теж були відсутні в git і додані як мінімальні робочі заглушки UI
- src/shared/ (ReplicatedStorage.Shared): Constants.lua, Skills.lua (список скілів), Remotes.lua (обгортка над RemoteEvent'ами)

ВАЖЛИВА ІСТОРІЯ З README: заглушки-модулі (RoleManager, VoteManager, MapGenerator, EnemyManager, ProgressionManager, ShopManager, а також клієнтські HUD/VoteUI) були додані не як частина дизайну, а тому що відповідні файли просто НЕ БУЛИ закомічені в git — без них сервер/клієнт падали при завантаженні з "module not found". Тобто це мінімальні placeholder-и, щоб гра взагалі стартувала в Studio, а не реалізована функціональність.

ЗНАЙДЕНА ПРОБЛЕМА: перезапуск раунду (перевірено особисто читанням RoundManager.lua)
Цикл раунду: LOBBY -> (Players.PlayerAdded запускає tryStartLobbyCountdown) -> IN_ROUND -> VOTING -> ENDED -> LOBBY. Проблема в тому, що tryStartLobbyCountdown підключений ЛИШЕ до події Players.PlayerAdded (RoundManager.init, рядки 107-109). Коли раунд завершується і стан повертається в LOBBY (startRound, рядки 76-81: setState(LOBBY), starting = false) — ніщо не викликає tryStartLobbyCountdown повторно для гравців, які вже перебувають на сервері. Якщо після завершення раунду жоден НОВИЙ гравець не заходить на сервер (типова ситуація — ті самі гравці лишаються грати наступний раунд), лоббі-відлік ніколи не запуститься знову, і гра застрягає в стані LOBBY назавжди, доки хтось не приєднається наново. Це реальний бага рестарту раунду, не позначений у README/TODO.

СТАН ГОТОВНОСТІ
Робочий прототип для соло-тестування в Studio (MIN_PLAYERS навмисно занижено до 1, є TODO повернути до 4+). Немає стін/дверей на карті (лише відкриті кольорові кімнати), реального контенту магазину, безпечного збереження прогресу, балансу ролей і живого плейтестингу — усе перелічено як наступні кроки в ROBLOX_GAME_DEV_PLAN.md.

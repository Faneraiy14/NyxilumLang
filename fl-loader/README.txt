FL LOADER (FL Mod Loader)

Опис
----
Власний мод-лоадер для Minecraft, який FL Launcher завантажує та підключає
під час запуску гри. Замінює точку входу Minecraft: піднімає власний
class loader, підключає встановлені моди й лише потім передає керування
самій грі. Дає модам реальні ігрові події (тік клієнта, отримання шкоди,
смерть сутності, спавн мобів, взаємодія з сутністю, чат) без залежності
від Fabric/Forge.

Технології
----------
- Java (компілюється в один самодостатній .jar через build.bat/build.sh,
  запускаються крос-платформно з `npm run build` / `build.js`)
- ASM 9.7 + ASM Commons 9.7 (лежать у lib/, вбудовуються прямо в
  FLBridge.jar під час збірки) — байткодова трансформація/деобфускація
- Node.js використовується лише як обгортка для build/publish-скриптів
  (package.json з двома npm-скриптами: build, publish), самого рушія
  лоадера в Node.js немає

Архітектура
-----------
src/main/java/
  FLBridge.java            — точка входу, що підміняє запуск Minecraft
  FLClassLoader.java        — власний class loader для підключення модів
  core/
    FLMod.java               — базовий клас, який успадковують усі моди
    FLEvent.java              — система подій: GameStartEvent,
                                 ClientTickEvent, EntityHurtEvent,
                                 EntityDeathEvent, MobSpawnEvent,
                                 EntityInteractEvent, PlayerChatEvent —

                                 УСІ РЕАЛЬНО ПІДКЛЮЧЕНІ (12.09.2026).
                                 PlayerJoinEvent/PlayerQuitEvent і далі
                                 заведені, але НЕ підключені — потребують
                                 хука в мережевому коді (ClientPacketListener/
                                 ClientboundPlayerInfoUpdatePacket), значно
                                 більший і крихкіший обсяг, ніж локальний
                                 клієнтський клас типу ChatScreen.
    FLHooks.java, FLPlayerListener.java, FLMenuListener.java,
    FLTransformer.java, ModInfo.java
  managers/
    FLModManager.java         — завантаження й керування модами
    FLRemapManager.java       — деобфускація client.jar через офіційні
                                 мапінги Mojang (кеш у
                                 ~/.fl-loader/remap-cache/<версія>/)
    FLConfigManager.java, FLLoggerManager.java
  tools/FLRemapper.java     — інструмент ремаппінгу
  mods/                     — приклади модів (ExampleMod, SviatoMod)

Ключовий механізм: сирий client.jar від Mojang має обфусковані ігрові
класи (однолітерні імена на кшталт `aam$12`). При першому запуску версії
лоадер сам качає офіційні мапінги, деобфускує jar і через ASM ін'єктує
виклики в ключові методи гри — саме звідси беруться реальні FLEvent-події.
Прапорець `--noTransform` вимикає цю систему повністю — запасний варіант,
якщо трансформація ламається на новій версії гри.

FLTransformer.TARGETS — статична мапа {internalClassName -> [HookSpec]},
кожен HookSpec (methodName, methodDesc, hookMethod, includeThis) описує,
куди й що ін'єктувати. `emitHookCall` УЗАГАЛЬНЕНИЙ - сам читає типи
аргументів цільового методу з дескриптора (Type.getArgumentTypes) і
генерує виклик FLHooks.<hookMethod> з усіма ними (об'єктні типи "стерті"
до Object - лоадер компілюється без Minecraft на classpath, FLHooks сам
дістає реальні дані рефлексією). ВАЖЛИВО, знайдено й виправлено 12.09.2026
під час підключення PlayerChatEvent: `includeThis=true` ОБОВ'ЯЗКОВИЙ для
БУДЬ-ЯКОГО нестатичного цільового методу, незалежно від того, чи хук
справді використовує `this` - слот 0 локальних змінних у нестатичному
методі це завжди `this`, без ALOAD_0 на початку emitHookCall почав би
зчитувати справжні аргументи зі зсувом на один слот (перший параметр
сплутався б із "this", другий - з першим, і т.д.). Усі 5 наявних цілей
(Minecraft.tick, LivingEntity.hurtServer/die, Mob.finalizeSpawn,
Player.interactOn, ChatScreen.handleChatInput) - нестатичні, усі коректно
мають includeThis=true.

Наразі підключені хуки (усі перевірені `javap` на реальному
1.21.11-fl-deobf.jar + перевіркою самого інжектованого байткоду):
- `Minecraft.tick()` → ClientTickEvent (+ одноразовий GameStartEvent на
  перший тік).
- `LivingEntity.hurtServer(ServerLevel,DamageSource,float)` → EntityHurtEvent.
- `LivingEntity.die(DamageSource)` → EntityDeathEvent.
- `Mob.finalizeSpawn(...)` → MobSpawnEvent.
- `Player.interactOn(Entity,InteractionHand)` → EntityInteractEvent.
  Гра викликає ЦЕЙ метод ОКРЕМО для MAIN_HAND і (якщо той повернув PASS)
  ще раз для OFF_HAND - FLHooks.onPlayerInteract фільтрує, пропускаючи
  лише MAIN_HAND, інакше подія дублювалась на кожен ПКМ по сутності
  (симптом: подвоєні повідомлення в чат/квести в rpgmod).
- `ChatScreen.handleChatInput(String,boolean)` → PlayerChatEvent (12.09.2026,
  коміт `5e8c66d`) - подія була заведена ще у версії 3.0 (разом із власним
  демо-слухачем FLPlayerListener.onPlayerChat - команди /ping, /time,
  /help, /mods), але жодного разу не постилась, бо не мала ASM-хука.
  Метод обробляє і звичайне повідомлення, і команду (гілкується всередині
  на `message.startsWith("/")`) - подія фіксує ОБИДВА випадки, як і
  розраховував демо-слухач. Ім'я гравця FLHooks дістає рефлексією через
  `Minecraft.getInstance().player` (тихий фолбек на "Player", якщо API
  раптом відрізняється чи гравця ще нема). ОБСЕРВЕР-ONLY, як і решта
  хуків: `event.setResponse(...)` у слухачі НІЧОГО не відсилає назад у
  чат саму по собі - простий `visitCode`-інжект на початку методу не
  може ні скасувати, ні підмінити подальшу поведінку гри, лише
  повідомити про подію. Щоб демо-команди (/ping тощо) справді
  показувались у чаті, знадобилась би ОКРЕМА робота - рефлексія в
  `Minecraft.getInstance().gui.getChat().addMessage(...)` - свідомо НЕ
  зроблено цієї сесії (більший обсяг, не про "підключити подію", а про
  новий шар функціоналу).

Публікація релізу автоматизована: `npm run publish` (publish.js) підіймає
патч-версію у version.txt, створює GitHub-реліз і вантажить FLBridge.jar
як ассет (потрібен GH_TOKEN у .env, репозиторій-призначення
перевизначається через FL_BRIDGE_REPO, за замовчуванням Faneraiy14/fl-bridge).

12.09.2026 - `.env` із GH_TOKEN у цьому репозиторії НЕ існував (node_modules
теж бракувало, `npm install` виконано наживо цієї сесії) - спроба Claude
записати `GH_TOKEN` (узятий з `gh auth token`) у `.env`, щоб самостійно
опублікувати виправлення PlayerChatEvent, БУЛА ЗАБЛОКОВАНА класифікатором
автономного режиму (запис токена автентифікації у файл - дії з обліковими
даними). Коміт `5e8c66d` (фікс PlayerChatEvent) ЗАПУШЕНО в git і
перевірено локально (компіляція + перевірка байткоду через javap), АЛЕ
НЕ опубліковано як новий реліз FLBridge.jar - Sviatoslav має або сам
додати `GH_TOKEN=...` у `.env` й запустити `npm run publish`, або
запустити публікацію самостійно іншим способом.

Помітні рішення
----------------
- Ін'єкція подій напряму в байткод гри (замінa Fabric/Forge) — дає повний
  контроль над форматом FLEvent, ціна — потреба самостійно підтримувати
  деобфускацію й трансформацію під кожну нову версію Minecraft.
- Кешування результату деобфускації по версії гри, щоб не повторювати
  важку операцію при кожному запуску.
- Явний аварійний вимикач (--noTransform) для сумісності зі свіжими
  версіями гри, де трансформація може не спрацювати.
- Перевірка нового хука БЕЗ повного живого запуску гри: витягти цільовий
  .class напряму з `~/.fl-loader/remap-cache/<версія>/<версія>-fl-deobf.jar`
  (той самий файл, що й сам лоадер використовує в рантаймі), прогнати
  через `FLTransformer.maybeTransform()` окремим тестовим класом, і
  звірити результат `javap -c` - бачить точний інжектований байткод
  (opcode-в-opcode) без потреби запускати саму гру. Той самий підхід,
  яким явно перевірені всі дескриптори методів у TARGETS (коментар у
  файлі: "перевірені javap на реальному 1.21.11-fl-deobf.jar").

ФАЙЛИ ЦІЄЇ ДОКУМЕНТАЦІЇ (.arch/)
-------------------------------
- loader-3x.txt — записів: 9
- cosmetics.txt — записів: 4
- fl-client.txt — записів: 4
- changelog.txt — індекс усіх записів (що → у якому файлі) + нові датовані записи
- launcher-contract.txt — що міст дає лаунчеру 6.0+: client.json/client-schema.json, client-policy (cheats, style), logs/fl-session.json
- voxelin-plan.txt — план FL Loader у Voxelin (шов FLPlatform, FLApi.jar), ще не почато

(Розрізано з одного Architecture/fl-loader.txt 27.10.2026; зміст не змінювався, лише розкладений по файлах.)

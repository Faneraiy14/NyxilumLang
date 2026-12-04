fl-qol-mods
===========

Опис
----
Невеликі «ходові» моди для FL Loader (власний мод-лоадер FL Launcher), один jar на мод, один код на всі версії Minecraft 1.14.4-26.3.
Репо локальне, ПРИВАТНЕ (рішення 15.10.2026), гілка main; на GitHub не створювалось (потрібен прямий «так»).
Усе - власний дизайн; код Sodium/AppleSkin/Zoomify/OptiFine не використовується.

Технології
----------
- Java, `--release 8` (1.14.4 працює на JVM 8). Без залежностей: компілюється проти ../fl-loader/build/FLBridge.jar.
- Мод = FLMod + @ModInfo; нічого з Minecraft не імпортує - усе через рефлексію (FLNames: Mojang-імена -> рантайм-імена).
- build.sh: свіжа build/work.XXXXXX щоразу (нічого не видаляє), `bash build.sh test` - ще й тести математики.

Архітектура
-----------
src/main/java/qol/zoom/   ZoomMod (події), ZoomMath (чиста математика: tan-FOV, ease, колесо, чутливість), ZoomConfig (config/fl-zoom.properties)
src/main/java/qol/hunger/ HungerMod (HUD), HungerMath (чиста математика їжі), FoodReader (рефлексія: дві моделі даних про їжу)
src/test/java/...         тести без фреймворку (java -cp ... *Test), 1036 + 19 перевірок
mods/*.jar                результат збірки (у .gitignore)

Хуки мод заявляє у маніфесті jar-а: `FL-Hooks: FOV_MODIFY,SCROLL` (FLZoom), `HUD_RENDER` (FLHunger). Лоадер читає маніфести ДО вживлення
(FLTransformer.hooksFromMods; core-каталоги завжди, mods/ лише з userMods). Це зміна в fl-loader (коміт 4ca449a, ще НЕ випущена як FLBridge-реліз).

Помітні рішення
---------------
15.10.2026, FLZoom 0.1.0 + FLHunger 0.1.0 (перша версія)
- Новий тип хука в лоадері: RETURN-filter (FLTransformer.addRetFilter): перед FRETURN/DRETURN значення проходить FLHooks.filter(event, значення); на початку методу
  фіксуються аргументи (<EVENT>_BEGIN). Лише стек, без локальних змінних і нових кадрів -> безпечно для verifier. Агент-режим через System property "fl.filter".
- FOV_MODIFY: GameRenderer.getFov(Camera,float,boolean) на 1.14.4-1.21.11 (повертає double до 1.21.1, float з 1.21.2; 3-й параметр false = FOV руки, його
  НЕ чіпаємо) і Camera.calculateFov(float) на 26.1-26.3 (рука окремо: calculateHudFov). Перевірено FLProbe на 16 версіях. Помилка розвідки: спершу вважав, що
  на 26.x метод у GameRenderer - насправді в Camera.
- SCROLL став cancel-хуком (раніше лише спостерігач): FLHooks.cancel пересилає колесо у FLInput.onScroll і потім віддає HookCancelEvent слухачам. Зум забирає колесо в хотбара.
- Зум: збільшення в N разів через tan (не ділення кута), плавність exp-ease від dt (не залежить від FPS), колесо змінює ціль, чутливість миші ~ factor^-0.75.
  Політика cheats із client-policy діє лише коли лаунчер видав policy-файл (без нього зум працює).
  dev: FL_ZOOM_FORCE=<N> тримає зум без клавіші (для знімків). Ризик: чутливість миші тимчасово змінюється в options; відновлюється при відпусканні/вимкненні/shutdown-хуку.
- Ситість (FLHunger): HUD-хук, малювання лише прямокутниками й текстом (FLDraw не має спрайтів): золота смужка = saturation, червона лінія = exhaustion (0..4),
  зелена пульсація й підпис «+N | +S (-W)» для їжі в руці. Модель їжі: до 1.20.4 Item.getFoodProperties()+getNutrition/getSaturationModifier, насичення = n*mod*2;
  з 1.20.5 ItemStack.get(DataComponents.FOOD) -> nutrition()/saturation() (абсолютне). Перевірено javap на 1.21.1 і 1.20.6.
- Не виконано/ризики: вертикальна позиція бару голоду фіксована (h-39) - зміститься при модифікаціях HUD іншими модами; Етап «оновлення версій» ще попереду.
- matrix.js: новий ключ --coreModsFrom <тека> (копіює jar-и в core-mods-ext) для живих перевірок модів.

2026-10-15 (вечір) — 12 модів, ОПУБЛІКОВАНО
- Моди (усі 0.1.0, один jar на мод, 1.14.4-26.3): FLZoom, FLHunger + нові FLEffects, FLBlockInfo, FLLowHealth, FLDurability, FLWorldInfo, FLToggleSneak, FLStatusNumbers, FLPickupLog, FLCopyCoords, FLInvFull.
  Спільне: qol.common (Props - конфіг із типовими значеннями й dev-перекриттям FLQOL_OVERRIDE; HudMod - слухачі, F1/нема гравця, вимкнення після 3 помилок ПОСПІЛЬ; Keys - клавіша з запасним значенням; Compat - різниці API старих версій).
- Публікація: FLBridge v3.13.0 (Faneraiy14/fl-bridge, Latest; нові хуки FOV_MODIFY, SCROLL-cancel, HUD_RENDER для <1.20, FL-Hooks у маніфесті) і FL Mods v1.0.0 (Faneraiy14/fl-mods, 12 jar + mods.json; перевірено curl: sha1/size збігаються, latest/mods.json віддається).
  Усі моди вимагають FL Loader 3.13+ (старий міст ігнорує FL-Hooks - моди мовчать).
- Перевірка: живий запуск 19 версій (1.14.4,1.15.2,1.16.5,1.17.1,1.18.2,1.19.4,1.20.1/4/6,1.21.1/4/8/9/10/11,26.1,26.1.2,26.2,26.3) - усі OK без попереджень модів; Fabric-агент на 1.20.1, 1.21.11, 26.2.
  Живий тест знайшов баги, яких не ловили тести математики (KEY_LEFT_SHIFT->KEY_LSHIFT; getMoonPhase/getDayTime/ItemStack.getDescriptionId зникли в нових версіях; getInventory/getX/getEyeY/getWindow/setDown/keyShift різні до 1.17; біом у 1.16-1.17; на 1.14-1.18 коди клавіш з GLFW).
- Не підтверджено наживо: реальні натискання клавіш (C, Shift, Y; у тесті - dev-прапорці FL_ZOOM_FORCE/FL_COPYCOORDS_FORCE); розігрів PickupLog проти «підбору» всього інвентаря при вході (перевірено лише логікою - тестовий гравець без інвентаря).
- Тестова оснастка: matrix.js --coreModsFrom, --serverCmds (команди лише на СВІЙ тестовий сервер), joinArgs/FLSmoke.devAutoJoin для <1.20 (--server конектить до кінця завантаження ресурсів -> NPE в ModelManager), thirdPersonView для 1.14.4.

2026-10-15 (ніч) — FLLegend 0.1.0, етап 1 (коміт a6e321f, лише локально; НЕ перевірено наживо, НЕ опубліковано; на паузі - Святослав перейшов на Voxelin)
- Мод-дерево цілей «веде за ручку» (план: ~/.claude/plans/tender-rolling-dragonfly.md; режими Новачок/Середній/Хардкор). Пакет qol.legend, jar FLLegend, FL-Hooks: HUD_RENDER,SCREEN_RENDER,MOUSE_BUTTON,SCROLL.
- build.sh тепер копіює src/main/resources у jar (мовні файли qol/legend/lang/uk_ua|en_us.properties, UTF-8).
- core/ (без Minecraft): Tree (передумови «проходяться крізь» приховані вузли - дрібні кроки лише для Новачка, вузли новіших версій з minMc), Cond (adv/item/kill/armor/xp/manual/all/any), Progress (<світ>/fl-legend/progress.properties, атомарний запис tmp->rename; двокрапка в ключах kill.* екранується Properties.store), Lang, Ver.
- data/Trees: ~85 вузлів на ванільних досягненнях, що є з 1.14.4 (перелік витягнуто з client.jar 1.14.4 і 26.3; break_diamond_hoe у 26.3 зник - не використовується).
- game/: лише одиночна гра; раз на секунду знімок гравця збирається НА СЕРВЕРНОМУ потоці (server.execute), там же умови, нагороди (give / experience add / execute ... playsound - однаковий синтаксис 1.14.4-26.3), облік вбивств з ENTITY_DEATH. API звірено javap на 1.14.4/1.16.5/1.21.11/26.3: тека світу getWorldPath(LevelResource.ROOT) з 1.16, до того - батько getWorldScreenshotFile(); досягнення Advancement.getId() -> AdvancementHolder.id() з 1.20.2; performCommand -> performPrefixedCommand з 1.19; реєстр предметів Registry.ITEM -> BuiltInRegistries.ITEM з 1.19.3.
- ui/: HUD (наступні цілі з прогресом, підказки Новачку, сповіщення, вибір режиму клавішами 1/2/3), TreeScreen поверх GenericMessageScreen (як ClientMenu). SCREEN_RENDER був лише з 1.19.4 - сесія лоадера додала 1.14.4-1.19.3 + FLDraw.item/stackOf/literal (fl-loader main, FLBridge 3.13.1 ще не випущено).
- Тести: LegendCoreTest 8493 перевірки, вкл. повне проходження кожного режиму на 13 версіях. Далі: іконки FLDraw.item, живий тест матрицею (потрібен --singleplayer у matrix.js - запит у сесії лоадера), етапи 2-5.
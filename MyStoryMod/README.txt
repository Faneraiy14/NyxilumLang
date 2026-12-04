MyStoryMod
==========

Назва й суть
------------
"My Story Mod" — великий сюжетний мод для Minecraft ("Сюжет: Епоха
Петлі") з багатосезонною історією: власні виміри, боси, NPC з діалогами,
розгалужені кінцівки, десятки досягнень (advancements), кастомні
сутності з унікальними моделями/текстурами. За кількістю обробників
подій і сутностей — один з найбільших проєктів у переліку.

Важливе уточнення (розбіжність з README)
-----------------------------------------
README у корені репозиторію — це НЕЗМІНЕНИЙ шаблонний README від
NeoForge MDK (посилається на NeoForged/NeoForm-мапінги, `gradlew`
NeoForge-стилю). Це не відповідає реальному стеку проєкту: build.gradle
використовує плагін `fabric-loom`, залежності `fabric-loader` і
`fabric-api`, Yarn-мапінги, а вхідні точки в fabric.mod.json
(`ModInitializer`) — усе це Fabric, не NeoForge. README варто оновити
або видалити — по факту він від шаблону-заготовки і ніколи не
редагувався під цей мод.

Тех.стек
--------
- Java 21, Minecraft 1.21.11, Fabric Loader 0.19.3, Fabric API
  0.141.4+1.21.11, Yarn-мапінги 1.21.11+build.6.
- Збірка Gradle (fabric-loom 1.17.17), CI на GitHub Actions
  (.github/workflows/build.yml).
- mod_id: mystorymod, ліцензія MIT, автор Fanerka25.

Архітектура
-----------
Пакет com.story.mystorymod, основні розділи:
- MyStoryMod.java (ModInitializer) — точка входу: реєструє сутності
  (ModEntities), обробники подій, лут-таблиці (додає сюжетні записки
  в ванільний лут підземель/покинутих шахт через LootTableEvents),
  мережеві пакети (StatsPayloads) і десятки окремих *Handler-класів.
- MyStoryModClient.java — клієнтська точка входу (рендери сутностей,
  GUI).
- StoryManager.java — PersistentState (зберігається у світі, переживає
  рестарт сервера): величезний набір прапорців-флагів прогресу сюжету
  на гравця й на світ (чи заспавнено записку, чи вбито боса, позиції
  згенерованих структур тощо) — фактично "save-файл" сюжету.
- events/ — основна логіка мода, десятки Handler/Generator класів,
  кожен відповідає за одну сюжетну гілку чи структуру: ChestOpenHandler,
  NoteHandler, StabilizerHandler, SpiritHandler, SkillJournalHandler,
  RiftHandler, EchoHandler, генератори підземель/вимірів
  (CradleGenerator, CrucibleGenerator, LabyrinthGenerator,
  MezhyddiaGenerator, VillageGenerator тощо), обробники босів
  (CrucibleBossHandler, EndBossHandler, NetherMiniBossHandler,
  SeamCoreHandler), фінали сезонів (FinaleHandler, Season2FinaleHandler,
  Season3FinaleHandler — розгалужені кінцівки).
- entity/ — власні сутності-персонажі й боси (GorbatykEntity/BossEntity,
  LunaEntity, WitnessEntity, CrucibleLordEntity, MemoryDragonEntity,
  MezhyddiaWraithEntity та інші), реєструються через ModEntities.
- client/render, client/model — кастомні рендери й моделі для кожної
  сутності (текстури — src/main/resources/.../textures/entity/).
- client/gui/StatsScreen.java — вікно прокачки/статистики гравця,
  відкривається мережевим пакетом (network/StatsPayloads).
- item/ — утиліти для кастомних предметів сюжету (записки, "осколки",
  "фрагменти волі" — ShardUtil, WillFragmentUtil, SeamEchoUtil,
  StoryBooks).
- resources/data/mystorymod/ — власні виміри (dimension/mezhyddia.json,
  loop_void.json), NBT-структура старту (start_castle.nbt), десятки
  advancement-JSON для сюжетних досягнень.
- Локалізація: en_us.json і uk_ua.json.

Дизайн-рішення
--------------
- Прогрес зберігається на рівні world-save (PersistentState), а не в
  NBT гравця — переживає навіть якщо гравець десь загубить дані.
- Сюжет розбитий на "сезони" й "частини", кожна зі своїм
  генератором структури й обробником — модульна структура під великий
  обсяг контенту, а не один монолітний клас.
- У dev-запуску (loom.runs.client) зафіксований конкретний нік
  ("Fanerka25") — навмисно, щоб кожен `runClient` не створював новий
  UUID і не "губив" особистий прогрес гравця при кожному релончі.

ПРОЄКТ: rpgmod-fl-loader

ОПИС
Java-мод "RPG Progression" для власного Minecraft-лоадера fl-loader (сусідній проєкт ../fl-loader, від якого цей мод повністю залежить). Додає прокачку персонажа, елітних мобів ("боси"), нову зброю й броню, NPC з квестами та бос-файт поверх ванільної гри — без реєстрації нових Minecraft-сутностей/предметів (fl-loader цього поки не підтримує), а через посилення й перейменування ванільних об'єктів.

ТЕХ-СТЕК
- Java (компілюється напряму через javac, без Maven/Gradle — див. build.sh)
- Пакується вручну через jar cfm у RpgMod.jar з кастомним маніфестом (FL-Main-Class)
- Взаємодія з net.minecraft.* виключно через рефлексію (ReflectUtil) — мод компілюється без Minecraft на classpath
- Опційний Minecraft data pack (JSON-рецепти) для крафту предметів мода

АРХІТЕКТУРА
- build.sh — знаходить сусідній fl-loader (../fl-loader або ../../fl-loader як fallback), за потреби збирає його, компілює src/main/java/rpgmod/*.java у out/, пакує mods/RpgMod.jar
- src/main/java/rpgmod/RpgMod.java — точка входу мода, підписується на реальні події fl-loader (core.FLEvent: ClientTickEvent, EntityHurtEvent, EntityDeathEvent, MobSpawnEvent, EntityInteractEvent)
- ReflectUtil.java — обгортка для рефлексивного виклику net.minecraft.* API (мод не має Minecraft-класів на classpath при компіляції)
- PlayerProgress.java — рівні/досвід гравця, зберігання прогресу в config/rpgmod_progress.json
- EliteRegistry.java / MobUpgrade.java — логіка "елітних" мобів (~12% шанс при спавні, ×3 HP, ×2 урон, префікс імені)
- WeaponSystem.java / ArmorSystem.java — видача мисливського клинка (підпал ворога) і мисливської броні на певних рівнях
- BossSystem.java — бос "Лісовий Тиран" (посилений Ravager, ×6 HP/×3 урон) як фінальний квест
- NpcSystem.java / QuestSystem.java — спавн NPC (Villager, заморожені й перейменовані), видача/здача квестів, прогрес у config/rpgmod_quests.json; працює лише в одиночній грі (потрібен прямий доступ до ServerLevel)
- HintProvider.java / GuidanceMode.java / HudMessenger.java — три режими підказок (FULL/PARTIAL/NONE) через actionbar, налаштовується в config/rpgmod_settings.json
- datapack/ — окремий Minecraft data pack (pack.mcmeta + data/rpgmod/recipe/*.json) з рецептами крафту мисливського спорядження, встановлюється вручну в світ гравця

НОТАТКИ АВТОРА (з README, чесно позначені як незавершене)
- Рецепти крафту з datapack ніколи не тестувались наживо — можлива розбіжність формату components між патчами 1.21.x.
- NPC/квести не пройшли повний живий тест "зайти у світ і клікнути" — виклики звірені через javap на реальному класі й код компілюється, але автор не зміг довести прогін до кінця (технічна проблема з тестовим client.jar, не пов'язана з кодом).
- Заплановане, але не зроблене: справжні нові EntityType/Item замість перейменованих ванільних, атрибути/бонуси на броню (зараз просто косметика), автоустановка data pack.

ЗВ'ЯЗОК З FL-LOADER
Мод не є форком чи дублікатом fl-loader — це окремий залежний проєкт, що використовує події, які fl-loader реально інжектить через ASM (FLTransformer) у деобфускований клієнтський jar. До відповідних змін у fl-loader ці події існували лише як мертвий код.

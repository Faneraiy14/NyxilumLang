HX — рушій HEXFALL (закритий; про нього можна розповідати, код не публікується)
Тека: ~/Projects/hexfall-engine. Гра ~/Projects/hexfall підключає його як бібліотеку.

Будова
  include/hx/hx.h       один заголовок, що підключає все; простір імен hx
  math2d.h, math3d.h    V2/Color/Rng; V3/M4/камера (Camera3D)
  gfx.h/.cpp            2D пачками: прямокутники, кола зі світінням (SDF), градієнти, піксельний шрифт UTF-8
  font.h                шрифт 5x7: латиниця, цифри, українська кирилиця
  mesh.h/.cpp           3D: MeshBuilder (box/cone/sphere/crystal) + Renderer3D (плоске світло, світіння)
  assets.h/.cpp         файли: readAsset("lang/uk.txt") — ПК: assets/ поруч з exe або вище; Android: з APK
  store.h/.cpp          збереження «ключ=значення»
  i18n.h/.cpp           переклади з assets/lang/<код>.txt, список мов у languages.txt, мова пристрою
  ui.h                  easeOut/easeOutBack, fitPx, boldText, inRect
  pointer.h             тап/перетягування для меню
  app.h/.cpp            hx::App: вікно, GL ES2, цикл з фіксованим кроком, пауза, скріншоти, СЦЕНАРІЇ

Для ШІ та автотестів (головна фішка)
  hexfall --script файл.hxs   (або --run "команда; команда")
  команди рушія: wait N, tap X Y (частки екрана), press/move/release, key NAME, hold/unhold, text, shot F.bmp, log, quit
  команди гри (onCommand): state lobby|select|profile|settings|info K|play K, lang, trophies, autoplay, dump F.json, missing
  У режимі сценарію час детермінований (1 крок = 1 кадр), vsync вимкнено.
  Приклад: hexfall/tests/menu.hxs

Збірка
  ПК: make (build/libhx.a); гра збирає рушій сама (make у hexfall).
  Android: hexfall/android/app/jni/src/Android.mk компілює ../hexfall-engine/src/*.cpp разом з грою.

Плани: формат моделей .hxm (частини + анімації) з перезавантаженням без перезбірки, звук,
MCP-сервер hexfall-dev (збірка/сценарій/скріншот/дамп як інструменти), окремий приватний репозиторій.

Моделі .hxm (з 08.11.2026)
  model.h/.cpp   Model (частини-вузли + анімація формулами), ModelLib (assets/models/<ім'я>.hxm,
                 reloadChanged() — гаряче перезавантаження на ПК за часом зміни файлів, include теж стежиться).
  Формули компілюються в дерево при завантаженні, константи згортаються. Змінні — глобальні слоти animVar("ім'я").
  Помилки — «файл:рядок: опис» (Model::errors / ModelLib::errors). Довідка для моделерів — hexfall/assets/models/README.txt.

Режим без вікна (--headless): та сама App без графіки — основа ігрового сервера і тестів без екрана.
Мережа (hx/net.h): UDP-сокет, пакування байтів, NetNode (сервер/клієнт, пінг, втрати, імітація поганої мережі).
Тести рушія: make test.
Звук (hx/audio.h): мікшер + синтезатор; звуки описуються текстом (sounds.txt), без аудіофайлів.
Windows: hx/gl.h вантажить функції GL (ES2-профіль або запасний GL 2.1). Збірку робить гра: make windows.

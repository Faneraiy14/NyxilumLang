Voxelin на NyxilumLang (voxelin-nx)
====================================

СТАТУС: ПРИЗУПИНЕНО з 08.11.2026 (рішення Святослава; деталі - changelog.txt, останній запис).

ЩО ЦЕ
Порт гри Voxelin з Java на NyxilumLang (системний режим x86-64).
Програма компілюється в машинний код: nx compile-native або nxc --elf із NyxilumLang/selfhost.
Без JVM і без сторонніх бібліотек. Виняток - драйвер відеокарти для клієнта: через нього малюють усі ігри.

Рішення ухвалено 05.11.2026 (шлях Б): гра переписується на мову Святослава. Своєї JVM не робимо.
План і етапи V1-V7 - у NyxilumLang/SYSTEMS_ROADMAP.md, розділ «Voxelin на NyxilumLang».

ДЕ ЩО
- Локально: ~/Projects/voxelin-nx. GitHub: Faneraiy14/voxelin-nx (приватний).
- Java-версія (еталон): ~/Projects/voxelin-java, на GitHub - `voxelin`.
- src/lib/: std.nx (StrBuf, Vec, Map), jmath.nx (StrictMath/FdLibm і Math.floor/round...),
  jtext.nx (strip/split/parseInt/parseDouble/hashCode як у Java), jrandom.nx (SplittableRandom), numparse.nx.
- src/core/chunk.nx - Chunk, Section, Pending (відкладені скрині/моби від структур).
- src/api/block_settings.nx, src/core/blocks.nx - реєстр блоків; src/content/vanilla.nx - 75 ванільних блоків.
- src/content/texgen.nx - 61 текстура (TextureGen).
- src/core/gen/noise.nx - шум; terrain.nx - звичайний світ (terrainNew без структур, terrainNewS зі структурами, locate);
  structure_template.nx - формат .vxs; structure_placer.nx - структури, села, locate;
  dimensions.nx - Енд, Незер, Міжсвіття.
- src/content/structures.nx - 17 ванільних шаблонів (ЗГЕНЕРОВАНО з Structures.java, не правити руками).
- tests/run.sh - кожен порт звіряється зі справжнім Java-кодом: тест на Nx і tests/java/*Ref.java,
  що викликає код з ../voxelin-java. Вивід має збігатися побайтово. tests/data/vxs_cases.txt - 42 випадки розбору .vxs.

ПРАВИЛА ПОРТУ
- Java-версія - еталон. Новий файл не вважається перенесеним, доки його тест не дасть те саме, що Java.
- sin/cos/pow - лише StrictMath. Math.* у HotSpot відрізняється в 3-10% випадків.
- Обмеження мови: до 6 цілих параметрів (разом із self) - решту через глобалі (pl_ox/pl_oz/pl_sd, tg_*);
  адреса функції для callptr - тип ptr<void>; глобалі-вказівники ініціалізуються null.
- Порядок роботи: основа (V1) -> ядро світу (V2) -> збереження (V3) -> сервер, до якого підключається
  Java-клієнт (V4) -> уся логіка (V5) -> клієнт (V6) -> моди (V7).

СТАН (05.11.2026)
- Генерація світу перенесена повністю: шум, рельєф, печери, руди, рослини, структури, села, Енд, Незер,
  Міжсвіття. Свій zlib (src/lib/zlib.nx) і файли регіонів (src/core/region.nx) - сумісні з Java в обидва боки.
  Числа як у Java (jfmt), Properties і опис світу voxelin.world (worldinfo.nx). Тести 12/12.
- Далі (V2/V3): WorldArchive (zip), World (тримання чанків), світло (LightEngine).

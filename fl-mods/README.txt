# fl-mods — публічний репозиторій релізів модів FL Loader

Створено 15.10.2026 (публічний Faneraiy14/fl-mods, гілка main, локально ~/Projects/fl-mods). Містить лише README; сам код модів приватний (fl-qol-mods, окрема сесія). Готові jar-и + mods.json публікуються ассетами релізів. FL Launcher (з 5.52.0, src/main/ModStore.js + src/core/fl-mods.js) читає https://github.com/Faneraiy14/fl-mods/releases/latest/download/mods.json без токена, тож останній реліз має містити ВСІ актуальні моди.
Формат: {"version":1,"mods":[{"id","name","description","author","version","file","sha1","size","mc":[min,max]|"*","requires":[],"icon":null}]}; sha1/size мають збігатися з файлом, file лише [A-Za-z0-9_.-]+.jar.
Стан: релізів ще немає; лаунчер показує «Моди для FL Loader ще не опубліковано».

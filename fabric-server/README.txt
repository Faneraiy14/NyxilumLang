ПРОЄКТ: fabric-server

ОПИС
Особистий Minecraft-сервер (Fabric 26.2) через Docker Compose — не бібліотека/додаток, а конфіг для власного домашнього сервера з друзями. Приватний, локальний (немає GitHub-репозиторія), у git лише для історії змін конфігурації.

ТЕХ-СТЕК
- Docker Compose, образ itzg/minecraft-server (сервер) + itzg/mc-backup (бекапи)
- Fabric loader, TYPE=FABRIC, VERSION=26.2, USE_AIKAR_FLAGS для тюнінгу JVM
- RCON увімкнено для керування сервером ззовні (пароль через .env, не хардкод)

АРХІТЕКТУРА
- docker-compose.yml — два сервіси: `mc` (сам сервер, порт 25565, ONLINE_MODE=FALSE) і `backup` (щогодинні бекапи через RCON save-off/save-all/save-on навколо копіювання, щоб не зловити пошкоджений знімок "на льоту"; PRUNE_BACKUPS_COUNT=2 - зберігає лише 2 останні)
- INITIAL_DELAY бекапу навмисно короткий (1 хв) - якщо ноут/докер були вимкнені й пропустили розклад, контейнер сам надолужує бекап при старті, а не чекає повну годину
- data/ - світ, лог, whitelist/ops/banned-списки, .fabric-manifest.json (усе крім .jar/versions/libraries/cache/logs виключено з git через .gitignore - важкі й регенеровані)
- mods/ - .jar моди (виключені з git, лежать лише локально)
- backups/ - .tar.gz архіви світу (виключені з git)
- .env / .env.example - RCON_PASSWORD, реальний .env та всі похідні секрет-файли (data/.rcon-cli.env, data/.rcon-cli.yaml) виключені з git

БЕЗПЕКА
- ONLINE_MODE=FALSE (не звіряє з акаунтами Mojang/Microsoft) - прийнятно для приватного сервера з друзями за whitelist, але означає, що будь-хто з мережевим доступом до порту 25565 і клієнтом з вимкненою автентифікацією може підключитись під довільним ніком, якщо whitelist сам вимкнено чи налаштовано неправильно.
- RCON_PASSWORD лише через .env (не в docker-compose.yml), .gitignore коректно виключає й сам .env, і похідні rcon-cli конфіги.

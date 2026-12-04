ПРОЄКТ: nyxilum-cms-mcp

ОПИС
MCP-сервер, що дозволяє AI-асистенту (Claude) адмініструвати Nyxilum CMS напряму через базу даних, без HTTP-запитів і CSRF-обходу - внутрішній інструмент для адміністрування, а не імітація браузера.

ТЕХ-СТЕК
- Node.js (ESM, "type": "module"), той самий стек і патерн, що й інші власні MCP-сервери автора (NyxilumMcp): @modelcontextprotocol/sdk (McpServer, registerTool) + zod-схеми + StdioServerTransport
- mysql2/promise - пряме підключення до MySQL

АРХІТЕКТУРА
- src/server.js - точка входу, реєстрація інструментів, stdio-транспорт
- src/db.js - читає app/config.php Nyxilum CMS (звичайний PHP-файл з define()) через регулярний вираз, щоб дістати DB_HOST/DB_NAME/DB_USER/DB_PASS, і підключається тим самим з'єднанням, яким користується сам сайт. Шлях до CMS налаштовується через env NYXILUM_CMS_PATH (типово /home/sviat/Projects/NyxilumCMS/app)
- src/tools.js - 12 інструментів для CRUD над content/menu/settings/media/users. cms_list_users НАВМИСНО ніколи не повертає password_hash - навіть внутрішньому інструменту це не потрібно (свідоме рішення з безпеки, задокументоване прямо коментарем у коді)

ТЕСТУВАННЯ
test/smoke.mjs - реальний MCP-клієнт: піднімає сервер, викликає інструменти через справжній протокол (не мокає), повний цикл create→get→update→list→delete. Без NYXILUM_CMS_PATH б'є по реальному локальному інсталу; test/schema.sql - копія схеми NyxilumCMS (окремий приватний репо, checkout без PAT-секрету неможливий) для CI/окремої тестової бази.

РЕАЛЬНИЙ БАГ (знайдено й виправлено 06.09.2026, при налаштуванні CI)
StdioClientTransport НЕ успадковує process.env дочірнього процесу за замовчуванням (лише вузький безпечний список, як sudo) - без явного `env: process.env` у smoke.mjs, NYXILUM_CMS_PATH мовчки губився, і тест ЗАВЖДИ бив по реальній локальній базі, незалежно від виставленої змінної. Спіймано: спроба направити тест на тимчасову Docker-базу без видимої помилки "промахнулась" повз неї в реальний nyxilum_cms (auto_increment content там просунувся - сам тест прибрав створений рядок, реальних даних не втрачено, але факт мовчазного ігнорування важливий). Виправлено додаванням `env: process.env` у конструктор StdioClientTransport. Заодно src/db.js отримав підтримку необов'язкового DB_PORT (реальний config.php сайту його не задає - лише тестовий, на нестандартному порту).

РЕЄСТРАЦІЯ В CLAUDE CODE
claude mcp add --scope user nyxilum-cms -- node /home/sviat/Projects/nyxilum-cms-mcp/src/server.js
(--scope user обов'язково - лягає в top-level mcpServers у ~/.claude.json, той самий рівень, що nyxilum/ci-watch/workspace-status; звичайний "local" scope лягає під projects[path].mcpServers і працює інакше)

ВІДОМА ОСОБЛИВІСТЬ (вирішено)
Перезапуск Claude Desktop з --resume=<той самий session id> НЕ підхоплює щойно зареєстровані MCP-сервери - лише справді нова сесія читає оновлений ~/.claude.json. Підтверджено 06.09.2026: у справді новій сесії сервер підключається нормально, інструменти (cms_create_content, cms_list_content і т.д.) доступні.

СТАТУС
GitHub-репозиторій створено 06.09.2026 (одразу після NyxilumCMS, як і планувалось): github.com/Faneraiy14/nyxilum-cms-mcp (ПРИВАТНИЙ). README, LICENSE (MIT, package.json теж це вказує), CI (.github/workflows/ci.yml - одноразовий MySQL 8, накочує test/schema.sql, npm test) - усе додано 06.09.2026.

06.10.2026 (038f68d) - Dockerfile (node:22-bookworm-slim, NYXILUM_CMS_PATH на
примонтовану CMS) і розділ Docker у README. Образ збирається, tools/list = 12,
CI зелений. УВАГА: локальний test/smoke.mjs - інтеграційний і падає, якщо
нема ../NyxilumCMS/app/config.php (зараз його нема - CMS не встановлена
локально; через це ж і MCP-сервер nyxilum-cms не підключається в сесіях).
Не регресія.
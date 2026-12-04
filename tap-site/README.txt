ПРОЄКТ: tap-site

ОПИС
"CyberTap" (Node.js-версія) — tap-to-earn гра в кіберпанк-стилі: гравець тапає, заробляє монети, купує покращення, змагається в таблиці лідерів. Це паралельна, більш "продакшн-грейд" реалізація тієї ж ідеї, що й tap-site-flask (Python/Flask-версія) — окремий фронтенд на Next.js і окремий бекенд на Express/MongoDB, замість Firebase REST і серверного HTML-рендерингу.

ТЕХ-СТЕК
Backend (backend/):
- Node.js + Express 4, MongoDB через Mongoose
- JWT-авторизація (jsonwebtoken), паролі хешуються через bcryptjs
- express-rate-limit — обмеження запитів
- dotenv для конфігурації, morgan для логування, nodemon для розробки

Frontend (frontend/):
- Next.js 16 + React 19 (App Router), TypeScript
- ESLint

АРХІТЕКТУРА
Backend:
- backend/server.js — точка входу Express-застосунку
- backend/models/ — Mongoose-схеми: User, Upgrade, Announcement, GameSettings
- backend/routes/auth.js — реєстрація/логін, видача JWT
- backend/routes/game.js — основна ігрова логіка (тапи, нарахування xp/coins, левел-апи)
- backend/routes/upgrades.js — покупка покращень
- backend/routes/leaderboard.js — таблиця лідерів
- backend/routes/admin.js — адмінські операції
- backend/middleware/auth.js — перевірка JWT з заголовка Authorization: Bearer, підвантаження користувача (без passwordHash), перевірка isBanned, оновлення lastActive; adminOnly — додаткова перевірка isAdmin
- backend/scripts/seed.js — наповнення бази тестовими даними (npm run seed)

Frontend:
- frontend/src/app/ — сторінки (Next.js App Router)
- frontend/src/components/ — UI-компоненти
- frontend/src/contexts/ — контекст авторизації тощо
- frontend/src/lib/ — клієнт для звернень до backend API

БЕЗПЕКА / ДИЗАЙН-РІШЕННЯ (задокументовані в README і підтверджені кодом)
- Rate limiting: загальний ліміт на весь /api (120 запитів/хв) і окремий жорсткіший ліміт на /api/auth/login та /api/auth/register (20 спроб/15 хв) проти спаму тапів і брутфорсу пароля.
- passwordHash у схемі User має select: false — хеш пароля не повертається в жодному запиті за замовчуванням, крім логіну, де запитується явно через .select('+passwordHash').
- Атомарне оновлення прогресу гравця: backend/routes/game.js використовує MongoDB findOneAndUpdate з $inc для нарахування xp/coins, а рівні застосовуються через окрему функцію applyLevelUps з CAS-патерном (filter на поточні level/xp у БД) — якщо паралельний запит /tap встиг змінити стан першим, зайвий запис не форситься поверх, а результат просто підхоплюється наступним тапом. Це вирішує ту саму read-modify-write гонку за coins, що лишається невирішеною в паралельній Flask-версії (tap-site-flask), яка робить окремі GET і PATCH без атомарності.

ВІДОМІ ОБМЕЖЕННЯ (з README)
- .env.example містить лише заглушки, реальні MONGODB_URI/JWT_SECRET задаються локально й у git не потрапляють.
- Гра ще в розробці.

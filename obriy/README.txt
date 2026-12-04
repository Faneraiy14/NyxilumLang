obriy

ОПИС
"Обрій" — приватний месенджер для вузького кола "своїх людей": особисті
чати й групи в браузері, встановлюється як PWA (Android/ПК/iPhone).
Реєстрація лише за запрошенням від власника. З 08.10.2026 (v2.0) -
хостинговий: Render free + Neon Postgres, піддомен
obriy.luchezarikcentr.com (CNAME від дяді Вови). Спільна кімната й
"Маяк" прибрані. README чесно каже: незалежного аудиту не було.

ТЕХ. СТЕК
- Node.js 22 + Express 4 (HTTP, статика, /api/*) + ws (WebSocket)
- pg -> Postgres (Neon на Render, docker-compose локально)
- web-push (VAPID) для push-сповіщень
- Клієнт: чистий HTML/CSS/vanilla JS, PWA (manifest + sw.js)
- Web Crypto: ECDH P-256 + AES-GCM (E2E), PBKDF2-SHA256 (ключі з пароля)
- Тести: node --test (test/*.test.js) проти справжнього сервера й Postgres

АРХІТЕКТУРА
- server.js - Express-роути + WS-обробник (async, черга на з'єднання).
  У пам'яті кеш users (Map, sockets:Set - кілька пристроїв) і groups;
  база - джерело правди. Ключові хелпери: attachSocket/completeLogin,
  sendTo/sendToGroup/sendToChat/broadcast, chatKeyFor (доступ до чату),
  chatSummaries (список чатів), notifyOffline (push), clientIpOf (на
  Render - CF-Connecting-IP), isAuthKey/isSalt/isKeyBlob, resolveUsername,
  fakeSaltFor. HTTP: /health (без БД), POST /api/prelogin,
  POST/GET /api/files, GET /api/push/key, /api/info.
- store.js - уся робота з Postgres; схема CREATE ... IF NOT EXISTS при
  старті. Таблиці: users (+role, kdf_salt, key_blob, recovery_blob),
  sessions (SHA-256 id), groups, group_members, messages (chat_key
  'dm:A::B'|'group:<id>', data JSONB, seq), chat_reads, invites (хеш
  токена), files (BYTEA шифротекст, 30 днів), push_subscriptions,
  settings (секрети).
- push.js - web-push + VAPID з env; PUSH_TEST_LOG для тестів.
- public/app.js - UI/WS-клієнт; public/crypto-utils.js - вся
  криптографія (E2E, deriveAuthAndWrap, wrap/unwrap ключа, код
  відновлення, шифрування файлів); public/sw.js - кеш оболонки, push,
  notificationclick.
- render.yaml (Blueprint), Dockerfile (node:22-alpine, не root),
  docker-compose.yml (db на 5433 + app), .env.example.

ДИЗАЙН-РІШЕННЯ
- Пароль не йде на сервер: браузер виводить authKey (на сервер, той ще
  хешує) і wrapKey (лише в браузері, шифрує приватний ECDH-ключ). Тому
  ключ "їздить" з акаунтом на будь-який пристрій.
- Код відновлення (160 біт) генерує браузер; ним зашифрована друга копія
  ключа - після відновлення стара переписка читається.
- Особисті повідомлення й файли - E2E; файл-повідомлення =
  "obriy-file:v1:{...}" у зашифрованому тексті (сервер не відрізняє від
  тексту). Групи - відкриті, або зашифровані спільною фразою.
- Сервер бачить метадані: хто кому і коли пише, розміри файлів, групи.
- Neon економиться: /health не чіпає БД, без таймерів (прострочені
  файли чистяться при завантаженні), короткий idleTimeout пулу.
- Раніше був саморобний шифр - винесений в obriycipher і прибраний
  через криптографічну слабкість (див. obriycipher/.arch/).

ІСТОРІЯ ЗМІН

ФАЙЛИ ЦІЄЇ ДОКУМЕНТАЦІЇ (.arch/)
-------------------------------
- messenger-stages.txt — записів: 13
- apps-downloads.txt — записів: 2
- after-launch.txt — записів: 5
- changelog.txt — індекс усіх записів (що → у якому файлі) + нові датовані записи

(Розрізано з одного Architecture/obriy.txt 27.10.2026; зміст не змінювався, лише розкладений по файлах.)

Luchezarikcentr_bot — Telegram-бот дитячого центру «Лучезарик» (мамин садочок)
=============================================================================
Створено 07.10.2026. Приватний репо Faneraiy14/Luchezarikcentr_bot, гілка main. PHP 8.1+, без фреймворку, без runtime-залежностей.

ЩО РОБИТЬ (рішення Sviatoslav)
- Кнопки з маминими питаннями: на будь-яке повідомлення бот показує меню.
- Під кнопками текст: «Якщо вашого питання тут немає - телефонуйте або напишіть: <телефон>», пошта і кнопки-посилання «🌐 Наш сайт» (SITE_URL), Instagram, Facebook.
- Кнопка «q:<id>» -> «❓ питання + відповідь» і кнопка «⬅️ Інші питання» (callback «menu»).
- Без ШІ і без розбору тексту. Відповідає лише в особистих чатах, без parse_mode (текст дослівний).

ЧОМУ ОКРЕМИЙ РЕПО І ЧЕРЕЗ API
- Бот спершу написали всередині sunshine-edit-magic. Дядя Вова (07.10.2026) сказав: «окреме репо», PHP підходить, на хостингу можна.
- Sviatoslav обрав брати дані через API сайту, а не напряму з MySQL («потім якщо що переробим»). Пароля від БД у бота нема.
- Питання мама веде в адмінці сайту (/admin/panel/bot). Сайт віддає їх публічним GET api/faq.php ([{id, question, answer}]). Телефон і пошта йдуть з api/content.php?page_key=site (contact-phone-value / contact-email-value).

СТРУКТУРА
- webhook.php — вхід від Telegram:
  - POST only (405);
  - нема токена/секрету — 404;
  - X-Telegram-Bot-Api-Secret-Token через hash_equals (403);
  - на виняток — error_log і все одно 200, щоб Telegram не повторював апдейт.
- autoload.php — простий автолоадер Bot\ -> src/. vendor/ на сервер не йде.
- .htaccess — пускає лише webhook.php, усе інше 403 (Options -Indexes). Перевірено на Apache з образу сайту.
- src/Config.php — config.local.php або env: TELEGRAM_BOT_TOKEN, TELEGRAM_WEBHOOK_SECRET, SITE_URL (дефолт https://new.luchezarikcentr.com), TELEGRAM_API_BASE (лише для локальних тестів).
- src/Site.php (інтерфейс) і src/SiteClient.php (реалізація):
  - curl або stream, таймаут 5 с;
  - БЕЗ редиректів, ліміт 1 МБ;
  - лише статус 200, кожен рядок валідується;
  - faq() повертає null, коли «сайт не відповів», і [] коли «питань нема»;
  - contacts() при поганих даних дає дефолти.
- src/Contacts.php — дефолтний телефон (063) 62 71 0 74 і luchezarikcentr@gmail.com.
- src/TelegramBot.php — логіка:
  - сайт лежить -> sendOffline (дефолтний телефон + «спробуйте пізніше»);
  - Telegram відхилив меню -> запасне повідомлення без кнопок.
- src/TelegramApi.php і src/HttpTelegramApi.php — клієнт Bot API. Токен не логується; є lastError().

ДЕПЛОЙ
- .github/workflows/ci.yml:
  - на кожен push і PR: PHPUnit + PHPStan (level 8) на PHP 8.1 і 8.4;
  - на push у main, якщо задані FTP-секрети: FTPS strict у ${FTP_REMOTE_DIR || '/'}bot/;
  - dangerous-clean-slate: false, бо config.local.php живе лише на сервері;
  - виключено: tests/, vendor/, composer.*, конфіги інструментів.
- .github/workflows/connect.yml («Підключити бота», workflow_dispatch з полем url):
  - робить setWebhook (secret_token, allowed_updates message/callback_query, drop_pending_updates), setMyCommands /start і getWebhookInfo;
  - потрібні Secrets TELEGRAM_BOT_TOKEN і TELEGRAM_WEBHOOK_SECRET.
- Після переїзду сайту на основний домен: змінити SITE_URL у /bot/config.local.php і запустити connect.yml з новою адресою.

ТЕСТИ
- 16 PHPUnit: TelegramBotTest (фейкові Telegram і Site) і SiteClientTest (справжні HTTP-запити до php -S з tests/fixtures/site-router.php: редирект, 1.5 МБ, битий JSON, 500, недоступний сайт, сміття в контактах).
- Живцем 07.10.2026: Apache-контейнер з ботом у /bot/ + docker-сайт + фейковий Telegram. Перевірено: 403/405, меню з питаннями із сайту, кнопка -> відповідь, сайт зупинено -> запасне повідомлення за 6 мс.

СТАН (07.10.2026)
- Закомічено cd69e0b, НЕ запушено, репо на GitHub ще не створено.
- Далі Sviatoslav:
  1. @BotFather -> токен;
  2. Secrets у новому репо;
  3. пуш;
  4. /bot/config.local.php через FTP;
  5. Actions -> «Підключити бота»;
  6. /start.
- Ризик: деякі shared-хостинги не дають сайту робити запит до самого себе. Якщо меню каже «не вдалось завантажити відповіді» — причина тут.

Історія змін (журнал, що раніше був тут) — changelog.txt; рішення — decisions.txt. (Перенесено дослівно 28.11.2026.)

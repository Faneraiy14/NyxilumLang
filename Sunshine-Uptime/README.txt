ПРОЄКТ: Sunshine-Uptime

ОПИС
Telegram-бот моніторингу сайтів (Sunshine Uptime). Приватний репо
Faneraiy14/Sunshine-Uptime (створено 06.10.2026). Замінює GitHub-воркфлоу
.github/workflows/uptime.yml із sunshine-edit-magic (той GitHub реально
запускав раз на 4-6 год замість щогодини). Хостинг - Render free (Docker),
не засинає, бо UptimeRobot пінгує /health.

САЙТИ І ОТРИМУВАЧІ (sites.nx)
- https://luchezarikcentr.com/ (мамин оригінальний) -> owner + vova
- https://new.luchezarikcentr.com/ -> owner
- https://my-hub.luchezarikcentr.com/ -> owner
Ролі owner/vova -> env OWNER_CHAT_ID / VOVA_CHAT_ID (id НЕ в коді).
Новий сайт = один рядок: просто "https://x/" (назва = домен, лише owner)
або ["Назва", "url", ["owner","vova"]]. siteFull() нормалізує.
SITES_OVERRIDE="назва|url|роль,роль;..." - лише для локальних тестів.

СТРУКТУРА (NyxilumLang, nx v1.8.3 з NyxilumNode)
- main.nx: func main() (викликає сам nx, НЕ дописувати main()). spawn
  (runMonitor) + spawn(runCommands) + httpServer(PORT) -> "ok". Без PORT -
  runCommands у головному потоці.
- runMonitor: кожні CHECK_EVERY_SEC (300), urlStatus (сам іде за
  редиректами, таймаут 5 с, -1 = не відповів), друга спроба через
  RETRY_AFTER_SEC (30). Стан у пам'яті, КЛЮЧ = назва + " " + url (не лише
  url - інакше записи з однаковою адресою ділили стан; спіймано тестом).
  Алерт лише на зміну стану (decide.nx), ✅ з тривалістю простою.
- runCommands: long-poll getUpdates; /status (лише owner/vova, кожен
  бачить свої сайти), /start і /id - повертають chat id будь-кому.
- sendTo перевіряє ok від Telegram, інакше пише в лог.
- decide.nx: decide(prev,cur), isUp(2xx/3xx), codeLabel, durationLabel.
- lib/telegram.nx - копія з vault-bot (копія NyxilumLang/lib).
- Dockerfile: debian slim + tzdata, TZ=Europe/Kyiv (час в алертах
  київський), PORT=10000, NX_HTTP_HOST=0.0.0.0.

ТЕСТИ / ПЕРЕВІРКА
tests/decide_test.nx (22 перевірки). Локальний nx на машині - v1.4.0
(застарілий), тож тести й прогін - у docker-образі з v1.8.3:
docker run --rm -v "$PWD:/app" -w /app <img> /opt/nx/Nx tests/decide_test.nx
Живий прогін 06.10.2026: фейковий сайт (python, 200/500 за прапорцем),
--network host, SITES_OVERRIDE, CHECK_EVERY_SEC=3 - рівно одне ВПАВ і одне
ВІДНОВИВСЯ на запис, без спаму, фейковий токен -> "Telegram НЕ доставив
... Unauthorized" в лозі, /health 200, у /app нема .env і tests.

ОБМЕЖЕННЯ
Render free без диска: після рестарту стан скидається на "up" (одне
повторне 🔴, якщо сайт уже лежав). Upstash свідомо НЕ підключено (стан
малий, рестарти рідкі) - є готовий core/storage.nx у mayak-bot, якщо
знадобиться.

СТАН (06.10.2026)
Код запушено. Далі - Sviatoslav: Render web service (Docker, Free), env
TELEGRAM_BOT_TOKEN/OWNER_CHAT_ID/VOVA_CHAT_ID, UptimeRobot на /health,
/status. Лише ПІСЛЯ цього - видалити uptime.yml із sunshine-edit-magic (і
зайві секрети TELEGRAM_* / змінну SITE_URL там).

06.10.2026 (109e38e) - ЖИВИЙ НА RENDER: https://sunshine-uptime.onrender.com
(/health -> ok). /status у Telegram підтверджено автором (3 сайти ✅).
Перший деплой "мовчав": автор вписав токен Сейфа (vault-bot, теж на
Render з long polling) - два поллери на одному токені ділять апдейти.
Додано: commands.nx - реєстр команд [назва, опис, "all"|"team"], з нього
setMyCommands (меню), /help і commandAllowed; /start = /help; /id. На
старті в лог "Sunshine Uptime запущено: @username" + попередження, якщо
в токена є webhook. lib/telegram.nx замінено свіжішою копією з
mayak-bot (є tgSetMyCommands). Тести: 31 перевірка.
Старий uptime.yml у sunshine-edit-magic видалено (2940c0a), секрети
TELEGRAM_BOT_TOKEN/TELEGRAM_CHAT_ID і змінну SITE_URL там видалено.

== 02.11.2026 — 5 сайтів, деплой на «дебіан» у репо (коміт 112d3a1) ==
sites.nx: додано Obriy (https://obriy.luchezarikcentr.com/) і fl-hub (API) (https://flhub.luchezarikcentr.com/health), обидва лише для owner.
docker-compose.yml: збірка з Dockerfile, restart unless-stopped, env_file .env (у .gitignore), порт не публікується (ТГ polling),
логи json-file 5m x3. На сервері бот лежить у ~/bots/sunshine-uptime (ssh debian), контейнер sunshine-uptime; sites.nx там == репо.
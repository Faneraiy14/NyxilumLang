ПРОЄКТ: telegram-ai-bot

ОПИС
"NEBULA Bot" — Telegram-бот (pyTelegramBotAPI) з whitelist-доступом, інтеграцією з Firebase Realtime Database та сайтом CyberTap (tap-site/tap-site-flask, через SITE_URL). Додаткові утиліти: голосові повідомлення (gTTS), пошук Roblox-акаунтів, фоновий Flask-вебсервер для health-check хостингом (Render), та фонове стеження за GitHub-сповіщеннями з опційним дублюванням у Discord (той самий процес, окремий потік).

ТЕХ-СТЕК
- Python: pyTelegramBotAPI (telebot), firebase-admin, requests, Flask (лише для health-check ендпоінтів), gTTS, discord.py (опційно)
- Firebase Realtime Database як сховище whitelist і ролей користувачів
- Усе конфігурується через змінні оточення (TELEGRAM_TOKEN, FIREBASE_URL, FIREBASE_JSON, OWNER_ID, SITE_URL, ADMIN_PASS, GITHUB_TOKEN, DISCORD_TOKEN, DISCORD_NOTIFY_CHANNEL_ID)

АРХІТЕКТУРА
- main.py — точка входу: піднімає фоновий Flask-сервер (health-check), ініціалізує Firebase, створює TeleBot, опційно імпортує discord_bot.py якщо заданий DISCORD_TOKEN, запускає фоновий потік github_watch.github_poll_loop, реєструє обробники команд
- has_access(uid) — перевірка доступу: OWNER_ID завжди має доступ, інакші перевіряються за гілкою whitelist/{id} у Firebase
- security_gate — глобальний фільтр-обробник (спрацьовує першим для всіх повідомлень від не-whitelisted користувачів): видаляє повідомлення й сповіщає власника про "вторгнення"
- Команди: /grant (лише власник, додає в whitelist), /stats (дані гравця з сайту CyberTap через SITE_URL), /set_money (лише власник, змінює баланс через SITE_URL з ADMIN_PASS як ключем), /roblox (пошук профілю), /voice (TTS), /remote (посилання на /alarm health-сторінку), /github_status, /help, /myid
- boss_auth — обробник, що спрацьовує, коли текст повідомлення дорівнює ADMIN_PASS: підвищує роль користувача в Firebase до "owner"
- github_watch.py — окремий незалежний модуль опитування GitHub /notifications раз на 2 хвилини, платформо-агностичний: приймає список функцій-відправників (text -> None) з main.py, нічого не знає ні про Telegram, ні про Discord окремо
- discord_bot.py — паралельна Discord-версія того самого GitHub-моніторингу, вмикається лише за наявності DISCORD_TOKEN, working в тому ж процесі через окремий потік

ВІДОМІ ПРОБЛЕМИ (перевірено особисто читанням main.py)
- Реальний auth bypass: обробник boss_auth зареєстрований як `@bot.message_handler(func=lambda m: m.text == ADMIN_PASS)`. Якщо змінну оточення ADMIN_PASS не задано, ADMIN_PASS у Python дорівнює None. Будь-яке НЕ текстове повідомлення (фото, стікер, голосове тощо) також має message.text == None у pyTelegramBotAPI. Тому вираз None == None стає True, і будь-яке нетекстове повідомлення трактується як "введено ADMIN_PASS" — обробник видає роль owner у Firebase відправнику. Важливе уточнення: спершу відпрацьовує security_gate, який блокує повідомлення від НЕ-whitelisted користувачів — тобто на практиці цей bypass спрацьовує для будь-кого, хто вже є у whitelist (не для абсолютно "будь-кого з інтернету"), але для вже впущених користувачів дає повне підвищення до owner без знання самого пароля, якщо ADMIN_PASS просто не заданий у оточенні. Автор явно фіксує в README, що механізм самопідвищення "секретна фраза = owner" — свідоме дизайн-рішення, не помилка, і залишив його як є; але сама поведінка при незаданому ADMIN_PASS (None == None) — це саме той auto-grant баг, а не задокументована функція.
- README неточний щодо .env: інструкція запуску каже "cp .env.example .env" а потім "python main.py", що натякає на автоматичне підхоплення .env. Але ні python-dotenv у requirements.txt, ні виклик load_dotenv() у коді відсутні (перевірено — requirements.txt містить лише pyTelegramBotAPI, firebase-admin, requests, flask, gTTS, discord.py; жодних згадок dotenv у *.py). Тобто просто скопійований .env локально нічого не завантажить — потрібно або експортувати змінні оточення вручну, або сервіс/хостинг (Render), який сам підставляє env-змінні. Для локального запуску інструкція з README сама по собі не спрацює.

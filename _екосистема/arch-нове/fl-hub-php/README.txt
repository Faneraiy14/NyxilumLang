fl-hub-php

Сайт і API хабу FL (PHP + MySQL на VPS): сторінка лаунчера, акаунти, резервні копії БД (і для Обрію); замінив fl-hub-server.

(Перший абзац «що це» дописано 2026-11-25, щоб README одразу казав, що за проєкт; далі — як було, без змін.)



## 20.10.2026 — копії й для Обрія
backup-db.php тепер приймає конфіг з ключем db (хаб) або DB (Обрій), 4-й аргумент - таблиці без даних (лише структура), зрозуміла помилка підключення. Новий restore-db.php: універсальне відновлення зі stdin, відмовляє, якщо копія іншої бази, ніж у конфігу (перевірено). На сервері: хаб - flhub.*/private/scripts/{backup-db,restore-db}.php -> flhub.*/private/backups; Обрій - obriy.*/private/backup-tools/{backup-db,restore-db}.php з конфігом obriy.*/private/obriy/obriy-config.php -> obriy.*/private/backups, без даних rt_events,rt_conns,rate_limits; файли Обрія (private/obriy/files, до 700 МБ, 30 днів, E2E) свідомо не копіюються. Хаб з obriy.* прибрано (сесія Обрія, за «так» Святослава). Cron (Святослав додає в Hestia): хаб 03:30, Обрій 03:40. 20.10 база sviatoslav_obriy ще не готова (Access denied).

02.11.2026 - ліміти входу/відновлення (локально, НЕ закомічено й не задеплоєно). Було: login_per_nick=10 на нік з будь-якого IP -> будь-хто 10 хибними паролями закривав вхід власнику (навіть правильний пароль = 429). Стало: RateLimit::attempt() - лічильник на пару «IP + нік» (login_per_ip_nick 10, recover_per_ip_nick 5) зі зростаючим блокуванням 1 хв -> 5 -> 15 -> 1 год (App::LOCK_STEPS_MS; рядок "<key>:L" у rate_limits: n = кількість блокувань, win = до коли; забувається через purge 2 год). Спробу рахуємо ДО перевірки пароля (20 паралельних -> рівно 10 перевірок), успіх -> clear(). Загальний ліміт на нік лишився, але 50 (login_per_nick) / 25 (recover_per_nick) і рахується ПІСЛЯ блокування IP+нік - інакше заблокований спамер з одного IP знову «з'їдав» би його. Слабкий newPassword у recover перевіряється до лімітів (не витрачає спроби). Ключі з ніком - sha256 (колонка k ASCII). 429 тепер має retryInMs, повідомлення «зачекай N хв».
Попутний баг: нік із кирилицею у WHERE nick = ? (колонка ascii) -> MariaDB «Illegal mix of collations» -> 500 у login, recover, friends/request|accept|remove, admin grant-*/reset-password. Фікс: перед пошуком Lib::isNick() (App::findAccount, login, recover, Friends.php, Chat.php x3) -> «не знайдено».
Тести: tests/lockout.test.js (10 тестів; 5 падають на старому коді), helpers.call() приймає ip (X-Forwarded-For). Тестова БД - окремий одноразовий контейнер flhub-test-db (mariadb:10.11, 127.0.0.1:3317, tmpfs, root/dev), НЕ dev-база 3307: resetDb стирає таблиці. Повний набір: 66/66.

02.11.2026 (освячення після блокування) - App::ip() бере з X-Forwarded-For лише валідну IP (filter_var), інакше REMOTE_ADDR: кирилиця в заголовку давала 500 (ASCII-колонка rate_limits.k) на login/register, а «1.2.3.4, <script>» ставав «IP». Атаки чисто: обхід регістром ніку (спільний лічильник), пробіли/гомогліфи, 60 паралельних з 60 IP -> рівно 50 перевірок. Тест «блокування зростає» був flaky: win = 0 стирав випадковий purge (старше 2 год) -> тепер «секунду тому». 67/67.

02.11.2026 ВИПУСК на VPS (коміти 09f576b, 2432906, 86f5431; локально в main, НЕ запушено). Перед заливанням: живий код = 72c1f5d (sha256 звірено), копія БД private/backups-manual/sviatoslav_flhub-2026-11-02_133253.sql.gz (окрема тека, keep 100 - щоб ротація backups/ нічого не стерла), старі src/ + public_html (вкл. заглушку Hestia «Coming Soon» index.html) - private/backups-manual/pre-site-2026-11-02.tar.gz. Заливання: git archive HEAD src | ssh vps 'cd .../private && tar xf -'; git archive HEAD:public | ssh vps 'cd .../public_html && tar xf -' + chmod 755/644.
Особливості Hestia (з'ясовано): nginx віддає *.html/css/js/png сам з root public_html і «expires max» (10 років) -> сторінки мають чисті адреси /launcher,/voxelin,/cabinet (RewriteRule у .htaccess -> через Apache, без довгого кешу), а css/js/img мають ?v=<версія> - ПІДНІМАТИ версію при кожній зміні ресурсів. mod_headers НЕ ввімкнено, конфіг nginx - root/Hestia («DO NOT MODIFY») -> CSP тегом <meta> у кожній сторінці, анти-iframe у ui.js; блок <IfModule mod_headers.c> у .htaccess лежить на майбутнє. IP: nginx X-Real-IP -> Apache mod_remoteip -> REMOTE_ADDR = справжній IP, trust_proxy=false -> XFF не використовується, підробити IP не можна. Apache вже має -Indexes, AllowOverride All.
Перевірено на живому: всі сторінки 200, /assets/ 403, /.htaccess 404, /api/me 401, /health ok, кирилиця в логіні 401 (не 500), ?api=evil ігнорується, без горизонтальної прокрутки (ПК і 375 px), консоль чиста.

02.11.2026 /launcher переписано (коміт 1d762d5, залито на VPS): нові знімки лаунчера 6.1.2 у public/assets/img/launcher/ (старі public/assets/img/*.png більше не використовуються, лежать як були). Знімки робляться так: лаунчер з fl-launcher-code під xvfb-run з фальшивим HOME/XDG_*, FL_HUB_URL=http://127.0.0.1:8080 (локальний хаб, тестовий Nikita), --no-sandbox --remote-debugging-port=9333, керування й Page.captureScreenshot через CDP (скрипт був у scratchpad, логіка: fetch /json -> WebSocket -> Runtime.evaluate / Emulation.setDeviceMetricsOverride 1280x800). Рядок «Твоє залізо…» на вкладці оптимізації ховати перед знімком. Версія ресурсів тепер 20261102c.

== 02.11.2026 (2) — кабінет по вкладках, фон, чисті скріни (коміт 1f66c4b, на VPS, запушено) ==
Кабінет (public/cabinet.html + assets/cabinet.js):
- вкладки #overview / #cosmetics / #cases / #friends; hash лише порівнюється з білим списком TABS, у DOM не йде;
  showTab() на hashchange і після loadMe. Рендер усіх панелей на applyMe (DOM малий - без «застарілих» вкладок).
- косметика: KINDS cape/wings/halo/overlay (+ невідомий kind з каталогу отримує свою пігулку), лічильник «мої/усього»,
  вибір у sessionStorage 'fl_cab_kind'; itemRow() спільний для списку й «Вдягнено зараз» (#equipped-overview).
- друзі ліниво (friendsLoaded) + friendsGen: відповідь від старої сесії після sessionExpired не малюється; помилка -> повтор при наступному відкритті.
Фон (assets/bg.js, на всіх 4 сторінках): порт «night» з fl-launcher-code/src/renderer/home-bg.js; 2 fixed-полотна 384x216
(сцена раз + анімація: 30 мерехтливих зірок, падаюча зірка раз на 6-12 с, 3 хмаринки), ~20 FPS, стоп на visibilitychange,
статика при prefers-reduced-motion, не стартує в iframe. CSS: html.has-bg -> напівпрозорі .card/.shot/.panel/.stat з blur;
секції з «голим» текстом обгорнуті в <div class="panel">; body flex-колонка - футер завжди внизу.
Скріни лаунчера: без входу в хаб, нік «Player» (профіль scratchpad shots/home2, run2.sh); косметика/кейси - локальний тестовий
акаунт «Player» (Test1234!, предмети скопійовано з Nikita SQL-ом). Правило: НІЯКИХ «Nikita» (реальний друг) і нічого, що веде до
імені автора, на публічному сайті. ?v=20261102e. Бекап перед заливкою: private/backups-manual/pre-tabs-2026-11-02.tar.gz.
Освячення: отруєний каталог/me/friends через підмінений fetch - __pwn=0, жодного <img>/тегу, safeColor відкинув чужий колір.
Лаунчер 6.1.3 випущено з фіксом вкладки «Клієнт» (7217750).

== 04.11.2026 — /voxelin стала справжньою сторінкою (коміт 6354a82, на VPS, запушено) ==
public/voxelin.html: герой зі скріном краєвиду, 9 можливостей (світ, виживання, гра по мережі, моди Java, код у грі K, блоки як у Scratch, обмін світами .vxworld, клієнт FL вбудований, скіни/косметика), 4 скріни (мережа, блоки, вікно коду, вхід по мережі); кнопки завантаження НЕМА (публічна збірка voxelin-releases ще v0.0.3 - реліз без «так» Святослава не робили). Картинки public/assets/img/voxelin/*.png, ?v=20261104a. Головна: новий опис картки Voxelin. Скріни - з гри (dev-прапорці --screenshot, --lan/--join), ніяких реальних імен. Бекап перед заливкою: private/backups-manual/pre-voxelin-2026-11-04.tar.gz. Заливка: git archive HEAD:public voxelin.html index.html assets/img/voxelin | ssh vps 'cd ~/web/flhub.luchezarikcentr.com/public_html && tar xf -'. Перевірено: /voxelin, /, /launcher і картинки - 200.
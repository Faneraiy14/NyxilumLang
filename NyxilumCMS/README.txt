ПРОЄКТ: NyxilumCMS

ОПИС
Nyxilum CMS — власний загальний CMS-продукт (не персональний сайт), розпочатий 05.09.2026 як експеримент: "спочатку як експеримент, викладемо, якщо вийде щось годне". Названий на честь екосистеми Nyxilum (NyxilumLang/Db/Mcp/Node). Ключова архітектурна відмінність від попереднього проєкту my-hub — один гнучкий `content` з довільним текстовим `type` замість окремих таблиць на кожен вид контенту.

ТЕХ-СТЕК
- PHP + MySQL/PDO, router+array pattern, звичайні include, без фреймворку (та сама мінімалістична філософія, що й my-hub)
- Власна БД `nyxilum_cms` / окремий користувач `nyxilum_cms` (принцип найменших привілеїв — не спільний з my_hub_app)
- Quill.js (CDN) — WYSIWYG-редактор контенту
- qrcodejs (CDN) — рендер QR-коду для 2FA-онбордингу
- PharData (вбудований у PHP, tar-формат) — export/import, обрано замість ZipArchive (розширення zip не встановлене, а composer/sudo уникаємо)

СТРУКТУРА
- app/index.php — публічний роутер: "/" (список опублікованого), "/{slug}", "/search", "/sitemap.xml", "/feed.xml", "/category/{slug}", "/preview/{slug}" (require_login())
- app/install.php — інсталятор: форма БД+перший адмін, виконує db/tables.sql, пише app/config.php (гітігнорений), відмовляється запускатись повторно (403)
- app/includes/db.php — PDO-підключення за даними з config.php; також published_condition() - спільний SQL-фрагмент "запис реально видимий зараз" (status='published' AND (publish_at IS NULL OR publish_at <= NOW())), щоб не дублювати умову в кожному з half-дюжини публічних запитів
- app/includes/auth.php — сесії, вхід/вихід, ролі, двоетапний логін із 2FA (див. нижче)
- app/includes/csrf.php — CSRF-токен через сесію + hash_equals
- app/includes/activity.php — log_activity() - журнал дій адмінів; ACTION_LABELS/ENTITY_LABELS - спільний словник підписів для admin/activity.php і дашборду
- app/includes/totp.php — власна реалізація TOTP (RFC 6238) чистим PHP, без composer-залежностей
- app/includes/categories.php — get_categories_for_content()/set_content_categories() (див. КАТЕГОРІЇ нижче)
- app/includes/site_auth.php (08.09.2026) — акаунти ВІДВІДУВАЧІВ сайту (не admin_users): site_register()/site_attempt_login()/current_site_user()/site_logout(), окремий ключ сесії site_user_id (див. КОМЕНТАРІ/РЕЄСТРАЦІЯ нижче)
- app/includes/comments.php (08.09.2026) — get_comments_for_content()/add_comment()
- app/admin/*.php — панель адміністратора: content/categories/menu/media/comments (08.09.2026)/settings/users/activity/2fa/export/import + login/verify-2fa/logout + help.php (20.09.2026, НОВИЙ, див. нижче)
- app/templates/*.php — публічні шаблони, обираються за типом контенту (templates/type-{type}.php, якщо існує, інакше page.php); + category.php для архіву категорії, register.php/account-login.php (08.09.2026), comments-block.php (08.09.2026, партиал, підключається з page.php і type-post.php); header.php рахує Open Graph/Twitter Card централізовано (див. нижче) і тепер показує "Увійти/Реєстрація" чи ім'я поточного відвідувача (current_site_user() напряму, не через параметр render() - шапка на КОЖНІЙ сторінці, не лише сторінках одного запису)
- db/schema.sql (документована версія з CREATE DATABASE) і db/tables.sql (виконувана інсталятором) — тримати в синхроні при кожній зміні схеми
- phpstan-bootstrap.php (20.09.2026, НОВИЙ) — лише для PHPStan, define() DB_* констант з порожніми значеннями (див. СТАТИЧНИЙ АНАЛІЗ нижче)

СХЕМА БД (schema_version = 10, коміт 2e33269)
- admin_users (id, username, password_hash, role ENUM admin/editor, created_at, totp_secret, totp_enabled)
- content (id, type, slug, lang, title, meta_title, meta_description, body, status draft/published, publish_at DATETIME NULL, created_at, updated_at)
- categories (id, name, slug UNIQUE, description) + content_categories (content_id, category_id, PK обидва, ON DELETE CASCADE в обидва боки) - many-to-many, див. КАТЕГОРІЇ нижче
- menu_items (id, label, url, sort_order)
- media (id, filename, original_name, mime_type, size_bytes, uploaded_at) - реальний MIME через finfo, не довіряти клієнтському Content-Type; випадкове ім'я файлу на диску
- activity_log (id, admin_username, action, entity_type, entity_id, details, created_at)
- settings (setting_key, setting_value) - містить schema_version для майбутнього апдейтера
- site_users (id, username UNIQUE, email UNIQUE, password_hash, created_at) - акаунти ВІДВІДУВАЧІВ, окремо від admin_users (08.09.2026)
- comments (id, content_id, site_user_id, body VARCHAR(2000), created_at, FK на content і site_users ОБИДВА ON DELETE CASCADE) (08.09.2026)

КАТЕГОРІЇ (05.09.2026, коміт 2772650)
Одна гнучка many-to-many таксономія замість окремих систем "категорій" і
"тегів" поруч - той самий механізм покриває обидва сценарії (кілька
категорій на сторінці, чи вільніші теги на записі). admin/categories.php
- CRUD за тим самим патерном, що й menu.php (slug автогенерується з
назви, якщо порожній), показує лічильник контенту на категорію.
admin/content.php - чекбокси категорій у формі, set_content_categories()
повністю замінює набір при кожному збереженні (той самий підхід, що й
усюди в CMS для списків, керованих формою - простіше за diff). Публічно:
/category/{slug} - архів опублікованого контенту категорії (404 для
невідомого slug), і бейджі-посилання на category-архів на самих
сторінках контенту (page.php/type-post.php). Перевірено живцем повний
цикл: створення -> прив'язка -> публічний бейдж -> архівна сторінка ->
зняття галочки справді відв'язує -> видалення категорії каскадно чистить
content_categories, сам контент лишається живим.

ВІДКЛАДЕНА ПУБЛІКАЦІЯ (06.09.2026, коміт 1a197fb)
`content.publish_at` DATETIME NULL. `published_condition()` у
includes/db.php (SQL-фрагмент "видимо зараз": status='published' AND
(publish_at IS NULL OR publish_at <= NOW())), підключено в усі 6
публічних запитів у index.php (головна/sitemap/feed/пошук/категорія/
один запис) замість голого `status = 'published'`. admin/content.php -
поле `<input type="datetime-local" name="publish_at">` (конвертація
"Y-m-d\TH:i" <-> MySQL "Y-m-d H:i:s" в обидва боки); коли
status=published, але publish_at ще в майбутньому - список контенту
показує бейдж "Заплановано на <час>" замість голого "published"
(інакше адмін бачив би "Опубліковано" і не розумів, чому запису нема
на сайті). Перевірено живцем повний цикл: майбутня дата -> 404 на
прямому URL + відсутнє на головній + бейдж "Заплановано" в адмінці;
дата в минулому -> 200 + видно на головній + бейдж зникає; порожнє
поле -> видно одразу (NULL - незмінна стара поведінка).

ДАШБОРД (06.09.2026, коміт 29dcf53)
Раніше - лише 3 нульові плитки й нічого більше (Sviatoslav: "дашборд
скудний"). Додано "Швидкі дії" (прямі посилання створити контент/
категорію/пункт меню чи завантажити медіа - щоб свіжий інстал не був
глухим кутом) і "Останні дії" (останні 8 записів activity_log, ті самі
підписи, що й повний журнал). ACTION_LABELS/ENTITY_LABELS перенесено з
admin/activity.php в includes/activity.php - спільний словник замість
двох копій. "Останні дії" на дашборді доступні ЛИШЕ ролі admin - той
самий кордон, що й у admin/activity.php (require_role('admin'), там і
невдалі спроби входу, і зміни ролей) - перевірено окремо адміном і
editor-акаунтом.

OPEN GRAPH (06.09.2026, коміт 4b34d82)
Розширення вже наявних meta_title/meta_description, не окрема система
полів. Рахується ЦЕНТРАЛЬНО в templates/header.php (не проштовхується
через кожен виклик render() в index.php): og:url з реального хоста
запиту (як sitemap.xml/feed.xml), og:type "article" для type=post,
"website" для решти (головна/сторінки/архіви категорій), og:title/
og:description дзеркалять <title>/meta description, twitter:card=summary.
Перевірено живцем: пост -> article, сторінка й головна -> website,
og:url збігається з реальним шляхом на кожній.

Узгоджений список фіч (категорії -> відкладена публікація -> дашборд ->
Open Graph) ПОВНІСТЮ виконано 06.09.2026.

РОЛІ Й ДОСТУП
- admin: усе, включно з users.php/settings.php/activity.php
- editor: контент/меню/медіа, без прямого URL-доступу до admin-only сторінок (require_role('admin') повертає 403, перевірено напряму curl'ом, не лише сховані посилання в навігації)
- Захист від самознищення: не можна понизити/видалити останнього адміна чи самого себе до editor

2FA (TOTP, RFC 6238)
- attempt_login() повертає 'ok'/'need_2fa'/'fail'; при need_2fa сесія отримує pending_admin_id (НЕ admin_id) з 5-хвилинним тайм-аутом і лімітом 5 невдалих кодів (admin/verify-2fa.php) перед примусовим повторним входом за паролем
- Самостійне увімкнення в admin/2fa.php (доступне будь-якому залогіненому, не лише admin-ролі) - генерує секрет, показує QR (qrcodejs), totp_enabled стає 1 лише після підтвердження реальним кодом
- Усі події (login, login_failed, login_2fa_failed, enable_2fa, disable_2fa) пишуться в activity_log

ЖУРНАЛ ДІЙ
- log_activity(action, entity_type, entity_id, details) - викликається після кожної мутації в content/menu/media/settings/users.php та в auth.php (вхід/невдалий вхід)
- admin/activity.php - перегляд (тільки роль admin), пагінація по 50, українські підписи дій/сутностей

КОМЕНТАРІ/РЕЄСТРАЦІЯ ВІДВІДУВАЧІВ (08.09.2026, коміт 2e33269)
Sviatoslav: "реєстрація коментарі потрібно зробити в моїй CMS" - друга,
не пов'язана з "третьою роллю" ідея (та була про рівень прав ВСЕРЕДИНІ
адмінки, ця - про публічні акаунти відвідувачів сайту, окрема система).

site_auth.php свідомо НЕ переюзує auth.php напряму (окрім
start_admin_session() - той сам просто "почни PHP-сесію", спільна назва
історична), а має власний ключ сесії site_user_id (не admin_id) - той
самий браузер теоретично може мати одночасно і admin-сесію, і акаунт
відвідувача, без конфлікту.

Публічні маршрути в index.php: /register, /login, /logout (усі три -
НОВІ гілки $path, той самий router-патерн, що й /search, /category/*),
/comment (POST-only, вимагає current_site_user(), редіректить на слаг
запису після успіху чи на /login якщо не залогінений).

body коментаря - НЕДОВІРЕНИЙ ввід (пише будь-який зареєстрований
відвідувач, на відміну від content.body, куди пише лише адмін через
Quill) - завжди htmlspecialchars() при виводі, ніколи як сирий HTML.
Перевірено живцем реальним payload'ом `<script>alert(1)</script>` -
повернувся екранованим текстом, не виконався.

Модерація: admin/comments.php - той самий рівень доступу, що й
content.php/media.php (editor теж може, НЕ admin-only) - список усіх
коментарів з посиланням на запис і кнопкою видалення, логується в
activity_log (новий ярлик 'comment' у ENTITY_LABELS).

Перевірено живцем повний цикл через curl+cookie-jar проти реальної
локальної БД (не тестової): реєстрація -> вхід -> коментар з XSS-
пейлоадом -> підтверджено екранування -> видалення адміном ->
підтверджено запис у activity_log. Усі тестові акаунти/контент прибрані
після - БД знову чиста (лише реальний sviatoslav). Додано
tests/SiteUsersAndCommentsTest.php (включно з ON DELETE CASCADE
регресійним тестом) - НЕ запущено локально (немає прав створити
nyxilum_cms_test з поточного DB-користувача, лише найменші привілеї),
покладається на CI-контейнер для реальної перевірки.

СУПУТНІЙ ПРОЄКТ: nyxilum-cms-mcp
Окремий MCP-сервер (/home/sviat/Projects/nyxilum-cms-mcp) для прямого адміністрування бази цього CMS з боку AI-асистента, без HTTP/CSRF - див. окремий Architecture-документ.

СТАТУС
GitHub-репозиторій github.com/Faneraiy14/NyxilumCMS - ПУБЛІЧНИЙ з 06.09.2026 (створено приватним того ж дня, переведено в публічний того ж дня після README/LICENSE/тестів/CI). Коміт 2e33269 (site_users/comments), раніше закомічений ЛИШЕ локально ("нічого не пушити без прямого дозволу" - стара домовленість на той сеанс), ЗАПУШЕНО 18.09.2026 разом із наступним комітом (PHPStan) - Sviatoslav дав прямий дозвіл push для обох. 20.09.2026 запушено коміт e978f4f (CSRF-фікс логіну/2FA + сторінка "Довідка" з FAQ + чіткіший підпис поля "Категорії", див. нижче) - main синхронний з origin/main до 6b5b50d (CI-фікс поверх e978f4f, див. нижче) - CI зелений. Живий інстанс піднімається за потреби (php -S, зараз зупинений), БД MySQL nyxilum_cms. Реальний адмін-акаунт: sviatoslav (роль admin) - лишається лише в живій локальній БД, не в git.

ФАЙЛИ ЦІЄЇ ДОКУМЕНТАЦІЇ (.arch/)
-------------------------------
- release-testing.txt — записів: 4
- deployments.txt — записів: 5
- changelog.txt — індекс усіх записів (що → у якому файлі) + нові датовані записи

(Розрізано з одного Architecture/NyxilumCMS.txt 27.10.2026; зміст не змінювався, лише розкладений по файлах.)

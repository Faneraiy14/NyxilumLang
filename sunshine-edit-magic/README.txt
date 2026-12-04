ПРОЄКТ: sunshine-edit-magic

ОПИС
"Лучезарик" — реальний сайт-заміна для дитячого центру розвитку в Києві (раніше сайт був на WordPress). React/TypeScript/Vite фронтенд з вбудованою адмін-панеллю, що дозволяє редагувати текст, зображення, фотоальбом, дизайн і довільні секції прямо на сторінці сайту, без окремого CMS-інтерфейсу і без коду. Розробка йде локально через Claude Code.

ТЕХ-СТЕК
- React 18 + TypeScript + Vite 8 + Tailwind CSS + shadcn/ui, React Router 7
- npm — ЄДИНИЙ пакетний менеджер
- Бекенд — PHP + MySQL (api/), ООП, Composer PSR-4, ЄДИНА точка входу (index.php + Controllers), без фреймворку
- Docker (docker-compose.yml) для локального підняття фронтенда + PHP API + MySQL однією командою; окрема тестова БД sunshine_test поруч
- CI/CD: .github/workflows/ci.yml - lint/tsc/vitest/playwright+build, PHPUnit на PHP 8.1+8.4, автодеплой по FTP на push у main
- Тести: Vitest (26), Playwright (e2e), PHPUnit проти РЕАЛЬНОЇ MariaDB (81 тест)

АРХІТЕКТУРА (фронтенд)
- src/pages/ — Index, GrupaRannohoViku/MolodshaGrupa/SerednyaGrupa/StarshaGrupa (обгортки над GroupPage), Admin, AdminPanel, AdminDesignPage, AdminUsersPage, AdminBirthdayPage, AdminLoginHistoryPage, DenNarodzhennya, Novyny, Foto, Kontakty, NotFound
- src/components/SeoHead.tsx — per-page title/description/canonical/OG
- src/components/GroupPage.tsx + src/config/groupPages.ts — спільний компонент для 4 вікових груп
- src/components/PageLayout.tsx — шапка/навбар/підвал; банер і лого - EditableImage. Тулбар: Зупинити/Редагувати, Зберегти, "В адмінку", Вийти (без `isSuperAdmin` пропса)
- src/components/EditableText.tsx / EditableImage.tsx — редагований текст/зображення
- src/components/CustomSectionEditor.tsx — довільні секції на КОЖНІЙ сторінці
- src/components/DesignPanel.tsx — звичайний вміст сторінки (не слайд-овер), рендериться з AdminDesignPage.tsx, приймає `cancelHref` для кнопки "Скасувати"
- src/components/BirthdayGreeting.tsx — привітання з Днем Народження МАМИ (30 травня), показується лише на пристрої, позначеному через `?for=mama` (localStorage `mama-device-v3`) і лише якщо сьогодні ще не закривали (`birthday-dismissed-v3`, ключ `DISMISS_KEY` ЕКСПОРТОВАНО). `?preview=birthday` показує незалежно від дати/позначки. Генерує стабільний `mama-device-id` (localStorage, crypto.randomUUID()) і ПІНГУЄ бекенд (mama-devices.php) при кожному відвідуванні позначеним пристроєм (не для preview) - щоб адміни бачили список у /admin/panel/birthday
- src/pages/AdminPanel.tsx (/admin/panel) — "хаб": 4 картки-посилання (Дизайн, Адміни, Привітання мами, Історія входів). Редиректить на /admin якщо не залогінений. Картку "Привітання мами" НЕ рендерить, якщо `isMom` (08.09.2026, ревізія 13 - через mom-secret.php, БЕЗ хардкоду в коді, замінило коротку ревізію 12 з MOM_LOGIN, яка ламалась при перейменуванні акаунта)
- src/pages/AdminDesignPage.tsx (/admin/panel/design) — заголовок + <DesignPanel cancelHref="/admin/panel" .../>
- src/pages/AdminUsersPage.tsx (/admin/panel/admins, замінив видалений src/components/AdminUsersPanel.tsx) — список адмінів (a.login), форма створення (логін-текст/пароль/чекбокс супер-адміна/кнопка "🎲 Запропонувати складний пароль"), "Скасувати". Кожен рядок (08.09.2026) - inline-редагування (олівець, компонент EditRow: логін/новий пароль-необов'язковий/супер-адмін) і видалення (кошик, з `confirm()` "незворотня дія"); власний рядок позначений "(це ви)" і БЕЗ кнопки видалення (порівняння `a.login === userLogin`). Чекбокс "Супер-адмін" (створення і EditRow) - лише якщо глядач сам `isSuperAdmin` (ревізія 13) - бекенд і так ігнорує спробу не-супера, але контрол, що нічого не робить, ховається
- src/pages/AdminBirthdayPage.tsx (/admin/panel/birthday) — список позначених маминих пристроїв (user_agent, first_seen/last_seen, кнопка "Забути" - DELETE), + кнопка "Скинути привітання" (лише для ЦЬОГО браузера). Редиректить на /admin/panel, якщо `isMom` (пряма спроба за URL, не лише прихована картка на хабі). Для супер-адмінів (08.09.2026, ревізія 14, БУЛО ревізія 13 з ОДНИМ акаунтом) - блок "лише для супер-адмінів" з ПІКЕРОМ (виключає себе й уже додані акаунти) + кнопкою "Додати", список уже вибраних акаунтів кожен зі своєю кнопкою "Видалити", кнопка "Зберегти" викликає setMomSecret(ids) - масив id, довільна кількість
- src/pages/AdminLoginHistoryPage.tsx (08.09.2026, /admin/panel/logins) — список спроб входу (успіх/відхилено - зелена/червона іконка), login+IP+user_agent+час, найновіші зверху, кнопка-кошик "Видалити запис" на кожен рядок (ручне видалення, окремо від автоматичного зрізання)
- src/contexts/EditModeContext.tsx — auth/edit-mode + design. userId/userLogin/AdminUser.login (userId НОВИЙ, ревізія 13 - id, не login, стабільний при перейменуванні). saveNewsArticles/loadNewsArticles → news.php, saveGalleryPhotos/loadGalleryPhotos → gallery.php. listMamaDevices()/forgetMamaDevice() → mama-devices.php. listLoginHistory()/deleteLoginHistoryEntry(id) → login-history.php (GET/DELETE). listAdmins()/createAdmin()/updateAdmin(id,login,password,isSuperAdmin)/deleteAdmin(id) → admins.php. getMomSecret()/setMomSecret(ids) (08.09.2026, ревізія 14 - ids ТЕПЕР МАСИВ number[], було одне число в ревізії 13) → mom-secret.php (GET/PUT)
- src/hooks/usePageEditor.ts(pageKey?) — обгортка над useEditMode()
- src/pages/Foto.tsx — 6 базових фото + список "extra" (окрема таблиця gallery_photos)
- src/pages/Novyny.tsx — окрема таблиця news_articles, бекенд сам засіює 3 стартовими статтями
- src/components/GroupPage.tsx — hero/галерея EditableImage; плитки розкладу додаються/видаляються

АРХІТЕКТУРА (бекенд, api/) — ЄДИНА точка входу
- api/index.php — мапить ?_route= на клас-контролер (const ROUTES)
- src/Controllers/: ContentController, ImagesController, SectionsController, SettingsController, LoginController (пише в LoginHistoryRepository на КОЖНУ спробу, тепер і id у відповіді - ревізія 13), LogoutController, MeController (id у відповіді - ревізія 13), HistoryController, AdminsController (PUT/DELETE - ревізія 11; is_super_admin - СПРАВЖНІЙ гейт, не косметика - ревізія 13, див. нижче; PUT/DELETE тепер повністю блокують не-супер доступ до супер-акаунта - ревізія 15), NewsController, GalleryController, MamaDeviceController, LoginHistoryController (GET список, DELETE окремого запису за id, обидва requireAdmin()), MomSecretController (08.09.2026, ревізія 13 → 14, GET/PUT, "хто мама" в site_settings, не в коді, ТЕПЕР масив id, не одне число)
- src/Repositories/: AdminRepository (08.09.2026 - findById()/update($id,$login,$hash-or-null,$isSuper)/count()/delete($id) НОВІ - update() з null-хешем НЕ чіпає password_hash), ContentRepository, SectionRepository, SettingsRepository (18.09.2026, ревізія 15 - PRIVATE_KEYS: getAll()/getOne() ховають приватні ключі, доки виклик явно не передасть $includePrivate=true), ImageRepository, HistoryRepository, NewsArticleRepository, GalleryPhotoRepository, MamaDeviceRepository, LoginHistoryRepository (record($login,$ip,$ua,$success)/listRecent($limit)/delete($id), зрізає старіші за MAX_ENTRIES=200 при кожному записі, той самий підхід що HistoryRepository::MAX_VERSIONS)
- seed-admin.php — CLI, перший аргумент `login` (будь-який текст)

СХЕМА БД
`admins` (колонка `login`), `login_attempts` (лічильник throttling, НЕ читабельний журнал), `login_history` (08.09.2026, НОВА - login/ip_address/user_agent/success/created_at, читабельний журнал і успіхів, і відмов), `site_content`, `custom_sections`, `site_images`, `site_settings`, `news_articles`, `gallery_photos`, `mama_devices`, `content_history`.

ТЕСТИ
- Фронтенд (vitest, 26 тестів)
- E2E (Playwright, e2e/admin-edit-flow.spec.ts) - вхід через input[type="text"]
- Бекенд (PHPUnit, 81 тест, було 77 - +4 SettingsRepositoryTest приватні ключі 18.09.2026) проти РЕАЛЬНОЇ БД

CI/CD
frontend job (lint/tsc/vitest/playwright/build), backend job (PHPUnit 8.1+8.4), deploy job (FTP на push у main).

ОСОБЛИВОСТІ / ДИЗАЙН-РІШЕННЯ
- У режимі редагування посилання й кнопки навмисно не переходять по кліку.
- "Зберегти" пише через api/*.php у MySQL — видно всім відвідувачам одразу; зображення зберігаються ОДРАЗУ при виборі файлу.
- Відоме обмеження: нові сторінки — лише через код; api/ розрахований на один домен із сайтом.

БЕЗПЕКА
- SettingsRepository::isPrivateKey() (static, публічний) - одне джерело.
  HistoryController: GET/restore для entity_type=settings + приватний
  ключ -> 403 для не-супера (дядя Вова №1-2). SettingsController
  POST/PUT приватного ключа -> 403 ДЛЯ ВСІХ (аудит: звичайний адмін
  переписував mom_admin_ids напряму, повз MomSecretController) -
  пишеться лише через mom-secret.php.
- Session: у $_SESSION тепер ЛИШЕ admin_id + password_stamp
  (sha256 від password_hash) + last_activity. current() щоразу
  findById(): нема рядка / не збігся штамп / >1 год бездіяльності ->
  logout, null. Session::login($id, $passwordHash) (сигнатура змінилась),
  Session::refreshPasswordStamp() - AdminsController PUT власного пароля.
  Таймаут 1 година - вибір Sviatoslav. Фронт: apiFetch на 401 кидає
  window-подію "sunshine:session-expired" -> EditModeContext скидає
  вхід + toast. Після деплою ВСІ старі сесії разово вилетять (нема
  password_stamp) - очікувано.
- api/.htaccess: deny *.md/json/lock/neon/xml/dist/txt/sh, bootstrap.php,
  seed-admin.php; vendor|src|tests -> 404. Маршрути - загальне правило
  ^([a-z-]+)\.php$ -> index.php?_route=$1, список лише в ROUTES.
- Деплой FTPS: protocol ftps + security strict. Сертифікат FTP-хоста -
  CN=magi.alg.com.ua, тож секрет FTP_SERVER = magi.alg.com.ua (НЕ IP).

CI / ЯКІСТЬ
- uptime.yml: curl -sfL; відповідь Telegram перевіряється (run червоний,
  якщо бот не доставив); workflow_dispatch input test_message. Факт:
  GitHub запускає "щогодинний" cron лише раз на ~4-6 год.
- composer.json config.platform.php=8.1.0 (локально PHP 8.5).
- phpstan paths + index.php/bootstrap.php/seed-admin.php
  (seed-admin: $argv з $_SERVER['argv']).
- phpunit.xml: testsuite unit (tests/Unit, tests/Http, ImageResizerTest)
  і integration (Repositories, LoginThrottleTest); composer
  test:unit/test:integration. 84 тести (було 81). Локально unit-набір
  без gd падає - ганяти в docker-образі app (там gd є).
- Sentry: environment/release. Бекенд - Config::sentryEnvironment
  (SENTRY_ENVIRONMENT, типово production) і sentryRelease
  (SENTRY_RELEASE або api/release.txt, який пише CI = github.sha, у
  .gitignore). Фронт - MODE + VITE_RELEASE.

ФАЙЛИ ЦІЄЇ ДОКУМЕНТАЦІЇ (.arch/)
-------------------------------
- deploy-hosting.txt — записів: 6
- monitoring-alerts.txt — записів: 6
- frontend.txt — записів: 2
- banners-and-bot.txt — записів: 3
- changelog.txt — індекс усіх записів (що → у якому файлі) + нові датовані записи

(Розрізано з одного Architecture/sunshine-edit-magic.txt 27.10.2026; зміст не змінювався, лише розкладений по файлах.)

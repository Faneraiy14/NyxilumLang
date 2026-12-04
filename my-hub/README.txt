my-hub
======

ОПИС
Особистий "хаб"-сайт Sviatoslav'а. Був на WordPress (свідомий вибір -
"прочувствувати той самий біль"), 03.09.2026 переписаний на чистий PHP
без жодного фреймворка/CMS - WordPress повністю прибрано (див. розділ
"ПЕРЕПИС ЗАВЕРШЕНО" нижче). MVP: нотатки, сторінки (Про мене/Про мої
проєкти/Мої проєкти, uk+en), посилання на проєкти/соцмережі, повноцінна
адмінка. Друга частина його програми поглибленого вивчення PHP/JS/C#
(перша - php-practise), див. [[user-language-learning-goals]] у пам'яті
Claude.

ІСТОРІЯ WORDPRESS-ЕТАПУ (01.09.2026-02.09.2026) - для контексту, сам
WordPress-код видалено 03.09.2026, детально задокументовано в кінці
цього файлу (розділи від "ОПИС" до "ПІВОТ" нижче лишені як історичний
запис, стосуються вже неіснуючого коду).

ТЕХ. СТЕК (АКТУАЛЬНИЙ, ПІСЛЯ ПЕРЕПИСУ)
- Чистий PHP (без фреймворка), вбудований сервер `php -S localhost:8090`
  (запускається з `app/`, `index.php` як router script)
- MySQL (системна MariaDB на ноуті, НЕ Docker) - база `my_hub_app`,
  користувач `my_hub_app`/`my_hub_app`, доступ через PDO
  (`includes/db.php`, `get_db()` singleton, `PDO::ERRMODE_EXCEPTION`)
- Хостнейм для розробки: `my-hub.test` (запис у `/etc/hosts` -> 127.0.0.1),
  щоб не плутатись зі старими WP-записами Chrome-автодоповнення на
  `localhost:8090` (див. "REAL BUG" нижче). `localhost:8090` теж
  робочий паралельно.
- Docker більше НЕ використовується для цього проєкту взагалі (WP-стек
  повністю знесено - `docker compose down -v`, контейнери/том БД/мережа
  видалені, `docker-compose.yml` видалений з репо)
- composer.json/composer.lock (20.09.2026, вперше в цьому репо) -
  `phpstan/phpstan`, `phpunit/phpunit` у require-dev, див. "PHPSTAN +
  PHPUNIT + CI" нижче

СХЕМА БД (`app/db/schema.sql` - довідкова версія з `CREATE DATABASE`;
`app/db/tables.sql`, 20.09.2026 - та сама схема БЕЗ цього рядка, для
виконання проти вже готової бази з довільною назвою, див. нижче)
- `admin_users` (id, username, password_hash, created_at)
- `notes` (id, title, content, created_at, updated_at)
- `pages` (id, slug UNIQUE, lang DEFAULT 'uk', title, content, updated_at)
- `links` (id, label, url, icon, sort_order)
- `settings` (setting_key PK, setting_value) - `site_name`, `default_lang`
- `login_attempts` (ip PK, attempt_count, window_start) - rate-limit
  входу, додано 05.09.2026, див. "ПЕНТЕСТ" нижче

ФАЙЛИ ЦІЄЇ ДОКУМЕНТАЦІЇ (.arch/)
-------------------------------
- architecture.txt — записів: 1
- wordpress-history.txt — записів: 6
- nyxilum-cms-migration.txt — записів: 5
- changelog.txt — індекс усіх записів (що → у якому файлі) + нові датовані записи

(Розрізано з одного Architecture/my-hub.txt 27.10.2026; зміст не змінювався, лише розкладений по файлах.)

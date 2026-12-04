wordpress-mcp

Проєкт: MCP-сервер для WordPress на офіційному modelcontextprotocol/php-sdk.
Розпочато 29.08.2026 увечері, опубліковано на GitHub 30.08.2026 ранок:
https://github.com/Faneraiy14/wordpress-mcp (публічний, теги mcp/
wordpress/php/model-context-protocol). Мета: у README php-sdk є
секція "PHP Libraries Using the MCP SDK" — WordPress там не було,
хоча це ~40% усіх сайтів у світі.

СТАТУС: v0 ПОВНІСТЮ ПРАЦЮЄ, 5 ІНСТРУМЕНТІВ (4 read + 1 write), усі
живо перевірені реальними запитами до справжнього WordPress. PR у
php-sdk ВІДКРИТИЙ (#491). CI на GitHub Actions, LICENSE є, дефолтна
гілка — main (перейменовано з master, стару видалено з GitHub).

ІНСТРУМЕНТИ
1. get_site_health — реальні перевірки WP_Site_Health.
2. list_posts(limit=10, status='publish') — список постів (компактно:
   excerpt, не повний content).
3. get_post(post_id) — ОДИН пост з повним post_content (не excerpt).
   Захист: current_user_can('read_post', $post_id) — неіснуючий пост
   і пост без прав дають ОДНАКОВЕ повідомлення про помилку (навмисно,
   щоб не зливати сам факт існування поста).
4. list_plugins() — список плагінів, active/inactive.
5. update_post(post_id, title?, content?, status?) — ЄДИНИЙ
   write-інструмент. current_user_can('edit_post', $post_id) per-call.
   Живо перевірено з відкатом змін назад (без слідів у реальних
   даних архіву).

Кожен read/write-інструмент: чистий клас-форматер (PostFormatter —
метод format() для списків, formatDetailed() для одного поста повністю;
PluginFormatter; SiteHealthSummarizer — усі без залежності від
WordPress, юніт-тестовані) + тонкий WP-рантайм-клей у src/Tool/*.php.
8/8 юніт-тестів проходять.

ЗНАЙДЕНІ Й ВИПРАВЛЕНІ БАГИ (усі під час живої перевірки, хронологічно)
1. WP_REST_Request::get_headers() канонізує Mcp-Session-Id у
   mcp_session_id — виправлено str_replace('_', '-', $name).
2. Server::builder()->addTool() не приймає "голий" invokable-об'єкт —
   виправлено [$obj, '__invoke'].
3. WP_Site_Health-тести розкидані по кількох wp-admin-only файлах
   (update.php, plugin.php, misc.php) — усі три require додані в
   SiteHealthTool.
4. Плагінна помилка (\InvalidArgumentException) з тула тихо
   санітизувалась SDK у загальне "-32603 Error while executing tool".
   Правильний тип — Mcp\Exception\ToolCallException: CallToolHandler
   ловить його окремо і повертає справжнє повідомлення як isError:true
   tool-result. Застосовано в update_post і get_post.

АРХІТЕКТУРА
- WordPress-ПЛАГІН, MCP через REST: POST /wp-json/wordpress-mcp/v1/mcp
- permission_callback вимагає is_user_logged_in() на рівні route,
  плюс per-tool перевірки прав де потрібно (get_post, update_post)
- Сесія через FileSessionStore у wp-content/uploads/wordpress-mcp-sessions/
  (.htaccess deny-all)
- wordpress-mcp.php — bootstrap, реєструє REST route + всі 5 tools,
  setLogger() пише в error_log()
- .github/workflows/tests.yml — phpunit на push/PR, PHP 8.1 і 8.3
- LICENSE — MIT (composer.json це вже заявляв, файлу не було)

PR У php-sdk: ВІДКРИТИЙ — https://github.com/modelcontextprotocol/php-sdk/pull/491
("[Docs] Add wordpress-mcp to PHP Libraries Using the MCP SDK").
Гілка add-wordpress-mcp-to-readme в форку Faneraiy14/php-sdk. Чекаємо
на реакцію мейнтейнерів (той самий chr-hertel, що рев'ює
[[project-php-sdk-mcp-contribution]]).

НАСТУПНІ КРОКИ
1. Чекати на фідбек/мердж PR #491.
2. Тест для WP-рантайм-клею, якщо реально можливо без повного WP
   test-harness (зараз тестується тільки чиста логіка форматерів).

ЗАЛЕЖНОСТІ
composer.json: mcp/sdk ^0.8, nyholm/psr7 ^1.8, phpunit/phpunit ^10.5
(dev). PHP 8.1+.

СТАТИЧНИЙ АНАЛІЗ (18.09.2026)
PHPStan рівня max доданий (phpstan.neon, у CI поруч із phpunit) -
разом із szepeviktor/phpstan-wordpress + php-stubs/wordpress-stubs
(реально викликає get_plugins()/get_option()/apply_filters() тощо,
без стабів був би шквал "функція не існує"). Дві реальні знахідки -
обидві на межі, де WP-рантайм (невідтипізовані стаби) торкається
решти застосунку:
- ListPluginsTool: get_plugins()/get_option('active_plugins') не
  типізовані в стабах точно. Додано normalizePlugins()/
  normalizeActivePlugins() - РЕАЛЬНО перевіряють форму даних (is_array/
  is_string на кожне поле), а не просто стверджують тип; пошкоджений
  запис плагіна тепер тихо пропускається, а не валить весь список.
- SiteHealthTool: WP_Site_Health::get_tests()['direct'] так само не
  типізований - додано is_array()-перевірку перед foreach і перевірку
  кожного $test перед offset-доступом; заповнено відсутні array<...>
  генерики в @return __invoke() (тепер точно збігається з
  SiteHealthSummarizer::summarize()'s власним return-типом).

06.10.2026 (f658cb6) - Docker + реальний фікс:
- composer.json config.platform.php = 8.1.0. composer.lock у .gitignore,
  тож install на новішому PHP (composer:2 = 8.5) тягнув залежності з
  ">= 8.4.1" -> platform_check валив плагін на WP з PHP 8.3 (знайдено при
  збиранні образу). Заголовок плагіна: Requires PHP: 8.1.
- Dockerfile: стадія composer:2 (install --no-dev) + wordpress:php8.3-apache,
  плагін у /usr/src/wordpress/wp-content/plugins/wordpress-mcp (офіційний
  образ копіює звідти в /var/www/html при першому старті).
- docker-compose.yml: wordpress + mariadb:11, WP_ENVIRONMENT_TYPE=local
  (інакше Application Passwords не працюють по http).
Перевірено повністю: wp-cli core install + plugin activate, без логіну
401, з Application Password - initialize (Mcp-Session-Id) і tools/list
(get_site_health, list_posts, ...). CI "Tests" зелений.
OpenSourceBikeShare

Форк відкритої системи велошерингу (прокат велосипедів, PHP): вивчення й виправлення справжнього чужого коду.

(Перший абзац «що це» дописано 2026-11-25, щоб README одразу казав, що за проєкт; далі — як було, без змін.)

- `src/Repository/CouponRepository.php:9` "#@TODO: Refactor the status
field to use an enum for better type safety and clarity." Статус купона
(0/1/2) - магічні числа з коментарями (`// Mark as sold`,
`// Mark as used`). Є ГОТОВИЙ ЗРАЗОК того самого патерну в тому ж
проєкті - `src/Enum/StandStatus.php` (backed enum) +
`StandRepository::updateStatus(int $standId, StandStatus $status)`
(рядок 214, прив'язка `$status->value` у SQL-параметрі). Малий, безпечний
blast radius: лише 2 місця виклику з магічними числами
(`CouponsController.php:45` "Mark as sold" -> 1,
`V1/CouponsController.php:41` "Mark as used" -> 2). Тести на
CouponRepository (CouponApiControllerTest.php) НЕ викликають
updateStatus() напряму магічними числами - ламатись не мають.

ВИКОНАНО (коміт 003dfb3, гілка `add-coupon-status-enum` на форку
Faneraiy14, PR #358, ЗМЕРДЖЕНО 01.09.2026 о 17:23):
Sviatoslav написав САМ, Claude лише рев'ював по кожному кроку (без
прямих правок коду) - його перший повністю самостійний PR у цьому
проєкті. Це також перша вправа Sviatoslav'а в новій "поглиблюю PHP по-
справжньому" програмі, див. [[user-language-learning-goals]] в пам'яті
Claude.
- `src/Enum/CouponStatus.php` (новий) - `enum CouponStatus: int` з
  ACTIVE=0/SOLD=1/USED=2. Перша спроба назв була ACTIVE/INACTIVE/
  EXPIRED - Claude вказав на розбіжність із фактичним значенням
  коментарів ("Mark as sold"/"Mark as used" в оригінальному коді),
  Sviatoslav сам погодився й переназвав на SOLD/USED.
- `CouponRepository::updateStatus()` - сигнатура `int $status` ->
  `CouponStatus $status`, ручна `in_array()`-перевірка прибрана
  (тип сам гарантує коректність), `$status->value` у SQL-параметрі.
- Обидва місця виклику (`CouponsController.php`,
  `Admin/CouponsController.php`) - `1`/`2` -> `CouponStatus::SOLD`/
  `CouponStatus::USED`, з `use BikeShare\Enum\CouponStatus;`.

Перебіг рев'ю (кілька реальних ітерацій, кожна знайдена самим Claude
через читання коду/скріншотів, НЕ виправлена напряму):
1. Enum спершу без `namespace`/`declare(strict_types=1)` - без цього
   `use` у CouponRepository не резолвився б. Виправлено.
2. Після зміни типу параметра стара `in_array($status, [0,1,2], true)`
   стала або завжди true (порівняння int-масиву з CouponStatus-об'єктом
   при строгому режимі), або (після проміжного виправлення на
   `in_array($status, [CouponStatus::ACTIVE, ...])`) технічно коректною,
   але логічно мертвим кодом - тип параметра вже й так гарантує
   можливі значення. Прибрано повністю за порадою.
3. Використання повного шляху `\BikeShare\Enum\CouponStatus::USED`
   в одному контролері замість `use`-імпорту + короткої назви (як
   решта класів у тому самому файлі) - виправлено на консистентний
   стиль.
4. Два реальні phpcs-зауваження (не вигадані): зайвий порожній рядок
   перед закриваючою `}` класу в `CouponsController.php`, відсутній
   newline у кінці `CouponStatus.php` - обидва знайдені прогоном
   `vendor/bin/phpcs`, не вручну.
5. `git add CouponStatus.php` (з кореня репо, неправильний відносний
   шлях) - fatal-помилка git, Sviatoslav сам побачив і виправив на
   `git add src/Enum/CouponStatus.php`.

Перевірено ПЕРЕД комітом: `phpcs` на весь репозиторій - чисто,
`phpstan analyse` на весь репозиторій (не лише змінені файли, тому
покриває й ІНШІ можливі виклики updateStatus, якщо такі є) - чисто.
`git show HEAD` після коміту підтвердив: 4 файли, без забутого
`#@TODO`/маркерів конфлікту.

CI-ПРОВАЛ - ПОВНЕ РОЗСЛІДУВАННЯ Й ВИРІШЕННЯ
(31.08.2026-01.09.2026, велике розслідування, кілька невірних гіпотез
по дорозі - задокументовано ВСІ, включно з відкинутими, щоб не
повторювати той самий шлях; ПОВНІСТЮ ВИРІШЕНО, PR #360 змерджено):

Дядя Вова першим помітив провал і прямо сказав розібратись до кінця,
не просто "не моя проблема" ("в тому і 'прелесть' тобі треба
розібратися що саме змінилося і як це пофіксити... ти не можеш
випустити реліз додатку який не працює").

Симптом: `UserControllerTest::testChangePassword` падає на
`assertSelectorExists('.alert-success')` (рядок 84), і на PHP 8.4, і
8.5, стабільно, щоразу однаково.

Крок 1 - довести, що це не PR #358: узято чистий `main` (комміт
`a8190d5`, той самий, від якого відгалужена гілка), запушено окремо
(тимчасова гілка `verify-main-baseline` на форку, видалена після) -
ТЕЖ впав, той самий тест, той самий рядок. Доказ: причина не в коді
купонів.

Крок 2 - ГІПОТЕЗА 1 (ВІДКИНУТА): відсутній `ext-intl`. Локально дійсно
не було `intl` спочатку - без нього тест падав, але ІНШИМ симптомом
(жорсткий `RuntimeError` при рендерингу `base.html.twig`, не тиха
відсутність `.alert-success`). Sviatoslav поставив `intl`
(`sudo apt install php8.5-intl`) - локально тест пройшов.
Відправлено дяді Вові як версія причини. Відкрито PR #359 (коміт
`841255d`): `"ext-intl": "*"` в `composer.json` + `extensions: intl` в
`.github/workflows/build.yml`. **ГІПОТЕЗА СПРОСТОВАНА**: після мержу
цих змін у PR #359, CI все одно впав НА ТОМУ САМОМУ тесті - в логах
підтверджено `✓ intl Enabled`, тобто `intl` РЕАЛЬНО стояв, а тест
падав. `ext-intl` в `composer.json` лишається правильним, доброю
практикою (реальна недекларована залежність, варта фіксу незалежно),
але це НЕ причина цього конкретного провалу.

Крок 3 - реальний локальний дебаг з нуля (після того, як Гіпотеза 1
спростувалась):
- Піднято Docker `db` на ІНШОМУ порту (3307, потім окремий контейнер
  `mysql:8.0` на 3308) замість займання системного `mariadb.service`
  (свідомо НЕ займали sudo/системний сервіс - `enabled`, міг належати
  іншому проєкту).
- Перевірено МАРІАДБ vs СПРАВЖНІЙ MySQL 8.0 (`sql_mode`, версія) -
  ОБИДВА локально дають чисто 492/492 - версія БД теж НЕ причина.
- **СПРАВЖНЯ ЗНАХІДКА**: `composer.lock` не закомічений (в
  `.gitignore`) - локальний `composer install` і CI's `composer
  install` РЕЗОЛЬВЯТЬ РІЗНІ версії пакетів (виконані в різний час, без
  фіксації). Порівняно напряму версії з CI-логів (`gh api
  .../jobs/{id}/logs`) проти локальних (`composer show`):
    symfony/framework-bundle: локально v6.4.44, CI v6.4.45
    symfony/http-foundation:  локально v6.4.44, CI v6.4.45
    symfony/http-kernel:      локально v6.4.44, CI v6.4.45
    symfony/security-http:    локально v7.4.17, CI v7.4.18
  (symfony/dom-crawler і symfony/browser-kit збіглись - не всі пакети
  дрейфують одночасно).
- **ВІДТВОРЕНО ЛОКАЛЬНО за ~5с** (замість 1-2хв на CI): `composer
  require symfony/http-foundation:6.4.45 symfony/http-kernel:6.4.45
  framework-bundle:6.4.45 symfony/security-http:7.4.18 --no-update` +
  `composer update ... --with-all-dependencies`, тоді `vendor/bin/
  phpunit --filter testChangePassword` - ТОЧНО той самий провал
  відтворився. Підтверджує: композер-дрейф (наша ПЕРША здогадка
  Sviatoslav'а, ще ДО версії про intl) справді причина - просто
  конкретний пакет інший, ніж думали спочатку.
- **Дебаг-тест** (тимчасовий файл `DebugChangePasswordTest.php`,
  видалений після), що дампить статус-код/Location/flash-bag/HTML на
  кожному кроці, показав ТОЧНИЙ механізм: форма приймається (302 на
  `/user/profile`, flash-бег РЕАЛЬНО містить `{"success":["Password
  updated successfully."]}` - контролер відпрацював правильно!), АЛЕ
  наступний запит на `/user/profile` (після `followRedirect()`) дає
  ЩЕ ОДИН 302, а НЕ очікувану сторінку 200 - сесія/автентифікація не
  "доживає" до другого запиту в тестовому клієнті.

ВИРІШЕНО (PR #360, ЗМЕРДЖЕНО 01.09.2026, коміт у main `02deb87`):
Знайдено ТОЧНУ причину - офіційний Symfony-коміт між 7.4.17 і 7.4.18:
"[Security] Apply 'signature_properties' when a remember-me token
provider is used" - до фіксу зміна пароля НЕ інвалідувала стару
remember-me куку (реальна діра безпеки: вкрадена кука лишалась
дійсною навіть після зміни пароля користувачем). 7.4.18 це виправляє.
Підтверджено релевантність саме до цього проєкту: `src/App/Security/
TokenProvider.php` реально імплементує `TokenProviderInterface` для
remember-me (є таблиця `remember_me_token`). Тобто це НЕ регресія,
а тест, що застарів під нову (правильнішу) поведінку безпеки - тест
логіниться, міняє пароль, і одразу перевіряє наступну сторінку ТІЄЮ Ж
сесією, яка тепер (правильно) вже недійсна.

Дядя Вова, побачивши це пояснення, дав явну команду: "пофікси це
обмеження в композері для версії цього пакета" - тобто тимчасово
зафіксувати версійне обмеження (constraint) в `composer.json` для
`symfony/security-http`, а не комітити повний `composer.lock` (це
залишається окремим, ширшим питанням на майбутнє).

Перша версія фіксу (коміт 81e91e8) - прямий явний requirement:
    "symfony/security-http": "^6.3.6|>=7.0,<7.4.18",
Дядя Вова залишив inline-рев'ю на PR: "i prefer using of block
conflict in composer" - чистіший, ідіоматичний спосіб (не треба
перевигадувати весь діапазон security-bundle, лише сказати "оце
конкретне не дозволено"). ВИПРАВЛЕНО (коміт f9e7d1b) на:
    "conflict": { "symfony/security-http": ">=7.4.18" }
Перевірено, що `conflict` РЕАЛЬНО блокує: спроба примусово поставити
`symfony/security-http:7.4.18` через `composer require --no-update` +
`composer update` дала явну відмову композера ("dev-main conflicts
with symfony/security-http v7.4.18"). Тест/phpcs/phpstan - ті самі
зелені результати.

Локальне середовище для верифікації: MySQL 8.0 у Docker (контейнер
`bikeshare-mysql-test`, порт 3308, тимчасовий, видаляється й
пересоздається за потреби між сесіями) + `composer.lock`-незалежна
збірка - `DB_HOST=127.0.0.1 DB_DSN="mysql:host=127.0.0.1;port=3308;
dbname=bikesharing_test;charset=utf8" DB_USER=root DB_PASSWORD=root
DB_DATABASE=bikesharing_test` як env-змінні перед `composer test`
(chain: `cache:clear` -> `load:fixtures` -> `phpunit`).

ВАЖЛИВО - Claude помилково сказав Sviatoslav'у "#358 змерджено" БЕЗ
фактичної перевірки (переплутав із похвалою дяді Вови в Telegram, яка
НЕ була підтвердженням мержу) - Sviatoslav сам помітив розбіжність
("у мене показує що 358 пр ще не замерджений") і виправив. Урок:
навіть коли похвала виглядає як підтвердження факту, перевіряти треба
напряму (`gh pr view --json state`), не покладатись на тон розмови.

Після виправлення: #358 і #359 - ОБИДВІ гілки виявились створеними ДО
мерджу #360, тому ОБИДВІ теж хапали ту саму `testChangePassword`
проблему на CI (`FAILURE`, `BLOCKED`). Виправлено однаково для обох -
`git merge origin/main` в кожну гілку (конфліктів не було в жодній,
`composer.json` об'єднав зміни автоматично), перепрогнано CI.

Дядя Вова залишив ще 2 inline-рев'ю на #359 (одразу після підтягування
main): (1) на `composer.json` - "and this one is good proposal" (схвалив
`ext-intl` в require), (2) на `.github/workflows/build.yml` - "no need to
add this extension here, shivammathur/setup-php already have it" з
посиланням на офіційну wiki-сторінку списку розширень. Перевірено напряму
(відкрито сторінку в браузері) - `intl` дійсно в стандартному наборі й
для PHP 8.4, і 8.5 на ubuntu-24.04. Прибрано зайвий рядок `extensions:
intl` з workflow (коміт `60acff2`), `ext-intl` в `composer.json`
лишається. Відповіді залишено в обох тредах.

ПІДСУМОК (станом на 01.09.2026, ВСЕ ПЕРЕВІРЕНО НАПРЯМУ через `gh pr
view`, не з пам'яті): PR #360 (security-http conflict), #358 (купони,
17:23) і #359 (ext-intl, 17:22) - УСІ ТРИ ЗМЕРДЖЕНІ. Весь блок роботи
(coupon-статус-рефакторинг + CI-провал + його розслідування й фікс)
повністю завершено й у main. Перший повністю самостійний PR
Sviatoslav'а в цьому проєкті - в main.

Наступний крок (НЕ зроблено, окреме завдання на майбутнє) - оновити
сам `UserControllerTest::testChangePassword`, щоб перелогінювався
новим паролем перед перевіркою наступної сторінки (замість повторного
використання вже недійсної сесії), тоді зняти `"conflict"`-обмеження
й дозволити реальний security-фікс Symfony 7.4.18+ назад.

PHPSTAN РІВЕНЬ 4 -> 5 (02.09.2026, коміт `1a71325`, гілка
`phpstan-level-5`, PR #361 ВІДКРИТО 02.09.2026 (спершу закомічено
локально й притримано за проханням Sviatoslav'а - "закоміть пр
відкриємо трохи пізніше" - відкрито пізніше тим же днем за його явною
командою "відкривай пр"; перевірено напряму через `gh pr view`, що
справді OPEN, не помилково змерджено)

Запит дяді Вови напряму в Telegram: "спробуй для проекту велосипедів
підняти рівень phpstan до 5" + "наскільки багато там буде помилок" ->
Sviatoslav спитав порахувати, НЕ виправляючи (`level: 5` тимчасово в
конфіг, прогнано, пораховано, конфіг повернуто) - 18 помилок. Дядя
Вова відповів "++" (підтвердження) на "виправляти?" - тоді вже
виправлено насправді.

Корінь 12 із 18 помилок - один і той самий патерн, що вже частково
задокументований у `phpstan-baseline.neon` (див. коментар на початку
файлу): `UserProvider::loadUserByIdentifier()` був типізований як
загальний `Symfony\...\UserInterface`, хоча ЗАВЖДИ конструює й
повертає власний `App\Entity\User` (який реалізує і `UserInterface`,
і `PasswordAuthenticatedUserInterface`). Це каскадом ламало типи в
усіх місцях, що викликають цей метод.

Фікси (усі перевірені: phpstan рівень 5 - чисто, phpcs - чисто, повний
прогін тестів 492/492 - чисто, ПОВТОРЕНО ДВІЧІ перед відкриттям PR):
1. `UserProvider::loadUserByIdentifier(): UserInterface` -> `: User`
   (звуження типу повернення, коваріантність дозволена в PHP) -
   каскадом закрило 7 помилок одразу (`AuthController`,
   `SecurityController`, `SmsRequestController`).
2. `TokenProvider` створював `PersistentToken` через ЗАСТАРІЛУ
   (deprecated з Symfony 7.4) 5-аргументну форму конструктора
   (перший аргумент - клас користувача, який Symfony планує
   прибрати в 8.0) - перейшов на офіційну 4-аргументну форму,
   прибравши застарілий аргумент `$class` в обох місцях виклику
   (`loadTokenBySeries`, `updateToken`).
3. `UserConfirmedEmailChecker::checkPostAuth()` і
   `UserController::profile()` - сигнатуру методу з інтерфейсу
   (`UserCheckerInterface`) чи `AbstractController::getUser()`
   змінити не можна, тому додано `instanceof User` guard (в
   `UserController` - через `createAccessDeniedException()`, в
   checker - тихий `return`, бо це просто defensive-check, який
   ніколи насправді не спрацює при нормальній роботі застосунку).
4. `QrCodeGeneratorController::addPageQrCode()` - `write2DBarcode()`
   викликався з `''` (порожній рядок) замість `null` для авто-
   позиціонування $x/$w - TCPDF очікує `float|null`, не `string`.
   Просто заміна значення, поведінка не змінилась (обидва варіанти
   в PHP falsy, `''` явно working тільки тому, що бібліотека
   всередині робить нестрогу перевірку).
5. Два тести (`BikeSharingWebTestCase.php`,
   `BikeSharingKernelTestCase.php`) викликали
   `Monolog\Logger::getLevelName((int)...)` - сигнатура методу в
   Monolog тепер приймає union конкретних int-літералів або
   `Level`-enum, не голий `int`. Замінено на
   `Level::from((int)...)->getName()` (Level вже імпортований в
   обох файлах, це саме те, що `getLevelName()` робить всередині -
   поведінка ідентична, перевірено читанням джерела Monolog).
6. `CreditCommandTest.php` - НАЙЦІКАВІШИЙ випадок, знайдений через
   реальний дебаг (`\PHPStan\dumpType()`), а не здогадку:
   `$creditSystem = $this->client->getContainer()
   ->get(CreditSystemInterface::class)` типізується phpstan-symfony
   як голий `object` (розширення для `Container::get()` не вміє
   резолвити ІНТЕРФЕЙС до конкретного класу), тому виклик
   `->getCreditCurrency()` на ньому давав тип `*ERROR*`
   ("unresolvable"), який отруював увесь масив-очікування в
   `assertSame()`. У ЦЬОМУ Ж файлі вже був готовий зразок рішення -
   `assertInstanceOf(TranslatableMessage::class, ...)` для іншої
   змінної - застосовано той самий патерн:
   `assertInstanceOf(CreditSystemInterface::class, $creditSystem)`.

`phpstan-baseline.neon` (29 записів, коментар на початку файлу явно
каже "Deliberately left unfixed... entangled with an upcoming
UserProvider rework"): 5 записів виявились "мертвими" (нічого більше
не приховують) саме через фікси #1 і #3 вище - видалено
(`ignore.unmatched` від PHPStan після фіксів це підтвердив, не
здогадка). ІНШІ 24 записи (переважно в `UserProvider.php` самому,
плюс `BikesController`/`RentalsController`/`UsersController` і т.д.)
НЕ ЧІПАВ - це та сама категорія помилок (`PasswordAuthenticatedUserInterface`/
`UserInterface` не має власних getter'ів `User`), але явно й свідомо
відкладена раніше як окремий, ширший рефакторинг `UserProvider` - не
входило в задачу "порахувати й виправити нові помилки рівня 5", тому
не займався.

Тестова БД: той самий тимчасовий Docker-контейнер
`bikeshare-mysql-test` (порт 3308) з попередньої CI-роботи - був
зупинений між сесіями, піднятий назад (`docker start`), зупинений
знову після завершення (`docker stop`) - не лишав його працювати
без потреби. Використовувався й для повторної перевірки перед
відкриттям PR - піднято/прогнано/зупинено ще раз.

ПРОЄКТ: secretscan

ОПИС
CLI-утиліта на PHP, що шукає випадково закомічені секрети (API-ключі, токени, приватні ключі, паролі в connection string) у файлах проєкту до того, як вони потраплять у git-історію. Ідея: секрет, вставлений у код "тимчасово", лишається в історії git назавжди навіть після видалення наступним комітом — тому інструмент ловить це до коміту/мержу, без спроби "автовиправлення" (секрет можна лише прибрати руками й перевипустити).

ТЕХ-СТЕК
- PHP >=8.1, автозавантаження PSR-4 (SecretScan\ -> src/) через Composer
- Без runtime-залежностей (composer install --no-dev або взагалі без composer — bin/secretscan працює одразу з клону)
- Готовий GitHub Action (action.yml, composite steps) для інтеграції в CI

АРХІТЕКТУРА
- bin/secretscan — виконуваний CLI-скрипт, точка входу, обробляє аргументи (шлях, --json, --help), формує exit-код (0 чисто / 1 знайдено / 2 помилка)
- src/SecretScanner.php — основна логіка: рекурсивний обхід файлів (з винятком .git/, node_modules/, vendor/), набір правил-детекторів (GitHub PAT, AWS Access Key, Slack Token, Stripe Live Key, Google API Key, Anthropic/OpenAI Key, connection string з паролем, PEM-блоки приватних ключів, generic Bearer token, generic secret assignment) плюс евристика на основі ентропії Шеннона для рядків без відомого формату (≥20 символів, ентропія ≥4.0 біт/символ)
- src/Finding.php — проста структура даних для одного знайденого збігу (файл, рядок, правило, значення)
- tests/ — PHPUnit (перейшло з власного run.php 20.09.2026, див. нижче): RuleDetectionTest.php (кожне правило окремо, редагування значення, заглушки, ентропія, дедуплікація regex/entropy, UUID-виняток), ScanBehaviorTest.php (бінарні файли, рекурсія/виключення папок, secretscan:ignore, помилка на неіснуючому шляху), CliTest.php (реальний виклик bin/secretscan процесом), FileFixtureTestCase.php (спільні tempFile()/tempDir()-хелпери)
- action.yml — GitHub Action (composite), ставить PHP 8.1 через shivammathur/setup-php і запускає bin/secretscan над заданим шляхом; крок падає з exit 1 при знахідці, що дозволяє заблокувати merge через required status check

ОСОБЛИВОСТІ / ДИЗАЙН-РІШЕННЯ
- Redaction: знайдене значення завжди показується частково (перші й останні 4 символи, решта — зірочки) — щоб впізнати "той самий" секрет, але не розкрити його зі скріншота логів CI.
- Заглушки (your_key_here, changeme, example, <...>, {{...}}) свідомо ігноруються, інакше кожен .env.example провалював би перевірку.
- Хибні спрацювання ентропійної евристики гасяться коментарем secretscan:ignore в кінці рядка.
- Автор — Faneraiy14 (GitHub-хендл), ліцензія MIT.

СТАТИЧНИЙ АНАЛІЗ (18.09.2026)
PHPStan рівня max доданий (phpstan.neon, у CI поруч із tests/run.php).
Одна реальна знахідка: /** @var \SplFileInfo $fileInfo */ у
collectFiles() стояв ПЕРЕД вкладеним foreach по $excludeDirs, а не
перед самим $fileInfo - PHPStan не міг зв'язати анотацію з правильною
змінною. Замінено на реальну перевірку `instanceof \SplFileInfo`
(звужує тип насправді, а не просто стверджує його).

ПЕРЕХІД НА PHPUnit (20.09.2026)
Той самий рух, що й в envcheck/anylint - причини для власного раннера
не знайдено, конвертовано на PHPUnit: 27 тестів / 52 assertions
(старих check() було 36 - охоплення не менше). Реальна пастка, знайдена
й виправлена ЖИВЦЕМ (не здогадкою за старими // secretscan:ignore
мітками): кілька фікстур (фейкові AWS/Anthropic/OpenAI ключі, приватний
ключ, connection string) досі ловляться ентропійним правилом навіть
коли побудовані через str_repeat(), бо ЛІТЕРАЛЬНИЙ префікс у файлі
(напр. "ANTHROPIC_API_KEY=sk-ant-api03-") сам по собі достатньо
довгий/випадковий - перевірено реальним `php bin/secretscan tests
--json` перед комітом, не лише перенесено мітки за звичкою. CI
(`php tests/run.php` -> `composer test`), README оновлено.

30.09.2026 - під час аудиту цифрового сліду автора (скан історії всіх 33 публічних репо на токени Telegram/GitHub/Google/Discord/OpenAI/приватні ключі) ЄДИНІ знахідки були в історії secretscan (коміти fb653ef, cb40ece, ba51239) - і всі це навмисні тестові підробки: ghp_ABCD1234567890123456789012345678EFGH, ghp_exampleexampleexampleexampleexam1, 'ghp_' . str_repeat(...), "-----BEGIN RSA PRIVATE KEY-----\nMIIEpAIBAAKCAQEA..." з позначкою // secretscan:ignore. Справжніх секретів нема. Наслідок: будь-який сторонній сканер (gitleaks, GitHub secret scanning) на цьому репо дасть хибні спрацювання - очікувано, не баг. Останній коміт ac9acb2 (22.09) - лише виправлення тестового розділу README.uk.md, архітектура без змін.
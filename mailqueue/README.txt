MAILQUEUE (sveneld/mailqueue)

Опис
----
PHP-бібліотека (Composer-пакет) для винесення відправки email за межі
критичного шляху застосунку: замість того, щоб чекати на SMTP чи
сторонній API прямо в основному запиті, лист записується в чергу
(таблиця `mail`), а окремий воркер обробляє її асинхронно, з ретраями при
збоях/вичерпаних квотах і маршрутизацією між кількома провайдерами
доставки. Успішні відправлення переносяться в архів `mail_log`.

Це не власний одноосібний проєкт Святослава, а реальна спільна робота:
origin-репозиторій — `sveneld/mailqueue` (мейнтейнер — Volodymyr Panivko),
а в /home/sviat/Projects/mailqueue налаштований додатковий remote `fork` на
власний форк `Faneraiy14/mailqueue` — типовий fork-based PR workflow.
Історія комітів у цій копії містить внески від обох авторів (Faneraiy14 і
Volodymyr Panivko), напр. "Stop silently un-escaping HTML entities in the
stored message body", "Fix MySQL crash in archive cleanup: wrap subqueries
in a derived table", "Raise static analysis from PHPStan level 8 to level 9".

Технології
----------
- PHP 8.2+
- guzzlehttp/guzzle, guzzlehttp/psr7 — HTTP-клієнт для API-транспортів
- phpmailer/phpmailer — SMTP/mail()/sendmail транспорт
- symfony/mime — побудова email-повідомлень
- psr/log, psr/http-client, psr/http-message — PSR-інтерфейси
- Composer autoload (PSR-4, простір імен `MailQueue\`)
- Dev-інструменти: PHPStan (рівень 9), PHPUnit 11

Архітектура
-----------
src/
  Contract/      — інтерфейси: DatabaseAdapterInterface,
                    QueueStorageInterface, MailTransportInterface,
                    TransportResolverInterface, TemplateRendererInterface
  Database/       — PdoDatabaseAdapter (реалізація DatabaseAdapterInterface
                    поверх звичайного PDO)
  Queue/          — DatabaseQueueStorage (черга на БД з `FOR UPDATE SKIP
                    LOCKED` для безпечної роботи кількох воркерів
                    одночасно), QueueEnqueuer (постановка в чергу),
                    QueueTableNames
  Message/        — EmailMessage, Recipient, Attachment, EmbeddedImage,
                    DeliveryResult, PreparedHtmlContent — DTO-моделі листа
  Processing/      — QueueProcessor (обробка однієї партії), QueueWorker
                    (цикл обробки), звіти (ProcessingReport,
                    QueueWorkerReport)
  Routing/        — ConfigurableTransportResolver + TransportRoute:
                    вибір транспорту за пріоритетом, доменами одержувачів,
                    типом повідомлення й погодинними квотами
  Transport/      — PhpMailerTransport, ResendApiTransport,
                    SendPulseApiTransport, DeferredTransport (відкладена
                    повторна спроба), HttpApiTransportSupport
  Content/        — HtmlInlineImagePreparer (вбудовування зображень у HTML)
  Renderer/       — PhpTemplateRenderer (рендер шаблонів на чистому PHP)
  Maintenance/     — MailLogCleanup, LogCleanupPolicy/Report — очищення
                    старих записів mail_log
  Adapters/
    Symfony/       — MailQueueBundle, DI-конфігурація, консольна команда
                    mailqueue:process
    Yii/           — QueueMailer (заміна yii\mail\BaseMailer),
                    ProcessMailQueueController, міграції

Потік даних (за README): застосунок створює повідомлення → QueueEnqueuer
пише його в таблицю `mail` → QueueProcessor читає чергу → резолвер обирає
транспорт за пріоритетом/маршрутизацією/квотами → SMTP- або API-транспорт
надсилає лист → успіх фіксується в `mail_log`, а невдала спроба лишається
в черзі як DeferredTransport для повтору.

Твої PR-и тут (перевірено через gh, обидва зараз ВІДКРИТІ, не змерджені)
--------------------------------------------------------------------------
- PR #1 "Add CC/BCC recipients to EmailMessage and all real transports"
- PR #2 "Raise static analysis from PHPStan level 8 to level 9"

За твоїми словами (не в GitHub-коментарях — через Telegram, як завжди у
вас з дядею Вовою) — результат йому не сподобався, і він планує
переписати це сам, а не мержити як є. На відміну від OpenSourceBikeShare
(де #352/#353 пройшли нормально) — тут не той випадок "зробив і
змержили", а радше "спроба, яку відхилять/перероблять". Вартий уваги
контраст: не кожен внесок заходить з першого разу навіть у знайомого
мейнтейнера.

Помітні рішення
----------------
- Проміжний шар Contract/ (інтерфейси) відв'язує ядро від конкретної БД,
  шаблонізатора чи фреймворка — Symfony/Yii2 підключаються як опціональні
  адаптери "поверх", а не вшиті в ядро.
- `FOR UPDATE SKIP LOCKED` у DatabaseQueueStorage — свідомий вибір для
  безпечної паралельної обробки черги кількома воркерами без блокувань
  один одного.
- Активна робота над якістю: підняття PHPStan з рівня 8 до 9,
  цілеспрямоване виправлення конкретних багів (HTML-entity unescaping,
  MySQL crash на підзапитах) видно прямо в історії комітів.

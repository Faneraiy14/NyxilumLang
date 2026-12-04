vault-bot (Сейф)
================

Назва й суть
------------
Особистий Telegram-бот @OPSafePasswords_bot для логінів, паролів, FTP/SSH-даних і
токенів. Написаний на NyxilumLang. Приватний репозиторій Faneraiy14/vault-bot
(гілка main), створено 01.10.2026. Відповідає ЛИШЕ OWNER_ID.

Файли
-----
- main.nx - вхід: перевірка OWNER_ID (чужим - нуль запитів), видалення КОЖНОГО
  повідомлення власника, render() - один екран (LAST_MSG), що редагується
  (tgEditHtml, не вийшло - tgSendHtml; натиснули під старим - старий видаляється),
  SECRET_UNTIL (екран із секретами ховається через 60 с), tick кожні 5 с
  (автоблокування, приховування), бекап - tgSendDocument. PORT -> /health як у Маяка.
  Помилки в журнал - без вмісту повідомлень.
- ui.nx - екрани {html, rows, secret, backup}, UI_STATE (setup1/setup2/unlock/
  draft/ef:<id>:<поле>/find/cn/cr:<id>/chpw1-3/restore). uiCallback, uiText,
  uiDocument, uiLocked, uiMenu, uiEntry (спойлери + tgCopyButton), покрокове
  створення (UI_DRAFT, ⏭/🎲), зміна/очищення полів, перенесення, категорії, генератор.
- core/vault.nx - крипта й дані: PBKDF2-SHA256 pbkdf2Native(600000, сіль 16 Б) ->
  32 Б -> enc=HMAC(k,"enc"), mac=HMAC(k,"mac"); cryptoSealText (ChaCha20+HMAC).
  Ключі: vault:meta {v,salt,iter,check}, vault:cats (шифр), vault:e:<id> (шифр).
  Ключі лише в пам'яті (V_ENC/V_MAC), V_ENTRIES/V_CATS розшифровані в пам'яті поки
  відкрито. 5 невдач -> пауза 900 с; бездіяльність 300 с -> закрито. Типи: site,
  bot, ftp, other. vaultGenerate - secureRandomBytes з відкиданням (без перекосу).
  vaultChangePassword - нова сіль, перешифрування всього. vaultBackup/ParseBackup/
  Restore (паролем бекапу, категорії об'єднуються за назвою, записи з тим самим id
  пропускаються).
- core/storage.nx - копія з Маяка (Upstash REST або data/vault.db).
- lib/telegram.nx, crypto.nx, bytes.nx - копії з NyxilumLang/lib.
- Dockerfile (NX_VERSION=v1.8.3), .env.example, run.sh, README.md.

Сховище
-------
Upstash Free дозволяє лише 1 базу -> Сейф у тій самій базі mayak з префіксом
vault: (усе зашифроване; ризик - лише стирання, тому бекапи).

Залежність
----------
nx >= v1.8.3: secureRandomBytes, pbkdf2Native (C#-двері з дозволу автора),
httpRequest зі своїм Content-Type (multipart). На 01.10.2026 NyxilumLang ще не
запушено і v1.8.3 не випущено - до того Docker-збірка на Render не підніметься.

Перевірка
---------
tests/vault_test.nx (локальна Release-збірка nx): перший запуск, слабкий/
неспівпадний пароль, створення FTP/сайту, HTML-екранування, спойлери, copy-кнопки,
"у сховищі немає відкритого тексту", категорії, пошук, зміна/очищення полів,
генератор, блокування, 5 невдач/пауза, автоблокування, бекап без відкритого тексту,
зміна майстер-пароля, відновлення старим паролем. Окремо main.nx з підробленим
httpRequest: чужий - 0 запитів; власник - deleteMessage + екран; секрет ховається
через 61 с; закриття через 5 хв; бекап -> sendDocument.
Живий тест у Telegram - за автором після деплою.


01.10.2026 - виправлення: vaultSortByTitle сортує ключі "назва(lower)\tid" вбудованим sort() (ordinal) - компаратор з < на рядках у VM падає ("Failed to compare two elements"). Тест: 3 записи в одній категорії. Запушено.
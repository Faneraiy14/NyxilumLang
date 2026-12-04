fl-launcher-code

Код FL Launcher — лаунчера Minecraft: збірки гри, ніки, косметика, моди FL Loader; тести.

(Перший абзац «що це» дописано 2026-11-25, щоб README одразу казав, що за проєкт; далі — як було, без змін.)



## 20.10.2026 — відгук Нікіти (5.53.0)
- Причина «нова збірка часто не запускається»: app.js createNewInstance() брав #ver.options[0], а в режимі versionListMode='mixed' нагорі снапшоти (26.4-snapshot-N). Тепер версія = перший type==='release' з lastVersionsData (запасна '1.21.11').
- Нік: налаштування nickMode ('global' типово | 'perInstance') + globalNick (config.js). core/nick.js effectiveNick(settings, inst): глобальний лише якщо режим global і нік ^[A-Za-z0-9_]{3,16}$, інакше нік збірки (наявні користувачі не помічають змін, поки не задали глобальний). Використовується в launcher.js (username для engine) і index.js startHubSession (прив'язка ніка в хабі). settings.html: розділ «👤 Нік у грі» з перевіркою формату. app.js applyNickField(): у глобальному режимі поле #user показує globalNick і disabled, readForm бере instOwnNick (власний нік збірки не перезаписується).
- core/instance-names.js pickName(existing): «Adjective Noun» з ~120x~120 англійських слів, без повторів серед наявних (без урахування регістру); IPC 'suggest-instance-name' (whitelist у preload).
- Тести test/nick-names.test.js; 81 тест. Наживо: 3 нові збірки (Starry Nebula, Happy Cliff, Bright Tundra) на 26.3; глобальний нік -> поле неактивне, нова збірка з ним, гра 26.3 запустилась із «Setting user: Nikita_77».
- Живі перевірки CDP: помічник тепер у ~/.cache/fl-launcher-dev/cdp.js (scratchpad регулярно очищається).

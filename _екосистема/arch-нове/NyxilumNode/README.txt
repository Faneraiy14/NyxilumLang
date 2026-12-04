NyxilumNode

Середовище виконання NyxilumLang поза браузером — те саме, що Node.js для JavaScript, тільки для власної мови.

(Перший абзац «що це» дописано 2026-11-25, щоб README одразу казав, що за проєкт; далі — як було, без змін.)



НОВЕ (22.09.2026): реліз v1.5.0 + виправлено гонку в sync-docs release.yml
-----------------------------------------------------------------------------------------------
Sviatoslav показав скріншот застарілого релізу "ArxLang v1.0.0" (усе ще
"Latest" на GitHub) у репозиторії NyxilumLang - виявилось, що це
осиротілий лишок з ЧАСІВ ДО переходу на цю саму схему (NyxilumNode -
окремий публічний реліз-репозиторій, NyxilumLang - лише вихідний код).
Сам Sviatoslav на момент розмови забув, що NyxilumNode взагалі існує.

Видалено застарілий реліз у NyxilumLang (`gh release delete v1.0.0`,
git-тег лишився - нешкідливо). Випущено новий, актуальний реліз тут -
`v1.5.0` (пуш тега, наявний `release.yml` сам зібрав усі 4 платформи) -
перший реліз, що включає весь нативний x86-компілятор NyxilumLang
(Фази N1-N11: побітові оператори, покажчикова арифметика, inline-asm,
8 перекладених модулів ядра NyxOS), хоча сама ЦЯ можливість (`nx
compile-native`) документована в README/GUIDE самого NyxilumLang, а не
тут - NyxilumNode лише пакує й розповсюджує вже готовий `nx`.

**РЕАЛЬНИЙ БАГ, знайдений на цьому ж релізі**: `sync-docs` job
(копіює GUIDE.md з NyxilumLang, комітить якщо змінився) провалилась з
"fetch first" - checkout цієї job стається на ПОЧАТКУ job'и, а
`git push origin HEAD:main` - лише В КІНЦІ (після 4 platform-збірок) -
якщо main тим часом посунувся, одна сліпа спроба push провалюється, і
GUIDE.md лишається несинхронізованим МОВЧКИ (сама job - failed, АЛЕ
реліз-артефакти з попередніх job вже опубліковані - легко не помітити
серед "зеленого" релізу). Виправлено: fetch+rebase перед КОЖНОЮ з 5
спроб push замість однієї сліпої (коміт `3cc12ab`, запушено). Перевірено
живцем: GUIDE.md на момент фіксу вже сам був актуальним (попередній
v1.4.1-реліз таки досяг push, хоч і пізніше очікуваного) - фікс написано
на майбутнє, наступний реліз (v1.6.0+) стане першою реальною перевіркою
retry-логіки живцем.

Sviatoslav попросив: після завершення фази NyxOS (за поточним планом
роботи) окремо приділити увагу самому NyxilumNode - обсяг ще не
уточнено.

30.09.2026 - реліз v1.6.0 (тег на 3cc12ab, зібрано з NyxilumLang 4f7134c): fromJson розшифровує \uXXXX, sort() без компаратора, стійкий tgPollLoop/tgGetUpdates у lib/telegram.nx. Усі 6 job зелені, включно з sync-docs (перший реліз після фіксу retry 3cc12ab; чи довелось реально ретраїти - не перевірялось). Скачаний Nx-linux-x64.tar.gz перевірено: `Nx --version` = v1.6.0, test_json_unicode_escape і test_sort_default проходять. Архів містить шляхи з "./" (./Nx) - для вибіркового tar-розпакування потрібно саме "./Nx". Першим споживачем релізу став mayak-bot (deploy.sh тягне Nx-linux-x64 з NX_VERSION=v1.6.0).

30.09.2026 - v1.6.1 (NX_HTTP_HOST для httpServer - Docker/Render) і v1.7.0 (tcp*-builtins; зібрано з NyxilumLang 2654a69, де lib/postgres.nx, lib/mysql.nx, lib/bytes.nx, lib/crypto.nx, lib/url.nx). Обидва релізи - усі job зелені; скачаний Nx-linux-x64 v1.7.0 перевірено (--version, tcpConnect до example.com). ⚠️ ПРОГАЛИНА (давня): архів релізу містить лише Nx + install-скрипт + README/GUIDE/LICENSE - теки lib/ (telegram, postgres, mysql, crypto...) у ньому НЕМАЄ, тож користувач релізу не може зробити import "lib/postgres.nx" без клону NyxilumLang. Кандидат на фікс - копіювати NyxilumLang/lib у publish-out у release.yml.

30.09.2026 - прогалину закрито: release.yml копіює NyxilumLang/lib у publish-out/lib (zip - Copy-Item -Recurse, tar.gz - cp -r), README/README.uk мають розділ "Стандартна бібліотека (lib/)" з прикладом import "lib/postgres.nx" і попередженням про вибірковий import (коміт 37a6f15). Реліз v1.7.1 - усі job зелені; перевірено: Nx-linux-x64.tar.gz містить ./lib/{mysql,postgres,crypto,telegram,...}.nx, Nx-win-x64.zip теж має lib; локальна імітація (релізний Nx v1.7.0 + скопійована lib/) - import crypto/postgres працює.

14.10.2026 - реліз v1.9.0 (тег на 1b78a32, зібрано з NyxilumLang c3148ee і NyxilumIDE 6e9ff8e): release.yml чекаутить Faneraiy14/NyxilumIDE (публічне репо) і кладе в архів теку ide/ (src, examples без .gen, README, LICENSE, ПОСІБНИК.md) - запуск `nx ide` (Nx.cs RunIde шукає $NX_IDE_HOME/src/ide.nx, потім ide/src/ide.nx поруч з ProcessPath; обгортки install-nx запускають exe з розпакованої теки, тож ide/ знаходиться). Додано -p:PublishReadyToRun=true (старт hello 213 -> ~145 мс, компіляція IDE 384 -> 236 мс; архів linux ~36 МБ, win zip ~52 МБ). Усі job зелені (4 платформи + sync-docs). Скачаний Nx-linux-x64.tar.gz перевірено: --version v1.9.0, `nx ide` у headless стартує й копіює examples/привіт.nx, бенчмарк 1147 мс. Nx-win-x64.zip містить ide/ (перевірено списком файлів; живцем на Windows - ще ні, Святослав перевірить у друга). README/README.uk - розділ "Nx IDE".

[2026-10-14] Релізи v1.10.0 і v1.10.1
- release.yml (8a6c5c1): в архів ide/ тепер копіюється й NyxilumIDE/extensions (вбудоване розширення Anylint) - і в PowerShell-кроці (Windows), і в bash (Linux/Mac).
- v1.10.0: Nx IDE - мої блоки, код->блоки, F12/F2, розділений редактор, термінал, розширення + Anylint, git, згладжені шрифти Noto (власний TTF-растеризатор у мові), теми, масштаб, анімації, перетягування, сесія, великі файли. Нотатки релізу українською (gh release edit після create-release; workflow сам створює реліз з --generate-notes).
- v1.10.1: виправлення голого return у мові (тег на тому ж коміті NyxilumNode - workflow бере NyxilumLang/NyxilumIDE з main на момент збірки).
- На main періодично з'являються автокоміти "Автосинхронізація GUIDE.md" - перед push робити pull --rebase.

[2026-10-15] Інсталятори й update-self - реліз v1.10.3
- installer/nyx.iss (Inno Setup 6, UTF-8 з BOM): PrivilegesRequired=lowest ({autopf} = %LOCALAPPDATA%\Programs\Nyx - щоб nx update-self міг писати), українська + англійська, задачі desktopicon/addtopath (HKCU Environment Path, прибирається при видаленні), ярлики Nx.exe ide (runminimized - консоль не висить), [Run] postinstall, UninstallDelete Nx.exe.old. У release.yml: choco install innosetup, ISCC /DMyVersion /DSrcDir /O -> Nx-win-x64-setup.exe.
- installer/build-deb.sh (umask 022, chmod go-w): /opt/nyx, /usr/bin/nx -> /opt/nyx/Nx, /usr/share/applications/nx-ide.desktop, іконка hicolor 256; Depends libc6, libx11-6; dpkg-deb --root-owner-group -> Nx-linux-x64.deb.
- installer/build-pkg.sh: /usr/local/nyx + /usr/local/bin/nx, pkgbuild (unsigned) -> Nx-osx-<arch>.pkg.
- install.sh (корінь): curl | bash, releases/latest/download/Nx-<rid>.tar.gz -> ~/.nyx (ide/src, examples, extensions, lib замінюються), ~/.local/bin/nx, на Linux .desktop у меню й на робочому столі, PATH у ~/.bashrc/.zshrc.
- release.yml: assets.txt (список файлів на завантаження; bash-крок upload і на Windows, tr прибирає \r і BOM від Out-File), інсталятори з continue-on-error (архів однаково в релізі), NyxilumIDE/assets -> ide/assets, README.uk.md і GUIDE.uk.md - в архівах, sync-docs синхронізує й GUIDE.uk.md.
- Пастка: у NyxilumIDE .gitignore має *.png (скриншоти тестів) - assets/icon.png додано винятком !assets/*.png; без нього .deb падав (cp: cannot stat icon.png).
- README.md/README.uk.md: розділ встановлення (setup.exe, .deb, curl, .pkg, вручну), оновлення nx update-self, що вміє Nx IDE; прибрано застаріле «графіка лише на Windows».
- Windows-інсталятор зібрано в CI, але на справжній Windows ще не запускали.

[2026-10-15] Сумісність з окремою Nx IDE (43136d7)
- installer/build-deb.sh: ярлик nyxilum-node-ide.desktop («Nx IDE (NyxilumNode)», іконка nyxilum-node.png) - інші назви файлів, ніж у пакеті nx-ide окремої програми, тож обидва .deb ставляться разом.
- Окрема програма Nx IDE тепер має свої релізи в Faneraiy14/NyxilumIDE (NxIDE-win-x64-setup.exe, NxIDE-linux-x64.deb); NyxilumNode лишається мовою + `nx ide`.
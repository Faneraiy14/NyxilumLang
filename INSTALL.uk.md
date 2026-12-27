# Встановлення NyxilumLang

*[English](INSTALL.md)*

Два способи. Перший — для будь-кого, .NET не потрібен. Другий — якщо хочеш
працювати з вихідним кодом самої мови. Обидва працюють однаково на Windows,
Linux і Mac.

## Спосіб 1 — готовий реліз (рекомендовано)

**Windows** — скачай [`Nx-win-x64-setup.exe`](https://github.com/Faneraiy14/NyxilumNode/releases/latest/download/Nx-win-x64-setup.exe)
і натискай «Далі». **Ubuntu / Debian** — [`Nx-linux-x64.deb`](https://github.com/Faneraiy14/NyxilumNode/releases/latest/download/Nx-linux-x64.deb).
**Будь-який Linux чи Mac** — однією командою, без sudo:

```bash
curl -fsSL https://raw.githubusercontent.com/Faneraiy14/NyxilumNode/main/install.sh | bash
```

Відкрий **новий** термінал і перевір: `nx --version`. Середовище з блоками й кодом — `nx ide`,
оновлення — `nx update-self` (якщо ставив пакетом `.deb` чи `.pkg` — новим пакетом).

**Вручну, без інсталятора.** На [сторінці випуску](https://github.com/Faneraiy14/NyxilumNode/releases/latest) є архіви
`nx-win-x64.zip`, `nx-linux-x64.tar.gz`, `nx-linux-arm64.tar.gz`, `nx-osx-arm64.tar.gz`, `nx-osx-x64.tar.gz`: розпакуй у
будь-яку теку й запусти звідти `install-nx.ps1` (Windows: права кнопка → «Запустити за допомогою PowerShell») чи
`bash install-nx.sh` (Linux/Mac). Якщо PowerShell не дозволяє скрипти:
`Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass`, потім ще раз.

### Якщо Windows показала «Windows захистила ваш ПК»

Інсталятор не підписаний платним сертифікатом, тому SmartScreen може
насторожитись при першому запуску. Натисни дрібне посилання **«Докладніше»**
зверху вікна, потім **«Виконати все одно»**.

## Спосіб 2 — з вихідного коду

Цей спосіб збирає заморожену C#-реалізацію (`src/`). Новий `nx` збирається з джерел
без .NET — див. [«Швидкий старт»](README.uk.md#швидкий-старт) у README.

Потрібен [.NET SDK 10](https://dotnet.microsoft.com/download) — сам SDK
крос-платформний, встановлюється так само на Windows, Linux і Mac.

```bash
git clone https://github.com/Faneraiy14/NyxilumLang.git
cd NyxilumLang
dotnet build src/NyxilumLang -f net10.0 -p:EnableWindowsTargeting=true
```

(csproj мультитаргетить `net10.0-windows;net10.0` — на Linux/Mac без
`-f net10.0 -p:EnableWindowsTargeting=true` збірка впаде з NETSDK1100.)

Далі — той самий скрипт встановлення, що й у Способі 1, лежить прямо в
корені репозиторію й сам знаходить щойно зібраний бінарник:

```powershell
# Windows
powershell -ExecutionPolicy Bypass -File install-nx.ps1
```

```bash
# Linux/Mac
bash install-nx.sh
```

Далі те саме — нове вікно термінала, `nx --version`.

Перезбереш проєкт (`dotnet build`) — команда `nx` підхопить нову версію
сама, без повторного запуску скрипта встановлення.

Графіка (`createCanvas` тощо) працює лише на Windows — усередині Windows
Forms, якого поза Windows не існує. GUI (`guiWindow` тощо) на Linux/Mac
працює через власну реалізацію на X11. Решта мови
(компілятор, VM, майже вся стандартна бібліотека) працює однаково на всіх
трьох платформах.

## Перша програма

Створи файл `hello.nx`:

```nx
func main() {
    print("Привіт, NyxilumLang!")
}
```

Запусти:

```bash
nx hello.nx
```

## Бібліотеки

```bash
nx install owner/repo
```

Тягне публічний GitHub-репозиторій із `main.nx` у корені. Подробиці —
у розділі [«Менеджер пакетів»](README.md#менеджер-пакетів) головного README.

## Якщо щось не працює

| Проблема | Причина |
|---|---|
| `nx` не розпізнається як команда | Термінал відкрито до встановлення — закрий і відкрий новий |
| `dotnet build` каже, що SDK не знайдено | .NET SDK не встановлений або треба перезапустити термінал після встановлення |
| SmartScreen блокує запуск (Windows) | Нормально для непідписаних `.exe` — «Докладніше» → «Виконати все одно» |
| Скрипт відмовляється запускатись у PowerShell | `Set-ExecutionPolicy -Scope Process -ExecutionPolicy Bypass`, потім спробуй ще раз |
| `bash install-nx.sh` каже "не знайдено" | Бінарник не поруч зі скриптом і не зібраний — див. Спосіб 1, «Вручну», або Спосіб 2 |

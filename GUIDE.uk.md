
# NyxilumLang: Посібник користувача

*[English](GUIDE.md)*

NyxilumLang - це потужна, але проста мова програмування, створена для навчання та швидкої розробки.

## Основний синтаксис

### Змінні
Використовуйте `var` для оголошення змінних.
```nx
var x = 10
var name = "Nyxilum"
var isCool = true
var nothing = null       // isNull(nothing) -> true
```

### Рядки та інтерполяція
Конкатенація через `+` працює з будь-яким типом — число/bool/null самі
приводяться до рядка:
```nx
var вік = 20
print("Мені " + вік + " років")   // Мені 20 років
```

Для складніших рядків зручніша інтерполяція `${вираз}` — усередині може
бути будь-який вираз NyxilumLang (змінна, арифметика, виклик функції):
```nx
var імя = "Аня"
var вік = 20
print("Привіт, ${імя}! Тобі ${вік} ${вік + 1 - 1} років.")
print("Подвоєне: ${вік * 2}")
```
Це не окрема сутність рантайму — компілятор розгортає `"a${b}c"` у
звичайне `"a" + b + "c"` ще на етапі лексера, тому працює скрізь, де й
`+`, без жодних обмежень.

Щоб `${` не вважався початком інтерполяції, а лишився звичайним
текстом — заекрануй символ долара: `\${`.
```nx
print("Ціна: \${не інтерполяція}")   // Ціна: ${не інтерполяція}
```

Рядки порівнюються `<`, `>`, `<=`, `>=` за кодами символів Unicode
(побайтово в UTF-8, як `strcmp`): великі латинські менші за малі,
латиниця менша за кирилицю, `"10" < "9"`. Рядок з числом порівнюється
як числа (`"5" < 10`).
```nx
print("яблуко" < "ящик")   // True
```

### Функції
Функції оголошуються за допомогою `func`. Точка входу - функція `main`.
```nx
func add(a, b) {
    return a + b
}

func main() {
    var result = add(5, 10)
    print("Результат: " + result)
}
```

`func` можна оголосити й усередині іншої функції — видима лише в межах
"батька" (лексично, як у більшості мов): однакова назва в різних
"батьках" не конфліктує, кожен викликає свою. Це не замикання — вкладена
функція не бачить локальних змінних "батька"; для захоплення оточення
потрібна анонімна лямбда (`var f = func() {...}`, розділ нижче).

```nx
func outer() {
    func inner(x) {
        return x * 2
    }
    return inner(21)
}
print(outer()) // 42
```

Аргументів має бути рівно стільки, скільки параметрів: для виклику за назвою це перевіряє компілятор
(«Функція 'add' чекає 2 арг., а передано 1»), для лямбди, методу й функції-значення - виклик під час роботи
(«Лямбда чекає 1 арг., а передано 2»). Виняток - функція-значення зовсім без параметрів: їй можна дати
аргументи, вона їх не бачить, тож обробник, якому подія не потрібна, пишуть просто `func() { ... }`.

Змінна чи параметр ближчі за функцію з тією самою назвою: `f(x)` у `func apply(f, x)` викликає параметр `f`,
навіть якщо в програмі є своя `func f`.

Значення `return` - лише в тому ж рядку: `return` і вираз з нового рядка - це голий `return`, а код
нижче вже не виконується (Anylint позначить його як мертвий).

### Управляючі конструкції
```nx
if (x > 0) {
    print("Додатне")
} else {
    print("Від'ємне або нуль")
}

for i in 0..5 {
    print(i)
}

for item in [10, 20, 30] {
    print(item)     // ітерація по елементах масиву (без ручного індексу)
}

while (x > 0) {
    print(x)
    x = x - 1
}
```

Межі `for i in від..до` обчислюються один раз, перед першим кроком: якщо `до` - це `len(a)`, а тіло додає чи
прибирає елементи, кількість кроків не зміниться. Коли межа має рухатися, підійде `while i < len(a)`.

`a[i] += x` (і `-=`, `*=`, `/=`, `++`, `--`) обчислює ціль один раз: `a[next()] += 1` викликає `next` один раз.

Індекс можна писати й одразу після літерала: `"0123456789abcdef"[n % 16]`, `["ні", "так"][i]` - дужка впритул. Через пробіл чи з нового рядка це вже наступне значення: коми в переліках необов'язкові, тож `[[1, 2] [3, 4]]` - два масиви, а `[[1, 2][1]]` - одне число. Те саме діє й далі в такому ланцюжку: `["аб"[0] [1]]` - два значення. А коли починається з імені, виклику чи `(...)`, пробіл нічого не значить: `[x [1]]` - це `[x[1]]`.

Число `0x...` - до 64 біт (16 значущих цифр), більше - помилка.

### Структури та Методи
```nx
struct Point {
    x: i32
    y: i32
}

func Point.move(dx, dy) {
    self.x = self.x + dx
    self.y = self.y + dy
}

func main() {
    var p = Point { x: 10, y: 20 }
    p.move(5, 5)
    print(p.x) // 15
}
```

Поля структури обов'язково з типом (`x: i32`, не просто `x`), метод —
`func Структура.метод(...)` окремо від оголошення `struct`, доступ до
поточного екземпляра — `self`, не `this`.

### Перевантаження операторів
Структура може визначити власні `+ - * / %`, унарний `-` і `== !=` — методами з назвою `operator<знак>`:

```nx
struct Гроші {
    коп: f64
}
func Гроші.operator+(o) { return Гроші { коп: self.коп + o.коп } }
func Гроші.operator*(k) { return Гроші { коп: self.коп * k } }
func Гроші.operator-() { return Гроші { коп: -self.коп } }   // унарний мінус - без параметрів
func Гроші.operator==(o) { return structName(o) == "Гроші" && self.коп == o.коп }
func Гроші.operator!=(o) { return !(self == o) }

func main() {
    var ціна = Гроші { коп: 250 }
    print((ціна * 3 + ціна).коп)   // 1000
}
```

- Метод викликається, коли **лівий** операнд — структура: `v * 2` працює, `2 * v` — помилка з підказкою (для `-` і `/` обмін місцями дав би інший результат).
- Бінарний оператор приймає рівно 1 параметр; правий операнд може бути будь-чим — перевіряй сам (`isNumber(o)`, `structName(o)`).
- Без `operator==` структури порівнюються, як і раніше, за посиланням; `== null` / `!= null` метод не викликає.
- Оператори успадковуються (`extends`), як і решта методів. `structName(v)` — ім'я структури значення або `null`.
- Метод на результаті виразу в дужках теж працює: `(a + b).length()`.
- Нативні бекенди (`compile-native`) перевантаження поки не підтримують — лише VM (`nx`, `nyxvm`).

### Успадкування (extends, super)
```nx
struct Animal {
    name: string

    func speak() {
        print(self.name + " видає якийсь звук.")
    }

    // self.speak() тут знайде найбільш ПОХІДНЕ перевизначення —
    // поліморфізм: диспетчеризація завжди йде за РЕАЛЬНИМ типом self,
    // а не за тим, де саме оголошений метод, що його викликає.
    func introduce() {
        print("Це " + self.name + ".")
        self.speak()
    }
}

struct Dog extends Animal {
    func speak() {
        super.speak()          // виклик батьківської реалізації
        print(self.name + " гавкає: Гав!")
    }
}

func main() {
    var dog = Dog { name: "Рекс" }
    dog.introduce()
    // Це Рекс.
    // Рекс видає якийсь звук.
    // Рекс гавкає: Гав!
}
```

`extends Батько` дає структурі доступ до всіх методів предка (і предків
предка — ланцюжок необмежений), яких вона сама не перевизначає. Перевизначений
метод повністю замінює батьківський для екземплярів дочірньої структури;
`super.метод(...)` усередині перевизначення викликає САМЕ батьківську
реалізацію, минаючи перевизначення (інакше вийшла б нескінченна рекурсія).

Чого свідомо НЕМАЄ (щоб не роздувати мову): модифікаторів доступу
(`private`/`public` — усі поля й методи публічні), множинного успадкування,
абстрактних структур/інтерфейсів. Поля предка й нащадка — просто ключі
одного словника, окремого оголошення "успадкованих полів" не існує:
`Dog { name: "Рекс" }` уже отримує все, чого очікують і власні методи Dog,
і успадковані від Animal.

### Обробка помилок (try/catch/throw)
```nx
func riskyDivide(a, b) {
    if b == 0 {
        throw "Ділення на нуль!"
    }
    return a / b
}

func main() {
    try {
        var r = riskyDivide(10, 0)
    } catch (e) {
        print("Спіймано: " + e)
    }
}
```
`try`/`catch` перехоплює як явний `throw`, так і внутрішні помилки VM (вихід за межі масиву, помилки нативних функцій тощо) — програма не падає, а виконання продовжується з catch-блоку.

### Мапи/словники
```nx
var ages = newMap()
mapSet(ages, "Святослав", 14)
print(mapGet(ages, "Святослав"))       // 14
print(mapHas(ages, "Богдан"))          // false
mapRemove(ages, "Святослав")
var keys = mapKeys(ages)
```
Мапа — окремий тип від `struct` (`typeOf()` повертає `"map"`), ключем може бути число, рядок або bool.

### Функції як значення та замикання
```nx
func square(x) { return x * x }

func apply(fn, x) { return fn(x) }

func main() {
    print(apply(square, 5))              // 25 - іменована функція як значення

    var double_ = func(x) { return x * 2 }
    print(double_(21))                   // 42 - анонімна функція (лямбда)

    var makeAdder = func(n) {
        return func(x) { return x + n }  // замикання - захоплює n
    }
    var add5 = makeAdder(5)
    print(add5(10))                      // 15
}
```
Замикання захоплюють значення зовнішніх змінних **копією в момент створення** лямбди (не живим посиланням) — зміна зовнішньої змінної після створення лямбди на неї не впливає.

### Модулі (import)
```nx
// math_helpers.nx
func square(x) { return x * x }
```
```nx
// main.nx
import "math_helpers.nx"

func main() {
    print(square(5))   // 25
}
```
Шлях в `import` — відносно файлу, що імпортує. Циклічні та повторні імпорти безпечні (кожен файл обробляється один раз). `import` пишуть на верхньому рівні файлу: усередині `if`, циклу чи функції — помилка компіляції.

Функції й змінні, які модуль оголосив через `var`, видно в усій програмі. А змінна циклу `for` чи `catch` верхнього рівня — лише у своєму файлі: цикл у модулі не зіпсує однойменної змінної там, де його імпортували.

Вибірковий import — тягне перелічені функції/структури/глобальні змінні (разом з тим, що вони самі використовують), а не весь файл:
```nx
import "math_helpers.nx" { square }

func main() {
    print(square(5))   // 25 - cube() з того ж файлу лишається неімпортованим
}
```
Методи названої структури підтягуються автоматично разом з нею. Якщо переліченого імені нема у файлі — помилка одразу при запуску (ще до виконання коду). Функції з іменем на `_` (напр. `_helper`) вважаються приватними хелперами модуля й тягнуться завжди, навіть якщо їх не перелічено — так публічна функція з того ж файлу може викликати свій внутрішній хелпер незалежно від того, що саме імпортує викликач.

### Функції програми-господаря (`extern func`)
Коли мову вбудовано в програму на C/C++ через `nyxvm` ([nyxvm/README.md](nyxvm/README.md)), частину функцій дає сама програма. Скрипт оголошує їх без тіла:
```nx
extern func малюватиКуб(вікно, кут)
```
Зазвичай такі оголошення програма постачає окремим модулем, і скрипт (мод) просто пише `import "вікно"`; компілятор шукає модуль у `nx_modules/` і в теках зі змінної `NX_PATH`. Кількість аргументів перевіряє компілятор, а `nyxvm` ще при завантаженні звіряє кожну `extern`-функцію з тими, що зареєструвала програма, — без збігу скрипт не стартує. У `nx` (C#-VM) такої функції нема: виклик дає помилку «extern-функцію дає програма-господар».

### Стандартна бібліотека (`lib/`)
У теці `lib/` в корені репозиторію лежать готові `.nx`-модулі — підключаються звичайним `import` за відносним шляхом (`../lib/...` з файлу в `tests/`, або `lib/...`, якщо скрипт лежить поруч із самою `lib/`).

Вибірковий `import "lib/x.nx" { a, b }` вливає перелічені імена разом з усім, від чого вони залежать (функції, які вони викликають, глобальні змінні, структури, а також потрібне з модулів, які імпортує сам модуль) - і нічого зайвого:

- **`lib/datetime.nx`** — арифметика дат з правильними високосними роками (алгоритм Говарда Гіннанта, чиста NyxilumLang): `daysFromCivil(y,m,d)`/`civilFromDays(z)` (дата <-> днів від епохи), `isLeapYear(y)`, `dayOfWeek(y,m,d)` (0=неділя), `dayName(weekday)`, `addDays(y,m,d,n)`, `diffDays(y1,m1,d1,y2,m2,d2)`, `formatDate(y,m,d)`, `parseDate(s)`, `todayCivil()`.
- **`lib/args.nx`** — аргументи командного рядка: `argsParse(scriptArgs())` без опису (`--x=v`, `--x`, `--no-x`, `-abc`, `--`; позиційні — під ключем `"_"`) або `argsParseSpec(argv, spec)` з описом `argsOpt(назва, коротка, тип, типове, підказка)`, де тип — `"bool"`, `"string"`, `"int"` чи `"list"` (`--out file`, `-o file`, `-ofile`, `-vq`; зрозумілі помилки через throw), і `argsHelp(spec, usage)` — текст довідки.
- **`lib/csv.nx`** — CSV за RFC 4180 (поля в лапках із роздільником, переносом і `""`; кінець рядка `\n` чи `\r\n`): `csvParse(text, sep)` (масив рядків), `csvParseObjects(text, sep)` (мапи за рядком-заголовком), `csvStringify(rows, sep)`.
- **`lib/ini.nx`** — файли INI: `iniParse(text)` (секція -> ключ -> значення; ключі до першої секції — у `""`), `iniGet(ini, секція, ключ, типове)`, `iniStringify(ini)`. Значення без лапок — до кінця рядка (коментарів у кінці рядка нема, бо `;` і `#` бувають в URL і паролях); у лапках — екранування `\"`, `\\`, `\n`, `\t`.
- **`lib/random.nx`** — випадкові числа із seed, однакові на кожній машині й у кожній реалізації nx (комбінований LCG Л'Екюєра; не для криптографії): `rngNew(seed)`, `rngNext(r)` у [0,1), `rngInt(r, lo, hi)` включно, `rngFloat(r, a, b)`, `rngBool(r, p)`, `rngChoice(r, arr)`, `rngShuffle(r, arr)`, `rngGauss(r, mean, sd)`.
- **`lib/noise.nx`** — шум Перліна («покращений шум» Кена Перліна, відтворюваний за seed): `noiseNew(seed)`, `noise2(n, x, y)`, `noise3(n, x, y, z)`, `noiseFbm2(n, x, y, octaves, lacunarity, gain)`.
- **`lib/mat4.nx`** — матриці 4x4 для 3D, за стовпцями (одразу для шейдерів): `mat4Identity()`, `mat4Translate/Scale(v)`, `mat4RotateX/Y/Z(a)`, `mat4FromQuat(q)`, `mat4Perspective(fovY, aspect, near, far)`, `mat4Ortho(...)`, `mat4LookAt(eye, target, up)`; `a * b`, `m * vec3`, `m.transformDir(v)`, `m.inverse()`, `m.transpose()`, `m.determinant()`, `m.toArray()`. Підключає `vec`.
- **`lib/set.nx`** — множини чисел/рядків/bool: `setNew()`, `setOf(arr)`, `setAdd`, `setRemove`, `setHas`, `setSize`, `setValues`, `setUnion`, `setIntersect`, `setDiff`, `setIsSubset`, `setEquals`, `setClear`.
- **`lib/pqueue.nx`** — черга з пріоритетом (двійкова купа, найменший пріоритет першим, за рівних — у порядку додавання): `pqNew()`, `pqPush(q, елемент, пріоритет)`, `pqPop(q)`, `pqPeek(q)`, `pqPeekPriority(q)`, `pqSize(q)`, `pqEmpty(q)`.
- **`lib/uuid.nx`** — `uuid4()` (випадковий, з криптографічного джерела), `uuidIsValid(s)`, `uuidNil()`.
- **`lib/gzip.nx`** — стиснення, написане на самій мові, байти — масив 0..255: `gzipCompress(bytes)`/`gzipDecompress(bytes)` (кілька членів, CRC і розмір перевіряються), `zlibCompress`/`zlibDecompress` (потік усередині PNG; Adler-32 перевіряється), `deflateRaw`/`inflateRaw`, `crc32(bytes)`, `crc32Update(crc, bytes, from, to)`, `adler32(bytes)`. Зіпсовані чи обрізані дані, зайві байти після потоку й байти поза 0..255 — помилка; розпаковане типово не більше 64 МБ (`gzipSetMaxOutput(n)`), щоб крихітна «бомба» не з'їла гігабайти. Стискає приблизно як zlib рівня 6; в інтерпретаторі ~90–180 КБ/с стиснення, ~0,3–0,7 МБ/с розпакування (заміряно на тексті).
- **`lib/png.nx`** — читання й запис PNG на самій мові (поверх `gzip`): `pngDecode(bytes)`/`pngLoad(path)` -> `Image { width, height, pixels }` (pixels — плаский RGBA, по 4 числа 0..255 на піксель, згори вниз) для будь-якого стандартного PNG — сірий/RGB/палітра, з альфою чи без, 1–16 біт (16 -> старший байт), черезрядковий, `tRNS`; `pngEncode(img)`/`pngSave(path, img)` (RGBA або RGB, якщо все непрозоре; найкращий фільтр для кожного рядка); `imageNew(w, h)`, `imageGet(img, x, y)` -> `[r, g, b, a]`, `imageSet(img, x, y, r, g, b, a)`. До 16 млн пікселів. Кодування в інтерпретаторі повільне: ~10–25 с на 512x512 (декодування ~2–4 с). Зіпсований файл (CRC, обрізаний, невідомий критичний блок) — помилка.
- **`lib/wav.nx`** — читання й запис WAV: `wavDecode(bytes)`/`wavLoad(path)` -> `Sound { rate, channels, bits, isFloat, samples }` (samples — числа -1..1, канали перемежовані) для PCM 8/16/24/32, float 32/64 і `WAVE_FORMAT_EXTENSIBLE`; `wavEncode(snd)`/`wavSave(path, snd)` за `bits`/`isFloat` (цілі — округлення до парного, обрізання до -1..1); `soundNew(rate, channels, frames)` (тиша, 16 біт). Ціле <-> число — `v / 2^(bits-1)`, тож туди й назад без втрат.
- **`lib/timers.nx`** — цикл подій в одному потоці: `loopNew()` (справжній час) або `loopNewVirtual()` (віртуальний час одразу стрибає до наступної події — для тестів і симуляцій), `after(lp, ms, fn)`, `every(lp, ms, fn)`, `cancel(lp, id)`, `task(lp, fn)` — задача-корутина, що спить через `taskSleep(ms)` / `taskYield()`, поки працюють інші таймери; `loopRun(lp)`, `loopRunFor(lp, ms)` (рівно `ms`; зручно як крок кадру), `loopStop`, `loopNow`, `loopPending`. Колбек отримує свій id (`every` може себе скасувати). Події одного часу — у порядку додавання; помилка в колбеку виходить з `loopRun`. Увага: лямбди захоплюють змінні за значенням — спільний стан тримай у масиві чи мапі.
- **`lib/nyxbus.nx`** — Nyx-шина: локальні події й команди між програмами одного користувача через файли в теці лише для власника (порту нема, тож веб-сторінка чи інший користувач не напишуть; працює в будь-якому `nx`). `nyxbusListen(name, title, events, commands)` → h (events: теми `"game.started"`, префікси `"game.*"` чи `"*"`; commands: назви команд, які програма приймає), `nyxbusPoll(h)` → нові листи, найстаріші першими, до 50 (кожен прочитаний файл видаляється; чужа версія, прострочені, завеликі й непрохані відкидаються), `nyxbusEvent(from, topic, data)` → скільки слухачів отримали (0 — ніхто не слухає, не помилка), `nyxbusEventTtl(from, topic, data, ttlSec)`, `nyxbusCommand(from, to, command, data)` → `true`, якщо слухач оголосив цю команду, `nyxbusListeners()`, `nyxbusStop(h)`, `nyxbusLastError()`, `nyxbusSetDir(path)` (тести). Тека: `NYX_BUS`, інакше `~/.local/share/nyx/bus`, на Windows `%LOCALAPPDATA%/nyx/bus`. Лист — `{"nyxb": 1, "kind": "event"|"command", "from", "topic"|"command", "id", "at", "ttl", "data"}` до 16 КБ; `from` — те, що відправник сам про себе сказав, тож `data` слухач перевіряє сам. Контракт для інших мов: `NYXBUS.md`.
- **`lib/log.nx`** — логування: `logNew(name)`, `logDebug/logInfo/logWarn/logError(lg, msg)` і `...With(lg, msg, мапа_полів)`, `logLevel(lg, "debug"|"info"|"warn"|"error"|"off")`, `logToFile(lg, path)`, `logToConsole`, `logJson(lg, true)` (кожен запис — один валідний JSON-рядок), `logClock(lg, fn|null)`, `logCapture` + `logLines` для тестів. Переноси й керівні символи екрануються: запис — завжди один рядок, підробити його не вийде.
- **`lib/path.nx`** — шляхи як рядки (файлову систему не чіпає; у результатах `/`, на вході приймає й `\`; розуміє віндовські `C:/a` і `/C:/a`): `pathJoin(a, b)`, `pathJoinAll(parts)`, `pathIsAbs(p)`, `pathBase(p)`, `pathDir(p)`, `pathExt(p)`, `pathStem(p)`, `pathWithExt(p, ext)`, `pathSplit(p)`, `pathNormalize(p)` (прибирає `.` і `..` як текст), `pathRelative(from, to)`.
- **`lib/files.nx`** — відомості про файл і обхід дерева без переходу за посиланнями (лише `nx`; Linux, Windows, macOS): `pathInfo(path)` → `{size, isDir, isLink, modified}` чи `null` (посилання не розкривається, `modified` — мс від 1970), `walkTree(root, func(path, info) {...})` — для теки `false` означає «не заходити», `dirSize(path)` — байти всіх файлів усередині, `fileDigest("SHA-256", path)` і `fileDigestHead(alg, path, n)` — хеш файла будь-якого розміру шматками (для пошуку дублікатів; ще `"SHA-384"`, `"SHA-512"` і `"SHA-1"` — лише для звірки з чужими маніфестами, як у Minecraft). Для лічильників місця й чистильників; у пісочниці — лише в робочій теці.
- **`lib/strings.nx`** — `capitalize(s)`, `titleCase(s)`, `isBlank(s)`, `isEmpty(s)`, `padLeft(s, len, ch)`, `padRight(s, len, ch)`, `countOccurrences(s, sub)`.
- **`lib/collections.nx`** — `range(n)`, `rangeFrom(start, end)`, `sum(arr)`, `first(arr)`, `last(arr)`, `flatten(arr)` (один рівень), `zip(arr1, arr2)`, `chunk(arr, size)`, `count(arr, fn)`, `find(arr, fn)` (перший збіг або `null`), `findIndex(arr, fn)` (індекс першого збігу або `-1`), `every(arr, fn)`, `some(arr, fn)`.
- **`lib/testing.nx`** — `assertTrue(cond, msg)`, `assertFalse(cond, msg)`, `assertEqual(actual, expected, msg)`, `assertThrows(fn, msg)`. Провал — звичайний `throw`, тож або лови його `try/catch` сам, або лишай непійманим, щоб процес впав з ненульовим кодом (зручно для CI).
  ```nx
  import "lib/testing.nx" { assertEqual }

  func main() {
      assertEqual(2 + 2, 4, "2+2 має дорівнювати 4")
      print("тест пройдено")
  }
  ```
- **`lib/http_client.nx`** — обгортка над `httpGet`/`httpPost`/`httpRequest` з автоматичною JSON-серіалізацією (у дусі Python-бібліотеки `requests`): `getJson(url)`, `postJson(url, data)`, `requestJson(url, method, data)` (`data` — мапа/масив або `null`), `requestStatus(url, method, data)` — лише код статусу.
  ```nx
  import "lib/http_client.nx" { postJson }

  func main() {
      var data = newMap()
      mapSet(data, "name", "Святослав")
      var response = postJson("https://httpbin.org/post", data)
      print(toJson(response))
  }
  ```
- **`lib/telegram.nx`** — обгортка над [Telegram Bot API](https://core.telegram.org/bots/api) (звичайний HTTPS+JSON, без WebSocket - тому повністю реалізований на самій NyxilumLang): `tgGetMe(token)`, `tgSendMessage(token, chatId, text)`, `tgGetUpdates(token, offset)`, `tgMessageText(update)`, `tgChatId(update)`, і блокуючий `tgPollLoop(token, handler)` для готового бота одним викликом. Токен читай через `osEnv("TELEGRAM_BOT_TOKEN")`, ніколи не хардкодь у скрипті. Повний робочий приклад ехо-бота: `programs/telegram_echo_bot.nx`. Inline-кнопки: `tgButton(text, data)`, `tgSendMessageWithButtons(token, chatId, text, rows)` (rows - масив рядків кнопок), натискання приходить як `callback_query` - `tgCallbackData(update)`, `tgCallbackMessageId(update)`, обов'язково `tgAnswerCallback(token, tgCallbackId(update), null)`; `tgEditMessage(token, chatId, messageId, text, rows)` міняє повідомлення на місці (меню без спаму). `tgPollLoopWithTick(token, handler, onTick)` - як `tgPollLoop`, плюс `onTick()` щонайменше раз на ~30 с (нагадування, розсилки).
  ```nx
  import "lib/telegram.nx" { tgPollLoop, tgMessageText, tgChatId, tgSendMessage }

  func main() {
      var token = osEnv("TELEGRAM_BOT_TOKEN")
      tgPollLoop(token, func(update) {
          var text = tgMessageText(update)
          if !isNull(text) {
              tgSendMessage(token, tgChatId(update), "Ехо: " + text)
          }
      })
  }
  ```
- **`lib/discord.nx`** — мінімальний [Discord Gateway](https://discord.com/developers/docs/topics/gateway)-клієнт: `dSendMessage(token, channelId, text)` (REST), і блокуючий `dPollLoop(token, intents, handler)` — сам робить handshake (Hello -> Identify -> heartbeat за розкладом сервера) через нативний `wsConnect`/`wsSend`/`wsReceive`, `handler(eventName, data)` викликається на кожну подію (`"MESSAGE_CREATE"`, `"READY"` тощо). На розрив з'єднання сервером (напр. невірний токен - код 4004) виходить з циклу з чітким повідомленням, а не зависає чи падає. Токен - через `osEnv("DISCORD_BOT_TOKEN")`. Повний приклад: `programs/discord_echo_bot.nx`.
  ```nx
  import "lib/discord.nx" { dPollLoop, dSendMessage }

  func main() {
      var token = osEnv("DISCORD_BOT_TOKEN")
      dPollLoop(token, 37377, func(eventName, data) {
          if eventName == "MESSAGE_CREATE" {
              dSendMessage(token, mapGet(data, "channel_id"), "Ехо: " + mapGet(data, "content"))
          }
      })
  }
  ```
  Не забудь увімкнути "Message Content Intent" у Discord Developer Portal - без нього `content` завжди порожній.

- **`lib/bytes.nx`** — байти як масив чисел 0..255 (той самий формат, що в `tcpSend`/`tcpReceive`): `utf8Encode(s)`/`utf8Decode(bytes)` (з емодзі; невалідний UTF-8 -> U+FFFD), `asciiBytes(s)`, `base64Encode`/`base64Decode`, `bytesToHex`/`hexToBytes`, `bytesConcat`, `bytesAppend` (на місці), `bytesEqual`, `bytesXor`, цілі числа BE/LE (`u16be`, `u32be`, `readU32be`, `readI32be`, `u16le`, `u24le`, `u32le`, `readU16le`/`readU24le`/`readU32le`/`readU64le`), IEEE-754 `readF32le`/`readF64le`/`f64be`.
- **`lib/webcrypto.nx`** — крипта, сумісна з браузерним WebCrypto байт-у-байт (лише `nx`: функції `crypto*` дає господар, сталий час, свій код за стандартами): `sha384/sha512(data)`, `digest(alg, data)`, `hmac(alg, key, data)`, `hkdf(alg, ikm, salt, info, len)`, `pbkdf2(alg, pass, salt, iterations, len)`, `aesGcmEncrypt/aesGcmDecrypt(key, iv, data, aad)` (шифротекст || тег 16; підробка -> `null`), `ecGenerate(curve)`, `ecPublic(curve, priv)` (04||X||Y), `ecdh(curve, priv, pub)`, `ecdsaSign(curve, hash, priv, data)` (r||s, k за RFC 6979), `ecdsaVerify(curve, hash, pub, data, sig)`, `ecPkcs8Encode/ecPkcs8Decode`, `ecSpkiEncode/ecSpkiDecode`, `ecJwk`, `base64UrlEncode/Decode`, `argon2id(pass, salt, t, mKiB, p, len)`, `randomBytes(n)` (генератор ОС). Криві `"P-256"`, `"P-384"`; хеші `"SHA-256"`, `"SHA-384"`, `"SHA-512"`. `sha256` і `randomBytes` беруться з `lib/crypto.nx` (одні на обидві бібліотеки, тож webcrypto/webpush/acme підключаються разом із postgres/mysql); швидкий SHA-256 господаря - `digest("SHA-256", дані)`.
- **`lib/html.nx`** — розбір HTML (для браузера Засліну й парсерів сторінок): `htmlParse(src)` -> дерево (`{type: "document"|"element"|"text"|"comment", tag, attrs, children, text}`; неявні html/head/body, порожні елементи, неявне закриття p/li/td/option/h1-6, глибина до `HTML_MAX_DEPTH`), `htmlTokenize(src)`, `htmlText(node)`, `htmlFind(node, "div.post a[href]")` / `htmlFindAll` (тег, `#id`, `.клас`, `[атрибут]`, нащадки через пробіл), `htmlAttr(el, ім'я)`, `htmlDecode(s)` (посилання на символи за WHATWG), `htmlEscape(s)`. Спрощено проти браузерів: без «adoption agency» (перехрещені `<b><i></b></i>`) і без перенесення тексту з таблиць.
- **`lib/html_render.nx`** — HTML-дерево -> текст для термінала (текстовий браузер): `htmlRender(htmlParse(src), ширина)` -> `{text, links, title}`; `htmlRenderCss(doc, ширина, cssStyle(doc, ...))` — з CSS сторінки (display/visibility, маркери списків, white-space: pre, text-transform); переноси по словах, h1/h2 підкреслені, списки «• »/«N. », цитати «│ », `pre` як є, таблиця — рядок на `tr` (комірки через « | »), посилання — `[N]` у тексті й href у `links[N-1]`, script/style/head пропускаються.
- **`lib/css.nx`** — CSS (для браузера Засліну): `cssTokenize`/`cssParse(src)` за CSS Syntax 3 (правила `{selectors, decls, media}`, @media вкладено, інші at-правила пропускаються), `cssParseDecls(style-атрибут)`, `cssParseSelector`, `cssSpecificity`, `cssStyle(doc, таблиці, {width, ua, pageStyles, deadline})` (pageStyles: false — `<style>` сторінки не читати, передати самому; deadline — `timeMs()`, після якого каскад кидає виняток) — каскад (базові стилі браузера < сторінка < style-атрибут, !important, специфічність, порядок) з успадкуванням і inherit/initial/unset; `cssGet(res, el, "color")`, `cssOwn(res, el, "font-size")` — чи задано самому елементу (не успадковано). Селектори: тег, `*`, `#id`, `.клас`, атрибути з усіма операторами, структурні псевдокласи, `:not(простий)`, комбінатори пробіл `>` `+` `~`; псевдоелементи — правило пропускається; `:hover` тощо не збігаються. Значення — текст без перетворення одиниць і кольорів.
- **`lib/serve.nx`** — сервер з ОДНИМ циклом подій для HTTP і WebSocket (лише `nx`): `httpServe(port, handlers)`, де handlers — мапа: `request(req)` → рядок або мапа `{status, body | bytes, contentType, headers}`; `wsOpen(ws, req)`, `wsMessage(ws, msg)` (текст → рядок, двійкове → масив байтів), `wsClose(ws, code, reason)`, `tick()` кожні `tickMs`. Усі обробники виконуються по черзі в одному потоці, тож спільний стан (юзери → їхні з'єднання, лічильники) — звичайні глобальні. У `req`: `method`, `path`, `query`, `body`, `headers` (імена малими), `ip`, а для `application/octet-stream` ще `bytes`. Межі в тій самій мапі: `maxBody` (10 МБ → 413), `maxWsMessage` (256 КБ → close 1009), `maxConns` (1024), `maxConnsPerIp` (64), `requestTimeoutMs` (30 с; slowloris), `idleTimeoutMs` (120 с), `maxOutQueue` (16 МБ), `host` (`"0.0.0.0"` — усі інтерфейси, IPv4 і IPv6; типово `localhost` = 127.0.0.1 і ::1; IPv6-адреса на кшталт `"::"` чи `"[::1]"` — лише IPv6; `req.ip` клієнта IPv6 — текст за RFC 5952, напр. `2001:db8::1`, тож локальний клієнт — `127.0.0.1` або `::1`; зайнятий іншим процесом порт IPv6 — помилка запуску, а не мовчки лише IPv4; старіший `httpServer` слухає так само). Запис ніколи не блокує цикл: невідправлене чекає в черзі з'єднання. `wsSend`, `wsClose`, `wsIsOpen(ws)` — з будь-якого обробника; `wsId(ws)` — число, унікальне для з'єднання (ключ мапи стану: мапи ключуються лише числами й рядками); `serveStop()` — вийти з `httpServe`; `rateNew(limit, windowMs)` / `rateHit(r, key)` / `rateSweep(r)` — ліміт спроб (ключ — `req.ipNet`: для IPv4 сама адреса, для IPv6 мережа /64 — в одного власника 2^64 IPv6-адрес; `maxConnsPerIp` теж рахує по /64). Повільне (пошта, push) — `spawn` + канал, результат забирати в `tick`.
  HTTPS без nginx: опції `tlsCert`/`tlsKey` (шляхи до PEM; свій TLS 1.3 з X25519MLKEM768, ключ ECDSA P-256 або Ed25519; файли перечитуються раз на 10 с — оновлений сертифікат підхоплюється без перезапуску), `tlsCerts: [{cert, key}, ...]` (ще сертифікати для інших імен, вибір за SNI: перший за порядком (`tlsCert`, далі `tlsCerts`), чиє ім'я збіглось і чий тип ключа клієнт приймає, тож точні імена — перед wildcard; без збігу — `tlsCert`; усі перечитуються), `tlsHandshakesPerIp` (200 за 10 с з однієї адреси, IPv6 — з однієї мережі /64) і `tlsHandshakesTotal` (600 за 10 с на весь сервер, ≈ половина ядра; рахуються лише справжні рукостискання) — захист від DoS рукостисканнями. Шифр сервер обирає сам — швидший на цьому процесорі: з апаратним AES (майже кожен x86-64) — перший зі списку клієнта (здебільшого AES-GCM), інакше ChaCha20-Poly1305, якщо клієнт його пропонує.
- **`lib/acme.nx`** — сертифікати Let's Encrypt (ACME RFC 8555, перевірка HTTP-01) для `httpServe` (лише `nx`): `var a = acmeNew({directory, accountKey, certPath, keyPath, domains, email?})`; у `request` — `var r = acmeHttp01(a, req.path)` (не `null` → віддати); у `tick` — `acmeTick(a)` (сам вирішує, коли поновлювати: за 30 днів чи 1/3 строку, або якщо ключ не до сертифіката). Ключі пишуться з правами 0600; сертифікат від CA перевіряється (наш ключ, наші домени, строк) до запису. `mapGet(a, "lastError")` — остання помилка; домени лише ASCII (IDN — у punycode).
- **`lib/smtp.nx`** — свій SMTP-клієнт: `smtpSend(cfg, msg)` → `true` або виняток з відповіддю сервера; `msg`: `from` (можна «Ім'я <адреса>»), `to` (рядок або масив), `subject`, `text` і/або `html` (лист MIME UTF-8, base64, RFC 2047); `cfg`: `host`, `port`, `security` (`"starttls"` / `"tls"` / `"none"`), `user`/`pass` (AUTH PLAIN/LOGIN), `verify` (типово `true`). CR/LF в адресах і темі — помилка (ін'єкція).
- **`lib/webpush.nx`** — Web Push (лише `nx`): `webpushKeys()` → пара VAPID; `webpushSend(subscription, text, opts)` → `"ok"` / `"gone"` (підписку видалити) / `"error"`; `subscription` — мапа з `PushSubscription.toJSON()` браузера; `opts`: `publicKey`, `privateKey`, `subject` (`mailto:`), `ttl`, `urgency`, `topic`, `timeoutS` (15). Шифрування aes128gcm (RFC 8291), до 3993 байтів тексту.
- **`lib/ui.nx`** — елементи інтерфейсу для ПК поверх `surface*` у «негайному» стилі (віджети викликаються щокадру, стан — у мапах програми): `uiNew(s)`, `uiFrame(ui, waitMs)`, `uiLabel`, `uiButton(ui, id, текст, x, y, w, h)` → true при натисканні, `uiInput(ui, id, field, x, y, w, h, placeholder)` (Enter → true), `uiTextArea(...)` (багаторядкове: перенесення слів, прокрутка, виділення мишею/Shift, подвійний клік — слово, Ctrl+A/C/X/V, Ctrl+Backspace; Ctrl+Enter → true), `uiList(ui, id, state, count, x, y, w, h, rowH, drawRow)` (малює лише видимі рядки — тисячі елементів без гальм), `uiField()`, `uiListState()`, `uiListScrollToEnd`. Фокус — клік або Tab. Тема — `mapGet(ui, "theme")`.
- **Режим програми (пакування)** — `nx build --bytecode програма.nx -o Програма.nxb`, поруч копія `nx` під іменем `Програма` (`Програма.exe` на Windows): запуск `Програма` виконує `Програма.nxb` з усіма аргументами, `scriptDir()` — тека програми (там і ресурси). Байткод уже містить усі `import` (і пакети з `lib/`), тож `lib/` поруч не потрібна; той самий `.nxb` іде на Linux і Windows. Без `.nxb` (чи з файлом без підпису байткоду) перейменований `nx` працює як звичайний; сам `nx` поруч з `nx.nxb` його не підхоплює.
- **Програма одним файлом** — до `nx` (`nx.exe`) дописано пакет: байткод і ресурси, у кінці — SHA-256 пакета, його довжина й мітка `NXAPPK01` (формат — `nxhost-nx/apppkg.nx`; пише його `tools/rama_pack.nx --single` у Рамі). Такий файл при запуску розпаковує пакет у кеш користувача (`$XDG_CACHE_HOME` чи `~/.cache`, на Windows `%LOCALAPPDATA%`, тека `nyxilum-apps/<ім'я>-<хеш>/`) і запускає перший файл пакета з усіма аргументами; `scriptDir()` — тека в кеші (ресурси там же). Повторні запуски беруть уже розпаковане, але щоразу звіряють головний файл у кеші з пакетом (підмінений чи видалений — розпакувати заново); нова версія — новий хеш — нова тека. Пошкоджений файл (хеш не збігається) не запускається. Імена в пакеті — переносні: без `..`, `/` на початку, `\`, `:`, `<>"|?*`, крапки чи пробілу в кінці частини, імен пристроїв Windows (`CON`, `NUL`, `COM1`…). Файл можна перейменовувати.
- **`lib/window.nx`** — вікно без рамки для власного заголовка (лише `nx`; Linux X11 через менеджер вікон за EWMH, Windows; без вікна й на macOS — лише стан): `surfaceFrameless(s, true/false)`, `surfaceStartMove(s)` і `surfaceStartResize(s, "n"|"s"|"e"|"w"|"ne"|"nw"|"se"|"sw")` — одразу після `mousedown` лівою: далі вікно тягне система, а `mouseup` програма не отримає; `surfaceMinimize(s)`, `surfaceMaximize(s, true/false)`, `surfaceIsMaximized(s)`. Розгорнуте вікно без рамки на Windows накриває панель задач; Windows 11 не обводить його своєю рамкою й не круглить кутів (круглі - `surfaceRoundCorners`). Вікно-острівець (панель угорі екрана): `surfaceScreenSize(s)` → `[ширина, висота]` основного екрана (без вікна — `[1920, 1080]`; на X11 з кількома моніторами — увесь екран X), `surfaceSetBounds(s, x, y, w, h)` — місце й розмір клієнтської області (для вікна з рамкою на X11 місце отримує рамка) (новий розмір приходить подією `resize`, і без вікна теж), `surfaceOnTop(s, true/false)` — поверх усіх вікон, `surfaceSkipTaskbar(s, true/false)` — без кнопки на панелі задач (і в Alt+Tab на Windows), `surfaceAllDesktops(s, true/false)` — на всіх робочих столах (X11; на Windows лише стан), `surfaceRoundCorners(s, радіус)` — круглі кути форми вікна (X11 SHAPE, Windows `SetWindowRgn`; 0 — прямі; без `surfaceSmooth` край не згладжений, тож фон малюй `surfaceRoundRect` того ж радіуса), `surfaceShape(s, x, y, w, h)` — вікно лишається свого розміру, але видно лише прямокутник `(x, y, w, h)` (логічні пікселі вікна, обрізається його межами) з кутами радіуса `surfaceRoundCorners`, а клік поза ним дістає вікно під ним; `surfaceShape(s, 0, 0, 0, 0)` (ширина чи висота `<= 0`) — знову усе вікно; розмір і розкладка не міняються, тож можна кликати щокадру — анімація форми, що росте всередині вікна, якому розмір дано один раз (X11 з альфою — альфа пікселів зі згладженими кутами, інакше SHAPE; Windows `SetWindowRgn`; після `resize` — наново), `surfacePanel(s, true/false)` — вікно-панель: не ховається разом з усіма вікнами (Super+D, Win+D), не згортається, Alt+F4 і Alt+Tab його не беруть (X11 — тип `_NET_WM_WINDOW_TYPE_DOCK`; Windows — само повертається, якщо його згорнули); клацанням фокус вона не отримує, клавіатуру дає `surfaceFocus`, `surfaceReserve(s, "top"|"bottom"|"left"|"right"|"none", товщина)` — відвести смугу краю екрана, як панель задач: розгорнуті вікна займають екран без неї (товщина — пікселі від краю екрана; `"none"` чи `null` — віддати; X11 — `_NET_WM_STRUT` і `_NET_WM_STRUT_PARTIAL` на всю довжину краю, Windows — AppBar через `SHAppBarMessage`, поруч із панеллю задач; саме вікно не рухається), `surfacePosition(s)` → `[x, y]` — де вікно насправді на екрані (менеджер вікон міг посунути його, наприклад з-під своєї панелі вгорі; без вікна — останнє `surfaceSetBounds`; `null` — вікно закрите чи система не відповіла), `surfaceWindowState(s)` → `{x, y, onTop, skipTaskbar, allDesktops, round, panel, reserve, reserveSize, shape}` — що програма попросила (`shape` — `[x, y, w, h]` чи `null`). `surfaceNextEvent` дає `{type: "focus"}` і `{type: "blur"}`, коли вікно отримало чи втратило фокус. Чіткість і назва: `surfaceSmooth(true)` → попереднє значення (`null` — лише прочитати) — згладжені краї `surfaceRoundRect`, `surfaceCircle` і `surfaceCircleLine` на всіх полотнах, а вікна, відкриті після нього, на X11 з композитором (GNOME, KDE) мають альфу й м'які круглі кути без SHAPE; `surfaceAppId(s, "my-app", "My App")` — назва програми для панелі (X11 `WM_CLASS`: за нею панель знаходить `.desktop` з `StartupWMClass=My App`; типово — із заголовка вікна, лише ASCII); `surfaceIcon(s, картинка)` — іконка вікна з `imageDecode` (X11 `_NET_WM_ICON` 64 і 32 пікселі, Windows `WM_SETICON`). На X11, поки менеджер вікон ще не взяв вікно, стан пишеться у властивості вікна (`_NET_WM_STATE`, `_NET_WM_DESKTOP`, `WM_NORMAL_HINTS`), далі — запитами EWMH. Глобальні гарячі клавіші (спрацьовують, хоч би яке вікно мало фокус): `surfaceHotkey(s, "ctrl+alt+space")` → номер або `0`, якщо комбінацію вже взяла інша програма чи система; далі `surfaceNextEvent` дає `{type: "hotkey", id, combo}`; `surfaceHotkeyOff(s, id)` → `true`, якщо була й знята, `surfaceHotkeys(s)` → `[{id, combo}]`. Комбінація — модифікатори `ctrl`, `alt`, `shift`, `super` (`win`) і одна клавіша: `a`–`z`, `0`–`9`, `f1`–`f24`, `space`, `enter`, `escape`, `tab`, `backspace`, `delete`, `insert`, `home`, `end`, `pageup`, `pagedown`, стрілки (`left`, `right`, `up`, `down`), розділові знаки `-` `=` `,` `.` `/` `;` `'` `[` `]` `\` і зворотний апостроф; потрібен `ctrl`, `alt` чи `super` (крім `f1`–`f24`); регістр і пробіли не важливі, `combo` приходить нормалізованою (`ctrl+alt+shift+super+клавіша`). Linux X11 — `GrabKey` на кореневому вікні (і з CapsLock та NumLock), Windows — `RegisterHotKey`; утримана клавіша подію не повторює. `surfaceFocus(s)` дає вікну фокус клавіатури й повертає вікно, що мало його (`0` — нема), `surfaceFocusReturn(s, prev)` повертає фокус туди (`false`, якщо того вікна вже нема); X11 — запит `_NET_ACTIVE_WINDOW` і `SetInputFocus`, Windows — `SetForegroundWindow`. Без вікна — лише список (номери є, подій нема), `surfaceFocus` дає `0`. `surfacePolyline(s, [x1, y1, x2, y2, …], колір, товщина)` — завжди згладжена ламана з дробовими координатами (значки, графіки, плавний рух); центр пікселя — `.5`, кінці й згини круглі.
- **`lib/image.nx`** — картинки (лише `nx`, розбір і кодування JPEG у господарі, свій код за специфікаціями): `imageDecode(bytes)` → картинка або `null` (`imageLastError()`), PNG (усі типи), JPEG (базовий і прогресивний, з EXIF-поворотом; недокачаний показує те, що прийшло, решта сіра — `imagePartial(img)` тоді `true`) і **WebP** (RFC 9649/6386: без втрат VP8L, з втратами VP8, альфа `ALPH`/`VP8X`, анімований — перший кадр на полотні; піксель-у-піксель як libwebp; 2000x1500 розбирається за ~0,15–0,3 с); **кодування JPEG** для зменшених прев'ю й знімків: `imageEncodeJpeg(img, якість, підвибірка)` → масив байтів (якість 1..100 як у libjpeg; підвибірка `null`/`420` — 4:2:0, `444` — без проріджування кольору; базовий JFIF; прозорість зливається з білим тлом; 2000x1500 — ~0,5 с), `imageSaveJpeg(path, img, якість)` — те саме одразу у файл. Межі: до 16384 px по стороні й 40 млн пікселів, зіпсований потік — `null`, а не падіння; `imageWidth`, `imageHeight`, `imageGetPixel(img, x, y)`, `imageResize(img, w, h)` (зменшення — середнє по площі); `surfaceImage(s, img, x, y, w, h)` (`w`/`h` = `null` — власний розмір; з альфою й обрізанням).
- **`lib/raster3d.nx`** — 3D-растеризатор у господарі (`nx`, ядро `lib/sys/raster3d.nx`, свій код) і створення картинок: `raster3dMesh(pos, uv, normals|null, indices)`, `raster3dDepth(w, h)` (z-буфер float), `raster3dClear(depth)`, `raster3dDraw(img, depth, mesh, tex, mvp, opts)` → кількість записаних пікселів; `mvp` — 16 чисел за стовпцями (`mat4.toArray()`); `opts` (мапа чи `null`): `cull` (`"back"` типово, `"front"`, `"none"`), `alphaTest` (0..255, типово 128), `light` `[x,y,z]` (напрям НА світло; вмикає Ламберта, потрібні `normals`), `ambient`, `diffuse`, `normalMatrix` (9 чисел). Перспективно-коректні UV, вибірка найближчим сусідом, кліпінг по ближній площині, правило top-left (без щілин і подвійного малювання). Для згладжування малюйте у 2x і зменшуйте `imageResize`. Також `imageCreate(w, h)` (прозора), `imageFlood(img, argb)`, `imageFillBox(img, x, y, w, h, argb)`, `imagePutPixel(img, x, y, argb)`, `imageWritePng(img, шлях)`. Приклад — 3D-скін у Рамі (`ramaSkinView`).
- **`lib/open.nx`** — відкрити посилання в системному браузері чи файл/теку в системній програмі: `openUrl(url)` (лише `http://`, `https://`, `mailto:` без `attach`; лише друковані ASCII без пробілів і `" < > | ^ \` { }` — не-ASCII треба %-кодувати; інакше помилка), `openPath(absDir)` (лише абсолютний шлях до наявної ТЕКИ, не пакунка-програми на кшталт `.app` — файл чи пакунок у «типовій програмі» міг би запуститись). Повертає `true`, якщо програму запущено (не чекає її), `false` — якщо не вдалось (нема `xdg-open`/`open`, `/bin/sh`, пісочниця). Linux/BSD — `xdg-open`, macOS — `open`, Windows — `rundll32 url.dll,FileProtocolHandler` (без `cmd.exe`, адреса — один аргумент). На Android — `openUrl` з `lib/android.nx`.
- **`lib/notify.nx`** — системні сповіщення: `notify(title, body, opts)` → id або `null` (`notifyLastError()`); `opts`: `app`, `icon`, `replaces` (id), `urgency` 0/1/2, `timeoutMs`. Linux — свій клієнт D-Bus (GNOME, KDE, XFCE, sway); Windows — повідомлення біля значка в треї; macOS — поки ні.
- Мережа для бібліотек (лише `nx`, оголошуються через `extern func`): `httpFetch(url, method, body, headers, timeoutS)` — як `httpRequest`, але без переадресацій, з заголовками відповіді (`res.headers`, імена малими); тіло — рядок (UTF-8 розкодовано, невалідне -> U+FFFD, BOM прибрано); шостий аргумент `true` (`extern func httpFetch(url, method, body, headers, timeoutS, binary)`) — тіло байтами в `bytes` (масив чисел 0..255, для картинок; `body` тоді порожній); сьомий — межа тіла в байтах (`…, binary, maxBytes)`): більше — помилка «Response body is larger than the limit…», читання обривається одразу (Content-Length перевіряється наперед); `unixConnect(path)` — unix-сокет (те саме з'єднання, що `tcpConnect`; `"@ім'я"` — абстрактний); `writeFilePrivate(path, text)` — файл лише для власника (0600), атомарно. CR/LF у значеннях заголовків `httpRequest`/`httpFetch` — помилка; `tcpStartTls` відмовляє, якщо сервер надіслав дані до початку TLS.
- Завантаження у файл (лише `nx`, `extern func httpDownload(url, path, headers, timeoutS)`): GET з переадресаціями, тіло сирими байтами шматками під час завантаження у `шлях.part` (у пам'яті лише буфер з'єднання; розмір `.part` показує поступ), потім перейменування; файл лишається лише при статусі 2xx, при обриві чи помилці `.part` прибирається, повертає запис `{status, size}`; `headers` - мапа або `null`, `timeoutS` - на весь обмін, 1..3600 (типово 600). Для великих файлів (jar, JDK), де масив чисел від `httpFetch(..., true)` був би завеликим. У пісочниці `NX_SANDBOX=1` - заборонено. З'єднання https повторно використовуються (keep-alive, до 15 с простою, спільні для потоків програми) - і тут, і в `httpGet`/`httpFetch`: багато дрібних файлів з одного сервера качаються в кілька разів швидше; свій заголовок `Connection: close` це вимикає.
- **`lib/crypto.nx`** — хеші на ЧИСТІЙ NyxilumLang, без нативного коду: `sha1`, `sha256`, `md5`, `hmacSha256(key, msg)`, `pbkdf2Sha256(password, salt, iterations, dkLen)`, `randomBytes(n)` (генератор ОС, `secureRandomBytes` - годиться і для ключів, і для nonce). Для паролів і протоколів, не для масових даних: у VM SHA-256 ~4 мс на 64-байтовий блок.
- **`lib/postgres.nx`** — клієнт PostgreSQL (протокол v3) на чистій NyxilumLang поверх `tcp*`: авторизація trust / cleartext / MD5 / SCRAM-SHA-256, TLS (`?sslmode=require` - без перевірки сертифіката, як у libpq; `?sslmode=verify-full` - з перевіркою), параметри `$1..$n` окремо від SQL (захист від SQL-ін'єкцій). Типи: bool, цілі/float/numeric -> число, NULL -> `null`, решта -> рядок (JSONB теж - розбирати `fromJson`). Параметр-масив байтів іде двійково (bytea), `pgQueryBytes(db, sql, params)` - байти першого стовпця першого рядка (двійковий результат). Помилка сервера - виняток-рядок `Postgres: текст [SQLSTATE] - деталі {обмеження}`; `pgErrorCode(e)` (`"23505"` - UNIQUE) і `pgErrorConstraint(e)` беруть їх з останньої помилки, а не з тексту. `pgEach(db, sql, params, fn)` - рядки по одному; `?exact=true` - numeric і великі int8 рядками; `?bytea=bytes` - bytea масивом; `?timeout=секунди`. SCRAM рахує `pbkdf2Native` (десятки мс) і кешує на весь процес.
  ```nx
  import "lib/postgres.nx" { pgConnect, pgExec, pgQuery, pgClose }

  func main() {
      var db = pgConnect(osEnv("DATABASE_URL"))   // postgres://user:pass@host:5432/db?sslmode=require
      pgExec(db, "INSERT INTO notes(title) VALUES ($1)", ["Привіт"])
      var rows = pgQuery(db, "SELECT id, title FROM notes WHERE id > $1", [0])
      print(toJson(rows))   // [{"id":1,"title":"Привіт"}]
      pgClose(db)
  }
  ```
- **`lib/mysql.nx`** — клієнт MySQL / MariaDB на чистій NyxilumLang (лише `nx`): `mysql_native_password` і `caching_sha2_password` (MySQL 8), AuthSwitch, TLS (`?ssl=true` / `?ssl=verify`) або unix-сокет (`?socket=шлях`), параметри `?` через prepared statements. `mysqlConnect(url)`, `mysqlQuery(db, sql, params)` -> масив мап, `mysqlQueryAll` -> усі результати процедури, `mysqlEach(db, sql, params, fn)` -> рядки по одному, `mysqlExec` -> кількість змінених рядків, `mysqlInsert` -> id нового рядка, `mysqlErrorCode(e)` (1062 — порушено UNIQUE), `mysqlClose`. DATE/DATETIME -> рядок `"YYYY-MM-DD HH:MM:SS"`, BLOB/BINARY -> масив байтів (і навпаки). Цілі понад 2^53 і DECIMAL без втрати цифр — `?exact=true` (рядками). Запит може тривати скільки завгодно; межа — `?timeout=секунди`. ⚠️ MySQL 8: перший вхід користувача після рестарту сервера вимагає `?ssl=true` або сокета.
- **`lib/sqlite.nx`** — SQLite 3 на чистій NyxilumLang, без чужих бібліотек (лише `nx`): читає й пише ті самі файли, що й `sqlite3`, зі своїм розбором SQL, індексами, транзакціями, відновленням після обриву й замками, тож базою можуть одночасно користуватись інші програми. `sqliteOpen(шлях)` (`":memory:"` — лише в пам'яті; `"sqlite:шлях?mode=ro&timeout=5&exact=true"`), `sqliteQuery`, `sqliteEach`, `sqliteExec`, `sqliteInsert` -> rowid, `sqliteScript`, `sqliteTx(db, fn)`, `sqliteErrorCode(e)` (`"UNIQUE"`, `"BUSY"`...), `sqliteClose`. Чого немає (віконні функції, рекурсивний WITH, JSON, FTS, запис у таблиці з тригерами чи WITHOUT ROWID...), те дає помилку `UNSUPPORTED`, а не мовчазну відмінність. Багато записів поспіль — в одній `sqliteTx`: кожна окрема команда чекає на диск.
- **`lib/sql.nx`** — одні функції для різних баз (MySQL, MariaDB, Postgres, CockroachDB, SQLite, MS SQL Server; лише `nx`): `sqlConnect(url)` (для SQLite - `"sqlite:файл.db"`), `sqlQuery/sqlOne/sqlExec/sqlEach(db, sql, params)` (параметр завжди `?`), `sqlInsert(db, таблиця, мапа)` -> первинний ключ, `sqlTx(db, fn)` (виняток — відкат; вкладена — точка збереження), `sqlTables`, `sqlColumns`, `sqlIndexes`, `sqlForeignKeys`, `sqlIsDuplicate(db, e)`, `sqlIdent`, `sqlClose`. Перенесення таблиць з даними з будь-якої бази в будь-яку — `sqlCopy(from, to, opts)`:
  ```nx
  import "sql"

  func main() {
      var from = sqlConnect("mysql://user:pass@old-host/app")
      var to = sqlConnect("postgres://user:pass@new-host/app")
      var report = sqlCopy(from, to, null)      // джерело лише читається; помилка - приймач лишається як був
      print(mapGet(report, "tables"))           // {users: 120, notes: 4031}
      print(mapGet(report, "notes"))            // що не перенесено або змінено (подання, тригери, інші типи...)
  }
  ```
- **`lib/mssql.nx`** — клієнт Microsoft SQL Server / Azure SQL на чистій NyxilumLang (протокол TDS, лише `nx`): `mssqlConnect("mssql://user:pass@host:1433/база")`, `mssqlQuery(db, sql, params)` (параметри `?`, сам знак питання — `??`), `mssqlEach`, `mssqlExec` -> змінено рядків, `mssqlInsert` -> IDENTITY нового рядка, `mssqlTx(db, fn)`, `mssqlErrorCode(e)` (2627, 2601 — дубль), `mssqlIdent`, `mssqlTables`, `mssqlClose`. Шифрування типово увімкнене (TLS 1.3, режим «strict»: SQL Server 2025, 2022 на Windows, Azure). ⚠️ Старіші сервери вміють лише TLS 1.2, якого тут немає: `?tls=false` шле пароль і дані відкрито, тож лише в довіреній мережі.
- **`lib/redis.nx`** — клієнт Redis / Valkey / KeyDB (лише `nx`): `redisConnect("redis://:пароль@host:6379/0")` (TLS — `rediss://`), `redisCommand(db, ["SET", ключ, значення])` — будь-яка команда, `redisGet/Set/Del/Hash`, `redisPipeline` (багато команд одним заходом), `redisTx` (MULTI/EXEC), `redisScan`, `redisSubscribe`, `redisBytes` (двійкові значення), `redisErrorCode(e)`, `redisClose`.
- **`lib/mongo.nx`** — клієнт MongoDB 3.6+ (лише `nx`): `mongoConnect("mongodb://user:pass@host/база?authSource=admin")` (кілька серверів через кому — набір реплік; `tls=true` — з перевіркою сертифіката; `mongodb+srv://` немає), `mongoInsert`, `mongoFind(db, колекція, фільтр, опції)`, `mongoEach`, `mongoOne`, `mongoUpdate`, `mongoDelete`, `mongoCount`, `mongoAggregate`, `mongoIndex`, `mongoTx`, `mongoCommand`, `mongoErrorCode(e)` (11000 — дубль), `mongoClose`. Документ — мапа, коротко: `mongoDoc(["n", mongoDoc(["$gt", 5])])`. Особливі типи (`MongoId`, `MongoDate`, байти, decimal128) — у `lib/bson.nx`; `mongoPlain(документ)` — усе звичайними значеннями.
- **`lib/clickhouse.nx`** — клієнт ClickHouse через HTTP (лише `nx`): `clickConnect("clickhouse://user:pass@host:8123/база")`, `clickQuery(db, sql, params)` (параметри `?`), `clickExec`, `clickInsert(db, таблиця, рядки)`, `clickTable` (з назвами й типами колонок), `clickTables`, `clickErrorCode(e)`, `clickClose`.
- **`lib/db_copy.nx`** — перенесення даних між будь-якими двома базами в будь-якому напрямку: MySQL, MariaDB, Postgres, CockroachDB, SQLite, MS SQL Server, MongoDB, ClickHouse. Джерело лише читається; наявна таблиця в приймачі — помилка до початку; усе, що змінено або не перенесено, — у `notes`:
  ```nx
  import "db_copy"

  func main() {
      var from = dbConnect("mongodb://user:pass@host/app")
      var to = dbConnect("sqlite:app.db")
      var report = dbCopy(from, to, null)       // або навпаки: dbCopy(to, from, null)
      print(mapGet(report, "tables"))
      print(mapGet(report, "notes"))
      dbClose(from)
      dbClose(to)
  }
  ```
- **`lib/url.nx`** — `dbParseUrl(url, defaultPort, defaultUser)` і `urlPercentDecode(s)` (пароль з `@`/`:`/кирилицею - через `%40`, `%3A`, `%D0%9F`...).
- **`lib/vec.nx`** — вектори й кватерніони для ігор, підключаються коротко: `import "vec"` (стандартна бібліотека шукається в теці `lib/` поруч із `nx`). `vec2(x, y)`, `vec3(x, y, z)`, `quat(x, y, z, w)`, `quatIdentity()`, `quatAxisAngle(вісь, кут)`; оператори `+ -` (вектор з вектором), `* /` (на число або покомпонентно), унарний `-`, `== !=`; методи `dot`, `cross` (vec3), `length`, `lengthSq`, `normalize`, `distance`, `lerp`, `angle`/`rotate` (vec2), `str`; кватерніон: `q * r` — композиція поворотів, `q * v` — поворот vec3, `conjugate`, `normalize`, `slerp(r, t)`. Кути — у радіанах. Створюй лише функціями (`vec2(...)`, не `Vec2 { ... }`) і не змінюй поля на місці (`v = v + d`, а не `v.x = ...`): тоді скрипти не доведеться міняти, якщо ці типи колись переїдуть у саму VM.
  ```nx
  import "vec"

  func main() {
      var pos = vec3(0, 0, 0)
      var vel = vec3(1, 0, 0)
      var q = quatAxisAngle(vec3(0, 1, 0), pi() / 2)
      pos = pos + (q * vel) * 0.5
      print(pos.str() + " " + pos.length())
  }
  ```

### Функції вищого порядку та JSON
```nx
var nums = [5, 2, 8, 1]
var sorted = sort(nums, func(a, b) { return a - b })
var squares = mapArr(nums, func(x) { return x * x })
var evens = filter(nums, func(x) { return x % 2 == 0 })
var sum = reduce(nums, func(acc, x) { return acc + x }, 0)

var data = newMap()
mapSet(data, "name", "Святослав")
print(toJson(data))              // {"name":"Святослав"}
var back = fromJson("[1,2,3]")   // масив
```

### Корутини (`coroutine`, `resume`, `yield`, `wait`)
Корутина — функція, яку можна призупинити посередині й продовжити пізніше. Сюжетна сцена пишеться як звичайний послідовний код, а програма «прокручує» її щокадру:

```nx
func сцена(імя) {
    print(імя + ": привіт")
    wait(1.0)                    // віддати керування на 1 секунду
    print(імя + ": минула секунда")
    var відповідь = yield("питання")   // віддати значення, отримати наступне
    return "кінець"
}

func main() {
    var co = coroutine(сцена, "Ая")
    while !coDone(co) {
        var r = resume(co, 0.25)       // щокадру: dt = 0.25 с
    }
}
```

- `coroutine(f, ...аргументи)` — створює (ще не запускає); `f` — функція скрипта або лямбда.
- `resume(co, x)` — виконує до наступного `yield`/`wait` чи кінця; повертає значення `yield(v)`, а наприкінці — результат функції. Усередині `yield()` повертає `x` наступного `resume`.
- `wait(сек)` — пауза: наступні `resume(co, dt)` лише віднімають `dt` і код не запускають, доки час не вийде.
- `coDone(co)` — чи корутина завершилась; `resume` завершеної — помилка.
- `yield`/`wait` працюють і у вкладених функціях, але не в колбеку вбудованої функції (`sort`, `mapArr`...). `try/catch` усередині корутини переживає паузи; помилка, яку корутина не зловила, завершує її й летить з місця `resume` з текстом «у корутині, рядок N: ...».
- Із програми на C те саме робить `nyx_coroutine` + `nyx_resume` (див. [nyxvm/README.md](nyxvm/README.md)).

### Стан, що переживає перезавантаження (`var state`)

Коли скрипт вбудовано в програму (nyxvm), програма може перезавантажити
змінений скрипт на льоту, без перезапуску. Код береться новий, верхній
рівень виконується знову, а глобальні, оголошені як `var state`, зберігають
значення з попередньої версії:

```nx
var state рахунок = 0      // після перезавантаження - старе значення
var state гравець = newMap()
var швидкість = 2.5        // звичайна: щоразу нове значення з коду
```

При звичайному запуску `var state` — це звичайна глобальна. Пишеться лише
на верхньому рівні файлу; `state` без імені після нього (`var state = 1`) —
звичайна змінна з ім'ям `state`. Лямбди й призупинені корутини зі старої
версії після перезавантаження дають зрозумілу помилку (їх треба створити
заново), іменовані функції знаходяться в новій версії за іменем.

### Конкурентність

`spawn(fn, ...args)` запускає функцію-значення на новій, повністю
ізольованій VM в окремому потоці — свій стек, свої глобальні змінні,
той самий байткод. Жодного спільного мутабельного стану з викликачем
чи іншими воркерами: усе, що потрапляє в `spawn()` (аргументи, значення,
захоплені лямбдою через замикання), глибоко копіюється на межі — мутація
масиву/мапи/структури в головному потоці ПІСЛЯ spawn ніяк не вплине на
вже запущеного воркера, і навпаки.

Глобальні змінні воркера на старті - копія глобальних викликача в мить
`spawn`. Глобальну, яку не можна передати в інший потік (вікно
`surfaceOpen`, корутина або масив/мапа, що їх містить), не копіюють: у
воркері вона просто не задана (читається як `0`, як неініціалізована
змінна), а `spawn` працює. Тож програма, що тримає вікна в глобальній,
може запускати воркери й після відкриття вікна - лише не чіпайте ці
глобальні у воркері. Передати таке значення в `spawn` аргументом чи
захопити лямбдою - як і раніше помилка («не можна передати в інший
потік»). Ту саму копію отримують потоки обробників `httpServer`.

```nx
func important(n) {
    return n * n
}

func main() {
    var w = spawn(important, 7)
    print(workerJoin(w))   // 49 — чекає завершення й повертає результат
}
```

`workerJoin(worker)` блокує виклик, доки воркер не завершиться, і
повертає його результат. Якщо воркер завершився необробленою помилкою —
`workerJoin` прокидає її далі, її можна зловити звичайним `try/catch`.

`workerJoin(worker, timeoutMs)` — з обмеженням часу очікування: якщо
воркер не встиг за цей час, кидає помилку (не повертає `null` — воркер
міг сам легітимно повернути `null` як результат, тож `null` не годиться
як ознака тайм-ауту). Сам воркер при цьому НЕ зупиняється — просто
перестаємо його чекати; `workerJoin` можна викликати повторно пізніше,
щоб забрати результат, коли він таки завершиться:

```nx
var w = spawn(slowTask)
try {
    print(workerJoin(w, 100))
} catch (e) {
    print("ще не готово, спробуємо пізніше")
}
// ... інша робота ...
print(workerJoin(w))   // без тайм-ауту — дочекатись остаточно
```

Кілька воркерів одночасно:
```nx
var workers = []
var i = 0
while i < 10 {
    append(workers, spawn(important, i))
    i = i + 1
}
var results = []
i = 0
while i < len(workers) {
    append(results, workerJoin(workers[i]))
    i = i + 1
}
```

Канали — для спілкування МІЖ воркерами (а не лише "запустив і забрав
результат наприкінці"):
```nx
var ch = newChannel()

func producer(c) {
    var i = 0
    while i < 5 {
        channelSend(c, i)
        i = i + 1
    }
}

func main() {
    var w = spawn(producer, ch)
    var i = 0
    while i < 5 {
        print(channelReceive(ch))   // блокує до наступного повідомлення
        i = i + 1
    }
    workerJoin(w)
}
```
`channelReceive(ch, timeoutMs)` — з тайм-аутом: повертає `null`, якщо
нічого не прийшло за відведений час, замість вічного блокування.

Значення, що проходять через `channelSend`, теж глибоко копіюються —
той самий "shared nothing" принцип, що й у `spawn()`.

**GUI/графіка з воркера (nx 1.x).** `guiSetText`/`guiAdd`/`guiShow`/`presentCanvas`/
`closeCanvas` та подібні (усе, що чіпає вже створене вікно) можна
викликати лише з головного потоку — Windows Forms цього вимагає. Виклик
з воркера кидає чітку помилку, а не крашить чи псує стан вікна. Щоб
воркер вплинув на GUI — хай поверне результат через `workerJoin` чи
надішле каналом, а сам GUI онови з головного потоку:

```nx
func heavyCalculation() {
    // ... довгі обчислення без GUI ...
    return 42
}

func main() {
    var label = guiLabel("Рахую...", 10, 10, 200, 30)
    var w = spawn(heavyCalculation)
    var result = workerJoin(w)     // головний потік чекає й забирає результат
    guiSetText(label, toString(result))  // GUI оновлюється тут, з головного потоку
}
```

### Графіка (2D і 3D)
> `createCanvas` і все, що малює в нього, та віджети `gui*` були лише в nx 1.x (на C#). У новому `nx` (2.x) вікна й
> малювання - функції `surface*`, розділ нижче; для 3D є `lib/raster3d.nx`. Старий nx можна мати поруч: `install.sh --v1`,
> команда `nx1`.

```nx
var canvas = createCanvas("Гра", 400, 300)
var frame = 0
while frame < 60 {
    clearCanvas(canvas, 20, 20, 30)
    drawRect(canvas, 50, 100, 40, 40, 200, 60, 60)
    drawCircle(canvas, 300, 150, 25, 60, 200, 60)
    drawText(canvas, "Кадр " + toString(frame), 10, 10, 14, 255, 255, 255)
    presentCanvas(canvas)
    sleep(16)
    frame = frame + 1
}
closeCanvas(canvas)
```
3D робиться поверх того ж полотна: обертання точок через `sin`/`cos` (уже вбудовані), а `project3D(canvas, x, y, z, camDistance)` перетворює 3D-координату в 2D-точку екрана — і далі малюєш ребра через `drawLine`. Ввід: `isKeyDown("W")`, `isMouseDown(canvas)`, `getMouseX/Y(canvas)`, `canvasShouldClose(canvas)`.

### Полотно surface* (Linux і Windows однаково)
Вікно-полотно для програм з власним інтерфейсом (IDE, ігри, редактори). Пікселі
малюються в пам'яті однаково на всіх платформах, `surfacePresent` показує кадр
(на екран іде лише те, що змінилося). Колір - одне число `0xRRGGBB` або
`rgb(r, g, b)`; `0xAARRGGBB` / `rgba(r, g, b, a)` - напівпрозорий.

```nx
func main() {
    var s = surfaceOpen("Моя програма", 800, 600)
    while (surfaceIsOpen(s)) {
        surfaceClear(s, 0x1e1e2e)
        surfaceRoundRect(s, 20, 20, 200, 50, 10, 0x89b4fa)
        surfaceText(s, "Привіт, світе!", 36, 36, 20, 0x11111b, true)
        surfacePresent(s)

        var e = surfaceNextEvent(s)          // чекає наступну подію
        if (e != null && e.type == "key" && e.key == "Escape") { surfaceClose(s) }
    }
}
```

- Малювання: `surfaceClear(s, колір)`, `surfaceRect(s, x, y, w, h, колір)`,
  `surfaceRectLine(s, x, y, w, h, колір, товщина?)`, `surfaceRoundRect(s, x, y, w, h, радіус, колір)`,
  `surfaceCircle(s, cx, cy, r, колір)`, `surfaceCircleLine(s, cx, cy, r, колір, товщина?)`,
  `surfaceLine(s, x1, y1, x2, y2, колір, товщина?)`, `surfacePolygon(s, [x1, y1, x2, y2, ...], колір)`.
- Текст (вшитий шрифт Terminus: латиниця, кирилиця, ґ/є/і/ї, стрілки): `surfaceText(s, текст, x, y, розмір, колір, жирний?)`
  повертає ширину; розміри 12/14/16/20/24/28/32 (більші - збільшені). `textWidth(текст, розмір)`, `textHeight(розмір)`.
  Шрифт моноширинний - зручно для редакторів коду.
- Шрифти: `surfaceFont("pixel" | "sans" | "mono")` повертає попередній. `"pixel"` (типово) - Terminus;
  `"sans"`/`"mono"` - згладжені Noto Sans / Noto Sans Mono (вшиті, OFL; у мові власний розбір і
  растеризація TrueType, тож текст однаковий на всіх платформах). Гліфи, яких у шрифті нема (стрілки, √),
  беруться з іншого шрифту чи Terminus. Клітинка тексту - так само `size` пікселів заввишки, тож
  розкладка під піксельний шрифт не зсувається.
  Кольорові емодзі (`"sans"`/`"mono"`): якщо в системі є кольоровий шрифт - Noto Color Emoji (CBDT/CBLC, Linux,
  Android) чи Segoe UI Emoji (COLR v0 + CPAL, `C:\Windows\Fonts\seguiemj.ttf`) - `surfaceText` малює їх у
  кольорі, а `textWidth` міряє. Послідовності (ZWJ-родини, модифікатори шкіри 🏽, прапори 🇺🇦, keycap 1️⃣, FE0F)
  складає сам шрифт через GSUB і виходить один гліф; кластер неподільний. Шрифт вантажиться при першому емодзі;
  `NX_EMOJI_FONT=файл` - інший шрифт, `NX_EMOJI_FONT=none` - вимкнути (тоді емодзі - як раніше, запасний
  гліф). Шрифт без CBDT/CBLC чи COLR v0 (напр. лише COLR v1, як у новіших Noto) за шрифт емодзі не вважається: пошук іде далі, інакше емодзі лишаються запасним гліфом. Піксельний шрифт `"pixel"` емодзі не малює. macOS (sbix) - поки ні.
- Масштаб інтерфейсу: `surfaceScale(k)` (напр. `1.5`) повертає попередній. Програма далі малює й отримує
  координати миші в логічних пікселях, полотно - у `k` разів більше, TTF-текст лишається чітким.
  На Windows перше вікно бере масштаб екрана з налаштувань системи (125% - `1.25`), якщо програма до того
  не викликала `surfaceScale(k)`; процес тоді знає про масштаб, і Windows не розтягує вікно картинкою.
- Обрізання: `surfaceClip(s, x, y, w, h)` ... `surfaceUnclip(s)` (вкладаються).
- Події: `surfaceNextEvent(s, чекатиМс?)` - структура або `null`. Поля: `type`
  (`mousedown`/`mouseup`/`mousemove`/`wheel`/`key`/`keyup`/`text`/`resize`/`close`),
  `x`, `y`, `button` (1 ліва, 2 середня, 3 права), `dy` (колесо), `key` (`"a"`, `"Enter"`,
  `"Left"`, `"F5"`... - для літер латинська навіть в українській розкладці, тож Ctrl+C працює завжди),
  `text` (набраний символ з урахуванням розкладки), `ctrl`/`shift`/`alt`, `width`/`height` (resize), `time`.
  `mouseleave` - миша пішла з вікна, без координат (новий `nx`, Linux X11 і Windows): зняти підсвітку під мишею.
- Файли з файлового менеджера ОС (перетягування у вікно; новий `nx`, Linux X11 і Windows): подія `drop` -
  `paths` (масив шляхів `file://`, розкодованих: пробіли, кирилиця, `%20`), `urls` (решта URI, напр. посилання
  з браузера), `x`, `y` (точка у вікні). Для підсвітки на X11 ще `dragenter` / `dragover` (`x`, `y`) і `dragleave`
  (курсор пішов або перетягування скасовано; перед `drop` його нема). На Windows приходить лише `drop`
  (WM_DROPFILES). X11: протокол XDND v5, вибірка `text/uri-list` до 1 МБ, лише локальні `file://`: `%XX` розкодовується (`%2F` дає `/`), `%00` відкидається, `file://чужий-хост/...` відкидається.
  У Рамі - `ramaOn(вузол, "drop", ...)`.
- Опитування (для ігор): `surfaceMouseX/Y(s)`, `surfaceMouseDown(s)`, `surfaceKeyDown(s, "Left")`.
- Інше: `surfaceWidth/Height(s)`, `surfaceTitle(s, назва)`, `surfaceGetPixel(s, x, y)`,
  `surfaceSave(s, "кадр.png")`, `surfacePostEvent(s, подія)` (штучна подія - для тестів і демо),
  `clipboardGet()` / `clipboardSet(текст)`, картинка в буфері (новий `nx`): `clipboardGetImage()` - картинка
  (як `imageDecode`: `imageWidth/Height/GetPixel`, `surfaceImage`) або `null`; `clipboardSetImage(img)` - `true`,
  якщо вдалося (X11/Wayland: `xclip`/`wl-clipboard`, тип `image/png`; Windows: формат `PNG` і `CF_DIB`; до 64 МБ;
  у C#-`nx` - завжди `null`/`false`), `timeMs()` (мілісекунди від старту програми - для інтервалів). Мітки часу (як `Date.now()` у JS) - `nowMs()` (мс від 1970; у `nx`, оголошувати `extern func nowMs()`).
- `NX_HEADLESS=1` - полотно без вікна (автотести, CI): усе працює, крім показу на екрані.
- Новий `nx` (nxhost-nx) малює піксель-у-піксель як C#-nx. Вікно: на Linux - X11 (свій клієнт протоколу,
  без Xlib; `DISPLAY`, cookie з `~/.Xauthority`); на Windows - Win32 (user32/gdi32 напряму, без WinForms).
  `NX_STAGE_DIR` (сцена Nx IDE), `surfaceDrawFrame` і буфер обміну - як у C#. Події вікна новий `nx` читає,
  коли програма чекає подій чи питає стан (`surfaceNextEvent`, `surfacePresent`, `surfaceKeyDown`...):
  програма, що довго рахує без цих викликів, не перемальовує вікно після його перекриття. Найбільше полотно - 65536
  пікселів на бік і 268435456 пікселів загалом (1 ГБ); більше - помилка `surfaceOpen`, яку можна перехопити.
- Демо: `nx programs/surface_demo.nx`.

### Вбудовані функції
- `print(val)` - вивід у консоль
- `readLine()`, `readInt()`, `readDouble()` - читання з консолі; `stdinEnded()` (у `nx`) - `true`, якщо читання дійшло до кінця вводу: `readLine()` повертає `""` і для порожнього рядка, і в кінці вводу (`while true { var l = readLine(); if l == "" && stdinEnded() { break } ... }`; прапорець свій у кожної VM — у воркері `spawn` окремий)
- `sqrt(x)`, `sin(x)`, `cos(x)`, `tan(x)`, `asin/acos/atan(x)`, `atan2(y, x)`, `exp(x)`, `log(x)` (натуральний), `pow(x,y)`, `abs(x)`, `sign(x)` (-1/0/1), `round/floor/ceil(x)`, `clamp(x,min,max)`, `lerp(a, b, t)`, `pi()` - математика (кути в радіанах)
- `structName(v)` - ім'я структури значення або `null`
- `max/min(a,b)` або `max/min(arr)` - максимум/мінімум двох чисел або всього масиву
- `toFixed(x,n)` - число як рядок з n знаками після коми, напр. `toFixed(3.14159, 2)` -> `"3.14"`
- `readFile(path)`, `writeFile(path, content)`, `appendFile(path, content)`, `fileExists(path)`, `readLines(path)` - робота з файлами
- `fileIoOpen(path, mode)` -> файл для читання й запису з будь-якого місця (лише `nx`): режими `"r"`, `"rw"` (наявний), `"rwc"` (створити). `fileIoRead(f, offset, n)` -> масив байтів (менше `n` - кінець файла), `fileIoWrite(f, offset, bytes)`, `fileIoSize(f)`, `fileIoTruncate(f, size)`, `fileIoSync(f)` (дані - на диск), `fileIoSyncDir(dir)`, `fileIoLock(f, offset, len, режим)` -> `false`, якщо зайнято іншою програмою (0 - зняти, 1 - спільний, 2 - виключний), `fileIoClose(f)`. На цьому стоїть `lib/sqlite.nx`
- `readFileBytes(path)` -> масив байтів 0..255 (будь-який файл: картинки, звук, архіви), `writeFileBytes(path, bytes)` / `appendFileBytes(path, bytes)` -> `true`. Кожен елемент — ціле 0..255, інакше помилка ще до того, як файл відкрито; файли до 256 МБ. Пісочниця `NX_SANDBOX=1` діє, як і на інші файлові функції. Є в `nx` (усі три виконавці), але не в нативних збірках `compile-native`. У парі з `lib/gzip.nx` і `lib/bytes.nx`
- `deleteFile(path)`, `makeDir(path)`, `dirExists(path)`, `deleteDir(path)` (рекурсивно), `listDir(path)` (масив імен файлів/тек усередині), `movePath(from, to)` (перейменувати/перемістити файл чи теку, не перезаписує), `copyFile(from, to)` - файли й теки
- `zipCreate(zipPath, sourceDir)` - запакувати теку в архів; `zipExtract(zipPath, destDir)` - розпакувати ввесь архів, повертає кількість файлів; `zipEntries(zipPath)` - список імен файлів усередині БЕЗ розпаковування; `zipExtractEntry(zipPath, entryName, destPath)` - витягнути лише один файл, повертає `true`/`false` (є така точка в архіві?)
- `tarExtract(archivePath, destDir[, maxBytes])` - розпакувати `.tar` або `.tar.gz` (gzip - за байтами `1f 8b`, а не за розширенням), повертає кількість файлів (звичайних і жорстких посилань; теки й символічні посилання не рахуються); `tarEntries(archivePath)` - масив імен файлів БЕЗ розпаковування. Потоково, без читання архіву в пам'ять (Java-рантайм ~200 МБ розпаковується за кілька секунд), формати ustar, GNU (довгі імена й посилання) і pax. Виконуваний файл (будь-який біт виконання в архіві) отримує права `0755`, решта - `0644` (на Windows права не ставляться, а символічні посилання пропускаються), теки - `0755`, час зміни не відновлюється; жорстке посилання розпаковується копією. Архів вважається недовіреним: запис із абсолютним шляхом, `..`, `C:` чи `\` в імені, символічне посилання, що веде за межі `destDir` (ціль - відносна, `..` лише на початку), запис крізь вже існуюче символічне посилання, перевищення ліміту розпакованого (`maxBytes`, типово 4 ГБ) чи 200000 записів, шлях глибший за 128 складових чи довший за 2048 байтів, імена в `tarEntries` понад 64 МБ, розріджені файли (тип `S`, pax `GNU.sparse.*`: «розріджені файли не підтримуються»), невірна контрольна сума заголовка, зіпсований/обрізаний архів (обрив посередині запису; чистий кінець на межі запису без кінцевих нульових блоків, як у GNU tar, приймається; для gzip - ще CRC32 кожного члена, кілька gzip-членів поспіль приймаються) - це помилка (виняток) з текстом `tarExtract: ...`; уже розпаковане всередині `destDir` лишається, поза ним не створюється нічого. Пісочниця `NX_SANDBOX=1` перевіряє обидва шляхи. Є в `nx` (усі три виконавці: C#, nx-next, nxhost-nx), не в `compile-native`; у системному режимі - `import "sys/tar"`. Наявний файл на місці файлу з архіву видаляється й створюється наново (`O_EXCL`), тож жорстке посилання в `destDir` на чужий файл чужого не змінює, а `hardlink t -> t` файл не обнуляє. Обмеження: перевірки шляху - `lstat` + `O_NOFOLLOW`, а не `openat`, тож проти іншого локального процесу, що встигає підмінити теку посиланням під час розпаковування, захисту нема (TOCTOU); на Windows захист від посилань у C/nx слабший (перевірка йде за reparse-точками). Відомі розбіжності C#-еталона: відсутній хвіст gzip (8 байтів) він не помічає, а на arm64 (`nxc --arch arm64`) символічні посилання не створюються (syscall не відображено)
- `toString(v)`, `toInt(v)`, `toDouble(v)`, `typeOf(v)`, `isNumber/isString/isArray/isBool(v)` - перетворення та перевірка типів. `toInt` відкидає дробову частину до нуля (`toInt(-3.7)` -> -3) і не обрізає великі числа: межа - int64, точно - до 2^53, бо число зберігається як double (з 13.12.2026; до того - int32, `toInt(2516582400)` давало 2147483647). Числові рядки завжди парсяться з "." як десятковим роздільником незалежно від локалі ОС, на якій запущено `Nx` (процес примусово стартує з `CultureInfo.InvariantCulture`) - `toDouble("0.083")` дає однаковий результат що на en-US, що на uk-UA машині
- Побітові `& | ^ ~ << >>` працюють з 32-бітними цілими зі знаком: число береться за модулем 2^32 (як `x | 0` у JavaScript), результат - int32, `>>` - арифметичний (зі знаком), лічильник зсуву - за модулем 32. Тож старші біти кольору 0xAARRGGBB: `(c >> 24) & 255` (0x96000000 -> 150). Беззнакового 32-бітного результату нема: `2158407112 | 0` -> -2136560183; потрібне беззнакове - додай 4294967296 до від'ємного. До 13.12.2026 числа поза int32 насичувались до 2147483647 (заморожений C#-еталон - як раніше)
- `charCode(s)` - код першого символу рядка (наприклад, `charCode("A")` -> 65); `fromCharCode(code)` - символ за кодом (0x10000..0x10FFFF - сурогатна пара, `len` = 2; з 11.12.2026 у nyxvm/nx-господарі, до того - обрізалось до 16 біт; заморожений C#-еталон - як раніше)
- `len(v)`, `substring(s,start,len)`, `replace/toUpper/toLower/contains/startsWith/endsWith(s,...)`, `split(s,sep)`, `join(arr,sep)` - рядки
- `trim(s)` - прибирає пробіли з обох боків; `repeat(s,n)` - повторює рядок n разів
- `utf8ByteCount(s)` - реальний розмір рядка в байтах UTF-8. `len(s)` рахує символи (.NET `string.Length`, UTF-16 code units), НЕ байти - для кирилиці/емодзі це майже вдвічі менше за розмір, яким рядок ляже на диск чи в мережу (усе кодується як UTF-8). Ліміт розміру на кшталт `if (len(text) > MAX_BYTES)` системно пропускає вдвічі більше кирилиці, ніж малось на увазі - для реального ліміту в байтах використовуй саме цю функцію
- `indexOf(v,item)` - позиція елемента/підрядка (-1, якщо нема); працює і для рядків, і для масивів
- `reverse(v)` - розвертає рядок або масив (оригінальний масив не змінює)
- `append(arr,v)`, `pop(arr)`, `insert(arr,i,v)`, `removeAt(arr,i)`, `clear(arr)` - масиви
- `slice(arr,start,end?)` - підмасив від start до end (або до кінця); `unique(arr)` - прибирає дублікати, лишає порядок
- `newMap()`, `mapSet(m,k,v)`, `mapGet(m,k)`, `mapHas(m,k)`, `mapRemove(m,k)`, `mapKeys(m)`, `mapValues(m)` - мапи/словники
- `sort(arr,cmp)`, `mapArr(arr,fn)`, `filter(arr,fn)`, `reduce(arr,fn,init)` - функції вищого порядку над масивами
- `toJson(v)`, `fromJson(str)` - серіалізація в JSON і назад
- `sleep(ms)` - пауза виконання
- `exit(код)` - негайно завершує процес із заданим кодом виходу (рядки коду після exit() не виконуються) - для CI/скриптів, де потрібен конкретний код (0 успіх, інший - провал), без штучного throw (той завжди дає код 1)
- `gc_stats()` - структура `{allocated, limit, bytesEstimate}` з обліком NyxilumLang-виділень (масиви/структури/мапи) поточного запуску; `gc_collect()` - форсує збирання сміття .NET і оновлює оцінку пам'яті; `gc_limit(n)` - встановлює ліміт кількості виділень, перевищення кидає помилку (можна зловити через `try/catch`, або задати ззовні через `NX_GC_MAX_OBJECTS`). НЕ захищає від нескінченної рекурсії без виділень (масивів/структур/мап) - для цього окремий ліміт глибини викликів нижче.
- Глибина викликів обмежена 10 000 (func, метод структури, значення-функція) - функція без умови виходу (напр. `func f(n) { return f(n+1) }`) кидає `try/catch`-зловлювану помилку замість необмеженого росту пам'яті аж до OOM
- Вкладеність виразів/блоків і довжина ланцюжків операторів обмежені (500) - надто глибокі дужки/виклики/блоки `if`/довгі ланцюжки `+`,`!`,`=` тощо кидають Runtime Error ще на етапі парсингу файлу, а не native stack overflow (той не спіймати жодним try/catch, ні в NyxilumLang, ні в .NET)
- `dbOpen(path)` - відкриває (чи створює) персистентну KV-базу [NyxilumDb](https://github.com/Faneraiy14/NyxilumDb) в теці за шляхом `path`; `dbSet(db,k,v)`, `dbGet(db,k)` (рядок або `null`), `dbHas(db,k)`, `dbDelete(db,k)` - значення в v1 лише рядки; `dbKeys(db,prefix?)` - масив ключів (опційно за префіксом); `dbCount(db)`; `dbCheckpoint(db)` - примусова компакція; `dbClose(db)` - закриває базу (компактує WAL, якщо він непорожній)
- (лише nx 1.x) `createCanvas(title,w,h)`, `clearCanvas`, `drawRect`, `drawCircle`, `drawLine`, `drawText`, `presentCanvas`, `canvasShouldClose`, `closeCanvas` - 2D графіка
- (лише nx 1.x) `project3D(canvas,x,y,z,camDistance)` - проекція 3D-точки в 2D для рендеру 3D-сцен
- (лише nx 1.x) `guiWindow(title,w,h)`, `guiLabel(text,x,y,w,h)`, `guiButton(text,x,y,w,h)`, `guiTextBox(x,y,w,h)` - вікна на Windows Forms
- (лише nx 1.x) `guiAdd(parent,child)` - додати елемент у вікно; `guiSetText(control,text)`/`guiGetText(control)` - змінити/прочитати текст
- (лише nx 1.x) `guiOnAction(button,fn)` - викликати NyxilumLang-функцію `fn` при кліку (звичайну функцію-значення, як у `sort(arr,cmp)` — без дужок, не рядок з іменем)
- (лише nx 1.x) `guiShow(win)` - показати вікно (блокує, доки вікно не закриють)
- (лише nx 1.x) `isKeyDown(key)`, `isMouseDown(canvas)`, `getMouseX/Y(canvas)` - ввід для вікна
- `randomInt(min,max)`, `randomDouble(min,max)`, `secureRandomBytes(n)` (криптостійкі байти 0-255 для ключів/солей/nonce), `pbkdf2Native(пароль, сіль, ітерації, довжина)` (PBKDF2-HMAC-SHA256 ОС, масиви байтів), `now()`, `today()`, `timestamp()` - утиліти
- `formatDate(timestamp, format?)` - Unix-timestamp (секунди) у рядок довільного формату (.NET custom date format, напр. `"dd.MM.yyyy HH:mm"`); без `format` - той самий вигляд, що й `now()`; `parseDate(str, format)` - обернена операція, рядок за форматом назад у Unix-timestamp; кидає помилку, якщо рядок не відповідає формату
- `osPlatform()`, `osArchitecture()`, `osMemory()`, `osCpuCount()`, `osEnv(name)`, `osCwd()` - інформація про систему
- `osProcessList()` - масив усіх процесів ОС (не лише дочірніх, як `procRun`/`procStart`), кожен - `{pid, name, memMB, cpuPercent}`; `cpuPercent` рахується як `top`/`htop` - двома замірами `TotalProcessorTime` з паузою ~200мс між ними, тож виклик не миттєвий. Процеси, що завершились між замірами, просто пропускаються, не валять виклик
- `osDiskFree(path?)` - `{freeGB, totalGB}` для тому, що містить `path` (типово поточна директорія)
- (лише nx 1.x) `notify(title, message)` - системне push-сповіщення ОС (не власне вікно програми - справжній баблик поверх усіх вікон, як у месенджерів): `notify-send` на Linux, `osascript` на macOS, `NotifyIcon`-балон через PowerShell на Windows
- `procStart(cmd, args?, options?)` - запускає зовнішній процес ОС і одразу повертає хендл, НЕ чекаючи завершення (`args` - масив рядків, `options` - мапа з `cwd`/`env`/`interactive` (stdin відкритий для `procWrite`)/`rawArgs` (рядок аргументів як є, напр. `cmd.exe /s /c "..."` на Windows)/`log` (лише `nx`: шлях файла - stdout і stderr процесу дописуються туди, а не в пам'ять; `procOutput` тоді порожній; для довгих процесів, як гра з лаунчера)); дочірній `nx`, запущений з `env` `NX_EXIT_WITH_PARENT=1`, завершується сам, коли батьківського процесу не стало; `procRun(cmd, args?, options?)` - те саме, але БЛОКУЄ до завершення й повертає мапу `{exitCode, stdout, stderr}`; на Windows дочірня консольна програма з віконної (без консолі) програми запускається без власного чорного вікна, а з консольної ділить нашу консоль; `procWait(h)` - чекає завершення вже запущеного `procStart`, повертає код виходу; `procIsRunning(h)`, `procKill(h)`, `procPid(h)`, `procExitCode(h)` (`null`, доки процес ще працює); `procOutput(h)`/`procErrorOutput(h)` - усе, що процес вивів у stdout/stderr ДОСІ (можна перечитувати повторно, поки процес ще працює). У пісочниці (`NX_SANDBOX=1`) заборонено завжди
- `httpGet(url)`, `urlStatus(url)` - HTTP-запити
- `httpPost(url, body)` - POST-запит з тілом `body` (Content-Type `application/json`), повертає тіло відповіді рядком
- `httpRequest(url, method, body?, headers?)` - запит довільним методом (`"PUT"`, `"DELETE"`, `"PATCH"` тощо), повертає мапу `{status, body}`; `headers` - мапа (`newMap`/`mapSet`) для заголовків на кшталт `Authorization`
- `wsConnect(url)` - відкриває WebSocket-з'єднання (`wss://`/`ws://`); `wsSend(ws, text)` - надсилає текстове повідомлення; `wsReceive(ws, timeoutMs?)` - блокує до наступного повідомлення або тайм-ауту (тоді повертає `null`, і саме з'єднання лишається цілком робочим - можна викликати wsSend/wsReceive/wsClose далі як звичайно); кидає помилку (лови через `try/catch`), якщо з'єднання розірване сервером; `wsClose(ws)` - закриває з'єднання (тайм-аут 5с на очікування close-фрейму у відповідь - якщо інший бік не відповідає, сокет однаково закривається локально, а не блокує скрипт назавжди)
- `httpServer(port, handler, wsHandler?)` - HTTP-сервер; `handler(request)` викликається на кожен звичайний запит з ОДНІЄЮ мапою `{path, method, body, query, headers}` (`body` - тіло POST/PUT-запиту, `headers` - мапа заголовків запиту). Відповідь - звичайний рядок (статус 200, `text/html`) або мапа `{status?, body?, contentType?}` для повного контролю. Опційний третій аргумент `wsHandler(ws, request)` - запити з `Upgrade: websocket` приймаються як WebSocket-з'єднання (той самий `ws`, що й у `wsConnect()` - усередині працюють ті самі `wsSend`/`wsReceive`/`wsClose`); кожне з'єднання виконується в окремому потоці зі своєю VM, тож довгоживучий WS не блокує прийом інших клієнтів. Блокує назавжди (Ctrl+C для зупинки)
- `regexTest(s, pattern)` - чи збігається рядок з regex-шаблоном (bool); `regexMatch(s, pattern)` - перший збіг або `null`; `regexFindAll(s, pattern)` - масив усіх збігів; `regexReplace(s, pattern, replacement)` - заміна всіх збігів
- (лише nx 1.x) `guiWindow(title, w, h)`, `guiButton(text, x, y, w, h)`, `guiShow(win)` - GUI (експериментально)
- `tcpConnect(host, port)` -> з'єднання; `tcpSend(conn, bytes)`; `tcpReceive(conn, n)` - рівно `n` байт (чекає; кидає, якщо з'єднання закрилось); `tcpStartTls(conn, host, verify?)` - увімкнути TLS посеред з'єднання (`verify=false` - без перевірки сертифіката); `tcpClose(conn)`. Байти - масив чисел 0..255. Навмисно лише "двері" в мережу: протоколи (`lib/postgres.nx`, `lib/mysql.nx`) і крипта (`lib/crypto.nx`) написані на самій NyxilumLang
- Проксі (лише `nx`): змінна оточення `NX_SOCKS5=хост:порт` - `httpFetch` і `tcpConnect` ідуть через SOCKS5-проксі (без пароля; ім'я цілі передається проксі, DNS робить він; недоступний проксі - помилка, а не пряме з'єднання). Під час роботи - `extern func netSetProxy(v)`: `netSetProxy("127.0.0.1:1080")` - через проксі, `netSetProxy("")` - напряму (хоч би що в `NX_SOCKS5`), `netSetProxy(null)` - знову як `NX_SOCKS5`; поганий формат - помилка, стан не змінюється; для нових з'єднань (вже відкриті лишаються як були); у пісочниці `NX_SANDBOX=1` - заборонено; `wsConnect` проксі (ні `NX_SOCKS5`, ні `netSetProxy`) поки НЕ використовує - з'єднується напряму. Так браузер Засліну вмикає «через Заслін» без перезапуску
- `httpServer` слухає лише `localhost`; `NX_HTTP_HOST=0.0.0.0` у середовищі - усі інтерфейси (потрібно в Docker/на хостингах на кшталт Render)
- ⚠️ `substring(s, start, length)` - третій аргумент ДОВЖИНА (як у C#), а `slice(arr, start, end)` - третій аргумент КІНЕЦЬ

### Швидкі цикли - самі, без позначок
Цикл, що крутиться довго, і функцію, яку часто викликають, `nx` під час роботи перекладає в машинний код (x86-64: Linux,
Windows, macOS; ARM64: Linux, macOS). Робити для цього нічого не треба, а результат завжди той самий, що без перекладу. Прискорюються
числа, `true`/`false`, масиви (`a[i]`, `len(a)`, `m[i][j]`, `append`), поля й методи структур, мапи, прохід по рядку і
порівняння рядків, умови, виклики своїх функцій і лямбд, зокрема тих, які кличуть `sort` чи `mapArr`. Нові масиви, структури
й склеювання рядків - теж, у 2-4 рази. Більшість вбудованих займають стільки ж часу, що й раніше, але цикл із ними всередині
однаково швидший. `print`, файли й функції з `try` виконуються як завжди. Найшвидше - коли в змінної один тип: цикл, у якому
`x` то число, то рядок, щоразу повертається до звичайного виконання. У пісочниці (`NX_SANDBOX=1`) машинного коду нема. `NX_FAST=0`
у середовищі вимикає його всюди.

### Android: nx як .so у застосунку (5.7)
`nxc програма.nx -o libX.so --so` — спільна бібліотека ARM64 для Android (і Linux ARM64) з C-входом
`int nx_main(int argc, char** argv, char** envp)` (envp може бути `NULL`). Уся динамічна мова — це `libnx.so`:
`NX_JNI=com/приклад/Nx bash nxhost-nx/build.sh тека --so-arm64`. З `--jni пакет/Клас` додається міст для Java/Kotlin:

```java
public final class Nx {
    static { System.loadLibrary("nx"); }
    public static native int run(String[] args);   // args як у командного рядка: "nx", скрипт, аргументи
}
```

Скрипт виконується на потоці, що кличе `run` (у фоні — не на головному потоці UI), бачить аргументи через
`scriptArgs()`, а відповідь лишає у файлі (stdout у застосунку нікуди не йде). `exit(n)` повертає `n` з `run`.
Обмеження: один виклик на процес (повторний — `-16`); потоки `spawn` мають закінчитись до виходу; ділення
цілих на нуль у нативно скомпільованій програмі завершує весь застосунок; рядки Java приходять як modified
UTF-8: символ U+0000 — байти `C0 80` (для nx це некоректний UTF-8), решта — як у UTF-8. `.so` в APK — без
стиснення й вирівняна на 16 КБ (`zip -0`, `zipalign -P 16`), тож вантажиться прямо з APK. APK без Gradle і перевірка на емуляторі — `tests/android/apk_test.sh`.

### Системний режим: чужі бібліотеки ОС (`sys/dyn`, S10; Linux x86-64 і Windows x64)
Програма, зібрана `nxc` (статичний режим «як C»), може під час роботи завантажити системну `.so` і кликати її
функції за C ABI - потрібно лише для драйвера відеокарти (OpenGL: `libGL.so.1`, вікно - `libX11.so.6`):

```
import "sys/dyn"
var libm = dynOpen("libm.so.6")                  // 0 - не вдалося, причина - dynError()
dynBegin(dynSym(libm, "pow"))                    // dynSym(h, ім'я) -> адреса, 0 - символу нема
dynD(2.0)                                        // double в xmm; dynF(x) - float (32 біти!), dynInt(v) - ціле/вказівник
dynD(10.0)
dynRun()                                         // rax; дробова відповідь - dynRetD() / dynRetF()
print(dynRetD())                                 // 1024
dynCall(dynSymG("abs"), -5, 0, 0, 0, 0, 0)       // до 6 цілих/вказівників; dynSymG - символ із libc/уже завантажених
```
`dynCallSig(fn, "idf", args)` - те саме за описом сигнатури (`i` ціле, `d` double, `f` float; `args` - `ptr<int64>`,
дробові - сирі біти `float64Bits(x)` / `dynBitsF(x)`). Цілі аргументи понад шість і дробові понад вісім ідуть у стек
самі (до 32 слів), для variadic-функцій `al` виставлено. Адреси розширень GL - `glXGetProcAddressARB`.
Як влаштовано: програма, що імпортує `sys/dyn`, збирається як ДИНАМІЧНИЙ ELF (`PT_INTERP /lib64/ld-linux-x86-64.so.2`,
`DT_NEEDED libc.so.6`; потрібна glibc 2.34+) - ld.so запускає libc до `_start` і заповнює адреси `dlopen`/`dlsym`;
усі інші програми `nxc` лишаються статичними. Аргументи обчислюйте ДО `dynBegin` (`dynCall`/`dynSym` усередині `dynBegin..dynRun` безпечні - мають власний блок, але другий `dynBegin` стирає перший). Нульова адреса функції, `dynInt` без `dynBegin` чи літера не з `i/d/f` у сигнатурі - діагностика й `exit(1)`; `args` у `dynCallSig` мусить мати не менше елементів, ніж літер. Збирається лише `nxc --elf` (з `--obj` - помилка). Сигнали з обробниками libc можуть потрапити в потік `spawn` (без TLS libc) - у такій програмі їх не вмикати. `tls()` разом із `sys/dyn` - помилка компіляції. Виклик C з потоку `spawn` - діагностика й `exit(1)`, не segfault. Вихід `nx` - прямий `exit_group`: перед ним (кінець `main` і `exit()`, не з потоків) `fflush(NULL)` скидає stdio libc (`dynFlush()` - вручну), тож `printf` з C з'являється після `print` nx, якщо stdout не термінал (буфер libc). `fork()` і C: дитина після fork має інший pid - у ній C не кликати. `exit()` з потоку `spawn` stdio libc не скидає (хук виходу працює лише з головного потоку). Пам'ять `alloc`/`free` nx і `malloc`/`free` libc НЕ змішувати. `dynError()` повертає копію. Обмеження: функції C - лише з головного потоку (потоки `spawn` без
TLS libc), без колбеків із C у NyxilumLang, без структур за значенням, `tls()` у такій програмі не вживати.
Приклад - `tests/systems/gl_triangle.nx` (запуск лише у віртуальному екрані: `bash tests/systems/gl_triangle.sh`).

**Windows** (`nxc --pe --target windows-x64`): той самий API. `dynOpen` = `LoadLibraryW` (шлях UTF-8), `dynSym` = `GetProcAddress`,
`dynError` = «код N: текст ОС», `dynSymG` шукає в kernel32, msvcrt і відкритих `dynOpen` (RTLD_DEFAULT немає). Win64 ABI:
аргумент за ПОЗИЦІЄЮ йде в rcx/rdx/r8/r9 або xmm0..3 (`dynInt`/`dynD`/`dynF` рахують усі аргументи разом), решта - у стек
(32 байти тіньового місця додає трамплін), перші чотири дублюються в обидва регістри (variadic). OpenGL: `opengl32.dll` +
`wglGetProcAddress` для GL > 1.1 (приклад - `tests/systems/win_gl.nx`, перевірка `win_gl.sh` під wine в Xvfb).
Звук на Windows - waveOut (`winmm.dll`, кільце з 4 буферів); пристрій `"null"` - віртуальний (тести), `"0"`, `"1"` - номер.

### Текст на картинці й запис PNG (`sys/ttf`, `sys/pngenc`)

`import "sys/ttf"` пише текст будь-яким шрифтом TrueType (`.ttf`) у буфер пікселів ARGB; `import "sys/pngenc"` записує такий
буфер у PNG (читає PNG, JPEG і WebP у такий самий буфер `sys/image`). Усе своє, без бібліотек:

```nx
import "sys/std"
import "sys/ttf"
import "sys/pngenc"

func main() {
    var n: int64 = 0
    var file = fileReadAll("шрифт.ttf", addr(n))
    var font = ttfOpen(file, n)             // null - не TrueType або зіпсований
    var px: ptr<uint32> = asptr(alloc(400 * 100 * 4))
    for i in 0..400 * 100 { px[i] = 0xFF14141C }
    ttfText(font, px, 400, 100, 20.0, 60.0, 40.0, 0xFF2ECC71, "Привіт!")
    pngSave("привіт.png", px, 400, 100)
    free(px)
    ttfFree(font)
    free(file)
}
```

`ttfText(шрифт, px, w, h, x, y, розмір, колір, текст)`: `(x, y)` - початок базової лінії, `\n` - новий рядок, усе за краєм
картинки відсікається; повертає ширину. `ttfWidth(шрифт, розмір, текст)` лише міряє (щоб поставити напис посередині),
`ttfAscent` і `ttfLineHeight` - для розкладки по вертикалі. Не вміє: `.otf` з контурами CFF, `.ttc`, кернінг GPOS.

### Звук у системному режимі (`sys/sound`, S10; Linux x86-64 і Windows x64)
`import "sys/sound"` - вивід PCM через `libasound.so.2` (ALSA; PipeWire і PulseAudio працюють через нього - плагіни
`pipewire-alsa`/`pulse`; сирий `/dev/snd` програма відібрала б у PipeWire). Формат: 16 біт зі знаком, interleaved, 1-2 канали.
`soundOpen(частота, канали, затримкаМс) -> h` (0 - не вдалося, `soundError()` - причина; пристрій `"default"`),
`soundOpenDev("пристрій", ...)` (`"null"` - без звуку, для тестів), `soundWrite(h, ptr<int16>, кадрів) -> записано`
(блокує, поки є місце; underrun `-EPIPE` відновлюється `snd_pcm_recover`; кадр = по відліку на канал),
`soundAvail(h)`, `soundDrain(h)` (дограє й готує пристрій до нового запису), `soundClose(h)` (спершу дограє буфер; повторний виклик і `soundClose(0)` безпечні), `soundAvailable()` (є libasound?). При збої `soundWrite` повертає від'ємний код (текст - `soundError()`), а вже записані кадри цього виклику не враховуються; `h == 0` і закритий дескриптор - код -22. Затримка 1..10000 мс. Правила `sys/dyn` ті самі
(головний потік). Тест - `tests/systems/46_sys_sound.nx` лише на пристрої `null`.

### Реєстр, служби й права Windows (`sys/win`, S10; Windows x64)

Обгортки Windows API поверх `sys/dyn`: та сама збірка (`nxc --pe --target windows-x64`) і ті самі правила (лише головний потік). На інших ОС функції повертають «не вдалося» (0, `false`, `null`), а `winLastError()` - 50.

```
import "sys/win"

var key = "Software\\МояПрограма"
var old = winRegType(WIN_HKCU, key, "Режим")        // -1 - значення нема (для відкату)
winRegSetDword(WIN_HKCU, key, "Режим", 1)           // ключ створюється сам
print(winRegGetDword(WIN_HKCU, key, "Режим", 0))
if old == -1 { winRegDeleteValue(WIN_HKCU, key, "Режим") }
print(winSvcState("SysMain") == WIN_SVC_RUNNING)
if !winIsAdmin() { winRunAsAdmin("C:\\шлях\\app.exe", "--elevated") }
```

Рядки: `winWide(s)` (UTF-8 -> UTF-16 з нулем, `alloc`; неправильний UTF-8 - `null`, код 1113), `winUtf8(w)`, `winWideLen(w)`. Реєстр (корені `WIN_HKCU`, `WIN_HKLM`, `WIN_HKCR`, `WIN_HKU`; завжди 64-бітний вигляд, як у regedit; `name = ""` - значення «за замовчуванням»): `winRegType`, `winRegGetDword(root, path, name, def)`, `winRegGetStr` (REG_SZ / REG_EXPAND_SZ без розгортання), `winRegSetDword`, `winRegSetStr`, `winRegDeleteValue` (значення, якого нема, - теж `true`), `winRegKeyExists`, `winRegDeleteKey` (лише порожній ключ), сирі `winRegRead`/`winRegWrite`. Служби (коротке ім'я, як у `sc.exe`): `winSvcState` (`WIN_SVC_STOPPED`, `WIN_SVC_RUNNING`...; 0 - не вдалося, 1060 - служби нема), `winSvcStartType` (`WIN_SVC_AUTO`, `WIN_SVC_DEMAND`, `WIN_SVC_DISABLED`...; -1), `winSvcSetStartType`, `winSvcStart`, `winSvcStop` (лише надсилають команду). Права: `winIsAdmin()`, `winRunAsAdmin(exe, args)` (вікно UAC). Помилки: `winLastError()` - код Win32, `winErrorText(code)` - текст ОС (`alloc`). Власної служби Windows (ServiceMain) поки не написати: колбеків із C у `sys/dyn` нема.

### Безпечні зрізи й рядки (`import "sys/slice"`; системний режим)
`ptr<T>` не знає своєї довжини, тож `p[i]` поза межами тихо псує пам'ять. `Slice<T>` тримає дані й довжину разом, і
`s[i]` та `s[i] = v` перевіряють межі: індекс поза `0..len-1` (від'ємний теж) - не тихе псування, а помилка з місцем у
програмі й вихід з кодом 1.

```
import "sys/slice"

func main() -> int32 {
    var s = sliceMake(3, 0)          // 3 елементи int64, усі 0
    s[0] = 10
    var mid = s.sub(1, 3)            // частина без копії
    print(mid.len)
    var name = strOf("Привіт")       // рядок - Slice<uint8>, довжина в байтах UTF-8
    print(strHas(name, strOf("віт")))
    print(s[3])
    return 0
}
```

```
Помилка виконання (main.nx, рядок 10): індекс 3 поза межами зрізу (довжина 3)
```

Зрізи: `sliceMake(n, v)` (тип елемента - з `v`: `sliceMake(8, uint8(0))`), `sliceOf(p, n)` (поверх готової пам'яті:
межі знає лише той, хто кличе), `s.len`, `s.sub(from, to)`, `s.copy()`, `s.fill(v)`, `s.release()`, `sliceSame(a, b)`,
`sliceFind(s, v)`. Рядки (`Slice<uint8>`): `strOf("...")`, `strJoin(a, b)`, `strHas`, `strFindStr`, `strHead`,
`strToC(s)` (копія з нулем у кінці для функцій, що чекають `ptr<uint8>`), `strPrint(s)`. Перевірку вставляє nxc лише
для `Slice` з цієї бібліотеки: програми без неї збираються як раніше. Працює з `-O`, `--check`, на Linux, Windows,
macOS і ARM64. `s.data[i]` - сирий вказівник, без перевірки.

### Контракти функцій (`requires`, `ensures`, `old`)
Між сигнатурою функції і `{` можна записати умови, які вона обіцяє дотримати. `requires` - передумова: перевіряється
одразу після входу й бачить параметри (порушив - помилка в тому, хто викликає). `ensures` - післяумова: перевіряється
на кожному виході, коли значення вже пораховане, але до `defer`; бачить параметри (такими, якими вони є на виході),
глобальні змінні і `result` - значення, яке функція повертає (порушила - помилка в самій функції). Умов може бути
скільки завгодно, кожна - `bool`:

```
func div(a: int64, b: int64) -> int64
    requires b != 0
    ensures result * b <= a
{
    return a / b
}

func clamp(x: int64, lo: int64, hi: int64) -> int64 requires lo <= hi ensures result >= lo && result <= hi {
    ...
}
```

Порушення зупиняє програму з кодом 1 і пише в stderr, яку умову порушено, і значення параметрів (цілі, `bool`,
дробові - приблизно, вказівники; для `ensures` - ще й `result`):

```
Помилка виконання (div.nx, рядок 2): порушено передумову функції div: requires b != 0
  значення: a = 7, b = 0
  передумову має виконати той, хто викликає функцію
```

Працює з методами (умови бачать `self`), шаблонами `func f<T>` і переліками, з `-O`, `--check`, на Linux, Windows,
macOS і ARM64. `requires` і `ensures` - не ключові слова: так і далі можна назвати змінну. `nx compile-native файл.nx
-o програма --no-contracts` (або `nxc --no-contracts`) - зібрати без перевірок: умови розбираються, але код для них не
генерується. Ідея - з мови Rattle від Anthropic. Приклад - [native-examples/contracts/](native-examples/contracts/).

`old(x)` в `ensures` - значення виразу `x` на вході у функцію (рахується один раз, одразу після `requires`). Так
можна сказати, як функція змінює стан. У звіті про порушення - і ці значення:

```
func Account.deposit(amount: int64)
    requires amount > 0
    ensures self.balance == old(self.balance) + amount
{
    self.balance = self.balance + amount
}
```

```
Помилка виконання (bank.nx, рядок 12): порушено післяумову функції Account.deposit: ensures self.balance == old(self.balance) + amount
  значення: amount = 30, old(self.balance) = 150
  післяумову має виконати сама функція - помилка в її тілі
```

`old` - лише в `ensures`, з одним виразом і без вкладених `old`; у системному режимі - числа, `bool` і вказівники
(для структури - `old(p.поле)`). Функцію `old` поза контрактами й далі можна оголосити.

Контракти працюють і в динамічному режимі (`nx файл.nx`, байткод): умови ті самі, а порушення - звичайна помилка
виконання (`throw` з тим самим текстом), тож її видно в traceback і її може зловити `catch` того, хто викликає.
`return` усередині `try` перевіряє `ensures` так само: власний `catch` функції порушення не ловить. Для списку чи
словника `old(x)` бере те саме посилання, не копію - для порівняння візьми `old(len(xs))`.

#### Доведення ще до запуску (`--prove`, системний режим)
Прості контракти компілятор доводить або спростовує під час збірки - сам, без прапорців:

- **доведено** (так буде за будь-яких значень): `ensures` не перевіряється під час роботи, перевірка зникає з програми;
- **порушено** (дійде виконання до цього місця - умова хибна): попередження з файлом і рядком, програма збирається;
- **невідомо**: усе як раніше - перевірка під час роботи.

`nx compile-native файл.nx -o програма --prove` (або `nxc --prove`) робить порушення помилкою збірки і друкує звіт:

```
prove.nx:52: помилка: виклик div порушує передумову: requires b != 0
    print(div(10, 5 - 5))
    видно ще до запуску (a = 10, b = 0): дійде виконання сюди - програма зупиниться з помилкою
nxc --prove: доведено: 7, порушено: 1, перевірятиметься під час роботи: 1
  prove.nx:39: функція absv: ensures result >= 0
```

Перший крок навмисно малий. Доводяться порівняння цілих, `bool` і вказівників з `null` через `&&`, `||`, `!`, де
значення - суми й різниці змінних і сталих, множення, ділення, остача й зсув на сталу. Враховуються `if`, `for`,
`while` (лічильник, що лише росте або лише спадає), `return` і `break` посередині, `const` і те, що обіцяють `ensures`
викликаних функцій. Переповнення враховано: `x + 1 > x` не доводиться, бо для найбільшого `int64` це неправда, -
звузь `x` через `requires`.

Не доводиться: поля й `p[i]`, глобальні змінні, дробові, добуток двох змінних, змінна, чию адресу взято (`addr`),
виклики шаблонів, функції з `asm`, лямбдами чи завеликі. `requires` на вході у функцію перевіряється завжди, навіть
коли кожен виклик доведено: функцію можуть викликати й через `funcaddr`, у потоці чи з C. Припущення одне: програма не
псує власний стек сирими вказівниками. У динамічному режимі доведення поки немає.

### Кеш збірки (`--cache`, `NXC_CACHE`; системний режим)
`nxc ... --cache ТЕКА` або змінна `NXC_CACHE=ТЕКА` (її бачить і `nx compile-native`) вмикає кеш збірки. Якщо ні
аргументи, ні сам nxc, ні жоден прочитаний файл (програма, її `import`, прелюдія) не змінилися, nxc не компілює заново,
а бере готовий вихід із кешу: для nx (≈100 файлів) 11 мс замість 1,7 с. Новий пакет у `nx_modules/`, що затуляє
бібліотеку, теж запускає нову збірку. Після правки програма збирається заново, але з `-O` (його вмикає й
`nx compile-native`) оптимізація тексту кожної функції, яка не змінилася, береться з кешу. `--no-cache` - вимкнути,
`--time` - час етапів (розбір, кодогенерація, асемблер) у stderr. Без `--cache` і `NXC_CACHE` nxc працює як раніше.
Тека кешу сама не чиститься: її можна просто видалити.

### Курс `nx learn` (системний режим)
Вчитись писати завдання за завданням - прямо в терміналі:
```
nx learn          # поточне завдання: пояснення, твій файл, чим запустити
nx learn check    # перевірити свій код
nx learn hint     # підказка (щоразу наступна)
nx learn list     # усі завдання й поступ;  nx learn go 14 - перейти до 14-го;  nx learn reset - почати завдання наново
```
Код і поступ - у `~/nx-learn` (`NX_LEARN_DIR` - інша тека). Від першого `print` до пам'яті, структур, дерев, шаблонів,
файлів і гри «Життя». Перевірка ловить і вихід за межі масиву, витік, цикл без кінця.

`nx native файл.nx [аргументи]` - зібрати файл у системному режимі й одразу запустити, з перевірками пам'яті (`--check`);
`nx native --fast файл.nx` - без них, з оптимізаціями. З `--check` ділення на нуль і рекурсія без кінця (Linux) теж
кажуть, у якому рядку сталось.

`import "sys/input"` - ввід з клавіатури: `inputLine()` (новий рядок пам'яті або `null` у кінці вводу), `askInt("Скільки? ")`
(питає, доки не введуть ціле), `textToInt(s, addr(n))`, `inputEnded()`.

### Символьні літерали (`'a'`)
`'a'`, `'\n'`, `'ї'` - код символу як звичайне число (обидва режими): `'c' - 'a'`, у системному - `if s[i] == ' ' { ... }`.
У динамічному режимі `s[i]` - рядок з одного символу, тож там `s[i] == " "` або `charCode(s[i]) == ' '`. Є `\n \t \r \0 \\ \' \"`.
У системному режимі літерал підлаштовується під тип, а код понад 255 у `uint8` - помилка компіляції (українська літера в
рядку - це два байти).

### Коли бракує пам'яті (системний режим)

Дрібний `alloc`/`new`, `spawn` і все, що росте саме (`Vec`, `StrBuf`, `Map`, `Json`, рядки, читання файлу цілком), пам'ять отримують
завжди: якщо система більше не дає, програма пише в stderr «Забракло пам'яті: система більше не дає її програмі» і
виходить з кодом 1. Великий блок (понад ~64 КБ), який просиш сам, - інша річ: `alloc` і `realloc` повертають `null`,
і програма може обійтись без нього, тож такий результат перевіряй.

### Числа й переліки: без мовчазних замін (системний режим)
Стала, що не вміщається у свій тип, - помилка компіляції для всіх розмірів, `int64` теж: `9223372036854775808` і
більше пишуть лише там, де чекають `uint64` (`var u: uint64 = 18446744073709551615`, `uint64(9223372036854775808)`).
Запис `0x...` - це біти: `0xFFFFFFFFFFFFFFFF` дозволено і в `int64` (це -1).

Перелік - окремий тип: число чи варіант іншого переліку не присвоїти ні змінній, ні полю, ні через вказівник, і не
порівняти з ним. Перетворення - явне: `Day(1)`, `int64(day)`.

### `for x in список` (системний режим)

Крім `for i in 0..n`, цикл може йти по будь-якій структурі, що має ціле поле `len` і метод `get(i)`: `Vec` із `sys/std` або
власний `List<T>` (тип `len` і номера в `get` - однаковий):

```nx
for name in names {
    print(name)
}
```

Вираз списку обчислюється один раз, `len` теж читається один раз, перед першим кроком: елементи, додані в тілі, цей цикл не
побачить, а видаляти зі списку в тілі не можна (номер вийде за межі). `x` - копія елемента (у списку вказівників - копія вказівника). Голий вказівник довжини не має, тож для масиву
пиши `for i in 0..n { ... a[i] ... }`.

### Приватні назви: `private` (системний режим)

`import` зливає всі файли в одну програму, тож дві функції `helper` у різних файлах стикались. Оголошення верхнього рівня
зі словом `private` видно лише у своєму файлі, як `static` у C:

```nx
private var count = 0
private const STEP = 2
private struct Buf { n: int64 }
private func helper(x: int64) -> int64 { return x + STEP }
```

Можна для `func`, `unsafe func`, `struct`, `var`, `const` і `enum`. Інший файл може мати свої `count`, `helper` чи `Buf`,
приватні чи ні. Окремий метод приватним не буває (зроби приватною структуру), `main` теж. `private` - не зарезервоване
слово: змінна, поле чи функція з такою назвою працюють, як і раніше.

### Небезпечні операції: `unsafe { }` і `nxc --safe` (системний режим)
Системний режим дає сирі вказівники, і помилка з ними (вихід за межі, звільнена пам'ять) ламає програму мовчки.
Перший крок до безпеки за замовчуванням: такі місця можна позначити, а компілятор - знайти ті, що не позначені.

```
unsafe func copyRaw(dst: ptr<uint8>, src: ptr<uint8>, n: int64) {
    memcpy(dst, src, n)
}

func main() -> int32 {
    var p: ptr<int64> = asptr(alloc(80))
    unsafe {
        p[3] = 7
    }
    free(p)          // nxc --safe: «free - сира пам'ять»
    return 0
}
```

`nxc файл.nx ... --safe` (або `nx compile-native файл.nx -o програма --safe`) пише в stderr кожне небезпечне місце поза
`unsafe { }` і `unsafe func` з рядком коду: індекс без перевірки меж (`p[i]`), арифметику вказівника (`p + 3`),
`asptr` із числа, `free`/`realloc`/`memcpy`/`memmove`/`memset`, `syscall`/`asm`. Програма збирається та сама (побайтово),
код виходу 0: це підказка, а не заборона. Без `--safe` нічого не змінилось, і `unsafe { }` - звичайний блок. Прелюдії й
стандартна бібліотека - довірені, про них мовчить. `unsafe` - не ключове слово: так і далі можна назвати змінну. Поки
лише системний режим: у динамічному вказівників немає, і `unsafe { }` там - чесна помилка. Наступний крок - безпечні
зрізи з перевіркою меж і безпечні рядки, щоб звичайному коду `p[i]` ставав не потрібен.

## Як запустити
Після встановлення (див. INSTALL.md) команда `nx` доступна на будь-якій
платформі (Windows/Linux/Mac) — передайте шлях до файлу:
`nx program.nx`

Інші команди:
- `nx --env K=V [--env K=V ...] файл.nx ...` (з 13.12.2026) - задати змінні оточення аргументами (перед усім іншим; бачать `osEnv` і сам `nx`, наприклад `NX_STAGE_DIR`); останнє значення перемагає й перекриває справжнє оточення. Потрібно на Android: міст JNI не передає `libnx.so` оточення процесу, тож господар (Рама) передає так розмір екрана й теки. На Linux дочірнім процесам ці значення не передаються, на Windows вони стають справжнім оточенням процесу
- `nx update-self [--check] [--force]` - оновити сам nx (і Nx IDE, `lib/`, документацію поруч) до останнього релізу NyxilumNode
- `nx ide [тека]` - Nx IDE: середовище з блоками (як Scratch) і кодом, уроками й прикладами (входить у реліз NyxilumNode; з клону - `NX_IDE_HOME=/шлях/до/NyxilumIDE nx ide`)
- `nx format program.nx` - вивести код з рівними відступами й пробілами; `nx format -w a.nx b.nx` - переписати файли. Коментарі, рядки в лапках і розбивка на рядки лишаються дослівно, зайві порожні рядки зливаються в один. Результат звіряється з оригіналом по токенах, тож форматування ніколи не змінює того, що робить програма; файл, який не розбирається, не чіпаємо (код виходу 1).
- `nx lint program.nx` - перевірити код на типові помилки (невикористані змінні, задовгі рядки, порожні блоки)
- `nx check program.nx` - лише Lexer+Parser (без Compiler/VM) - "чи взагалі валідний синтаксис", без побічних ефектів; виводить `OK` або `Parse Error: ...`
- `nx ast program.nx` - AST у канонічній JSON-схемі `{"type","line","attributes","children"}` (`AstJsonDumper.cs`) - той самий формат, що видає `PhpProvider` в [anylint](https://github.com/Faneraiy14/anylint) із дерева `nikic/php-parser`, тож структурні правила аналізатора (dead-code-after-return, empty-catch) працюють на `.nx`-файлах без жодної зміни свого коду через `NyxilumProvider`

// Приклади для пісочниці. Кожен перевіряє test/compare.js (wasm і звичайна nyxvm дають однаковий вивід).
'use strict';
(function (root) {
    const EXAMPLES = [
        {
            title: 'Привіт',
            code: `// Код верхнього рівня виконується з першого рядка.
// func main() викликається сама лише тоді, коли коду верхнього рівня немає.
print("Привіт, Nyxilum!")

var імʼя = "світ"
print("Привіт, \${імʼя}! 2 + 2 = \${2 + 2}")
`,
        },
        {
            title: 'Функції й рекурсія',
            code: `func fib(n) {
    if n < 2 { return n }
    return fib(n - 1) + fib(n - 2)
}

for i in 0..15 {
    printNoNewLine(fib(i) + " ")
}
print("")
print("fib(25) = " + fib(25))
`,
        },
        {
            title: 'Структури й методи',
            code: `struct Point {
    x: f64
    y: f64
}

func Point.move(dx, dy) {
    self.x = self.x + dx
    self.y = self.y + dy
}

func Point.operator+(o) { return Point { x: self.x + o.x, y: self.y + o.y } }

var p = Point { x: 10, y: 20 }
p.move(5, -5)
var q = p + Point { x: 1, y: 1 }
print("p = (\${p.x}, \${p.y}), q = (\${q.x}, \${q.y})")
`,
        },
        {
            title: 'Успадкування',
            code: `struct Animal {
    name: string

    func speak() { print(self.name + " видає якийсь звук.") }

    func introduce() {
        print("Це " + self.name + ".")
        self.speak()
    }
}

struct Dog extends Animal {
    func speak() {
        super.speak()
        print(self.name + " гавкає: Гав!")
    }
}

var пес = Dog { name: "Рекс" }
пес.introduce()
`,
        },
        {
            title: 'Масиви, мапи, лямбди',
            code: `func main() {
    var числа = [5, 3, 8, 1, 9, 2]
    print(sort(числа))
    print(filter(числа, func(x) { return x % 2 == 0 }))
    print(mapArr(числа, func(x) { return x * x }))
    print(reduce(числа, func(acc, x) { return acc + x }, 0))

    var вік = newMap()
    mapSet(вік, "Оля", 14)
    mapSet(вік, "Тарас", 15)
    for k in mapKeys(вік) {
        print(k + ": " + mapGet(вік, k))
    }

    // лямбда в локальній змінній і замикання (захоплює n)
    var makeAdder = func(n) { return func(x) { return x + n } }
    var add5 = makeAdder(5)
    print(add5(10))
}
`,
        },
        {
            title: 'JSON і рядки',
            code: `var дані = fromJson("{\\"мова\\": \\"Nyxilum\\", \\"версії\\": [1, 2, 3]}")
print(mapGet(дані, "мова"))
print(len(mapGet(дані, "версії")))
print(toJson(дані))

var s = "  Київ, Львів, Одеса  "
for місто in split(trim(s), ", ") {
    print(toUpper(місто) + " (" + len(місто) + ")")
}
print(replace("кіт і кіт", "кіт", "пес"))
`,
        },
        {
            title: 'Помилки (try/catch)',
            code: `func ділення(a, b) {
    if b == 0 { throw "ділення на нуль" }
    return a / b
}

try {
    print(ділення(10, 2))
    print(ділення(1, 0))
} catch (e) {
    print("Спіймано: " + e)
}

try {
    var a = [1, 2, 3]
    print(a[10])
} catch (e) {
    print("І помилку самої мови теж: " + e)
}
`,
        },
        {
            title: 'Ввід (readLine)',
            stdin: 'Святослав\n14\n',
            code: `// Ввід береться з поля «Ввід програми» під редактором
var імʼя = readLine()
var вік = readInt()
print("Привіт, " + імʼя + "! Через рік тобі буде " + (вік + 1) + ".")
`,
        },
        {
            title: 'Корутини',
            code: `func лічильник(n) {
    for i in 1..n + 1 {
        yield(i)
    }
    return "кінець"
}

var co = coroutine(лічильник, 3)
while !coDone(co) {
    print(resume(co))
}
`,
        },
        {
            title: 'Стандартна бібліотека: vec',
            code: `import "vec"

var a = vec3(1, 2, 3)
var b = vec3(4, 5, 6)
var c = a + b
print(c.str())
print(a.dot(b))
print(a.cross(b).str())
`,
        },
    ];
    if (root) root.NYX_EXAMPLES = EXAMPLES;
    if (typeof module === 'object' && module && module.exports) module.exports = EXAMPLES;
})(typeof self !== 'undefined' ? self : this);

#!/usr/bin/env python3
"""gen.py СІМ'Я СКІЛЬКИ > програма.nx - виклики вбудованих функцій nx з дивними аргументами: чужі типи, NaN, від'ємні
й величезні числа, самотні сурогати, порожнє, закриті полотна. Кожен виклик у try: помилка мови - добре, падіння nx - ні.
Лише функції без сліду назовні (ні мережі, ні процесів, ні файлів поза поточною текою). Запуск - run.sh поруч."""
import glob, os, random, re, sys

random.seed(int(sys.argv[1]))
N = int(sys.argv[2])
# ім'я: види аргументів (n число, k мале число, w чекати мс, s рядок, r регулярний вираз, a масив, b байти, m словник, f функція,
# i картинка, S полотно, d глибина, t сітка, M матриця, c канал, o корутина, C колір, x будь-що; ? - далі не обов'язкові)
F = """abs n;acos n;asin n;atan n;atan2 nn;sqrt n;sin n;cos n;tan n;exp n;log n;pow nn;sign n;round n;floor n;ceil n
max nn;min nn;clamp nnn;lerp nnn;toFixed nn;toInt x;toDouble x;toString x;toJson x;typeOf x;isArray x;isNull x;isNumber x;isBool x;isString x
append ax;pop a;insert anx;removeAt an;slice an?n;sort a?f;reverse x;unique a;filter af;mapArr af;reduce afx;join as;indexOf xx;contains xx;clear a;len x
charCode s;fromCharCode n;substring snn;split ss;replace sss;trim s;toLower s;toUpper s;startsWith ss;endsWith ss;repeat sk;utf8ByteCount s;fromJson s
newMap ;mapSet mxx;mapGet mx;mapHas mx;mapRemove mx;mapKeys m;mapValues m;structName x;callWithArgs fa
regexTest sr;regexMatch sr;regexFindAll sr;regexReplace srs;formatDate nnn;parseDate s;randomInt nn;randomDouble nn;secureRandomBytes k
cryptoDigest sb;cryptoHmac sbb;cryptoHkdf sbbbk;cryptoPbkdf2 sbbkk;pbkdf2Native sbkk;cryptoAesGcm xbbbx;cryptoArgon2id bbkkkk
cryptoEcGenerate s;cryptoEcPublic sb;cryptoEcdh sbb;cryptoEcdsaSign ssbb;cryptoEcdsaVerify ssbbb
imageCreate kk;imageDecode b;imageEncodeJpeg inn;imageFillBox innnnC;imageFlood iC;imageGetPixel inn;imageHeight i;imageWidth i;imagePartial i
imagePutPixel innC;imageResize ikk;imageResizeInto ii;imageLastError 
raster3dClear d;raster3dDepth kk;raster3dDraw idtiMm;raster3dMesh aaaa
surfaceCircle SnnnC;surfaceCircleLine SnnnC?n;surfaceClear SC;surfaceClip Snnnn;surfaceDrawFrame Sannnn;surfaceFont s;surfaceGetPixel Snn
surfaceImage Sinnnn;surfaceLine SnnnnC?n;surfacePolygon SaC;surfacePolyline SaCn;surfaceRect SnnnnC;surfaceRectLine SnnnnC?n;surfaceRoundRect SnnnnnC
surfaceText SsnnnC?x;surfaceUnclip S;surfaceWidth S;surfaceHeight S;surfacePostEvent Sx;surfaceNextEvent Sw;surfaceSmooth x;surfaceScale n
textWidth sn;textHeight n;rgb nnn;rgba nnnn;newChannel ?k;channelSend cx;channelReceive cw;coroutine fx;resume ox;coDone o;yield x
tarEntries s;zipEntries s;gc_collect ;gc_stats ;osEnv s;fileExists s;pathInfo s"""
fs = [tuple((e + " ").split(" ")[:2]) for line in F.split("\n") for e in line.split(";")]
NUM = """0 1 2 3 7 -1 -2 0.5 -0.5 1.5 255 256 257 65535 65536 -65536 100000 2147483647 2147483648 -2147483648 -2147483649
4294967295 4294967296 9007199254740991 9007199254740993 9223372036854775807 1e19 -1e19 1e300 -1e300 1e-300 NAN INF NINF""".split()
SMALL = "0 1 2 3 5 8 16 17 31 32 33 64 100 255 1000 -1 0.5 NAN".split()
STR = ['""', '"a"', '"abc"', '"їжак"', '"a b,c;d"', '"{\\"a\\":[1,2,{\\"b\\":null}]}"', '"[1,2"', '"2026-02-30"', '"12.5"', '"-0"', '" \\t\\n"',
       'repeat("ab", 5000)', 'fromCharCode(55357)', 'fromCharCode(56832) + "x"', 'fromCharCode(0) + "z"', '"😀👍"', '"SHA-256"', '"P-256"', '"SHA-512"',
       '"sans"', '"mono"', '"pixel"', '"none"', '"/nema/takogo"']
RE = ['"a*"', '"(a)|b"', '"["', '"(?<n>a)\\\\k<n>"', '"\\\\w+$"', '""', '"(?i)Ї"', '"a{2,1}"', '"(?=a)"', '".*?b"', '"\\\\p{L}"', '"("']
ARR = ['[]', '[1]', '[1, 2, 3, 4, 5, 6]', '["b", "a"]', '[null, [1], fromJson("{\\"k\\":2}")]', '[0, 0, 50, 0, 25, 40]', '[1e300, -1e300, NAN, INF, 3, 4]', '[3, "a", null, 1.5]',
       'mapArr(repeat2(300), num)', '[0, 1, 2]', '[0, 1, 99]', '[-1, 0, 1]']
BYT = ['[]', '[0]', '[1, 2, 3]', 'zeros(12)', 'zeros(16)', 'zeros(32)', 'zeros(33)', 'zeros(65)', 'zeros(1000)', '[256, -1, 1.5]', '["a", null]', '[NAN]',
       'secureRandomBytes(32)', 'secureRandomBytes(16)', 'PNG', 'slice(PNG, 0, 40)']
MAPS = ['newMap()', 'fromJson("{\\"a\\":1,\\"b\\":[2]}")', 'fromJson("{\\"cull\\":true,\\"alpha\\":0.5}")', 'MP']
FUN = ['num', 'two', 'thrower', 'mut', 'len', 'toString', 'yielder']
IMG = ['imageCreate(1, 1)', 'imageCreate(7, 5)', 'IM', 'IM', 'imageCreate(0, 0)']
COL = ['rgb(1, 2, 3)', 'rgba(9, 9, 9, 100)', '4278190080', '0', '-1', 'NAN', '1e300']
G = {"n": NUM, "k": SMALL, "s": STR, "r": RE, "a": ARR, "b": BYT, "m": MAPS, "f": FUN, "i": IMG, "C": COL,
     "w": ["0", "1", "0.5"], "S": ['SF', 'SF', 'SF', 'SC'], "d": ['DP', 'raster3dDepth(3, 3)'], "t": ['MS'], "M": ['MT', 'MT', 'zeros(16)', 'zeros(15)'], "c": ['CH'], "o": ['CO', 'coroutine(yielder, 1)']}
KINDS = list(G)
# функції господаря, яких компілятор не знає напам'ять, оголошують модулі lib - беремо ті самі рядки
LIB = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../lib")
EXT = {}
for p in sorted(glob.glob(LIB + "/*.nx")):
    for m in re.finditer(r"^extern func (\w+)\(.*$", open(p, encoding="utf-8").read(), re.M):
        EXT[m[1]] = m[0]


def val(k):
    if k != "w" and (k == "x" or random.random() < 0.12):
        k = random.choice(KINDS)
        if random.random() < 0.15:
            return random.choice(["null", "true", "false", "LAST", "LAST", "AR"])
    if k == "a" and random.random() < 0.15:
        return "AR"
    return random.choice(G[k])


for e in sorted({f for f, _ in fs} & set(EXT)):
    print(EXT[e])
print('''var NAN = 0 - sqrt(-1)
var INF = 1e308 * 10
var NINF = 0 - INF
func repeat2(n) {
    var r = []
    for i in 0..n {
        append(r, i)
    }
    return r
}
func zeros(n) {
    var r = []
    for i in 0..n {
        append(r, 0)
    }
    return r
}
func num(x) {
    return 1
}
func two(a, b) {
    return a
}
func thrower(x) {
    throw "навмисне"
}
var AR = [5, 3, 9, 1, 7, 2, 8]
func mut(x) {
    if len(AR) > 60 {
        clear(AR)
    } else {
        append(AR, x)
        append(AR, "z")
    }
    return 0
}
func yielder(x) {
    yield(x)
    var y = 0
    y = yield(2)
    return y
}
var IM = imageCreate(40, 30)
var PNG = [137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0, 31, 21, 196, 137, 0, 0, 0, 13, 73, 68, 65, 84, 120, 156, 99, 248, 207, 192, 240, 31, 0, 5, 0, 1, 255, 137, 153, 61, 29, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130]
var SF = surfaceOpen("t", 60, 40)
var SC = surfaceOpen("c", 8, 8)
surfaceClose(SC)
var DP = raster3dDepth(40, 30)
var MS = raster3dMesh([0, 0, 0, 1, 0, 0, 0, 1, 0], [0, 0, 1, 0, 0, 1], null, [0, 1, 2])
var MT = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
var CH = newChannel()
var CO = coroutine(yielder, 1)
var MP = newMap()
var LAST = null
var OK = 0
func mark(i) {
    writeFile("mark", toString(i))
}''')
for i in range(N):
    if i % 50 == 0:
        if i:
            print("}")
        print("func part%d() {" % (i // 50))
    name, sig = random.choice(fs)
    must, _, opt = sig.partition("?")
    a = [val(k) for k in must]
    for k in opt:
        if random.random() < 0.5:
            break
        a.append(val(k))
    if name in EXT:     # кількість аргументів extern-функції перевіряє компілятор
        want = len([x for x in EXT[name].partition("(")[2].partition(")")[0].split(",") if x.strip()])
        a = (a + [val("x") for _ in range(want)])[:want]
    elif a and "w" not in sig and random.random() < 0.03:
        a.pop()
    print("    mark(%d)\n    try {\n        LAST = %s(%s)\n        OK = OK + 1\n    } catch (e) {\n    }" % (i, name, ", ".join(a)))
print("}")
for p in range((N + 49) // 50):
    print("part%d()" % p)
print('print("вдалих " + toString(OK))')

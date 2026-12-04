# Генератор випадків для диференційного фазингу regex (tests/nxhost/regex_fuzz.sh).
# Рядок: шаблон<TAB>вхід<TAB>заміна, кожне поле - UTF-16 одиниці в hex (по 4 цифри).
#   python3 regex_fuzz_gen.py режим зерно кількість
# Режими: syntax - дерево конструкцій; errors - випадкові метасимволи (помилки
# шаблону); unicode - категорії, \w \d \s \b, (?i) на всьому BMP.
import random
import sys


def enc(s):
    b = s.encode('utf-16-le', 'surrogatepass')
    return ''.join('%04X' % (b[i] | (b[i + 1] << 8)) for i in range(0, len(b), 2))


MODE = sys.argv[1]
R = random.Random(int(sys.argv[2]))
N = int(sys.argv[3])


def mode_syntax():
    alph = ['a', 'b', 'c', 'A', 'B', '1', '2', ' ', '\n', '_', '-', '.', 'я', 'Я', 'ї', 'Ї',
            'k', 'K', 'K', 's', 'ſ', 'é', '́', '\t', 'x', 'X', 'i', 'I', 'İ', 'ı']

    def lit():
        c = R.choice(alph + ['\\.', '\\\\', '\\/', '\\t', '\\n', '\\u0041', '\\x61', '\\-', '\\ ', '{', '}', ']', '#',
                             '\\$', '\\(', '\\*', '\\0', '\\12', '\\cA', '\\e', '\\a', '\\f', '\\v'])
        if c == '\n' and R.random() < .5:
            c = '\\n'
        return c

    def cls():
        items = []
        for _ in range(R.randint(1, 4)):
            r = R.random()
            if r < .3:
                items.append(R.choice(['a-c', 'A-Z', '0-9', 'а-я', 'А-Я', 'x-z', 'a-z', '!-/']))
            elif r < .5:
                items.append(R.choice(['\\d', '\\w', '\\s', '\\D', '\\W', '\\S', '\\p{L}', '\\p{Lu}', '\\P{L}', '\\p{N}',
                                       '\\p{IsCyrillic}', '\\p{Ll}', '.', '\\b', '-', '\\]', '\\\\', '^']))
            else:
                items.append(R.choice(alph).replace(']', '\\]').replace('\\', '\\\\'))
        s = '[' + ('^' if R.random() < .3 else '') + ''.join(items)
        if R.random() < .1:
            s += '-[' + R.choice(['aeiou', 'b', '\\d']) + ']'
        return s + ']'

    def quant():
        q = R.choice(['*', '+', '?', '{2}', '{1,3}', '{0,}', '{2,}', '{0,1}', '{,2}', '{3,2}', '{1}'])
        if R.random() < .3:
            q += '?'
        return q

    def atom(d):
        r = R.random()
        if d > 3:
            r = r * 0.5
        if r < .35:
            return lit()
        if r < .45:
            return cls()
        if r < .55:
            return R.choice(['\\d', '\\w', '\\s', '\\D', '\\W', '\\S', '.', '\\p{L}', '\\p{N}', '\\P{L}', '\\p{Lu}'])
        if r < .62:
            return R.choice(['^', '$', '\\b', '\\B', '\\A', '\\z', '\\Z', '\\G'])
        if r < .66:
            return R.choice(['\\1', '\\2', '\\k<n>', '\\k<1>', '(?i)', '(?m)', '(?s)', '(?-i)', '(?x)', '(?n)', '(?#c)'])
        pre = R.choice(['(', '(', '(?:', '(?<n>', "(?'m'", '(?=', '(?!', '(?<=', '(?<!', '(?>', '(?i:', '(?m:',
                        '(?s-i:', '(?<2>'])
        return pre + alt(d + 1) + ')'

    def seq(d):
        out = ''
        for _ in range(R.randint(0, 4)):
            a = atom(d)
            if R.random() < .3:
                a += quant()
            out += a
        return out

    def alt(d):
        s = seq(d)
        while R.random() < .25:
            s += '|' + seq(d)
        return s

    def inp():
        return ''.join(R.choice(alph) for _ in range(R.randint(0, 14)))

    def rep():
        return R.choice(['', 'X', '$1', '$2', '${n}', '${m}', '$0', '$&', '$$', '$`', "$'", '$+', '$_', '$9', '${zz}',
                         '[$1|$2]', '$', '$1x$', '${1}', '$12', '${n'])

    for _ in range(N):
        p = alt(0)
        if R.random() < .05:
            p = p[:max(0, len(p) - R.randint(1, 3))]   # обрізаний - помилки
        print(enc(p) + '\t' + enc(inp()) + '\t' + enc(rep()))


def mode_errors():
    tok = list('()[]{}|^$.*+?\\-,:=!<>\'#&0123456789aAbBkKpPdDwWsSxuczZG _\n') + [
        '\\p{L}', '\\p{Is', '\\k<', '(?<', '(?', '(?<=', '(?#', '{2,3}', '\\u00', '\\x4', '[^', '-[', '\\c', '(?x)',
        '(?i)', '\\8', '\\10', 'я', '😀', '\ud800', '[:alpha:]', '{1,}', '\\p{IsCyrillic}', '\\P{Lu}',
        '(?<n>', "(?'n'", '\\k<n>', "\\k'n'", '\\<n>', '${n}', '(?n)', '(?<1>', '(?<-n>', '(?(']
    for _ in range(N):
        p = ''.join(R.choice(tok) for _ in range(R.randint(1, 10)))
        s = ''.join(R.choice('aAbB01 \n_-яЯ😀.:[]{}()') for _ in range(R.randint(0, 10)))
        rep = ''.join(R.choice(['$', '1', '2', '{', '}', 'n', '0', '&', '`', "'", '+', '_', 'x', '$$'])
                      for _ in range(R.randint(0, 6)))
        print(enc(p) + '\t' + enc(s) + '\t' + enc(rep))


def mode_unicode():
    cats = ('L Lu Ll Lt Lm Lo M Mn Mc Me N Nd Nl No Z Zs Zl Zp C Cc Cf Cs Co Cn P Pc Pd Ps Pe Pi Pf Po S Sm Sc Sk So '
            'IsCyrillic IsBasicLatin IsGreek IsGreekandCoptic IsArabic IsCJKUnifiedIdeographs IsSpecials '
            'IsLatin-1Supplement IsCyrillicSupplement IsHighSurrogates Foo Isfoo').split()

    def rc():
        r = R.random()
        if r < .4:
            return chr(R.randint(0, 0x2FF))
        if r < .6:
            return chr(R.randint(0x370, 0x52F))
        if r < .7:
            return chr(R.randint(0x1E00, 0x1FFF))
        if r < .8:
            return chr(R.randint(0x2000, 0x2BFF))
        return chr(R.randint(0, 0xFFFF))

    def esc(c):
        return '\\u%04X' % ord(c)

    for _ in range(N):
        k = R.random()
        if k < .3:
            p = '(?i)' + ''.join(esc(rc()) for _ in range(R.randint(1, 2)))
        elif k < .45:
            a, b = sorted([ord(rc()), ord(rc())])
            p = '(?i)[' + ('^' if R.random() < .3 else '') + '\\u%04X-\\u%04X]' % (a, b)
        elif k < .7:
            p = ('(?i)' if R.random() < .3 else '') + '\\' + R.choice('pP') + '{' + R.choice(cats) + '}'
        elif k < .85:
            p = R.choice(['\\w+', '\\d+', '\\s+', '\\W+', '\\D', '\\S+', '\\b.', '.\\b', '\\B', '[\\w-]+', '[^\\s]+',
                          '(?i)(.)\\1', '(?i)\\w', '(?i)[^a-z]+'])
        else:
            p = '(?i)' + esc(rc()) + '+'
        s = ''.join(rc() for _ in range(R.randint(1, 24)))
        if R.random() < .3 and p.startswith('(?i)\\u'):
            s += ''.join(chr(R.randint(0, 0xFFFF)) for _ in range(3))
        print(enc(p) + '\t' + enc(s) + '\t' + enc('<$0>'))


{'syntax': mode_syntax, 'errors': mode_errors, 'unicode': mode_unicode}[MODE]()

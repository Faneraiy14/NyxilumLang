# Генератор .nx-скрипта для tests/nxhost/regex_diff.sh: випадки regex_fuzz_gen.py
# (hex UTF-16: шаблон, вхід, заміна) -> виклики c(...) з літералами "\uXXXX".
#   python3 regex_diff_gen.py cases.txt > diff.nx
import sys

def lit(h):
    return '"' + ''.join('\\u' + h[i:i + 4] for i in range(0, len(h), 4)) + '"'

print('''func c(p, s, r) {
    try {
        print("T " + toString(regexTest(s, p)))
        print("M " + toString(regexMatch(s, p)))
        print("A " + toString(regexFindAll(s, p)))
        print("R " + toString(regexReplace(s, p, r)))
    } catch (e) {
        print("E " + e)
    }
}''')
for line in open(sys.argv[1]).read().split('\n'):
    f = line.split('\t')
    if len(f) < 3:
        continue
    print('c(%s, %s, %s)' % (lit(f[0]), lit(f[1]), lit(f[2])))

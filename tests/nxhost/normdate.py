"""normdate.py ФАЙЛ TZ - для timecrypto_test.sh: parseDate рядка лише з часом ("10:30", "t") чи без року
("January 15", "m") бере поточну дату/рік, тож число щодня інше і золото (Етап 4) ламалося б наступного
дня. Кожен результат parseDate -> місцевий час у тому ж поясі (через `date`, тож літній час і POSIX-TZ
пораховано): вхід лише з часу ("10:30", "10:30 PM", "10:30 P") -> «сьогодні HH:MM:SS» (дата має бути
сьогоднішня), решта в поточному році -> «поточний рік-MM-DD HH:MM:SS», інше - як є. «Сьогодні» - лише
за виглядом входу, не за збігом дати: інакше "January 15" 15 січня ставало б «сьогодні» (аудит). TZ "-" - без TZ (системний /etc/localtime)."""
import os
import re
import subprocess
import sys

path, tz = sys.argv[1], sys.argv[2]
env = dict(os.environ)
if tz == "-":
    env.pop("TZ", None)
else:
    env["TZ"] = tz


def date(*args):
    r = subprocess.run(["date", *args], env=env, capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else None


today = date("+%Y-%m-%d")
pat = re.compile(r"^(parseDate\(.*\) -> )(-?\d+)$")
timeonly = re.compile(r"^parseDate\(\d{1,2}:\d{2}(?::\d{2})?(?: ?[AaPp][Mm]?)?, ")
out = []
with open(path, encoding="utf-8", errors="surrogateescape") as f:
    for line in f:
        m = pat.match(line.rstrip("\n"))
        if m and today:
            loc = date("-d", "@" + m.group(2), "+%Y-%m-%d %H:%M:%S")
            if loc and timeonly.match(line) and loc[:10] == today:
                line = "%sсьогодні %s\n" % (m.group(1), loc[11:])
            elif loc and loc[:4] == today[:4]:
                line = "%sпоточний рік%s\n" % (m.group(1), loc[4:])
        out.append(line)
with open(path, "w", encoding="utf-8", errors="surrogateescape") as f:
    f.writelines(out)

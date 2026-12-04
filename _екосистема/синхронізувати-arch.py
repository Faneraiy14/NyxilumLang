#!/usr/bin/env python3
"""Перенести в .arch/ проєктів на ноутбуці файли, які хмарна сесія підготувала в architecture-backup
(_екосистема/arch-нове/). Запускати на НОУТБУЦІ після git pull architecture-backup — і бажано ДО того, як автобекап
встигне щось перезаписати (він і так не зламає: нові версії лежать окремо, в arch-нове/).

Безпечно: файл переноситься, лише якщо на ноутбуці лежить ТА САМА стара версія, яку бачила хмарна сесія (звіряння
sha256), або файлу ще нема (для нових, як decisions.txt). Якщо файл на ноутбуці вже змінився — НЕ перезаписує,
а пише «конфлікт»: тоді злити руками (нова версія — у arch-нове/<проєкт>/<файл>).

  python3 _екосистема/синхронізувати-arch.py            показати, що буде зроблено (нічого не змінює)
  python3 _екосистема/синхронізувати-arch.py --apply    перенести
  --projects ~/Projects                                 де лежать проєкти (типово ~/Projects)
"""
import hashlib
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
NEW = os.path.join(HERE, "arch-нове")


def sha(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest() if os.path.exists(path) else None


def main():
    apply = "--apply" in sys.argv
    projects = os.path.expanduser("~/Projects")
    if "--projects" in sys.argv:
        projects = os.path.expanduser(sys.argv[sys.argv.index("--projects") + 1])
    manifest = json.load(open(os.path.join(NEW, "manifest.json"), encoding="utf-8"))["files"]
    done = ready = same = conflict = missing = 0
    for proj, files in sorted(manifest.items()):
        arch = os.path.join(projects, proj, ".arch")
        if not os.path.isdir(os.path.join(projects, proj)):
            print(f"  пропущено {proj}: нема теки {os.path.join(projects, proj)}")
            missing += 1
            continue
        for name, old_sha in files.items():
            src, dst = os.path.join(NEW, proj, name), os.path.join(arch, name)
            cur = sha(dst)
            if cur == sha(src):
                same += 1                                       # уже перенесено
                continue
            if cur is None or cur == old_sha:                   # нового ще нема, або на ноутбуці та сама стара версія
                if apply:
                    os.makedirs(arch, exist_ok=True)
                    shutil.copy2(src, dst)
                    done += 1
                else:
                    ready += 1
                    print(f"  буде перенесено: {proj}/.arch/{name}")
            else:
                conflict += 1
                print(f"  КОНФЛІКТ {proj}/.arch/{name}: на ноутбуці файл змінився після бекапу — не перезаписую; "
                      f"нова версія: {src}")
    if apply:
        print(f"Перенесено: {done}; вже були: {same}; конфліктів: {conflict}; проєктів без теки: {missing}.")
    else:
        print(f"Буде перенесено: {ready}; вже є: {same}; конфліктів: {conflict}; проєктів без теки: {missing}. "
              f"Щоб перенести — додай --apply.")


if __name__ == "__main__":
    main()

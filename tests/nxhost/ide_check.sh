#!/bin/bash
# ide_check.sh - команда nx ide (nxhost-nx/main.nx, nhCmdIde) і те, на що спирається Nx IDE: nxPath() після оновлення
# nx під час роботи (hExe) та рядок версій nx update-self --check. Сама IDE - у репозиторії NyxilumIDE, тут - підставна.
# Запуск: NX_NEXT_NX=/шлях/nx bash tests/nxhost/ide_check.sh
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NB="${NX_NEXT_NX:?NX_NEXT_NX}"
W="$(mktemp -d)"
trap 'rm -rf "$W"' EXIT
W="$(cd "$W" && pwd -P)"     # macOS: /var - посилання на /private/var
unset NX_IDE_HOME NX_TOOLS
fail=0
ok() { if [ "$2" = "$3" ]; then echo "  OK $1"; else echo "  ПРОВАЛ $1: «$2», чекали «$3»"; fail=1; fi; }
D="$W/моя тека"
mkdir -p "$D/tools" "$W/клон/src" "$W/bin" && cp "$NB" "$D/nx" && cp "$ROOT/tools/update-self.nx" "$D/tools/"
"$D/nx" ide > "$W/o" 2> "$W/e"; ok "без IDE - код 1" "$?" 1
ok "і сказано, де шукав" "$(grep -c "моя тека/ide/src/ide.nx" "$W/e"),$(wc -c < "$W/o" | tr -d ' ')" "1,0"
mkdir -p "$D/ide/src"
printf 'import "near.nx"\nprint(where() + "|" + scriptDir() + "|" + join(scriptArgs(), ","))\n' | tee "$D/ide/src/ide.nx" > "$W/клон/src/ide.nx"
printf 'func where() { return "поруч" }\n' > "$D/ide/src/near.nx"
printf 'func where() { return "клон" }\n' > "$W/клон/src/near.nx"
ln -s "$D/nx" "$W/bin/nx"
ok "nx ide через посилання в PATH, тека - аргументом" "$(cd / && PATH="$W/bin:$PATH" nx ide "мої програми" 2>&1)" "поруч|$D/ide/src|мої програми"
ok "без теки" "$("$D/nx" ide 2>&1)" "поруч|$D/ide/src|"
ok "NX_IDE_HOME - головніше" "$(NX_IDE_HOME="$W/клон" "$D/nx" ide 2>&1)" "клон|$W/клон/src|"
ok "NX_IDE_HOME без IDE - та, що поруч" "$(NX_IDE_HOME="$W/нема" "$D/nx" ide 2>&1)" "поруч|$D/ide/src|"
ok "nx ide --help - підказка, а не вікно" "$("$D/nx" ide --help 2>&1 | head -1)" "Використання: nx ide [тека з програмами або файл]"
# оновлення під час роботи: nx -> nx.old, на його місці новий, старий стерто (так робить nx update-self)
cat > "$W/long.nx" <<'N'
func main() {
    print(nxPath())
    movePath(nxPath(), nxPath() + ".old")
    copyFile(scriptArgs()[0], scriptArgs()[1])
    print(nxPath())
    deleteFile(scriptArgs()[1] + ".old")
    print(nxPath())
    print(trim(procRun(nxPath(), ["--version"]).stdout) != "")
}
main()
N
cp "$NB" "$D/upd"
ok "nxPath() після оновлення - новий nx" "$("$D/upd" "$W/long.nx" "$NB" "$D/upd" 2>&1 | tr '\n' ' ')" "$D/upd $D/upd $D/upd True "
# рядок, з якого Nx IDE дізнається про нову версію (NyxilumIDE/src/update.nx, parseUpdateCheck)
rid=$(case "$(uname -s)-$(uname -m)" in (Linux-x86_64) echo linux-x64 ;; (Linux-*) echo linux-arm64 ;; (Darwin-arm64) echo osx-arm64 ;; (*) echo osx-x64 ;; esac)     # дужка перед шаблоном - для bash 3.2 (macOS)
printf '[{"tag_name":"v99.1.2","assets":[{"name":"nx-%s.tar.gz","browser_download_url":"file:///nema"}]}]' "$rid" > "$W/r.json"
ok "update-self --check - рядок для Nx IDE" "$(NX_UPDATE_RELEASES="$W/r.json" "$D/nx" update-self --check 2>&1 | sed -E 's/v[0-9][^ ]*   /vX   /' | tr '\n' '|')" "Встановлено: vX   останній: v99.1.2|Є оновлення: nx update-self|"
sed 's/v99.1.2/v2.0.0-dev/' "$W/r.json" > "$W/r0.json"
ok "і коли оновлень нема" "$(NX_UPDATE_RELEASES="$W/r0.json" "$D/nx" update-self --check --version v2.0.0-dev 2>&1 | tail -1)" "Оновлення нема - це найновіша версія."
printf 'guiWindow("a", 1, 2)\n' > "$W/g.nx"; printf 'drawRect(1)\n' > "$W/c.nx"
printf 'notify("a", "b")\n' > "$W/n.nx"
ok "notify 1.x - підказка про lib/notify" "$("$D/nx" "$W/n.nx" 2>&1 | grep -c 'import "notify"')" 1
ok "gui*/полотно 1.x - зрозуміла помилка" "$(for f in g c; do "$D/nx" "$W/$f.nx" 2>&1 | grep -c 'були лише в nx 1.x'; done | tr '\n' ' ')" "1 1 "
if [ $fail = 0 ]; then echo "ide: OK"; else echo "ide: ПРОВАЛ"; exit 1; fi

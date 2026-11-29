#!/bin/bash
# x509_cross.sh - sys/x509 проти OpenSSL як еталона (лише тут, у тесті): розбір сотень
# згенерованих сертифікатів, перевірка імені хоста проти `openssl x509 -checkhost`, фазинг
# зіпсованими копіями (без падінь; приймаємо не більше, ніж еталон). Див. x509_cross.py.
# Запуск: bash tests/systems/x509_cross.sh   (NX=...; SEED=...; COUNT=...)
cd "$(dirname "${BASH_SOURCE[0]}")" || exit 1
ROOT="$(cd ../.. && pwd)"
NX="${NX:-nx}"
export NX_LIB="$ROOT/lib" NX_PATH="${NX_PATH:-$ROOT/lib}"
python3 -c "import cryptography" 2>/dev/null || { echo "⚠️  пакета cryptography немає - x509 проти OpenSSL пропущено"; exit 0; }
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
"$NX" compile-native x509_dump.nx -o "$W/drv" --target linux-x64 >"$W/build.log" 2>&1 || { cat "$W/build.log"; echo "❌ x509_dump.nx не скомпілювався"; exit 1; }
python3 x509_cross.py "$W/drv" "$W" "${SEED:-1}" "${COUNT:-300}"

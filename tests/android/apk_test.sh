#!/bin/bash
# 5.7: APK без Gradle (javac -> d8 -> aapt2 -> zipalign -> apksigner) з libnx.so (nxc --so --jni) і запуск
# на пристрої/емуляторі adb: застосунок кличе nx через JNI і пише результат у logcat (мітка NXTEST).
# Запуск: bash tests/android/apk_test.sh [ТЕКА]; потрібні ANDROID_HOME (типово ~/Android/Sdk) з
# build-tools і platforms/android-35, JDK, adb-пристрій (ANDROID_SERIAL). Ключ - debug.keystore.
set -e
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
. "$ROOT/tests/common.sh"
nx_need_nxc
W="${1:-$(mktemp -d)}"
mkdir -p "$W"
SDK="${ANDROID_HOME:-$HOME/Android/Sdk}"
BT="$(ls -d "$SDK"/build-tools/* | tail -1)"
JAR="$SDK/platforms/android-35/android.jar"
KS="${NX_KEYSTORE:-$HOME/.android/debug.keystore}"
[ -f "$KS" ] || { echo "нема ключа $KS (створи: keytool -genkeypair -keystore $KS -alias androiddebugkey -storepass android -keypass android -keyalg RSA -validity 10000 -dname CN=Android)"; exit 1; }
A="$ROOT/tests/android/app"
NX_JNI=com/nyxilum/nxtest/Nx NXC="$NXC" bash "$ROOT/nxhost-nx/build.sh" "$W/so" --so-arm64 > /dev/null
readelf --dyn-syms -W "$W/so/libnx.so" | grep -q "Java_com_nyxilum_nxtest_Nx_run" || { echo "ПРОВАЛ: нема Java_..._run"; exit 1; }
mkdir -p "$W/classes" "$W/dex" "$W/apk/lib/arm64-v8a"
javac --release 11 -cp "$JAR" -d "$W/classes" $(find "$A/src" -name "*.java")
"$BT/d8" --min-api 24 --lib "$JAR" --output "$W/dex" $(find "$W/classes" -name "*.class")
"$BT/aapt2" link -o "$W/base.apk" -I "$JAR" --manifest "$A/AndroidManifest.xml" --min-sdk-version 24 --target-sdk-version 35
cp "$W/dex/classes.dex" "$W/apk/"
cp "$W/so/libnx.so" "$W/apk/lib/arm64-v8a/"
# .so - без стиснення й з вирівнюванням 16 КБ: тоді бібліотека вантажиться прямо з APK і без extractNativeLibs
(cd "$W/apk" && zip -q "$W/base.apk" classes.dex && zip -q -0 -r "$W/base.apk" lib)
"$BT/zipalign" -f -P 16 4 "$W/base.apk" "$W/aligned.apk"
"$BT/zipalign" -c -P 16 4 "$W/aligned.apk" > /dev/null || { echo "ПРОВАЛ: zipalign -c -P 16"; exit 1; }
unzip -v "$W/aligned.apk" lib/arm64-v8a/libnx.so | grep -q " Stored " || { echo "ПРОВАЛ: libnx.so стиснутий в APK"; exit 1; }
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android --out "$W/nxtest.apk" "$W/aligned.apk"
echo "APK: $W/nxtest.apk"
if ! command -v adb > /dev/null || [ "$(adb get-state 2>/dev/null)" != device ]; then echo "(adb-пристрою нема - лише збірка)"; exit 0; fi
adb install -r -g "$W/nxtest.apk" > /dev/null
adb logcat -c
adb shell am start -W -n com.nyxilum.nxtest/.MainActivity > /dev/null
line=""
for i in $(seq 1 60); do
    line=$(adb logcat -d -s NXTEST:I | grep "NXTEST" | tail -1)
    [ -n "$line" ] && break
    sleep 1
done
adb shell am force-stop com.nyxilum.nxtest
adb uninstall com.nyxilum.nxtest > /dev/null
echo "$line"
exp='code=3 out={"привіт":"Ґанок","сума":42,"потік":42,"echo":"J[Ґанок 👋<0>x]10","up":"ҐАНОК","boom":"null | виняток у Java: java.lang.IllegalStateException: бум x","nocls":true,"nometh":true,"again":"-16","worker":"null True","nullret":"null null","dot":"null True"} again=-16'
case "$line" in *"$exp"*) echo "APK з nx через JNI: OK"; exit 0 ;; esac
echo "ПРОВАЛ: чекали «$exp»"
adb logcat -d | grep -iE "nxtest|FATAL|libnx|DEBUG" | tail -30
exit 1

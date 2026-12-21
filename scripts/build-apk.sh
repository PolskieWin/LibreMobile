#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${OUT_DIR:-$ROOT_DIR/out}"
WORK_DIR="${WORK_DIR:-$ROOT_DIR/build-apk}"
VERSION="${VERSION:-4.30}"
SO_PATH="${1:-$ROOT_DIR/out/arm64-v8a/libremobile.so}"

if [ ! -f "$SO_PATH" ]; then
    echo "Missing libremobile.so at: $SO_PATH" >&2
    exit 1
fi

SDK_ROOT="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-/usr/local/lib/android/sdk}}"
if [ -d "$SDK_ROOT/build-tools" ]; then
    if ! command -v aapt2 >/dev/null 2>&1 || \
       ! command -v d8 >/dev/null 2>&1 || \
       ! command -v zipalign >/dev/null 2>&1 || \
       ! command -v apksigner >/dev/null 2>&1; then
        BT_DIR="$(find "$SDK_ROOT/build-tools" -maxdepth 1 -mindepth 1 | sort -V | tail -n 1)"
        if [ -n "$BT_DIR" ] && [ -d "$BT_DIR" ]; then
            export PATH="$PATH:$BT_DIR"
        fi
    fi
fi

ANDROID_JAR="${ANDROID_JAR:-/data/data/com.termux/files/home/.android-sdk/android.jar}"
if [ ! -f "$ANDROID_JAR" ] && [ -d "$SDK_ROOT/platforms" ]; then
    ANDROID_JAR="$(find "$SDK_ROOT/platforms" -name android.jar | sort -V | tail -n 1)"
fi
if [ ! -f "$ANDROID_JAR" ]; then
    echo "Missing android.jar (set ANDROID_JAR or ANDROID_SDK_ROOT)" >&2
    exit 1
fi

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR/res_compiled" "$WORK_DIR/gen" "$WORK_DIR/classes" "$WORK_DIR/dex" \
         "$WORK_DIR/assets/compat" "$WORK_DIR/apk_root/lib/arm64-v8a" "$OUT_DIR"

if [ -f "$ROOT_DIR/compat/list.txt" ]; then
    cp "$ROOT_DIR/compat/list.txt" "$WORK_DIR/assets/compat/list.txt"
fi

KEYSTORE="${KEYSTORE:-$HOME/.android/libre-plugin-debug.keystore}"
KS_ALIAS="${KS_ALIAS:-androiddebugkey}"
KS_PASS="${KS_PASS:-android}"
KEY_PASS="${KEY_PASS:-$KS_PASS}"
if [ ! -f "$KEYSTORE" ]; then
    KEYSTORE="$WORK_DIR/debug.keystore"
    keytool -genkeypair -keystore "$KEYSTORE" \
        -storepass "$KS_PASS" -keypass "$KEY_PASS" -alias "$KS_ALIAS" \
        -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=LibreMobile, OU=PolskieWin, O=LibreMobile, C=PL"
fi

aapt2 compile --dir "$ROOT_DIR/src/main/res" -o "$WORK_DIR/res_compiled"
aapt2 link \
    -o "$WORK_DIR/base.apk" \
    --manifest "$ROOT_DIR/src/main/AndroidManifest.xml" \
    -A "$WORK_DIR/assets" \
    -I "$ANDROID_JAR" \
    --java "$WORK_DIR/gen" \
    -R "$WORK_DIR/res_compiled"/*.flat \
    --auto-add-overlay

javac -Xlint:-options -source 8 -target 8 -classpath "$ANDROID_JAR" -d "$WORK_DIR/classes" \
    "$WORK_DIR/gen/org/libre/mobile/renderer/R.java" \
    "$ROOT_DIR/src/main/java/org/libre/mobile/renderer/PluginMainActivity.java"

CLASS_FILES=()
while IFS= read -r -d '' f; do
    CLASS_FILES+=("$f")
done < <(find "$WORK_DIR/classes" -name '*.class' -print0)

d8 --min-api 24 --lib "$ANDROID_JAR" --output "$WORK_DIR/dex" "${CLASS_FILES[@]}"

cp "$WORK_DIR/base.apk" "$WORK_DIR/packaged_unaligned.apk"
cp "$WORK_DIR/dex/classes.dex" "$WORK_DIR/apk_root/classes.dex"
cp "$SO_PATH" "$WORK_DIR/apk_root/lib/arm64-v8a/libremobile.so"

(cd "$WORK_DIR/apk_root" && zip -q -r "$WORK_DIR/packaged_unaligned.apk" classes.dex lib/arm64-v8a/libremobile.so)

zipalign -p -f 4 "$WORK_DIR/packaged_unaligned.apk" "$WORK_DIR/aligned.apk"

FINAL_APK="$OUT_DIR/LibreMobile-v${VERSION}-Plugin-arm64-v8a.apk"
export KS_PASS KEY_PASS
apksigner sign \
    --ks "$KEYSTORE" \
    --ks-key-alias "$KS_ALIAS" \
    --ks-pass "env:KS_PASS" \
    --key-pass "env:KEY_PASS" \
    --out "$FINAL_APK" \
    "$WORK_DIR/aligned.apk"

apksigner verify --verbose --print-certs "$FINAL_APK"
rm -rf "$WORK_DIR"
echo "Built plugin APK: $FINAL_APK"

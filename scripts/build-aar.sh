#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${OUT_DIR:-$ROOT_DIR/out}"
WORK_DIR="${WORK_DIR:-$ROOT_DIR/build-aar}"
VERSION="${VERSION:-4.30}"
SO_PATH="${1:-$ROOT_DIR/out/arm64-v8a/libremobile.so}"

if [ ! -f "$SO_PATH" ]; then
    echo "Missing libremobile.so at: $SO_PATH" >&2
    exit 1
fi

SDK_ROOT="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-/usr/local/lib/android/sdk}}"
ANDROID_JAR="${ANDROID_JAR:-/data/data/com.termux/files/home/.android-sdk/android.jar}"
if [ ! -f "$ANDROID_JAR" ] && [ -d "$SDK_ROOT/platforms" ]; then
    ANDROID_JAR="$(find "$SDK_ROOT/platforms" -name android.jar | sort -V | tail -n 1)"
fi
if [ ! -f "$ANDROID_JAR" ]; then
    echo "Missing android.jar (set ANDROID_JAR or ANDROID_SDK_ROOT)" >&2
    exit 1
fi

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR/classes" "$WORK_DIR/aar/jni/arm64-v8a" "$WORK_DIR/aar/assets/compat" "$WORK_DIR/aar/res" "$OUT_DIR"

javac -Xlint:-options -source 8 -target 8 -classpath "$ANDROID_JAR" -d "$WORK_DIR/classes" \
    "$ROOT_DIR/sdk/src/main/java/org/libre/mobile/sdk/LibreMobileSdk.java"

jar cf "$WORK_DIR/aar/classes.jar" -C "$WORK_DIR/classes" .
cp "$ROOT_DIR/sdk/AndroidManifest.xml" "$WORK_DIR/aar/AndroidManifest.xml"
cp "$ROOT_DIR/sdk/proguard.txt" "$WORK_DIR/aar/proguard.txt"
cp "$SO_PATH" "$WORK_DIR/aar/jni/arm64-v8a/libremobile.so"
cp "$ROOT_DIR/compat/list.txt" "$WORK_DIR/aar/assets/compat/list.txt"
: > "$WORK_DIR/aar/R.txt"

FINAL_AAR="$OUT_DIR/libremobile-v${VERSION}-android.aar"
rm -f "$FINAL_AAR"
(cd "$WORK_DIR/aar" && zip -q -r "$FINAL_AAR" AndroidManifest.xml classes.jar R.txt proguard.txt jni assets res)

rm -rf "$WORK_DIR"
echo "Built Android AAR: $FINAL_AAR"

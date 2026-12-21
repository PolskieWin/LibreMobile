#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${OUT_DIR:-$ROOT_DIR/out}"
WORK_DIR="${WORK_DIR:-$ROOT_DIR/build-sdk}"
VERSION="${VERSION:-4.30}"
SO_PATH="${1:-$ROOT_DIR/out/arm64-v8a/libremobile.so}"

if [ ! -f "$SO_PATH" ]; then
    echo "Missing libremobile.so at: $SO_PATH" >&2
    exit 1
fi

rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR/sdk/jniLibs/arm64-v8a" \
         "$WORK_DIR/sdk/include" \
         "$WORK_DIR/sdk/compat" \
         "$WORK_DIR/sdk/manifest" \
         "$WORK_DIR/sdk/java/org/libre/mobile/sdk" \
         "$OUT_DIR"

cp "$SO_PATH" "$WORK_DIR/sdk/jniLibs/arm64-v8a/libremobile.so"
cp "$ROOT_DIR/src/main/cpp/libremobile.h" "$WORK_DIR/sdk/include/libremobile.h"
cp "$ROOT_DIR/src/main/cpp/libremobile_caps.h" "$WORK_DIR/sdk/include/libremobile_caps.h"
cp "$ROOT_DIR/compat/list.txt" "$WORK_DIR/sdk/compat/list.txt"
cp "$ROOT_DIR/sdk/src/main/java/org/libre/mobile/sdk/LibreMobileSdk.java" \
   "$WORK_DIR/sdk/java/org/libre/mobile/sdk/LibreMobileSdk.java"
cp "$ROOT_DIR/LICENSE" "$WORK_DIR/sdk/LICENSE"

sed "s/__VERSION__/${VERSION}/g" > "$WORK_DIR/sdk/manifest/plugin_metadata.xml" <<'EOF'
<!-- Drop inside <application> for ZalithLauncher / FCL / MojoLauncher / LibreLauncher plugin discovery -->
<meta-data android:name="fclPlugin" android:value="true" />
<meta-data android:name="zalithRendererPlugin" android:value="true" />
<meta-data android:name="renderer" android:value="libre_mobile:libremobile.so:libremobile.so" />
<meta-data android:name="des" android:value="LibreMobile Engine v__VERSION__ (GL 4.6 / Vulkan 1.4)" />
<meta-data android:name="pojavEnv" android:value="POJAV_RENDERER=opengles3_libre_mobile:LIBGL_ES=3:LIBRE_MOBILE_ACTIVE=1:MESA_LOADER_DRIVER_OVERRIDE=zink:MESA_GLSL_VERSION_OVERRIDE=460:MESA_GL_VERSION_OVERRIDE=4.6:allow_higher_compat_version=true:allow_glsl_extension_directive_midshader=true:glsl_zero_init=false:mesa_glthread=false:MESA_DISK_CACHE_SINGLE_FILE=1:MESA_GLSL_CACHE_MAX_SIZE=512M:vblank_mode=0:LIBRE_UNCAPPED_FPS=1:MESA_VK_WSI_PRESENT_MODE=mailbox:ZINK_DESCRIPTORS=auto:LIBRE_MOD_COMPAT_SOAK_DRAIN=1:LIBRE_MOD_COMPAT_VOXY_LOD=1:LIBRE_MOD_COMPAT_DH_LOD=1:LIBRE_MOD_COMPAT_FLASHBACK=1:LIBRE_MOD_COMPAT_E4MC=1:LIBRE_MOD_COMPAT_IMMEDIATELYFAST=1:LIBRE_MOD_COMPAT_IRIS=1:LIBRE_MOD_COMPAT_C2ME=1:LIBRE_MOD_COMPAT_ENTITYCULLING=1:LIBRE_MOD_COMPAT_MODERNFIX=1:LIBRE_MOD_COMPAT_SKINLAYERS3D=1" />
EOF

sed "s/__VERSION__/${VERSION}/g" > "$WORK_DIR/sdk/SDK_INTEGRATION.md" <<'EOF'
# LibreMobile Developer SDK (v__VERSION__)

## Contents
- `jniLibs/arm64-v8a/libremobile.so` — Stripped LTO Android `arm64-v8a` shared library (16 KB ELF page-aligned)
- `include/libremobile.h` — Public C/C++ & JNI API
- `include/libremobile_caps.h` — Layer 1 atomic capability bitmask definitions
- `compat/list.txt` — Layer 2 declarative mod compatibility manifest (`RULE_V1`)
- `java/org/libre/mobile/sdk/LibreMobileSdk.java` — Zero-dependency Java helper
- `manifest/plugin_metadata.xml` — Metadata snippet for Zalith / FCL / Mojo / Libre plugin discovery

## Option 1: Android Library AAR (Recommended for Gradle Launchers)
Download `libremobile-v__VERSION__-android.aar` from GitHub Releases and add it to `app/libs/`:
```gradle
dependencies {
    implementation files("libs/libremobile-v__VERSION__-android.aar")
}
```
Then wire environment variables before launching the JVM:
```kotlin
val capMask = LibreMobileSdk.parseCapabilitiesCsv("IGNORE_UNSUPPORTED_DSA,FORCE_CORE_PROFILE_330")
val env = LibreMobileSdk.buildDefaultEnvironment(capMask)
// Point your launcher's GL/EGL wrapper to libremobile.so alongside Mesa/Zink or MobileGlues
```

## Option 2: Direct `jniLibs` + C/C++ Interop
1. Copy `jniLibs/arm64-v8a/libremobile.so` into `app/src/main/jniLibs/arm64-v8a/`.
2. Copy `compat/list.txt` into `app/src/main/assets/compat/list.txt`.
3. Include `include/libremobile.h` and `include/libremobile_caps.h` in your JNI/C++ bridge if calling `LibreMobile_SetCapabilityMask(mask)` directly, or export `LIBREMOBILE_CAP_MASK=0x...` in the launch environment.
EOF

FINAL_ZIP="$OUT_DIR/LibreMobile-v${VERSION}-SDK-arm64-v8a.zip"
rm -f "$FINAL_ZIP"
(cd "$WORK_DIR/sdk" && zip -q -r "$FINAL_ZIP" .)

rm -rf "$WORK_DIR"
echo "Built Developer SDK ZIP: $FINAL_ZIP"

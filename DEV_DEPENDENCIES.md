# LibreMobile Developer Dependencies & Environment Guide

This document summarizes the result of reviewing the **LibreMobile v4.30** codebase (`CMakeLists.txt`, `src/`, `sdk/`, `scripts/`, `compat/`, and `.github/workflows/build.yml`), listing every tool, library, header, runtime driver, OS interface, and integration requirement developers need to build, package, or embed LibreMobile.

## TL;DR

LibreMobile has **zero third-party build or runtime library dependencies**:

- No Gradle, Maven, Conan, vcpkg, pkg-config, npm, or Git submodules.
- Pure **C++17** (`-fno-rtti -fno-exceptions`, no STL runtime / no `libc++_shared.so` needed) linking only Android NDK system libraries: `log`, `dl`, and `z` (plus implicit Bionic `libc`).
- Zero-dependency **Java 8** using only the Android SDK framework and JDK standard library.
- Single target ABI: **`arm64-v8a`**, `minSdkVersion 24`, plugin `targetSdkVersion 34`, 16 KB ELF page-aligned (`-Wl,-z,max-page-size=16384`).
- **Important:** `libremobile.so` is a compatibility shim and acceleration wrapper, **not** a standalone GPU driver. At runtime, the host launcher or Android system must provide a backing EGL/OpenGL and/or Vulkan library.

---

## 1. Build-Time Tools & SDKs

### Native Library (`libremobile.so`)

| Dependency | Requirement | Version / Constraint | Notes |
| --- | --- | --- | --- |
| **CMake** | Required | `>= 3.22.1` | Enforced by `CMakeLists.txt` (`cmake_minimum_required`). |
| **Android NDK** | Required | `arm64-v8a`, `android-24`+; LLD supporting `-Wl,-z,max-page-size=16384` | Provides `build/cmake/android.toolchain.cmake`, Clang/LLD, sysroot headers/libs, and `llvm-readelf` / `llvm-nm` for CI inspection. CI uses `ANDROID_NDK_LATEST_HOME` on `ubuntu-22.04`. |
| **Ninja** | Optional | Any current | Used in `.github/workflows/build.yml` if installed; Make also works. |

Notes on C++ toolchain flags (`CMakeLists.txt`):
- Compiles with `CXX_STANDARD 17`, `-Wall -Wextra -Oz -flto -ffunction-sections -fdata-sections -fvisibility=hidden -fvisibility-inlines-hidden -fno-rtti -fno-exceptions`.
- Links with `-flto -Wl,--gc-sections -Wl,--strip-all -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,-soname,libremobile.so`.
- Keep the default NDK STL (do **not** force `-DANDROID_STL=c++_shared`, or you will add an unnecessary `libc++_shared.so` dependency). Source files only use header-only `<atomic>` from the C++ standard library.
- Defines `-DVK_NO_PROTOTYPES` (Vulkan function pointers are resolved dynamically, never linked against `libvulkan.so`).
- Older NDKs without Vulkan 1.4 headers still compile: `src/main/cpp/vulkan_fastpath.cpp` defines fallback `#ifndef VK_API_VERSION_1_4` and `LibreVkPhysicalDeviceVulkan14Features`.

### Packaging Scripts (`build-apk.sh`, `build-aar.sh`, `build-sdk-zip.sh`)

| Dependency | Needed For | Notes |
| --- | --- | --- |
| **JDK** (`javac`, `jar`, `keytool`) | `build-apk.sh`, `build-aar.sh` | Scripts compile with `javac -Xlint:-options -source 8 -target 8`. `keytool` is used only when no keystore exists. |
| **Android SDK Platform (`android.jar`)** | `build-apk.sh`, `build-aar.sh` | API 34+ recommended (`targetSdkVersion="34"` in plugin manifest). Set `ANDROID_JAR` or `ANDROID_SDK_ROOT` / `ANDROID_HOME`. |
| **Android SDK Build-Tools** (`aapt2`, `d8`, `zipalign`, `apksigner`) | `build-apk.sh` | Auto-resolved from the highest version directory under `$ANDROID_SDK_ROOT/build-tools` if not on `PATH`. `d8` targets `--min-api 24`. |
| **Signing Keystore** | `build-apk.sh` | Checks `$KEYSTORE`, then `$HOME/.android/libre-plugin-debug.keystore`. If missing, generates an ephemeral RSA-2048 `debug.keystore` (`KS_ALIAS=androiddebugkey`, `KS_PASS=android`). |
| **POSIX / GNU CLI tools** | All scripts & CI | `bash`, `zip`, `unzip`, `find`, `sed`, `sort`, `head`, `tail`, `nproc`, `sha256sum`. |
| **GitHub CLI (`gh`)** | Optional (release verification) | Used for `gh attestation verify` against SLSA build provenance. |

### CI-Only Dependencies (`.github/workflows/build.yml`)

- Runner: `ubuntu-22.04` with preinstalled Android SDK/NDK.
- Actions: `actions/checkout@v4`, `actions/upload-artifact@v4`, `actions/attest-build-provenance@v2`, `softprops/action-gh-release@v2`.
- Permissions: `contents: write`, `id-token: write`, `attestations: write`.

---

## 2. Linked Libraries & Compile-Time Headers

### Linked Native Libraries (`CMakeLists.txt`)

| Library | Flag | Used For |
| --- | --- | --- |
| `liblog.so` | `log` | `__android_log_print` logging (`src/main/cpp/libremobile_internal.h`). |
| `libdl.so` | `dl` | `dlopen`, `dlsym`, `dladdr`, `dlerror` dynamic dispatch. |
| `libz.so` | `z` | `inflateInit2` / `inflate` / `inflateEnd` raw-deflate JAR manifest decompression (`src/main/cpp/mod_inspector.cpp`). |
| `libc.so` | implicit (Bionic) | Standard C, POSIX threads (`pthread_*`), sockets, `madvise`, `sched_setaffinity`, `setrlimit`, `mallopt`, `__system_property_get`. |

Not linked at build time (loaded dynamically at runtime instead): `libandroid.so`, `libEGL.so`, `libGLESv2.so`, `libGLESv3.so`, `libvulkan.so`.

### Header Dependencies

- **Android NDK / Sysroot:** `<jni.h>`, `<android/log.h>`, `<android/native_window.h>`, `<EGL/egl.h>`, `<vulkan/vulkan.h>`, `<vulkan/vulkan_android.h>`, `<sys/system_properties.h>`, `<zlib.h>`.
- **POSIX / Linux / Bionic / C / C++:** `<atomic>`, `<ctype.h>`, `<dirent.h>`, `<dlfcn.h>`, `<errno.h>`, `<fcntl.h>`, `<limits.h>`, `<malloc.h>`, `<math.h>`, `<netinet/in.h>`, `<netinet/tcp.h>`, `<pthread.h>`, `<sched.h>`, `<stddef.h>`, `<stdint.h>`, `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<strings.h>`, `<sys/mman.h>`, `<sys/resource.h>`, `<sys/socket.h>`, `<sys/stat.h>`, `<sys/syscall.h>`, `<time.h>`, `<unistd.h>`.
- **Note for C/C++ SDK consumers:** `src/main/cpp/libremobile.h` unconditionally includes `<jni.h>`. If you only need capability bitmask flags and setter/getter declarations without JNI headers on your include path, include `libremobile_caps.h` directly.

### Java Dependencies

- **Plugin (`src/main/java/org/libre/mobile/renderer/PluginMainActivity.java`):** `android.app.Activity`, `android.graphics.Color`, `android.graphics.Typeface`, `android.os.Bundle`, `android.view.Gravity`, `android.widget.LinearLayout`, `android.widget.TextView`.
- **SDK Helper (`sdk/src/main/java/org/libre/mobile/sdk/LibreMobileSdk.java`):** `android.content.Context`, `java.io.*`, `java.nio.charset.StandardCharsets`, `java.util.*`.

---

## 3. Runtime Dependencies (Not Bundled)

These libraries and OS interfaces are resolved dynamically via `dlopen()` / `dlsym()` or filesystem reads when `libremobile.so` runs.

### Graphics Drivers / Translators

At least one backing library is required depending on mode:

| Mode | Lookup Order in Code | Notes |
| --- | --- | --- |
| **OpenGL / EGL (`sodium_gl_bridge.cpp`)** | `libmojoexec.so` hook -> already-loaded `libEGL_mesa.so`, `libmobileglues.so`, `libGL.so.1` -> `$LIBRE_REAL_EGL` -> `libEGL_mesa.so` / `libmobileglues.so` (searched in `$LIBRE_VERSION_NATIVES_DIR`, `$POJAV_NATIVE_LIB_DIR`, default linker path) -> system `libEGL.so` | GL symbol fallbacks also probe `libGL.so`, `libGL.so.1`, `libGLESv3.so`, and `libGLESv2.so`. `libmojort.so` is explicitly skipped to avoid self-interposition. |
| **Vulkan (`vulkan_fastpath.cpp`)** | Explicit `custom_driver_path` -> `libmojoexec.so` hook -> already-loaded `libmjlvlk.so` -> env vars (`LIBRE_VULKAN_DRIVER`, `LIBRE_TURNIP_DRIVER`, `VULKAN_DRIVER_PATH`, `VK_ICD_FILENAMES`, `VK_DRIVER_FILES`, colon-separated, accepts `.so` or ICD `.json` manifest parsed for `"library_path"`) -> already-loaded `libvulkan_freedreno.so`, `vulkan.adreno.so` -> system `libvulkan.so` | Required for Zink (GL-on-Vulkan) and native Vulkan modes (VulkanMod / Minecraft 26.2+). |

### Optional System & Host-Launcher Symbols

- **`libandroid.so`** (loaded dynamically, optional):
  - `ANativeWindow_fromSurface`, `ANativeWindow_release` (for `nativeSetupVulkanSurface`).
  - Android Dynamic Performance Framework (ADPF): `APerformanceHint_getManager`, `APerformanceHint_createSession`, `APerformanceHint_reportActualWorkDuration`, `APerformanceHint_updateTargetWorkDuration`, `APerformanceHint_closeSession` (skipped gracefully on older Android versions without ADPF).
- **`libmojoexec.so`** (optional host launcher library, checked with `RTLD_NOLOAD` / `RTLD_DEFAULT`):
  - `mojoexec_acq_egl_handle`
  - `mojoexec_acq_vulkan_handle`
- **`RTLD_DEFAULT` optional symbols:**
  - `mallopt` (Bionic allocator decay/purge tuning).
  - `make_big_core_affine` (if provided by the host launcher, called instead of the built-in affinity logic).

### Android / Linux Runtime Interfaces

- **ABI & API:** `arm64-v8a`, Android 7.0+ (`minSdkVersion 24`).
- **Sysfs:** `/sys/devices/soc0/soc_id`, `/sys/devices/system/soc/soc0/id`, `/sys/devices/system/cpu/cpu%u/cpufreq/cpuinfo_max_freq`.
- **Procfs:** `/proc/self/task`, `/proc/thread-self/comm`, `/proc/self/task/<tid>/comm`, `/proc/self/fd`.
- **System properties:** `ro.soc.model`, `ro.board.platform`, `ro.hardware.chipname`, `ro.chipname`, `ro.product.board`, `ro.hardware`.
- **Filesystem paths (optional):**
  - Mods dir (auto-scanned via `LIBRE_MODS_DIR`, `MODS_DIR`, `LIBRE_PROFILE_DIR`, `LIBRE_GAME_DIR`, `POJAV_GAME_DIR`, `MINECRAFT_DIR`, `GAME_DIR`, `getcwd()`, or `$HOME`).
  - Mesa shader cache dir (`MESA_SHADER_CACHE_DIR`, `MESA_GLSL_CACHE_DIR`, `XDG_CACHE_HOME`, `$HOME/.cache`; checks `mesa_shader_cache_sf`, `mesa_shader_cache_db`, `mesa_shader_cache`).

---

## 4. Host Launcher Integration Requirements

### Packaging Options

| Artifact | Contents | Intended Host |
| --- | --- | --- |
| `libremobile-v4.30-android.aar` | `jni/arm64-v8a/libremobile.so`, `classes.jar` (`LibreMobileSdk`), `assets/compat/list.txt`, `AndroidManifest.xml`, `proguard.txt`, empty `R.txt` and `res/` | Gradle-based Android launchers |
| `LibreMobile-v4.30-SDK-arm64-v8a.zip` | `jniLibs/arm64-v8a/libremobile.so`, `include/libremobile.h`, `include/libremobile_caps.h`, `compat/list.txt`, `java/.../LibreMobileSdk.java`, `manifest/plugin_metadata.xml`, `SDK_INTEGRATION.md`, `LICENSE` | C/C++, CMake, or custom launchers |
| `LibreMobile-v4.30-Plugin-arm64-v8a.apk` | `classes.dex`, `lib/arm64-v8a/libremobile.so`, `assets/compat/list.txt`, adaptive icon resources, plugin `<meta-data>` | Standalone plugin APK for LibreLauncher, ZalithLauncher, FCL, MojoLauncher |

### Plugin Discovery Metadata

Plugin APKs declare these `<application>` `<meta-data>` entries (`src/main/AndroidManifest.xml`):

- `fclPlugin` = `"true"`
- `zalithRendererPlugin` = `"true"`
- `renderer` = `"libre_mobile:libremobile.so:libremobile.so"`
- `des` = `"LibreMobile Engine v4.30 (GL 4.6 / Vulkan 1.4)"`
- `pojavEnv` = colon-separated env defaults

### ProGuard / R8

The AAR ships `sdk/proguard.txt` keeping:

- `org.libre.mobile.sdk.**`
- `git.artdeell.mojo.game.renderer.impl.LibreMobileRenderSpec` native methods

### Key Environment Variables Read by Native Code

- **Mode & Backend:** `LIBRE_MOBILE_ACTIVE`, `LIBRE_GRAPHICS_API`, `LIBRE_SODIUM_BACKEND`, `LIBRE_REAL_EGL`, `LIBRE_VERSION_NATIVES_DIR`, `POJAV_NATIVE_LIB_DIR`, `LIBGL_EGL`, `LIBGL_GLES`, `LIBRE_VULKANMOD_ICD_BYPASS`
- **Vulkan ICDs:** `LIBRE_VULKAN_DRIVER`, `LIBRE_TURNIP_DRIVER`, `VULKAN_DRIVER_PATH`, `VK_ICD_FILENAMES`, `VK_DRIVER_FILES`
- **Capabilities & Compatibility:** `LIBREMOBILE_CAP_MASK`, `LIBRE_MODS_DIR`, `MODS_DIR`, `LIBRE_PROFILE_DIR`, `LIBRE_GAME_DIR`, `POJAV_GAME_DIR`, `MINECRAFT_DIR`, `GAME_DIR`
- **Tuning / Workarounds:** `FORCE_VSYNC`, `LIBRE_UNCAPPED_FPS`, `LIBRE_VULKANMOD_SAFE_WSI`, `LIBRE_FLASHBACK_VULKAN_BRIDGE`, `LIBRE_GLTHREAD`, `LIBRE_ALLOW_GLFINISH`, `LIBRE_SODIUM_EMULATE_MDI`, `LIBRE_SODIUM_NO_COHERENT_MAP`, `TU_DEBUG`
- **Shader Cache Pre-Warm:** `MESA_SHADER_CACHE_DIR`, `MESA_GLSL_CACHE_DIR`, `XDG_CACHE_HOME`, `HOME`

---

## 5. Code Review Notes & Developer Gaps

Reviewing the current codebase surfaced several gaps worth knowing before integrating or contributing:

1. **JNI class mismatch in the AAR:** `src/main/cpp/libremobile.h` and `src/main/cpp/libremobile.cpp` export 15 JNI symbols bound to `git.artdeell.mojo.game.renderer.impl.LibreMobileRenderSpec`, whereas `LibreMobileSdk` (`sdk/src/main/java/org/libre/mobile/sdk/LibreMobileSdk.java`) declares **no** `native` methods. Launchers outside Mojo must either define that exact class/package, bind the `libre_*` / `LibreMobile_*` C exports directly, or configure everything via environment variables.
2. **`compat/list.txt` (`RULE_V1`) is not parsed in native C++:** `mod_inspector.cpp` only scans `.jar` mod manifests (`fabric.mod.json`, `quilt.mod.json`, `META-INF/neoforge.mods.toml`, `META-INF/mods.toml`) and filename stems for hardcoded `MOD_*` flags. The host launcher is responsible for reading `assets/compat/list.txt`, parsing `RULE_V1` rules (e.g. via `LibreMobileSdk.parseCapabilitiesCsv()`), and setting `LIBREMOBILE_CAP_MASK` or calling `LibreMobile_SetCapabilityMask()`.
3. **Launcher-only env hints in `compat/list.txt`:** `LIBRE_ENABLE_RECORDING_SHIM=1` and `LIBRE_DESKTOP_AWT_STUB=1` are not read anywhere inside `src/main/cpp/`. Host launchers must implement them if needed.
4. **Unused capability bit:** `CAP_IGNORE_UNSUPPORTED_DSA` (`1ULL << 5`) is defined in `libremobile_caps.h` and parsed in `LibreMobileSdk.java`, but never checked in `src/main/cpp/` (`glNamedBufferStorage` is always resolved directly and returns `NULL` when unavailable).
5. **Metadata drift between APK and SDK ZIP:** `scripts/build-sdk-zip.sh` generates a `manifest/plugin_metadata.xml` whose `pojavEnv` omits `MESA_GLSL_CACHE_MAX_SIZE=512M` and the `LIBRE_MOD_COMPAT_*` variables that are present in `src/main/AndroidManifest.xml`.
6. **Hardcoded Termux fallback path:** `scripts/build-apk.sh` and `scripts/build-aar.sh` default `ANDROID_JAR` to `/data/data/com.termux/files/home/.android-sdk/android.jar` before falling back to `$ANDROID_SDK_ROOT/platforms`. Override `ANDROID_JAR` or set `ANDROID_SDK_ROOT` / `ANDROID_HOME` on non-Termux machines.
7. **Single ABI only:** Scripts and CI only build and package `arm64-v8a` (no `armeabi-v7a`, `x86`, or `x86_64`).
8. **No Gradle project, CMake install rules, or automated tests:** There is no `build.gradle`, `find_package` config, CTest, GTest, or JUnit suite. CI verifies packaging and binary layout with `llvm-readelf`, `llvm-nm`, and `unzip -l`.
9. **Manifest packaging note:** `sdk/AndroidManifest.xml` omits `targetSdkVersion` (standard for AARs). Plugin `src/main/AndroidManifest.xml` sets `android:extractNativeLibs="true"` and `targetSdkVersion="34"`.
10. **Exported surface & symbol stripping:** `libremobile.so` strips non-exported symbols (`-Wl,--strip-all`) and currently defines 131 `LIBRE_EXPORT` entrypoints across `sodium_gl_bridge.cpp` (81), `libremobile.cpp` (22), `vulkan_fastpath.cpp` (14), `perf_memory_tuning.cpp` (10), and `mod_inspector.cpp` (4).
11. **Ephemeral APK signing:** Release plugin APKs are signed with a temporary CI keystore, so updating requires uninstalling the previous plugin APK first unless you sign with your own persistent `$KEYSTORE`.

---

## 6. Quick Build & Check Commands

```bash
# Build arm64-v8a shared library
cmake -S . -B build-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-arm64 -j$(nproc)

# Package APK, AAR, and SDK ZIP
VERSION=4.30 bash scripts/build-apk.sh build-arm64/libremobile.so
VERSION=4.30 bash scripts/build-aar.sh build-arm64/libremobile.so
VERSION=4.30 bash scripts/build-sdk-zip.sh build-arm64/libremobile.so

# Verify dynamic libs, 16 KB LOAD alignment, and exported symbols
"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" -d build-arm64/libremobile.so
"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" -l build-arm64/libremobile.so | grep LOAD
"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm" -D --defined-only build-arm64/libremobile.so
```

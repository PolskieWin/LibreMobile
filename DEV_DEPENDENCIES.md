# LibreMobile Developer Dependencies & Graphics Stack Guide

This guide documents all dependencies required to **build**, **run**, and **integrate** **LibreMobile v4.30**, based on a review of both:

- Standalone **`PolskieWin/LibreMobile`** (`CMakeLists.txt`, `src/`, `sdk/`, `scripts/`, `compat/`, `.github/workflows/build.yml`).
- Host integration in **`PolskieWin/libre-launcher`** (`.github/workflows/android.yml`, `app_libre/build.gradle`, `app_libre/src/main/jni/CMakeLists.txt`, `MesaRenderSpec.java`, `LibreMobileRenderSpec.java`, `GLESRenderSpec.java`).

## Overview

LibreMobile splits cleanly into two dependency layers:

1. **Compiling `libremobile.so` itself:** zero third-party build libraries (pure C++17 + Java 8, linking only Android NDK `log`, `dl`, and `z`).
2. **Running LibreMobile (full graphics stack):** `libremobile.so` is a compatibility shim and acceleration wrapper, **not** a standalone GPU driver. Developers and host launchers must bundle or depend on **Mesa (`libEGL_mesa.so` + `libgallium_dri.so` with Zink/Kopper/Freedreno + `libdrm.so` + Turnip)**, **MobileGlues**, **ANGLE**, **LTW**, **SFPEW**, and/or a **Vulkan ICD**.

---

## 1. Runtime Graphics Stack Dependencies (Required to Run / Bundle)

### Mesa 3D (`mesa.aar` — Zink, Kopper, Freedreno, Turnip, GL4ES, SPIRV-Cross, Timeline Semaphore)

`LibreMobileRenderSpec` extends `MesaRenderSpec` and requires `libEGL_mesa.so` on device (per `libre-launcher/.github/workflows/android.yml`: `"Missing libEGL_mesa.so for arm64-v8a; LibreMobile requires Mesa!"`). In `libre-launcher`, Mesa (`26.3` per `ROADMAP.md`) is packaged into `app_libre/libs/mesa.aar` from `MojoLauncher/MojoLauncher` nightly (`MojoLauncher-release.apk`):

| Library | Role | ABI in `libre-launcher` |
| --- | --- | --- |
| `libEGL_mesa.so` | Mesa EGL frontend loaded by LibreMobile (`LIBRE_REAL_EGL` / auto-discovery). Required for Mesa/Zink mode. | `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64` |
| `libgallium_dri.so` | Gallium mega-driver providing **Zink** (OpenGL 4.6 over Vulkan), **Kopper** (Mesa's Vulkan/EGL WSI layer inside Mesa+Zink — **no separate `libkopper.so`**), and **Freedreno** (`kgsl`). | `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64` |
| `libdrm.so` | Userspace DRM library required by Mesa drivers. | `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64` |
| `libvulkan_freedreno.so` | **Turnip** open-source Qualcomm Adreno Vulkan ICD (used under Zink and native Vulkan / VulkanMod). | `arm64-v8a` |
| `libspirv-cross-c-shared.so` | SPIRV-Cross C shared library; also passed to LWJGL via `-Dorg.lwjgl.spvc.libname`. | `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64` |
| `libVkLayer_khronos_timeline_semaphore.so` | Khronos Vulkan Timeline Semaphore layer for mobile drivers lacking native timeline semaphore support. | `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64` |
| `libgl4es_114.so` | GL4ES legacy GL 1.x–2.x translator (also synced by `JREUtils.java`). | `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64` |
| `libltw.so` (fallback) | Included from MojoLauncher APK only if the standalone `MojoLauncher/LTW` artifact is missing. | `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64` |

> **Note on Kopper:** Neither `LibreMobile` nor `libre-launcher` references a standalone `libkopper.so` or Kopper env var. Kopper is built into Mesa (`libEGL_mesa.so` + `libgallium_dri.so`) as Zink's Vulkan swapchain/WSI layer. When building Mesa from source for LibreMobile, build with **Zink + Kopper** enabled.

### MobileGlues (`MobileGlues-release.aar`)

| Library | Upstream Source | Version / SHA-256 (in `libre-launcher`) | Role |
| --- | --- | --- | --- |
| `libmobileglues.so` | `MobileGL-Dev/MobileGlues-release` (`MobileGlues_2.0.1.1.apk`) | `V2.0.1.1` / `63dce6e928b4089f3efcac972bd930efe508fa7ea9ca8ead5d6900bcbd6f76a0` | Alternative GL 4.6 translation backend (auto-detected via `dlopen("libmobileglues.so", RTLD_NOLOAD)` or `LIBRE_SODIUM_BACKEND=mobileglues` / `LIBGL_GLES` / `LIBGL_EGL`). |

### ANGLE (`angle-release.aar`)

| Libraries | Upstream Source | Fallback SHA-256 (in `libre-launcher`) | Role |
| --- | --- | --- | --- |
| `libEGL_angle.so`, `libGLESv2_angle.so` | `MojoLauncher/angle-builder` (`blank.yml` -> `angle-aar`), fallback `CopperLauncher/Copper-Android` | `09ae8d9084ebba972c5f20b2d1b877da6fb9eecb62188376965553a1c4068d98` | GLES-over-Vulkan translation backend used by MobileGlues and GLES renderers. |

### LTW & SFPEW

| Artifact | Upstream Source | SHA-256 / Version (in `libre-launcher`) | Role |
| --- | --- | --- | --- |
| `libltw.so` (`output-aar`) | `MojoLauncher/LTW` (`android.yml` -> `output-aar`) | Latest CI artifact | GLES3 renderer and fallback renderer in `GameRenderer`. |
| `SimpleFPEWrapper-release.aar` | `CopperLauncher/Copper-Android` | `d7b6fd641f34fb804caff84ae1a39f68ee9f684f6e764cbff8c83426a6ea90c2` | Fixed-function pipeline wrapper configured with `SFPEW_EGL=libmobileglues.so`. |

### Additional Runtime Drivers & Plugin Backends

- **External / custom Vulkan ICDs:** Loaded dynamically via `LIBRE_VULKAN_DRIVER`, `LIBRE_TURNIP_DRIVER`, `VULKAN_DRIVER_PATH`, `VK_ICD_FILENAMES`, or `VK_DRIVER_FILES` (accepts `.so` or ICD `.json` manifest parsed for `"library_path"`). Also checks already-loaded `libmjlvlk.so`, `libvulkan_freedreno.so` (Turnip), and `vulkan.adreno.so`.
- **Android system graphics libraries:** `libvulkan.so` (system Vulkan loader + OEM ICD for Mali/Immortalis, Xclipse, Adreno), `libEGL.so`, `libGLESv3.so`, `libGLESv2.so` (strict last-resort fallbacks), and `libGL.so` / `libGL.so.1` (if present).
- **External Mesa / Legacy Zink plugins (optional):** Host launchers may discover `ID_MESA_PLUGIN` or `ID_ZINK_PLUGIN` (`libEGL_legacy.so`).
- **`libandroid.so` (loaded dynamically, optional):** `ANativeWindow_fromSurface`, `ANativeWindow_release`, and ADPF `APerformanceHint_*` (`getManager`, `createSession`, `reportActualWorkDuration`, `updateTargetWorkDuration`, `closeSession`).
- **Host launcher hooks (optional):** `libmojoexec.so` (`mojoexec_acq_egl_handle`, `mojoexec_acq_vulkan_handle`), plus optional `RTLD_DEFAULT` symbols `mallopt` and `make_big_core_affine`. `libmojort.so` is explicitly skipped in `resolve_egl_entry` to prevent self-interposition.

---

## 2. Host Launcher Integration Stack (`libre-launcher` Reference)

Standalone `libremobile.so` does **not** require these, but launchers replicating the full `libre-launcher` environment (including embedded `libmojort.so`) also depend on:

- **Native libs linked into `libmojort.so` (`app_libre/src/main/jni/CMakeLists.txt`):** `log`, `mojoexec`, `z`, `freetype` (`libfreetype.so`), `dl`, `android`, `OpenSLES`.
- **NDK prebuilt static library:** `shaderc` (`libshaderc_combined` from `$NDK_PATH/sources/third_party/shaderc`).
- **Native / Java AARs & modules (`app_libre/build.gradle`):**
  - `com.github.MojoLauncher:alsoft-android-aar:f369161d5f` (OpenAL Soft audio)
  - `net.java.dev.jna:jna:5.14.0@aar` (JNA)
  - `caciocavallo17` (`cacio-tta`, from JitPack) for headless AWT
  - Project bindings: `:glfw:jni_bindings`, `:mojoexec:jni_bindings`, `:sdl:jni_bindings`
  - Synced runtime native libs (`JREUtils.java`): `libfreetype.so`, `libawt_xawt.so`, `libgl4es_114.so`
  - Optional `libre-launcher` Rust native crates: `libre_controls`, `libre-downloader`, `libre-extractor`, `libre-replay`
- **Host-side compatibility layer:** `LibreMobileCompatibilityManager.kt` (parses `compat/list.txt` `RULE_V1` rules and enforces the graphics env-key allowlist before launch).

---

## 3. Build-Time Dependencies (Standalone `LibreMobile` Repo)

The standalone `PolskieWin/LibreMobile` repository itself has zero third-party build libraries (no Gradle, Maven, Conan, vcpkg, or Git submodules):

### Native Library (`libremobile.so`)

| Dependency | Requirement | Version / Constraint | Notes |
| --- | --- | --- | --- |
| **CMake** | Required | `>= 3.22.1` | Enforced in `CMakeLists.txt`. |
| **Android NDK** | Required | `arm64-v8a`, `android-24`+; LLD supporting `-Wl,-z,max-page-size=16384` | Provides `build/cmake/android.toolchain.cmake`, Clang/LLD, sysroot, `llvm-readelf`, `llvm-nm`. CI uses `ANDROID_NDK_LATEST_HOME` on `ubuntu-22.04`. |
| **Ninja** | Optional | Any current | Used in CI; Make also works. |

Toolchain notes (`CMakeLists.txt`):
- `CXX_STANDARD 17`, `-Wall -Wextra -Oz -flto -ffunction-sections -fdata-sections -fvisibility=hidden -fvisibility-inlines-hidden -fno-rtti -fno-exceptions`.
- Link flags: `-flto -Wl,--gc-sections -Wl,--strip-all -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,-soname,libremobile.so`.
- Keep the default NDK STL (do **not** set `-DANDROID_STL=c++_shared`, which would add an unnecessary `libc++_shared.so` dependency). Only header-only `<atomic>` is used from the C++ standard library.
- Defines `-DVK_NO_PROTOTYPES` (Vulkan is loaded dynamically, never linked). Older NDKs without Vulkan 1.4 headers still compile via the fallback `LibreVkPhysicalDeviceVulkan14Features` struct in `vulkan_fastpath.cpp`.

### Linked Native Libraries & Headers (`libremobile.so`)

- **Linked (`CMakeLists.txt`):** `log` (`liblog.so`), `dl` (`libdl.so`), `z` (`libz.so`, raw-deflate JAR manifest scanning), plus implicit Bionic `libc.so`.
- **Android NDK / Sysroot headers:** `<jni.h>`, `<android/log.h>`, `<android/native_window.h>`, `<EGL/egl.h>`, `<vulkan/vulkan.h>`, `<vulkan/vulkan_android.h>`, `<sys/system_properties.h>`, `<zlib.h>`.
- **POSIX / Linux / C / C++ headers:** `<atomic>`, `<ctype.h>`, `<dirent.h>`, `<dlfcn.h>`, `<errno.h>`, `<fcntl.h>`, `<limits.h>`, `<malloc.h>`, `<math.h>`, `<netinet/in.h>`, `<netinet/tcp.h>`, `<pthread.h>`, `<sched.h>`, `<stddef.h>`, `<stdint.h>`, `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<strings.h>`, `<sys/mman.h>`, `<sys/resource.h>`, `<sys/socket.h>`, `<sys/stat.h>`, `<sys/syscall.h>`, `<time.h>`, `<unistd.h>`.
- **C/C++ SDK note:** `src/main/cpp/libremobile.h` unconditionally includes `<jni.h>`. Include `libremobile_caps.h` alone if JNI headers are not on your include path.

### Packaging Scripts (`scripts/build-*.sh`)

| Dependency | Needed For | Notes |
| --- | --- | --- |
| **JDK** (`javac`, `jar`, `keytool`) | `build-apk.sh`, `build-aar.sh` | Compiles Java 8 bytecode (`-source 8 -target 8`). `LibreMobileSdk.java` and `PluginMainActivity.java` use only Android framework + Java stdlib imports. |
| **Android SDK Platform (`android.jar`)** | `build-apk.sh`, `build-aar.sh` | API 34+ recommended (`targetSdkVersion="34"` in plugin manifest). Set `ANDROID_JAR` or `ANDROID_SDK_ROOT` / `ANDROID_HOME`. |
| **Android SDK Build-Tools** (`aapt2`, `d8`, `zipalign`, `apksigner`) | `build-apk.sh` | Auto-resolved from highest version under `$ANDROID_SDK_ROOT/build-tools`. `d8` uses `--min-api 24`. |
| **Signing Keystore** | `build-apk.sh` | Checks `$KEYSTORE`, then `$HOME/.android/libre-plugin-debug.keystore`; falls back to an ephemeral RSA-2048 `debug.keystore` (`androiddebugkey` / `android`). |
| **POSIX / GNU CLI tools** | All scripts & CI | `bash`, `zip`, `unzip`, `find`, `sed`, `sort`, `head`, `tail`, `nproc`, `sha256sum`. |
| **GitHub CLI (`gh`)** | Optional | Release attestation verification (`gh attestation verify`). |

### CI-Only Dependencies (`.github/workflows/build.yml`)

- Runner: `ubuntu-22.04`.
- Actions: `actions/checkout@v4`, `actions/upload-artifact@v4`, `actions/attest-build-provenance@v2`, `softprops/action-gh-release@v2`.

---

## 4. OS & Kernel Interfaces Used at Runtime

- **ABI & Android API:** `arm64-v8a`, Android 7.0+ (`minSdkVersion 24`).
- **Sysfs:** `/sys/devices/soc0/soc_id`, `/sys/devices/system/soc/soc0/id`, `/sys/devices/system/cpu/cpu%u/cpufreq/cpuinfo_max_freq`.
- **Procfs:** `/proc/self/task`, `/proc/thread-self/comm`, `/proc/self/task/<tid>/comm`, `/proc/self/fd`.
- **System properties:** `ro.soc.model`, `ro.board.platform`, `ro.hardware.chipname`, `ro.chipname`, `ro.product.board`, `ro.hardware`.
- **Environment variables:**
  - Backend/GL/Vulkan selection: `LIBRE_MOBILE_ACTIVE`, `LIBRE_GRAPHICS_API`, `LIBRE_SODIUM_BACKEND`, `LIBRE_REAL_EGL`, `LIBRE_VERSION_NATIVES_DIR`, `POJAV_NATIVE_LIB_DIR`, `LIBGL_EGL`, `LIBGL_GLES`, `LIBRE_VULKANMOD_ICD_BYPASS`, `LIBRE_VULKAN_DRIVER`, `LIBRE_TURNIP_DRIVER`, `VULKAN_DRIVER_PATH`, `VK_ICD_FILENAMES`, `VK_DRIVER_FILES`.
  - Mods & compat: `LIBREMOBILE_CAP_MASK`, `LIBRE_MODS_DIR`, `MODS_DIR`, `LIBRE_PROFILE_DIR`, `LIBRE_GAME_DIR`, `POJAV_GAME_DIR`, `MINECRAFT_DIR`, `GAME_DIR`.
  - Tuning/workarounds: `FORCE_VSYNC`, `LIBRE_UNCAPPED_FPS`, `LIBRE_VULKANMOD_SAFE_WSI`, `LIBRE_FLASHBACK_VULKAN_BRIDGE`, `LIBRE_GLTHREAD`, `LIBRE_ALLOW_GLFINISH`, `LIBRE_SODIUM_EMULATE_MDI`, `LIBRE_SODIUM_NO_COHERENT_MAP`, `TU_DEBUG`.
  - Shader cache pre-warm: `MESA_SHADER_CACHE_DIR`, `MESA_GLSL_CACHE_DIR`, `XDG_CACHE_HOME`, `HOME` (probing `mesa_shader_cache_sf`, `mesa_shader_cache_db`, `mesa_shader_cache`).

---

## 5. Code Review Notes & Developer Gaps

1. **Runtime graphics libs are not bundled in `LibreMobile`:** This repo only outputs `libremobile.so` (plus AAR/SDK/APK wrappers). Standalone plugin APK users and launcher devs must also supply Mesa (`libEGL_mesa.so` + `libgallium_dri.so` with Zink/Kopper/Freedreno + `libdrm.so` + Turnip) and/or MobileGlues (`libmobileglues.so` + ANGLE).
2. **JNI class mismatch in the AAR:** `libremobile.h` / `libremobile.cpp` export 15 JNI symbols bound to `git.artdeell.mojo.game.renderer.impl.LibreMobileRenderSpec`, whereas `org.libre.mobile.sdk.LibreMobileSdk` declares **no** `native` methods. Non-Mojo launchers must declare that exact class, bind the `libre_*` / `LibreMobile_*` C exports directly, or configure via env vars.
3. **`compat/list.txt` (`RULE_V1`) is not parsed in native C++:** `mod_inspector.cpp` only inspects `.jar` manifests (`fabric.mod.json`, `quilt.mod.json`, `META-INF/neoforge.mods.toml`, `META-INF/mods.toml`) and filename stems for hardcoded `MOD_*` flags. Host launchers must parse `compat/list.txt` (e.g. `LibreMobileCompatibilityManager.kt` or `LibreMobileSdk.parseCapabilitiesCsv()`) and pass `LIBREMOBILE_CAP_MASK` / `LibreMobile_SetCapabilityMask()`.
4. **Launcher-only env hints in `compat/list.txt`:** `LIBRE_ENABLE_RECORDING_SHIM=1` and `LIBRE_DESKTOP_AWT_STUB=1` are not consumed anywhere in `src/main/cpp/`.
5. **Unused capability bit:** `CAP_IGNORE_UNSUPPORTED_DSA` (`1ULL << 5`) is defined in `libremobile_caps.h` and parsed in `LibreMobileSdk.java`, but never checked in `src/main/cpp/`.
6. **Metadata drift between APK and SDK ZIP:** `scripts/build-sdk-zip.sh`'s generated `manifest/plugin_metadata.xml` omits `MESA_GLSL_CACHE_MAX_SIZE=512M` and the `LIBRE_MOD_COMPAT_*` flags present in `src/main/AndroidManifest.xml`.
7. **Hardcoded Termux fallback path:** `scripts/build-apk.sh` and `scripts/build-aar.sh` default `ANDROID_JAR` to `/data/data/com.termux/files/home/.android-sdk/android.jar` before falling back to `$ANDROID_SDK_ROOT/platforms`.
8. **Single ABI only:** `LibreMobile` scripts and CI build only `arm64-v8a` (whereas `libre-launcher` bundles Mesa/MobileGlues/ANGLE/LTW across multiple ABIs, with Turnip `libvulkan_freedreno.so` on `arm64-v8a`).
9. **No Gradle project, CMake `install()` rules, or automated tests:** Standalone CI verifies ELF dynamic section, 16 KB `LOAD` alignment, exported symbols (131 `LIBRE_EXPORT` symbols across 5 `.cpp` files), and archive contents only.
10. **Manifest / signing notes:** `sdk/AndroidManifest.xml` omits `targetSdkVersion` (standard for AARs); plugin `src/main/AndroidManifest.xml` uses `targetSdkVersion="34"` and `android:extractNativeLibs="true"`. Release plugin APKs use an ephemeral CI keystore, so updates require uninstalling the prior plugin APK unless signed with a persistent `$KEYSTORE`.

---

## 6. Quick Build & Verification Commands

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

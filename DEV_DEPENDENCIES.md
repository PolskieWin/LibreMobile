# LibreMobile Developer Dependencies Guide

Accurate dependency breakdown from reviewing **`PolskieWin/LibreMobile` v4.30** (`CMakeLists.txt`, `src/`, `sdk/`, `scripts/`, `compat/`, `.github/workflows/build.yml`) and its host wrapper `LibreMobileRenderSpec.java`.

## Architecture Split

1. **Building `libremobile.so`:** zero third-party libraries (pure C++17 + Java 8, linking only Android NDK `log`, `dl`, and `z`).
2. **Running `libremobile.so`:** LibreMobile is a shim/accelerator, **not** a standalone GPU driver. It supports **three backends only**:
   - **Mesa (Zink + Kopper)**
   - **MobileGlues**
   - **Native Vulkan** (VulkanMod or Minecraft 26.2+ `preferredGraphicsBackend:vulkan`)

> **Not used by LibreMobile:** `LTW` (`libltw.so`), `GL4ES` (`libgl4es_114.so`), `SFPEW` (`SimpleFPEWrapper`), `libspirv-cross-c-shared.so`, and `libVkLayer_khronos_timeline_semaphore.so` are **not** LibreMobile backends and are never loaded or referenced by `LibreMobile` or `LibreMobileRenderSpec`. (In `libre-launcher`, those exist only for other renderer options / launcher tooling.)

---

## 1. Runtime Backends (Required — Pick by Mode)

### Backend A: Mesa / Zink + Kopper (Default GL 4.6 Path)

Selected by default (`LIBRE_SODIUM_BACKEND=zink`, `MESA_LOADER_DRIVER_OVERRIDE=zink`, `MESA_GL_VERSION_OVERRIDE=4.6`, `MESA_GLSL_VERSION_OVERRIDE=460`, `ZINK_DESCRIPTORS=auto`).

| Library | Role | Required? |
| --- | --- | --- |
| `libEGL_mesa.so` | Mesa EGL frontend loaded directly by LibreMobile (`LIBRE_REAL_EGL` or auto-discovery). | Yes (required by `LibreMobileRenderSpec.hasMesa()`). |
| `libgallium_dri.so` | Mesa Gallium driver providing **Zink** (GL 4.6 over Vulkan) and **Kopper** (Mesa's Vulkan/EGL WSI path). | Yes (runtime dependency of `libEGL_mesa.so`). |
| `libdrm.so` | Mesa userspace DRM runtime dependency. | Yes (runtime dependency of Mesa builds). |
| Vulkan driver (see Backend C) | Underlying Vulkan ICD that Zink translates OpenGL calls onto. | Yes (Turnip `libvulkan_freedreno.so` on Adreno, or system `libvulkan.so`). |

> **Kopper:** There is no standalone `libkopper.so`. Kopper is compiled into Mesa (`libEGL_mesa.so` + `libgallium_dri.so`) as Zink's Vulkan swapchain/WSI layer. Build Mesa with **Zink + Kopper** enabled.

### Backend B: MobileGlues (Alternative GL 4.6 Path)

Activated when `libmobileglues.so` is already loaded (`RTLD_NOLOAD`), or via `LIBRE_SODIUM_BACKEND=mobileglues`, `LIBGL_GLES`, or `LIBGL_EGL`.

| Library | Upstream / Reference | Role |
| --- | --- | --- |
| `libmobileglues.so` | `MobileGL-Dev/MobileGlues-release` (`V2.0.1.1` in `libre-launcher`, SHA-256 `63dce6e928b4089f3efcac972bd930efe508fa7ea9ca8ead5d6900bcbd6f76a0`) | GL 4.6 translation library loaded by LibreMobile. Unsets `MESA_LOADER_DRIVER_OVERRIDE`. |

*(LibreMobile itself never `dlopen`s ANGLE directly; it only checks `"ANGLE"` in `GL_RENDERER` strings to identify a GLES backend. If your MobileGlues build is configured to run on ANGLE, bundle ANGLE's `libEGL_angle.so` + `libGLESv2_angle.so` for MobileGlues.)*

### Backend C: Native Vulkan (VulkanMod / MC 26.2+)

Activated when `MOD_VULKANMOD` is detected or `LIBRE_GRAPHICS_API=vulkan` (or `LIBRE_VULKANMOD_ICD_BYPASS=1`). Unsets GL/Zink env overrides and skips EGL/MobileGlues/Zink.

`vulkan_fastpath.cpp` resolves the Vulkan driver in this exact order:

1. Explicit `custom_driver_path` passed to `libre_acquire_vulkan_driver(...)`
2. Host hook `mojoexec_acq_vulkan_handle` (from `libmojoexec.so` / `RTLD_DEFAULT`)
3. Already-loaded `libmjlvlk.so` (`RTLD_NOLOAD`)
4. Colon-separated env vars (`.so` path or ICD `.json` manifest parsed for `"library_path"`):
   - `LIBRE_VULKAN_DRIVER`
   - `LIBRE_TURNIP_DRIVER`
   - `VULKAN_DRIVER_PATH`
   - `VK_ICD_FILENAMES`
   - `VK_DRIVER_FILES`
5. Already-loaded `libvulkan_freedreno.so` (Turnip) or `vulkan.adreno.so` (`RTLD_NOLOAD`)
6. Android system Vulkan loader `libvulkan.so` (uses OEM ICD: Mali/Immortalis, Samsung Xclipse, Qualcomm Adreno)

### Fallback GL/EGL & Optional Runtime Libraries

- **GL/EGL symbol fallbacks (`sodium_gl_bridge.cpp`):** `libGL.so.1`, `libGL.so`, `libGLESv3.so`, `libGLESv2.so`, and system `libEGL.so` (strict last-resort fallback). `libmojort.so` is explicitly skipped via `dladdr` to avoid self-interposition.
- **`libandroid.so` (optional `dlopen`):**
  - `ANativeWindow_fromSurface`, `ANativeWindow_release` (for `nativeSetupVulkanSurface`).
  - ADPF `APerformanceHint_*` (`getManager`, `createSession`, `reportActualWorkDuration`, `updateTargetWorkDuration`, `closeSession`).
- **`libmojoexec.so` (optional host launcher hook):** `mojoexec_acq_egl_handle`, `mojoexec_acq_vulkan_handle`.
- **Optional `RTLD_DEFAULT` symbols:** `mallopt`, `make_big_core_affine`.

---

## 2. Build-Time Dependencies (Standalone `LibreMobile`)

Zero third-party build libraries (no Gradle, Maven, Conan, vcpkg, or Git submodules).

### Native Library (`libremobile.so`)

| Dependency | Requirement | Constraint | Notes |
| --- | --- | --- | --- |
| **CMake** | Required | `>= 3.22.1` | Enforced in `CMakeLists.txt`. |
| **Android NDK** | Required | `arm64-v8a`, `android-24`+, LLD with `-Wl,-z,max-page-size=16384` | Provides `android.toolchain.cmake`, Clang/LLD, sysroot, `llvm-readelf`, `llvm-nm`. CI uses `ANDROID_NDK_LATEST_HOME` on `ubuntu-22.04`. |
| **Ninja** | Optional | Any current | Used in CI; Make also works. |

Compiler/linker notes (`CMakeLists.txt`):
- `CXX_STANDARD 17`, `-Wall -Wextra -Oz -flto -ffunction-sections -fdata-sections -fvisibility=hidden -fvisibility-inlines-hidden -fno-rtti -fno-exceptions`.
- `-flto -Wl,--gc-sections -Wl,--strip-all -Wl,--no-undefined -Wl,-z,max-page-size=16384 -Wl,-soname,libremobile.so`.
- Keep the default NDK STL (do **not** force `-DANDROID_STL=c++_shared`, which adds an unnecessary `libc++_shared.so` runtime dependency). Only header-only `<atomic>` is used from the C++ standard library.
- Defines `-DVK_NO_PROTOTYPES` (Vulkan is loaded dynamically). Older NDKs without Vulkan 1.4 headers still compile via the fallback `LibreVkPhysicalDeviceVulkan14Features` struct in `src/main/cpp/vulkan_fastpath.cpp`.

### Linked NDK Libraries & Headers

- **Linked (`CMakeLists.txt`):** `log` (`liblog.so`), `dl` (`libdl.so`), `z` (`libz.so`, raw-deflate JAR manifest scanning), plus implicit Bionic `libc.so`.
- **Not linked at build time (`dlopen` instead):** `libandroid.so`, `libEGL.so`, `libGLESv2.so`, `libGLESv3.so`, `libvulkan.so`.
- **NDK/Sysroot headers:** `<jni.h>`, `<android/log.h>`, `<android/native_window.h>`, `<EGL/egl.h>`, `<vulkan/vulkan.h>`, `<vulkan/vulkan_android.h>`, `<sys/system_properties.h>`, `<zlib.h>`.
- **POSIX/Linux/C/C++ headers:** `<atomic>`, `<ctype.h>`, `<dirent.h>`, `<dlfcn.h>`, `<errno.h>`, `<fcntl.h>`, `<limits.h>`, `<malloc.h>`, `<math.h>`, `<netinet/in.h>`, `<netinet/tcp.h>`, `<pthread.h>`, `<sched.h>`, `<stddef.h>`, `<stdint.h>`, `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<strings.h>`, `<sys/mman.h>`, `<sys/resource.h>`, `<sys/socket.h>`, `<sys/stat.h>`, `<sys/syscall.h>`, `<time.h>`, `<unistd.h>`.
- **C/C++ consumers:** `src/main/cpp/libremobile.h` includes `<jni.h>` unconditionally. Include `libremobile_caps.h` alone if JNI headers are not on your include path.

### Packaging Scripts (`scripts/build-*.sh`)

| Dependency | Needed For | Notes |
| --- | --- | --- |
| **JDK** (`javac`, `jar`, `keytool`) | `build-apk.sh`, `build-aar.sh` | Targets Java 8 (`-source 8 -target 8`). Zero external Java dependencies (`android.*` and `java.*` only). |
| **Android SDK Platform (`android.jar`)** | `build-apk.sh`, `build-aar.sh` | API 34+ recommended (`targetSdkVersion="34"` in plugin manifest). Set `ANDROID_JAR` or `ANDROID_SDK_ROOT` / `ANDROID_HOME`. |
| **Android SDK Build-Tools** (`aapt2`, `d8`, `zipalign`, `apksigner`) | `build-apk.sh` | Auto-resolved from highest version under `$ANDROID_SDK_ROOT/build-tools`. `d8` uses `--min-api 24`. |
| **Signing Keystore** | `build-apk.sh` | Uses `$KEYSTORE`, then `$HOME/.android/libre-plugin-debug.keystore`; falls back to an ephemeral RSA-2048 `debug.keystore` (`androiddebugkey` / `android`). |
| **POSIX / GNU CLI tools** | All scripts & CI | `bash`, `zip`, `unzip`, `find`, `sed`, `sort`, `head`, `tail`, `nproc`, `sha256sum`. |
| **GitHub CLI (`gh`)** | Optional | Release verification (`gh attestation verify`). |

### CI-Only (`.github/workflows/build.yml`)

- Runner: `ubuntu-22.04`
- Actions: `actions/checkout@v4`, `actions/upload-artifact@v4`, `actions/attest-build-provenance@v2`, `softprops/action-gh-release@v2`

---

## 3. OS Interfaces & Environment Variables

- **Target ABI / API:** `arm64-v8a`, Android 7.0+ (`minSdkVersion 24`).
- **Sysfs:** `/sys/devices/soc0/soc_id`, `/sys/devices/system/soc/soc0/id`, `/sys/devices/system/cpu/cpu%u/cpufreq/cpuinfo_max_freq`.
- **Procfs:** `/proc/self/task`, `/proc/thread-self/comm`, `/proc/self/task/<tid>/comm`, `/proc/self/fd`.
- **System properties:** `ro.soc.model`, `ro.board.platform`, `ro.hardware.chipname`, `ro.chipname`, `ro.product.board`, `ro.hardware`.
- **Env vars read by native code:**
  - Backend/GL/EGL: `LIBRE_MOBILE_ACTIVE`, `LIBRE_GRAPHICS_API`, `LIBRE_SODIUM_BACKEND`, `LIBRE_REAL_EGL`, `LIBRE_VERSION_NATIVES_DIR`, `POJAV_NATIVE_LIB_DIR`, `LIBGL_EGL`, `LIBGL_GLES`, `LIBRE_VULKANMOD_ICD_BYPASS`.
  - Vulkan ICDs: `LIBRE_VULKAN_DRIVER`, `LIBRE_TURNIP_DRIVER`, `VULKAN_DRIVER_PATH`, `VK_ICD_FILENAMES`, `VK_DRIVER_FILES`.
  - Compat/mods: `LIBREMOBILE_CAP_MASK`, `LIBRE_MODS_DIR`, `MODS_DIR`, `LIBRE_PROFILE_DIR`, `LIBRE_GAME_DIR`, `POJAV_GAME_DIR`, `MINECRAFT_DIR`, `GAME_DIR`.
  - Tuning/workarounds: `FORCE_VSYNC`, `LIBRE_UNCAPPED_FPS`, `LIBRE_VULKANMOD_SAFE_WSI`, `LIBRE_FLASHBACK_VULKAN_BRIDGE`, `LIBRE_GLTHREAD`, `LIBRE_ALLOW_GLFINISH`, `LIBRE_SODIUM_EMULATE_MDI`, `LIBRE_SODIUM_NO_COHERENT_MAP`, `TU_DEBUG`.
  - Shader cache pre-warm: `MESA_SHADER_CACHE_DIR`, `MESA_GLSL_CACHE_DIR`, `XDG_CACHE_HOME`, `HOME` (`mesa_shader_cache_sf`, `mesa_shader_cache_db`, `mesa_shader_cache`).

---

## 4. Code Review Notes & Developer Gaps

1. **Backends are external:** `LibreMobile` outputs only `libremobile.so` (plus AAR/SDK/APK wrappers). Hosts must ship Mesa (`libEGL_mesa.so`, `libgallium_dri.so` with Zink+Kopper, `libdrm.so`, Turnip) and/or MobileGlues (`libmobileglues.so`), or rely on a Vulkan ICD / `libvulkan.so`.
2. **JNI class mismatch in the AAR:** `libremobile.h` / `libremobile.cpp` export 15 JNI symbols for `git.artdeell.mojo.game.renderer.impl.LibreMobileRenderSpec`, while `org.libre.mobile.sdk.LibreMobileSdk` declares **no** `native` methods.
3. **`compat/list.txt` (`RULE_V1`) is not parsed in C++:** `mod_inspector.cpp` only scans `.jar` manifests (`fabric.mod.json`, `quilt.mod.json`, `META-INF/neoforge.mods.toml`, `META-INF/mods.toml`) and filename stems for hardcoded `MOD_*` flags. Host launchers must parse `compat/list.txt` and pass `LIBREMOBILE_CAP_MASK` / `LibreMobile_SetCapabilityMask()`.
4. **Launcher-only env hints in `compat/list.txt`:** `LIBRE_ENABLE_RECORDING_SHIM=1` and `LIBRE_DESKTOP_AWT_STUB=1` are not read in `src/main/cpp/`.
5. **Unused capability flag:** `CAP_IGNORE_UNSUPPORTED_DSA` (`1ULL << 5`) is defined in `libremobile_caps.h` and parsed in `LibreMobileSdk.java`, but never checked in `src/main/cpp/`.
6. **Metadata drift:** `scripts/build-sdk-zip.sh` omits `MESA_GLSL_CACHE_MAX_SIZE=512M` and the `LIBRE_MOD_COMPAT_*` flags present in `src/main/AndroidManifest.xml`.
7. **Hardcoded Termux fallback:** `scripts/build-apk.sh` and `scripts/build-aar.sh` default `ANDROID_JAR` to `/data/data/com.termux/files/home/.android-sdk/android.jar` before falling back to `$ANDROID_SDK_ROOT/platforms`.
8. **Single ABI only:** Builds and packages `arm64-v8a` only (no `armeabi-v7a`, `x86`, `x86_64`).
9. **No Gradle build, CMake `install()`, or automated tests:** CI checks ELF dynamic libs, 16 KB `LOAD` alignment, exported symbols (131 `LIBRE_EXPORT` symbols across 5 `.cpp` files), and archive contents.
10. **Ephemeral APK signing:** Release plugin APKs use a temporary CI keystore, requiring uninstall before updating unless signed with a persistent `$KEYSTORE`.

---

## 5. Build & Verification Commands

```bash
cmake -S . -B build-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-arm64 -j$(nproc)

VERSION=4.30 bash scripts/build-apk.sh build-arm64/libremobile.so
VERSION=4.30 bash scripts/build-aar.sh build-arm64/libremobile.so
VERSION=4.30 bash scripts/build-sdk-zip.sh build-arm64/libremobile.so

"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" -d build-arm64/libremobile.so
"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf" -l build-arm64/libremobile.so | grep LOAD
"$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm" -D --defined-only build-arm64/libremobile.so
```

# LibreMobile

**LibreMobile** is an open-source OpenGL 4.6 / Vulkan 1.4 mobile renderer engine and multi-layer compatibility shim for **Minecraft: Java Edition on Android (`arm64-v8a`)**, built by [PolskieWin](https://github.com/PolskieWin) for [Libre Launcher](https://github.com/PolskieWin/libre-launcher) and third-party Android Minecraft launchers.

> **Latest Release:** [`v4.30`](https://github.com/PolskieWin/LibreMobile/releases/latest) · **License:** `LGPL-3.0-only` · **ABI:** `arm64-v8a` (16 KB ELF page-aligned for Android 15/16)

---

## Downloads

Grab the artifact that matches your use case from [GitHub Releases](https://github.com/PolskieWin/LibreMobile/releases/latest):

| File | Audience | Purpose |
|---|---|---|
| `LibreMobile-v4.30-Plugin-arm64-v8a.apk` | **Players / Normal Users** | Installable renderer plugin APK for LibreLauncher, ZalithLauncher, Fold Craft Launcher (FCL), and MojoLauncher |
| `libremobile-v4.30-android.aar` | **Launcher Developers (Gradle)** | Drop-in Android Library AAR with `libremobile.so`, `assets/compat/list.txt`, and `LibreMobileSdk` helper class |
| `LibreMobile-v4.30-SDK-arm64-v8a.zip` | **Launcher Developers (C/C++/Custom)** | Standalone SDK bundle: `libremobile.so`, C/C++ headers (`libremobile.h`, `libremobile_caps.h`), `compat/list.txt`, Java helper, and manifest metadata |
| `libremobile-v4.30-arm64-v8a.so` | **Advanced / Custom Packaging** | Raw stripped `arm64-v8a` shared library |
| `SHA256SUMS.txt` | **All** | SHA-256 checksums for release verification |

---

## Architecture: LibreMobile Layers of Compatibility (v4.30)

LibreMobile keeps native graphics hooks completely decoupled from hardcoded mod names:

1. **Layer 1 — Pure C++ Capability Bitmask (`libremobile_caps.h`)**
   - Atomic `uint64_t` runtime switches controlled via `LIBREMOBILE_CAP_MASK` env var or `LibreMobile_SetCapabilityMask(uint64_t)`:
     - `CAP_EXT_COMPUTE_EMULATION` (`0x01`): Inserts TBDR-safe `glMemoryBarrier` synchronization after `glDispatchCompute`.
     - `CAP_FBO_BLIT_MULTISAMPLE_FALLBACK` (`0x02`): Splits combined color + depth/stencil `glBlitFramebuffer` calls and falls back to `GL_NEAREST` on TBDR `GL_INVALID_OPERATION` (with bounded error draining and automatic `MESA_NO_ERROR` suppression).
     - `CAP_IMMEDIATE_MODE_LINE_SMOOTH` (`0x04`): Clamps `glLineWidth` to live `GL_ALIASED_LINE_WIDTH_RANGE`.
     - `CAP_POLYGON_OFFSET_FIX` (`0x08`): Enforces mobile depth-bias floor on `glPolygonOffset`.
     - `CAP_FORCE_CORE_PROFILE_330` (`0x10`): Advertises strict Core 3.3 fallback token when requested.
     - `CAP_IGNORE_UNSUPPORTED_DSA` (`0x20`): Returns clean `NULL` for missing DSA entrypoints (no fake no-op stubs) so LWJGL/mods take safe non-DSA codepaths.
     - `CAP_AUTO_GLSL_PRECISION` (`0x40`): Single-pass `glShaderSource` rewriter (FNV-1a skip cache + 4 × 64 KB lock-free cell pool) hoisting misplaced `#extension` lines, injecting GLSL ES fragment default precision, and normalizing `#version 130/140/150/330` on Mali/Immortalis GPUs.
2. **Layer 2 — Declarative `compat/list.txt` Rules Engine (`RULE_V1`)**
   - External rule table ([`compat/list.txt`](compat/list.txt)) matching mods by `MOD_ID`, `FILENAME`, or `SYS_PROP` for Fabric, Quilt, Forge, and NeoForge (covering Sodium 0.6.x–0.9.x Beta, Embeddium, Iris/Oculus, Flashback, ReplayMod, Axiom, WorldEdit/CUI, and Distant Horizons).
   - OTA mirror: `https://polskiewin.github.io/compat/list.txt`
3. **Dual OpenGL & Vulkan F3 Telemetry + Vulkan 1.4 Fast-Path**
   - Thread-safe `LibreMobile-4.30 (<backend>)` OpenGL `GL_RENDERER` / `GL_VERSION` branding (preserving leading numeric GL version for LWJGL 3 / Sodium / Iris) and idempotent `LibreMobile-4.30 | <GPU>` Vulkan `vkGetPhysicalDeviceProperties`/`2` branding.
   - Direct Vulkan 1.4 ICD fast-path (`vkGetInstanceProcAddr` / `vkGetDeviceProcAddr`, `VkAndroidSurfaceCreateInfoKHR`, `MAILBOX`/`IMMEDIATE` present modes, `VK_IMAGE_USAGE_TRANSFER_SRC_BIT`, external memory/semaphore FD interop).
   - Sodium/Iris/ImmediatelyFast/Flashback/Voxy GL 4.6 bridge (`glBufferStorage`, `glMapBufferRange`, MDI emulation fallback, `glFinish` stall mitigation, PBO alignment, MRT `>= 8`, `glEnable`/`glDisable` GLES capability filtering with one-time unhandled-enum logging, `GL_PROXY_TEXTURE_1D/2D/3D/CUBE_MAP/2D_ARRAY` probing, full EGL 1.5 surface/sync/image symbol forwarding, `glClear`/`glClearColor`/`glViewport` export guards, `libmojort.so` self-interposition guard, and `MESA_DISK_CACHE_SINGLE_FILE=1` + `MESA_GLSL_CACHE_MAX_SIZE=512M` async pre-warmed shader cache, and TBDR `glInvalidateFramebuffer` default depth/stencil discard on Mali/Immortalis).
   - MediaTek (Mali/Immortalis) & Snapdragon (Adreno) heterogeneous big+prime core affinity (`1+3+4` / `2+6` / `4+4`), debounced ADPF render-thread handoff reporting, and off-heap memory trimming.

---

## For Users: Installing the Renderer Plugin APK

> **Note:** LibreMobile is already built directly into [Libre Launcher](https://github.com/PolskieWin/libre-launcher/releases/latest). You only need the standalone Plugin APK if you want to import LibreMobile into another launcher (ZalithLauncher, Fold Craft Launcher, MojoLauncher, etc.) or test standalone plugin updates.

1. Download **`LibreMobile-v4.30-Plugin-arm64-v8a.apk`** from [Releases](https://github.com/PolskieWin/LibreMobile/releases/latest).
2. Install the APK on your Android (`arm64-v8a`, Android 7.0+ / API 24+) device.
3. Open your launcher (**ZalithLauncher**, **FCL**, **MojoLauncher**, or **LibreLauncher**).
4. Go to **Settings -> Video / Renderer** and select:
   - **`LibreMobile Engine v4.30 (GL 4.6 / Vulkan 1.4)`**
5. Make sure your launcher has a backing GL/Vulkan provider installed (Mesa Zink / Turnip or MobileGlues), which LibreMobile wraps and accelerates automatically.

> **Updating the Plugin APK:** Release plugin APKs are signed with an ephemeral CI key (no persistent private keystore is stored). When updating to a newer release, uninstall the previous `LibreMobile Renderer` plugin first, then install the new APK.

### Verify Authenticity (Avoid Fake / Trojan Builds)
Only download LibreMobile from `https://github.com/PolskieWin/LibreMobile/releases`. Before installing or bundling, verify file checksums and GitHub Actions build provenance:
```bash
# 1. Verify file checksums
sha256sum -c SHA256SUMS.txt

# 2. Verify cryptographic GitHub Actions build provenance (requires GitHub CLI)
gh attestation verify LibreMobile-v4.30-Plugin-arm64-v8a.apk --owner PolskieWin
```

---

## For Launcher Developers: Adding LibreMobile to Your Launcher

### Option A: Drop-in Android Library (`.aar`) — Recommended for Gradle Launchers

1. Download **`libremobile-v4.30-android.aar`** from [Releases](https://github.com/PolskieWin/LibreMobile/releases/latest) and place it in `app/libs/`.
2. Add it to your app module's `build.gradle` / `build.gradle.kts`:
   ```groovy
   dependencies {
       implementation files("libs/libremobile-v4.30-android.aar")
   }
   ```
3. Configure environment variables before launching the JVM:
   ```kotlin
   import org.libre.mobile.sdk.LibreMobileSdk

   // Example: resolve capabilities from compat/list.txt (or pass 0L for defaults)
   val compatText = LibreMobileSdk.readBundledCompatList(context)
   val capMask = LibreMobileSdk.parseCapabilitiesCsv("IGNORE_UNSUPPORTED_DSA,FORCE_CORE_PROFILE_330")

   val env = LibreMobileSdk.buildDefaultEnvironment(capMask)
   envMap.putAll(env)

   // Point your launcher's GL/EGL library selection to libremobile.so inside nativeLibraryDir.
   // LibreMobile automatically forwards to libEGL_mesa.so / libmobileglues.so / libEGL.so
   // (override explicitly with LIBRE_REAL_EGL if needed).
   ```

### Option B: Developer SDK Archive (`.zip`) — C/C++, CMake, or Custom Launchers

1. Download and extract **`LibreMobile-v4.30-SDK-arm64-v8a.zip`**.
2. Copy `jniLibs/arm64-v8a/libremobile.so` into your launcher's `jniLibs/arm64-v8a/` directory.
3. Copy `compat/list.txt` into `assets/compat/list.txt`.
4. Include `include/libremobile.h` and `include/libremobile_caps.h` in your native bridge to call `LibreMobile_SetCapabilityMask(uint64_t)` directly, or simply pass `LIBREMOBILE_CAP_MASK=0x...` in the game process environment.
5. For plugin-style discovery in Zalith / FCL / Mojo forks, see `manifest/plugin_metadata.xml` inside the SDK archive.

### Option C: Build From Source (Android NDK + CMake)

```bash
cmake -S . -B build-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-arm64 -j$(nproc)

# Package Plugin APK, Android AAR, and Developer SDK ZIP
VERSION=4.30 bash scripts/build-apk.sh build-arm64/libremobile.so
VERSION=4.30 bash scripts/build-aar.sh build-arm64/libremobile.so
VERSION=4.30 bash scripts/build-sdk-zip.sh build-arm64/libremobile.so
```

---

## Environment Variables Reference

| Variable | Example | Description |
|---|---|---|
| `LIBRE_MOBILE_ACTIVE` | `1` (default) | Defaults to active when `libremobile.so` is loaded; set to `0`/`false` to disable GL hooks and F3 branding |
| `LIBRE_GRAPHICS_API` | `vulkan` | Routes directly to native Vulkan ICD without Zink/GL overrides (e.g., Minecraft 26.2+ `preferredGraphicsBackend:vulkan`) |
| `FORCE_VSYNC` | `1` or `0` | Forces `MESA_VK_WSI_PRESENT_MODE=fifo` when `1`/`true`; otherwise prefers `mailbox` |
| `LIBREMOBILE_CAP_MASK` | `0x30` | Hex/decimal bitmask of Layer 1 `CAP_*` flags |
| `LIBRE_REAL_EGL` | `libEGL_mesa.so` | Explicit backing EGL library path/name if auto-discovery is overridden |
| `LIBRE_SODIUM_BACKEND` | `zink` or `mobileglues` | Selects underlying GL 4.6 translation backend |
| `LIBRE_MODS_DIR` | `/path/to/mods` | Optional mods folder hint for native pre-init scanner |

---

## License

Licensed under the **GNU Lesser General Public License v3.0 (`LGPL-3.0-only`)**. See [LICENSE](LICENSE).

# LibreMobile

Private repository for LibreMobile native builds (`libremobile.so` for Android `arm64-v8a`).

## Features (v2.30)
- **VulkanMod Support**: `nativeSetupVulkanMod` / `libre_setup_vulkanmod` with Vulkan API version probing (`vkEnumerateInstanceVersion`), GPU-specific WSI present mode tuning (Turnip/Adreno mailbox vs Mali safe FIFO, Xclipse RADV), `MESA_DISK_CACHE_SINGLE_FILE`, and `RLIMIT_NOFILE` expansion for Vulkan sync FDs.
- **Improved Sodium & Iris Support**: Expanded Core 4.6 / ARB extension set, deduplicated `glGetIntegerv(GL_NUM_EXTENSIONS)` & `glGetStringi` handling, thread-safe `glGetString(GL_EXTENSIONS)` caching, and GLSL midshader/redeclaration/interpolation flags.
- **FerriteCore & Memory Optimization**: `mallopt(M_DECAY_TIME)` & `nativeTrimMemory` / `libre_trim_memory` (`M_PURGE`), `MALLOC_ARENA_MAX` tuning, and `RLIMIT_NOFILE` expansion up to 65536.
- **LOD Mods (Distant Horizons, Voxy, Bobby)**: OpenGL 4.6 compute/SSBO/indirect draw/image load-store extensions, high FD limits for SQLite/LMDB/Zstd LOD stores, and ADPF render-thread tracking across swapchain/thread recreations.

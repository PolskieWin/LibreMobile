#include "shader_cache_prewarm.h"

#include <atomic>
#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

namespace libre {

namespace {

constexpr size_t kMaxPrewarmBytes = 128u * 1024u * 1024u;

std::atomic<bool> g_prewarm_started{false};
std::atomic<bool> g_prewarm_stop{false};
size_t g_prewarmed_bytes = 0;

void warm_file_ro(const char* path) {
    if (!path || g_prewarm_stop.load(std::memory_order_acquire) ||
        g_prewarmed_bytes >= kMaxPrewarmBytes) return;

    struct stat st{};
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0) {
        return;
    }

    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;

    size_t remaining = kMaxPrewarmBytes - g_prewarmed_bytes;
    size_t to_read = (static_cast<size_t>(st.st_size) < remaining)
                         ? static_cast<size_t>(st.st_size)
                         : remaining;

#ifdef POSIX_FADV_WILLNEED
    (void)posix_fadvise(fd, 0, static_cast<off_t>(to_read), POSIX_FADV_WILLNEED);
#endif

    // Sequential 64 KB read loop ensures pages are actually resident even on kernels ignoring fadvise
    alignas(16) static unsigned char s_read_buf[65536];
    size_t read_total = 0;
    while (read_total < to_read) {
        if (g_prewarm_stop.load(std::memory_order_acquire)) break;
        size_t chunk = to_read - read_total;
        if (chunk > sizeof(s_read_buf)) chunk = sizeof(s_read_buf);
        ssize_t n = read(fd, s_read_buf, chunk);
        if (n <= 0) break;
        read_total += static_cast<size_t>(n);
    }
    g_prewarmed_bytes += read_total;
    close(fd);
}

void warm_cache_dir(const char* dir_path) {
    if (!dir_path || dir_path[0] == '\0' || g_prewarm_stop.load(std::memory_order_acquire)) return;

    DIR* d = opendir(dir_path);
    if (!d) return;

    struct dirent* ent = nullptr;
    while ((ent = readdir(d)) != nullptr) {
        if (g_prewarm_stop.load(std::memory_order_acquire)) break;
        if (ent->d_name[0] == '.') continue;
        char full[PATH_MAX];
        int n = snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
        if (n > 0 && static_cast<size_t>(n) < sizeof(full)) {
            struct stat st{};
            if (stat(full, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
                warm_file_ro(full);
            }
        }
    }
    closedir(d);
}

void try_warm_base_dir(const char* base) {
    if (!base || base[0] == '\0' || g_prewarm_stop.load(std::memory_order_acquire)) return;

    static const char* const kSubdirs[] = {
        "mesa_shader_cache_sf",
        "mesa_shader_cache_db",
        "mesa_shader_cache"
    };
    char candidate[PATH_MAX];
    for (const char* sub : kSubdirs) {
        if (g_prewarm_stop.load(std::memory_order_acquire)) return;
        int n = snprintf(candidate, sizeof(candidate), "%s/%s", base, sub);
        if (n > 0 && static_cast<size_t>(n) < sizeof(candidate)) {
            struct stat st{};
            if (stat(candidate, &st) == 0) {
                if (S_ISREG(st.st_mode)) {
                    warm_file_ro(candidate);
                } else if (S_ISDIR(st.st_mode)) {
                    warm_cache_dir(candidate);
                }
            }
        }
    }
}

void* prewarm_worker(void*) {
    // Low scheduling priority so shader pre-warming never stalls rendering or game launch
    (void)nice(10);

    const char* explicit_dir = getenv("MESA_SHADER_CACHE_DIR");
    if (explicit_dir && explicit_dir[0] != '\0') {
        struct stat st{};
        if (stat(explicit_dir, &st) == 0) {
            if (S_ISREG(st.st_mode)) {
                warm_file_ro(explicit_dir);
            } else if (S_ISDIR(st.st_mode)) {
                warm_cache_dir(explicit_dir);
                try_warm_base_dir(explicit_dir);
            }
        }
    }

    if (!g_prewarm_stop.load(std::memory_order_acquire) && g_prewarmed_bytes < kMaxPrewarmBytes) {
        const char* glsl_dir = getenv("MESA_GLSL_CACHE_DIR");
        if (glsl_dir && glsl_dir[0] != '\0' &&
            (!explicit_dir || strcmp(glsl_dir, explicit_dir) != 0)) {
            struct stat st{};
            if (stat(glsl_dir, &st) == 0) {
                if (S_ISREG(st.st_mode)) {
                    warm_file_ro(glsl_dir);
                } else if (S_ISDIR(st.st_mode)) {
                    warm_cache_dir(glsl_dir);
                    try_warm_base_dir(glsl_dir);
                }
            }
        }
    }

    if (!g_prewarm_stop.load(std::memory_order_acquire) && g_prewarmed_bytes < kMaxPrewarmBytes) {
        const char* xdg = getenv("XDG_CACHE_HOME");
        if (xdg && xdg[0] != '\0') {
            try_warm_base_dir(xdg);
        }
    }

    if (!g_prewarm_stop.load(std::memory_order_acquire) && g_prewarmed_bytes < kMaxPrewarmBytes) {
        const char* home = getenv("HOME");
        if (home && home[0] != '\0') {
            char home_cache[PATH_MAX];
            int n = snprintf(home_cache, sizeof(home_cache), "%s/.cache", home);
            if (n > 0 && static_cast<size_t>(n) < sizeof(home_cache)) {
                try_warm_base_dir(home_cache);
            }
        }
    }

    return nullptr;
}

} // namespace

void start_shader_cache_prewarm() {
    const char* disk_disable = getenv("MESA_DISK_CACHE_DISABLE");
    const char* shader_disable = getenv("MESA_SHADER_CACHE_DISABLE");
    if ((disk_disable && (strcmp(disk_disable, "1") == 0 || strcasecmp(disk_disable, "true") == 0)) ||
        (shader_disable && (strcmp(shader_disable, "1") == 0 || strcasecmp(shader_disable, "true") == 0))) {
        return;
    }
    bool expected = false;
    if (!g_prewarm_started.compare_exchange_strong(
            expected, true, std::memory_order_acq_rel, std::memory_order_relaxed)) {
        return;
    }
    g_prewarm_stop.store(false, std::memory_order_release);
    g_prewarmed_bytes = 0;

    pthread_attr_t attr;
    if (pthread_attr_init(&attr) != 0) {
        g_prewarm_started.store(false, std::memory_order_release);
        return;
    }
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_t tid;
    int rc = pthread_create(&tid, &attr, prewarm_worker, nullptr);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        g_prewarm_started.store(false, std::memory_order_release);
    }
}

void stop_shader_cache_prewarm() {
    g_prewarm_stop.store(true, std::memory_order_release);
}

} // namespace libre

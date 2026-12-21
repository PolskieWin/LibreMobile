#include "libremobile_internal.h"

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <malloc.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#ifndef MADV_DONTNEED
#define MADV_DONTNEED 4
#endif

#ifndef MADV_WILLNEED
#define MADV_WILLNEED 3
#endif

#ifndef MADV_HUGEPAGE
#define MADV_HUGEPAGE 14
#endif

#ifndef MADV_COLD
#define MADV_COLD 20
#endif

#ifndef M_DECAY_TIME
#define M_DECAY_TIME (-100)
#endif

#ifndef M_PURGE
#define M_PURGE (-101)
#endif

#ifndef M_PURGE_ALL
#define M_PURGE_ALL (-104)
#endif

namespace libre {

namespace {

struct APerformanceHintManager;
struct APerformanceHintSession;

using pfn_APerformanceHint_getManager = APerformanceHintManager* (*)(void);
using pfn_APerformanceHint_createSession = APerformanceHintSession* (*)(
    APerformanceHintManager*, const int32_t*, size_t, int64_t);
using pfn_APerformanceHint_reportActualWorkDuration = int (*)(APerformanceHintSession*, int64_t);
using pfn_APerformanceHint_updateTargetWorkDuration = int (*)(APerformanceHintSession*, int64_t);
using pfn_APerformanceHint_closeSession = void (*)(APerformanceHintSession*);
using pfn_mallopt_t = int (*)(int, int);
using PFN_VOID_FUNC = void (*)(void);

pthread_mutex_t g_affinity_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t g_adpf_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_once_t g_adpf_init_once = PTHREAD_ONCE_INIT;

thread_local bool t_big_core_affine = false;
cpu_set_t g_perf_affinity_set;
cpu_set_t g_render_affinity_set;
cpu_set_t g_eff_affinity_set;
bool g_has_affinity_sets = false;
unsigned int g_perf_core_count = 0;
unsigned int g_render_core_count = 0;
unsigned int g_eff_core_count = 0;

pthread_mutex_t g_bg_worker_mutex = PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t g_bg_worker_cond = PTHREAD_COND_INITIALIZER;
pthread_once_t g_bg_cond_init_once = PTHREAD_ONCE_INIT;
bool g_bg_worker_started = false;
bool g_bg_worker_stop = false;

pthread_once_t g_uncapped_init_once = PTHREAD_ONCE_INIT;
bool g_uncapped_value = true;

void init_bg_cond_once() {
    pthread_condattr_t cattr;
    if (pthread_condattr_init(&cattr) == 0) {
        (void)pthread_condattr_setclock(&cattr, CLOCK_MONOTONIC);
        (void)pthread_cond_init(&g_bg_worker_cond, &cattr);
        pthread_condattr_destroy(&cattr);
    }
}

void init_uncapped_once() {
    const char* force_vsync = getenv("FORCE_VSYNC");
    const char* uncapped = getenv("LIBRE_UNCAPPED_FPS");
    bool vsync_forced = force_vsync && (strcmp(force_vsync, "1") == 0 || strcasecmp(force_vsync, "true") == 0);
    g_uncapped_value = !vsync_forced && uncapped && (strcmp(uncapped, "1") == 0 || strcasecmp(uncapped, "true") == 0);
}

int64_t g_adpf_ema_ns = 0;
int g_adpf_up_streak = 0;
int g_adpf_down_streak = 0;

void* g_libandroid_handle = nullptr;
pfn_APerformanceHint_getManager g_pfn_getManager = nullptr;
pfn_APerformanceHint_createSession g_pfn_createSession = nullptr;
pfn_APerformanceHint_reportActualWorkDuration g_pfn_reportActualWorkDuration = nullptr;
pfn_APerformanceHint_updateTargetWorkDuration g_pfn_updateTargetWorkDuration = nullptr;
pfn_APerformanceHint_closeSession g_pfn_closeSession = nullptr;

APerformanceHintManager* g_adpf_manager = nullptr;
APerformanceHintSession* g_adpf_session = nullptr;
bool g_adpf_session_attempted = false;
int32_t g_adpf_session_tid = 0;
int64_t g_adpf_target_duration_ns = 16666667LL;
struct timespec g_last_swap_time = {0, 0};

size_t g_cached_page_size = 0;
pfn_mallopt_t g_pfn_mallopt = nullptr;
pthread_once_t g_mallopt_init_once = PTHREAD_ONCE_INIT;

void init_mallopt_once() {
    g_pfn_mallopt = reinterpret_cast<pfn_mallopt_t>(dlsym(RTLD_DEFAULT, "mallopt"));
}

inline int32_t get_current_tid() {
    return static_cast<int32_t>(syscall(SYS_gettid));
}

int invoke_mallopt(int option, int value) {
    pthread_once(&g_mallopt_init_once, init_mallopt_once);
    if (g_pfn_mallopt) {
        return g_pfn_mallopt(option, value);
    }
    return 0;
}

void init_adpf_once() {
    if (g_libandroid_handle) return;
    void* libandroid = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!libandroid) return;

    g_pfn_getManager = reinterpret_cast<pfn_APerformanceHint_getManager>(
        dlsym(libandroid, "APerformanceHint_getManager"));
    g_pfn_createSession = reinterpret_cast<pfn_APerformanceHint_createSession>(
        dlsym(libandroid, "APerformanceHint_createSession"));
    g_pfn_reportActualWorkDuration = reinterpret_cast<pfn_APerformanceHint_reportActualWorkDuration>(
        dlsym(libandroid, "APerformanceHint_reportActualWorkDuration"));
    g_pfn_updateTargetWorkDuration = reinterpret_cast<pfn_APerformanceHint_updateTargetWorkDuration>(
        dlsym(libandroid, "APerformanceHint_updateTargetWorkDuration"));
    g_pfn_closeSession = reinterpret_cast<pfn_APerformanceHint_closeSession>(
        dlsym(libandroid, "APerformanceHint_closeSession"));

    if (g_pfn_getManager) {
        g_adpf_manager = g_pfn_getManager();
    }

    if (!g_adpf_manager || !g_pfn_createSession || !g_pfn_reportActualWorkDuration) {
        dlclose(libandroid);
        g_pfn_getManager = nullptr;
        g_pfn_createSession = nullptr;
        g_pfn_reportActualWorkDuration = nullptr;
        g_pfn_updateTargetWorkDuration = nullptr;
        g_pfn_closeSession = nullptr;
        g_adpf_manager = nullptr;
    } else {
        g_libandroid_handle = libandroid;
    }
}

void create_topology_masks_locked() {
    if (g_has_affinity_sets) return;

    constexpr unsigned int kMaxCpus = 64;
    unsigned long core_freq[kMaxCpus] = {};
    unsigned long max_freq = 0;
    unsigned long min_freq = ~0UL;
    unsigned int corecnt = 0;
    unsigned int readable_cores = 0;

    long conf_cpus = sysconf(_SC_NPROCESSORS_CONF);
    if (conf_cpus <= 0) conf_cpus = sysconf(_SC_NPROCESSORS_ONLN);
    if (conf_cpus <= 0) conf_cpus = 16;
    unsigned int scan_limit = static_cast<unsigned int>(conf_cpus);
    if (scan_limit > kMaxCpus) scan_limit = kMaxCpus;
    if (scan_limit > static_cast<unsigned int>(CPU_SETSIZE)) {
        scan_limit = static_cast<unsigned int>(CPU_SETSIZE);
    }

    for (unsigned int cpu = 0; cpu < scan_limit; ++cpu) {
        char path[128];
        snprintf(path, sizeof(path),
                 "/sys/devices/system/cpu/cpu%u/cpufreq/cpuinfo_max_freq", cpu);
        int fd = open(path, O_RDONLY);
        if (fd == -1) continue;
        char buf[64];
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (n > 0) {
            buf[n] = '\0';
            unsigned long freq = strtoul(buf, nullptr, 10);
            if (freq > 0) {
                core_freq[cpu] = freq;
                if (freq > max_freq) max_freq = freq;
                if (freq < min_freq) min_freq = freq;
                ++readable_cores;
            }
        }
    }
    corecnt = scan_limit;

    CPU_ZERO(&g_perf_affinity_set);
    CPU_ZERO(&g_render_affinity_set);
    CPU_ZERO(&g_eff_affinity_set);
    unsigned int perf_count = 0;
    unsigned int render_count = 0;
    unsigned int eff_count = 0;

    bool has_heterogeneous = (min_freq != ~0UL && max_freq > min_freq);
    if (readable_cores > 0 && max_freq > 0 && (has_heterogeneous || readable_cores == scan_limit)) {
        // Collect distinct sorted non-zero frequencies (descending)
        unsigned long tiers[kMaxCpus] = {};
        unsigned int tier_count = 0;
        for (unsigned int i = 0; i < corecnt; ++i) {
            unsigned long f = core_freq[i];
            if (f == 0) continue;
            bool exists = false;
            for (unsigned int t = 0; t < tier_count; ++t) {
                if (tiers[t] == f) {
                    exists = true;
                    break;
                }
            }
            if (!exists && tier_count < kMaxCpus) {
                tiers[tier_count++] = f;
            }
        }
        // Simple insertion sort descending
        for (unsigned int i = 1; i < tier_count; ++i) {
            unsigned long key = tiers[i];
            int j = static_cast<int>(i) - 1;
            while (j >= 0 && tiers[j] < key) {
                tiers[j + 1] = tiers[j];
                --j;
            }
            tiers[j + 1] = key;
        }

        // On >= 4-tier SoCs (e.g. Exynos 2400 1+2+3+4, Snapdragon 8 Gen 3 1+3+2+2),
        // pin the Render thread to the top 2 tiers (Prime + Big) to avoid mid cores.
        unsigned long render_floor = (tier_count >= 4) ? tiers[1] : (min_freq + 1);

        for (unsigned int i = 0; i < corecnt; ++i) {
            if (core_freq[i] == 0) continue;
            if (!has_heterogeneous || core_freq[i] > min_freq) {
                CPU_SET(i, &g_perf_affinity_set);
                ++perf_count;
                if (!has_heterogeneous || core_freq[i] >= render_floor) {
                    CPU_SET(i, &g_render_affinity_set);
                    ++render_count;
                }
            }
            if (has_heterogeneous && core_freq[i] == min_freq) {
                CPU_SET(i, &g_eff_affinity_set);
                ++eff_count;
            }
        }
    }

    if (perf_count == 0 || eff_count == 0) {
        long onln = sysconf(_SC_NPROCESSORS_ONLN);
        if (onln <= 0) onln = static_cast<long>(corecnt > 0 ? corecnt : 4);
        unsigned int total = static_cast<unsigned int>(onln);
        if (total > static_cast<unsigned int>(CPU_SETSIZE)) {
            total = static_cast<unsigned int>(CPU_SETSIZE);
        }
        if (perf_count == 0) {
            unsigned int start = (total > 2) ? (total / 2) : 0;
            for (unsigned int i = start; i < total; ++i) {
                CPU_SET(i, &g_perf_affinity_set);
                ++perf_count;
            }
        }
        if (eff_count == 0) {
            unsigned int end = (total > 1) ? (total / 2) : 1;
            for (unsigned int i = 0; i < end; ++i) {
                CPU_SET(i, &g_eff_affinity_set);
                ++eff_count;
            }
        }
    }
    if (render_count == 0) {
        g_render_affinity_set = g_perf_affinity_set;
        render_count = perf_count;
    }

    g_perf_core_count = perf_count;
    g_render_core_count = render_count;
    g_eff_core_count = eff_count;
    g_has_affinity_sets = true;
    LOGI("CPU big.LITTLE topology: cores=%u, render_cores=%u, perf_cores=%u, eff_cores=%u (min=%lu, max=%lu kHz)",
         corecnt, render_count, perf_count, eff_count, min_freq == ~0UL ? 0UL : min_freq, max_freq);
}

bool is_numeric_tid(const char* name, pid_t* out_tid) {
    if (!name || name[0] == '\0') return false;
    for (const char* p = name; *p != '\0'; ++p) {
        if (!isdigit(static_cast<unsigned char>(*p))) return false;
    }
    errno = 0;
    long val = strtol(name, nullptr, 10);
    if (errno != 0 || val <= 0 || val > INT_MAX) return false;
    *out_tid = static_cast<pid_t>(val);
    return true;
}

int classify_worker_thread_tier(const char* comm, uint32_t mods) {
    if (!comm || comm[0] == '\0') return LIBRE_THREAD_TIER_AUTO;

    // Background chunk generation, disk I/O, and e4mc network tunnel pools -> Efficiency/Mid cores
    if ((mods & MOD_C2ME) && (
            strcasestr(comm, "C2ME") != nullptr ||
            strcasestr(comm, "WorldGen") != nullptr ||
            strcasestr(comm, "ChunkIO") != nullptr ||
            strcasestr(comm, "RegionFile") != nullptr ||
            strcasestr(comm, "ForkJoinPool") != nullptr ||
            strcasestr(comm, "IO-") != nullptr)) {
        return LIBRE_THREAD_TIER_EFF;
    }
    if ((mods & MOD_E4MC) && (
            strcasestr(comm, "Netty") != nullptr ||
            strcasestr(comm, "epoll") != nullptr ||
            strcasestr(comm, "e4mc") != nullptr ||
            strcasestr(comm, "quic") != nullptr ||
            strcasestr(comm, "dialer") != nullptr)) {
        return LIBRE_THREAD_TIER_EFF;
    }

    // Render, input, occlusion culling, and chunk meshing -> Prime/Performance cores
    if (strcasestr(comm, "Render thread") != nullptr ||
        strcasestr(comm, "EntityCulling") != nullptr ||
        strcasestr(comm, "Culling") != nullptr ||
        strcasestr(comm, "AsyncInput") != nullptr ||
        strcasestr(comm, "Touch") != nullptr ||
        strcasestr(comm, "Server thread") != nullptr ||
        strcasestr(comm, "Chunk") != nullptr ||
        strcasestr(comm, "Mesh") != nullptr ||
        strcasestr(comm, "Sodium") != nullptr ||
        strcasestr(comm, "Lithium") != nullptr ||
        strcasestr(comm, "Worker-") != nullptr ||
        strcasestr(comm, "Tick") != nullptr) {
        return LIBRE_THREAD_TIER_PERF;
    }
    if ((mods & MOD_LITHIUM) && strcasestr(comm, "ForkJoinPool") != nullptr) {
        return LIBRE_THREAD_TIER_PERF;
    }
    return LIBRE_THREAD_TIER_AUTO;
}

bool is_render_thread_name(const char* comm) {
    return comm && strcasestr(comm, "Render thread") != nullptr;
}

int64_t adpf_target_for_duration(int64_t dur_ns, bool uncapped) {
    if (dur_ns <= 4200000LL) return 4166666LL;
    if (dur_ns <= 6200000LL) return 6060606LL;
    if (dur_ns <= 7200000LL) return 6944444LL;
    if (dur_ns <= 9000000LL) return 8333333LL;
    if (uncapped || dur_ns <= 18000000LL) return 16666667LL;
    return 33333333LL;
}

void* background_affinity_worker(void*) {
    (void)nice(10);
    pthread_mutex_lock(&g_bg_worker_mutex);
    while (!g_bg_worker_stop) {
        struct timespec deadline{};
        clock_gettime(CLOCK_MONOTONIC, &deadline);
        deadline.tv_sec += 3;
        int wait_rc = pthread_cond_timedwait(&g_bg_worker_cond, &g_bg_worker_mutex, &deadline);
        if (g_bg_worker_stop) break;
        if (wait_rc == ETIMEDOUT) {
            pthread_mutex_unlock(&g_bg_worker_mutex);
            uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
            if (mods & (MOD_LITHIUM | MOD_C2ME | MOD_ENTITYCULLING | MOD_E4MC)) {
                libre_bind_worker_threads(LIBRE_THREAD_TIER_AUTO);
                if (mods & MOD_E4MC) {
                    libre_tune_active_sockets();
                }
            }
            pthread_mutex_lock(&g_bg_worker_mutex);
        }
    }
    pthread_mutex_unlock(&g_bg_worker_mutex);
    return nullptr;
}

void ensure_background_affinity_worker() {
    if (__atomic_load_n(&g_bg_worker_started, __ATOMIC_ACQUIRE)) return;
    pthread_once(&g_bg_cond_init_once, init_bg_cond_once);
    pthread_mutex_lock(&g_bg_worker_mutex);
    if (!g_bg_worker_started && !g_bg_worker_stop) {
        pthread_attr_t attr;
        if (pthread_attr_init(&attr) == 0) {
            pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            pthread_t tid;
            if (pthread_create(&tid, &attr, background_affinity_worker, nullptr) == 0) {
                __atomic_store_n(&g_bg_worker_started, true, __ATOMIC_RELEASE);
            }
            pthread_attr_destroy(&attr);
        }
    }
    pthread_mutex_unlock(&g_bg_worker_mutex);
}

bool align_range(void* ptr, size_t size, uintptr_t* out_start, size_t* out_len) {
    if (!ptr || size == 0) return false;
    size_t page_size = get_system_page_size();
    uintptr_t raw_start = reinterpret_cast<uintptr_t>(ptr);
    uintptr_t aligned_start = raw_start & ~static_cast<uintptr_t>(page_size - 1);
    if (raw_start > UINTPTR_MAX - size) return false;
    uintptr_t raw_end = raw_start + size;
    if (raw_end > UINTPTR_MAX - (page_size - 1)) return false;
    uintptr_t aligned_end = (raw_end + page_size - 1) & ~static_cast<uintptr_t>(page_size - 1);
    size_t aligned_len = static_cast<size_t>(aligned_end - aligned_start);
    if (aligned_len == 0) return false;
    *out_start = aligned_start;
    *out_len = aligned_len;
    return true;
}

} // namespace

size_t get_system_page_size() {
    size_t ps = __atomic_load_n(&g_cached_page_size, __ATOMIC_RELAXED);
    if (ps != 0) return ps;
    long sys_ps = sysconf(_SC_PAGESIZE);
    ps = (sys_ps > 0) ? static_cast<size_t>(sys_ps) : 4096u;
    __atomic_store_n(&g_cached_page_size, ps, __ATOMIC_RELAXED);
    return ps;
}

void make_big_core_affine() {
    if (t_big_core_affine) return;

    auto host_affine = reinterpret_cast<PFN_VOID_FUNC>(dlsym(RTLD_DEFAULT, "make_big_core_affine"));
    if (host_affine) {
        host_affine();
        t_big_core_affine = true;
        return;
    }

    pthread_mutex_lock(&g_affinity_mutex);
    create_topology_masks_locked();
    cpu_set_t mask = g_perf_affinity_set;
    pthread_mutex_unlock(&g_affinity_mutex);

    if (sched_setaffinity(0, sizeof(cpu_set_t), &mask) == 0) {
        t_big_core_affine = true;
    }
}

void apply_fd_and_memory_optimizations() {
    struct rlimit rl{};
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
        rlim_t target = rl.rlim_max;
        if (target == RLIM_INFINITY || target > 65536) {
            target = 65536;
        }
        if (rl.rlim_cur < target) {
            rl.rlim_cur = target;
            if (setrlimit(RLIMIT_NOFILE, &rl) == 0) {
                LOGI("Raised RLIMIT_NOFILE soft limit to %lu", static_cast<unsigned long>(target));
            }
        }
    }

    setenv("MALLOC_ARENA_MAX", "2", 0);
    invoke_mallopt(M_DECAY_TIME, 1);
}

void apply_ferritecore_memory_tuning() {
    apply_fd_and_memory_optimizations();
    setenv("LIBRE_FERRITECORE_ACTIVE", "1", 1);
    setenv("LIBRE_MOD_COMPAT_FERRITECORE", "1", 1);
    invoke_mallopt(M_DECAY_TIME, 1);
    invoke_mallopt(M_PURGE, 0);
    LOGI("FerriteCore native off-heap tuning active (page_size=%zu, M_DECAY_TIME=1)", get_system_page_size());
}

void apply_modernfix_memory_tuning() {
    apply_fd_and_memory_optimizations();
    setenv("LIBRE_MODERNFIX_ACTIVE", "1", 1);
    setenv("LIBRE_MOD_COMPAT_MODERNFIX", "1", 1);
    invoke_mallopt(M_DECAY_TIME, 1);
    invoke_mallopt(M_PURGE, 0);
    LOGI("ModernFix LMK off-heap reclaim active (MADV_DONTNEED + M_PURGE)");
}

void apply_lithium_thread_tuning() {
    setenv("LIBRE_LITHIUM_ACTIVE", "1", 1);
    setenv("LIBRE_MOD_COMPAT_LITHIUM", "1", 1);
    int pinned = libre_bind_worker_threads(LIBRE_THREAD_TIER_AUTO);
    LOGI("Lithium performance-core thread affinity tuning active (pinned=%d)", pinned);
}

void apply_c2me_and_culling_affinity() {
    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (mods & MOD_C2ME) {
        setenv("LIBRE_C2ME_EFFICIENCY_AFFINITY", "1", 1);
        setenv("LIBRE_MOD_COMPAT_C2ME", "1", 1);
    }
    if (mods & MOD_ENTITYCULLING) {
        setenv("LIBRE_ENTITYCULLING_PERF_AFFINITY", "1", 1);
        setenv("LIBRE_MOD_COMPAT_ENTITYCULLING", "1", 1);
    }
    int pinned = libre_bind_worker_threads(LIBRE_THREAD_TIER_AUTO);
    LOGI("big.LITTLE worker routing active (C2ME=%d, EntityCulling=%d, bound=%d)",
         (mods & MOD_C2ME) ? 1 : 0, (mods & MOD_ENTITYCULLING) ? 1 : 0, pinned);
}

void apply_e4mc_tuning() {
    setenv("LIBRE_E4MC_NET_UNTROTTLED", "1", 1);
    setenv("LIBRE_MOD_COMPAT_E4MC", "1", 1);
    int tuned = libre_tune_active_sockets();
    int bound = libre_bind_worker_threads(LIBRE_THREAD_TIER_AUTO);
    LOGI("e4mc tunnel tuning active (tuned_sockets=%d, bound_threads=%d)", tuned, bound);
}

void stop_background_affinity_worker() {
    // Signal detached worker to exit cleanly without calling pthread_join()
    // inside __attribute__((destructor)) while Bionic holds g_dl_mutex.
    pthread_once(&g_bg_cond_init_once, init_bg_cond_once);
    pthread_mutex_lock(&g_bg_worker_mutex);
    g_bg_worker_stop = true;
    __atomic_store_n(&g_bg_worker_started, false, __ATOMIC_RELEASE);
    pthread_cond_signal(&g_bg_worker_cond);
    pthread_mutex_unlock(&g_bg_worker_mutex);
}

void report_adpf_swap_internal() {
    pthread_once(&g_adpf_init_once, init_adpf_once);
    pthread_once(&g_uncapped_init_once, init_uncapped_once);
    make_big_core_affine();

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (mods & (MOD_LITHIUM | MOD_C2ME | MOD_ENTITYCULLING | MOD_E4MC)) {
        ensure_background_affinity_worker();
    }

    struct timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    int32_t tid = get_current_tid();

    static int32_t g_adpf_candidate_tid = 0;
    static int g_adpf_candidate_swaps = 0;
    pthread_mutex_lock(&g_adpf_mutex);
    if (g_pfn_createSession && g_adpf_manager) {
        if (!g_adpf_session_attempted) {
            g_adpf_session_attempted = true;
            g_adpf_session_tid = tid;
            g_adpf_candidate_tid = 0;
            g_adpf_candidate_swaps = 0;
            g_adpf_session = g_pfn_createSession(g_adpf_manager, &tid, 1, g_adpf_target_duration_ns);
        } else if (tid != g_adpf_session_tid && g_pfn_closeSession) {
            if (tid == g_adpf_candidate_tid) {
                g_adpf_candidate_swaps++;
            } else {
                g_adpf_candidate_tid = tid;
                g_adpf_candidate_swaps = 1;
            }
            if (g_adpf_candidate_swaps >= 10) {
                if (g_adpf_session) {
                    g_pfn_closeSession(g_adpf_session);
                    g_adpf_session = nullptr;
                }
                g_adpf_session_tid = tid;
                g_adpf_candidate_tid = 0;
                g_adpf_candidate_swaps = 0;
                g_adpf_ema_ns = 0;
                g_adpf_up_streak = 0;
                g_adpf_down_streak = 0;
                g_adpf_session = g_pfn_createSession(g_adpf_manager, &tid, 1, g_adpf_target_duration_ns);
                g_last_swap_time.tv_sec = 0;
                g_last_swap_time.tv_nsec = 0;
            }
        } else {
            g_adpf_candidate_tid = 0;
            g_adpf_candidate_swaps = 0;
        }
    }

    if (g_last_swap_time.tv_sec != 0 && g_adpf_session &&
        g_pfn_reportActualWorkDuration && tid == g_adpf_session_tid) {
        int64_t dur = static_cast<int64_t>(now.tv_sec - g_last_swap_time.tv_sec) * 1000000000LL +
                      static_cast<int64_t>(now.tv_nsec - g_last_swap_time.tv_nsec);
        if (dur > 1000000LL && dur < 100000000LL) {
            if (g_adpf_ema_ns == 0) {
                g_adpf_ema_ns = dur;
            } else {
                g_adpf_ema_ns = (g_adpf_ema_ns * 7 + dur) / 8;
            }
            int64_t candidate_target = adpf_target_for_duration(g_adpf_ema_ns, g_uncapped_value);
            if (candidate_target < g_adpf_target_duration_ns) {
                g_adpf_down_streak++;
                g_adpf_up_streak = 0;
                if (g_adpf_down_streak >= 10 && g_pfn_updateTargetWorkDuration) {
                    g_adpf_target_duration_ns = candidate_target;
                    g_adpf_down_streak = 0;
                    g_pfn_updateTargetWorkDuration(g_adpf_session, candidate_target);
                }
            } else if (candidate_target > g_adpf_target_duration_ns) {
                g_adpf_up_streak++;
                g_adpf_down_streak = 0;
                if (g_adpf_up_streak >= 30 && g_pfn_updateTargetWorkDuration) {
                    g_adpf_target_duration_ns = candidate_target;
                    g_adpf_up_streak = 0;
                    g_pfn_updateTargetWorkDuration(g_adpf_session, candidate_target);
                }
            } else {
                g_adpf_up_streak = 0;
                g_adpf_down_streak = 0;
            }
            g_pfn_reportActualWorkDuration(g_adpf_session, dur);
        }
    }
    if (tid == g_adpf_session_tid) {
        g_last_swap_time = now;
    }
    pthread_mutex_unlock(&g_adpf_mutex);
}

} // namespace libre

LIBRE_EXPORT void libre_adpf_report_swap(void) {
    libre::report_adpf_swap_internal();
}

LIBRE_EXPORT void libre_trim_memory(int level) {
    libre::invoke_mallopt(M_PURGE, 0);
    if (level >= 40) {
        libre::invoke_mallopt(M_PURGE_ALL, 0);
    }
}

LIBRE_EXPORT int libre_bind_worker_threads(int target_tier) {
    pthread_mutex_lock(&libre::g_affinity_mutex);
    libre::create_topology_masks_locked();
    cpu_set_t perf_mask = libre::g_perf_affinity_set;
    cpu_set_t render_mask = libre::g_render_affinity_set;
    cpu_set_t eff_mask = libre::g_eff_affinity_set;
    unsigned int perf_count = libre::g_perf_core_count;
    unsigned int render_count = libre::g_render_core_count;
    unsigned int eff_count = libre::g_eff_core_count;
    pthread_mutex_unlock(&libre::g_affinity_mutex);

    if (perf_count == 0 && eff_count == 0) return 0;

    if (target_tier == LIBRE_THREAD_TIER_PERF) {
        if (perf_count > 0 && sched_setaffinity(0, sizeof(cpu_set_t), &perf_mask) == 0) {
            libre::t_big_core_affine = true;
            return 1;
        }
        return 0;
    }
    if (target_tier == LIBRE_THREAD_TIER_EFF) {
        if (eff_count > 0 && sched_setaffinity(0, sizeof(cpu_set_t), &eff_mask) == 0) {
            libre::t_big_core_affine = false;
            return 1;
        }
        return 0;
    }

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    int bound = 0;

    char self_comm[64] = {0};
    int self_fd = open("/proc/thread-self/comm", O_RDONLY);
    if (self_fd == -1) {
        char self_path[128];
        snprintf(self_path, sizeof(self_path), "/proc/self/task/%d/comm",
                 static_cast<int>(libre::get_current_tid()));
        self_fd = open(self_path, O_RDONLY);
    }
    if (self_fd != -1) {
        ssize_t n = read(self_fd, self_comm, sizeof(self_comm) - 1);
        close(self_fd);
        if (n > 0) self_comm[n] = '\0';
    }
    int self_tier = libre::classify_worker_thread_tier(self_comm, mods);
    const cpu_set_t& chosen_self =
        (self_tier == LIBRE_THREAD_TIER_EFF && eff_count > 0)
            ? eff_mask
            : ((libre::is_render_thread_name(self_comm) && render_count > 0) ? render_mask : perf_mask);
    if (sched_setaffinity(0, sizeof(cpu_set_t), &chosen_self) == 0) {
        libre::t_big_core_affine = (&chosen_self != &eff_mask);
        ++bound;
    }

    DIR* dir = opendir("/proc/self/task");
    if (!dir) return bound;

    pid_t self_tid = static_cast<pid_t>(syscall(SYS_gettid));
    struct dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        pid_t tid = 0;
        if (!libre::is_numeric_tid(entry->d_name, &tid)) continue;
        if (tid == self_tid) continue;

        char comm_path[128];
        snprintf(comm_path, sizeof(comm_path), "/proc/self/task/%d/comm", static_cast<int>(tid));
        int fd = open(comm_path, O_RDONLY);
        if (fd == -1) continue;

        char comm[64];
        ssize_t n = read(fd, comm, sizeof(comm) - 1);
        close(fd);
        if (n <= 0) continue;

        comm[n] = '\0';
        while (n > 0 && (comm[n - 1] == '\n' || comm[n - 1] == '\r')) {
            comm[--n] = '\0';
        }

        int tier = libre::classify_worker_thread_tier(comm, mods);
        if (tier == LIBRE_THREAD_TIER_PERF && perf_count > 0) {
            const cpu_set_t& target_mask =
                (libre::is_render_thread_name(comm) && render_count > 0) ? render_mask : perf_mask;
            if (sched_setaffinity(tid, sizeof(cpu_set_t), &target_mask) == 0) ++bound;
        } else if (tier == LIBRE_THREAD_TIER_EFF && eff_count > 0) {
            if (sched_setaffinity(tid, sizeof(cpu_set_t), &eff_mask) == 0) ++bound;
        }
    }

    closedir(dir);
    return bound;
}

LIBRE_EXPORT int libre_pin_worker_threads(void) {
    return libre_bind_worker_threads(LIBRE_THREAD_TIER_AUTO);
}

LIBRE_EXPORT void libre_advise_offheap_buffer(void* ptr, size_t size, int is_hot) {
    uintptr_t aligned_start = 0;
    size_t aligned_len = 0;
    if (!libre::align_range(ptr, size, &aligned_start, &aligned_len)) return;

    void* addr = reinterpret_cast<void*>(aligned_start);
    if (is_hot) {
        if (aligned_len >= (64u * 1024u)) {
            (void)madvise(addr, aligned_len, MADV_HUGEPAGE);
        }
        (void)madvise(addr, aligned_len, MADV_WILLNEED);
    } else {
        if (madvise(addr, aligned_len, MADV_COLD) != 0) {
            (void)madvise(addr, aligned_len, MADV_NORMAL);
        }
    }
}

LIBRE_EXPORT void libre_evict_offheap_buffer(void* ptr, size_t size) {
    uintptr_t aligned_start = 0;
    size_t aligned_len = 0;
    if (!libre::align_range(ptr, size, &aligned_start, &aligned_len)) return;
    (void)madvise(reinterpret_cast<void*>(aligned_start), aligned_len, MADV_DONTNEED);
}

LIBRE_EXPORT void* libre_alloc_aligned_buffer(size_t size) {
    if (size == 0) return nullptr;
    size_t page_size = libre::get_system_page_size();
    if (size > SIZE_MAX - (page_size - 1)) return nullptr;
    size_t aligned_size = (size + page_size - 1) & ~(page_size - 1);

    void* ptr = mmap(nullptr, aligned_size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ptr == MAP_FAILED) return nullptr;

    uint32_t mods = __atomic_load_n(&active_perf_mods, __ATOMIC_ACQUIRE);
    if (mods & (MOD_FERRITECORE | MOD_MODERNFIX | MOD_VOXY)) {
        libre_advise_offheap_buffer(ptr, aligned_size, 1);
    }
    return ptr;
}

LIBRE_EXPORT void libre_free_aligned_buffer(void* ptr, size_t size) {
    if (!ptr || size == 0) return;
    size_t page_size = libre::get_system_page_size();
    if (size > SIZE_MAX - (page_size - 1)) return;
    size_t aligned_size = (size + page_size - 1) & ~(page_size - 1);
    (void)madvise(ptr, aligned_size, MADV_DONTNEED);
    munmap(ptr, aligned_size);
}

LIBRE_EXPORT int libre_tune_socket_fd(int sockfd) {
    if (sockfd < 0) return 0;

    int domain = 0;
    socklen_t dlen = sizeof(domain);
    if (getsockopt(sockfd, SOL_SOCKET, SO_DOMAIN, &domain, &dlen) != 0) {
        return 0;
    }
    if (domain != AF_INET && domain != AF_INET6) {
        return 0;
    }

    int sock_type = 0;
    socklen_t tlen = sizeof(sock_type);
    if (getsockopt(sockfd, SOL_SOCKET, SO_TYPE, &sock_type, &tlen) != 0) {
        return 0;
    }

    constexpr int kTargetBuf = 1048576;
    int cur_snd = 0;
    socklen_t slen = sizeof(cur_snd);
    if (getsockopt(sockfd, SOL_SOCKET, SO_SNDBUF, &cur_snd, &slen) == 0 && cur_snd < kTargetBuf) {
        int val = kTargetBuf;
        (void)setsockopt(sockfd, SOL_SOCKET, SO_SNDBUF, &val, sizeof(val));
    }

    int cur_rcv = 0;
    socklen_t rlen = sizeof(cur_rcv);
    if (getsockopt(sockfd, SOL_SOCKET, SO_RCVBUF, &cur_rcv, &rlen) == 0 && cur_rcv < kTargetBuf) {
        int val = kTargetBuf;
        (void)setsockopt(sockfd, SOL_SOCKET, SO_RCVBUF, &val, sizeof(val));
    }

    if (sock_type == SOCK_STREAM) {
        int nodelay = 1;
        (void)setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    }
    return 1;
}

LIBRE_EXPORT int libre_tune_active_sockets(void) {
    DIR* dir = opendir("/proc/self/fd");
    if (!dir) return 0;

    int tuned = 0;
    struct dirent* entry = nullptr;
    while ((entry = readdir(dir)) != nullptr) {
        if (entry->d_name[0] == '.') continue;
        char* endptr = nullptr;
        long fd_val = strtol(entry->d_name, &endptr, 10);
        if (!endptr || *endptr != '\0' || fd_val < 0 || fd_val > INT_MAX) continue;

        char fd_path[128];
        char link_target[128];
        snprintf(fd_path, sizeof(fd_path), "/proc/self/fd/%ld", fd_val);
        ssize_t len = readlink(fd_path, link_target, sizeof(link_target) - 1);
        if (len <= 0) continue;
        link_target[len] = '\0';
        if (strncmp(link_target, "socket:[", 8) == 0) {
            tuned += libre_tune_socket_fd(static_cast<int>(fd_val));
        }
    }

    closedir(dir);
    return tuned;
}

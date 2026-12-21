#pragma once

#include "libremobile.h"
#include <android/log.h>
#include <stddef.h>
#include <stdint.h>

#define LIBRE_TAG "LibreMobile"
#define LIBRE_MOBILE_VERSION_STR "4.30"

#define LOGI(fmt, ...) __android_log_print(ANDROID_LOG_INFO, LIBRE_TAG, "[LibreMobile] " fmt, ##__VA_ARGS__)
#define LOGW(fmt, ...) __android_log_print(ANDROID_LOG_WARN, LIBRE_TAG, "[LibreMobile] " fmt, ##__VA_ARGS__)
#define LOGE(fmt, ...) __android_log_print(ANDROID_LOG_ERROR, LIBRE_TAG, "[LibreMobile] ERROR: " fmt, ##__VA_ARGS__)

#define LIBRE_EXPORT extern "C" __attribute__((visibility("default")))

namespace libre {

bool detect_is_flagship_adreno();
bool detect_is_adreno_7xx_8xx();
bool is_native_vulkan_api_env();
bool is_multidraw_disabled_env();
void log_user_settings_once(bool force_log);

bool ensure_perf_mods_scanned_before_init();
bool check_and_log_mod_conflict();
bool check_and_log_vulkan_iris_conflict();

void* acquire_mojoexec_egl_handle();
void* acquire_mojoexec_vulkan_handle();

void apply_fd_and_memory_optimizations();
void apply_ferritecore_memory_tuning();
void apply_modernfix_memory_tuning();
void apply_lithium_thread_tuning();
void apply_c2me_and_culling_affinity();
void apply_e4mc_tuning();
void make_big_core_affine();
void report_adpf_swap_internal();
void stop_background_affinity_worker();
size_t get_system_page_size();

void configure_sodium_gl_backend(int isAdreno, int isMali, int isXclipse);
void init_gl_subsystem_if_needed();
void invalidate_vk_bypass_cache();

int prepare_vulkanmod_fastpath(int isAdreno, int isMali, int isXclipse, bool explicit_vulkanmod);
uint32_t probe_vulkan_api_version_internal();
void unset_gl_translation_env_for_vulkanmod();

} // namespace libre

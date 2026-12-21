#pragma once

#include <jni.h>
#include <stddef.h>
#include <stdint.h>
#include "libremobile_caps.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LIBRE_MOD_NONE        0u
#define MOD_VULKANMOD         (1u << 0)
#define MOD_SODIUM            (1u << 1)
#define MOD_LITHIUM           (1u << 2)
#define MOD_FERRITECORE       (1u << 3)
#define MOD_IMMEDIATELYFAST   (1u << 4)
#define MOD_IRIS              (1u << 5)
#define MOD_C2ME              (1u << 6)
#define MOD_ENTITYCULLING     (1u << 7)
#define MOD_MODERNFIX         (1u << 8)
#define MOD_FLASHBACK         (1u << 9)
#define MOD_VOXY              (1u << 10)
#define MOD_DISTANTHORIZONS   MOD_VOXY
#define MOD_SKINLAYERS3D      (1u << 11)
#define MOD_E4MC              (1u << 12)

#define LIBRE_THREAD_TIER_AUTO 0
#define LIBRE_THREAD_TIER_PERF 1
#define LIBRE_THREAD_TIER_EFF  2

extern uint32_t active_perf_mods;

const char* libre_get_version(void);

uint32_t libre_scan_perf_mods(const char* mods_or_profile_dir);
uint32_t libre_get_active_perf_mods(void);
int libre_has_mod_conflict(void);

const unsigned char* libre_glGetString(unsigned int name);
const unsigned char* glGetString(unsigned int name);
const unsigned char* libre_glGetStringi(unsigned int name, int index);
const unsigned char* glGetStringi(unsigned int name, int index);
void libre_glGetIntegerv(unsigned int pname, int* params);
void glGetIntegerv(unsigned int pname, int* params);
void libre_glEnable(unsigned int cap);
void glEnable(unsigned int cap);
void libre_glDisable(unsigned int cap);
void glDisable(unsigned int cap);
void libre_glTexImage1D(unsigned int target, int level, int internalformat, int width, int border, unsigned int format, unsigned int type, const void* pixels);
void glTexImage1D(unsigned int target, int level, int internalformat, int width, int border, unsigned int format, unsigned int type, const void* pixels);
void libre_glTexImage2D(unsigned int target, int level, int internalformat, int width, int height, int border, unsigned int format, unsigned int type, const void* pixels);
void glTexImage2D(unsigned int target, int level, int internalformat, int width, int height, int border, unsigned int format, unsigned int type, const void* pixels);
void libre_glTexImage3D(unsigned int target, int level, int internalformat, int width, int height, int depth, int border, unsigned int format, unsigned int type, const void* pixels);
void glTexImage3D(unsigned int target, int level, int internalformat, int width, int height, int depth, int border, unsigned int format, unsigned int type, const void* pixels);
void libre_glGetTexLevelParameteriv(unsigned int target, int level, unsigned int pname, int* params);
void glGetTexLevelParameteriv(unsigned int target, int level, unsigned int pname, int* params);
void libre_glGetTexLevelParameterfv(unsigned int target, int level, unsigned int pname, float* params);
void glGetTexLevelParameterfv(unsigned int target, int level, unsigned int pname, float* params);
void libre_glBindFramebuffer(unsigned int target, unsigned int framebuffer);
void glBindFramebuffer(unsigned int target, unsigned int framebuffer);
void libre_glDeleteFramebuffers(int n, const unsigned int* framebuffers);
void glDeleteFramebuffers(int n, const unsigned int* framebuffers);
void libre_glPopAttrib(void);
void glPopAttrib(void);
void libre_glShaderSource(unsigned int shader, int count, const char* const* string, const int* length);
void glShaderSource(unsigned int shader, int count, const char* const* string, const int* length);
void libre_start_shader_cache_prewarm(void);

void* libre_eglGetProcAddress(const char* procname);
void* glXGetProcAddress(const unsigned char* procname);
void* glXGetProcAddressARB(const unsigned char* procname);
void libre_adpf_report_swap(void);
void libre_trim_memory(int level);
void libre_setup_mod_compat(void);
int libre_setup_vulkanmod(int isAdreno, int isMali, int isXclipse);

void* libre_acquire_vulkan_driver(const char* custom_driver_path);
void* libre_vkGetInstanceProcAddr(void* instance, const char* pName);
void* libre_vkGetDeviceProcAddr(void* device, const char* pName);
int libre_vulkan_init_and_attach_window(void* native_window, int isAdreno, int isMali, int isXclipse);
uint32_t libre_get_negotiated_vulkan_version(void);
int libre_get_preferred_vk_present_mode(void);
void libre_vulkan_shutdown(void);

int libre_pin_worker_threads(void);
int libre_bind_worker_threads(int target_tier);
void* libre_alloc_aligned_buffer(size_t size);
void libre_free_aligned_buffer(void* ptr, size_t size);
void libre_advise_offheap_buffer(void* ptr, size_t size, int is_hot);
void libre_evict_offheap_buffer(void* ptr, size_t size);
int libre_tune_socket_fd(int sockfd);
int libre_tune_active_sockets(void);

JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeIsFlagshipAdreno(
        JNIEnv *env,
        jclass clazz);

JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupSnapdragon(
        JNIEnv *env,
        jclass clazz);

JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupMobile(
        JNIEnv *env,
        jclass clazz,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse);

JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupVulkanMod(
        JNIEnv *env,
        jclass clazz,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse);

JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeTrimMemory(
        JNIEnv *env,
        jclass clazz,
        jint level);

JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeScanPerfMods(
        JNIEnv *env,
        jclass clazz,
        jstring modsOrProfileDir);

JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeGetActivePerfMods(
        JNIEnv *env,
        jclass clazz);

JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetupVulkanSurface(
        JNIEnv *env,
        jclass clazz,
        jobject surface,
        jboolean isAdreno,
        jboolean isMali,
        jboolean isXclipse);

JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativePinWorkerThreads(
        JNIEnv *env,
        jclass clazz);

JNIEXPORT jint JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeBindWorkerThreads(
        JNIEnv *env,
        jclass clazz);

JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeAdviseOffheapBuffer(
        JNIEnv *env,
        jclass clazz,
        jobject directBuffer,
        jboolean isHot);

JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeEvictOffheapBuffer(
        JNIEnv *env,
        jclass clazz,
        jobject directBuffer);

JNIEXPORT jboolean JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeTuneSocket(
        JNIEnv *env,
        jclass clazz,
        jint sockfd);

JNIEXPORT void JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeSetCapabilityMask(
        JNIEnv *env,
        jclass clazz,
        jlong mask);

JNIEXPORT jlong JNICALL
Java_git_artdeell_mojo_game_renderer_impl_LibreMobileRenderSpec_nativeGetActiveCapabilities(
        JNIEnv *env,
        jclass clazz);

#ifdef __cplusplus
}
#endif

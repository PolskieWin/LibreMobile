#pragma once
#include <jni.h>

#ifdef __cplusplus
extern "C" {
#endif

const char* libre_get_version(void);

const unsigned char* libre_glGetString(unsigned int name);
const unsigned char* glGetString(unsigned int name);
const unsigned char* libre_glGetStringi(unsigned int name, int index);
const unsigned char* glGetStringi(unsigned int name, int index);
void libre_glGetIntegerv(unsigned int pname, int* params);
void glGetIntegerv(unsigned int pname, int* params);

void* libre_eglGetProcAddress(const char* procname);
void libre_adpf_report_swap(void);
void libre_trim_memory(int level);
void libre_setup_mod_compat(void);
int libre_setup_vulkanmod(int isAdreno, int isMali, int isXclipse);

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

#ifdef __cplusplus
}
#endif

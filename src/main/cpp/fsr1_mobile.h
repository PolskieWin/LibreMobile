#pragma once

#include <stdint.h>

namespace libre {

using Fsr1ResolveProc = void* (*)(const char* name);

struct Fsr1Config {
    bool enabled;
    float sharpness;
    int scale_percent;
};

/**
 * Reads LIBREMOBILE_FSR1, LIBREMOBILE_FSR1_SHARPNESS (clamped [0.0, 1.0], default 0.25),
 * and LIBREMOBILE_SCALE_PERCENT (default 100). Auto-disables when scale_percent >= 95.
 */
Fsr1Config fsr1_read_config_from_env();

/**
 * Runs a mobile-tuned FP16 (mediump) FSR 1 EASU + RCAS fragment shader pass on the
 * currently bound default framebuffer immediately before eglSwapBuffers.
 *
 * Safe no-op when disabled, when scale_percent >= 95, when bound draw FBO != 0,
 * or if shader compile/link fails (permanently falls back to standard swap/bilinear
 * scaling without crashing).
 *
 * @param surface_w Optional live EGL surface width (<= 0 falls back to GL_VIEWPORT).
 * @param surface_h Optional live EGL surface height (<= 0 falls back to GL_VIEWPORT).
 * @param gl_epoch  Current EGL context generation epoch; drops stale handles on change.
 * @param current_ctx Optional current EGLContext handle; drops stale handles on change.
 * @param is_desktop_gl True if active backend is desktop GL (tries #version 330 core first).
 * @param resolve_proc Function resolver returning real driver GL entrypoints.
 */
void fsr1_run_before_swap(int surface_w,
                          int surface_h,
                          uint32_t gl_epoch,
                          void* current_ctx,
                          bool is_desktop_gl,
                          Fsr1ResolveProc resolve_proc);

/**
 * Drops cached GL object IDs without issuing GL calls (used on EGL context switch/unload).
 */
void fsr1_reset_state();

} // namespace libre

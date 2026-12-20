#ifndef LIBREMOBILE_CAPS_H
#define LIBREMOBILE_CAPS_H

#include <stdint.h>

/* Layer 1 pure graphics capability flags (no mod-name checks inside native hooks) */
#define CAP_EXT_COMPUTE_EMULATION           (1ULL << 0)
#define CAP_FBO_BLIT_MULTISAMPLE_FALLBACK   (1ULL << 1)
#define CAP_IMMEDIATE_MODE_LINE_SMOOTH      (1ULL << 2)
#define CAP_POLYGON_OFFSET_FIX              (1ULL << 3)
#define CAP_FORCE_CORE_PROFILE_330          (1ULL << 4)
#define CAP_IGNORE_UNSUPPORTED_DSA          (1ULL << 5)
#define CAP_AUTO_GLSL_PRECISION             (1ULL << 6)

#ifdef __cplusplus
extern "C" {
#endif

void LibreMobile_SetCapabilityMask(uint64_t mask);
uint64_t LibreMobile_GetActiveCapabilities(void);
uint64_t LibreMobile_InitCapabilitiesFromEnv(void);

#ifdef __cplusplus
}
#endif

#endif /* LIBREMOBILE_CAPS_H */

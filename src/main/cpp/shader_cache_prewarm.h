#pragma once

namespace libre {

/* Spawn a single detached low-priority pthread (nice 10) that warms the Mesa
 * single-file shader cache into the OS page cache without blocking rendering. */
void start_shader_cache_prewarm();

/* Signal the pre-warm thread to exit cleanly on library unload/shutdown. */
void stop_shader_cache_prewarm();

} // namespace libre

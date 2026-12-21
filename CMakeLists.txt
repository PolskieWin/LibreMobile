cmake_minimum_required(VERSION 3.22.1)

project(LibreMobile LANGUAGES C CXX)

add_library(remobile SHARED
    src/main/cpp/libremobile.cpp
    src/main/cpp/mod_inspector.cpp
    src/main/cpp/vulkan_fastpath.cpp
    src/main/cpp/sodium_gl_bridge.cpp
    src/main/cpp/perf_memory_tuning.cpp
    src/main/cpp/fsr1_mobile.cpp
    src/main/cpp/glsl_patcher.cpp
    src/main/cpp/shader_cache_prewarm.cpp
)

set_target_properties(remobile PROPERTIES
    OUTPUT_NAME "remobile"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

target_include_directories(remobile PRIVATE
    src/main/cpp
)

target_compile_definitions(remobile PRIVATE
    VK_NO_PROTOTYPES
)

target_compile_options(remobile PRIVATE
    -Wall
    -Wextra
    -Oz
    -flto
    -ffunction-sections
    -fdata-sections
    -fvisibility=hidden
    -fvisibility-inlines-hidden
    -fno-rtti
    -fno-exceptions
)

target_link_options(remobile PRIVATE
    -flto
    -Wl,--gc-sections
    -Wl,--strip-all
    -Wl,--no-undefined
    -Wl,-z,max-page-size=16384
    -Wl,-soname,libremobile.so
)

target_link_libraries(remobile PRIVATE
    log
    dl
    z
)

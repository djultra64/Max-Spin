# NV2A GPU Emulation Library
# Extracted from xemu (https://github.com/xemu-project/xemu)
#
# Register handlers: PMC, PBUS, PTIMER, PFB, PCRTC, PRAMDAC, PFIFO, PGRAPH
# MMIO interception via VEH (Vectored Exception Handling)
# Push buffer parsing and command dispatch

add_library(xbox_nv2a STATIC
    nv2a_core.c
    nv2a_pgraph_d3d11.c
    texture_pack.c
    nv2a_mmio_hook.c
    nv2a_pb_test.c
)

# The SDK menu replay utility needs captured commands for a different title.
# Max Spin uses live command streams, and ships only empty placeholders.
option(XBOXRECOMP_MENU_REPLAY_FIXTURE "Build the SDK captured-menu utility" OFF)
if(XBOXRECOMP_MENU_REPLAY_FIXTURE)
    target_sources(xbox_nv2a PRIVATE nv2a_pb_replay.c)
endif()

target_include_directories(xbox_nv2a PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# The translator's Vulkan-only texture admission must use the selected backend,
# rather than an option that could still have fallen back to OpenGL. djultra64.
get_target_property(NV2A_D3D_BACKEND_DEFINITIONS xbox_d3d8 INTERFACE_COMPILE_DEFINITIONS)
if("XBOXRECOMP_HAVE_VULKAN=1" IN_LIST NV2A_D3D_BACKEND_DEFINITIONS)
    target_compile_definitions(xbox_nv2a PRIVATE XBOXRECOMP_HAVE_VULKAN=1)
endif()

if(MSVC)
    target_compile_options(xbox_nv2a PRIVATE
        /W3
        /wd4244
        /wd4146
        /wd4267
    )
    target_compile_definitions(xbox_nv2a PRIVATE
        _CRT_SECURE_NO_WARNINGS
    )
else()
    target_compile_options(xbox_nv2a PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)
endif()

target_link_libraries(xbox_nv2a PRIVATE platform)
if(WIN32)
    target_link_libraries(xbox_nv2a PRIVATE kernel32 windowscodecs ole32 bcrypt shell32)
endif()

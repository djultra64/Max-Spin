# Xbox D3D8 Compatibility Layer
#   _WIN32 -> backed by Direct3D 11 (d3d8_*.c, d3d8_combiners.c, d3d8_vsh.c)
#   POSIX  -> backed by OpenGL 3.3 core via SDL2 + libepoxy (d3d8_gl.c)

if(WIN32)
    add_library(xbox_d3d8 STATIC
        d3d8_device.c
        d3d8_formats.c
        d3d8_gamma.c
        d3d8_present.c
        d3d8_readback.c
        d3d8_resources.c
        d3d8_shaders.c
        d3d8_states.c
        d3d8_combiners.c
        d3d8_vsh.c
        d3d8_extvs.c
    )
    target_link_libraries(xbox_d3d8 PUBLIC platform d3d11 dxgi dxguid d3dcompiler)

    # Offline smoke test for the pure format layer (no D3D11 device needed).
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../tests/d3d8_smoke
                     ${CMAKE_CURRENT_BINARY_DIR}/d3d8_smoke)
else()
    # Off Windows the device is Vulkan (MoltenVK on macOS) when the Vulkan
    # loader and shaderc are installed, and the older OpenGL one otherwise.
    # Only the Vulkan device draws what the push-buffer executor asks for.
    find_package(Vulkan QUIET)
    find_package(PkgConfig QUIET)
    # shaderc: found without pkg-config first, so a prefix that ships only the
    # library and its header (a bundled runtime, a machine with no package
    # manager) is enough. pkg-config remains the fallback.
    find_library(SHADERC_LIBRARY NAMES shaderc_shared shaderc_shared.1 shaderc)
    find_path(SHADERC_INCLUDE_DIR shaderc/shaderc.h)
    if(SHADERC_LIBRARY AND SHADERC_INCLUDE_DIR)
        add_library(xbox_shaderc INTERFACE)
        target_link_libraries(xbox_shaderc INTERFACE "${SHADERC_LIBRARY}")
        target_include_directories(xbox_shaderc INTERFACE "${SHADERC_INCLUDE_DIR}")
        set(SHADERC_FOUND TRUE)
        set(SHADERC_VERSION "${SHADERC_LIBRARY}")
        set(XBOX_SHADERC_TARGET xbox_shaderc)
    elseif(PKG_CONFIG_FOUND)
        pkg_check_modules(SHADERC QUIET IMPORTED_TARGET shaderc)
        set(XBOX_SHADERC_TARGET PkgConfig::SHADERC)
    endif()
    option(XBOXRECOMP_VULKAN "Build the Vulkan Direct3D 8 device" ON)
    if(XBOXRECOMP_VULKAN AND Vulkan_FOUND AND SHADERC_FOUND)
        add_library(xbox_d3d8 STATIC
            d3d8_vk.c
            sprite_xbr_vk.c
            d3d8_vk_cache.c
            visual_frame_packet.c
            visual_vk_snapshot.c
            pb_visual_packet.c
            pb_visual_packet_backend.c
            visual_scene_journal.c
            visual_scene_journal_backend.c
            visual_scene_recorder.c
            visual_scene_replay.c
            visual_scene_present.c
            d3d8_formats.c
            d3d8_combiners.c
        )
        target_link_libraries(xbox_d3d8 PUBLIC platform Vulkan::Vulkan ${XBOX_SHADERC_TARGET} pthread)
        target_compile_definitions(xbox_d3d8 PUBLIC XBOXRECOMP_HAVE_VULKAN=1)
        target_compile_definitions(xbox_kernel PRIVATE XBOXRECOMP_VISUAL_EXPORT=1)
        target_include_directories(xbox_d3d8 PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../kernel)
        target_include_directories(xbox_kernel PRIVATE ${CMAKE_CURRENT_LIST_DIR})
        message(STATUS "xbox_d3d8: Vulkan device (shaderc ${SHADERC_VERSION})")
    elseif(XBOXRECOMP_SDL3)
        message(FATAL_ERROR "XBOXRECOMP_SDL3 off Windows needs the Vulkan device "
                            "(the Vulkan loader and shaderc); the OpenGL one is built on SDL2.")
    else()
        add_library(xbox_d3d8 STATIC
            d3d8_gl.c
            d3d8_formats.c
            d3d8_nv2a_pending.c
        )
        find_package(SDL2 REQUIRED)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(EPOXY REQUIRED epoxy)
        target_include_directories(xbox_d3d8 PRIVATE ${EPOXY_INCLUDE_DIRS})
        target_link_libraries(xbox_d3d8 PUBLIC platform SDL2::SDL2 ${EPOXY_LINK_LIBRARIES})
        message(STATUS "xbox_d3d8: OpenGL device (Vulkan or shaderc not found)")
    endif()
endif()
target_include_directories(xbox_d3d8 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Build the PC shaders once, with the same flags and compiler as runtime
# programs. Cross builds without a runnable host tool keep the source path.
if(XBOXRECOMP_VULKAN AND Vulkan_FOUND AND SHADERC_FOUND AND XBOX_SHADERC_TARGET)
    # Hash the translator, not an installation path or private game data.
    # A change to vertex emission must invalidate raw-program cache keys.
    set(vertex_sources ../kernel/nv2a_vsh_cpu.c d3d8_fog.h pc_shader_compile.h pc_vertex_cache.h)
    set(vertex_abi "")
    foreach(source IN LISTS vertex_sources)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${source}" digest)
        string(APPEND vertex_abi "${digest}")
    endforeach()
    string(SHA256 vertex_abi "${vertex_abi}")
    # Each frontend owns its SPIR-V entries. Match programs may change
    # without invalidating the compatibility compiler's keys.
    set(match_abi "${vertex_abi}")
    foreach(source IN ITEMS ../kernel/pc_match_vertex.inc ../kernel/pc_vertex_transform.h pc_shader_text.h)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${source}")
        file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/${source}" digest)
        string(APPEND match_abi "${digest}")
    endforeach()
    string(SHA256 match_abi "${match_abi}")
    add_executable(maxspin_prepare_shaders pc_prepare_shaders.c d3d8_vk_cache.c
        ../kernel/nv2a_vsh_cpu.c ../kernel/nv2a_vsh_interp.c)
    if(NOT WIN32)
        target_link_libraries(maxspin_prepare_shaders PRIVATE m)
    endif()
    target_link_libraries(maxspin_prepare_shaders PRIVATE ${XBOX_SHADERC_TARGET})
    target_compile_definitions(maxspin_prepare_shaders PRIVATE MAXSPIN_OFFLINE_SHADERS=1 MAXSPIN_STATIC_SPIRV=1)
    foreach(target IN ITEMS maxspin_prepare_shaders xbox_d3d8)
        target_compile_definitions(${target} PRIVATE MAXSPIN_VERTEX_CACHE_ABI="${vertex_abi}"
            MAXSPIN_MATCH_CACHE_ABI="${match_abi}")
    endforeach()
    option(MAXSPIN_PRECOMPILE_SHADERS "Bake fixed Vulkan shaders during a native build" ON)
    if(MAXSPIN_PRECOMPILE_SHADERS AND NOT CMAKE_CROSSCOMPILING)
        add_executable(maxspin_shader_pack pc_shader_pack.c)
        target_link_libraries(maxspin_shader_pack PRIVATE ${XBOX_SHADERC_TARGET})
        set(pc_spirv "${CMAKE_CURRENT_BINARY_DIR}/pc_static_spirv.h")
        add_custom_command(OUTPUT "${pc_spirv}"
            COMMAND maxspin_shader_pack "${pc_spirv}.new"
            COMMAND "${CMAKE_COMMAND}" -E rename "${pc_spirv}.new" "${pc_spirv}"
            DEPENDS maxspin_shader_pack pc_fixed_shaders.h pc_material_shaders.h
                    pc_shader_compile.h sprite_xbr_source.h
            VERBATIM)
        target_sources(xbox_d3d8 PRIVATE "${pc_spirv}")
        target_include_directories(xbox_d3d8 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_compile_definitions(xbox_d3d8 PRIVATE MAXSPIN_STATIC_SPIRV=1)
    endif()
endif()

if(MSVC)
    target_compile_options(xbox_d3d8 PRIVATE /W4 /O2)
else()
    target_compile_options(xbox_d3d8 PRIVATE -Wall -Wextra -Wno-unused-parameter -O2)
endif()

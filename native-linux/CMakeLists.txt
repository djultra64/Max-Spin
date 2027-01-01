cmake_minimum_required(VERSION 3.25)
project(MaxSpin LANGUAGES C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/version.cmake")
# A newer build machine can link against the oldest supported host's libm.
# Its SONAME remains libm.so.6; no extra library is shipped or loaded at runtime.
set(TOPSPIN_MATH_LIBRARY m CACHE STRING "Math library matching the supported host ABI")
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(TOPSPIN_SDK_DEFAULT "${ROOT}/vendor/xboxrecomp")
set(TOPSPIN_SDK_ROOT "${TOPSPIN_SDK_DEFAULT}" CACHE PATH "Current C runtime SDK")
set(SDK "${TOPSPIN_SDK_ROOT}")
if(NOT WIN32)
    set(SDL3_DIR "${CMAKE_CURRENT_SOURCE_DIR}/cmake/sdl3-host" CACHE PATH "Host SDL3")
endif()
set(XBOXRECOMP_SDL3 ON CACHE BOOL "" FORCE)
set(XBOXRECOMP_VULKAN ON CACHE BOOL "" FORCE)
add_subdirectory(${SDK} runtime)
if(TARGET maxspin_prepare_shaders)
    set_target_properties(maxspin_prepare_shaders PROPERTIES
        OUTPUT_NAME MaxSpin-ShaderPrep RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
endif()
if(TARGET maxspin_shader_pack)
    add_executable(topspin_static_shaders_test EXCLUDE_FROM_ALL tests/static_shaders.c)
    get_target_property(spirv_dir maxspin_shader_pack BINARY_DIR)
    target_include_directories(topspin_static_shaders_test PRIVATE "${spirv_dir}")
    target_link_libraries(topspin_static_shaders_test PRIVATE xbox_d3d8)
    add_dependencies(topspin_static_shaders_test xbox_d3d8)
endif()
if(NOT Vulkan_FOUND OR NOT SHADERC_FOUND)
    # The SDK discovers these in a subdirectory; require the actual Vulkan target.
    get_target_property(BACKEND_DEFS xbox_d3d8 INTERFACE_COMPILE_DEFINITIONS)
    if(NOT "XBOXRECOMP_HAVE_VULKAN=1" IN_LIST BACKEND_DEFS)
        message(FATAL_ERROR "This probe requires the Vulkan backend")
    endif()
endif()
find_package(SDL3 REQUIRED CONFIG)
find_package(Vulkan REQUIRED)

# The verified controller reader is in a separate translation unit from its
# three callers. Link the same PC implementation into all nine workers.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/input-readers.json" input_readers)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/original-images.json" original_images)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/rumble-writers.json" rumble_writers)
function(topspin_input_reader target worker digest)
    foreach(field IN ITEMS reader init reconnect update state)
        string(JSON ${field} GET "${input_readers}" "${worker}" "${field}")
    endforeach()
    target_sources(${target} PRIVATE src/menu_input_actions.c)
    target_compile_definitions(${target} PRIVATE
        TOPSPIN_NATIVE_INPUT=1 TOPSPIN_INPUT_SHA256="${digest}"
        TOPSPIN_INPUT_SYMBOL=sub_${reader} TOPSPIN_INPUT_WRAP=__wrap_sub_${reader}
        TOPSPIN_INPUT_REAL=__real_sub_${reader} TOPSPIN_INPUT_STATE=0x${state}u
        TOPSPIN_INPUT_INIT=0x${init}u TOPSPIN_INPUT_RECONNECT=0x${reconnect}u
        TOPSPIN_INPUT_UPDATE=0x${update}u)
    if(worker STREQUAL "menu")
        target_compile_definitions(${target} PRIVATE TOPSPIN_INPUT_MENU=1)
    endif()
    target_link_options(${target} PRIVATE "-Wl,--wrap=sub_${reader}")
endfunction()

function(topspin_rumble_writer target worker)
    foreach(field IN ITEMS writer stop update feedback)
        string(JSON ${field} GET "${rumble_writers}" "${worker}" "${field}")
    endforeach()
    target_sources(${target} PRIVATE src/rumble_host.c)
    target_compile_definitions(${target} PRIVATE
        TOPSPIN_RUMBLE_WRITER=sub_${writer}
        TOPSPIN_RUMBLE_WRAP=__wrap_sub_${writer}
        TOPSPIN_RUMBLE_REAL=__real_sub_${writer}
        TOPSPIN_RUMBLE_STOP=0x${stop}u TOPSPIN_RUMBLE_UPDATE=0x${update}u
        TOPSPIN_RUMBLE_FEEDBACK=0x${feedback}u)
    target_link_options(${target} PRIVATE "-Wl,--wrap=sub_${writer}")
endfunction()

# Verified native gamepad enumeration and port handles (TOPSPIN_NATIVE_PORTS).
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/config/port-adapters.json" port_adapters)
function(topspin_port_adapter target worker digest)
    foreach(field IN ITEMS type initialize initialize_return devices devices_return changes changes_return
            open open_init open_reconnect close capabilities set_error)
        string(JSON ${field} GET "${port_adapters}" "${worker}" "${field}")
    endforeach()
    target_sources(${target} PRIVATE src/port_host.c)
    target_compile_definitions(${target} PRIVATE
        TOPSPIN_NATIVE_PORTS_ADAPTER=1 TOPSPIN_PORTS_SHA256="${digest}"
        TOPSPIN_PORTS_INITIALIZE_RETURN=0x${initialize_return}u
        TOPSPIN_PORTS_TYPE=0x${type}u
        TOPSPIN_PORTS_DEVICES_RETURN=0x${devices_return}u
        TOPSPIN_PORTS_CHANGES_RETURN=0x${changes_return}u
        TOPSPIN_PORTS_OPEN_INIT=0x${open_init}u
        TOPSPIN_PORTS_OPEN_RECONNECT=0x${open_reconnect}u
        TOPSPIN_PORTS_SET_ERROR=sub_${set_error})
    foreach(entry IN ITEMS INITIALIZE=${initialize} DEVICES=${devices} CHANGES=${changes} OPEN=${open}
            CLOSE=${close} CAPS=${capabilities})
        string(REGEX MATCH "^([A-Z]+)=([0-9A-F]+)$" matched "${entry}")
        target_compile_definitions(${target} PRIVATE
            TOPSPIN_PORTS_WRAP_${CMAKE_MATCH_1}=__wrap_sub_${CMAKE_MATCH_2}
            TOPSPIN_PORTS_REAL_${CMAKE_MATCH_1}=__real_sub_${CMAKE_MATCH_2}
            TOPSPIN_PORTS_ORIGINAL_${CMAKE_MATCH_1}=sub_${CMAKE_MATCH_2})
        target_link_options(${target} PRIVATE "-Wl,--wrap=sub_${CMAKE_MATCH_2}")
    endforeach()
endfunction()

# Build each adapter with a fake reader and a synthetic "abc" digest. No
# title data is loaded. The SDL test also exercises the real host sampler.
set(input_test_digest "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
add_custom_target(topspin_input_readers_test)
string(JSON reader_count LENGTH "${input_readers}")
math(EXPR last_reader "${reader_count} - 1")
foreach(index RANGE 0 ${last_reader})
    string(JSON worker MEMBER "${input_readers}" ${index})
    set(test_target topspin_${worker}_input_actions_test)
    add_executable(${test_target} EXCLUDE_FROM_ALL tests/menu_input_actions.c)
    target_include_directories(${test_target} PRIVATE src "${SDK}/src")
    topspin_input_reader(${test_target} ${worker} "${input_test_digest}")
    target_link_libraries(${test_target} PRIVATE platform)
    add_dependencies(topspin_input_readers_test ${test_target})

    set(rumble_test topspin_${worker}_rumble_test)
    add_executable(${rumble_test} EXCLUDE_FROM_ALL tests/rumble_host.c tests/rumble_writer_stub.c)
    target_include_directories(${rumble_test} PRIVATE src "${SDK}/src")
    topspin_rumble_writer(${rumble_test} ${worker})
    target_link_libraries(${rumble_test} PRIVATE platform)
    if(worker STREQUAL "game" OR worker STREQUAL "training")
        target_sources(${rumble_test} PRIVATE src/${worker}_rumble_hooks.c)
        target_compile_definitions(${rumble_test} PRIVATE TOPSPIN_TEST_RUMBLE_${worker}=1)
    endif()
    add_dependencies(topspin_input_readers_test ${rumble_test})

    # The whole pad lifecycle: ports, reader and motor writer together.
    set(port_test topspin_${worker}_port_test)
    add_executable(${port_test} EXCLUDE_FROM_ALL tests/port_host.c tests/rumble_writer_stub.c)
    target_include_directories(${port_test} PRIVATE src "${SDK}/src")
    topspin_port_adapter(${port_test} ${worker} "${input_test_digest}")
    topspin_input_reader(${port_test} ${worker} "${input_test_digest}")
    topspin_rumble_writer(${port_test} ${worker})
    target_link_libraries(${port_test} PRIVATE platform)
    add_dependencies(topspin_input_readers_test ${port_test})
endforeach()
# On Windows controls.c shares the bounded reader used for graphics.ini.
set(TOPSPIN_TEST_CONTROLS_SOURCES src/controls.c src/controller_actions.c)
if(WIN32)
    list(APPEND TOPSPIN_TEST_CONTROLS_SOURCES src/graphics_settings.c
        "${ROOT}/windows/native/src/graphics_settings_windows.c")
endif()
# Opt in with a private USA Menu translation. This target only exercises the
# isolated reader, player-state and UI dispatch functions with synthetic RAM.
set(TOPSPIN_TEST_MENU_GENERATED "" CACHE PATH "Private Menu sources for the input activation test")
if(TOPSPIN_TEST_MENU_GENERATED)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    file(GLOB activation_inputs CONFIGURE_DEPENDS "${TOPSPIN_TEST_MENU_GENERATED}/recomp_[0-9]*.c")
    set(activation_unit "${CMAKE_CURRENT_BINARY_DIR}/test_menu_activation_subset.c")
    add_custom_command(OUTPUT "${activation_unit}"
        COMMAND "${Python3_EXECUTABLE}" -I -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/activation_subset.py"
                "${TOPSPIN_TEST_MENU_GENERATED}" "${activation_unit}"
        DEPENDS tests/activation_subset.py ${activation_inputs}
        VERBATIM)
    add_executable(topspin_menu_activation_test EXCLUDE_FROM_ALL tests/menu_activation.c
        ${TOPSPIN_TEST_CONTROLS_SOURCES} "${activation_unit}")
    target_include_directories(topspin_menu_activation_test PRIVATE src "${SDK}/src"
        "${TOPSPIN_TEST_MENU_GENERATED}")
    # Match the translation flags used by all nine title modules.
    target_compile_options(topspin_menu_activation_test PRIVATE
        -fno-strict-aliasing -fwrapv -ffp-contract=off)
    topspin_port_adapter(topspin_menu_activation_test menu "${input_test_digest}")
    topspin_input_reader(topspin_menu_activation_test menu "${input_test_digest}")
    target_link_options(topspin_menu_activation_test PRIVATE
        -Wl,--wrap=SDL_GetGamepads -Wl,--wrap=SDL_OpenGamepad)
    target_link_libraries(topspin_menu_activation_test PRIVATE xbox_input SDL3::SDL3 ${TOPSPIN_MATH_LIBRARY})
    add_dependencies(topspin_input_readers_test topspin_menu_activation_test)
endif()

add_executable(topspin_port_sdl_test EXCLUDE_FROM_ALL tests/port_sdl.c)
target_include_directories(topspin_port_sdl_test PRIVATE src "${SDK}/src")
topspin_port_adapter(topspin_port_sdl_test game "${input_test_digest}")
target_link_libraries(topspin_port_sdl_test PRIVATE xbox_input SDL3::SDL3)
add_dependencies(topspin_input_readers_test topspin_port_sdl_test)
add_executable(topspin_menu_input_sdl_test EXCLUDE_FROM_ALL tests/menu_input_sdl.c src/controller_actions.c)
target_include_directories(topspin_menu_input_sdl_test PRIVATE src "${SDK}/src")
topspin_input_reader(topspin_menu_input_sdl_test menu "${input_test_digest}")
target_link_libraries(topspin_menu_input_sdl_test PRIVATE xbox_input SDL3::SDL3)
add_dependencies(topspin_input_readers_test topspin_menu_input_sdl_test)
target_link_options(topspin_menu_input_sdl_test PRIVATE
    "-Wl,--wrap=SDL_OpenGamepad" "-Wl,--wrap=SDL_GetGamepads")
target_compile_definitions(topspin_menu_input_sdl_test PRIVATE TOPSPIN_PAD_OPEN_TEST=1)
# Host input focus, held buttons, prompt families and launcher hint (virtual pads).
add_executable(topspin_input_host_sdl_test EXCLUDE_FROM_ALL
    tests/input_host_sdl.c ${TOPSPIN_TEST_CONTROLS_SOURCES})
target_include_directories(topspin_input_host_sdl_test PRIVATE src "${SDK}/src")
target_link_libraries(topspin_input_host_sdl_test PRIVATE xbox_input SDL3::SDL3)
add_dependencies(topspin_input_readers_test topspin_input_host_sdl_test)

add_executable(topspin_rumble_sdl_test EXCLUDE_FROM_ALL
    tests/rumble_sdl.c tests/rumble_writer_stub.c src/host_shutdown.c)
target_include_directories(topspin_rumble_sdl_test PRIVATE src "${SDK}/src")
topspin_rumble_writer(topspin_rumble_sdl_test game)
target_link_libraries(topspin_rumble_sdl_test PRIVATE xbox_input SDL3::SDL3)
add_dependencies(topspin_input_readers_test topspin_rumble_sdl_test)

# Host-only audio and Vulkan checks can run without any generated title code.
add_executable(topspin_pcm_output_smoke EXCLUDE_FROM_ALL tests/pcm_output_smoke.c)
target_link_libraries(topspin_pcm_output_smoke PRIVATE xbox_apu)
add_executable(topspin_vulkan_smoke EXCLUDE_FROM_ALL tests/vulkan_smoke.c)
target_link_libraries(topspin_vulkan_smoke PRIVATE xbox_d3d8)
add_executable(topspin_dxt_decode_test EXCLUDE_FROM_ALL tests/dxt_decode.c)
target_include_directories(topspin_dxt_decode_test PRIVATE "${SDK}/src/d3d")
foreach(probe IN ITEMS vulkan_rt_regression vulkan_submission vulkan_replay_raster vulkan_pipeline)
    add_executable(topspin_${probe} EXCLUDE_FROM_ALL tests/${probe}.c)
    target_include_directories(topspin_${probe} PRIVATE
        "${SDK}/src" "${SDK}/src/d3d" "${SDK}/src/kernel")
    target_link_libraries(topspin_${probe} PRIVATE xbox_d3d8 ${TOPSPIN_MATH_LIBRARY})
endforeach()
target_compile_definitions(topspin_vulkan_replay_raster PRIVATE REPLAY_RASTER_WSI=1)
target_sources(topspin_vulkan_replay_raster PRIVATE src/frame_capture.c src/black_frame_watch.c)
target_link_libraries(topspin_vulkan_replay_raster PRIVATE SDL3::SDL3)
target_link_options(topspin_vulkan_replay_raster PRIVATE
    -Wl,--wrap=vkCreateFramebuffer -Wl,--wrap=vkCmdBlitImage
    -Wl,--wrap=vkCreateDevice
    -Wl,--wrap=vkGetPhysicalDeviceProperties
    -Wl,--wrap=vkQueueSubmit -Wl,--wrap=vkWaitForFences -Wl,--wrap=vkCreateSemaphore -Wl,--wrap=vkDestroySemaphore
    -Wl,--wrap=vkGetPhysicalDeviceSurfaceCapabilitiesKHR -Wl,--wrap=vkGetPhysicalDeviceSurfacePresentModesKHR
    -Wl,--wrap=vkCreateSwapchainKHR -Wl,--wrap=vkAcquireNextImageKHR -Wl,--wrap=vkQueuePresentKHR -Wl,--wrap=vkCmdClearColorImage)
target_sources(topspin_vulkan_submission PRIVATE "${SDK}/src/kernel/resource_provenance.c")
target_sources(topspin_vulkan_pipeline PRIVATE "${SDK}/src/kernel/resource_provenance.c")
target_link_options(topspin_vulkan_pipeline PRIVATE
    -Wl,--wrap=shaderc_compiler_initialize -Wl,--wrap=shaderc_compile_into_spv
    -Wl,--wrap=vkCreateShaderModule -Wl,--wrap=vkCreateGraphicsPipelines
    -Wl,--wrap=vkCmdBindPipeline -Wl,--wrap=vkDestroyPipeline
    -Wl,--wrap=vkQueueSubmit -Wl,--wrap=vkWaitForFences)
add_executable(topspin_vulkan_pc_draw EXCLUDE_FROM_ALL tests/vulkan_pc_draw.c
    "${SDK}/src/kernel/resource_provenance.c")
target_include_directories(topspin_vulkan_pc_draw PRIVATE "${SDK}/src" "${SDK}/src/kernel")
target_link_libraries(topspin_vulkan_pc_draw PRIVATE xbox_nv2a xbox_d3d8 SDL3::SDL3 ${TOPSPIN_MATH_LIBRARY})
target_link_options(topspin_vulkan_pc_draw PRIVATE "-Wl,--wrap=xbox_GetD3DDevice"
    "-Wl,--wrap=d3d8_combiners_generate_hlsl" "-Wl,--wrap=vkCreateGraphicsPipelines")
add_executable(topspin_vulkan_pc_commands EXCLUDE_FROM_ALL tests/vulkan_pc_commands.c src/match_scene.c
    tests/geometry_scan.c tests/texture_bindings.c
    "${SDK}/src/kernel/nv2a_vsh_interp.c"
    "${SDK}/src/kernel/nv2a_vsh_cpu.c" "${SDK}/src/kernel/nv2a_rhw_rebase.c"
    "${SDK}/src/kernel/resource_provenance.c")
target_include_directories(topspin_vulkan_pc_commands PRIVATE "${SDK}/src" "${SDK}/src/kernel")
target_compile_definitions(topspin_vulkan_pc_commands PRIVATE XBOXRECOMP_VISUAL_EXPORT=1)
target_link_libraries(topspin_vulkan_pc_commands PRIVATE xbox_nv2a xbox_d3d8 ${TOPSPIN_MATH_LIBRARY})
target_link_options(topspin_vulkan_pc_commands PRIVATE "-Wl,--wrap=d3d8_Nv2aProgramDraw"
    "-Wl,--wrap=nv2a_pb_exec_method"
    "-Wl,--wrap=nv2a_vsh_emit_hlsl" "-Wl,--wrap=nv2a_vsh_run_ready"
    "-Wl,--wrap=nv2a_vsh_program_hash" "-Wl,--wrap=nv2a_vsh_inputs_used"
    "-Wl,--wrap=pgraph_d3d11_method" "-Wl,--wrap=pc_match_vertex_run" "-Wl,--wrap=d3d8_combiners_generate_hlsl"
    "-Wl,--wrap=vkCmdCopyImage" "-Wl,--wrap=vkCmdBlitImage" "-Wl,--wrap=vkQueueSubmit"
    "-Wl,--wrap=pc_vk_draw_mesh" "-Wl,--wrap=vkCreateShaderModule"
    "-Wl,--wrap=vkCreateGraphicsPipelines")
add_executable(topspin_material_readback EXCLUDE_FROM_ALL tests/material_readback.c
    src/material_producer_capture.c src/material_coherence_bridge.c src/material_coherence.c)
target_include_directories(topspin_material_readback PRIVATE src "${SDK}/src/d3d" "${SDK}/src/kernel")
add_executable(topspin_material_preflight EXCLUDE_FROM_ALL tests/material_preflight.c
    src/material_save_operation.c src/material_save_session.c src/material_save_sources.c
    src/material_coherence_bridge.c src/material_coherence.c)
target_include_directories(topspin_material_preflight PRIVATE src "${SDK}/src/kernel"
    "${ROOT}/vendor/xboxrecomp/templates/runtime")
target_compile_options(topspin_material_preflight PRIVATE
    -fno-builtin-malloc -fno-builtin-calloc -fno-builtin-free)
target_link_options(topspin_material_preflight PRIVATE
    "-Wl,--wrap=malloc" "-Wl,--wrap=calloc" "-Wl,--wrap=free")
target_link_libraries(topspin_material_preflight PRIVATE ${TOPSPIN_MATH_LIBRARY})
add_executable(topspin_material_registry EXCLUDE_FROM_ALL tests/material_registry.c
    "${SDK}/src/kernel/resource_provenance.c")
target_include_directories(topspin_material_registry PRIVATE "${SDK}/src/kernel")
target_link_options(topspin_vulkan_submission PRIVATE
    "-Wl,--wrap=vkQueueSubmit" "-Wl,--wrap=vkWaitForFences"
    "-Wl,--wrap=vkDestroyImage" "-Wl,--wrap=vkResetCommandPool" "-Wl,--wrap=vkCmdPipelineBarrier"
    "-Wl,--wrap=vkDestroyBuffer" "-Wl,--wrap=vkMapMemory")
add_executable(topspin_frame_queue_test EXCLUDE_FROM_ALL tests/frame_queue.c src/pc_frame_queue.c)
target_include_directories(topspin_frame_queue_test PRIVATE src)
target_link_libraries(topspin_frame_queue_test PRIVATE pthread)
add_executable(topspin_display_tick_test EXCLUDE_FROM_ALL tests/display_tick.c src/pc_frame_queue.c)
target_include_directories(topspin_display_tick_test PRIVATE src "${SDK}/src")
target_compile_definitions(topspin_display_tick_test PRIVATE TOPSPIN_PC_COMMANDS
    TOPSPIN_DISPLAY_HANDLER=0x00110000u TOPSPIN_DISPLAY_ADDRESS=0x00100000u)
target_link_libraries(topspin_display_tick_test PRIVATE pthread)
add_executable(topspin_between_turns_test EXCLUDE_FROM_ALL tests/between_turns.c)
target_include_directories(topspin_between_turns_test PRIVATE "${SDK}/src")
add_executable(topspin_training_pan_test EXCLUDE_FROM_ALL tests/training_pan.c src/training_pan.c)
target_include_directories(topspin_training_pan_test PRIVATE src "${SDK}/src")
target_compile_definitions(topspin_training_pan_test PRIVATE TOPSPIN_PC_COMMANDS=1)
add_executable(topspin_replay_ball_test EXCLUDE_FROM_ALL tests/replay_ball.c src/scene_rate_adapter.c)
target_include_directories(topspin_replay_ball_test PRIVATE src "${SDK}/src")
target_compile_definitions(topspin_replay_ball_test PRIVATE TOPSPIN_PC_COMMANDS=1 TOPSPIN_SCENE_RATE=1)
add_executable(topspin_scene_result_test EXCLUDE_FROM_ALL tests/scene_result.c
    src/scene_rate_hooks.c src/scene_rate_adapter.c)
target_include_directories(topspin_scene_result_test PRIVATE src "${SDK}/src")
target_compile_definitions(topspin_scene_result_test PRIVATE TOPSPIN_PC_COMMANDS=1 TOPSPIN_SCENE_RATE=1)
if(NOT WIN32)
    target_link_libraries(topspin_between_turns_test PRIVATE m)
    target_link_libraries(topspin_replay_ball_test PRIVATE m)
    target_link_libraries(topspin_scene_result_test PRIVATE m)
endif()
add_executable(topspin_display_service_test EXCLUDE_FROM_ALL tests/display_service.c)
add_executable(topspin_command_wake_test EXCLUDE_FROM_ALL tests/command_wake.c)
target_include_directories(topspin_command_wake_test PRIVATE "${SDK}/src/kernel")
target_link_libraries(topspin_command_wake_test PRIVATE pthread)
if(WIN32)
    target_link_libraries(topspin_command_wake_test PRIVATE synchronization)
endif()
target_include_directories(topspin_display_service_test PRIVATE "${SDK}/src")
# A stop that waits for the APU's interrupt, with the real voice processor.
add_executable(topspin_apu_interrupt_test EXCLUDE_FROM_ALL tests/apu_interrupt.c
    "${SDK}/src/apu/apu_vp.c" "${SDK}/src/apu/apu_dsp.c" "${SDK}/src/apu/apu_wait_trace.c")
target_include_directories(topspin_apu_interrupt_test PRIVATE "${SDK}/src" "${SDK}/src/apu" "${SDK}/src/nv2a")
if(WIN32)
    target_link_libraries(topspin_apu_interrupt_test PRIVATE platform winmm)
else()
    target_link_libraries(topspin_apu_interrupt_test PRIVATE platform m)
endif()
# Who runs during a service routine: the kernel bridge itself, its interrupt
# levels and the guest CPU of the hosts that have no threads of one processor.
if(NOT WIN32)
    add_executable(topspin_interrupt_point_test EXCLUDE_FROM_ALL tests/interrupt_point.c)
    target_include_directories(topspin_interrupt_point_test PRIVATE "${SDK}/src" "${SDK}/src/kernel" "${SDK}/src/apu" "${SDK}/src/nv2a")
    target_link_libraries(topspin_interrupt_point_test PRIVATE xbox_kernel xbox_video xbox_apu xbox_d3d8 xbox_nv2a xbox_usb xbox_input platform m)
endif()
# Native intro-movie overlay: direct surface mapping, executor and the real
# canvas with synthetic pictures. tests/overlay_guest.py covers the guest side.
add_executable(topspin_overlay_plane_test EXCLUDE_FROM_ALL tests/overlay_plane.c
    src/xdk_overlay_plane.c)
target_include_directories(topspin_overlay_plane_test PRIVATE src)
add_executable(topspin_executor_service_test EXCLUDE_FROM_ALL tests/executor_service.c
    "${SDK}/src/kernel/nv2a_executor_service.c")
target_include_directories(topspin_executor_service_test PRIVATE "${SDK}/src/kernel")
target_link_libraries(topspin_executor_service_test PRIVATE platform)
foreach(probe IN ITEMS topspin_overlay_sequence_test topspin_vulkan_overlay_sequence)
    add_executable(${probe} EXCLUDE_FROM_ALL tests/overlay_guest.c
        src/xdk_overlay_plane.c src/xdk_overlay.c "${SDK}/src/kernel/nv2a_executor_service.c")
    target_include_directories(${probe} PRIVATE src "${SDK}/src"
        "${SDK}/src/kernel" "${SDK}/src/d3d")
    target_compile_definitions(${probe} PRIVATE OVERLAY_NATIVE)
    target_link_options(${probe} PRIVATE "-Wl,--wrap=sub_00064420" "-Wl,--wrap=sub_000645A0")
    target_link_libraries(${probe} PRIVATE platform pthread)
endforeach()
target_sources(topspin_vulkan_overlay_sequence PRIVATE "${SDK}/src/kernel/resource_provenance.c")
target_compile_definitions(topspin_vulkan_overlay_sequence PRIVATE OVERLAY_REAL_RENDERER)
target_link_libraries(topspin_vulkan_overlay_sequence PRIVATE xbox_d3d8 SDL3::SDL3 ${TOPSPIN_MATH_LIBRARY})
add_executable(topspin_vulkan_video_plane EXCLUDE_FROM_ALL tests/vulkan_video_plane.c
    "${SDK}/src/kernel/resource_provenance.c")
target_include_directories(topspin_vulkan_video_plane PRIVATE
    "${SDK}/src" "${SDK}/src/d3d" "${SDK}/src/kernel")
target_link_libraries(topspin_vulkan_video_plane PRIVATE xbox_d3d8 SDL3::SDL3 ${TOPSPIN_MATH_LIBRARY})

# Persistent parent owns its X11 window; no SDK/guest/Vulkan initialization.
if(NOT WIN32)
add_executable(topspin_window_host src/window_host.c src/window_host_sdl.c src/graphics_settings.c src/graphics_settings_posix.c)
target_include_directories(topspin_window_host PRIVATE src)
target_compile_definitions(topspin_window_host PRIVATE MAXSPIN_VERSION="${MAXSPIN_VERSION}")
target_link_libraries(topspin_window_host PRIVATE SDL3::SDL3 ${CMAKE_DL_LIBS})
# XTest belongs only to the optional isolated-display test.
find_library(TOPSPIN_TEST_X11 NAMES X11 libX11.so.6)
find_library(TOPSPIN_TEST_XTST NAMES Xtst libXtst.so.6)
if(TOPSPIN_TEST_X11 AND TOPSPIN_TEST_XTST)
    add_executable(topspin_input_x11_attach EXCLUDE_FROM_ALL
        tests/input_x11_attach.c src/controls.c src/controller_actions.c src/foreign_window.c)
    target_include_directories(topspin_input_x11_attach PRIVATE src "${SDK}/src")
    target_link_libraries(topspin_input_x11_attach PRIVATE xbox_input SDL3::SDL3
        ${TOPSPIN_TEST_X11} ${TOPSPIN_TEST_XTST})
    add_dependencies(topspin_input_x11_attach topspin_window_host)
endif()
endif()
set(TOPSPIN_HANDOFF_SOURCE src/image_handoff.c)
set(TOPSPIN_SETTINGS_IO_SOURCE src/graphics_settings_posix.c)
set(TOPSPIN_CONTROLLER_SESSION_SOURCE src/controller_family_session.c)
set(TOPSPIN_SAVE_TRANSACTION_SOURCE src/material_save_transaction.c)
set(TOPSPIN_SCHEDULER_SOURCE src/scheduler_lateness_trace.c)
if(WIN32)
    set(TOPSPIN_SCHEDULER_SOURCE "${ROOT}/windows/native/src/scheduler_lateness_windows.c")
    set(TOPSPIN_SAVE_TRANSACTION_SOURCE)
    set(TOPSPIN_HANDOFF_SOURCE "${ROOT}/windows/native/src/image_handoff_windows.c")
    set(TOPSPIN_SETTINGS_IO_SOURCE "${ROOT}/windows/native/src/graphics_settings_windows.c")
    set(TOPSPIN_CONTROLLER_SESSION_SOURCE "${ROOT}/windows/native/src/controller_family_session_windows.c")
endif()
option(TOPSPIN_RUNTIME_ONLY "Build runtime libraries while the XBE pipeline runs" OFF)
if(TOPSPIN_RUNTIME_ONLY)
    return()
endif()
set(TOPSPIN_IMAGE game CACHE STRING "Independent XBE image for this probe")
include("${CMAKE_CURRENT_SOURCE_DIR}/config/images.cmake")
set_property(CACHE TOPSPIN_IMAGE PROPERTY STRINGS ${TOPSPIN_IMAGE_NAMES})
# Multiple images share one compiled runtime and retain distinct title objects.
# The primary target remains compatible with the existing developer commands.
set(TOPSPIN_ADDITIONAL_IMAGES "" CACHE STRING "Additional whitelisted images to build")
include(cmake/FrameQueue.cmake)
include(cmake/CommandProducers.cmake)
include(cmake/MatchScene.cmake)
include(cmake/TrainingPan.cmake)
function(topspin_add_image image target_name)
    set(TOPSPIN_IMAGE "${image}")
    include("${CMAKE_CURRENT_SOURCE_DIR}/config/images.cmake")
    file(GLOB GENERATED CONFIGURE_DEPENDS "src/recomp/${image}/*.c")
    if(NOT GENERATED)
        message(FATAL_ERROR "Run pipeline.py ${image} before configuring")
    endif()
    topspin_frame_queue("${image}" GENERATED)
    topspin_command_producers("${image}" GENERATED)
    if(image STREQUAL "game")
        topspin_match_scene(GENERATED)
    endif()
    set(training_pan FALSE)
    if(image STREQUAL "training")
        topspin_training_markers(GENERATED training_pan pan)
        if(training_pan)
            topspin_training_markers(GENERATED training_result result)
        endif()
    endif()
    if(WIN32)
        # A token checkpoint at every lifted block lets original spinning loops
        # yield safely. Keep derived code in the build tree, never edit inputs.
        set(WINDOWS_GENERATED)
        foreach(source IN LISTS GENERATED)
            get_filename_component(leaf "${source}" NAME)
            file(READ "${source}" lifted)
            string(REGEX REPLACE "\n(loc_[0-9A-Fa-f]+:)[ \t]*;" "\n\\1 ;guest_turn_checkpoint();" lifted "${lifted}")
            set(derived "${CMAKE_CURRENT_BINARY_DIR}/generated/${image}/${leaf}")
            file(CONFIGURE OUTPUT "${derived}" CONTENT "#include \"guest_turn_windows.h\"\n${lifted}" @ONLY)
            list(APPEND WINDOWS_GENERATED "${derived}")
        endforeach()
        set(GENERATED ${WINDOWS_GENERATED})
    endif()
    add_executable(${target_name} src/main.c src/host_shutdown.c src/foreign_window.c src/controls.c src/controller_actions.c src/cpu_probe.c src/frame_capture.c src/black_frame_watch.c src/render_config.c src/hardware/ac97_bm.c src/hardware/nv2a_regs.c ${GENERATED})
    target_sources(${target_name} PRIVATE src/timing_trace.c src/present_timing_csv.c ${TOPSPIN_SCHEDULER_SOURCE} src/physics_trace.c src/render_trace.c ${TOPSPIN_HANDOFF_SOURCE} src/career_trace.c
        src/graphics_settings.c ${TOPSPIN_SETTINGS_IO_SOURCE} src/sprite_ui_admission.c src/sprite_ui_runtime.c src/sprite_ui_graphics.c)
    string(JSON image_digest GET "${original_images}" "${XBE_NAME}")
    target_sources(${target_name} PRIVATE src/pc_frame_queue.c)
    target_compile_definitions(${target_name} PRIVATE TOPSPIN_PC_COMMANDS=1)
    target_include_directories(${target_name} PRIVATE "${SDK}/src")
    target_compile_definitions(${target_name} PRIVATE
        TOPSPIN_DISPLAY_HANDLER=${TOPSPIN_DISPLAY_HANDLER}
        TOPSPIN_DISPLAY_ADDRESS=${TOPSPIN_DISPLAY_ADDRESS})
    topspin_input_reader(${target_name} "${image}" "${image_digest}")
    # These seven USA loaders request a temporary hard-disk copy before
    # opening the exact same music on PC. Boot and Stop use different code.
    if(NOT image STREQUAL "boot" AND NOT image STREQUAL "stop")
        set(music_config "${CMAKE_CURRENT_SOURCE_DIR}/config/music-streams.json")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${music_config}")
        file(READ "${music_config}" music_streams)
        string(JSON music_copy GET "${music_streams}" "${image}" copy)
        string(JSON music_site GET "${music_streams}" "${image}" site)
        target_sources(${target_name} PRIVATE src/pc_music.c)
        target_compile_definitions(${target_name} PRIVATE
            TOPSPIN_MUSIC_WRAPPER=__wrap_sub_${music_copy}
            TOPSPIN_MUSIC_ORIGINAL=__real_sub_${music_copy}
            TOPSPIN_MUSIC_RETURN=0x${music_site}u)
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_${music_copy}")
    endif()
    topspin_rumble_writer(${target_name} "${image}")
    topspin_port_adapter(${target_name} "${image}" "${image_digest}")
    if(image STREQUAL "game")
        target_sources(${target_name} PRIVATE src/game_loading_hooks.c src/loading_layout.c)
        target_sources(${target_name} PRIVATE src/scene_rate_hooks.c src/scene_rate_adapter.c src/match_scene.c)
        target_compile_definitions(${target_name} PRIVATE TOPSPIN_MATCH_SCENE=1)
        target_compile_definitions(${target_name} PRIVATE TOPSPIN_SCENE_RATE=1)
        # The director is a same-file call and uses the pipeline's manual route.
        # The first two lines only observe. The third serves the opt-in loading path,
        # and 143EB0 also tells which camera the match hands to the renderer.
        foreach(hook IN ITEMS 001006C0 000F5C60 00143DE0 000853C0
                              001462C0 00079C40 001B4CD0 00143C30 00162830
                              0015AA70 000ED020 00016437 0001563A 00143EB0 0014C6D0 0013E4F0)
            target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_${hook}")
        endforeach()
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_00138340" "-Wl,--wrap=sub_001AE760" "-Wl,--wrap=sub_001B4C30")
        target_sources(${target_name} PRIVATE src/fence_guest_hooks.c)
        target_sources(${target_name} PRIVATE src/timing_hooks.c src/video_hooks.c src/physics_hooks.c src/render_hooks.c src/replay_sample_capture.c src/replay_sample_hooks.c src/game_rumble_hooks.c)
        target_compile_definitions(${target_name} PRIVATE TOPSPIN_REPLAY_SAMPLER_OBSERVER=1 TOPSPIN_SCENE_LIFECYCLE_OBSERVER=1)
        target_sources(${target_name} PRIVATE src/scene_lifecycle.c src/game_scene_lifecycle_hooks.c src/scene_gpu_bridge.c src/scene_render_runtime.c src/scene_actor_frames.c src/actor_runtime.c src/actor_binding_capture.c src/actor_draw_binding.c src/actor_draw_hooks.c src/actor_journal_binding.c src/actor_pb_adapter.c src/constant_lineage_runtime.c src/constant_word_lineage.c src/visual_source_archive.c src/scene_output_frames.c src/visual_pb_guest_hooks.c src/actor_binding_cpu_guard.c src/visual_output_clock.c)
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_0018338A" "-Wl,--wrap=sub_001A8750" "-Wl,--wrap=sub_001A8F60" "-Wl,--wrap=sub_0006D150" "-Wl,--wrap=sub_000E6D60" "-Wl,--wrap=sub_0018FDF0" "-Wl,--wrap=sub_000EB620" "-Wl,--wrap=sub_000ED720" "-Wl,--wrap=sub_000EC950")
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_0018565F")
        target_sources(${target_name} PRIVATE src/hair_pass_trace.c src/crowd_pose_trace.c)
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_00079AE0" "-Wl,--wrap=sub_00085450" "-Wl,--wrap=sub_0006BCA0" "-Wl,--wrap=sub_00086810")
    elseif(image STREQUAL "menu")
        target_sources(${target_name} PRIVATE src/menu_disk_trace.c)
        target_compile_definitions(${target_name} PRIVATE TOPSPIN_MENU_XBE_SHA256="${image_digest}")
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_0001DBC0")
        target_sources(${target_name} PRIVATE src/menu_career_save_hooks.c src/menu_movie_capture.c src/menu_loading_ball_hooks.c)
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_000CB820" "-Wl,--wrap=sub_000348E0" "-Wl,--wrap=sub_001613A0")
        # Career loader: disarm the loading ball when it rejects a save.
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_0008AD40")
        target_sources(${target_name} PRIVATE src/menu_video_hooks.c src/menu_canvas_hooks.c src/native_video.c src/menu_rui_trace.c src/menu_font_aspect_hooks.c src/menu_input_trace.c src/menu_loading_hooks.c src/loading_layout.c src/menu_movie_trace.c src/menu_movie_layout.c)
        # Graphics Options uses original RUI widgets/focus/animations; no overlay.
        target_sources(${target_name} PRIVATE src/menu_pc_entries.c src/native_graphics.c ${TOPSPIN_CONTROLLER_SESSION_SOURCE})
        target_include_directories(${target_name} PRIVATE ${SDK}/src ${SDK}/src/input)
        target_compile_definitions(${target_name} PRIVATE TOPSPIN_MENU_INPUT_OBSERVER=1 TOPSPIN_MENU_HOST=1 TOPSPIN_NATIVE_GRAPHICS=1)
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_0009E4E0" "-Wl,--wrap=sub_000CCE50" "-Wl,--wrap=sub_0015B180" "-Wl,--wrap=sub_00161650" "-Wl,--wrap=sub_000A67D0")
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_00162700" "-Wl,--wrap=sub_00155A80" "-Wl,--wrap=sub_000C98F0" "-Wl,--wrap=sub_0004CB00" "-Wl,--wrap=sub_0004C820" "-Wl,--wrap=sub_00137BA0" "-Wl,--wrap=sub_00137B80" "-Wl,--wrap=sub_0013B840")
        # Opt-in TOPSPIN_SCENE_TRACE=1: focused scene and popups drawn above it.
        target_sources(${target_name} PRIVATE src/menu_scene_stack_trace.c src/menu_selector.c)
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_0002CF60")
    elseif(image STREQUAL "training" OR image STREQUAL "online")
        target_sources(${target_name} PRIVATE src/selector_video_hooks.c)
        if(image STREQUAL "training")
            target_sources(${target_name} PRIVATE src/training_rumble_hooks.c)
            if(training_pan)
                target_sources(${target_name} PRIVATE src/training_pan.c)
                target_compile_definitions(${target_name} PRIVATE TOPSPIN_TRAINING_PAN=1)
            endif()
            target_compile_definitions(${target_name} PRIVATE TOPSPIN_SELECTOR_VIDEO_PROFILE=1)
            target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_00062550")
        else()
            target_compile_definitions(${target_name} PRIVATE TOPSPIN_SELECTOR_VIDEO_PROFILE=2)
            target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_000D7E90")
        endif()
    elseif(image MATCHES "^(boot|career|playercreator|shop|stop)$")
        target_sources(${target_name} PRIVATE src/mode_video_hooks.c src/native_video.c)
        if(image STREQUAL "boot")
            set(video_profile 2)
            set(video_wraps sub_00062FC0 sub_00057740 sub_0001C020)
            # Direct surface composition of intro movies. djultra64.
            target_sources(${target_name} PRIVATE src/xdk_overlay.c src/xdk_overlay_plane.c)
            target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_00064420" "-Wl,--wrap=sub_000645A0")
        elseif(image STREQUAL "career")
            set(video_profile 3)
            set(video_wraps sub_00153890 sub_001472C0 sub_000E4A70)
            # World map projection. A wrap option without its wrapper cannot
            # link, so the calls are routed together and only when the file has
            # the three definitions (not a prototype) behind their common switch.
            set(map_source "${CMAKE_CURRENT_SOURCE_DIR}/src/career_canvas_hooks.c")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${map_source}")
            file(READ "${map_source}" map_hooks)
            if(map_hooks MATCHES "\n#if TOPSPIN_CAREER_MAP_ROUTES[ \t\r]*\n" AND
               map_hooks MATCHES "\nvoid __wrap_sub_0012A608\\(void\\)[ \t\r\n]*{" AND
               map_hooks MATCHES "\nvoid __wrap_sub_000CB2E0\\(void\\)[ \t\r\n]*{" AND
               map_hooks MATCHES "\nvoid __wrap_sub_000C0F20\\(void\\)[ \t\r\n]*{")
                target_compile_definitions(${target_name} PRIVATE TOPSPIN_CAREER_MAP_ROUTES=1)
                target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_0012A608" "-Wl,--wrap=sub_000CB2E0" "-Wl,--wrap=sub_000C0F20")
            else()
                message(STATUS "Career world map routes: adapters not present, original calls kept")
            endif()
        elseif(image STREQUAL "playercreator")
            target_sources(${target_name} PRIVATE src/playercreator_career_save_hooks.c src/creator_appearance_import.c src/appearance_equivalence.c src/playercreator_preview_hooks.c src/playercreator_material_read_trace.c src/playercreator_material_read_adapter.c src/material_coherence.c src/material_coherence_bridge.c src/material_producer_capture.c src/material_source_lock.c src/material_original_probe.c src/material_save_sources.c src/material_save_session.c src/material_coherence_startup.c src/playercreator_material_tracking_hooks.c ${TOPSPIN_SAVE_TRANSACTION_SOURCE} src/material_save_operation.c src/actor_binding_cpu_guard.c src/playercreator_save_operation_hooks.c src/playercreator_save_failure.c src/playercreator_model_checkpoint.c src/creator_ui_diagnostic.c src/creator_input_observer.c src/playercreator_material_export_hooks.c)
            target_compile_definitions(${target_name} PRIVATE TOPSPIN_PRIVATE_APPEARANCE_OBSERVER=1)
            set(video_profile 4)
            set(video_wraps sub_00164AD0 sub_001588E0 sub_00072760)
            target_sources(${target_name} PRIVATE src/playercreator_loading_hooks.c src/loading_layout.c)
            target_link_options(${target_name} PRIVATE "-Wl,--wrap=sub_00112340" "-Wl,--wrap=sub_0015DFA0" "-Wl,--wrap=sub_00164470")
        elseif(image STREQUAL "shop")
            target_sources(${target_name} PRIVATE src/shop_preview_hooks.c)
            set(video_profile 5)
            set(video_wraps sub_0014F7B0 sub_00143780 sub_000DED80)
        else()
            set(video_profile 6)
            set(video_wraps sub_0005BF50 sub_00050A80 sub_0001DF90)
        endif()
        target_compile_definitions(${target_name} PRIVATE TOPSPIN_FRAMEWORK_VIDEO_PROFILE=${video_profile})
        foreach(symbol IN LISTS video_wraps)
            target_link_options(${target_name} PRIVATE "-Wl,--wrap=${symbol}")
        endforeach()
    endif()
    # USA JPG transition entry points verified in the lifted loader and quad writer.
    # Windows uses these same adapters and scopes.
    if(image MATCHES "^(boot|career|training|shop|online)$")
        target_sources(${target_name} PRIVATE "src/${image}_loading_hooks.c" src/loading_layout.c)
        if(image STREQUAL "career")
            set(loading_wraps sub_000E7A90 sub_0014C980 sub_00152E50)
        elseif(image STREQUAL "training")
            set(loading_wraps sub_00081E70 sub_001B7750 sub_001B7F00)
        elseif(image STREQUAL "shop")
            set(loading_wraps sub_000E2150 sub_00148E40 sub_0014F310)
        elseif(image STREQUAL "online")
            set(loading_wraps sub_00040E40 sub_00264D40 sub_0026B210)
        elseif(image STREQUAL "boot")
            set(loading_wraps sub_0001D130 sub_0005CA80 sub_00062D80)
        endif()
        foreach(symbol IN LISTS loading_wraps)
            target_link_options(${target_name} PRIVATE "-Wl,--wrap=${symbol}")
        endforeach()
    endif()
    if(image MATCHES "^(menu|game|career|training|playercreator|shop|online)$")
        target_sources(${target_name} PRIVATE src/menu_prompt_runtime.c src/controller_rui_resources.c "src/prompt_hooks_${image}.c")
        target_compile_definitions(${target_name} PRIVATE TOPSPIN_PROMPT_IMAGE="${image}")
    endif()
    if(image MATCHES "^(game|career|training|playercreator|shop|online)$")
        target_sources(${target_name} PRIVATE "src/${image}_canvas_hooks.c" src/rui_canvas.c
            "src/${image}_font_aspect_hooks.c" src/rui_font_aspect.c)
        if(image STREQUAL "game")
            set(font_symbol sub_0012BCA0)
        elseif(image STREQUAL "career")
            set(font_symbol sub_000CF060)
        elseif(image STREQUAL "training")
            set(font_symbol sub_0018B750)
        elseif(image STREQUAL "playercreator")
            set(font_symbol sub_00144560)
        elseif(image STREQUAL "shop")
            set(font_symbol sub_00076110)
        else()
            set(font_symbol sub_0021DC90)
        endif()
        target_link_options(${target_name} PRIVATE "-Wl,--wrap=${font_symbol}")
    endif()
    set_target_properties(${target_name} PROPERTIES ENABLE_EXPORTS ON OUTPUT_NAME "topspin_${image}")
    target_include_directories(${target_name} PRIVATE ${SDK}/src/d3d ${SDK}/src/kernel src src/recomp/${image}
        src/recomp ${SDK}/include ${SDK}/src/platform ${SDK}/src/d3d ${SDK}/src/nv2a ${SDK}/src/apu)
    # Several runtime archives call each other; GNU ld must rescan the group.
    get_target_property(RUNTIME_ARCHIVES xboxrecomp INTERFACE_LINK_LIBRARIES)
    list(JOIN RUNTIME_ARCHIVES "," RUNTIME_ARCHIVES_GROUP)
    target_link_libraries(${target_name} PRIVATE "$<LINK_GROUP:RESCAN,${RUNTIME_ARCHIVES_GROUP}>"
        SDL3::SDL3 Vulkan::Vulkan ${CMAKE_DL_LIBS} ${TOPSPIN_MATH_LIBRARY} pthread)
    if(WIN32)
        target_sources(${target_name} PRIVATE "${ROOT}/windows/native/src/host_windows.c" "${MAXSPIN_WINDOWS_RUNTIME_DIR}/material_save_transaction_windows.c")
        target_sources(${target_name} PRIVATE "${ROOT}/windows/native/src/ui_layout_windows.c" "${ROOT}/windows/native/src/ui_layout_overlay.c" "${ROOT}/windows/native/src/character_windows.c")
        target_sources(${target_name} PRIVATE "${ROOT}/windows/native/src/log_windows.c")
        include("${ROOT}/windows/native/log_wraps.cmake")
        target_include_directories(${target_name} PRIVATE "${ROOT}/windows/native/src")
        target_compile_options(${target_name} PRIVATE -include "${ROOT}/windows/native/src/host_windows.h")
        target_link_options(${target_name} PRIVATE -Wl,--stack,8388608 -municode -Wl,--wrap=xbox_translate_path ${MAXSPIN_LOG_WRAPS})
        target_link_libraries(${target_name} PRIVATE advapi32)
    endif()
    target_compile_definitions(${target_name} PRIVATE _GNU_SOURCE RECOMP_PGRAPH_FRAME_END_CALLBACK=1
        TOPSPIN_XBE_NAME="${XBE_NAME}")
    target_compile_options(${target_name} PRIVATE -fno-strict-aliasing -fwrapv -ffp-contract=off -g)
endfunction()
topspin_add_image("${TOPSPIN_IMAGE}" topspin_native)
foreach(image IN LISTS TOPSPIN_ADDITIONAL_IMAGES)
    if(NOT image STREQUAL TOPSPIN_IMAGE)
        topspin_add_image("${image}" "topspin_image_${image}")
    endif()
endforeach()

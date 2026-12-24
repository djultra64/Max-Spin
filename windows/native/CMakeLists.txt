cmake_minimum_required(VERSION 3.25)
get_property(MAXSPIN_MULTI_CONFIG GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT MAXSPIN_MULTI_CONFIG AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build configuration" FORCE)
endif()
set(CMAKE_C_FLAGS_RELEASE "-O1 -DNDEBUG" CACHE STRING "Release C flags")
set(CMAKE_CXX_FLAGS_RELEASE "-O1 -DNDEBUG" CACHE STRING "Release C++ flags")
project(MaxSpinWindows LANGUAGES C CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "Max Spin requires a native Windows x64 Clang toolchain")
endif()
set(MAXSPIN_WINDOWS_RUNTIME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/runtime" CACHE PATH "Native Windows CPU/save runtime")
set(MAXSPIN_SDK_DEFAULT "${CMAKE_CURRENT_BINARY_DIR}/sdk-windows")
if(NOT TOPSPIN_SDK_ROOT OR TOPSPIN_SDK_ROOT STREQUAL MAXSPIN_SDK_DEFAULT
        OR TOPSPIN_SDK_ROOT STREQUAL MAXSPIN_MANAGED_SDK)
    get_filename_component(MAXSPIN_PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
    set(MAXSPIN_SDK_SOURCE "${MAXSPIN_PROJECT_ROOT}/vendor/xboxrecomp")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    # Re-evaluate the cache key on both modified and newly added sources.
    # A cached TOPSPIN_SDK_ROOT alone does not prove the patches still match.
    file(GLOB_RECURSE sdk_inputs CONFIGURE_DEPENDS LIST_DIRECTORIES false
        "${MAXSPIN_SDK_SOURCE}/*" "${CMAKE_CURRENT_SOURCE_DIR}/*.patch")
    list(FILTER sdk_inputs EXCLUDE REGEX "(__pycache__/|[.]pyc$)")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/prepare_sdk.py" ${sdk_inputs})
    execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/prepare_sdk.py"
        --source "${MAXSPIN_SDK_SOURCE}" --destination "${MAXSPIN_SDK_DEFAULT}" --managed
        OUTPUT_VARIABLE selected_sdk OUTPUT_STRIP_TRAILING_WHITESPACE
        COMMAND_ERROR_IS_FATAL ANY)
    set(MAXSPIN_MANAGED_SDK "${selected_sdk}" CACHE INTERNAL "Automatic Windows SDK" FORCE)
    set(TOPSPIN_SDK_ROOT "${selected_sdk}" CACHE PATH "Isolated Windows SDK" FORCE)
endif()
set(TOPSPIN_MATH_LIBRARY "" CACHE STRING "Windows CRT provides math")
set(TOPSPIN_IMAGE menu CACHE STRING "Initial image")
set(TOPSPIN_ADDITIONAL_IMAGES "boot;game;career;training;playercreator;shop;online;stop" CACHE STRING "Additional images")
get_filename_component(MAXSPIN_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_compile_options("-ffile-prefix-map=${MAXSPIN_SOURCE_ROOT}=." "-fdebug-prefix-map=${MAXSPIN_SOURCE_ROOT}=.")
add_compile_options("-ffile-prefix-map=${TOPSPIN_SDK_ROOT}=vendor/xboxrecomp"
                    "-fdebug-prefix-map=${TOPSPIN_SDK_ROOT}=vendor/xboxrecomp")
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../native-linux" title)

add_executable(MaxSpin WIN32 src/launcher_windows.c src/session_picture.c "${MAXSPIN_SOURCE_ROOT}/native-linux/src/graphics_settings.c" src/graphics_settings_windows.c src/ui_layout_windows.c src/character_windows.c src/character_launcher.c src/character_launcher_windows.c src/character_command.c)
include("${MAXSPIN_SOURCE_ROOT}/native-linux/cmake/version.cmake")
include("${MAXSPIN_SOURCE_ROOT}/native-linux/cmake/cinematic.cmake")
target_compile_definitions(MaxSpin PRIVATE TOPSPIN_UI_LAYOUT_LAUNCHER=1 MAXSPIN_VERSION="${MAXSPIN_VERSION}")
target_include_directories(MaxSpin PRIVATE "${MAXSPIN_SOURCE_ROOT}/native-linux/src")
target_link_libraries(MaxSpin PRIVATE shell32 comdlg32 user32 gdi32 ole32 advapi32)
target_link_options(MaxSpin PRIVATE -municode -Wl,--stack,8388608)
set_target_properties(MaxSpin PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/title")

#!/bin/sh
# Builds the Vulkan render-target regressions against the real backend and runs
# them headless: no game, assets or window. Needs a C compiler, a Vulkan driver
# and loader, the Vulkan headers and shaderc. Own work: djultra64.
#
#   sh native-linux/tests/run_vulkan_rt_regression.sh          # every case
#   sh native-linux/tests/run_vulkan_rt_regression.sh <case>   # one case
#
# CC, BUILD_DIR and SHADERC_LIBS override the compiler, the output directory and
# the shaderc link flags.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
src=$root/vendor/xboxrecomp/src
d3d=$src/d3d
out=${BUILD_DIR:-${TMPDIR:-/tmp}/maxspin-vulkan-rt-$(id -u)}
mkdir -p "$out"
shaderc=${SHADERC_LIBS:-$(pkg-config --libs shaderc 2>/dev/null || echo -lshaderc_shared)}

# The source lists are the POSIX Vulkan ones of src/d3d and src/platform; the
# test supplies the few kernel functions they call.
# shellcheck disable=SC2086
${CC:-cc} -std=gnu11 -O1 -g -D_GNU_SOURCE -DXBOXRECOMP_HAVE_VULKAN=1 \
    -I"$src" -I"$d3d" -I"$src/kernel" -I"$src/platform" \
    "$root/native-linux/tests/vulkan_rt_regression.c" \
    "$d3d/d3d8_vk.c" "$d3d/sprite_xbr_vk.c" "$d3d/d3d8_vk_cache.c" \
    "$d3d/visual_frame_packet.c" "$d3d/visual_vk_snapshot.c" \
    "$d3d/pb_visual_packet.c" "$d3d/pb_visual_packet_backend.c" \
    "$d3d/visual_scene_journal.c" "$d3d/visual_scene_journal_backend.c" \
    "$d3d/visual_scene_recorder.c" "$d3d/visual_scene_replay.c" \
    "$d3d/visual_scene_present.c" "$d3d/d3d8_formats.c" "$d3d/d3d8_combiners.c" \
    "$src/platform/win32_compat.c" "$src/platform/mmio_trap.c" \
    "$src/platform/scheduler_observer.c" \
    -o "$out/vulkan_rt_regression" -lvulkan $shaderc -lpthread -lm -ldl

cd "$out"
exec ./vulkan_rt_regression "$@"

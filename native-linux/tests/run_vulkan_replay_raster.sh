#!/bin/sh
# Build and run synthetic draws and readback on the production Vulkan backend.
# Use REPLAY_RASTER_WSI=1 for the additional hidden SDL3 window cases. Own work: djultra64.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
src=$root/vendor/xboxrecomp/src
d3d=$src/d3d
out=${BUILD_DIR:-${TMPDIR:-/tmp}/maxspin-vulkan-replay-raster-$(id -u)}
shaderc=${SHADERC_LIBS:-$(pkg-config --libs shaderc 2>/dev/null || echo -lshaderc_shared)}
wsi=${REPLAY_RASTER_WSI:-0}
for name do
    case "$name" in window-*|limit-*|gpu-pacing) wsi=1 ;; esac
done
wsi_cflags= wsi_libs=
if [ "$wsi" = 1 ]; then
    wsi_cflags="-DREPLAY_RASTER_WSI=1 $(pkg-config --cflags sdl3)"
    wsi_libs=$(pkg-config --libs sdl3)
    wsi_libs="$wsi_libs -Wl,--wrap=vkCreateFramebuffer -Wl,--wrap=vkCmdBlitImage"
    wsi_libs="$wsi_libs -Wl,--wrap=vkCreateDevice -Wl,--wrap=vkGetPhysicalDeviceProperties"
    wsi_libs="$wsi_libs -Wl,--wrap=vkQueueSubmit -Wl,--wrap=vkWaitForFences -Wl,--wrap=vkCreateSemaphore -Wl,--wrap=vkDestroySemaphore"
    wsi_libs="$wsi_libs -Wl,--wrap=vkGetPhysicalDeviceSurfaceCapabilitiesKHR -Wl,--wrap=vkGetPhysicalDeviceSurfacePresentModesKHR"
    wsi_libs="$wsi_libs -Wl,--wrap=vkCreateSwapchainKHR -Wl,--wrap=vkAcquireNextImageKHR -Wl,--wrap=vkQueuePresentKHR -Wl,--wrap=vkCmdClearColorImage"
fi
mkdir -p "$out"

# shellcheck disable=SC2086
${CC:-cc} -std=gnu11 -O1 -g -D_GNU_SOURCE -DXBOXRECOMP_HAVE_VULKAN=1 $wsi_cflags \
    -I"$src" -I"$d3d" -I"$src/kernel" -I"$src/platform" \
    "$root/native-linux/tests/vulkan_replay_raster.c" \
    "$root/native-linux/src/frame_capture.c" "$root/native-linux/src/black_frame_watch.c" \
    "$d3d/d3d8_vk.c" "$d3d/sprite_xbr_vk.c" "$d3d/d3d8_vk_cache.c" \
    "$d3d/visual_frame_packet.c" "$d3d/visual_vk_snapshot.c" \
    "$d3d/pb_visual_packet.c" "$d3d/pb_visual_packet_backend.c" \
    "$d3d/visual_scene_journal.c" "$d3d/visual_scene_journal_backend.c" \
    "$d3d/visual_scene_recorder.c" "$d3d/visual_scene_replay.c" \
    "$d3d/visual_scene_present.c" "$d3d/d3d8_formats.c" "$d3d/d3d8_combiners.c" \
    "$src/platform/win32_compat.c" "$src/platform/mmio_trap.c" \
    "$src/platform/scheduler_observer.c" \
    -o "$out/vulkan_replay_raster" -lvulkan $shaderc $wsi_libs -lpthread -lm -ldl

cd "$out"
if [ "$#" -eq 0 ]; then
    set -- guest720 guest900 guest1080 ssaa720 ssaa900 ssaa1080 guest1440 guest1800 guest2160 ssaa1440 ssaa1800 ssaa2160 fractional-clip native-canvas
    if [ "$wsi" = 1 ]; then
        set -- "$@" limit-width limit-ssaa limit-height limit-unsupported limit-same limit-budget limit-minimum
        set -- "$@" window-fit window-tiny window-4x3 window-ssaa window-changes window-init-loss window-host-wait
    fi
fi
failed=0
for name do
    if ./vulkan_replay_raster "$name"; then
        echo "PASS $name"
    else
        echo "FAIL $name (exit $?)" >&2
        failed=1
    fi
done
exit "$failed"

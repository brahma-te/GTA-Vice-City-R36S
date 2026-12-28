#!/bin/bash
# ARM64 link libraries and the three development header sets are build inputs.
# Never include them or any files from the console in the installer.
set -euo pipefail
export LC_ALL=C
cd "$(dirname "$0")/src"
tool=${CROSS_COMPILE-aarch64-linux-gnu-}
inc=${VK_DEV_INCLUDE:-/usr/include}
lib=${VK_ARM64_LIB:-/usr/lib/aarch64-linux-gnu}
for name in vulkan/vulkan.h shaderc/shaderc.h libdrm/drm_fourcc.h xf86drmMode.h; do
    test -f "$inc/$name" || { echo "Missing $inc/$name" >&2; exit 2; }
done
for name in libvulkan.so.1 libshaderc.so.1 libdrm.so.2; do
    test -f "$lib/$name" || { echo "Missing $lib/$name" >&2; exit 2; }
    "${tool}readelf" -h "$lib/$name" | grep -q 'Machine:.*AArch64'
done
mkdir -p ../out/vulkan
tmp=$(mktemp -d ../out/.vk.XXXXXXXX)
trap 'rm -f -- "$tmp/generated.h" "$tmp/calls.h" "$tmp/exports" "$tmp/reader.o" "$tmp/video.so"; rmdir -- "$tmp"' EXIT
python3 -IBS vulkan/calls.py include/GLES3/gl32.h > "$tmp/calls.h"
python3 -IBS queue_gen.py include/GLES3/gl32.h > "$tmp/generated.h"
cat > "$tmp/exports" <<'END'
{
  global: SDL_GL_SetAttribute; SDL_GL_GetProcAddress; SDL_GL_SwapWindow;
          SDL_GL_DeleteContext; SDL_GameControllerGetAxis; SDL_GameControllerGetButton; sem_wait;
          opendir; readdir; closedir; read;
  local: *;
};
END
# Isolate the exported read symbol from glibc's forced-inline fortify
# wrappers in other translation units. Keep the system hardening flags.
"${tool}gcc" -O3 -fno-lto -fPIC -Wall -Wextra -Werror -mcpu=cortex-a35 -fno-plt \
    -ffile-prefix-map="$tmp"=generated -c vulkan/pal_read.c -o "$tmp/reader.o"
"${tool}gcc" -O3 -flto=2 -flto-partition=one -frandom-seed=36 -fno-plt -mcpu=cortex-a35 -Wall -Wextra -Werror -Wno-unused-function \
    -fno-strict-aliasing -fno-semantic-interposition -fPIC -shared -ffile-prefix-map="$tmp"=generated \
    -I"$tmp" -Iinclude -I. -I"$inc/libdrm" -idirafter "$inc" \
    -DPORT_QUEUE -DENABLE_QUEUE -DENABLE_CLIP -DSTATE_QUEUE -DSTREAM_QUEUE -DWIDE_QUEUE -DVK_PACKED_QUEUE -DVK_RING=4 \
    -DVK_INDEXED -Wl,-z,relro,-z,now -Wl,--version-script="$tmp/exports" \
    -o "$tmp/video.so" clip.c stream_wait.c center.c audio_index.c fps.c -DGTA_FPS_CONTROLS "$tmp/reader.o" vulkan/engine.c -L"$lib" \
    -l:libvulkan.so.1 -l:libshaderc.so.1 -l:libdrm.so.2 -pthread -ldl -lm
"${tool}strip" --strip-unneeded "$tmp/video.so"
mv -f -- "$tmp/video.so" ../out/vulkan/libgta-davos.so
sha256sum ../out/vulkan/libgta-davos.so
if [[ "${1:-}" == --verify ]]; then
    cmp -- ../payload/vulkan/libgta-davos.so ../out/vulkan/libgta-davos.so
    echo "Vulkan matches the release byte for byte."
fi

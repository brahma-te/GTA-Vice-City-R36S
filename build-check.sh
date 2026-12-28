#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
inc=${VK_DEV_INCLUDE:-/usr/include}
lib=${VK_ARM64_LIB:-/usr/lib/aarch64-linux-gnu}
tool=${CROSS_COMPILE-aarch64-linux-gnu-}
mkdir -p out
"${tool}gcc" -std=gnu11 -O2 -mcpu=cortex-a35 -fPIE -pie -Wall -Wextra -Werror -Wno-unused-function \
    -I./src -I./src/include -I"$inc/libdrm" -idirafter "$inc" -L"$lib" \
    -Wl,-z,relro,-z,now -o out/try-vulkan src/try_vulkan.c -l:libvulkan.so.1 -l:libshaderc.so.1 -ldl -lm -pthread
"${tool}strip" --strip-unneeded out/try-vulkan
sha256sum out/try-vulkan
if [[ "${1:-}" == --verify ]]; then
    cmp -- payload/try-vulkan out/try-vulkan
    echo "Vulkan probe matches the release byte for byte."
fi

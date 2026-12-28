#!/bin/bash
# CPU-only arithmetic, layout and lifetime checks. No game or driver needed.
set -euo pipefail
export LC_ALL=C
cd "$(dirname "$0")/src"
inc=${VK_DEV_INCLUDE:-/usr/include}
cc=${HOST_CC:-gcc}
tmp=$(mktemp -d)
trap 'rm -f -- "$tmp/thermal" "$tmp/geometry" "$tmp/blocks" "$tmp/index" "$tmp/audio" "$tmp/center" "$tmp/fps" "$tmp/generated.h" "$tmp/queue"; rmdir "$tmp"' EXIT
"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -fno-sanitize-recover=all thermal_input_test.c -o "$tmp/thermal"
"$tmp/thermal"
for slots in 3 4; do
    "$cc" -DVK_RING="$slots" -std=gnu11 -O2 -Wall -Wextra -Wno-unused-function -Werror -fno-strict-aliasing \
        -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined \
        -fno-sanitize-recover=all -Iinclude -I. -I"$inc/libdrm" -idirafter "$inc" \
        -o "$tmp/geometry" vulkan/geometry_test.c -lm -ldl
    "$tmp/geometry"
done

"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -fsanitize=address,undefined \
    -fno-sanitize-recover=all center_test.c -o "$tmp/center" -pthread -ldl
"$tmp/center"

"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -Iinclude -fsanitize=address,undefined \
    -fno-sanitize-recover=all fps_test.c -o "$tmp/fps" -pthread -ldl
"$tmp/fps"

"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \
    -fno-sanitize-recover=all vulkan/blocks_test.c -o "$tmp/blocks"
"$tmp/blocks"

for name in audio index; do
    if [[ "$name" == audio ]]; then source=audio_index_test.c; else source=vulkan/indexed_test.c; fi
    "$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -fno-omit-frame-pointer -fsanitize=address,undefined \
        -fno-sanitize-recover=all "$source" -o "$tmp/$name" -pthread -ldl
    "$tmp/$name"
done

python3 -IBS queue_gen.py include/GLES3/gl32.h > "$tmp/generated.h"
for kind in -DREGULAR -DVK_PACKED_QUEUE -DGLES_PACKED_QUEUE; do
    "$cc" -std=gnu11 "$kind" -O2 -Wall -Wextra -Wno-unused-function -Werror -fno-strict-aliasing \
        -ffunction-sections -fdata-sections -Wl,--gc-sections -fsanitize=address,undefined \
        -fno-sanitize-recover=all -I"$tmp" -Iinclude -I. -o "$tmp/queue" vulkan/queue_test.c -pthread
    "$tmp/queue"
done

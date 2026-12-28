#!/bin/bash
# Reproduce the configured AArch64 binaries without writing to the release payload.
set -euo pipefail
cd "$(dirname "$0")/src"
export LC_ALL=C
mkdir -p ../out
work=$(mktemp -d ../out/.stage.XXXXXXXX)
trap 'rm -f -- "$work/generated.h" "$work/gta.exports" "$work/gta3.so" "$work/gtavc.so"; rmdir -- "$work"' EXIT
python3 -IBS queue_gen.py include/GLES3/gl32.h >"$work/generated.h"
cat >"$work/gta.exports" <<'EOF'
{
  global: SDL_GL_SetAttribute; SDL_GL_GetProcAddress; SDL_GL_SwapWindow;
          SDL_GL_DeleteContext; SDL_GameControllerGetAxis; SDL_GameControllerGetButton; sem_wait;
          opendir; readdir; closedir;
  local: *;
};
EOF
flags=(-DENABLE_QUEUE -DENABLE_CLIP clip.c -DENABLE_OPAQUE -DGLES_PACKED_QUEUE -DDEFAULT_QUEUE -DQUEUE_THERMAL
       -DWIDE_QUEUE -DSTREAM_QUEUE -DQUEUE_CREDIT -DSTATE_QUEUE -DSERVICE_IDLE
       -DTRANSFER stream_wait.c -DBLIT_TRANSFER -DENABLE_JOIN -DSELECT_GROUPS
       -DGROUP_ALPHA -DVALID_RANGE -DSCENE_REUSE center.c audio_index.c fps.c -DGTA_FPS_CONTROLS gl_prepare.c)
tool=${CROSS_COMPILE-aarch64-linux-gnu-}
games=()
for name in gta3 gtavc; do
    if [[ -f "../setup/$name.json" ]]; then games+=("$name"); fi
done
(( ${#games[@]} )) || { echo "Missing game metadata" >&2; exit 2; }
for game in "${games[@]}"; do
    extra=()
    if [[ "$game" == gtavc ]]; then
        extra=(-DSTRIP_GROUPS -DSTRIP_LOD -DSTRIP_LIST)
    fi
    "${tool}gcc" -O3 -mcpu=cortex-a35 -Wall -Wextra -Werror -fPIC -shared \
        -Iinclude -I"$work" -fno-strict-aliasing -ffile-prefix-map="$work"=generated "${flags[@]}" "${extra[@]}" \
        -flto=2 -flto-partition=one -frandom-seed=36 -fno-semantic-interposition -Wl,--version-script="$work/gta.exports" \
        -Wl,-z,relro,-z,now -o "$work/$game.so" present.c -ldl -lpthread -lm
    "${tool}strip" --strip-unneeded "$work/$game.so"
    mkdir -p "../out/$game"
    mv -f -- "$work/$game.so" "../out/$game/libgta-davos.so"
    sha256sum "../out/$game/libgta-davos.so"
done
if [[ "${1:-}" == --verify ]]; then
    for game in "${games[@]}"; do
        cmp -- "../payload/$game/libgta-davos.so" "../out/$game/libgta-davos.so"
    done
    echo "OpenGL ES matches the release byte for byte."
fi

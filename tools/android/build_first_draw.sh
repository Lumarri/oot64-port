#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${MM3D_ANDROID_WORK:-$HOME/mm3d-android}"
mapfile -t locked < <(python3 - "$root/config/android-base.json" <<'PY'
import json,sys
c=json.load(open(sys.argv[1]))
print(c['commit'])
print(c['ndk_directory'])
PY
)
MM3D_BUILD_FIRST_DRAW_PROBE=ON bash "$root/tools/android/build_title.sh" --probe-only
python3 -B "$root/tools/android/stage_ctr.py" \
    "$work/build/title-mm3d-${locked[0]:0:7}" \
    "${ANDROID_NDK_HOME:-$work/tools/${locked[1]}}" \
    "$work/private/mm3d-eur-${locked[0]:0:7}" --first-draw

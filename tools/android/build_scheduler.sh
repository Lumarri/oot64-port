#!/usr/bin/env bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
work="${MM3D_ANDROID_WORK:-$HOME/mm3d-android}"
mapfile -t locked < <(python3 - "$root/config/android-base.json" <<'PY'
import json, sys
c = json.load(open(sys.argv[1]))
print(c['commit'])
print(c['ndk_directory'])
PY
)
source_dir="$work/source/TriAevum"
if [[ "$(git -C "$source_dir" rev-parse HEAD)" != "${locked[0]}" ]] ||
   [[ -n "$(git -C "$source_dir" status --porcelain --untracked-files=no)" ]]; then
    echo 'Scheduler tests require the clean pinned checkout.' >&2
    exit 1
fi
build="$work/build/title-mm3d-${locked[0]:0:7}"
if [[ ! -f "$build/build.ninja" ]]; then
    echo 'Configure the probes first: bash tools/android/build_title.sh --probe-only' >&2
    exit 1
fi
ndk="${ANDROID_NDK_HOME:-$work/tools/${locked[1]}}"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}" \
    --target mm3d_scheduler_fixed mm3d_scheduler_control
python3 -B "$root/tools/android/stage_scheduler.py" "$build" "$ndk"

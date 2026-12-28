#!/bin/sh
# Run the current Oddballz recomp build from the repo root.
#
# The guest resolves its data root relative to cwd, so cd here first. Do not
# wrap in `timeout`: SIGTERM becomes SDL_QUIT, which the engine turns into its
# exit-time "How to Order" dialog instead of a normal quit.
#
# Diagnostics can be passed through as env vars, e.g.:
#   RECOMP_HEADLESS=1 RECOMP_CAPTURE_DIR=/tmp/cap ./run.sh
#   RECOMP_INPUT='W;6:D304,266,150,200' ./run.sh
set -e
cd "$(dirname "$0")"
if [ ! -x build/oddballz ]; then
  echo "run.sh: build/oddballz missing; run 'sh work/diagnostics/build.sh' first" >&2
  exit 1
fi
exec ./build/oddballz work/mem_image.bin "$@"

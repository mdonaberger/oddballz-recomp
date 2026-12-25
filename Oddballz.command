#!/bin/sh
# Double-click launcher for the static recomp of Oddballz.
# The game resolves its data root (game/install) relative to the working
# directory, so cd to the repo root first. Do not wrap in `timeout`: SIGTERM
# becomes SDL_QUIT, which the engine handles as its exit-time "How to Order"
# nag instead of a normal quit.
cd "$(dirname "$0")" || exit 1
exec ./build/oddballz work/mem_image.bin

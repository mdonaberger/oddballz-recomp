---
name: kill-oddballz-before-relaunch
description: "Never launch a new Oddballz window without killing the previous instance first"
condition: "\\./build/oddballz|build/oddballz\\s+work/mem_image\\.bin"
question: "Does this command launch ./build/oddballz (a new Oddballz window/process) without a kill of any previously launched oddballz process appearing earlier in this same command?"
scope: "tool:bash"
---

Never stack Oddballz windows. Each instance holds ~100 MB of RAM and a live SDL window; repeated launches without cleanup exhaust memory and confuse input tests (clicks go to whichever window is frontmost). Before every launch: `pkill -f 'build/oddballz'` (or `kill $(cat /tmp/live*.pid)`), confirm with `pgrep -af build/oddballz` that none is running, then start exactly one instance and record its PID. If a run is still needed, reuse the running instance instead of starting another.
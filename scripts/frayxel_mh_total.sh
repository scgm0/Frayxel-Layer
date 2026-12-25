#!/bin/sh
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
if [ -f "$f" ]; then printf '%s' "$(sed -n 's/^total_fps=//p' "$f" | cut -d. -f1)"; else printf '?'; fi

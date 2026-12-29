#!/bin/sh
# Stale stats guard: shown when the layer is inactive, missing, or the file is older than
# FRAYXEL_STATS_MAX_AGE seconds (default 5s; layer updates about once per second).
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
max=${FRAYXEL_STATS_MAX_AGE:-5}
if [ ! -f "$f" ]; then printf '?'; exit 0; fi
if [ "$(sed -n 's/^active=//p' "$f" | head -n1)" = "0" ]; then printf '?'; exit 0; fi
now=$(date +%s); mtime=$(stat -c %Y "$f" 2>/dev/null || date +%s)
if [ $((now - mtime)) -gt "$max" ] 2>/dev/null; then printf '?'; exit 0; fi
v=$(sed -n 's/^total_fps=//p' "$f" | cut -d. -f1); printf '%s' "${v:-?}"

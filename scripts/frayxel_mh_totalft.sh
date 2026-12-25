#!/bin/sh
# MangoHud Next 的 exec= 脚本：Frayxel 总呈现帧时间 ms
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
t=$(sed -n 's/^total_fps=//p' "$f" 2>/dev/null)
[ -n "$t" ] || { printf '?'; exit 0; }
awk -v t="$t" 'BEGIN { if (t > 0) printf "%.2f", 1000.0 / t; else printf "?" }'

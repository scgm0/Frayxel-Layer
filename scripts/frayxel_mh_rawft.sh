#!/bin/sh
# MangoHud Next 的 exec= 脚本：Frayxel 原始（应用）帧时间 ms
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
a=$(sed -n 's/^app_fps=//p' "$f" 2>/dev/null)
[ -n "$a" ] || { printf '?'; exit 0; }
awk -v a="$a" 'BEGIN { if (a > 0) printf "%.2f", 1000.0 / a; else printf "?" }'

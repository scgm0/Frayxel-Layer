#!/bin/sh
# MangoHud Next 的 exec= 脚本：Frayxel 原始（应用）帧时间 ms
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
max=${FRAYXEL_STATS_MAX_AGE:-5}
if [ ! -f "$f" ] || [ "$(sed -n 's/^active=//p' "$f" | head -n1)" = "0" ]; then printf '?'; exit 0; fi
now=$(date +%s); mtime=$(stat -c %Y "$f" 2>/dev/null || date +%s)
if [ $((now - mtime)) -gt "$max" ] 2>/dev/null; then printf '?'; exit 0; fi
a=$(sed -n 's/^app_fps=//p' "$f" 2>/dev/null)
[ -n "$a" ] || { printf '?'; exit 0; }
awk -v a="$a" 'BEGIN { if (a > 0) printf "%.2f", 1000.0 / a; else printf "?" }'

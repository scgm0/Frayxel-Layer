#!/bin/sh
# MangoHud classic 的 exec= 脚本：显示 Frayxel 原始（应用）FPS 与总呈现 FPS
# layer 约每秒原子更新 /tmp/frayxel_stats.txt（可用 FRAYXEL_STATS_FILE 改路径）
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
max=${FRAYXEL_STATS_MAX_AGE:-5}
if [ ! -f "$f" ] || [ "$(sed -n 's/^active=//p' "$f" | head -n1)" = "0" ]; then echo "RAW ? / TOT ?"; exit 0; fi
now=$(date +%s); mtime=$(stat -c %Y "$f" 2>/dev/null || date +%s)
if [ $((now - mtime)) -gt "$max" ] 2>/dev/null; then echo "RAW ? / TOT ?"; exit 0; fi
a=$(sed -n 's/^app_fps=//p' "$f" | cut -d. -f1)
t=$(sed -n 's/^total_fps=//p' "$f" | cut -d. -f1)
printf 'RAW %s / TOT %s' "${a:-?}" "${t:-?}"

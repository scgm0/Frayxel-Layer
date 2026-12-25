#!/bin/sh
# MangoHud classic 的 exec= 脚本：显示 Frayxel 原始（应用）FPS 与总呈现 FPS
# layer 每 0.5s 原子更新 /tmp/frayxel_stats.txt（可用 FRAYXEL_STATS_FILE 改路径）
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
[ -f "$f" ] || { echo "RAW ? / TOT ?"; exit 0; }
a=$(sed -n 's/^app_fps=//p' "$f" | cut -d. -f1)
t=$(sed -n 's/^total_fps=//p' "$f" | cut -d. -f1)
printf 'RAW %s / TOT %s' "${a:-?}" "${t:-?}"

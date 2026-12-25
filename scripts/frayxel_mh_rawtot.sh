#!/bin/sh
# MangoHud classic 的 exec= 脚本：只输出 "原始应用FPS / 总呈现FPS" 数值，标签由配置里的 custom_text=RAW / TOT 提供。
# Frayxel layer 每 0.5s 原子更新统计文件（默认 /tmp/frayxel_stats.txt，可用 FRAYXEL_STATS_FILE 改路径）
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
[ -f "$f" ] || { printf '? / ?'; exit 0; }
a=$(sed -n 's/^app_fps=//p' "$f" | cut -d. -f1)
t=$(sed -n 's/^total_fps=//p' "$f" | cut -d. -f1)
printf '%s / %s' "${a:-?}" "${t:-?}"

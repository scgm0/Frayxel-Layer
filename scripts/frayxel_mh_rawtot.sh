#!/bin/sh
# MangoHud classic 的 exec= 脚本：只输出 "原始应用FPS / 总呈现FPS" 数值，标签由配置里的 custom_text=RAW / TOT 提供。
# Frayxel layer 约每秒原子更新统计文件（默认 /tmp/frayxel_stats.txt，可用 FRAYXEL_STATS_FILE 改路径）。
# 未启用/失活或文件过期（默认 >5 秒，可用 FRAYXEL_STATS_MAX_AGE 调整）时显示 "? / ?"，避免显示陈旧统计。
f=${FRAYXEL_STATS_FILE:-/tmp/frayxel_stats.txt}
max=${FRAYXEL_STATS_MAX_AGE:-5}
if [ ! -f "$f" ]; then printf '? / ?'; exit 0; fi
if [ "$(sed -n 's/^active=//p' "$f" | head -n1)" = "0" ]; then printf '? / ?'; exit 0; fi
now=$(date +%s); mtime=$(stat -c %Y "$f" 2>/dev/null || date +%s)
if [ $((now - mtime)) -gt "$max" ] 2>/dev/null; then printf '? / ?'; exit 0; fi
a=$(sed -n 's/^app_fps=//p' "$f" | cut -d. -f1)
t=$(sed -n 's/^total_fps=//p' "$f" | cut -d. -f1)
printf '%s / %s' "${a:-?}" "${t:-?}"

#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause-Patent
# 切换/安装启动菜单背景：仅做文件复制与 unixnu.toml 一行改写。
# 不写固件寄存器、不碰分区表、不重启——挂载 ESP 和重启由你执行。
#
# 用法:
#   ./use-background.sh <ESP挂载点> 1|2    安装并启用第 N 张背景
#   ./use-background.sh <ESP挂载点> off    仅去掉 background 行（回退纯黑）
#   ./use-background.sh --list             查看本地可用背景
set -eu

HERE=$(cd "$(dirname "$0")/.." && pwd)
ASSETS="$HERE/theme-assets"

case "${1:-}" in
  --list)
    ls -1 "$ASSETS"/background-*.bmp 2>/dev/null || echo "(theme-assets/ 下没有 BMP，先用 make-picker-background.py 生成)"
    exit 0 ;;
esac

ESP="${1:-}"
CHOICE="${2:-}"
[ -n "$ESP" ] && [ -n "$CHOICE" ] || { echo "用法: $0 <ESP挂载点> 1|2|off"; exit 2; }
[ -d "$ESP" ] || { echo "错误: $ESP 不是目录（先把 ESP 挂载好）"; exit 2; }

DIR="$ESP/EFI/UniXNU"
TOML=""
for c in "$DIR/unixnu.toml" "$ESP/uniXNU/unixnu.toml" "$ESP/unixnu.toml"; do
  [ -f "$c" ] && TOML="$c" && break
done

if [ "$CHOICE" = off ]; then
  [ -n "$TOML" ] || { echo "没找到 unixnu.toml，无需改动"; exit 0; }
  sed -i '' '/^[[:space:]]*background[[:space:]]*=/d' "$TOML"
  echo "已移除 background 行，固件将回退纯黑背景: $TOML"
  exit 0
fi

case "$CHOICE" in
  1|2) BMP="$ASSETS/background-$CHOICE.bmp" ;;
  *) echo "选项只支持 1、2 或 off"; exit 2 ;;
esac
[ -f "$BMP" ] || { echo "缺少 $BMP"; exit 2; }

mkdir -p "$DIR"
cp "$BMP" "$DIR/background.bmp"
echo "已复制: $BMP -> $DIR/background.bmp ($(du -h "$BMP" | cut -f1))"

if [ -z "$TOML" ]; then
  echo "注意: ESP 上没找到 unixnu.toml。请在配置卷的 unixnu.toml 的 [ui] 段手工加一行："
  echo '  background = "\\EFI\\UniXNU\\background.bmp"'
else
  if grep -q '^[[:space:]]*background[[:space:]]*=' "$TOML"; then
    sed -i '' 's#^[[:space:]]*background[[:space:]]*=.*#background = "\\\\EFI\\\\UniXNU\\\\background.bmp"#' "$TOML"
  else
    if grep -q '^[[:space:]]*\[ui\][[:space:]]*$' "$TOML"; then
      printf 'background = "\\\\EFI\\\\UniXNU\\\\background.bmp"\n' >> "$TOML"
    else
      printf '\n[ui]\nbackground = "\\\\EFI\\\\UniXNU\\\\background.bmp"\n' >> "$TOML"
    fi
  fi
  echo "已写入 background 行: $TOML"
fi

SHA=$(shasum -a 256 "$DIR/background.bmp" | cut -c1-16)
echo "ESP 上 background.bmp SHA256 前 16 位: $SHA"
echo "完成。重启进启动菜单即可看到效果；若图片损坏会自动回退纯黑，不影响三系统启动。"

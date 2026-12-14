#!/bin/bash
# 把 Mac 安装包装进安装盘（需求 003；2026-12-14 用户：“mac 能不能换成 dmg 安装包”，选“DMG 里放安装包”）。
# 产物：pkg 旁边同名的 .dmg（Meridian-Desk-<版本>-mac-arm64.dmg）。打开是一个带说明背景的窗口，里面一个「安装 Meridian Desk」，
# 双击走原来的 .pkg 安装流程；软件内更新仍用 .pkg，发布时两个都传（tools/release/publish.py）。为什么这样做见 packaging/mac/dmg/settings.py。
# 用法（Mac，主仓库根目录，激活 ~/md-build/venv 后）：tools/build/make_dmg.sh dist/Meridian-Desk-<版本>-mac-arm64.pkg
# package_mac.sh 打完 .pkg 会自动调；也能单独对已发布的 .pkg 补一个 DMG（安装包本身不变，版本号不用加）。
# 依赖：python3 里的 dmgbuild、pillow（pip install dmgbuild pillow），rsvg-convert（brew install librsvg）。
set -euo pipefail
cd "$(dirname "$0")/../.."
ROOT="$PWD"
# dmgbuild、pillow 装在激活的虚拟环境里；Homebrew 的 PATH 会把它自己的 python3 排到前面，所以先记下虚拟环境的
PY="${VIRTUAL_ENV:+$VIRTUAL_ENV/bin/python3}"; PY="${PY:-python3}"
eval "$(/opt/homebrew/bin/brew shellenv)"  # 单独跑（SSH 进来不是登录 shell）时 Homebrew 的 rsvg-convert 不在 PATH 里
PKG="${1:?用法：tools/build/make_dmg.sh <安装包 .pkg>}"
[ -f "$PKG" ] || { echo "没有 $PKG"; exit 1; }
"$PY" -c "import dmgbuild, PIL" 2>/dev/null || { echo "缺 dmgbuild 或 pillow：pip install dmgbuild pillow"; exit 1; }
command -v rsvg-convert >/dev/null || { echo "缺 rsvg-convert：brew install librsvg"; exit 1; }

DMG="${PKG%.pkg}.dmg"
VERSION="$(basename "$PKG" | sed -E 's/^Meridian-Desk-([0-9.]+)-.*/\1/')"
W="$ROOT/build/mac/dmg"
rm -rf "$W"; mkdir -p "$W"

# 背景：标志从 src/ui/meridian.svg 画，两种分辨率合成一张 tiff（访达按屏幕挑）
rsvg-convert -w 136 -h 136 "$ROOT/src/ui/meridian.svg" -o "$W/logo.png"
"$PY" packaging/mac/dmg/background.py "$W/logo.png" "$W"
tiffutil -cathidpicheck "$W/background.png" "$W/background@2x.png" -out "$W/background.tiff" 2>/dev/null

# 安装盘图标：用包里同一个 .icns（package_mac.sh 刚生成在 build/mac 下）；单独补 DMG 时现画一个
ICNS="$(find "$ROOT/build/mac/stage" -name meridian.icns -maxdepth 6 2>/dev/null | head -1)"
if [ -z "$ICNS" ]; then
  IS="$W/Meridian.iconset"; mkdir -p "$IS"
  { echo '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024"><g transform="translate(100 100) scale(20.6)">'
    sed -e '1d' -e '$d' "$ROOT/src/ui/meridian.svg"
    echo '</g></svg>'; } > "$W/meridian-mac.svg"
  for s in 16 32 128 256 512; do
    rsvg-convert -w $s -h $s "$W/meridian-mac.svg" -o "$IS/icon_${s}x${s}.png"
    rsvg-convert -w $((s * 2)) -h $((s * 2)) "$W/meridian-mac.svg" -o "$IS/icon_${s}x${s}@2x.png"
  done
  iconutil -c icns "$IS" -o "$W/meridian.icns"
  ICNS="$W/meridian.icns"
fi

rm -f "$DMG"
"$PY" -m dmgbuild -s packaging/mac/dmg/settings.py \
  -D pkg="$PKG" -D background="$W/background.tiff" -D icon="$ICNS" \
  "Meridian Desk $VERSION" "$DMG"
hdiutil verify "$DMG" >/dev/null
ls -la "$DMG"
shasum -a 256 "$DMG"
echo "DMG_OK"

#!/bin/bash
# Mac 编译前准备三个上游（需求 003 Mac 版；规范 docs/standards/upstream.md）：从官方仓库拉 upstream/PATCHES.md 里的基线标签，
# 再打上主仓库 upstream/patches/ 里的补丁。和 CI 没配私有分叉令牌时的做法一样，代码和分叉 onedesk 分支相同。
# 为什么不直接拉分叉：分叉是私有仓库，Mac 上没有 GitHub 凭据；补丁副本就在主仓库里，官方仓库公开可拉。
# 用法：tools/build/mac_upstreams.sh（在主仓库根目录运行；已拉过的会先删掉重拉，保证和补丁一致）。
set -euo pipefail
cd "$(dirname "$0")/../.."
root="$PWD"

fetch() {  # 名字 地址 标签 补丁目录 是否带子模块
  local name=$1 url=$2 tag=$3 patches=$4 subs=$5
  local dir="upstream/$name"
  echo "== $name $tag"
  rm -rf "$dir"
  git clone -q --depth 1 --branch "$tag" "$url" "$dir"
  if [ "$subs" = yes ]; then
    git -C "$dir" submodule update -q --init --recursive --depth 1
  fi
  if ls "$root/upstream/patches/$patches"/*.patch >/dev/null 2>&1; then
    git -C "$dir" -c user.name=meridiandesk -c user.email=build@localhost am -q --whitespace=nowarn "$root/upstream/patches/$patches"/*.patch
  fi
  git -C "$dir" log --oneline -1
}

fetch tailscale https://github.com/tailscale/tailscale.git v1.106.4 tailscale no
fetch sunshine https://github.com/SunshineStream/Sunshine.git v2026.914.233613 sunshine yes
fetch moonlight-qt https://github.com/moonlight-stream/moonlight-qt.git v6.2.0 moonlight-qt yes
echo "MAC_UPSTREAMS_OK"

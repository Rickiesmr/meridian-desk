#!/bin/bash
# 在编译用的 Mac 上建一个本地签名证书（需求 003 R-040），打包脚本用它代替临时签名（ad-hoc）。
# 为什么：临时签名的程序，系统的隐私授权（屏幕录制、辅助功能）按这一个版本的代码摘要记；每装一个新版本，
# 系统设置里的开关看着还开着，对新版本却不算数（2026-12-12 用户装 0.1.22 后辅助功能一直显示没授权）。
# 用同一张证书签，授权按“这个标识 + 这张证书”记，升级后不用重新授权。没有 Apple 开发者账号时这是能做到的最好办法；
# 有了账号后改用 Developer ID（MERIDIANDESK_MAC_SIGN_ID），这张本地证书就不用了。
# 证书和私钥放在单独的钥匙串文件里（不进登录钥匙串），钥匙串密码随机生成、存成只有本人能读的文件。
# 用法：tools/build/mac_local_signing.sh [目录，默认 ~/md-build/signing]；已建过就直接打印要设的环境变量。
set -euo pipefail
DIR="${1:-$HOME/md-build/signing}"
NAME="Meridian Desk Local Signing"
KC="$DIR/meridian-signing.keychain-db"
PASS_FILE="$DIR/keychain-pass"
mkdir -p "$DIR"; chmod 700 "$DIR"

if [ ! -f "$KC" ]; then
  OPENSSL="$(brew --prefix openssl@3)/bin/openssl"
  [ -f "$PASS_FILE" ] || { "$OPENSSL" rand -hex 24 > "$PASS_FILE"; chmod 600 "$PASS_FILE"; }
  T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
  cat > "$T/cert.cnf" <<EOF
[req]
distinguished_name = dn
x509_extensions = ext
prompt = no
[dn]
CN = $NAME
[ext]
basicConstraints = critical,CA:false
keyUsage = critical,digitalSignature
extendedKeyUsage = critical,codeSigning
EOF
  "$OPENSSL" req -x509 -newkey rsa:2048 -nodes -days 3650 -config "$T/cert.cnf" -keyout "$T/key.pem" -out "$T/cert.pem" 2>/dev/null
  P12PASS="$("$OPENSSL" rand -hex 16)"
  "$OPENSSL" pkcs12 -export -legacy -inkey "$T/key.pem" -in "$T/cert.pem" -name "$NAME" -out "$T/id.p12" -passout "pass:$P12PASS"
  security create-keychain -p "$(cat "$PASS_FILE")" "$KC"
  security set-keychain-settings "$KC"   # 不自动上锁：打包可能跑很久
  security import "$T/id.p12" -k "$KC" -P "$P12PASS" -T /usr/bin/codesign >&2
  # 允许 codesign 不弹窗使用私钥（SSH 里没人点“允许”）
  security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$(cat "$PASS_FILE")" "$KC" >/dev/null
  # create-keychain 会把它加进用户的钥匙串搜索列表，拿掉：只在打包时用 --keychain 指过去
  security list-keychains -d user -s $(security list-keychains -d user | tr -d '"' | grep -v "$KC")
fi
security unlock-keychain -p "$(cat "$PASS_FILE")" "$KC"
HASH="$(security find-certificate -c "$NAME" -Z "$KC" | awk '/SHA-1/{print $3}')"
echo "export MERIDIANDESK_MAC_SIGN_ID=$HASH MERIDIANDESK_MAC_SIGN_KEYCHAIN=$KC"

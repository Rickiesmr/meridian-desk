"""发布证书（D-09）的两件事，由开发者本人在自己电脑上运行；私钥从不进仓库，也不经过 AI。

  python tools/release/release_key.py new  [--out-dir 目录]
      生成一把 ECDSA P-256 私钥 + 10 年的自签名代码签名证书（D-09：固定自签名证书，Mac 的屏幕录制、
      辅助功能授权跟着证书走，换证书授权就失效，所以只生成一次）。
      写出：<out-dir>/onedesk-release.pfx（用你输入的密码加密，私钥只在这里）、
            packaging/release-key.pub（公钥，PKIX DER 的 base64，一行；要提交，stamp.py 把它编进组网服务）。
      已有 packaging/release-key.pub 时拒绝：公钥写死在已发布的程序里，换钥匙等于让老版本全部收不到更新
      （要换先出带新旧两个公钥的过渡版本，见 docs/system/runbook.md）。

  python tools/release/release_key.py sign update.json [--pfx 路径]
      用私钥对 update.json 的 SHA-256 做 ECDSA 签名（ASN.1 DER），写出 update.json.sig，
      再用 packaging/release-key.pub 验一遍——和组网服务 src/svc/update 的 Check 同一种算法，验不过不写文件。

  --pub 只给测试用（指向一次性测试钥匙的公钥文件），正式使用不要加。
"""
from __future__ import annotations

import argparse
import base64
import datetime
import getpass
import sys
from pathlib import Path

from cryptography import x509
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.serialization import pkcs12
from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID

ROOT = Path(__file__).resolve().parents[2]
PUB = ROOT / "packaging" / "release-key.pub"
DEFAULT_DIR = Path.home() / "onedesk-release"  # 用户电脑上已有的私钥目录，改代号时不搬（specs/004 R-405）
PFX_NAME = "onedesk-release.pfx"
SUBJECT = "OneDesk Release"  # 证书主题：Win 安装时“发布者”、Mac 钥匙串里看到的名字


def _password(confirm: bool) -> bytes:
    pw = getpass.getpass("给私钥文件设一个密码（输入时不显示）：" if confirm else "私钥文件的密码：")
    if confirm:
        if len(pw) < 12:
            raise SystemExit("密码至少 12 位：私钥文件丢了或被拷走，只有它挡着")
        if getpass.getpass("再输一遍：") != pw:
            raise SystemExit("两次不一样，没生成任何文件")
    return pw.encode("utf-8")


def _inside_repo(p: Path) -> bool:
    try:
        p.resolve().relative_to(ROOT)
        return True
    except ValueError:
        return False


def cmd_new(args: argparse.Namespace) -> None:
    pub_path = Path(args.pub) if args.pub else PUB
    out_dir = Path(args.out_dir)
    pfx = out_dir / PFX_NAME
    if _inside_repo(out_dir):
        raise SystemExit(f"私钥不能放在仓库里：{out_dir}")
    if pub_path.exists():
        raise SystemExit(f"{pub_path} 已存在，不重新生成（换钥匙会让已发布的版本收不到更新）")
    if pfx.exists():
        raise SystemExit(f"{pfx} 已存在，不覆盖")
    pw = _password(confirm=True)

    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, SUBJECT)])
    now = datetime.datetime.now(datetime.timezone.utc)
    cert = (
        x509.CertificateBuilder()
        .subject_name(name).issuer_name(name)
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - datetime.timedelta(days=1))
        .not_valid_after(now + datetime.timedelta(days=3650))  # 10 年：过期后签过的旧包照样能装，只是不能再签新的
        .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
        .add_extension(x509.KeyUsage(digital_signature=True, content_commitment=False, key_encipherment=False,
                                     data_encipherment=False, key_agreement=False, key_cert_sign=False,
                                     crl_sign=False, encipher_only=False, decipher_only=False), critical=True)
        .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.CODE_SIGNING]), critical=False)
        .sign(key, hashes.SHA256())
    )
    blob = pkcs12.serialize_key_and_certificates(
        SUBJECT.encode(), key, cert, None, serialization.BestAvailableEncryption(pw))
    spki = key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)

    out_dir.mkdir(parents=True, exist_ok=True)
    pfx.write_bytes(blob)
    pub_path.parent.mkdir(parents=True, exist_ok=True)
    pub_path.write_text(base64.b64encode(spki).decode() + "\n", encoding="utf-8", newline="\n")
    thumb = cert.fingerprint(hashes.SHA1()).hex().upper()
    print(f"私钥和证书：{pfx}（马上另存一份备份到 U 盘或密码管理器：丢了就再也发不了自动更新）")
    print(f"公钥：{pub_path}（提交进仓库）")
    print(f"证书指纹（打包签名用）：{thumb}")
    print("下一步：导入 Windows 证书库，供 signtool 用：")
    print(f'  certutil -user -p "<刚才的密码>" -importPFX "{pfx}" NoRoot')
    print(f"  然后打包前设：$env:MERIDIANDESK_SIGN_THUMBPRINT = \"{thumb}\"")


def _load_pub(path: Path) -> ec.EllipticCurvePublicKey:
    if not path.exists():
        raise SystemExit(f"没有 {path}：先运行 new")
    k = serialization.load_der_public_key(base64.b64decode(path.read_text(encoding="utf-8").strip()))
    if not isinstance(k, ec.EllipticCurvePublicKey):
        raise SystemExit(f"{path} 不是 ECDSA 公钥")
    return k


def cmd_sign(args: argparse.Namespace) -> None:
    manifest = Path(args.manifest)
    body = manifest.read_bytes()  # 原样字节：签完以后改一个空格签名就对不上（runbook）
    pub = _load_pub(Path(args.pub) if args.pub else PUB)
    key, _, _ = pkcs12.load_key_and_certificates(Path(args.pfx).read_bytes(), _password(confirm=False))
    if not isinstance(key, ec.EllipticCurvePrivateKey):
        raise SystemExit("私钥文件里不是 ECDSA 私钥")
    sig = key.sign(body, ec.ECDSA(hashes.SHA256()))  # 对 SHA-256 摘要签，DER 编码 = Go 的 ecdsa.VerifyASN1
    try:
        pub.verify(sig, body, ec.ECDSA(hashes.SHA256()))
    except InvalidSignature:
        raise SystemExit("签名和 packaging/release-key.pub 对不上：私钥文件不是这个仓库的发布证书，没写 .sig")
    out = manifest.with_name(manifest.name + ".sig")
    out.write_bytes(sig)
    print(f"已签名：{out}（和 {manifest.name} 一起上传，之后别再改 {manifest.name}）")


def main(argv: list[str] | None = None) -> None:
    ap = argparse.ArgumentParser(description="发布证书：生成（new）和签更新清单（sign）")
    sub = ap.add_subparsers(dest="cmd", required=True)
    n = sub.add_parser("new", help="生成私钥、自签名证书和 packaging/release-key.pub（只做一次）")
    n.add_argument("--out-dir", default=str(DEFAULT_DIR), help=f"私钥文件放哪（仓库外），默认 {DEFAULT_DIR}")
    n.add_argument("--pub", help=argparse.SUPPRESS)
    n.set_defaults(fn=cmd_new)
    s = sub.add_parser("sign", help="签 update.json，写出 update.json.sig")
    s.add_argument("manifest")
    s.add_argument("--pfx", default=str(DEFAULT_DIR / PFX_NAME))
    s.add_argument("--pub", help=argparse.SUPPRESS)
    s.set_defaults(fn=cmd_sign)
    args = ap.parse_args(argv)
    args.fn(args)


if __name__ == "__main__":
    sys.exit(main())

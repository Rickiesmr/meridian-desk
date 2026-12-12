// Package update 是自动更新（R-014，K-12；design.md 3e「自动更新」一行、单向门 U-8）。
//
// 发布页上放三样东西：清单 update.json、清单的签名 update.json.sig、各平台安装包。清单写新版本号、更新说明、
// 每个平台安装包的地址、大小和 SHA-256；签名是发布证书（D-09）那把 ECDSA P-256 私钥对清单原文的签名（ASN.1 DER）。
// 程序里写死发布证书公钥（release_key.go），所以：
//   - 伪造新版本：没有私钥签不出清单 → 验签不过；
//   - 拿旧的、签过名的清单回放成“新版本”（降级到有漏洞的旧版）：清单版本号必须大于当前版本；
//   - 换安装包：安装包的 SHA-256 写在签过名的清单里；
//   - 验完再换文件：下载到只有 SYSTEM / root 能写的目录，再用一个只读、不许别人写和删的句柄算哈希，
//     安装程序在这个句柄还开着时启动（Win：installer_windows.go）。
//
// 没有放弃 Authenticode / pkg 签名本身：安装包照样用发布证书签（打包脚本），Mac 的屏幕录制授权靠它保住（D-09）；
// 但程序里不解析 Authenticode（自签名证书过不了系统的信任链，自己解析 PKCS#7 代码多、易错），
// 由“清单签名 + 清单里的哈希”保证装的就是发布的那个文件。
package update

import (
	"bytes"
	"context"
	"crypto/ecdsa"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os"
	"path"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

// 错误码（src/protocol/errors.md「更新」）。界面按错误码显示中文。
var (
	ErrDisabled  = errors.New("UPDATE_DISABLED")  // 这个构建没有发布证书公钥或清单地址（开发构建），不检查更新
	ErrNoUpdate  = errors.New("UPDATE_NONE")      // 没有比本机新的版本
	ErrSignature = errors.New("UPDATE_SIGNATURE") // 清单签名不对
	ErrDowngrade = errors.New("UPDATE_DOWNGRADE") // 应用时清单版本不比本机新（ApplyUpdate 时才会遇到：检查时只当“没有新版本”）
	ErrHash      = errors.New("UPDATE_HASH")      // 下载的安装包和清单里的大小或 SHA-256 不一致
	ErrFetch     = errors.New("UPDATE_FETCH")     // 连不上发布页、下载中断
)

// Manifest 是发布页上的 update.json。
type Manifest struct {
	Version string          `json:"version"`
	Notes   string          `json:"notes"`
	Files   map[string]File `json:"files"` // win / mac
}

// File 是一个平台的安装包。
type File struct {
	URL    string `json:"url"`
	Size   int64  `json:"size"`
	SHA256 string `json:"sha256"`
}

// Options 是新建 Updater 的参数。
type Options struct {
	ManifestURL string // 清单地址；签名在同一地址加 .sig。有 Token 时是 GitHub API 的“最新发布”地址（github.go）
	// Token 是只读私有发布仓库的 GitHub 令牌（2026-12-11 用户定：发布仓库不公开，只让软件读）。空 = 清单地址公开可读。
	// 只读、只能看那一个仓库：被人从安装包里抠出来，也只能下载安装包，发不了假更新（清单要发布证书签名）。
	Token     string
	PublicKey string // 发布证书公钥（PKIX DER 的 base64）；空 = 不检查更新
	Current   string // 本机版本
	OS        string // win / mac：取清单里哪个安装包
	Dir       string // 下载目录；每次下载前删掉重建成只有 SYSTEM / root 能写（securedir_*.go）
	// PrepareDir 换掉“删掉重建成只有 SYSTEM / root 能写”：验收测试构建以普通用户身份跑，建了那样的目录自己也写不进去。
	PrepareDir func(dir string) error
	// AllowHTTP 只给验收测试构建：驱动在回环地址上用 http 扮演发布页。发布构建只认 https。
	AllowHTTP bool
	Client    *http.Client
	// Install 用已经校验过的安装包装新版本。f 是校验用的那个只读句柄，调用期间一直开着（别人改不了、删不了文件）。
	// 发布构建是 installer_*.go 的 RunInstaller；测试构建由入口程序换成假的。
	Install func(path string, f *os.File, version string) error
}

// Updater 检查和应用更新。并发安全：不存状态，每次都重新取清单。
type Updater struct {
	o   Options
	key *ecdsa.PublicKey
}

// New 建 Updater。公钥或清单地址为空时返回的 Updater 每次都回 ErrDisabled（开发构建）；公钥格式错是构建写错了，返回错误。
func New(o Options) (*Updater, error) {
	if o.Client == nil {
		o.Client = &http.Client{Timeout: 10 * time.Minute} // 安装包上百兆，慢网也要能下完；连接本身失败很快就报
	}
	u := &Updater{o: o}
	if o.PublicKey == "" || o.ManifestURL == "" {
		return u, nil
	}
	der, err := base64.StdEncoding.DecodeString(o.PublicKey)
	if err != nil {
		return nil, fmt.Errorf("发布证书公钥不是 base64: %w", err)
	}
	pub, err := x509.ParsePKIXPublicKey(der)
	if err != nil {
		return nil, fmt.Errorf("发布证书公钥: %w", err)
	}
	k, ok := pub.(*ecdsa.PublicKey)
	if !ok {
		return nil, errors.New("发布证书公钥不是 ECDSA")
	}
	u.key = k
	return u, nil
}

// Current 返回本机版本。
func (u *Updater) Current() string { return u.o.Current }

// Check 取清单并验签。有比本机新的版本时返回清单；没有时返回 ErrNoUpdate。
func (u *Updater) Check(ctx context.Context) (*Manifest, error) {
	m, _, err := u.check(ctx)
	return m, err
}

// check 同 Check，另外返回私有发布的文件表（文件名 → 下载地址，github.go）；公开清单时为 nil。
func (u *Updater) check(ctx context.Context) (*Manifest, map[string]string, error) {
	if u.key == nil {
		return nil, nil, ErrDisabled
	}
	manifestURL, sigURL := u.o.ManifestURL, u.o.ManifestURL+".sig"
	var assets map[string]string
	if u.o.Token != "" {
		var err error
		if assets, err = u.releaseAssets(ctx); err != nil {
			return nil, nil, err
		}
		manifestURL, sigURL = assets[manifestName], assets[manifestName+".sig"]
		if manifestURL == "" || sigURL == "" {
			return nil, nil, fmt.Errorf("%w: 最新发布里没有 %s 或它的签名", ErrFetch, manifestName)
		}
	}
	body, err := u.get(ctx, manifestURL, 1<<20)
	if err != nil {
		return nil, nil, err
	}
	sig, err := u.get(ctx, sigURL, 1<<10)
	if err != nil {
		return nil, nil, err
	}
	sum := sha256.Sum256(body)
	if !ecdsa.VerifyASN1(u.key, sum[:], sig) {
		return nil, nil, ErrSignature
	}
	var m Manifest
	if err := json.Unmarshal(body, &m); err != nil {
		return nil, nil, fmt.Errorf("%w: 清单格式: %v", ErrSignature, err) // 签过名却读不了：当作发布出错，不装
	}
	if Compare(m.Version, u.o.Current) <= 0 {
		return nil, nil, ErrNoUpdate
	}
	if _, ok := m.Files[u.o.OS]; !ok {
		return nil, nil, ErrNoUpdate // 这个版本没有本平台的安装包（比如只修了 Mac）
	}
	return &m, assets, nil
}

// Apply 下载、校验、安装新版本。成功返回时安装程序已经启动过（Win 上它随后会停掉并替换组网服务）。
func (u *Updater) Apply(ctx context.Context) error {
	m, assets, err := u.check(ctx)
	if errors.Is(err, ErrNoUpdate) {
		return ErrDowngrade
	}
	if err != nil {
		return err
	}
	f := m.Files[u.o.OS]
	src := f.URL
	if assets != nil {
		// 私有发布：清单里写的地址只用来认文件名，真正从同一个发布的文件表下载
		if src = assets[path.Base(f.URL)]; src == "" {
			return fmt.Errorf("%w: 最新发布里没有 %s", ErrFetch, path.Base(f.URL))
		}
	}
	if err := u.checkURL(src); err != nil {
		return err
	}
	prepare := u.o.PrepareDir
	if prepare == nil {
		prepare = secureDir
	}
	if err := prepare(u.o.Dir); err != nil {
		return fmt.Errorf("准备下载目录: %w", err)
	}
	path := filepath.Join(u.o.Dir, "meridiandesk-"+safeName(m.Version)+map[string]string{"win": ".msi", "mac": ".pkg"}[u.o.OS])
	if err := u.download(ctx, src, f.Size, path); err != nil {
		return err
	}
	h, err := openLocked(path)
	if err != nil {
		return err
	}
	defer h.Close()
	if err := verify(h, f); err != nil {
		return err
	}
	return u.o.Install(path, h, m.Version)
}

// verify 用同一个句柄从头读一遍，大小和 SHA-256 都要和清单一致。
func verify(h *os.File, f File) error {
	if _, err := h.Seek(0, io.SeekStart); err != nil {
		return err
	}
	s := sha256.New()
	n, err := io.Copy(s, h)
	if err != nil {
		return err
	}
	if n != f.Size || !strings.EqualFold(hex.EncodeToString(s.Sum(nil)), f.SHA256) {
		return ErrHash
	}
	_, err = h.Seek(0, io.SeekStart)
	return err
}

// download 把安装包写到 path（先写好再关，校验在重新打开的只读句柄上做）。超过清单写的大小就停，不会被塞满磁盘。
func (u *Updater) download(ctx context.Context, src string, size int64, path string) error {
	req, err := u.request(ctx, src, acceptFile)
	if err != nil {
		return err
	}
	resp, err := u.o.Client.Do(req)
	if err != nil {
		return fmt.Errorf("%w: %v", ErrFetch, err)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return fmt.Errorf("%w: %s", ErrFetch, resp.Status)
	}
	out, err := os.OpenFile(path, os.O_CREATE|os.O_TRUNC|os.O_WRONLY, 0o600)
	if err != nil {
		return err
	}
	_, err = io.Copy(out, io.LimitReader(resp.Body, size+1))
	if cerr := out.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		return fmt.Errorf("%w: %v", ErrFetch, err)
	}
	return nil
}

// get 取一个小文件（清单、签名），最多 limit 字节。
func (u *Updater) get(ctx context.Context, raw string, limit int64) ([]byte, error) {
	if err := u.checkURL(raw); err != nil {
		return nil, err
	}
	req, err := u.request(ctx, raw, acceptFile)
	if err != nil {
		return nil, err
	}
	resp, err := u.o.Client.Do(req)
	if err != nil {
		return nil, fmt.Errorf("%w: %v", ErrFetch, err)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil, fmt.Errorf("%w: %s %s", ErrFetch, raw, resp.Status)
	}
	var b bytes.Buffer
	if _, err := io.Copy(&b, io.LimitReader(resp.Body, limit)); err != nil {
		return nil, fmt.Errorf("%w: %v", ErrFetch, err)
	}
	return b.Bytes(), nil
}

// checkURL 只认 https（测试构建另外放行回环地址上的 http）。
func (u *Updater) checkURL(raw string) error {
	p, err := url.Parse(raw)
	if err != nil {
		return fmt.Errorf("%w: %v", ErrFetch, err)
	}
	if p.Scheme == "https" {
		return nil
	}
	if u.o.AllowHTTP && p.Scheme == "http" && (p.Hostname() == "127.0.0.1" || p.Hostname() == "localhost") {
		return nil
	}
	return fmt.Errorf("%w: 只从 https 地址下载：%s", ErrFetch, raw)
}

// Compare 比较两个“主.次.修订”版本号（后面可以跟 -dev 之类的后缀，比较时忽略）：a<b 为负，相等为 0，a>b 为正。
// 读不出的部分当 0：开发构建的 0.0.0-dev 比任何发布版本都旧。
func Compare(a, b string) int {
	pa, pb := parts(a), parts(b)
	for i := range pa {
		if pa[i] != pb[i] {
			if pa[i] < pb[i] {
				return -1
			}
			return 1
		}
	}
	return 0
}

func parts(v string) [3]int {
	var out [3]int
	core, _, _ := strings.Cut(v, "-")
	core, _, _ = strings.Cut(core, "+")
	for i, s := range strings.SplitN(core, ".", 3) {
		n, err := strconv.Atoi(s)
		if err != nil {
			break
		}
		out[i] = n
	}
	return out
}

// safeName 把版本号里文件名不能用的字符换掉（清单签过名，这里只防写错）。
func safeName(v string) string {
	return strings.Map(func(r rune) rune {
		if r >= '0' && r <= '9' || r >= 'a' && r <= 'z' || r >= 'A' && r <= 'Z' || r == '.' || r == '-' {
			return r
		}
		return '_'
	}, v)
}

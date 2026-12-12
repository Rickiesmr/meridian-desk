// update 的单元测试：清单验签、防降级、换包、只认 https、校验句柄锁住文件（R-014、单向门 U-8）。
package update

import (
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/sha256"
	"crypto/x509"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

// release 扮演发布页：用 key 签清单，安装包内容是 pkg。
type release struct {
	key      *ecdsa.PrivateKey
	manifest []byte
	sig      []byte
	pkg      []byte
}

func newKey(t *testing.T) *ecdsa.PrivateKey {
	k, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
	if err != nil {
		t.Fatal(err)
	}
	return k
}

func pubB64(t *testing.T, k *ecdsa.PrivateKey) string {
	der, err := x509.MarshalPKIXPublicKey(&k.PublicKey)
	if err != nil {
		t.Fatal(err)
	}
	return base64.StdEncoding.EncodeToString(der)
}

func (r *release) publish(t *testing.T, base, version string, pkg []byte) {
	sum := sha256.Sum256(pkg)
	m := Manifest{Version: version, Notes: "修好了声音", Files: map[string]File{
		"win": {URL: base + "/pkg", Size: int64(len(pkg)), SHA256: hex.EncodeToString(sum[:])}}}
	body, _ := json.Marshal(m)
	h := sha256.Sum256(body)
	sig, err := ecdsa.SignASN1(rand.Reader, r.key, h[:])
	if err != nil {
		t.Fatal(err)
	}
	r.manifest, r.sig, r.pkg = body, sig, pkg
}

func (r *release) ServeHTTP(w http.ResponseWriter, q *http.Request) {
	switch q.URL.Path {
	case "/update.json":
		w.Write(r.manifest)
	case "/update.json.sig":
		w.Write(r.sig)
	case "/pkg":
		w.Write(r.pkg)
	default:
		http.NotFound(w, q)
	}
}

type fixture struct {
	rel       *release
	srv       *httptest.Server
	installed []byte
	u         *Updater
}

func setup(t *testing.T, current string) *fixture {
	f := &fixture{rel: &release{key: newKey(t)}}
	f.srv = httptest.NewServer(f.rel)
	t.Cleanup(f.srv.Close)
	dir := filepath.Join(t.TempDir(), "update")
	u, err := New(Options{ManifestURL: f.srv.URL + "/update.json", PublicKey: pubB64(t, f.rel.key), Current: current, OS: "win",
		Dir: dir, AllowHTTP: true, PrepareDir: func(d string) error { os.RemoveAll(d); return os.Mkdir(d, 0o700) },
		Install: func(path string, h *os.File, _ string) error {
			b, err := io.ReadAll(h)
			f.installed = b
			return err
		}})
	if err != nil {
		t.Fatal(err)
	}
	f.u = u
	return f
}

func TestCheckFindsNewerVersion(t *testing.T) {
	f := setup(t, "0.1.0")
	f.rel.publish(t, f.srv.URL, "0.2.0", []byte("新安装包"))
	m, err := f.u.Check(context.Background())
	if err != nil || m.Version != "0.2.0" || m.Notes != "修好了声音" {
		t.Fatalf("Check = %+v, %v", m, err)
	}
}

func TestCheckSameOrOlderIsNoUpdate(t *testing.T) {
	for _, v := range []string{"0.1.0", "0.0.9", "0.1"} {
		f := setup(t, "0.1.0")
		f.rel.publish(t, f.srv.URL, v, []byte("x"))
		if _, err := f.u.Check(context.Background()); !errors.Is(err, ErrNoUpdate) {
			t.Errorf("发布 %s、本机 0.1.0：Check 应回 ErrNoUpdate，得到 %v", v, err)
		}
	}
}

func TestForgedManifestRejected(t *testing.T) {
	f := setup(t, "0.1.0")
	f.rel.publish(t, f.srv.URL, "9.9.9", []byte("后门"))
	f.rel.key = newKey(t) // 别人的私钥签的
	f.rel.publish(t, f.srv.URL, "9.9.9", []byte("后门"))
	if _, err := f.u.Check(context.Background()); !errors.Is(err, ErrSignature) {
		t.Fatalf("别的私钥签的清单应回 ErrSignature，得到 %v", err)
	}
	if err := f.u.Apply(context.Background()); !errors.Is(err, ErrSignature) || f.installed != nil {
		t.Fatalf("Apply 应拒绝且不安装，得到 %v，装了 %q", err, f.installed)
	}
}

func TestTamperedManifestBodyRejected(t *testing.T) {
	f := setup(t, "0.1.0")
	f.rel.publish(t, f.srv.URL, "0.2.0", []byte("x"))
	f.rel.manifest = []byte(string(f.rel.manifest[:len(f.rel.manifest)-1]) + " }")
	if _, err := f.u.Check(context.Background()); !errors.Is(err, ErrSignature) {
		t.Fatalf("改过的清单应回 ErrSignature，得到 %v", err)
	}
}

func TestApplyInstallsVerifiedPackage(t *testing.T) {
	f := setup(t, "0.1.0")
	f.rel.publish(t, f.srv.URL, "0.2.0", []byte("新安装包"))
	if err := f.u.Apply(context.Background()); err != nil {
		t.Fatal(err)
	}
	if string(f.installed) != "新安装包" {
		t.Fatalf("装的内容 %q", f.installed)
	}
}

func TestApplySwappedPackageRejected(t *testing.T) {
	f := setup(t, "0.1.0")
	f.rel.publish(t, f.srv.URL, "0.2.0", []byte("新安装包"))
	f.rel.pkg = []byte("换掉的包") // 清单没变，下载到的文件变了（同样长度也不行）
	if err := f.u.Apply(context.Background()); !errors.Is(err, ErrHash) || f.installed != nil {
		t.Fatalf("应回 ErrHash 且不安装，得到 %v", err)
	}
	f.rel.pkg = []byte("新安装包加长了")
	if err := f.u.Apply(context.Background()); !errors.Is(err, ErrHash) {
		t.Fatalf("更长的包应回 ErrHash，得到 %v", err)
	}
}

func TestNoPackageForThisOS(t *testing.T) {
	f := setup(t, "0.1.0")
	f.u.o.OS = "mac" // 清单里只有 Win 的包（比如这一版只修了 Win）
	f.rel.publish(t, f.srv.URL, "0.2.0", []byte("新安装包"))
	if _, err := f.u.Check(context.Background()); !errors.Is(err, ErrNoUpdate) {
		t.Fatalf("没有本平台的包：Check 应回 ErrNoUpdate，得到 %v", err)
	}
	if err := f.u.Apply(context.Background()); !errors.Is(err, ErrDowngrade) || f.installed != nil {
		t.Fatalf("没有本平台的包：Apply 应回 ErrDowngrade 且不安装，得到 %v", err)
	}
}

func TestDownloadStopsAtManifestSize(t *testing.T) {
	f := setup(t, "0.1.0")
	f.rel.publish(t, f.srv.URL, "0.2.0", []byte("新安装包"))
	f.rel.pkg = make([]byte, 4<<20) // 发布页（或中间人）塞来 4 MB：只写到清单写的大小多 1 字节就停，不会把磁盘塞满
	if err := f.u.Apply(context.Background()); !errors.Is(err, ErrHash) || f.installed != nil {
		t.Fatalf("超大的包应回 ErrHash 且不安装，得到 %v", err)
	}
	st, err := os.Stat(filepath.Join(f.u.o.Dir, "meridiandesk-0.2.0.msi"))
	if err != nil || st.Size() > int64(len("新安装包"))+1 {
		t.Fatalf("下载的文件应在清单大小 +1 处截断，得到 %v，%v", st, err)
	}
}

func TestApplyRefusesDowngrade(t *testing.T) {
	f := setup(t, "0.2.0")
	f.rel.publish(t, f.srv.URL, "0.1.0", []byte("旧的有漏洞的版本"))
	if err := f.u.Apply(context.Background()); !errors.Is(err, ErrDowngrade) || f.installed != nil {
		t.Fatalf("应回 ErrDowngrade 且不安装，得到 %v", err)
	}
}

func TestOnlyHTTPS(t *testing.T) {
	f := setup(t, "0.1.0")
	f.u.o.AllowHTTP = false
	f.rel.publish(t, f.srv.URL, "0.2.0", []byte("x"))
	if _, err := f.u.Check(context.Background()); !errors.Is(err, ErrFetch) {
		t.Fatalf("发布构建应拒绝 http，得到 %v", err)
	}
	f.u.o.AllowHTTP = true
	f.u.o.ManifestURL = "http://example.com/update.json"
	if _, err := f.u.Check(context.Background()); !errors.Is(err, ErrFetch) {
		t.Fatalf("测试构建也只放行回环地址的 http，得到 %v", err)
	}
}

func TestDisabledWithoutKey(t *testing.T) {
	u, err := New(Options{ManifestURL: "https://example.com/update.json", Current: "0.1.0", OS: "win"})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := u.Check(context.Background()); !errors.Is(err, ErrDisabled) {
		t.Fatalf("没有公钥的构建应回 ErrDisabled，得到 %v", err)
	}
}

// 校验用的句柄开着时，别人改不了、删不了安装包（Win 的 FILE_SHARE_READ；Unix 靠目录权限，不测）。
func TestLockedHandleBlocksWritesOnWindows(t *testing.T) {
	if runtime.GOOS != "windows" {
		t.Skip("只有 Win 有强制的共享锁")
	}
	p := filepath.Join(t.TempDir(), "a.msi")
	if err := os.WriteFile(p, []byte("x"), 0o600); err != nil {
		t.Fatal(err)
	}
	h, err := openLocked(p)
	if err != nil {
		t.Fatal(err)
	}
	defer h.Close()
	if w, err := os.OpenFile(p, os.O_WRONLY, 0); err == nil {
		w.Close()
		t.Fatal("句柄开着时还能写")
	}
	if err := os.Remove(p); err == nil {
		t.Fatal("句柄开着时还能删")
	}
	r, err := os.Open(p) // 安装程序只读打开要能成功
	if err != nil {
		t.Fatalf("只读打开应当可以: %v", err)
	}
	r.Close()
}

func TestCompare(t *testing.T) {
	cases := []struct {
		a, b string
		want int
	}{
		{"0.2.0", "0.1.0", 1}, {"0.1.0", "0.1.0", 0}, {"0.1.9", "0.2.0", -1}, {"1.0.0", "0.99.99", 1},
		{"0.10.0", "0.9.0", 1}, {"0.0.0-dev", "0.1.0", -1}, {"0.2.0+dirty", "0.2.0", 0}, {"0.2", "0.2.0", 0},
	}
	for _, c := range cases {
		if got := Compare(c.a, c.b); got != c.want {
			t.Errorf("Compare(%q, %q) = %d，应为 %d", c.a, c.b, got, c.want)
		}
	}
}

// privateRelease 扮演私有发布仓库的 GitHub API：没带对令牌回 404（GitHub 对私有仓库就是这样），
// 带对了给“最新发布”的文件表，文件按 API 地址、Accept: application/octet-stream 下载。
type privateRelease struct {
	rel   *release
	token string
	base  string
	asked []string // 收到的请求路径
}

func (p *privateRelease) ServeHTTP(w http.ResponseWriter, q *http.Request) {
	p.asked = append(p.asked, q.URL.Path)
	if q.Header.Get("Authorization") != "Bearer "+p.token {
		http.NotFound(w, q)
		return
	}
	files := map[string][]byte{"update.json": p.rel.manifest, "update.json.sig": p.rel.sig, "Meridian-Desk-0.2.0-win-x64.msi": p.rel.pkg}
	if q.URL.Path == "/repos/o/r/releases/latest" {
		var assets []map[string]string
		for name := range files {
			assets = append(assets, map[string]string{"name": name, "url": p.base + "/assets/" + name,
				"browser_download_url": "https://github.com/o/r/releases/download/v0.2.0/" + name})
		}
		json.NewEncoder(w).Encode(map[string]any{"assets": assets})
		return
	}
	if q.Header.Get("Accept") != "application/octet-stream" {
		http.Error(w, "要 octet-stream", http.StatusUnsupportedMediaType)
		return
	}
	if b, ok := files[filepath.Base(q.URL.Path)]; ok {
		w.Write(b)
		return
	}
	http.NotFound(w, q)
}

// R-028：私有发布仓库，用只读令牌经 GitHub API 取清单、签名和安装包；清单里的地址只认文件名。
func TestPrivateReleaseWithToken(t *testing.T) {
	f := setup(t, "0.1.0")
	p := &privateRelease{rel: f.rel, token: "只读令牌"}
	srv := httptest.NewServer(p)
	t.Cleanup(srv.Close)
	p.base = srv.URL
	f.rel.publish(t, "https://github.com/o/r/releases/download/v0.2.0", "0.2.0", []byte("私有发布的安装包"))
	f.rel.manifest, f.rel.sig = resign(t, f.rel, "Meridian-Desk-0.2.0-win-x64.msi")
	f.u.o.ManifestURL = srv.URL + "/repos/o/r/releases/latest"
	f.u.o.Token = "只读令牌"
	if err := f.u.Apply(context.Background()); err != nil {
		t.Fatal(err)
	}
	if string(f.installed) != "私有发布的安装包" {
		t.Fatalf("装的内容 %q", f.installed)
	}
	f.u.o.Token = "错的令牌"
	if _, err := f.u.Check(context.Background()); !errors.Is(err, ErrFetch) {
		t.Fatalf("令牌不对应当是连不上发布页，得到 %v", err)
	}
}

// resign 把清单里 win 安装包的地址换成 GitHub 浏览器下载地址（真实发布里就是这样写），重新签名。
func resign(t *testing.T, r *release, name string) ([]byte, []byte) {
	var m Manifest
	if err := json.Unmarshal(r.manifest, &m); err != nil {
		t.Fatal(err)
	}
	w := m.Files["win"]
	w.URL = "https://github.com/o/r/releases/download/v0.2.0/" + name
	m.Files["win"] = w
	body, _ := json.Marshal(m)
	h := sha256.Sum256(body)
	sig, err := ecdsa.SignASN1(rand.Reader, r.key, h[:])
	if err != nil {
		t.Fatal(err)
	}
	return body, sig
}

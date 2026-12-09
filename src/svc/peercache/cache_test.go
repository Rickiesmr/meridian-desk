// 对端缓存的读写（K-02，data-dictionary.md「peers.json」）。
package peercache

import (
	"os"
	"path/filepath"
	"testing"
	"time"
)

var t0 = time.Date(2026, 12, 9, 8, 0, 0, 0, time.UTC)

func TestSurvivesRestart(t *testing.T) {
	path := filepath.Join(t.TempDir(), "peers.json")
	c, err := Load(path)
	if err != nil {
		t.Fatal(err)
	}
	e := Entry{NodeID: "n1", InstallID: "i1", Name: "办公室电脑", OS: "mac", FileVault: true, LastSeen: t0}
	if err := c.Put(e); err != nil {
		t.Fatal(err)
	}
	if err := c.Seen("n1", t0.Add(time.Hour)); err != nil {
		t.Fatal(err)
	}
	again, err := Load(path)
	if err != nil {
		t.Fatal(err)
	}
	got, ok := again.Get("n1")
	e.LastSeen = t0.Add(time.Hour)
	if !ok || got != e {
		t.Fatalf("重启后读到 %+v，想要 %+v", got, e)
	}
}

func TestSeenNeverGoesBack(t *testing.T) {
	c, _ := Load("")
	_ = c.Put(Entry{NodeID: "n1", LastSeen: t0})
	_ = c.Seen("n1", t0.Add(-time.Hour))
	_ = c.Seen("n2", t0) // 没缓存的节点不新建
	if e, _ := c.Get("n1"); !e.LastSeen.Equal(t0) {
		t.Fatalf("上次在线被改早了：%v", e.LastSeen)
	}
	if _, ok := c.Get("n2"); ok {
		t.Fatal("没握手过的节点不该进缓存")
	}
}

func TestCorruptFileGivesEmptyCache(t *testing.T) {
	path := filepath.Join(t.TempDir(), "peers.json")
	_ = os.WriteFile(path, []byte("{坏"), 0o600)
	c, err := Load(path)
	if err == nil || c == nil {
		t.Fatal("文件损坏要报错，同时给一个能用的空缓存")
	}
	if err := c.Put(Entry{NodeID: "n1"}); err != nil {
		t.Fatal(err)
	}
}

func TestNewerVersionIsReadOnly(t *testing.T) {
	path := filepath.Join(t.TempDir(), "peers.json")
	orig := []byte(`{"schema_version": 9, "peers": [{"node_id": "n1", "name": "新版写的"}]}`)
	_ = os.WriteFile(path, orig, 0o600)
	c, err := Load(path)
	if err != nil {
		t.Fatal(err)
	}
	if e, ok := c.Get("n1"); !ok || e.Name != "新版写的" {
		t.Fatal("新版本的文件也要能读")
	}
	_ = c.Put(Entry{NodeID: "n2"})
	if b, _ := os.ReadFile(path); string(b) != string(orig) {
		t.Fatal("新版本写的文件被改了")
	}
}

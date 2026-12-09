// trust.json 已配对 iPhone 存取的单测（R-019，K-11）。
package pairing

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
)

// 改 paired_phones 时 trust.json 里别的模块的字段（总是允许名单，K-06）原样保留；重启后名单还在（R-014 更新不丢配对）。
func TestPhonesKeepOtherFieldsAndSurviveReload(t *testing.T) {
	path := filepath.Join(t.TempDir(), "trust.json")
	other := `{"schema_version":1,"always_allow":[{"person_id":"42","display_name":"bob","since":"2026-12-01T00:00:00Z"}]}`
	if err := os.WriteFile(path, []byte(other), 0o600); err != nil {
		t.Fatal(err)
	}
	p, err := LoadPhones(path)
	if err != nil {
		t.Fatal(err)
	}
	a := Phone{ID: "a", Name: "iPhone", SHA256: "aa", PersonID: "1", PairedAt: "2026-12-09T00:00:00Z"}
	if err := p.Add(a); err != nil {
		t.Fatal(err)
	}
	// 同一张证书再配对一次（Moonlight 里删了重加）替换旧的
	a2 := a
	a2.ID, a2.Name = "b", "iPhone 15"
	if err := p.Add(a2); err != nil {
		t.Fatal(err)
	}
	again, err := LoadPhones(path)
	if err != nil {
		t.Fatal(err)
	}
	if got := again.List(); len(got) != 1 || got[0].ID != "b" {
		t.Fatalf("重读后 %+v", got)
	}
	var raw map[string]json.RawMessage
	b, _ := os.ReadFile(path)
	if err := json.Unmarshal(b, &raw); err != nil || len(raw["always_allow"]) == 0 {
		t.Fatalf("always_allow 丢了：%s", b)
	}
	if _, ok, _ := again.Remove("b"); !ok {
		t.Fatal("取消配对没找到")
	}
	if _, found := again.ByFingerprint("aa"); found {
		t.Fatal("取消后还认得这张证书")
	}
}

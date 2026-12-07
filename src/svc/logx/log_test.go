// 日志轮转的单元测试。
package logx

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestRotatesAtLimit(t *testing.T) {
	p := filepath.Join(t.TempDir(), "svc.log")
	r, err := OpenRotating(p, 100)
	if err != nil {
		t.Fatal(err)
	}
	line := []byte(strings.Repeat("x", 60) + "\n")
	r.Write(line)
	r.Write(line) // 超过 100，先轮转
	r.Close()
	cur, _ := os.ReadFile(p)
	old, err := os.ReadFile(p + ".1")
	if err != nil || len(cur) != len(line) || len(old) != len(line) {
		t.Fatalf("当前 %d 字节，旧文件 %d 字节，%v", len(cur), len(old), err)
	}
}

func TestJSONOutput(t *testing.T) {
	var b strings.Builder
	New(&b).Info("推流进程已拉起", "pid", 42)
	if !strings.Contains(b.String(), `"msg":"推流进程已拉起"`) || !strings.Contains(b.String(), `"pid":42`) {
		t.Fatalf("不是预期的 JSON：%s", b.String())
	}
}

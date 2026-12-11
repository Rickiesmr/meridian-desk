// R-031：文件名清洗和块检查的边界（整条链路在验收 T-R031-1/2）。
package node

import (
	"strings"
	"testing"
)

func TestFileName(t *testing.T) {
	cases := map[string]string{
		"报价单.pdf": "报价单.pdf", `C:\Users\a\b.txt`: "b.txt", "../../etc/passwd": "passwd", "a.txt:secret": "a.txt_secret",
		"x<y>|z?.doc": "x_y__z_.doc", "名字. . ": "名字", "..": "文件", "": "文件", "a\x00b": "a_b",
	}
	for in, want := range cases {
		if got := fileName(in); got != want {
			t.Errorf("fileName(%q) = %q，应为 %q", in, got, want)
		}
	}
	long := fileName(strings.Repeat("字", 100)) // 300 字节
	if len(long) > fileNameMax || !strings.HasPrefix(strings.Repeat("字", 100), long) {
		t.Errorf("长名字没在字符边界上截到 %d 字节内：%d", fileNameMax, len(long))
	}
}

func TestCheckChunk(t *testing.T) {
	cases := []struct {
		size, off uint64
		n         int
		last      bool
		want      string
	}{
		{10, 0, 10, true, ""},
		{10, 0, 4, false, ""},
		{10, 4, 6, false, "TRANSFER_BROKEN"}, // 到头了却没标最后一块
		{10, 8, 4, true, "TRANSFER_BROKEN"},  // 越界
		{FileLimit + 1, 0, 0, false, "FILE_TOO_LARGE"},
		{FileLimit, 0, ChunkLimit + 1, false, "FILE_TOO_LARGE"},
		{0, 0, 0, true, ""}, // 空文件：一块、零字节、最后一块
	}
	for _, c := range cases {
		if got := checkChunk(c.size, c.off, c.n, c.last); got != c.want {
			t.Errorf("checkChunk(%d,%d,%d,%v) = %q，应为 %q", c.size, c.off, c.n, c.last, got, c.want)
		}
	}
}

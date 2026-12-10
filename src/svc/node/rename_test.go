// R-027：名字检查的边界（空白、63 个字）。
package node

import (
	"strings"
	"testing"
)

func TestCheckName(t *testing.T) {
	cases := []struct{ in, want, code string }{
		{"  客厅电脑 ", "客厅电脑", ""},
		{"   ", "", "NAME_EMPTY"},
		{strings.Repeat("长", 63), strings.Repeat("长", 63), ""},
		{strings.Repeat("长", 64), "", "NAME_TOO_LONG"},
	}
	for _, c := range cases {
		got, code := checkName(c.in)
		if got != c.want || code != c.code {
			t.Errorf("checkName(%q) = %q, %q；要 %q, %q", c.in, got, code, c.want, c.code)
		}
	}
}

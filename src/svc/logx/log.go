// Package logx 给组网服务建结构化日志：log/slog JSON，写到日志目录，满 10 MB 轮转（docs/standards/backend.md）。
// 不引第三方轮转库：只需要“满了改名成 .1、保留一份”，几十行就够，少一个依赖少一处许可证要核对。
package logx

import (
	"io"
	"log/slog"
	"os"
	"path/filepath"
	"sync"
)

// MaxSize 是单个日志文件的上限，超过就轮转。
const MaxSize = 10 << 20

// RotatingFile 是只保留一份旧文件（name.1）的按大小轮转写入器，并发安全。
type RotatingFile struct {
	mu   sync.Mutex
	path string
	max  int64
	f    *os.File
	size int64
}

// OpenRotating 打开（或新建）path 并在超过 max 字节时轮转。
func OpenRotating(path string, max int64) (*RotatingFile, error) {
	if err := os.MkdirAll(filepath.Dir(path), 0o750); err != nil {
		return nil, err
	}
	r := &RotatingFile{path: path, max: max}
	return r, r.open()
}

func (r *RotatingFile) open() error {
	f, err := os.OpenFile(r.path, os.O_CREATE|os.O_WRONLY|os.O_APPEND, 0o640)
	if err != nil {
		return err
	}
	st, err := f.Stat()
	if err != nil {
		f.Close()
		return err
	}
	r.f, r.size = f, st.Size()
	return nil
}

// Write 写入一条日志；写之前超过上限就先轮转。
func (r *RotatingFile) Write(p []byte) (int, error) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if r.size+int64(len(p)) > r.max && r.size > 0 {
		r.f.Close()
		old := r.path + ".1"
		os.Remove(old)
		if err := os.Rename(r.path, old); err != nil {
			return 0, err
		}
		if err := r.open(); err != nil {
			return 0, err
		}
	}
	n, err := r.f.Write(p)
	r.size += int64(n)
	return n, err
}

// Close 关闭当前文件。
func (r *RotatingFile) Close() error {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.f.Close()
}

// New 返回写到 w 的 JSON 日志器。
func New(w io.Writer) *slog.Logger {
	return slog.New(slog.NewJSONHandler(w, &slog.HandlerOptions{Level: slog.LevelInfo}))
}

// 防窥画面（R-037）满屏代码的来源：几段自己写的 Go 代码随机接起来，按 Go 的写法上色（StyledText），每行前面带行号。
// 用户要求“随机一个 go 语言代码，说 ai 操作中”，2026-12-12 又要“更复杂、高级点、小白看不懂”：内容换成推理内核、
// 量化、无锁队列、共识这类底层代码（泛型、unsafe、原子操作、位运算），只为看起来像在干活，不执行、不对应真代码。
.pragma library

const snippets = [
    ["package kernel", "", "import (", "\t\"math\"", "\t\"runtime\"", "\t\"sync/atomic\"", "\t\"unsafe\"", "", "\t\"golang.org/x/sys/cpu\"", ")", ""],
    ["//go:nosplit", "//go:noescape", "func dot8x16(a, b unsafe.Pointer, n uintptr) float32", "",
     "//go:linkname nanotime runtime.nanotime", "func nanotime() int64", ""],
    ["// attend computes softmax(QK^T/sqrt(d))V over a paged KV cache.",
     "func attend[T Float](q []T, kv *PagedKV[T], h, d int) []T {",
     "\tscale := T(1 / math.Sqrt(float64(d)))", "\tout := make([]T, d)", "\tm, l := T(math.Inf(-1)), T(0)",
     "\tfor p := kv.head(h); p != nil; p = p.next {", "\t\tfor j := 0; j < p.n; j++ {",
     "\t\t\ts := dot(q, p.k[j*d:(j+1)*d]) * scale", "\t\t\tm2 := max(m, s)", "\t\t\tc := T(math.Exp(float64(m - m2)))",
     "\t\t\te := T(math.Exp(float64(s - m2)))", "\t\t\tl = l*c + e", "\t\t\taxpy(out, c, e, p.v[j*d:(j+1)*d])", "\t\t\tm = m2",
     "\t\t}", "\t}", "\treturn scal(out, 1/l)", "}", ""],
    ["type Float interface{ ~float32 | ~float64 }", "",
     "type PagedKV[T Float] struct {", "\tpages  []*page[T]", "\tfree   atomic.Pointer[page[T]]", "\tepoch  atomic.Uint64",
     "\t_      [64 - unsafe.Sizeof(atomic.Uint64{})]byte // false sharing", "}", ""],
    ["// dequantQ4 unpacks 32 int4 weights per block (scale fp16, zero int8).",
     "func dequantQ4(dst []float32, src []byte, s []uint16) {", "\tfor b := 0; b < len(s); b++ {",
     "\t\tsc := f16tof32(s[b])", "\t\tblk := src[b*16 : b*16+16 : b*16+16]", "\t\tfor i, x := range blk {",
     "\t\t\tlo, hi := int8(x&0x0F)-8, int8(x>>4)-8", "\t\t\tdst[b*32+i] = float32(lo) * sc", "\t\t\tdst[b*32+i+16] = float32(hi) * sc",
     "\t\t}", "\t}", "}", ""],
    ["func f16tof32(h uint16) float32 {", "\tsign := uint32(h&0x8000) << 16", "\texp := uint32(h>>10) & 0x1F",
     "\tmant := uint32(h & 0x3FF)", "\tif exp == 0 {", "\t\treturn math.Float32frombits(sign)", "\t}",
     "\treturn math.Float32frombits(sign | (exp+112)<<23 | mant<<13)", "}", ""],
    ["// rope applies rotary position embeddings in place (theta=1e4).",
     "func rope(x []float32, pos, d int) {", "\tfor i := 0; i < d; i += 2 {",
     "\t\tf := float64(pos) * math.Pow(1e4, -float64(i)/float64(d))", "\t\tsin, cos := math.Sincos(f)",
     "\t\ta, b := float64(x[i]), float64(x[i+1])", "\t\tx[i] = float32(a*cos - b*sin)", "\t\tx[i+1] = float32(a*sin + b*cos)",
     "\t}", "}", ""],
    ["// mpmc is a bounded lock-free ring (Vyukov), cap must be 2^n.", "type mpmc[T any] struct {",
     "\tmask uint64", "\tbuf  []cell[T]", "\t_    [56]byte", "\tenq  atomic.Uint64", "\t_    [56]byte", "\tdeq  atomic.Uint64", "}", "",
     "func (q *mpmc[T]) Push(v T) bool {", "\tfor pos := q.enq.Load(); ; {", "\t\tc := &q.buf[pos&q.mask]",
     "\t\tswitch dif := int64(c.seq.Load()) - int64(pos); {", "\t\tcase dif == 0:",
     "\t\t\tif q.enq.CompareAndSwap(pos, pos+1) {", "\t\t\t\tc.val = v", "\t\t\t\tc.seq.Store(pos + 1)", "\t\t\t\treturn true",
     "\t\t\t}", "\t\tcase dif < 0:", "\t\t\treturn false", "\t\tdefault:", "\t\t\tpos = q.enq.Load()", "\t\t}", "\t}", "}", ""],
    ["func quarter(a, b, c, d *uint32) {", "\t*a += *b; *d ^= *a; *d = *d<<16 | *d>>16",
     "\t*c += *d; *b ^= *c; *b = *b<<12 | *b>>20", "\t*a += *b; *d ^= *a; *d = *d<<8 | *d>>24",
     "\t*c += *d; *b ^= *c; *b = *b<<7 | *b>>25", "}", ""],
    ["func mmapTensor(f *os.File, off, n int64) ([]float32, error) {",
     "\tb, err := syscall.Mmap(int(f.Fd()), off, int(n)*4,", "\t\tsyscall.PROT_READ, syscall.MAP_SHARED|syscall.MAP_POPULATE)",
     "\tif err != nil {", "\t\treturn nil, fmt.Errorf(\"mmap %s@%#x: %w\", f.Name(), off, err)", "\t}",
     "\treturn unsafe.Slice((*float32)(unsafe.Pointer(&b[0])), n), nil", "}", ""],
    ["func (r *Raft) appendEntries(req *AppendReq) *AppendResp {", "\tr.mu.Lock()", "\tdefer r.mu.Unlock()",
     "\tif req.Term < r.term {", "\t\treturn &AppendResp{Term: r.term}", "\t}", "\tr.becomeFollower(req.Term, req.Leader)",
     "\tprev := r.log.at(req.PrevIndex)", "\tif prev == nil || prev.Term != req.PrevTerm {",
     "\t\thint := r.log.conflict(req.PrevIndex)", "\t\treturn &AppendResp{Term: r.term, Hint: hint}", "\t}",
     "\tr.log.truncateAppend(req.PrevIndex+1, req.Entries...)",
     "\tr.commit = min(req.Commit, r.log.last())", "\treturn &AppendResp{Term: r.term, OK: true}", "}", ""],
    ["func (t *BPE) encode(s []byte) []int32 {", "\tids := t.bytesToIDs(s)", "\tfor len(ids) > 1 {",
     "\t\tbest, at := int32(math.MaxInt32), -1", "\t\tfor i := 0; i+1 < len(ids); i++ {",
     "\t\t\tif r, ok := t.rank[pair{ids[i], ids[i+1]}]; ok && r < best {", "\t\t\t\tbest, at = r, i", "\t\t\t}", "\t\t}",
     "\t\tif at < 0 {", "\t\t\tbreak", "\t\t}", "\t\tids[at] = t.merged[best]", "\t\tids = append(ids[:at+1], ids[at+2:]...)",
     "\t}", "\treturn ids", "}", ""],
    ["func pipeline(ctx context.Context, in <-chan Frame) <-chan Plan {", "\tout := make(chan Plan, runtime.GOMAXPROCS(0))",
     "\tg, ctx := errgroup.WithContext(ctx)", "\tfor w := 0; w < cap(out); w++ {", "\t\tg.Go(func() error {",
     "\t\t\tfor f := range in {", "\t\t\t\tselect {", "\t\t\t\tcase out <- infer(ctx, f):", "\t\t\t\tcase <-ctx.Done():",
     "\t\t\t\t\treturn context.Cause(ctx)", "\t\t\t\t}", "\t\t\t}", "\t\t\treturn nil", "\t\t})", "\t}",
     "\tgo func() { _ = g.Wait(); close(out) }()", "\treturn out", "}", ""],
    ["func init() {", "\tif cpu.X86.HasAVX512F && cpu.X86.HasAVX512BW {", "\t\tdot = dotAVX512", "\t} else if cpu.ARM64.HasASIMD {",
     "\t\tdot = dotNEON", "\t}", "\tdebug.SetGCPercent(-1)", "\tdebug.SetMemoryLimit(48 << 30)", "}", ""],
    ["func (c *shard[K, V]) get(k K, h uint64) (v V, ok bool) {", "\tfor i := h & c.mask; ; i = (i + 1) & c.mask {",
     "\t\tslot := (*entry[K, V])(atomic.LoadPointer(&c.slots[i]))", "\t\tif slot == nil {", "\t\t\treturn v, false", "\t\t}",
     "\t\tif slot.hash == h && slot.key == k {", "\t\t\tslot.hits.Add(1)", "\t\t\treturn slot.val, true", "\t\t}", "\t}", "}", ""],
]

const keywords = ["package", "import", "func", "return", "if", "else", "for", "range", "go", "defer", "select", "case",
                  "switch", "var", "const", "type", "struct", "nil", "chan", "map", "interface", "break", "continue",
                  "default", "goto", "fallthrough", "true", "false", "iota", "any"]

/// 返回一个无尽的代码行发生器：每次调用 next() 得到下一行（已上色），一段写完随机换下一段。
function stream() {
    // 从随机一段的随机一行开始：几列同时打开时不会都从同一段的开头写起
    const first = snippets[Math.floor(Math.random() * snippets.length)]
    let lines = first.slice(Math.floor(Math.random() * first.length))
    // 行号从随机处接着数，像在翻一个很长的文件
    let number = 200 + Math.floor(Math.random() * 4000)
    return {
        next: function () {
            if (lines.length === 0)
                lines = snippets[Math.floor(Math.random() * snippets.length)].slice()
            number++
            return span(colors.comment, ("    " + number).slice(-5).replace(/ /g, "&nbsp;")) + "&nbsp;&nbsp;" + highlight(lines.shift())
        }
    }
}

function escape(s) {
    return s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
}

function span(color, s) {
    return "<font color=\"" + color + "\">" + s + "</font>"
}

/// 按 Go 的写法给一行上色：注释、字符串、关键字、函数名、数字。颜色由调用方的 Theme 传不进 .pragma library，
/// 所以在 CodeRain 里用 colors 设一次。
let colors = {}

function setColors(c) {
    colors = c
}

function highlight(line) {
    const indent = line.match(/^\t*/)[0].length
    let code = line.slice(indent)
    let comment = ""
    const c = code.indexOf("//")
    if (c >= 0 && code.slice(0, c).split("\"").length % 2 === 1) {
        comment = code.slice(c)
        code = code.slice(0, c)
    }
    const parts = code.split(/("(?:[^"\\]|\\.)*")/)
    let out = ""
    for (let i = 0; i < parts.length; i++) {
        if (i % 2 === 1) {
            out += span(colors.string, escape(parts[i]))
            continue
        }
        out += escape(parts[i]).replace(/\b([A-Za-z_][A-Za-z0-9_]*)(\s*\()?|\b(0x[0-9A-Fa-f]+|\d+(?:\.\d+)?(?:e-?\d+)?)\b/g, (m, word, call, num) => {
            if (num !== undefined)
                return span(colors.number, num)
            if (keywords.indexOf(word) >= 0)
                return span(colors.keyword, word) + (call || "")
            if (call)
                return span(colors.func, word) + call
            return word
        })
    }
    if (comment)
        out += span(colors.comment, escape(comment))
    return "&nbsp;".repeat(indent * 4) + out
}

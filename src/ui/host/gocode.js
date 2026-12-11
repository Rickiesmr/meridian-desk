// 防窥画面（R-037）满屏代码的来源：几段自己写的 Go 代码随机接起来，按 Go 的写法上色（StyledText）。
// 用户要求“随机一个 go 语言代码，说 ai 操作中”：内容是一个假想的“AI 操作电脑”的程序，只为看起来像在干活，不执行、不对应真代码。
.pragma library

const snippets = [
    ["package agent", "", "import (", "\t\"context\"", "\t\"errors\"", "\t\"fmt\"", "\t\"log\"", "\t\"time\"", ")", ""],
    ["// Step 让模型看一眼屏幕，决定下一步做什么。", "func (a *Agent) Step(ctx context.Context) (Action, error) {",
     "\tframe, err := a.screen.Capture(ctx)", "\tif err != nil {", "\t\treturn Action{}, fmt.Errorf(\"capture: %w\", err)", "\t}",
     "\tplan := a.model.Plan(ctx, frame, a.goal)", "\tif len(plan.Steps) == 0 {", "\t\treturn Action{Kind: Done}, nil", "\t}",
     "\treturn plan.Steps[0], nil", "}", ""],
    ["type Action struct {", "\tKind   Kind", "\tX, Y   int", "\tText   string", "\tReason string // 为什么这么做，写进日志", "}", ""],
    ["func (a *Agent) Run(ctx context.Context) error {", "\tticker := time.NewTicker(200 * time.Millisecond)", "\tdefer ticker.Stop()",
     "\tfor {", "\t\tselect {", "\t\tcase <-ctx.Done():", "\t\t\treturn ctx.Err()", "\t\tcase <-ticker.C:", "\t\t}",
     "\t\tact, err := a.Step(ctx)", "\t\tif err != nil {", "\t\t\treturn err", "\t\t}", "\t\tif act.Kind == Done {", "\t\t\treturn nil",
     "\t\t}", "\t\ta.input.Apply(act)", "\t}", "}", ""],
    ["// observe 把屏幕切成小块，只把变了的送去识别。", "func observe(prev, cur Frame) []Region {", "\tvar changed []Region",
     "\tfor i := range cur.Tiles {", "\t\tif cur.Tiles[i].Hash != prev.Tiles[i].Hash {", "\t\t\tchanged = append(changed, cur.Tiles[i].Region)",
     "\t\t}", "\t}", "\treturn changed", "}", ""],
    ["var ErrUnsure = errors.New(\"not confident enough, asking again\")", "", "const (", "\tmaxRetries = 3",
     "\tthreshold  = 0.82", ")", ""],
    ["func (m *Model) Plan(ctx context.Context, f Frame, goal string) Plan {", "\tprompt := buildPrompt(goal, f.Text(), m.history)",
     "\tfor try := 0; try < maxRetries; try++ {", "\t\tout, score := m.infer(ctx, prompt)", "\t\tif score >= threshold {",
     "\t\t\tm.history = append(m.history, out)", "\t\t\treturn parsePlan(out)", "\t\t}", "\t}", "\treturn Plan{}", "}", ""],
    ["func (in *Input) Apply(a Action) {", "\tswitch a.Kind {", "\tcase Click:", "\t\tin.mouse.Move(a.X, a.Y)",
     "\t\tin.mouse.Click(Left)", "\tcase Type:", "\t\tfor _, r := range a.Text {", "\t\t\tin.keyboard.Press(r)",
     "\t\t\ttime.Sleep(12 * time.Millisecond)", "\t\t}", "\tcase Scroll:", "\t\tin.mouse.Wheel(a.Y)", "\t}", "}", ""],
    ["go func() {", "\tfor ev := range watcher.Events {", "\t\tlog.Printf(\"window %q changed\", ev.Title)", "\t\tagent.Notify(ev)",
     "\t}", "}()", ""],
]

const keywords = ["package", "import", "func", "return", "if", "else", "for", "range", "go", "defer", "select", "case",
                  "switch", "var", "const", "type", "struct", "nil", "chan", "map", "interface", "break", "continue"]

/// 返回一个无尽的代码行发生器：每次调用 next() 得到下一行（已上色），一段写完随机换下一段。
function stream() {
    // 从随机一段的随机一行开始：几列同时打开时不会都从同一段的开头写起
    const first = snippets[Math.floor(Math.random() * snippets.length)]
    let lines = first.slice(Math.floor(Math.random() * first.length))
    return {
        next: function () {
            if (lines.length === 0)
                lines = snippets[Math.floor(Math.random() * snippets.length)].slice()
            return highlight(lines.shift())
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
        out += escape(parts[i]).replace(/\b([A-Za-z_][A-Za-z0-9_]*)(\s*\()?|\b(\d+(?:\.\d+)?)\b/g, (m, word, call, num) => {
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

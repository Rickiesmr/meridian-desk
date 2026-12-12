// R-020–R-026: interactive MSI UI. Windows Installer owns the transaction and sends its progress records.
// The look follows the approved prototype (specs/002-Windows安装与品牌体验/prototype/index.html): gradient step rail,
// rounded cards, pill buttons, path preview card and a switch, light and dark. Stock Win32 controls (square grey
// buttons, segmented progress bar) were rejected in the 0.1.2 field test, so everything is painted with GDI+. The
// buttons stay real child windows (owner-drawn) so Tab, Enter, Space, Esc and screen readers keep working.
#include "install_paths.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>

namespace {
namespace gp = Gdiplus;
constexpr UINT beginInstall = WM_APP + 1;
constexpr UINT progressChanged = WM_APP + 2;
constexpr UINT installFinished = WM_APP + 3;
constexpr UINT installProblem = WM_APP + 4;
constexpr UINT detailsChanged = WM_APP + 5;
enum Control { browse = 101, back, next, cancel, launchApp, toggle };

// Layout in 96-DPI pixels; the client area matches the prototype's window proportions.
constexpr int clientW = 760, clientH = 470, railW = 236, contentX = 276, contentW = 444;
constexpr int cardY = 100, cardH = 86;  // the autostart card; clicking anywhere on it toggles the switch

struct Palette {
    gp::Color text, muted, line, panel, sidebar, glass, accent, accentInk, selected, warn;
};
gp::Color rgb(UINT hex) { return gp::Color(255, (hex >> 16) & 0xff, (hex >> 8) & 0xff, hex & 0xff); }
// Same values as the prototype's :root and [data-theme="dark"].
const Palette lightPalette{rgb(0x1d1d1f), rgb(0x4d5666), rgb(0xd5ddec), rgb(0xffffff), rgb(0xf1f4fa), rgb(0xf7f9ff),
                           rgb(0x0066d6), rgb(0xffffff), rgb(0xdceaff), rgb(0x9f5300)};
const Palette darkPalette{rgb(0xf5f5f7), rgb(0xc3cde0), rgb(0x43516a), rgb(0x253047), rgb(0x222c40), rgb(0x1e283b),
                          rgb(0x98bcff), rgb(0x13223c), rgb(0x2b4164), rgb(0xff9f0a)};

struct Wizard {
    std::wstring folder;
    std::wstring note;     // why the last folder picked was not used, shown under 更改位置… (replaces a message box)
    std::wstring productCode;
    std::wstring error;
    bool autostart = true;
    bool approved = false;
    bool upgrade = false;
    bool animate = true;
    std::atomic<bool> cancelled{false};
    bool succeeded = false;
    bool statusReceived = false;
    int step = 0;
    int total = 0;
    int done = 0;
    int increment = 0;
    bool backwards = false;
    bool fatal = false;
    HANDLE input = nullptr;
    HWND window = nullptr;
    HWND choose = nullptr;
    HWND toggler = nullptr;
    HWND previous = nullptr;
    HWND primary = nullptr;
    HWND dismiss = nullptr;
    int progress = 0;      // 0–1000, from Windows Installer progress records
    int hovered = 0;       // control id under the mouse
    float enter = 1.f;     // page entrance: 0 → 1 (short fade and rise, skipped when animations are off)
    bool rollingBack = false;
    const Palette* colors = &lightPalette;
    HICON mark = nullptr;
    HICON cardMark = nullptr;
    UINT dpi = 96;
    // R-034 安装明细。Windows Installer 的线程写、界面线程画，所以用锁护着；界面只在收到 detailsChanged 时重画
    mutable std::mutex detailLock;
    std::deque<std::wstring> finished;  // 做完的步骤，最近的在最后
    std::wstring current;               // 正在做的步骤（用户看得懂的中文）
    std::wstring currentAction;         // 它对应的 Windows Installer 动作名，决定动作数据（文件名等）要不要显示
    std::wstring detail;                // 正在复制的文件、正在启动的服务
    std::atomic<bool> repaintQueued{false};
};

Wizard* active = nullptr;
std::thread uiThread;
HINSTANCE module = nullptr;

int px(const Wizard& wizard, int value) { return MulDiv(value, wizard.dpi, 96); }
float pf(const Wizard& wizard, float value) { return value * wizard.dpi / 96.f; }
gp::Color fade(const gp::Color& c, float alpha) {
    return gp::Color(static_cast<BYTE>(c.GetA() * std::clamp(alpha, 0.f, 1.f)), c.GetR(), c.GetG(), c.GetB());
}
gp::Color mix(const gp::Color& a, const gp::Color& b, float t) {
    auto m = [t](BYTE x, BYTE y) { return static_cast<BYTE>(x + (y - x) * t); };
    return gp::Color(255, m(a.GetR(), b.GetR()), m(a.GetG(), b.GetG()), m(a.GetB(), b.GetB()));
}

void roundedRect(gp::Graphics& g, gp::RectF r, float radius, const gp::Color& fill, const gp::Color* border = nullptr) {
    radius = std::min({radius, r.Width / 2, r.Height / 2});
    const float d = radius * 2;
    gp::GraphicsPath path;
    path.AddArc(r.X, r.Y, d, d, 180, 90);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    path.CloseFigure();
    gp::SolidBrush brush(fill);
    g.FillPath(&brush, &path);
    if (border) {
        gp::Pen pen(*border, 1.f);
        g.DrawPath(&pen, &path);
    }
}

// Microsoft YaHei UI covers both Latin and CJK; GDI+ does no font fallback, so one family for all text.
void label(const Wizard& w, gp::Graphics& g, const wchar_t* s, gp::RectF box, float size, bool bold, const gp::Color& c,
           gp::StringAlignment align = gp::StringAlignmentNear, gp::StringAlignment valign = gp::StringAlignmentNear,
           bool ellipsisPath = false) {
    gp::FontFamily family(L"Microsoft YaHei UI");
    gp::Font font(&family, pf(w, size), bold ? gp::FontStyleBold : gp::FontStyleRegular, gp::UnitPixel);
    gp::StringFormat format;
    format.SetAlignment(align);
    format.SetLineAlignment(valign);
    if (ellipsisPath) {
        format.SetTrimming(gp::StringTrimmingEllipsisPath);
        format.SetFormatFlags(gp::StringFormatFlagsNoWrap);
    }
    gp::SolidBrush brush(c);
    g.DrawString(s, -1, &font, box, &format, &brush);
}

gp::RectF box(const Wizard& w, float x, float y, float width, float height) {
    return gp::RectF(pf(w, x), pf(w, y), pf(w, width), pf(w, height));
}

const wchar_t* autostartHint(const Wizard& w) {
    return w.autostart ? L"开机后在后台就绪，随时可以接受远控。" : L"开机后要先在本机打开应用，才能接受远控。";
}

void paintRail(const Wizard& w, gp::Graphics& g, float height) {
    const Palette& c = *w.colors;
    const float rail = pf(w, railW);
    gp::SolidBrush sidebar(c.sidebar);
    g.FillRectangle(&sidebar, 0.f, 0.f, rail, height);
    // The prototype's gradient from the selection tint to the sidebar colour, gone by 56 % of the height. The brush
    // rectangle is one pixel larger than the fill: GDI+ tiles gradients and would otherwise repeat a sliver at the edge.
    const gp::RectF tinted(0.f, 0.f, rail, height * 0.56f);
    gp::LinearGradientBrush tint(gp::RectF(-1.f, -1.f, rail + 2.f, tinted.Height + 2.f), c.selected, c.sidebar, 70.f);
    g.FillRectangle(&tint, tinted);
    gp::Pen edge(c.line, 1.f);
    g.DrawLine(&edge, rail - 0.5f, 0.f, rail - 0.5f, height);
    label(w, g, L"Meridian Desk", box(w, 68, 24, 160, 36), 15, true, c.text, gp::StringAlignmentNear, gp::StringAlignmentCenter);
    constexpr const wchar_t* steps[]{L"安装位置", L"启动选项", L"安装", L"完成"};
    for (int i = 0; i < 4; ++i) {
        const float y = 92.f + i * 44.f;
        const bool current = i == w.step;
        if (current) roundedRect(g, box(w, 14, y, railW - 28, 38), pf(w, 11), c.selected);
        const auto circle = box(w, 25, y + 8, 22, 22);
        if (current) {
            gp::SolidBrush dot(c.accent);
            g.FillEllipse(&dot, circle);
        } else {
            gp::Pen ring(c.line, 1.f);
            g.DrawEllipse(&ring, circle);
        }
        const wchar_t number[2]{static_cast<wchar_t>(L'1' + i), 0};
        label(w, g, number, circle, 12, current, current ? c.accentInk : c.muted, gp::StringAlignmentCenter, gp::StringAlignmentCenter);
        label(w, g, steps[i], box(w, 58, y, railW - 72, 38), 14.5f, current, current ? c.text : c.muted,
              gp::StringAlignmentNear, gp::StringAlignmentCenter);
    }
}

// R-034：Windows Installer 动作名 → 安装明细里的步骤名。没列的动作（内部计算、登记 GUID 这类）不显示：
// 用户只需要知道“在干嘛”，不需要几十个英文动作名。几个相邻动作说的是同一件事时用同一个名字，明细里只占一行。
// GenerateScript 是 Windows Installer 先把要做的事排成脚本（这时还没动文件），真正执行时每个动作会再来一次。
struct StepName {
    const wchar_t* action;
    const wchar_t* text;
};
constexpr StepName stepNames[]{
    {L"AppSearch", L"检查这台电脑"}, {L"FindRelatedProducts", L"检查这台电脑"}, {L"LaunchConditions", L"检查这台电脑"},
    {L"ResolveOptions", L"确认安装位置和启动选项"}, {L"CostInitialize", L"计算需要的磁盘空间"},
    {L"FileCost", L"计算需要的磁盘空间"}, {L"CostFinalize", L"计算需要的磁盘空间"},
    {L"InstallValidate", L"检查要替换的文件"}, {L"RemoveExistingProducts", L"卸载旧版本"},
    {L"InstallInitialize", L"准备安装"}, {L"GenerateScript", L"准备安装"},
    {L"StopServices", L"停止后台服务"}, {L"DeleteServices", L"移除旧的后台服务"},
    {L"RemoveRegistryValues", L"清理旧的设置"}, {L"RemoveShortcuts", L"移除旧的快捷方式"},
    {L"RemoveFiles", L"移除旧文件"}, {L"RemoveFolders", L"移除旧文件"}, {L"CreateFolders", L"创建安装文件夹"},
    {L"SecureInstallFolder", L"检查安装位置的权限"}, {L"InstallFiles", L"复制程序文件"},
    {L"WriteRegistryValues", L"写入安装信息"}, {L"InstallServices", L"登记后台服务"},
    {L"ConfigureAutoStart", L"设置开机自启"}, {L"StartServices", L"启动后台服务"},
    {L"CreateShortcuts", L"创建快捷方式"}, {L"RegisterUser", L"登记到“已安装的应用”"},
    {L"RegisterProduct", L"登记到“已安装的应用”"}, {L"PublishFeatures", L"登记到“已安装的应用”"},
    {L"PublishProduct", L"登记到“已安装的应用”"}, {L"InstallFinalize", L"完成安装"},
    {L"Rollback", L"撤销本次更改"},
};

const wchar_t* stepName(const std::wstring& action) {
    // WiX 的“结束正在运行的程序”动作名带平台后缀（Wix4CloseApplications_X64）；它同时检查官方 Tailscale 客户端
    if (action.rfind(L"Wix4CloseApplications", 0) == 0) return L"检查正在运行的程序";
    for (const auto& s : stepNames)
        if (action == s.action) return s.text;
    return nullptr;
}

// 这些动作的动作数据第 1 栏是文件名、服务名或快捷方式名，值得显示；其他动作的是注册表路径或英文说明，不显示
bool showsDetail(const std::wstring& action) {
    for (const wchar_t* a : {L"InstallFiles", L"RemoveFiles", L"StopServices", L"StartServices", L"InstallServices",
                             L"DeleteServices", L"CreateShortcuts", L"RemoveShortcuts"})
        if (action == a) return true;
    return false;
}

constexpr size_t finishedShown = 3;  // 卡片里放得下 3 行做完的 + 当前一步和它的文件名

void queueRepaint(Wizard& w) {
    // 复制文件时动作数据一秒几十条，只在上一次重画已经做了之后再排一次
    if (w.window && !w.repaintQueued.exchange(true)) PostMessageW(w.window, detailsChanged, 0, 0);
}

/// 一个动作开始：认识的就成为“当前一步”，上一步挪进做完的列表。在 Windows Installer 的线程上调。
void noteAction(Wizard& w, const std::wstring& action) {
    const wchar_t* text = stepName(action);
    if (!text) return;
    {
        std::lock_guard lock(w.detailLock);
        if (w.current != text) {
            if (!w.current.empty()) w.finished.push_back(w.current);
            // 同一步后来又做了一次（先排脚本、再执行）：只留最新的位置，免得明细里出现两行一样的
            w.finished.erase(std::remove(w.finished.begin(), w.finished.end(), std::wstring(text)), w.finished.end());
            while (w.finished.size() > finishedShown) w.finished.pop_front();
            w.current = text;
        }
        w.currentAction = action;
        w.detail.clear();
    }
    queueRepaint(w);
}

/// 当前动作的动作数据第 1 栏（文件名等）。在 Windows Installer 的线程上调。
void noteDetail(Wizard& w, std::wstring data) {
    const auto bar = data.find(L'|');  // 文件表里的名字是“短名|长名”
    if (bar != std::wstring::npos) data = data.substr(bar + 1);
    {
        std::lock_guard lock(w.detailLock);
        if (!showsDetail(w.currentAction) || w.detail == data) return;
        w.detail = std::move(data);
    }
    queueRepaint(w);
}

void checkMark(gp::Graphics& g, gp::RectF r, const gp::Color& c, float width) {
    // 画出来的勾：微软雅黑里没有 ✓，GDI+ 又不换字体，写字符会变成方框
    gp::Pen pen(c, width);
    pen.SetLineJoin(gp::LineJoinRound);
    pen.SetStartCap(gp::LineCapRound);
    pen.SetEndCap(gp::LineCapRound);
    const gp::PointF points[]{{r.X + r.Width * 0.18f, r.Y + r.Height * 0.52f}, {r.X + r.Width * 0.42f, r.Y + r.Height * 0.76f},
                              {r.X + r.Width * 0.84f, r.Y + r.Height * 0.26f}};
    g.DrawLines(&pen, points, 3);
}

// 进度条下面的“安装明细”卡片：做完的步骤打勾（灰），当前一步加粗带圆点，下面一行是正在处理的文件
void paintDetails(const Wizard& w, gp::Graphics& g) {
    const Palette& c = *w.colors;
    std::deque<std::wstring> finished;
    std::wstring current, detail;
    {
        std::lock_guard lock(w.detailLock);
        finished = w.finished;
        current = w.current;
        detail = w.detail;
    }
    const float x = contentX, top = 214;
    roundedRect(g, box(w, x, top, contentW, 176), pf(w, 16), c.sidebar, &c.line);
    label(w, g, L"安装明细", box(w, x + 18, top + 12, 200, 20), 12.5f, false, c.muted);
    float y = top + 38;
    for (const auto& step : finished) {
        checkMark(g, box(w, x + 18, y + 4, 16, 16), c.accent, pf(w, 1.8f));
        label(w, g, step.c_str(), box(w, x + 42, y, contentW - 60, 24), 13.5f, false, c.muted, gp::StringAlignmentNear,
              gp::StringAlignmentCenter, true);
        y += 24;
    }
    gp::SolidBrush dot(c.accent);
    g.FillEllipse(&dot, box(w, x + 22, y + 8, 8, 8));
    label(w, g, current.empty() ? L"正在准备…" : current.c_str(), box(w, x + 42, y, contentW - 60, 24), 14, true, c.text,
          gp::StringAlignmentNear, gp::StringAlignmentCenter, true);
    if (!detail.empty())
        label(w, g, detail.c_str(), box(w, x + 42, y + 24, contentW - 60, 22), 12.5f, false, c.muted,
              gp::StringAlignmentNear, gp::StringAlignmentCenter, true);
}

void paintPage(const Wizard& w, gp::Graphics& g) {
    const Palette& c = *w.colors;
    const float a = w.enter, rise = (1.f - w.enter) * 5.f;  // prototype: opacity 0 → 1, translateY 5px → 0
    constexpr const wchar_t* titles[]{L"选择安装位置", L"启动选项", L"正在安装", L"安装完成"};
    const wchar_t* title = w.step == 3 && !w.succeeded ? L"安装未完成" : titles[w.step];
    label(w, g, title, box(w, contentX, 38 + rise, contentW, 48), 30, true, fade(c.text, a));
    const float x = contentX;
    if (w.step == 0) {
        label(w, g, w.upgrade ? L"升级会沿用已有的安装位置。" : L"选择一个父目录，安装程序会在里面建 Meridian Desk 文件夹。",
              box(w, x, 96 + rise, contentW, 48), 14.5f, false, fade(c.muted, a));
        roundedRect(g, box(w, x, 158 + rise, contentW, 76), pf(w, 16), fade(c.selected, a));
        label(w, g, L"最终安装位置", box(w, x + 16, 170 + rise, contentW - 32, 20), 12.5f, false, fade(c.muted, a));
        label(w, g, w.folder.c_str(), box(w, x + 16, 194 + rise, contentW - 32, 28), 15, true, fade(c.text, a),
              gp::StringAlignmentNear, gp::StringAlignmentNear, true);
        if (!w.note.empty()) label(w, g, w.note.c_str(), box(w, x, 302 + rise, contentW, 64), 13, false, fade(c.warn, a));
    } else if (w.step == 1) {
        const gp::Color line = fade(c.line, a);
        roundedRect(g, box(w, x, cardY + rise, contentW, cardH), pf(w, 16), fade(c.sidebar, a), &line);
        label(w, g, L"开机自启", box(w, x + 18, cardY + 16 + rise, 300, 24), 15, true, fade(c.text, a));
        label(w, g, autostartHint(w), box(w, x + 18, cardY + 44 + rise, contentW - 110, 30), 13.5f, false, fade(c.muted, a));
        roundedRect(g, box(w, x, 200 + rise, contentW, 56), pf(w, 16), fade(c.sidebar, a), &line);
        label(w, g, L"安装后在桌面创建 Meridian Desk 快捷方式。", box(w, x + 18, 200 + rise, contentW - 36, 56), 14, false,
              fade(c.muted, a), gp::StringAlignmentNear, gp::StringAlignmentCenter);
    } else if (w.step == 2) {
        label(w, g, w.rollingBack ? L"正在撤销本次更改，请稍候…" : L"正在部署程序和本机服务，下面是正在做的步骤。",
              box(w, x, 96 + rise, contentW, 48), 14.5f, false, fade(c.muted, a));
        roundedRect(g, box(w, x, 168, contentW, 8), pf(w, 4), c.selected);
        const float filled = contentW * std::clamp(w.progress, 0, 1000) / 1000.f;
        if (filled > 1) roundedRect(g, box(w, x, 168, std::max(filled, 8.f), 8), pf(w, 4), c.accent);
        wchar_t percent[8]{};
        wsprintfW(percent, L"%d%%", w.progress / 10);
        label(w, g, percent, box(w, x, 184, contentW, 22), 13, false, c.muted, gp::StringAlignmentFar);
        paintDetails(w, g);
    } else {
        const wchar_t* body = w.succeeded ? L"现在可以打开 Meridian Desk，也可以稍后从桌面启动。"
                              : w.error.empty() ? L"未能完成安装。你可以关闭向导，查看 Windows Installer 的提示。" : w.error.c_str();
        label(w, g, body, box(w, x, 96 + rise, contentW, 56), 14.5f, false, fade(c.muted, a));
        if (w.succeeded) {
            const gp::Color line = fade(c.line, a);
            roundedRect(g, box(w, x, 164 + rise, contentW, 72), pf(w, 16), fade(c.sidebar, a), &line);
            label(w, g, L"Meridian Desk", box(w, x + 74, 178 + rise, 300, 22), 15, true, fade(c.text, a));
            label(w, g, L"桌面快捷方式已创建", box(w, x + 74, 202 + rise, 300, 20), 13, false, fade(c.muted, a));
        }
    }
}

// Paints the whole client area off-screen, then copies it, so WM_PAINT and WM_PRINTCLIENT (used by the fade-in) match.
void paintClient(Wizard& w, HDC target) {
    RECT area{};
    GetClientRect(w.window, &area);
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap = CreateCompatibleBitmap(target, area.right, area.bottom);
    auto old = SelectObject(dc, bitmap);
    {
        gp::Graphics g(dc);
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(gp::PixelOffsetModeHalf);
        g.SetTextRenderingHint(gp::TextRenderingHintClearTypeGridFit);
        g.Clear(w.colors->glass);
        paintRail(w, g, static_cast<float>(area.bottom));
        paintPage(w, g);
    }
    // Icons go through GDI so their alpha channel is kept.
    if (w.mark) DrawIconEx(dc, px(w, 22), px(w, 24), w.mark, px(w, 36), px(w, 36), 0, nullptr, DI_NORMAL);
    if (w.step == 3 && w.succeeded && w.cardMark && w.enter >= 1.f)
        DrawIconEx(dc, px(w, contentX + 18), px(w, 180), w.cardMark, px(w, 40), px(w, 40), 0, nullptr, DI_NORMAL);
    BitBlt(target, 0, 0, area.right, area.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

void drawButton(Wizard& w, const DRAWITEMSTRUCT& item) {
    const Palette& c = *w.colors;
    const int width = item.rcItem.right - item.rcItem.left, height = item.rcItem.bottom - item.rcItem.top;
    HDC dc = CreateCompatibleDC(item.hDC);
    HBITMAP bitmap = CreateCompatibleBitmap(item.hDC, width, height);
    auto old = SelectObject(dc, bitmap);
    {
        gp::Graphics g(dc);
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(gp::PixelOffsetModeHalf);
        g.SetTextRenderingHint(gp::TextRenderingHintClearTypeGridFit);
        const int id = static_cast<int>(item.CtlID);
        g.Clear(id == toggle ? c.sidebar : c.glass);  // what lies behind the button: the autostart card or the page
        const bool hover = w.hovered == id, pressed = item.itemState & ODS_SELECTED;
        const bool focus = (item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT);
        const bool disabled = item.itemState & ODS_DISABLED;
        const gp::RectF full(1.5f, 1.5f, width - 3.f, height - 3.f);
        if (id == toggle) {
            const gp::RectF track(pf(w, 3), pf(w, 3), width - pf(w, 6), height - pf(w, 6));
            roundedRect(g, track, track.Height / 2, w.autostart ? c.accent : mix(c.line, c.muted, hover ? 0.25f : 0.f));
            const float knob = track.Height - pf(w, 4);
            const float kx = w.autostart ? track.GetRight() - knob - pf(w, 2) : track.X + pf(w, 2);
            gp::SolidBrush white(gp::Color(255, 255, 255, 255));
            g.FillEllipse(&white, kx, track.Y + pf(w, 2), knob, knob);
        } else {
            const bool main = id == next;
            gp::Color fill = main ? c.accent : (hover ? c.selected : c.panel);
            if (main && hover) fill = mix(c.accent, gp::Color(255, 255, 255, 255), 0.08f);
            if (pressed) fill = mix(fill, c.text, 0.12f);
            const gp::Color border = main ? fill : c.line;
            roundedRect(g, full, pf(w, 12), disabled ? fade(fill, 0.6f) : fill, &border);
            wchar_t text[64]{};
            GetWindowTextW(item.hwndItem, text, ARRAYSIZE(text));
            const gp::Color ink = main ? c.accentInk : c.text;
            label(w, g, text, gp::RectF(0, 0, static_cast<float>(width), static_cast<float>(height)), 14, main,
                  disabled ? fade(ink, 0.55f) : ink, gp::StringAlignmentCenter, gp::StringAlignmentCenter);
        }
        if (focus) {  // prototype :focus-visible — accent outline
            gp::Pen ring(c.accent, pf(w, 2));
            gp::GraphicsPath path;
            const gp::RectF r(pf(w, 1), pf(w, 1), width - pf(w, 2) - 1, height - pf(w, 2) - 1);
            const float d = std::min(pf(w, 26), r.Height);
            path.AddArc(r.X, r.Y, d, d, 180, 90);
            path.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
            path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
            path.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
            path.CloseFigure();
            g.DrawPath(&ring, &path);
        }
    }
    BitBlt(item.hDC, item.rcItem.left, item.rcItem.top, width, height, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

// Hover feedback and a hand cursor for the owner-drawn buttons.
LRESULT CALLBACK buttonProcedure(HWND hwnd, UINT message, WPARAM key, LPARAM data, UINT_PTR, DWORD_PTR ref) {
    auto& w = *reinterpret_cast<Wizard*>(ref);
    const int id = GetDlgCtrlID(hwnd);
    switch (message) {
    case WM_MOUSEMOVE:
        if (w.hovered != id) {
            w.hovered = id;
            TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        if (w.hovered == id) w.hovered = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        break;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
    }
    return DefSubclassProc(hwnd, message, key, data);
}

HWND button(Wizard& w, const wchar_t* text, int id, int x, int y, int width, int height) {
    HWND item = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_TABSTOP | BS_OWNERDRAW, px(w, x), px(w, y),
                                px(w, width), px(w, height), w.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), module, nullptr);
    SetWindowSubclass(item, buttonProcedure, 0, reinterpret_cast<DWORD_PTR>(&w));
    return item;
}

void show(HWND item, bool visible) { ShowWindow(item, visible ? SW_SHOW : SW_HIDE); }

void setAutostart(Wizard& w, bool on) {
    w.autostart = on;
    SetWindowTextW(w.toggler, on ? L"开机自启：开" : L"开机自启：关");  // the name screen readers announce
    InvalidateRect(w.window, nullptr, FALSE);
    InvalidateRect(w.toggler, nullptr, FALSE);
}

void updatePage(Wizard& w, int step) {
    w.step = step;
    show(w.choose, step == 0 && !w.upgrade);
    show(w.toggler, step == 1);
    show(w.previous, step == 1);
    show(w.primary, step != 2 && (step != 3 || w.succeeded));
    show(w.dismiss, true);
    SetWindowTextW(w.primary, step == 0 ? L"下一步" : step == 1 ? L"安装" : L"打开软件");
    SetWindowTextW(w.dismiss, step == 3 ? L"关闭" : L"取消");
    if (step != 2) SetFocus(step == 3 && !w.succeeded ? w.dismiss : w.primary);
    w.enter = w.animate && IsWindowVisible(w.window) ? 0.f : 1.f;
    if (w.enter < 1.f) SetTimer(w.window, 1, 15, nullptr);
    InvalidateRect(w.window, nullptr, FALSE);
}

void selectFolder(Wizard& w) {
    BROWSEINFOW options{};
    options.hwndOwner = w.window;
    options.lpszTitle = L"选择父目录。Meridian Desk 会建立独立子文件夹。";
    options.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON;
    auto selection = SHBrowseForFolderW(&options);
    if (!selection) return;
    wchar_t parent[MAX_PATH]{};
    const bool picked = SHGetPathFromIDListW(selection, parent);
    CoTaskMemFree(selection);
    if (!picked) return;
    const auto folder = appendFolder(parent);
    const auto reason = unsafeReason(folder);
    w.note.clear();
    if (reason.empty()) {
        w.folder = folder;
    } else {
        // Say why, and if the same disk's root works (the usual case for a sub-folder of D:), switch to it rather than
        // leaving the user to guess which folder would pass.
        const auto fallback = appendFolder(std::filesystem::path(parent).root_path().native());
        if (fallback != folder && unsafeReason(fallback).empty()) {
            w.folder = fallback;
            w.note = reason + L"已改成装到这块盘的根目录。";
        } else {
            w.note = reason + L"位置没有改，请换一个。";
        }
    }
    InvalidateRect(w.window, nullptr, FALSE);
}

void primaryAction(Wizard& w) {
    if (w.step == 0) {
        // The default and every accepted pick were checked already; this only catches a disk that changed since.
        const auto reason = unsafeReason(w.folder);
        if (reason.empty()) updatePage(w, 1);
        else { w.note = reason + L"请点「更改位置…」换一个。"; InvalidateRect(w.window, nullptr, FALSE); }
    } else if (w.step == 1) {
        w.approved = true;
        updatePage(w, 2);
        SetEvent(w.input);
    } else if (w.step == 3 && w.succeeded) {
        const auto exe = (std::filesystem::path(w.folder) / L"meridiandesk.exe").native();
        ShellExecuteW(w.window, L"open", exe.c_str(), nullptr, w.folder.c_str(), SW_SHOWNORMAL);
        DestroyWindow(w.window);
    }
}

LRESULT CALLBACK windowProcedure(HWND hwnd, UINT message, WPARAM key, LPARAM data) {
    if (message == WM_NCCREATE) {
        auto* wizard = static_cast<Wizard*>(reinterpret_cast<CREATESTRUCTW*>(data)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(wizard));
    }
    auto* wizard = reinterpret_cast<Wizard*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!wizard) return DefWindowProcW(hwnd, message, key, data);
    Wizard& w = *wizard;
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        paintClient(w, dc);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_PRINTCLIENT:
        // AnimateWindow(AW_BLEND) captures the window through WM_PRINT. Without this the fade-in snapshot had a black
        // client area, and on some PCs it stayed black after the fade (field report 2026-12-10, 0.1.2).
        paintClient(w, reinterpret_cast<HDC>(key));
        return 0;
    case WM_ERASEBKGND:
        return 1;  // paintClient fills the whole client area; the class has no background brush.
    case WM_DRAWITEM:
        drawButton(w, *reinterpret_cast<DRAWITEMSTRUCT*>(data));
        return TRUE;
    case WM_TIMER:
        w.enter = std::min(1.f, w.enter + 0.08f);  // about 190 ms, close to the prototype's 220 ms
        if (w.enter >= 1.f) KillTimer(hwnd, 1);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP: {
        const POINT at{GET_X_LPARAM(data), GET_Y_LPARAM(data)};
        const RECT card{px(w, contentX), px(w, cardY), px(w, contentX + contentW), px(w, cardY + cardH)};
        if (w.step == 1 && PtInRect(&card, at)) setAutostart(w, !w.autostart);
        return 0;
    }
    case WM_COMMAND:
        switch (LOWORD(key)) {
        case toggle: setAutostart(w, !w.autostart); return 0;
        case browse: selectFolder(w); return 0;
        case back: updatePage(w, 0); return 0;
        case next:
        case IDOK:  // Enter
            if (IsWindowVisible(w.primary) && IsWindowEnabled(w.primary)) primaryAction(w);
            return 0;
        case cancel:
        case IDCANCEL:  // Esc
            SendMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (w.step == 2) {
            if (!w.rollingBack && MessageBoxW(hwnd, L"取消安装并回滚本次更改？", L"Meridian Desk", MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
                w.cancelled = true;
                w.rollingBack = true;
                EnableWindow(w.dismiss, FALSE);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else {
            if (w.step < 2) SetEvent(w.input);
            DestroyWindow(hwnd);
        }
        return 0;
    case detailsChanged:
        w.repaintQueued = false;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case progressChanged:
        w.progress = static_cast<int>(key);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case installFinished: updatePage(w, 3); EnableWindow(w.dismiss, TRUE); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, message, key, data);
}

bool systemUsesDarkApps() {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

void runWizard(Wizard& w) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // Crisp text at 125 % / 150 % scaling instead of a stretched 96-DPI bitmap; msiexec itself is DPI-unaware.
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE);
    gp::GdiplusStartupInput startup;
    ULONG_PTR gdiplus = 0;
    gp::GdiplusStartup(&gdiplus, &startup, nullptr);
    w.dpi = GetDpiForSystem();
    w.colors = systemUsesDarkApps() ? &darkPalette : &lightPalette;
    w.mark = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, px(w, 36), px(w, 36), 0));
    w.cardMark = static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, px(w, 40), px(w, 40), 0));
    WNDCLASSW wc{};
    wc.hInstance = module;
    wc.lpfnWndProc = windowProcedure;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(module, MAKEINTRESOURCEW(1));
    wc.lpszClassName = L"MeridianDeskInstaller";
    RegisterClassW(&wc);
    const DWORD style = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;  // close button only, like a macOS sheet
    RECT bounds{0, 0, px(w, clientW), px(w, clientH)};
    AdjustWindowRectExForDpi(&bounds, style, FALSE, 0, w.dpi);
    const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    w.window = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, L"Meridian Desk 安装向导", style,
                               work.left + (work.right - work.left - width) / 2,
                               work.top + (work.bottom - work.top - height) / 2,
                               width, height, nullptr, nullptr, module, &w);
    if (!w.window) SetEvent(w.input);
    else {
        // Win11: rounded corners, and a title bar in the page colour so it reads as one surface (ignored on Win10).
        const DWORD corners = 2;
        DwmSetWindowAttribute(w.window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof corners);
        const BOOL dark = w.colors == &darkPalette;
        DwmSetWindowAttribute(w.window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
        const COLORREF caption = w.colors->glass.ToCOLORREF(), captionText = w.colors->text.ToCOLORREF();
        DwmSetWindowAttribute(w.window, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof caption);
        DwmSetWindowAttribute(w.window, 36 /* DWMWA_TEXT_COLOR */, &captionText, sizeof captionText);
        const int footer = clientH - 66, right = contentX + contentW;
        w.choose = button(w, L"更改位置…", browse, contentX, 252, 128, 36);
        w.toggler = button(w, L"开机自启", toggle, right - 18 - 50, cardY + (cardH - 30) / 2, 50, 30);
        w.previous = button(w, L"上一步", back, contentX, footer, 96, 38);
        w.dismiss = button(w, L"取消", cancel, right - 110 - 12 - 96, footer, 96, 38);
        w.primary = button(w, L"下一步", next, right - 110, footer, 110, 38);
        setAutostart(w, w.autostart);
        updatePage(w, 0);
        if (!w.animate || !AnimateWindow(w.window, 165, AW_BLEND | AW_ACTIVATE)) ShowWindow(w.window, SW_SHOW);
        // The fade leaves the window marked as painted with its snapshot; repaint once for real.
        RedrawWindow(w.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        SetFocus(w.primary);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(w.window, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }
    if (w.mark) DestroyIcon(w.mark);
    if (w.cardMark) DestroyIcon(w.cardMark);
    UnregisterClassW(wc.lpszClassName, module);
    gp::GdiplusShutdown(gdiplus);
    CoUninitialize();
}

std::wstring recordText(MSIHANDLE record, UINT field) {
    if (MsiRecordGetFieldCount(record) < field || MsiRecordIsNull(record, field)) return {};
    wchar_t text[512]{};
    DWORD size = ARRAYSIZE(text);
    return MsiRecordGetStringW(record, field, text, &size) == ERROR_SUCCESS ? text : std::wstring{};
}

void updateProgress(Wizard& w, MSIHANDLE record) {
    const int operation = MsiRecordGetInteger(record, 1);
    const int ticks = MsiRecordGetInteger(record, 2);
    switch (operation) {
    case 0: w.total = ticks; w.backwards = MsiRecordGetInteger(record, 3) == 1; w.done = w.backwards ? w.total : 0; w.increment = 0; break;
    case 1: w.increment = MsiRecordGetInteger(record, 3) == 1 ? ticks : 0; return;
    case 2: w.done += w.backwards ? -ticks : ticks; break;
    case 3: w.total += ticks; break;
    default: return;
    }
    if (w.total > 0) PostMessageW(w.window, progressChanged, MulDiv(std::clamp(w.done, 0, w.total), 1000, w.total), 0);
}
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}

extern "C" __declspec(dllexport) UINT __stdcall InitializeEmbeddedUI(MSIHANDLE session, LPCWSTR, LPDWORD level) {
    // Maintenance and quiet updates use the native MSI flow. Only full-UI new installs/upgrades get the custom wizard.
    if ((*level & 0x7) != INSTALLUILEVEL_FULL || !property(session, L"Installed").empty() ||
        !property(session, L"REMOVE").empty()) return ERROR_CALL_NOT_IMPLEMENTED;
    auto* wizard = new Wizard;
    wizard->productCode = property(session, L"ProductCode");
    wizard->folder = previousPath();
    wizard->upgrade = !wizard->folder.empty();
    if (!wizard->upgrade) wizard->folder = appendFolder(defaultFolder());
    const auto saved = property(session, L"AUTOSTART");
    if (!saved.empty()) wizard->autostart = saved != L"0";
    else {
        wchar_t prior[8]{};
        DWORD size = sizeof prior;
        // 新键没有时读 0.1.33 及以前的旧键 SOFTWARE\\OneDesk（specs/004 R-402）
        for (const auto key : {L"SOFTWARE\\MeridianDesk", L"SOFTWARE\\OneDesk"}) {
            size = sizeof prior;
            if (RegGetValueW(HKEY_LOCAL_MACHINE, key, L"AutoStart", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, prior, &size) == ERROR_SUCCESS) {
                wizard->autostart = wcscmp(prior, L"0") != 0;
                break;
            }
        }
    }
    BOOL animation = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animation, 0);
    wizard->animate = animation;
    wizard->input = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!wizard->input) { delete wizard; return ERROR_INSTALL_FAILURE; }
    active = wizard;
    uiThread = std::thread(runWizard, std::ref(*wizard));
    WaitForSingleObject(wizard->input, INFINITE);
    CloseHandle(wizard->input);
    if (!wizard->approved) {
        uiThread.join();
        active = nullptr;
        delete wizard;
        return ERROR_INSTALL_USEREXIT;
    }
    const UINT path = MsiSetPropertyW(session, L"INSTALLFOLDER", wizard->folder.c_str());
    const UINT startup = MsiSetPropertyW(session, L"AUTOSTART", wizard->autostart ? L"1" : L"0");
    if (path != ERROR_SUCCESS || startup != ERROR_SUCCESS) {
        wizard->fatal = true;
        PostMessageW(wizard->window, installFinished, 0, 0);
        uiThread.join();
        active = nullptr;
        delete wizard;
        return ERROR_INSTALL_FAILURE;
    }
    *level = INSTALLUILEVEL_NONE;
    return ERROR_SUCCESS;
}

extern "C" __declspec(dllexport) INT __stdcall EmbeddedUIHandler(UINT type, MSIHANDLE record) {
    if (!active) return 0;
    Wizard& w = *active;
    switch (type & 0xff000000) {
    case INSTALLMESSAGE_PROGRESS: updateProgress(w, record); break;
    case INSTALLMESSAGE_ACTIONSTART: noteAction(w, recordText(record, 1)); break;
    case INSTALLMESSAGE_ACTIONDATA:
        if (w.increment) { w.done += w.backwards ? -w.increment : w.increment; if (w.total > 0) PostMessageW(w.window, progressChanged, MulDiv(std::clamp(w.done, 0, w.total), 1000, w.total), 0); }
        noteDetail(w, recordText(record, 1));
        break;
    case INSTALLMESSAGE_FATALEXIT: w.fatal = true; break;
    case INSTALLMESSAGE_INSTALLEND: {
        const int status = MsiRecordGetInteger(record, MsiRecordGetFieldCount(record));
        w.statusReceived = status >= 1 && status <= 3;
        w.succeeded = status == 1;
        break;
    }
    case INSTALLMESSAGE_ERROR: {
        wchar_t message[768]{};
        DWORD size = ARRAYSIZE(message);
        if (MsiFormatRecordW(0, record, message, &size) == ERROR_SUCCESS) w.error = message;
        if ((type & MB_TYPEMASK) == MB_ABORTRETRYIGNORE || (type & MB_TYPEMASK) == MB_RETRYCANCEL)
            return MessageBoxW(w.window, message, L"Meridian Desk", type & 0x00ffffff);
        break;
    }
    }
    return w.cancelled ? IDCANCEL : 0;
}

extern "C" __declspec(dllexport) UINT __stdcall ShutdownEmbeddedUI() {
    if (!active) return ERROR_SUCCESS;
    if (!active->statusReceived && !active->productCode.empty())
        active->succeeded = MsiQueryProductStateW(active->productCode.c_str()) == INSTALLSTATE_DEFAULT;
    active->succeeded = active->succeeded && !active->cancelled && !active->fatal;
    PostMessageW(active->window, installFinished, 0, 0);
    uiThread.join();
    delete active;
    active = nullptr;
    return ERROR_SUCCESS;
}

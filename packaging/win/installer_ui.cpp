// R-020–R-026: interactive MSI UI. Windows Installer owns the transaction and sends its progress records.
#include "install_paths.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <thread>

namespace {
constexpr UINT beginInstall = WM_APP + 1;
constexpr UINT progressChanged = WM_APP + 2;
constexpr UINT installFinished = WM_APP + 3;
constexpr UINT installProblem = WM_APP + 4;
enum Control { browse = 101, back, next, cancel, launchApp };

struct Wizard {
    std::wstring folder;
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
    HWND heading = nullptr;
    HWND description = nullptr;
    HWND location = nullptr;
    HWND hint = nullptr;
    HWND check = nullptr;
    HWND choose = nullptr;
    HWND previous = nullptr;
    HWND primary = nullptr;
    HWND dismiss = nullptr;
    HWND meter = nullptr;
    HFONT normal = nullptr;
    HFONT display = nullptr;
    HBRUSH surface = nullptr;
    HICON icon = nullptr;
    UINT dpi = 96;
};

Wizard* active = nullptr;
std::thread uiThread;
HINSTANCE module = nullptr;

int px(const Wizard& wizard, int value) { return MulDiv(value, wizard.dpi, 96); }

HWND control(Wizard& w, const wchar_t* type, const wchar_t* label, DWORD options,
             int x, int y, int width, int height, int id = 0) {
    HWND item = CreateWindowExW(0, type, label, WS_CHILD | options, px(w, x), px(w, y), px(w, width), px(w, height),
                                w.window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), module, nullptr);
    SendMessageW(item, WM_SETFONT, reinterpret_cast<WPARAM>(w.normal), FALSE);
    return item;
}

void show(HWND item, bool visible) { ShowWindow(item, visible ? SW_SHOW : SW_HIDE); }

void paintSteps(Wizard& w, HDC dc, const RECT& area) {
    RECT rail{0, 0, px(w, 190), area.bottom};
    HBRUSH background = CreateSolidBrush(RGB(235, 242, 253));
    FillRect(dc, &rail, background);
    DeleteObject(background);
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, w.normal);
    SetTextColor(dc, RGB(22, 40, 70));
    if (w.icon) DrawIconEx(dc, px(w, 22), px(w, 26), w.icon, px(w, 32), px(w, 32), 0, nullptr, DI_NORMAL);
    TextOutW(dc, px(w, 62), px(w, 32), L"Meridian Desk", 13);
    constexpr const wchar_t* labels[]{L"1   安装位置", L"2   启动选项", L"3   安装", L"4   完成"};
    for (int i = 0; i < 4; ++i) {
        const int y = 102 + i * 40;
        if (i == w.step) {
            HBRUSH selection = CreateSolidBrush(RGB(209, 227, 252));
            auto old = SelectObject(dc, selection);
            auto oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
            RoundRect(dc, px(w, 14), px(w, y - 5), px(w, 174), px(w, y + 26), px(w, 12), px(w, 12));
            SelectObject(dc, oldPen);
            SelectObject(dc, old);
            DeleteObject(selection);
        }
        TextOutW(dc, px(w, 26), px(w, y), labels[i], lstrlenW(labels[i]));
    }
}

void updatePage(Wizard& w, int step) {
    w.step = step;
    constexpr const wchar_t* titles[]{L"选择安装位置", L"启动选项", L"正在安装", L"安装完成"};
    SetWindowTextW(w.heading, step == 3 && !w.succeeded ? L"安装未完成" : titles[step]);
    if (step == 0) {
        SetWindowTextW(w.description, w.upgrade ? L"升级会沿用已有安装位置。" : L"选择本地磁盘上的父目录，安装程序会创建 Meridian Desk 子文件夹。");
        SetWindowTextW(w.location, w.folder.c_str());
        SetWindowTextW(w.hint, L"最终安装位置");
    } else if (step == 1) {
        SetWindowTextW(w.description, L"安装后桌面会出现 Meridian Desk 快捷方式。");
        SetWindowTextW(w.hint, w.autostart ? L"开机后可接受远控。" : L"开机后须先在本机打开应用，才能接受远控。");
    } else if (step == 2) {
        SetWindowTextW(w.description, L"Windows Installer 正在部署程序和本机服务。");
    } else {
        SetWindowTextW(w.description, w.succeeded ? L"可立即打开 Meridian Desk，也可以稍后从桌面启动。" :
                       w.error.empty() ? L"未能完成安装。你可以关闭向导，查看 Windows Installer 的提示。" : w.error.c_str());
    }
    show(w.hint, step < 2);
    show(w.location, step == 0);
    show(w.choose, step == 0 && !w.upgrade);
    show(w.check, step == 1);
    show(w.previous, step == 1);
    show(w.meter, step == 2);
    show(w.primary, step != 2 && (step != 3 || w.succeeded));
    show(w.dismiss, true);
    SetWindowTextW(w.primary, step == 0 ? L"下一步" : step == 1 ? L"安装" : L"打开软件");
    SetWindowTextW(w.dismiss, step == 3 ? L"关闭" : L"取消");
    if (step != 2) SetFocus(step == 3 && !w.succeeded ? w.dismiss : w.primary);
    InvalidateRect(w.window, nullptr, TRUE);
    if (w.animate && IsWindowVisible(w.window)) {
        // Slide the heading a few pixels to signal the new step without moving focus or changing layout.
        SetWindowPos(w.heading, nullptr, px(w, 229), px(w, 48), 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        SetTimer(w.window, 1, 55, nullptr);
    }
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
    if (!safeLocation(folder, false)) {
        MessageBoxW(w.window, L"此位置不可作为安装目录。请选择权限受保护的本地固定磁盘目录。", L"Meridian Desk", MB_OK | MB_ICONWARNING);
        return;
    }
    w.folder = folder;
    SetWindowTextW(w.location, w.folder.c_str());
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
        RECT area{};
        GetClientRect(hwnd, &area);
        FillRect(dc, &area, w.surface);
        paintSteps(w, dc, area);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        auto dc = reinterpret_cast<HDC>(key);
        SetTextColor(dc, RGB(29, 38, 55));
        SetBkMode(dc, TRANSPARENT);
        return reinterpret_cast<LRESULT>(w.surface);
    }
    case WM_TIMER:
        KillTimer(hwnd, 1);
        SetWindowPos(w.heading, nullptr, px(w, 222), px(w, 48), 0, 0, SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
        return 0;
    case WM_COMMAND:
        if (reinterpret_cast<HWND>(data) == w.check) {
            w.autostart = SendMessageW(w.check, BM_GETCHECK, 0, 0) == BST_CHECKED;
            SetWindowTextW(w.hint, w.autostart ? L"开机后可接受远控。" : L"开机后须先在本机打开应用，才能接受远控。");
            return 0;
        }
        switch (LOWORD(key)) {
        case browse: selectFolder(w); return 0;
        case back: updatePage(w, 0); return 0;
        case next:
            if (w.step == 0) {
                if (safeLocation(w.folder, false)) updatePage(w, 1);
                else MessageBoxW(hwnd, L"请选择权限受保护的本地固定磁盘目录。", L"Meridian Desk", MB_OK | MB_ICONWARNING);
            } else if (w.step == 1) {
                w.approved = true;
                updatePage(w, 2);
                SetEvent(w.input);
            } else if (w.succeeded) {
                const auto exe = (std::filesystem::path(w.folder) / L"onedesk.exe").native();
                ShellExecuteW(hwnd, L"open", exe.c_str(), nullptr, w.folder.c_str(), SW_SHOWNORMAL);
                DestroyWindow(hwnd);
            }
            return 0;
        case cancel: SendMessageW(hwnd, WM_CLOSE, 0, 0); return 0;
        }
        break;
    case WM_CLOSE:
        if (w.step == 2) {
            if (MessageBoxW(hwnd, L"取消安装并回滚本次更改？", L"Meridian Desk", MB_OKCANCEL | MB_ICONQUESTION) == IDOK) {
                w.cancelled = true;
                EnableWindow(w.dismiss, FALSE);
                SetWindowTextW(w.description, L"正在等待 Windows Installer 回滚…");
            }
        } else {
            if (w.step < 2) SetEvent(w.input);
            DestroyWindow(hwnd);
        }
        return 0;
    case progressChanged: SendMessageW(w.meter, PBM_SETPOS, key, 0); return 0;
    case installFinished: updatePage(w, 3); EnableWindow(w.dismiss, TRUE); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, message, key, data);
}

void runWizard(Wizard& w) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX common{sizeof common, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&common);
    w.dpi = GetDpiForSystem();
    w.normal = CreateFontW(-px(w, 16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    w.display = CreateFontW(-px(w, 29), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           0, 0, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    w.surface = CreateSolidBrush(RGB(248, 250, 255));
    w.icon = LoadIconW(module, MAKEINTRESOURCEW(1));
    WNDCLASSW wc{};
    wc.hInstance = module;
    wc.lpfnWndProc = windowProcedure;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = w.icon;
    wc.lpszClassName = L"MeridianDeskInstaller";
    RegisterClassW(&wc);
    const DWORD style = WS_CAPTION | WS_SYSMENU;
    RECT bounds{0, 0, px(w, 742), px(w, 410)};
    AdjustWindowRectEx(&bounds, style, FALSE, 0);
    const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    w.window = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, L"Meridian Desk 安装向导", style,
                               work.left + (work.right - work.left - width) / 2,
                               work.top + (work.bottom - work.top - height) / 2,
                               width, height, nullptr, nullptr, module, &w);
    if (!w.window) SetEvent(w.input);
    else {
        const DWORD corners = 2;
        DwmSetWindowAttribute(w.window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof corners);
        w.heading = control(w, L"STATIC", L"", 0, 222, 48, 484, 47);
        SendMessageW(w.heading, WM_SETFONT, reinterpret_cast<WPARAM>(w.display), FALSE);
        w.description = control(w, L"STATIC", L"", 0, 222, 112, 468, 74);
        w.hint = control(w, L"STATIC", L"", 0, 222, 204, 468, 42);
        w.location = control(w, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_READONLY | ES_AUTOHSCROLL, 222, 250, 380, 30);
        w.choose = control(w, L"BUTTON", L"浏览…", WS_TABSTOP, 618, 248, 86, 34, browse);
        w.check = control(w, L"BUTTON", L"开机自启", WS_TABSTOP | BS_AUTOCHECKBOX, 222, 169, 290, 30, 200);
        SendMessageW(w.check, BM_SETCHECK, w.autostart ? BST_CHECKED : BST_UNCHECKED, 0);
        w.meter = control(w, PROGRESS_CLASSW, L"安装进度", w.animate ? PBS_SMOOTH : 0, 222, 192, 482, 18);
        SendMessageW(w.meter, PBM_SETRANGE32, 0, 1000);
        w.previous = control(w, L"BUTTON", L"上一步", WS_TABSTOP, 222, 344, 90, 36, back);
        w.dismiss = control(w, L"BUTTON", L"取消", WS_TABSTOP, 508, 344, 86, 36, cancel);
        w.primary = control(w, L"BUTTON", L"下一步", WS_TABSTOP | BS_DEFPUSHBUTTON, 610, 344, 94, 36, next);
        updatePage(w, 0);
        if (!w.animate || !AnimateWindow(w.window, 165, AW_BLEND | AW_ACTIVATE)) ShowWindow(w.window, SW_SHOW);
        SetFocus(w.primary);
        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(w.window, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }
    DeleteObject(w.normal);
    DeleteObject(w.display);
    DeleteObject(w.surface);
    UnregisterClassW(wc.lpszClassName, module);
    CoUninitialize();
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
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\OneDesk", L"AutoStart", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, prior, &size) == ERROR_SUCCESS)
            wizard->autostart = wcscmp(prior, L"0") != 0;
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
    case INSTALLMESSAGE_ACTIONDATA:
        if (w.increment) { w.done += w.backwards ? -w.increment : w.increment; if (w.total > 0) PostMessageW(w.window, progressChanged, MulDiv(std::clamp(w.done, 0, w.total), 1000, w.total), 0); }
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

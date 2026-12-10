// R-020/R-022: the Windows Installer engine validates paths for its SYSTEM services.
#include "install_paths.h"

#include <aclapi.h>
#include <sddl.h>
#include <array>
#include <filesystem>

namespace fs = std::filesystem;

std::wstring property(MSIHANDLE session, const wchar_t* name) {
    std::array<wchar_t, 1024> text{};
    DWORD length = static_cast<DWORD>(text.size());
    if (MsiGetPropertyW(session, name, text.data(), &length) != ERROR_SUCCESS) return {};
    return {text.data(), length};
}

namespace {
std::wstring readRegistry(const wchar_t* key, const wchar_t* name) {
    std::array<wchar_t, 1024> text{};
    DWORD bytes = static_cast<DWORD>(sizeof text);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_SUBKEY_WOW6464KEY,
                     nullptr, text.data(), &bytes) != ERROR_SUCCESS) return {};
    return text.data();
}

bool trustedPrincipal(PSID sid) {
    if (!sid || !IsValidSid(sid)) return false;
    if (IsWellKnownSid(sid, WinLocalSystemSid) || IsWellKnownSid(sid, WinBuiltinAdministratorsSid)) return true;
    // Windows owns the system Program Files entry through TrustedInstaller.
    PSID installer = nullptr;
    if (!ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464", &installer)) return false;
    const bool isInstaller = EqualSid(sid, installer);
    LocalFree(installer);
    return isInstaller;
}

bool secureEntry(const fs::path& path, bool volumeRoot) {
    PSID owner = nullptr;
    PACL acl = nullptr;
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    auto name = path.native();
    if (GetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                              &owner, nullptr, &acl, nullptr, &descriptor) != ERROR_SUCCESS) return false;
    bool secure = trustedPrincipal(owner) && acl && IsValidAcl(acl);
    // At a volume root, permission to create a sibling is fine. Permission to alter or replace an existing child is not.
    const DWORD immutable = FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA | DELETE | FILE_DELETE_CHILD | WRITE_DAC | WRITE_OWNER;
    const DWORD restricted = immutable | (volumeRoot ? 0 : (FILE_WRITE_DATA | FILE_APPEND_DATA));
    GENERIC_MAPPING fileAccess{FILE_GENERIC_READ, FILE_GENERIC_WRITE, FILE_GENERIC_EXECUTE, FILE_ALL_ACCESS};
    for (DWORD i = 0; secure && i < acl->AceCount; ++i) {
        void* data = nullptr;
        secure = GetAce(acl, i, &data);
        if (!secure) break;
        const auto* header = static_cast<ACE_HEADER*>(data);
        if (header->AceFlags & INHERIT_ONLY_ACE) continue;
        if (header->AceType == ACCESS_DENIED_ACE_TYPE) continue;
        if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) { secure = false; break; }
        auto* ace = static_cast<ACCESS_ALLOWED_ACE*>(data);
        DWORD access = ace->Mask;
        MapGenericMask(&access, &fileAccess);
        if ((access & restricted) && !trustedPrincipal(&ace->SidStart)) secure = false;
    }
    LocalFree(descriptor);
    return secure;
}

bool normalEntry(const fs::path& path, bool directory) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           (!directory || (attributes & FILE_ATTRIBUTE_DIRECTORY));
}

std::wstring rootForEnvironment(const wchar_t* variable, const wchar_t* fallback) {
    wchar_t value[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(variable, value, MAX_PATH);
    return length && length < MAX_PATH ? value : fallback;
}
}

std::wstring appendFolder(const std::wstring& parent) {
    return (fs::path(parent) / L"Meridian Desk").native();
}

std::wstring previousPath() {
    const auto path = readRegistry(L"SOFTWARE\\OneDesk", L"InstallPath");
    if (!path.empty()) return path;
    const auto service = readRegistry(L"SYSTEM\\CurrentControlSet\\Services\\onedesk", L"ImagePath");
    if (service.empty()) return {};
    const bool quoted = service.front() == L'"';
    const auto end = quoted ? service.find(L'"', 1) : service.size();
    const fs::path exe(service.substr(quoted ? 1 : 0, end - (quoted ? 1 : 0)));
    return exe.is_absolute() && _wcsicmp(exe.filename().c_str(), L"onedesk-svc.exe") == 0 ? exe.parent_path().native() : L"";
}

std::wstring defaultFolder() {
    const auto system = rootForEnvironment(L"SystemDrive", L"C:");
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        const std::wstring root{static_cast<wchar_t>(L'A' + i), L':', L'\\'};
        if (!(drives & (1UL << i)) || _wcsnicmp(root.c_str(), system.c_str(), 2) == 0) continue;
        if (safeLocation(appendFolder(root), false)) return root;
    }
    return rootForEnvironment(L"ProgramFiles", L"C:\\Program Files");
}

bool safeLocation(const std::wstring& raw, bool requireExisting) {
    fs::path target(raw);
    if (target.filename().empty()) target = target.parent_path();
    const auto root = target.root_path().native();
    if (!target.is_absolute() || root.size() != 3 || root[1] != L':' || target == target.root_path() ||
        target != target.lexically_normal() || GetDriveTypeW(root.c_str()) != DRIVE_FIXED) return false;
    DWORD flags = 0;
    if (!GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, &flags, nullptr, 0) || !(flags & FILE_PERSISTENT_ACLS)) return false;
    for (auto parent = target.parent_path(); !parent.empty(); parent = parent.parent_path()) {
        if (!normalEntry(parent, true) || !secureEntry(parent, parent == parent.root_path())) return false;
        if (parent == parent.root_path()) break;
    }
    const DWORD attributes = GetFileAttributesW(target.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        // CreateFolders owns directory creation and rollback; the deferred check requires its result.
        return !requireExisting && GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    if (!normalEntry(target, true) || !secureEntry(target, false)) return false;
    std::error_code error;
    for (fs::recursive_directory_iterator entries(target, error), end; !error && entries != end; entries.increment(error)) {
        if (!normalEntry(entries->path(), false) || !secureEntry(entries->path(), false)) return false;
    }
    return !error;
}

extern "C" __declspec(dllexport) UINT __stdcall ResolveOptions(MSIHANDLE session) {
    const auto savedPath = previousPath();
    if (property(session, L"INSTALLFOLDER").empty() && !savedPath.empty()) MsiSetPropertyW(session, L"INSTALLFOLDER", savedPath.c_str());
    auto autostart = property(session, L"AUTOSTART");
    if (autostart.empty()) autostart = readRegistry(L"SOFTWARE\\OneDesk", L"AutoStart") == L"0" ? L"0" : L"1";
    if (autostart != L"0" && autostart != L"1") return ERROR_INSTALL_FAILURE;
    return MsiSetPropertyW(session, L"AUTOSTART", autostart.c_str());
}

extern "C" __declspec(dllexport) UINT __stdcall SecureInstallFolder(MSIHANDLE session) {
    if (safeLocation(property(session, L"CustomActionData"), true)) return ERROR_SUCCESS;
    MSIHANDLE message = MsiCreateRecord(1);
    MsiRecordSetStringW(message, 0, L"Meridian Desk：安装目录必须位于权限受保护的本地固定磁盘。请选择其他目录。");
    MsiProcessMessage(session, INSTALLMESSAGE_ERROR, message);
    MsiCloseHandle(message);
    return ERROR_INSTALL_FAILURE;
}

extern "C" __declspec(dllexport) UINT __stdcall ConfigureAutoStart(MSIHANDLE session) {
    const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return ERROR_INSTALL_FAILURE;
    const auto service = OpenServiceW(manager, L"onedesk", SERVICE_CHANGE_CONFIG);
    BOOL changed = FALSE;
    if (service) {
        const DWORD mode = property(session, L"CustomActionData") == L"0" ? SERVICE_DEMAND_START : SERVICE_AUTO_START;
        changed = ChangeServiceConfigW(service, SERVICE_NO_CHANGE, mode, SERVICE_NO_CHANGE,
                                      nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    return changed ? ERROR_SUCCESS : ERROR_INSTALL_FAILURE;
}

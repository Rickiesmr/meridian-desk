// virtual_display.h 的实现。
//
// 驱动是 VirtualDrivers/Virtual-Display-Driver 的官方签名包，发布者 SignPath Foundation。装第三方驱动时 Windows 会弹“是否信任
// 这个发布者”，而自动更新是静默装的（msiexec /qn，SYSTEM，没有人点），所以装的那几秒把这张证书放进“受信任的发布者”，
// 装完马上拿掉：长期留着，等于以后同一张证书签的别的驱动都能不问就装。只认下面写死的这一张，换了证书就不装。
#include "virtual_display.h"

#include <windows.h>
#include <cfgmgr32.h>
#include <msi.h>
#include <msiquery.h>
#include <setupapi.h>
#include <wincrypt.h>

#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "crypt32.lib")

namespace {
constexpr wchar_t appKey[] = L"SOFTWARE\\MeridianDesk";
constexpr wchar_t infValue[] = L"VirtualDisplayInf";  // 我们放进驱动库的那份叫什么（oemNN.inf），卸载时只删它
constexpr wchar_t folderValue[] = L"VirtualDisplayFolder";  // 我们写进 VDDPATH 的文件夹，卸载时值没被别人改过才删
constexpr wchar_t driverKey[] = L"SOFTWARE\\MikeTheTech\\VirtualDisplayDriver";  // 驱动写死的位置
constexpr wchar_t pathValue[] = L"VDDPATH";
constexpr wchar_t deviceId[] = L"SWD\\MeridianDesk\\VirtualDisplay";  // 同 src/host/virtual_display_win.cpp
// 26.12.3 发布包签名证书的 SHA-1 指纹（SignPath Foundation，GlobalSign 签发）
constexpr BYTE publisher[20] = {0x3C, 0xF8, 0xCF, 0x26, 0xD8, 0xBA, 0x26, 0x6C, 0x3A, 0x48,
                                0x3A, 0xB7, 0xD2, 0x6D, 0x4A, 0x81, 0x8E, 0x31, 0x7D, 0x76};

std::wstring readValue(const wchar_t* key, const wchar_t* name) {
    wchar_t text[MAX_PATH]{};
    DWORD size = sizeof(text);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, text, &size) != ERROR_SUCCESS) return {};
    return text;
}

LSTATUS writeValue(const wchar_t* key, const wchar_t* name, const std::wstring& text) {
    HKEY handle{};
    LSTATUS result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, key, 0, nullptr, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, nullptr, &handle, nullptr);
    if (result != ERROR_SUCCESS) return result;
    result = RegSetValueExW(handle, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(text.c_str()), static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(handle);
    return result;
}

void deleteValue(const wchar_t* key, const wchar_t* name) {
    HKEY handle{};
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &handle) != ERROR_SUCCESS) return;
    RegDeleteValueW(handle, name);
    RegCloseKey(handle);
}

/// 装的那一会儿信任驱动的发布者；析构时拿掉。本来就信任的不动。
class TemporaryTrust {
public:
    explicit TemporaryTrust(const std::wstring& catalog) {
        HCERTSTORE signers{};
        if (!CryptQueryObject(CERT_QUERY_OBJECT_FILE, catalog.c_str(), CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED, CERT_QUERY_FORMAT_FLAG_BINARY,
                              0, nullptr, nullptr, nullptr, &signers, nullptr, nullptr)) return;
        CRYPT_HASH_BLOB hash{sizeof(publisher), const_cast<BYTE*>(publisher)};
        const auto certificate = CertFindCertificateInStore(signers, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CERT_FIND_SHA1_HASH, &hash, nullptr);
        store = CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE, L"TrustedPublisher");
        if (certificate && store) {
            // CERT_STORE_ADD_NEW：已经有就失败，added 保持空，后面不会误删别人放的
            CertAddCertificateContextToStore(store, certificate, CERT_STORE_ADD_NEW, &added);
        }
        if (certificate) CertFreeCertificateContext(certificate);
        CertCloseStore(signers, 0);
    }
    ~TemporaryTrust() {
        if (added) CertDeleteCertificateFromStore(added);  // 同时释放 added
        if (store) CertCloseStore(store, 0);
    }
    TemporaryTrust(const TemporaryTrust&) = delete;
    TemporaryTrust& operator=(const TemporaryTrust&) = delete;

private:
    HCERTSTORE store{};
    PCCERT_CONTEXT added{};
};

std::wstring customActionData(MSIHANDLE session) {
    DWORD size = 0;
    wchar_t empty[1]{};
    if (MsiGetPropertyW(session, L"CustomActionData", empty, &size) != ERROR_MORE_DATA) return {};
    std::vector<wchar_t> text(++size);
    return MsiGetPropertyW(session, L"CustomActionData", text.data(), &size) == ERROR_SUCCESS ? std::wstring(text.data(), size) : std::wstring{};
}

void note(MSIHANDLE session, const std::wstring& text) {
    const auto record = MsiCreateRecord(1);
    MsiRecordSetStringW(record, 0, text.c_str());
    MsiProcessMessage(session, INSTALLMESSAGE_INFO, record);
    MsiCloseHandle(record);
}
}  // namespace

unsigned long installVirtualDisplay(const std::wstring& folder) {
    const auto inf = folder + L"\\MttVDD.inf";
    wchar_t stored[MAX_PATH]{};
    wchar_t* name{};
    {
        TemporaryTrust trust(folder + L"\\MttVDD.cat");
        if (SetupCopyOEMInfW(inf.c_str(), folder.c_str(), SPOST_PATH, SP_COPY_NOOVERWRITE, stored, MAX_PATH, nullptr, &name)) {
            if (name) writeValue(appKey, infValue, name);
        } else if (const auto error = GetLastError(); error != ERROR_FILE_EXISTS) {  // 已经在库里：升级，或别的软件先装了
            return error;
        }
    }
    // 别的软件（或用户自己）已经指到别处就不改：那边的设置照样能用
    const auto current = readValue(driverKey, pathValue);
    if (current.empty() || GetFileAttributesW((current + L"\\vdd_settings.xml").c_str()) == INVALID_FILE_ATTRIBUTES)
        if (const auto result = writeValue(driverKey, pathValue, folder); result != ERROR_SUCCESS) return result;
    if (readValue(driverKey, pathValue) == folder) writeValue(appKey, folderValue, folder);
    return ERROR_SUCCESS;
}

unsigned long removeVirtualDisplay() {
    DEVINST device{};
    if (CM_Locate_DevNodeW(&device, const_cast<wchar_t*>(deviceId), CM_LOCATE_DEVNODE_PHANTOM) == CR_SUCCESS) CM_Uninstall_DevNode(device, 0);
    const auto folder = readValue(appKey, folderValue);
    if (!folder.empty() && folder == readValue(driverKey, pathValue)) deleteValue(driverKey, pathValue);
    deleteValue(appKey, folderValue);
    const auto name = readValue(appKey, infValue);
    if (name.empty()) return ERROR_SUCCESS;  // 不是我们装的
    unsigned long result = ERROR_SUCCESS;
    if (!SetupUninstallOEMInfW(name.c_str(), SUOI_FORCEDELETE, nullptr)) result = GetLastError();
    deleteValue(appKey, infValue);
    return result;
}

// 两个动作都不拦安装和卸载：没有虚拟显示器只是“关屏后看不到画面”，不该让整个软件装不上、卸不掉
extern "C" __declspec(dllexport) UINT __stdcall InstallVirtualDisplay(MSIHANDLE session) {
    auto folder = customActionData(session);
    while (!folder.empty() && folder.back() == L'\\') folder.pop_back();
    note(session, L"Meridian Desk: virtual display install " + std::to_wstring(installVirtualDisplay(folder)));
    return ERROR_SUCCESS;
}

extern "C" __declspec(dllexport) UINT __stdcall RemoveVirtualDisplay(MSIHANDLE session) {
    note(session, L"Meridian Desk: virtual display remove " + std::to_wstring(removeVirtualDisplay()));
    return ERROR_SUCCESS;
}

// R-020/R-022: helpers shared by the interactive UI and MSI execution sequence.
#pragma once
#include <windows.h>
#include <msi.h>
#include <msiquery.h>
#include <string>

std::wstring property(MSIHANDLE session, const wchar_t* name);
std::wstring previousPath();
std::wstring defaultFolder();
std::wstring appendFolder(const std::wstring& parent);
/// Whether an entry with this owner and DACL can sit in the install path: only SYSTEM, Administrators and
/// TrustedInstaller may delete, rename or re-permission it (on a volume root: delete children or re-permission).
bool secureDescriptor(PSID owner, PACL acl, bool volumeRoot);
bool safeLocation(const std::wstring& path, bool requireExisting);
/// Why a folder the user picked cannot hold the service, in words for the wizard; empty when it can.
std::wstring unsafeReason(const std::wstring& path);

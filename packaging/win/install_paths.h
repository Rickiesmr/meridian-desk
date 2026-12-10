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
bool safeLocation(const std::wstring& path, bool requireExisting);

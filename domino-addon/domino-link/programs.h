// Where other programs are. People install them where they want, so each place that needs one can also be shown it.
#pragma once
#include <commdlg.h>
#include <string>
#pragma comment(lib, "comdlg32.lib")

static bool IsFile(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static std::wstring Folder(const std::wstring& path) { // of a file, with the \ at the end
    size_t slash = path.rfind(L'\\');
    return slash == std::wstring::npos ? L"" : path.substr(0, slash + 1);
}
static std::wstring FromRegistry(HKEY root, const wchar_t* key, const wchar_t* value) {
    wchar_t text[MAX_PATH] = L"";
    DWORD size = sizeof text;
    return RegGetValueW(root, key, value, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS ? text : L"";
}
static void Remember(const wchar_t* value, const std::wstring& exe) {   // in our key, for all Dominos. Empty: forget it
    if (exe.empty()) RegDeleteKeyValueW(HKEY_CURRENT_USER, kPluginKey, value);
    else RegSetKeyValueW(HKEY_CURRENT_USER, kPluginKey, value, REG_SZ, exe.c_str(), (DWORD)(exe.size() + 1) * sizeof(wchar_t));
}
static const wchar_t* ValueName(const wchar_t* name) { // tests don't touch the user's
#if defined(DOMINO_LINK_TEST) || defined(DOMINO_LINK_TEST_LOOP)
    static thread_local wchar_t test[128];
    if (GetEnvironmentVariableW(L"DOMINO_LINK_TESTVALUE", test, 60)) return wcscat_s(test, name), test;
#endif
    return name;
}

static bool Pick(HWND owner, std::wstring* exe, const wchar_t* name) {   // "FL64.exe"
    wchar_t path[MAX_PATH] = L"", title[80], filter[200] = {};
    if (IsFile(*exe)) wcsncpy_s(path, exe->c_str(), _TRUNCATE);
    swprintf_s(title, L"Where is %s?", name);
    swprintf_s(filter, L"%s%c%s%cPrograms%c*.exe%c", name, 0, name, 0, 0, 0);
    OPENFILENAMEW o = {sizeof o};
    o.hwndOwner = owner;
    o.lpstrFilter = filter;
    o.lpstrFile = path;
    o.nMaxFile = MAX_PATH;
    o.lpstrTitle = title;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    if (!GetOpenFileNameW(&o)) return false;
    *exe = path;
    return true;
}

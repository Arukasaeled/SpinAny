#pragma once
#include "config.h"
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <uxtheme.h>

namespace spin {
inline bool darkMode() {
    HIGHCONTRASTW hc{sizeof hc};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof hc,&hc,0) && (hc.dwFlags&HCF_HIGHCONTRASTON)) return false;
    DWORD light=1,size=sizeof light;
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size);
    return !light;
}
inline void theme(HWND hwnd) {
    BOOL dark=darkMode();
    DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof dark);
    SetWindowTheme(hwnd,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
    // Windows 11's popup menu follows the process preference. Only call the
    // optional export on builds with the PreferredAppMode signature.
    OSVERSIONINFOW os{sizeof os};
    auto version=reinterpret_cast<LONG(WINAPI*)(OSVERSIONINFOW*)>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion"));
    if (version && !version(&os) && os.dwBuildNumber>=18362) {
        auto ux=GetModuleHandleW(L"uxtheme.dll");
        auto prefer=reinterpret_cast<int(WINAPI*)(int)>(GetProcAddress(ux,MAKEINTRESOURCEA(135)));
        auto flush=reinterpret_cast<void(WINAPI*)()>(GetProcAddress(ux,MAKEINTRESOURCEA(136)));
        if (prefer) prefer(dark?2:0);
        if (flush) flush();
    }
}
inline DWORD integrity(HANDLE process) {
    HANDLE token{};
    if (!OpenProcessToken(process,TOKEN_QUERY,&token)) return 0;
    alignas(TOKEN_MANDATORY_LABEL) BYTE data[256]{};
    DWORD length{},rid{};
    if (GetTokenInformation(token,TokenIntegrityLevel,data,sizeof data,&length)) {
        auto sid=reinterpret_cast<TOKEN_MANDATORY_LABEL*>(data)->Label.Sid;
        rid=*GetSidSubAuthority(sid,*GetSidSubAuthorityCount(sid)-1);
    }
    CloseHandle(token);
    return rid;
}
inline bool excluded(HWND window,bool checkAccess=false) {
    if (!window || (!checkAccess && settings.blacklist.empty())) return false;
    DWORD pid{};
    GetWindowThreadProcessId(window,&pid);
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!process) return checkAccess;
    static const DWORD own=integrity(GetCurrentProcess());
    DWORD other=checkAccess?integrity(process):0;
    bool skip=checkAccess && (!own || !other || other>own);
    if (!settings.blacklist.empty()) {
        wchar_t path[32768]{};
        DWORD length=ARRAYSIZE(path);
        if (QueryFullProcessImageNameW(process,0,path,&length)) {
            auto base=wcsrchr(path,L'\\');
            for (auto& name:settings.blacklist)
                if (!_wcsicmp(name.c_str(),base?base+1:path)) skip=true;
        }
    }
    CloseHandle(process);
    return skip;
}
}

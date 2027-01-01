#include "config.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>

namespace spin {
bool loadSettings() {
    using namespace winrt::Windows::Data::Json;
    wchar_t path[32768]{};
    DWORD n=GetModuleFileNameW(nullptr,path,ARRAYSIZE(path));
    if (!n || n>=ARRAYSIZE(path)) return false;
    auto file=std::wstring(path,n);
    file.resize(file.find_last_of(L"\\/")+1);
    file+=L"config.json";
    HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
    std::string bytes(65537,0);
    DWORD count{};
    BOOL ok=ReadFile(h,bytes.data(),DWORD(bytes.size()),&count,nullptr);
    CloseHandle(h);
    if (!ok || count>=bytes.size()) return false;
    bytes.resize(count);
    if (bytes.starts_with("\xef\xbb\xbf")) bytes.erase(0,3);
    try {
        auto root=JsonObject::Parse(winrt::to_hstring(bytes));
        Settings s;
        s.modifier=root.GetNamedString(L"modifier",winrt::hstring(s.modifier));
        s.keys=0;
        size_t start=0;
        for (;;) {
            auto end=s.modifier.find(L'+',start);
            auto name=s.modifier.substr(start,end-start);
            constexpr const wchar_t* names[]{L"Ctrl",L"Alt",L"Win",L"Shift",L"CapsLock",L"XButton1",L"XButton2"};
            auto it=std::find_if(std::begin(names),std::end(names),[&](auto entry){
                return !_wcsicmp(entry,name.c_str());
            });
            if (it==std::end(names) || name.empty()) return false;
            s.keys|=1u<<(it-names);
            if (end==std::wstring::npos) break;
            start=end+1;
        }
        auto number=[&](auto field,int value,int low,int high) {
            return int(std::clamp(root.GetNamedNumber(field,value),double(low),double(high)));
        };
        s.hoverMs=number(L"hoverMs",s.hoverMs,80,2000);
        s.collapseMs=number(L"collapseMs",s.collapseMs,100,5000);
        s.edgeWidth=number(L"edgeWidth",s.edgeWidth,36,360);
        s.magnetic=root.GetNamedBoolean(L"magnetic",true);
        s.centerMove=root.GetNamedBoolean(L"centerMove",true);
        if (root.HasKey(L"blacklist"))
            for (auto item:root.GetNamedArray(L"blacklist")) s.blacklist.emplace_back(item.GetString().c_str());
        settings=std::move(s);
        return true;
    } catch (...) { return false; }
}
}

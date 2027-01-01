#include "config.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>

namespace spin {
namespace {
unsigned modifierKeys(const std::wstring& text) {
    if (text.find(L'\0')!=std::wstring::npos) return 0;
    constexpr auto& names=Settings::keyNames;
    unsigned keys=0;
    size_t start=0;
    for (;;) {
        const auto end=text.find(L'+',start);
        auto name=text.substr(start,end-start);
        const auto first=name.find_first_not_of(L" \t");
        if (first==std::wstring::npos) return 0;
        name=name.substr(first,name.find_last_not_of(L" \t")-first+1);
        const auto it=std::find_if(std::begin(names),std::end(names),[&](auto entry){
            return !_wcsicmp(entry,name.c_str());
        });
        if (it==std::end(names)) return 0;
        keys|=1u<<(it-names);
        if (end==std::wstring::npos) return keys;
        start=end+1;
    }
}
}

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
        if (root.HasKey(L"modifier")) {
            const auto text=root.GetNamedString(L"modifier");
            s.keys=modifierKeys({text.c_str(),text.size()});
            if (!s.keys) return false;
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

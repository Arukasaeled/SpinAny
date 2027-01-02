#include "config.h"
#include <windows.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <cwchar>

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

std::wstring readSettings(Settings& output) {
    using namespace winrt::Windows::Data::Json;
    wchar_t path[32768]{};
    DWORD n=GetModuleFileNameW(nullptr,path,ARRAYSIZE(path));
    if (!n || n>=ARRAYSIZE(path)) return L"无法确定配置文件路径";
    auto file=std::wstring(path,n);
    file.resize(file.find_last_of(L"\\/")+1);
    file+=L"config.json";
    HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if (h==INVALID_HANDLE_VALUE) {
        if (GetLastError()==ERROR_FILE_NOT_FOUND) {
            output=Settings{};
            return {};
        }
        return L"无法打开文件";
    }
    std::string bytes(65537,0);
    DWORD count{};
    BOOL ok=ReadFile(h,bytes.data(),DWORD(bytes.size()),&count,nullptr);
    CloseHandle(h);
    if (!ok) return L"读取失败";
    if (count>=bytes.size()) return L"文件超过 64 KiB";
    bytes.resize(count);
    if (bytes.starts_with("\xef\xbb\xbf")) bytes.erase(0,3);
    if (!bytes.empty() && !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),nullptr,0))
        return L"需要使用 UTF-8 编码";
    const wchar_t* field=nullptr;
    const auto invalid=[&]() -> std::wstring {
        return field ? std::wstring(L"字段 ")+field+L" 的值无效" : L"需要有效的 JSON 对象";
    };
    if (bytes.find('\0')!=std::string::npos) return invalid();
    try {
        auto root=JsonObject::Parse(winrt::to_hstring(bytes));
        Settings s;
        if (root.HasKey(L"modifier")) {
            field=L"modifier";
            const auto text=root.GetNamedString(field);
            s.keys=modifierKeys({text.c_str(),text.size()});
            if (!s.keys) return invalid();
        }
        auto number=[&](const wchar_t* name,int value,int low,int high) {
            field=name;
            return int(std::clamp(root.GetNamedNumber(field,value),double(low),double(high)));
        };
        s.hoverMs=number(L"hoverMs",s.hoverMs,80,2000);
        s.collapseMs=number(L"collapseMs",s.collapseMs,100,5000);
        s.edgeWidth=number(L"edgeWidth",s.edgeWidth,36,360);
        s.zoomPercent=number(L"zoomPercent",s.zoomPercent,2,50);
        field=L"magnetic";
        s.magnetic=root.GetNamedBoolean(field,s.magnetic);
        field=L"centerMove";
        s.centerMove=root.GetNamedBoolean(field,s.centerMove);
        field=L"zoomAtCursor";
        s.zoomAtCursor=root.GetNamedBoolean(field,s.zoomAtCursor);
        field=L"blacklist";
        if (root.HasKey(field)) {
            for (auto item:root.GetNamedArray(field)) {
                const auto name=item.GetString();
                if (name.empty() || std::wcslen(name.c_str())!=name.size()) return invalid();
                s.blacklist.emplace_back(name.c_str(),name.size());
            }
        }
        output=std::move(s);
        return {};
    } catch (const winrt::hresult_error&) { return invalid(); }
}
}

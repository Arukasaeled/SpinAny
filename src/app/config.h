#pragma once
#include <iterator>
#include <string>
#include <vector>
namespace spin {
struct Settings {
    static constexpr const wchar_t* keyNames[]{L"Ctrl",L"Alt",L"Win",L"Shift",L"CapsLock",L"XButton1",L"XButton2"};
    unsigned keys=3;
    int hoverMs=150, collapseMs=300, edgeWidth=112;
    bool magnetic=true, centerMove=true;
    std::vector<std::wstring> blacklist;

    std::wstring modifier(const wchar_t* separator=L"+") const {
        std::wstring text;
        for (unsigned i=0;i<std::size(keyNames);++i) {
            if (!(keys&(1u<<i))) continue;
            if (!text.empty()) text+=separator;
            text+=keyNames[i];
        }
        return text;
    }
};
inline Settings settings;
// A missing file selects defaults. A read or parse error leaves the caller's
// settings unchanged and returns a diagnostic without user-supplied values.
std::wstring readSettings(Settings& output);
}

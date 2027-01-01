#pragma once
#include <string>
#include <vector>
namespace spin {
struct Settings {
    std::wstring modifier=L"Ctrl+Alt";
    unsigned keys=3;
    int hoverMs=150, collapseMs=300, edgeWidth=112;
    bool magnetic=true, centerMove=true;
    std::vector<std::wstring> blacklist;
};
inline Settings settings;
bool loadSettings();
}

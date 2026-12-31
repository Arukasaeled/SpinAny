#pragma once
#include <windows.h>

namespace spin {
void showHelp(HWND owner, HICON icon, bool activate);
void hideHelp();
bool helpMessage(MSG& message);
}

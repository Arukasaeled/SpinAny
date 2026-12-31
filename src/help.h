#pragma once
#include <windows.h>

namespace spin {
void showHelp(HWND owner, HICON icon, bool activate);
void hideHelp();
void focusHelp();
void helpMenuPoint(POINT& p);
bool helpMessage(MSG& message);
}

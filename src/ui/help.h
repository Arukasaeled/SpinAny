#pragma once
#include <windows.h>

namespace spin {
enum class GuideState { Active, ManualPause, AutoPause };
void setHelpState(GuideState state);
void refreshHelp();
void showHelp(HWND owner, HICON icon, bool activate);
void hideHelp();
void focusHelp();
void helpMenuPoint(POINT& p);
bool helpMessage(MSG& message);
}

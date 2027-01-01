#pragma once
#include <windows.h>
#include "spinany_version.h"

namespace spin {
inline constexpr wchar_t productLabel[]=L"SpinAny " SPINANY_VERSION_TEXT;
enum class GuideState { Active, ManualPause, AutoPause };
void setHelpState(GuideState state);
void refreshHelp();
void showHelp(HWND owner, HICON icon, bool activate);
void hideHelp();
void focusHelp();
void helpMenuPoint(POINT& p);
bool helpMessage(MSG& message);
}

#pragma once
#include <windows.h>

namespace spin {
constexpr UINT startRoll=WM_APP+10, startTilt=WM_APP+11, startMove=WM_APP+12;
constexpr UINT advance=WM_APP+13, finish=WM_APP+14, wheelZoom=WM_APP+15;
constexpr UINT holdNative=WM_APP+16;
constexpr UINT pointerBase=WM_APP+100;
inline constexpr wchar_t overlayClass[]=L"SpinAny.Plane";
constexpr UINT chordChanged=WM_APP+17, safetyKey=WM_APP+18, interruptPointer=WM_APP+21;
bool modifierHeld();
void setMouseModifiers(unsigned keys);
void bypassMouse(bool bypass);
bool startMouse(HWND controller,unsigned keys);
void mouseViews(bool active);
void mouseMenu(bool open);
void cancelMouse();
void stopMouse();
} // namespace spin

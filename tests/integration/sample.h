#pragma once
#include <windows.h>
#include <cstdio>

struct Sample {
    HWND hwnd{};
    PROCESS_INFORMATION process{};
    bool launch(bool web, bool topmost=false) {
        wchar_t command[100]{};
        wcscpy_s(command, web ? L"build\\tests\\fixture.exe --web" : L"build\\tests\\fixture.exe");
        if (topmost) wcscat_s(command,L" --topmost");
        STARTUPINFOW info{sizeof info};
        if (!CreateProcessW(nullptr,command,nullptr,nullptr,FALSE,0,nullptr,nullptr,&info,&process)) return false;
        for (int i=0; i<180; ++i) {
            if (WaitForSingleObject(process.hProcess,50)!=WAIT_TIMEOUT) return false;
            for (HWND w=nullptr;(w=FindWindowExW(nullptr,w,L"SpinAnyFixture",nullptr));) {
                DWORD p{};
                GetWindowThreadProcessId(w,&p);
                if (p!=process.dwProcessId) continue;
                hwnd=w;
                wchar_t title[256]{};
                GetWindowTextW(hwnd,title,256);
                if (!wcsncmp(title,L"ready ",6)) return true;
                if (!wcsncmp(title,L"WebView2",8)) { printf("%ls\n",title); return false; }
            }
        }
        return false;
    }
    ~Sample() {
        if (process.hProcess) {
            if (hwnd && WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT) PostMessageW(hwnd, WM_CLOSE,0,0);
            WaitForSingleObject(process.hProcess,4000);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        }
    }
};

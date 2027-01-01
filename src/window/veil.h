#pragma once

#include <windows.h>

namespace spin {

int guardMain(const wchar_t* args);

class Veil {
public:
    Veil() = default;
    Veil(const Veil&) = delete;
    Veil& operator=(const Veil&) = delete;
    ~Veil() { restore(); }

    static void recover(DWORD onlyPid=0);
    bool hide(HWND window);
    void restore();
    bool intact() const;
    bool peek();
    bool unpeek();
    bool peeking() const { return peeking_; }

private:
    friend int guardMain(const wchar_t*);
    struct Original {
        HWND window = nullptr;
        HANDLE cookie = nullptr;
        DWORD pid = 0, added = 0;
        COLORREF key = 0;
        DWORD flags = 0;
        BYTE alpha = 255;

        HANDLE peekCookie() const;
        HANDLE token() const;
        bool native() const;
        bool restoreOpacity() const;
        bool reveal(bool release) const;
    } original_;

    bool peeking_ = false;
    struct Guard;
    static Guard guard_; // All Veils are owned by the UI thread.
};

} // namespace spin

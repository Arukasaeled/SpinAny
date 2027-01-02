#include "veil.h"

#include <cwchar>
#include <vector>

namespace spin {

static constexpr wchar_t marker[] = L"SpinAny.Veil";
// DirectComposition windows (e.g. Chrome/Electron) can remain the first
// WindowFromPoint hit even at alpha zero. Pass hits through the entire HWND.
// Window properties vanish when a HWND is destroyed. Preserve just the
// original alpha/style and matching cookie if both controller and guard die.
static constexpr wchar_t record[]=L"SpinAny.Recovery.v1";
static constexpr wchar_t savedToken[]=L"SpinAny.Original";
static void forget(HWND window) {
    RemovePropW(window,record);
    RemovePropW(window,savedToken);
}
static constexpr DWORD mask = WS_EX_LAYERED | WS_EX_TRANSPARENT;
static bool responds(HWND window) {
    return SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_BLOCK | SMTO_ABORTIFHUNG,
                               150, nullptr) != 0;
}

// Mark a native peek on the HWND itself. If the controller dies during a
// peek, the helper must leave any new application-owned alpha/style intact.
HANDLE Veil::Original::peekCookie() const {
    return reinterpret_cast<HANDLE>(reinterpret_cast<ULONG_PTR>(cookie) ^ 2);
}

HANDLE Veil::Original::token() const {
    DWORD current = 0;
    if (!window || !cookie || !GetWindowThreadProcessId(window, &current) || current != pid)
        return nullptr;
    HANDLE value = GetPropW(window, marker);
    return value == cookie || value == peekCookie() ? value : nullptr;
}

bool Veil::Original::native() const {
    const DWORD style = GetWindowLongW(window, GWL_EXSTYLE);
    if ((style & mask) != (mask & ~added)) return false;
    if (added & WS_EX_LAYERED) return true;
    DWORD currentFlags{};
    COLORREF currentKey{};
    BYTE currentAlpha{};
    return GetLayeredWindowAttributes(window, &currentKey, &currentAlpha, &currentFlags) &&
           currentFlags == flags && (!(flags & LWA_COLORKEY) || currentKey == key) &&
           (!(flags & LWA_ALPHA) || currentAlpha == alpha);
}

bool Veil::Original::restoreOpacity() const {
    return SetLayeredWindowAttributes(window, key, alpha, flags ? flags : LWA_ALPHA) != FALSE;
}

bool Veil::Original::reveal(bool release) const {
    const HANDLE state = token();
    if (!state) return false;
    if (state == peekCookie()) {
        if (!release) return true;
        forget(window);
        return RemovePropW(window,marker)!=nullptr;
    }
    DWORD style = GetWindowLongW(window, GWL_EXSTYLE);
    if ((style & WS_EX_LAYERED) && !restoreOpacity() && !(added & WS_EX_LAYERED)) return false;
    if (style & added) {
        // SetWindowLong sends synchronous style notifications on the app's
        // thread. Leave the guard armed if that thread has stopped pumping.
        if (!responds(window) || token() != cookie) return false;
        style = GetWindowLongW(window, GWL_EXSTYLE);
        if (style & added) {
            SetLastError(0);
            if (!SetWindowLongW(window, GWL_EXSTYLE, style & ~added) && GetLastError()) return false;
        }
    }
    RedrawWindow(window, nullptr, nullptr, RDW_ERASE | RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
    if (token() != cookie) return false;
    if (release) {
        forget(window);
        return RemovePropW(window,marker)!=nullptr;
    }
    return SetPropW(window, marker, peekCookie()) != FALSE;
}

// One sleeping helper for the entire desktop. Only the controller owns a write
// handle. Every hide waits for an acknowledgement *before* mutating the HWND.
struct Veil::Guard {
    struct Change {
        Original saved;
        bool remove;
    };
    HANDLE process{}, writer{}, ready{};
    unsigned users{};
    bool failed{}, deferred{};

    bool start();
    bool alive() const {
        return !failed && process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    }
    void stop() {
        if (writer) CloseHandle(writer);
        if (ready) CloseHandle(ready);
        if (process) {
            // Deferred recovery may outlive the controller. EOF hands over
            // the remaining records without holding up the exit command.
            if (!deferred) WaitForSingleObject(process, 1000);
            CloseHandle(process);
        }
        *this = {};
    }
    bool send(const Original& saved, bool remove) {
        Change change{saved, remove};
        DWORD bytes{};
        return alive() && WriteFile(writer, &change, sizeof change, &bytes, nullptr) &&
               bytes == sizeof change;
    }
    bool arm(const Original& saved) {
        if ((users || start()) && send(saved, false)) {
            HANDLE wait[] = {process, ready};
            if (WaitForMultipleObjects(2, wait, FALSE, 3000) == WAIT_OBJECT_0 + 1) {
                ++users;
                return true;
            }
        }
        failed = true; // A late acknowledgement must never arm a different HWND.
        if (!users) stop();
        return false;
    }
    void release(const Original& saved) {
        deferred |= saved.token() != nullptr;
        if (!--users) stop();
        else if (!send(saved, true)) failed = true;
    }
};
Veil::Guard Veil::guard_{};

int guardMain(const wchar_t* args) {
    HANDLE reader = nullptr, ready = nullptr;
    if (swscanf_s(args, L"--guard %p %p", &reader, &ready) != 2 ||
        GetFileType(reader) != FILE_TYPE_PIPE) return 1;
    struct Entry {
        Veil::Original saved;
        bool released{};
    };
    std::vector<Entry> active;
    size_t pending{};
    Veil::Guard::Change change{};
    auto retry = [](const Entry& entry) {
        return entry.released && (!entry.saved.token() || entry.saved.reveal(true));
    };
    constexpr DWORD retryDelay = 750;
    auto nextRetry = GetTickCount64();
    for (;;) {
        // While any released target is stalled, keep serving the pipe and
        // periodically retry cleanup as soon as that target pumps again.
        DWORD count{};
        if (pending) {
            if (!PeekNamedPipe(reader, nullptr, 0, nullptr, &count, nullptr)) break;
            if (!count) {
                if (GetTickCount64() >= nextRetry) {
                    pending -= std::erase_if(active, retry);
                    nextRetry = GetTickCount64() + retryDelay;
                } else Sleep(25);
                continue;
            }
        }
        if (!ReadFile(reader, &change, sizeof change, &count, nullptr) || count != sizeof change) break;
        const auto& saved = change.saved;
        if (!saved.window || !saved.cookie || (saved.added & ~mask)) break;
        if (change.remove) {
            for (auto it = active.begin(); it != active.end(); ++it) {
                if (it->saved.window != saved.window || it->saved.cookie != saved.cookie) continue;
                if (!it->released) {
                    if (!it->saved.token()) active.erase(it);
                    else {
                        it->released = true;
                        ++pending;
                    }
                }
                break;
            }
        } else {
            try { active.push_back({saved}); } catch (...) { break; }
            if (!SetEvent(ready)) break;
        }
    }
    CloseHandle(ready);
    CloseHandle(reader);
    // EOF on crash or final release. Restore opacity across *all* applications
    // before any synchronous WM_STYLECHANGING can block on a single one.
    for (auto& [saved, released] : active) {
        if (saved.token() == saved.cookie) saved.restoreOpacity();
        released = true;
    }
    while (!active.empty()) {
        std::erase_if(active, retry);
        if (!active.empty()) Sleep(retryDelay);
    }
    return 0;
}

bool Veil::Guard::start() {
    wchar_t path[MAX_PATH], command[MAX_PATH + 80];
    const DWORD len = GetModuleFileNameW(nullptr, path, MAX_PATH);
    HANDLE reader = nullptr;
    if (!len || len >= MAX_PATH || !CreatePipe(&reader, &writer, nullptr, 0)) return false;
    ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE signal{};
    const HANDLE self = GetCurrentProcess();
    if (ready && SetHandleInformation(reader, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT) &&
        DuplicateHandle(self, ready, self, &signal, EVENT_MODIFY_STATE, TRUE, 0) &&
        swprintf_s(command, L"\"%ls\" --guard %p %p", path, reader, signal) > 0) {
        SIZE_T size{};
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        auto heap = GetProcessHeap();
        auto attributes = size ? static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(HeapAlloc(heap, 0, size)) : nullptr;
        if (attributes && InitializeProcThreadAttributeList(attributes, 1, 0, &size)) {
            HANDLE inherited[] = {reader, signal};
            STARTUPINFOEXW si{};
            si.StartupInfo.cb = sizeof(si);
            si.lpAttributeList = attributes;
            PROCESS_INFORMATION child{};
            if (UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                          inherited, sizeof inherited, nullptr, nullptr) &&
                CreateProcessW(path, command, nullptr, nullptr, TRUE,
                               CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                               nullptr, nullptr, &si.StartupInfo, &child)) {
                CloseHandle(child.hThread);
                process = child.hProcess;
            }
            DeleteProcThreadAttributeList(attributes);
        }
        if (attributes) HeapFree(heap, 0, attributes);
    }
    if (signal) CloseHandle(signal);
    CloseHandle(reader);
    return process != nullptr;
}

void Veil::recover(DWORD onlyPid) {
    EnumWindows([](HWND h,LPARAM pid)->BOOL {
        Original old{};
        old.cookie=GetPropW(h,savedToken);
        if (!old.cookie) return TRUE;
        auto data=reinterpret_cast<ULONG_PTR>(GetPropW(h,record));
        if ((data>>48)!=0x5341) return TRUE;
        old.window=h;
        GetWindowThreadProcessId(h,&old.pid);
        if (pid && old.pid!=DWORD(pid)) return TRUE;
        old.key=DWORD(data&0xffffff);
        old.alpha=BYTE(data>>24);
        old.flags=DWORD((data>>32)&3);
        old.added=(data&(1ull<<34)?WS_EX_LAYERED:0)|(data&(1ull<<35)?WS_EX_TRANSPARENT:0);
        if (old.token() && !IsHungAppWindow(h)) old.reveal(true);
        return TRUE;
    },onlyPid);
}

bool Veil::hide(HWND window) {
    if (original_.window) return original_.window == window && unpeek();
    Original saved{};
    if (!window || !GetWindowThreadProcessId(window, &saved.pid) || GetPropW(window, marker))
        return false;
    const DWORD style = GetWindowLongW(window, GWL_EXSTYLE);
    // UpdateLayeredWindow surfaces have no recoverable constant-alpha state.
    if ((style & WS_EX_LAYERED) &&
        (!GetLayeredWindowAttributes(window, &saved.key, &saved.alpha, &saved.flags) ||
         !(saved.flags & (LWA_ALPHA | LWA_COLORKEY)))) return false;
    LARGE_INTEGER ticks{};
    QueryPerformanceCounter(&ticks);
    saved.cookie = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(ticks.QuadPart) | 1);
    saved.window = window;
    saved.added = mask & ~style;
    if (!guard_.arm(saved)) return false;
    const ULONG_PTR data=(0x5341ull<<48) | (saved.key&0xffffff) | (ULONG_PTR(saved.alpha)<<24) |
        (ULONG_PTR(saved.flags&3)<<32) | (saved.added&WS_EX_LAYERED?1ull<<34:0) |
        (saved.added&WS_EX_TRANSPARENT?1ull<<35:0);
    if (!SetPropW(window,record,reinterpret_cast<HANDLE>(data)) || !SetPropW(window,savedToken,saved.cookie)) {
        forget(window);
        guard_.release(saved);
        return false;
    }
    original_ = saved;
    peeking_ = true;
    DWORD pid = 0;
    if (!GetWindowThreadProcessId(window, &pid) || pid != saved.pid ||
        GetPropW(window, marker) || !SetPropW(window, marker, saved.peekCookie()) || !unpeek()) {
        restore();
        return false;
    }
    return true;
}

bool Veil::intact() const {
    if (!original_.window || !guard_.alive()) return false;
    const HANDLE state = original_.token();
    if (peeking_) return state == original_.peekCookie() && original_.native();
    if (state != original_.cookie) return false;
    BYTE alpha = 255;
    DWORD flags = 0;
    return (GetWindowLongW(original_.window, GWL_EXSTYLE) & mask) == mask &&
           GetLayeredWindowAttributes(original_.window, nullptr, &alpha, &flags) &&
           (flags & LWA_ALPHA) && !alpha;
}

bool Veil::peek() {
    if (!intact()) return false;
    if (peeking_) return true;
    if (!original_.reveal(false)) return false;
    peeking_ = true;
    return intact();
}

bool Veil::unpeek() {
    if (!peeking_) return intact();
    const HWND window = original_.window;
    // Changing extended styles sends synchronous messages. Check before
    // initial concealment and again after any period of native interaction.
    if (!responds(window) ||
        !intact() || !SetPropW(window, marker, original_.cookie)) return false;
    peeking_ = false;
    if (original_.added)
        SetWindowLongW(window, GWL_EXSTYLE, GetWindowLongW(window, GWL_EXSTYLE) | mask);
    return SetLayeredWindowAttributes(window, original_.key, 0, original_.flags | LWA_ALPHA) && intact();
}

void Veil::restore() {
    if (!original_.window) return;
    original_.reveal(true);
    guard_.release(original_);
    original_ = {};
    peeking_ = false;
}

} // namespace spin

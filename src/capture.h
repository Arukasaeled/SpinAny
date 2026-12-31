#pragma once

#include <windows.h>
#include <memory>

struct ID3D11Device;
struct ID3D11Texture2D;

namespace spin {

class Capture {
public:
    Capture();
    ~Capture();
    HRESULT start(HWND source, ID3D11Device* device, HWND notifyWindow, UINT frameMessage);
    void stop();
    void redirect(HWND notifyWindow);

    // S_OK returns a COM reference to the WGC surface. Release it and any
    // shader views before the next call or stop(). S_FALSE means no new image.
    HRESULT next(ID3D11Texture2D** texture, int* width, int* height);
    // Reuse the held frame for pose-only redraws, with the same release rule.
    ID3D11Texture2D* mipmapped();
    HRESULT current(ID3D11Texture2D** texture);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace spin

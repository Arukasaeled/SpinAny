#pragma once

#include <windows.h>
#include <memory>

struct ID3D11Device;
struct ID3D11ShaderResourceView;

namespace spin {

// Borrowed from the capture until the next frame, resize or stop.
struct FrameView {
    ID3D11ShaderResourceView* resource{};
    UINT width{},height{};
    bool mips{};
};

class Capture {
public:
    Capture();
    ~Capture();
    HRESULT start(HWND source, ID3D11Device* device, HWND notifyWindow, UINT frameMessage);
    void stop();
    void redirect(HWND notifyWindow);

    HRESULT next(int& width, int& height);
    bool hasFrame() const;
    HRESULT sample(bool preferMips, FrameView& frame);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace spin

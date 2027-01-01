#pragma once

#include "scene/plane.h"
#include <windows.h>
#include <array>
#include <memory>

struct ID3D11Device;
struct ID3D11Texture2D;

namespace spin {

struct Paint {
    float u0=0, v0=0, u1=1, v1=1; // Source UV rectangle. Reversing u mirrors it.
    float depth=0;
    HWND back=nullptr;           // Show this window's title and icon in place of its image.
    float aspect=0;              // Back card aspect, or derive from the cropped source.
    std::array<float,4> selection{}; // Local UV, before crop or mirror.
    float fit=0;                 // Source aspect / face aspect. Zero means stretch.
    std::array<float,2> pin{};
    float opacity=1;
    bool mips=false;
};

class Renderer {
public:
    Renderer();
    ~Renderer();
    HRESULT start(HWND overlay);
    ID3D11Device* device() const;
    HRESULT draw(ID3D11Texture2D* source, const Plane& plane, Bounds viewport, Paint paint={});
    void stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace spin

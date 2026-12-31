Texture2D windowTexture : register(t0);
SamplerState linearClamp : register(s0);

cbuffer PaintData : register(b0) {
    float4 mapping;     // UV origin and signed extent
    float4 limits;      // First and last texel centers of the crop
    float4 selection;
    float2 textureSize;
    float depth;
    float decorated;
    float2 fit;
    float2 pin;
    float opacity, mips;
    float2 padding;
};

struct Pixel {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float light : TEXCOORD1;
};

Pixel VS(float3 xyw : POSITION, float2 uv : TEXCOORD0, float light : TEXCOORD1) {
    Pixel output;
    output.position = float4(xyw.xy, 0, xyw.z);
    output.uv = uv;
    output.light = light;
    return output;
}

float4 tap(float2 uv) {
    // Clamp each tap, including the bilinear footprint, to the selected tile.
    return windowTexture.SampleLevel(linearClamp, clamp(uv, limits.xy, limits.zw), 0);
}

float4 filtered(float2 uv, float2 dx, float2 dy) {
    // Native and cropped WGC images have only LOD 0. Integrate over the projected screen pixel in source
    // texels, independently along both axes. No mip generation or image copy.
    float2 a = dx * textureSize, b = dy * textureSize;
    float2 lengths = float2(dot(a,a), dot(b,b));
    const float onset = 1.16;
    float4 result = 0;
    [branch] if (mips > 0) {
        result = windowTexture.SampleGrad(linearClamp, uv, dx, dy);
    } else if (max(lengths.x, lengths.y) <= onset*onset) {
        result = tap(uv);
    } else {
        float2 extent = sqrt(lengths);
        float2 count = clamp(ceil(extent-(onset-1)), 1.0, 12.0);
        // Give the foreshortened axis extra taps when the other is close to
        // 1:1. Bound the total by 36 even during the edge-on phase of a flip.
        count = min(count, max(6, floor(36/count.yx)));
        // Start the second tap at the center to avoid a moving sharp/soft seam.
        float2 spacing = saturate((extent-onset)*5) / count;
        dx *= spacing.x;
        dy *= spacing.y;
        float2 start = uv - 0.5 * ((count.x-1)*dx + (count.y-1)*dy);
        float4 sum = 0;
        [loop] for (int y=0; y<(int)count.y; ++y) {
            [loop] for (int x=0; x<(int)count.x; ++x)
                sum += tap(start + y*dy + x*dx);
        }
        result = sum / (count.x * count.y);
    }
    return result;
}

float4 decorate(float4 color, float2 uv, float2 dx, float2 dy, float2 unit) {
    if (selection.z > selection.x) {
        float2 edge = min(uv-selection.xy, selection.zw-uv) / unit;
        float d = min(edge.x, edge.y);
        // A light line with dark rims remains visible over white or black apps.
        if (d < 0) color.rgb = color.rgb*0.52 + float3(0.02,0.06,0.10)*color.a;
        color = lerp(color, float4(0.03,0.16,0.30,1), saturate(2.3-abs(d)));
        color = lerp(color, float4(0.68,0.95,1,1), saturate(1.3-abs(d)));
    }
    if (pin.y > 0) {
        // Invert the local UV Jacobian to measure the pin head in screen pixels.
        float2 q = uv - pin;
        float det = dx.x*dy.y - dx.y*dy.x;
        if (abs(det) > 1e-12) {
            float2 p = float2(q.x*dy.y-q.y*dy.x, q.y*dx.x-q.x*dx.y) / det;
            float r = length(p);
            color.rgb *= 1 - 0.42*saturate((9-length(p-float2(0,2)))*0.3);
            color = lerp(color, float4(1,1,1,1), saturate(6.5-r));
            color = lerp(color, float4(0.93,0.17,0.20,1), saturate(5-r));
            color.rgb += 0.65*saturate(1.8-length(p+float2(1.4,1.4)));
        }
    }
    return color;
}

float4 PS(Pixel input) : SV_TARGET {
    float2 dx = ddx(input.uv), dy = ddy(input.uv);
    float2 unit = max(abs(dx)+abs(dy), 1e-7);
    float2 face = (input.uv-0.5)*fit + 0.5;
    float2 scale = fit * mapping.zw;
    float4 color = float4(0.066,0.102,0.162,1); // Aspect-preserving cube margins
    [branch] if (all(abs(face-0.5) <= 0.5))
        color = filtered(mapping.xy + face*mapping.zw, dx*scale, dy*scale);

    // Keep neutral planes neutral in the interior. Fade receding corners and
    // put a small contact shadow inside the HRGN, never across adjacent apps.
    float2 nearEdge = input.uv/unit, farEdge = (1-input.uv)/unit;
    float rim = min(nearEdge.x,nearEdge.y), shadow = min(farEdge.x,farEdge.y);
    float fade = min(0.08,0.2*saturate(rcp(input.position.w)-1) + 0.075*depth);
    float shade = exp2(-0.090*shadow*shadow);
    color.rgb *= input.light * (1-fade) * (1-0.15*shade);
    color.rgb += 0.12*color.a*saturate(1.6-rim);
    [branch] if (decorated > 0)
        color = decorate(color, input.uv, dx, dy, unit);
    color.rgb = min(color.rgb, color.a);
    return color * opacity * saturate(min(rim,shadow) + 0.5);
}

// GlassNote — Compile-time HLSL Apple Liquid Glass Surface Shader (VS 4.0 + PS 4.0)
// Renders analytical G2 continuous Apple Squircle (k=4.4), L1 tint + safety veil,
// L2 1px physical directional Fresnel inner specular highlight, 1px hairline outer border,
// micro-frosted dither, and zero-idle-cost cursor radial sheen in a single draw call.

cbuffer GlassParams : register(b0) {
    float4 sizeAndDpi;         // (widthPx, heightPx, dpiScale, cornerRadiusDip)
    float4 cursorAndFlags;     // (cursorDipX, cursorDipY, cursorSheenRadiusDip, cursorHovering)
    float4 tintFill;           // L1 Morandi glass tint RGBA
    float4 safetyVeil;         // L1 adaptive luminance safety veil RGBA
    float4 fresnelTopLeft;     // L2 top-left Fresnel highlight RGBA
    float4 fresnelBottomRight; // L2 bottom-right Fresnel highlight RGBA
    float4 outerHairline;      // L2 outer 1px hairline border RGBA
    float4 cursorSheen;        // L2 hover cursor sheen RGBA
    float4 dragHandlePill;     // L2 hover top drag pill RGBA (from ThemeTokens)
    float4 extra;              // (surfaceOpacity, isTier3Solid, showTopDragHint, isDark)
};

struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint vertexId : SV_VertexID) {
    VSOut o;
    // Fullscreen triangle covering clip space [-1, 1] x [-1, 1]
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    o.uv = uv;
    o.pos = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    return o;
}

// Analytical Euclidean-normalized SDF for a G2 continuous Apple Squircle (k = 4.4)
float squircleSdfDip(float2 posDip, float2 sizeDip, float radiusDip) {
    const float k = 4.4;
    float2 halfSize = sizeDip * 0.5;
    float r = min(radiusDip, min(halfSize.x, halfSize.y));
    float2 p = abs(posDip - halfSize);
    float2 inner = max(halfSize - float2(r, r), float2(0.0, 0.0));
    float2 q = p - inner;

    float dist = max(q.x, q.y) - r;
    if (q.x > 0.0 && q.y > 0.0 && r > 1e-4) {
        float2 u = abs(q) / r;
        float uxk = pow(max(u.x, 1e-6), k);
        float uyk = pow(max(u.y, 1e-6), k);
        float sum = uxk + uyk;
        float s = pow(max(sum, 1e-6), 1.0 / k);
        float invNorm = pow(max(sum, 1e-6), (1.0 / k) - 1.0);
        float2 grad = float2(pow(max(u.x, 1e-6), k - 1.0), pow(max(u.y, 1e-6), k - 1.0)) * invNorm;
        float gradLen = max(length(grad), 0.72);
        dist = (s - 1.0) * r / gradLen;
    }
    return dist;
}

void sourceOverPremul(inout float3 dstRgb, inout float dstA, float3 srcRgb, float srcA) {
    float a = saturate(srcA);
    dstRgb = srcRgb * a + dstRgb * (1.0 - a);
    dstA = a + dstA * (1.0 - a);
}

float microNoise(float2 pixelPos) {
    float h = dot(pixelPos, float2(12.9898, 78.233));
    return frac(sin(h) * 43758.5453) - 0.5;
}

float4 PSMain(VSOut input) : SV_Target {
    float2 sizePx = max(sizeAndDpi.xy, float2(1.0, 1.0));
    float dpiScale = max(sizeAndDpi.z, 0.5);
    float cornerRadiusDip = max(sizeAndDpi.w, 0.0);

    float2 sizeDip = sizePx / dpiScale;
    float2 posPx = input.pos.xy;
    float2 posDip = posPx / dpiScale;

    float distDip = squircleSdfDip(posDip, sizeDip, cornerRadiusDip);
    float distPx = distDip * dpiScale;

    // 1px analytical anti-aliasing on exterior squircle boundary
    float shapeMask = saturate(0.5 - distPx);
    if (shapeMask <= 0.0005) {
        return float4(0.0, 0.0, 0.0, 0.0);
    }

    // L1: Adaptive luminance safety veil + Morandi glass tint
    float3 colRgb = float3(0.0, 0.0, 0.0);
    float colA = 0.0;
    if (extra.y > 0.5) {
        // Tier 3 HighContrastSolid: opaque frosted card
        sourceOverPremul(colRgb, colA, tintFill.rgb, max(tintFill.a, 0.96));
    } else {
        sourceOverPremul(colRgb, colA, safetyVeil.rgb, safetyVeil.a);
        sourceOverPremul(colRgb, colA, tintFill.rgb, tintFill.a);
    }

    // Subtle curved liquid-glass top sheen (gentle refractive depth without harming text contrast)
    float topDepth = saturate(1.0 - input.uv.y * 2.8);
    float depthLift = (extra.w > 0.5) ? 0.025 : 0.045;
    sourceOverPremul(colRgb, colA, float3(1.0, 1.0, 1.0), topDepth * depthLift * (1.0 - extra.y * 0.6));

    // L2: Cursor radial sheen (drawn strictly while hovering; zero cost/contribution at rest)
    if (cursorAndFlags.w > 0.5 && extra.y < 0.5) {
        float sheenRadius = max(cursorAndFlags.z, 1.0);
        float dCursor = length(posDip - cursorAndFlags.xy);
        float falloff = pow(saturate(1.0 - dCursor / sheenRadius), 2.1);
        sourceOverPremul(colRgb, colA, cursorSheen.rgb, cursorSheen.a * falloff);
    }

    // Micro-frosted grain to suppress 8-bit quantization banding (strict premul invariant: rgb <= colA)
    float grain = microNoise(posPx) * 0.006;
    colRgb = clamp(colRgb + grain * colA, 0.0, colA);

    // L2: Physical 1px directional Fresnel inner specular highlight
    // Positioned at [-2.25, -0.75] px so it sits crisply inside the 1px outer hairline
    float innerRing = smoothstep(-2.45, -1.55, distPx) * (1.0 - smoothstep(-1.10, -0.45, distPx));
    float diag = saturate(input.uv.x * 0.52 + input.uv.y * 0.48);
    float4 fresnelCol = lerp(fresnelTopLeft, fresnelBottomRight, diag);
    // Boost top-left corner specular slightly for authentic Apple Liquid Glass rim refraction
    float topLeftBoost = pow(saturate(1.0 - diag), 2.0) * 0.12;
    sourceOverPremul(colRgb, colA, fresnelCol.rgb, saturate(fresnelCol.a + topLeftBoost) * innerRing);

    // L2: Physical 1px outer hairline border (prevents light-on-white / dark-on-black bleed)
    float hairlineMask = smoothstep(-1.25, -0.55, distPx) * (1.0 - smoothstep(-0.10, 0.45, distPx));
    sourceOverPremul(colRgb, colA, outerHairline.rgb, outerHairline.a * hairlineMask);

    // Optional refined top grab handle pill shown only when hovering drag strip (0 chrome at rest)
    if (extra.z > 0.5 && dragHandlePill.a > 0.001) {
        float2 pillCenter = float2(sizeDip.x * 0.5, 11.0);
        float2 pillHalf = float2(18.0, 1.75);
        float2 pd = abs(posDip - pillCenter) - (pillHalf - float2(pillHalf.y, pillHalf.y));
        float pillDistPx = (length(max(pd, 0.0)) + min(max(pd.x, pd.y), 0.0) - pillHalf.y) * dpiScale;
        float pillMask = saturate(0.5 - pillDistPx);
        sourceOverPremul(colRgb, colA, dragHandlePill.rgb, dragHandlePill.a * pillMask);
    }

    float finalScale = shapeMask * saturate(extra.x);
    colRgb = clamp(colRgb, 0.0, colA);
    return float4(colRgb * finalScale, colA * finalScale);
}

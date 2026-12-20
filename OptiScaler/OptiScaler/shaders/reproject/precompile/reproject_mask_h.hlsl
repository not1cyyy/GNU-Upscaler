cbuffer Params : register(b0)
{
    uint ScreenWidth;
    uint ScreenHeight;
    float InvScreenWidth;
    float InvScreenHeight;
    
    uint DepthWidth;
    uint DepthHeight;
    float2 _Pad0;
    
    float UiDiffThreshold;
    float DepthCutoff;
    float DitherWidthPx;
    uint CutoffExpandPx;
    
    uint EdgeMode;
    uint ShowStaticElements;
    uint InvertedDepth;
    uint FakeFrame; // need to provide fakePresent

    float TanHalfFovX;
    float TanHalfFovY;
    float InvTanHalfFovX;
    float InvTanHalfFovY;
    
    float4 CameraRight;
    float4 CameraUp;
    float4 CameraForward;
    float4 Calibration; // yawFromX, yawFromY, pitchFromX, pitchFromY

    float PixelAngle;
    float YawSign;
    float PitchSign;
    uint LateLatch;

    int2 MouseDelta;
    int2 SimStartMouse;

    float4 CameraDelta;

    float CameraNear;
    float CameraFar; // 0 = infinite
    uint CacheSize;
    float InvCacheSize;

    uint CacheEnabled;
    uint CacheReset;
    float CacheDecay;
    float CacheMaxDistance;

    float4 PrevViewX;
    float4 PrevViewY;
    float4 PrevViewZ;
    float4 PrevViewMove;

    float2 MvToUv;
    uint MvWidth;
    uint MvHeight;

    float OrbitPivotDepth;
    uint ThirdPersonProtect;
    float MaxWarpAngleRad;
    float _Pad1;
};

Texture2D<float> Depth : register(t2);
Texture2D<float2> Velocity : register(t10);

#ifdef VK_MODE
[[vk::image_format("r8")]]
#endif
RWTexture2D<float> DepthMaskTempOut : register(u1);
#ifdef VK_MODE
[[vk::image_format("r8")]]
#endif
RWTexture2D<float> DepthMaskOut : register(u2);

float LinearViewZDepth(float d)
{
    float nd = InvertedDepth != 0 ? (1.0f - d) : d;
    float nearToFar = CameraFar > 0.0f ? (CameraNear / CameraFar) : 0.0f;
    float denom = 1.0f - nd * (1.0f - nearToFar);
    if (denom < 1e-6f)
        return 1e6f;
    return CameraNear / denom;
}

float DistanceAt(int2 p)
{
    int2 clamped = clamp(p, int2(0, 0), int2(int(DepthWidth) - 1, int(DepthHeight) - 1));
    return LinearViewZDepth(Depth.Load(int3(clamped, 0)));
}

float2 SampleVelocityUv(float2 uv)
{
    int2 mvMax = int2(int(MvWidth) - 1, int(MvHeight) - 1);
    int2 mvCoord = clamp(int2(saturate(uv) * float2(MvWidth, MvHeight)), int2(0, 0), mvMax);
    return Velocity.Load(int3(mvCoord, 0)) * MvToUv;
}

bool IsThirdPersonCharacter(int2 p)
{
    float2 depthSize = float2(DepthWidth, DepthHeight);
    float2 offset = (float2(p) + 0.5f - depthSize * 0.5f) / float(DepthHeight);
    if (abs(offset.x) > 0.67f || offset.y < -0.42f)
        return false;

    float z = DistanceAt(p);
    float maxFar = CameraFar > 0.0f ? CameraFar * 0.99f : 1e5f;
    if (z < OrbitPivotDepth * 0.25f || z > OrbitPivotDepth * 1.40f || z >= maxFar)
        return false;

    float2 uv = (float2(p) + 0.5f) / depthSize;

    // Horizontal foreground silhouette probe at multiple spans (narrow limb + broad torso)
    int dx = max(1, int(DepthHeight * 0.08f));
    float left = max(DistanceAt(p - int2(dx, 0)), DistanceAt(p - int2(3 * dx, 0)));
    float right = max(DistanceAt(p + int2(dx, 0)), DistanceAt(p + int2(3 * dx, 0)));
    left = max(left, DistanceAt(p - int2(6 * dx, 0)));
    right = max(right, DistanceAt(p + int2(6 * dx, 0)));

    if (uv.x > 0.085f && uv.x < 0.915f)
    {
        left = max(left, DistanceAt(int2(int(DepthWidth * 0.085f), p.y)));
        right = max(right, DistanceAt(int2(int(DepthWidth * 0.915f), p.y)));
    }

    bool silhouette = min(left, right) > z * 1.09f;

    // Motion-vector consistency refinement when previous camera basis is valid
    if (MvWidth > 0 && MvHeight > 0 && dot(PrevViewZ.xyz, PrevViewZ.xyz) > 0.5f)
    {
        float2 ndc = uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f);
        float3 ray = float3(ndc * float2(TanHalfFovX, TanHalfFovY), 1.0f);
        float3 prevRay = float3(dot(ray, PrevViewX.xyz), dot(ray, PrevViewY.xyz), dot(ray, PrevViewZ.xyz));
        if (PrevViewMove.w > 0.0f)
            prevRay = prevRay * z + PrevViewMove.xyz * PrevViewMove.w;

        float2 sampleUv = SampleVelocityUv(uv);
        if (prevRay.z > 1e-5f && all(abs(sampleUv) <= 1.0f))
        {
            float2 prevNdc = (prevRay.xy / prevRay.z) * float2(InvTanHalfFovX, InvTanHalfFovY);
            float2 expectedUv = prevNdc * float2(0.5f, -0.5f) + 0.5f;
            float2 expectedPx = (expectedUv - uv) * depthSize;
            float2 actualPx = sampleUv * depthSize;
            float speed = length(expectedPx);
            float residual = length(actualPx - expectedPx);
            float noise = max(2.5f, float(DepthHeight) * 0.0025f);

            if (speed > noise && residual < max(noise * 0.6f, speed * 0.12f))
            {
                silhouette = false;
            }
            else if (!silhouette && residual > max(noise, speed * 0.24f))
            {
                float2 probeUv = float2(float(3 * dx) / depthSize.x, 0.0f);
                float2 a = SampleVelocityUv(uv - probeUv);
                float2 b = SampleVelocityUv(uv + probeUv);
                bool neighbours = (all(abs(a) <= 1.0f) && length((a - sampleUv) * depthSize) > noise) ||
                                  (all(abs(b) <= 1.0f) && length((b - sampleUv) * depthSize) > noise);
                silhouette = neighbours && (length(actualPx) < speed * 0.8f || max(left, right) > z * 1.05f);
            }
        }
    }

    return silhouette;
}

// Shared row tile for 1x-per-pixel classification + LDS horizontal dilation (supports radius 0..8)
groupshared uint s_RowMask[16][32];

// Depth mask prepass, horizontal part
// Thresholds depth (or detects 3rd-person character silhouette) and expands the cutout by CutoffExpandPx along X
// With CutoffExpandPx == 0 the vertical pass is skipped and the result goes straight to the final mask
[numthreads(16, 16, 1)]
void CSMain(uint3 dispatchThreadID : SV_DispatchThreadID, uint3 groupThreadID : SV_GroupThreadID, uint3 groupID : SV_GroupID)
{
    int2 pixelCoord = int2(dispatchThreadID.xy);
    int maxX = int(DepthWidth) - 1;

    if (ThirdPersonProtect != 0 && OrbitPivotDepth > 0.0f && CameraNear > 0.0f)
    {
        int r = clamp(int(CutoffExpandPx), 0, 8);
        int tileW = 16 + 2 * r;
        int rowY = int(groupID.y * 16 + groupThreadID.y);
        int baseX = int(groupID.x * 16) - r;
        bool rowValid = rowY < int(DepthHeight);

        int lx0 = int(groupThreadID.x);
        int sx0 = clamp(baseX + lx0, 0, maxX);
        s_RowMask[groupThreadID.y][lx0] = (rowValid && IsThirdPersonCharacter(int2(sx0, rowY))) ? 1u : 0u;

        int lx1 = lx0 + 16;
        if (lx1 < tileW)
        {
            int sx1 = clamp(baseX + lx1, 0, maxX);
            s_RowMask[groupThreadID.y][lx1] = (rowValid && IsThirdPersonCharacter(int2(sx1, rowY))) ? 1u : 0u;
        }

        GroupMemoryBarrierWithGroupSync();

        if (pixelCoord.x >= int(DepthWidth) || pixelCoord.y >= int(DepthHeight))
            return;

        uint hit = 0u;
        for (int dx = -r; dx <= r; ++dx)
            hit |= s_RowMask[groupThreadID.y][lx0 + r + dx];

        float mask = hit != 0u ? 1.0f : 0.0f;

        if (r == 0)
            DepthMaskOut[pixelCoord] = mask;
        else
            DepthMaskTempOut[pixelCoord] = mask;
        return;
    }

    int radius = int(CutoffExpandPx);

    if (radius <= 8)
    {
        int r = clamp(radius, 0, 8);
        int tileW = 16 + 2 * r;
        int rowY = int(groupID.y * 16 + groupThreadID.y);
        int baseX = int(groupID.x * 16) - r;
        int sy = clamp(rowY, 0, int(DepthHeight) - 1);

        int lx0 = int(groupThreadID.x);
        int sx0 = clamp(baseX + lx0, 0, maxX);
        float d0 = Depth.Load(int3(sx0, sy, 0));
        s_RowMask[groupThreadID.y][lx0] = (InvertedDepth ? (d0 > DepthCutoff) : (d0 < DepthCutoff)) ? 1u : 0u;

        int lx1 = lx0 + 16;
        if (lx1 < tileW)
        {
            int sx1 = clamp(baseX + lx1, 0, maxX);
            float d1 = Depth.Load(int3(sx1, sy, 0));
            s_RowMask[groupThreadID.y][lx1] = (InvertedDepth ? (d1 > DepthCutoff) : (d1 < DepthCutoff)) ? 1u : 0u;
        }

        GroupMemoryBarrierWithGroupSync();

        if (pixelCoord.x >= int(DepthWidth) || pixelCoord.y >= int(DepthHeight))
            return;

        uint hit = 0u;
        for (int dx = -r; dx <= r; ++dx)
            hit |= s_RowMask[groupThreadID.y][lx0 + r + dx];

        float mask = hit != 0u ? 1.0f : 0.0f;

        if (r == 0)
            DepthMaskOut[pixelCoord] = mask;
        else
            DepthMaskTempOut[pixelCoord] = mask;
        return;
    }

    if (pixelCoord.x >= int(DepthWidth) || pixelCoord.y >= int(DepthHeight))
        return;

    // Cutout if any depth in the window crosses the cutoff, so only min/max is needed
    float minDepth = 1.0f;
    float maxDepth = 0.0f;

    for (int x = -radius; x <= radius; ++x)
    {
        int sampleX = clamp(pixelCoord.x + x, 0, maxX);
        float d = Depth.Load(int3(sampleX, pixelCoord.y, 0));
        minDepth = min(minDepth, d);
        maxDepth = max(maxDepth, d);
    }

    bool isCutout = InvertedDepth ? (maxDepth > DepthCutoff) : (minDepth < DepthCutoff);
    float mask = isCutout ? 1.0f : 0.0f;

    if (radius == 0)
        DepthMaskOut[pixelCoord] = mask;
    else
        DepthMaskTempOut[pixelCoord] = mask;
}

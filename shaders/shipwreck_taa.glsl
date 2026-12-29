// Shared Temporal Anti-Aliasing resolve for the 3D Shipwreck biome.
// Included by shipwreck_taa.frag (1x depth) and shipwreck_taa_msaa.frag (MSAA depth),
// each of which defines fetchDepth(ivec2 px).
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(constant_id = 1) const bool fastTaa = false;

layout(set = 0, binding = 0, std140) uniform TaaUniforms {
    mat4 reproj;         // prevUnjitteredVP * inverse(curJitteredVP)
    vec4 jitterAndTexel; // xy = current jitter in UV, zw = 1 / sceneSize
    vec4 params;         // x = baseAlpha (1.0 on reset), y = sceneW, z = sceneH, w = unused
} taa;
layout(set = 0, binding = 1) uniform sampler2D currentTex;
layout(set = 0, binding = 2) uniform sampler2D historyTex;

float luma(vec3 c) {
    return dot(c, vec3(0.2126, 0.7152, 0.0722));
}
vec3 tonemap(vec3 c) {
    c = max(c, vec3(0.0));
    return c / (1.0 + luma(c));
}
vec3 invTonemap(vec3 c) {
    return c / max(1.0 - luma(c), 1e-4);
}
vec3 rgbToYCoCg(vec3 c) {
    return vec3(
        0.25 * c.r + 0.5 * c.g + 0.25 * c.b,
        0.5  * c.r             - 0.5  * c.b,
       -0.25 * c.r + 0.5 * c.g - 0.25 * c.b);
}
vec3 yCoCgToRgb(vec3 c) {
    float tmp = c.x - c.z;
    return vec3(tmp + c.y, c.x + c.z, tmp - c.y);
}

// 5-tap Catmull-Rom bicubic history fetch keeps moving shots crisp without ringing.
vec3 sampleHistoryCatmullRom(vec2 sampleUv, vec2 texSize, vec2 texelSize) {
    vec2 samplePos = sampleUv * texSize;
    vec2 tc1 = floor(samplePos - 0.5) + 0.5;
    vec2 f = samplePos - tc1;
    vec2 f2 = f * f;
    vec2 f3 = f2 * f;

    vec2 w0 = f2 - 0.5 * (f3 + f);
    vec2 w1 = 1.5 * f3 - 2.5 * f2 + 1.0;
    vec2 w3 = 0.5 * (f3 - f2);
    vec2 w2 = 1.0 - w0 - w1 - w3;

    vec2 w12 = w1 + w2;
    vec2 minUv = 0.5 * texelSize;
    vec2 maxUv = 1.0 - minUv;
    vec2 tc0 = clamp((tc1 - 1.0) * texelSize, minUv, maxUv);
    vec2 tc3 = clamp((tc1 + 2.0) * texelSize, minUv, maxUv);
    vec2 tc12 = clamp((tc1 + w2 / w12) * texelSize, minUv, maxUv);

    vec3 s = vec3(0.0);
    float wSum = 0.0;
    float w;
    w = w12.x * w0.y;  s += textureLod(historyTex, vec2(tc12.x, tc0.y), 0.0).rgb * w;  wSum += w;
    w = w0.x  * w12.y; s += textureLod(historyTex, vec2(tc0.x, tc12.y), 0.0).rgb * w;  wSum += w;
    w = w12.x * w12.y; s += textureLod(historyTex, vec2(tc12.x, tc12.y), 0.0).rgb * w; wSum += w;
    w = w3.x  * w12.y; s += textureLod(historyTex, vec2(tc3.x, tc12.y), 0.0).rgb * w;  wSum += w;
    w = w12.x * w3.y;  s += textureLod(historyTex, vec2(tc12.x, tc3.y), 0.0).rgb * w;  wSum += w;
    return max(s / max(wSum, 1e-4), vec3(0.0));
}

vec3 clipAABB(vec3 aabbMin, vec3 aabbMax, vec3 hist, out float clipFrac) {
    vec3 extents = max(0.5 * (aabbMax - aabbMin), vec3(1e-5));
    vec3 mid = 0.5 * (aabbMax + aabbMin);
    vec3 d = hist - mid;
    vec3 unit = abs(d / extents);
    float maxUnit = max(unit.x, max(unit.y, unit.z));
    if (maxUnit > 1.0) {
        clipFrac = clamp((maxUnit - 1.0) / maxUnit, 0.0, 1.0);
        return mid + d / maxUnit;
    }
    clipFrac = 0.0;
    return hist;
}

void main() {
    ivec2 dim = ivec2(int(taa.params.y + 0.5), int(taa.params.z + 0.5));
    ivec2 maxPx = dim - ivec2(1);
    ivec2 px = clamp(ivec2(gl_FragCoord.xy), ivec2(0), maxPx);

    vec4 current = texelFetch(currentTex, px, 0);
    vec3 curCenter = max(current.rgb, vec3(0.0));
    float baseAlpha = taa.params.x;
    if (baseAlpha >= 0.99) {
        color = vec4(curCenter, 1.0);
        return;
    }

    // Closest-depth dilation on High (5-tap X); center depth on Low/Medium (7 total taps vs 20).
    ivec2 bestPx = px;
    float bestDepth = fetchDepth(px);
    if (!fastTaa) {
        const ivec2 kDepthOffs[4] = ivec2[4](ivec2(-1, -1), ivec2(1, -1), ivec2(-1, 1), ivec2(1, 1));
        for (int i = 0; i < 4; ++i) {
            ivec2 p = clamp(px + kDepthOffs[i], ivec2(0), maxPx);
            float d = fetchDepth(p);
            if (d < bestDepth) {
                bestDepth = d;
                bestPx = p;
            }
        }
    }

    vec2 texelSize = taa.jitterAndTexel.zw;
    vec2 bestUv = (vec2(bestPx) + 0.5) * texelSize;
    vec4 prevClip = taa.reproj * vec4(bestUv * 2.0 - 1.0, bestDepth, 1.0);
    if (prevClip.w <= 1e-5) {
        color = vec4(curCenter, 1.0);
        return;
    }
    vec2 prevBestUv = (prevClip.xy / prevClip.w) * 0.5 + 0.5;
    vec2 motion = (bestUv - taa.jitterAndTexel.xy) - prevBestUv;
    vec2 prevUv = uv - motion;
    if (any(lessThan(prevUv, vec2(0.0))) || any(greaterThan(prevUv, vec2(1.0)))) {
        color = vec4(curCenter, 1.0);
        return;
    }

    // Neighborhood statistics in Karis-tonemapped YCoCg space:
    // 5-tap cross on Low/Medium (catches both horizontal coaming lips and vertical rails),
    // full 3x3 on High.
    vec3 curY = rgbToYCoCg(tonemap(curCenter));
    vec3 m1 = curY;
    vec3 m2 = curY * curY;
    vec3 minC = curY;
    vec3 maxC = curY;
    if (fastTaa) {
        const ivec2 kCross[4] = ivec2[4](ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1));
        for (int i = 0; i < 4; ++i) {
            ivec2 p = clamp(px + kCross[i], ivec2(0), maxPx);
            vec3 y = rgbToYCoCg(tonemap(texelFetch(currentTex, p, 0).rgb));
            m1 += y;
            m2 += y * y;
            minC = min(minC, y);
            maxC = max(maxC, y);
        }
        m1 *= 0.2;
        m2 *= 0.2;
    } else {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0)
                    continue;
                ivec2 p = clamp(px + ivec2(dx, dy), ivec2(0), maxPx);
                vec3 y = rgbToYCoCg(tonemap(texelFetch(currentTex, p, 0).rgb));
                m1 += y;
                m2 += y * y;
                minC = min(minC, y);
                maxC = max(maxC, y);
            }
        }
        m1 *= (1.0 / 9.0);
        m2 *= (1.0 / 9.0);
    }
    vec3 sigma = sqrt(max(m2 - m1 * m1, vec3(0.0)));

    float motionPx = length(motion * vec2(dim));
    float gamma = mix(1.25, 0.90, clamp(motionPx * 0.25, 0.0, 1.0));
    // The five-tap cross can miss a subpixel hatch rim for one jitter step.
    // Allow a small residual even when the neighbourhood is uniform. Fade
    // back to normal clipping during fast pans and outside the upper holds.
    float hold = fastTaa ? (1.0 - current.a) * clamp(1.0 - motionPx * 0.35, 0.0, 1.0) : 0.0;
    gamma += 0.4 * hold;
    float margin = 0.005 * hold;
    vec3 boxMin = max(minC, m1 - gamma * sigma) - margin;
    vec3 boxMax = min(maxC, m1 + gamma * sigma) + margin;

    vec3 histRgb = fastTaa ? max(textureLod(historyTex, prevUv, 0.0).rgb, vec3(0.0))
                           : sampleHistoryCatmullRom(prevUv, vec2(dim), texelSize);
    vec3 histY = rgbToYCoCg(tonemap(histRgb));
    float clipFrac = 0.0;
    vec3 clippedY = clipAABB(boxMin, boxMax, histY, clipFrac);

    // Boost current weight gently when history disagreed strongly (moving sharks/fish/snow)
    // while keeping static thin edges (which sit inside the neighborhood box) rock-solid.
    float alpha = mix(fastTaa ? max(baseAlpha, 0.10) : baseAlpha, 0.24, clipFrac * clipFrac);
    vec3 resolvedY = mix(clippedY, curY, alpha);
    vec3 resolvedRgb = max(invTonemap(yCoCgToRgb(resolvedY)), vec3(0.0));
    color = vec4(resolvedRgb, 1.0);
}

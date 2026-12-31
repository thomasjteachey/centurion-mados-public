// SPDX-License-Identifier: GPL-3.0-or-later
// Claude PARTICLES: see HdParticle.vert.
#version 450
layout(set = 0, binding = 0) uniform sampler2D tex0;
layout(set = 0, binding = 1) uniform sampler2D tex1;
layout(set = 0, binding = 2) uniform sampler2D tex2;
layout(set = 0, binding = 3) uniform sampler2D sceneDepth;
layout(std140, set = 1, binding = 0) uniform Regs { vec4 p[16]; vec4 misc; vec4 v[64]; } regs;

layout(location = 0) in vec4 vColor;
layout(location = 1) in vec4 vUV;
layout(location = 2) in vec4 vUV3Fog;
layout(location = 3) flat in vec4 vFrame;
layout(location = 0) out vec4 outColor;

void main()
{
    int bits = int(regs.p[0].x + 0.5);
    int fade = int(regs.p[0].y + 0.5);

    // The same derivatives for both frames: the step from one to the other is no change of size.
    vec2 dx = dFdx(vUV.xy), dy = dFdy(vUV.xy);
    vec4 t = textureGrad(tex0, vUV.xy, dx, dy);
    if (vFrame.z > 0.0) t = mix(t, textureGrad(tex0, vUV.xy + vFrame.xy, dx, dy), vFrame.z);

    vec4 second = texture(tex1, vUV.zw), third = texture(tex2, vUV3Fog.xy);
    if ((bits & 2) != 0)
    {
        t.rgb *= second.rgb * ((bits & 4) != 0 ? third.rgb : vec3(1.0)) * regs.p[0].z;
        t.a *= second.a * third.a * regs.p[0].w;
        t.a = min(t.a, 1.0);
    }

    float a = t.a * vColor.a;
    // Forever adds light in linear space, where a faint layer still shows: on the screen's scale it is worth pow(a, 1 / 2.2).
    // 0.7 stays below that, because many layers over each other add up faster here than there.
    if ((bits & 128) != 0) a = pow(max(a, 0.0), 0.7);
    vec3 rgb = t.rgb * vColor.rgb;
    float fog = vUV3Fog.z;
    if (fade != 5 && regs.misc.x > 0.0 && a < regs.misc.x) discard;

    float soft = 1.0;
    if ((bits & 1) != 0)
    {
        float raw = (texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r - regs.p[13].x) * regs.p[13].y;
        if (raw < 0.99999)
        {
            // clip z / w = (z * v4.z + v4.w) / (z * v5.z + v5.w), for z
            float behind = (regs.v[4].w - raw * regs.v[5].w) / (raw * regs.v[5].z - regs.v[4].z);
            soft = clamp((behind - vUV3Fog.w) * vFrame.w, 0.0, 1.0);
            soft = soft * soft * (3.0 - 2.0 * soft);
        }
    }

    if (fade == 5)
    {
        // one, 1 - alpha: fog and edge take the light and the cover away together
        outColor = vec4(rgb * vColor.a, a) * (fog * soft);
        return;
    }
    rgb = mix(regs.p[2].rgb, rgb, fog);
    if (fade == 1) a *= soft;
    else if (fade == 2) rgb *= soft;
    else if (fade == 3) rgb = mix(vec3(1.0), rgb, soft);
    else if (fade == 4) rgb = mix(vec3(0.5), rgb, soft);
    outColor = vec4(rgb, a);
}

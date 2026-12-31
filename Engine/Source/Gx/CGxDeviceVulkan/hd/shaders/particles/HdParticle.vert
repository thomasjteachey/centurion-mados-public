// SPDX-License-Identifier: GPL-3.0-or-later
// Claude PARTICLES: the particles of hdParticles 1 and up (Engine/Source/Services/HdParticles.h). Positions, fog and the
// light of the sun and the lamps are the engine's own (CDiffuse_T1 and Color_T1); what is new is what the pixel shader needs for the
// next flipbook frame, the two further textures and the soft edges, and the lights nearby.
#version 450
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inExtra;   // x: a whole number (see below), yz: the third texture's coordinates
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inUV;
layout(location = 4) in vec2 inUV2;     // the second texture's

// p[0]   bits (1 soft, 2 more textures, 4 all three colour, 8 lit; 16 times how many of the engine's lamps, 128 layered light added to the picture), how to fade, the factors of the layered colour and alpha
// p[1]   the batch's normal, how many lights
// p[2]   the engine's fog colour
// p[3..] two rows a light: where it is (view space) and how far it reaches, its colour
// p[13]  the viewport's nearest depth, 1 / its range, the fade over the particle's size, the longest fade in yards
layout(std140, set = 1, binding = 0) uniform Regs { vec4 p[16]; vec4 misc; vec4 v[64]; } regs;

layout(location = 0) out vec4 vColor;
layout(location = 1) out vec4 vUV;           // the first texture's coordinates, the second's
layout(location = 2) out vec4 vUV3Fog;       // the third's, fog (1 = unfogged), view depth
layout(location = 3) flat out vec4 vFrame;   // the step to the next frame, how far on the way to it, 1 / the length of the fade

void main()
{
    vec4 P = vec4(inPos, 1.0);
    vec4 p = vec4(dot(regs.v[31], P), dot(regs.v[32], P), dot(regs.v[33], P), 1.0);
    vec4 clip = vec4(dot(regs.v[2], p), dot(regs.v[3], p), dot(regs.v[4], p), dot(regs.v[5], p));
    clip.y = -clip.y;
    gl_Position = clip;

    float f = max(p.z * regs.v[30].x + regs.v[30].y, 0.0);
    f = min(pow(f, regs.v[30].z), 1.0);

    int bits = int(regs.p[0].x + 0.5);
    vColor = inColor;

    if ((bits & 8) != 0)
    {
        // CDiffuse_T1 1, 3, 5, 7 and 9: c10 the sun, c11 the ambient, c12 the sun's direction, c17.. up to four lamps.
        vec3 n0 = regs.p[1].xyz;
        vec3 n = normalize(vec3(dot(regs.v[31].xyz, n0), dot(regs.v[32].xyz, n0), dot(regs.v[33].xyz, n0)));
        float ndl = dot(-regs.v[12].xyz, n);
        vec3 light = regs.v[11].xyz + clamp(ndl, 0.0, 1.0) * regs.v[10].xyz;
        int count = int(regs.p[1].w + 0.5);
        if (count == 0)
        {
            for (int i = 0; i < ((bits >> 4) & 7); ++i)
            {
                vec3 to = regs.v[21 + i].xyz - p.xyz;
                float d = max(length(to), 0.0001);
                light += regs.v[17 + i].xyz * (max(dot(n, to) / d, 0.0) / (regs.v[25][i] + regs.v[26][i] * d + regs.v[27][i] * d * d));
            }
            light = clamp(light, vec3(0.0), vec3(1.0));
        }
        else
        {
            // hdParticles 2: smoke and dust take light from every side, not only from above as the engine's do, and may glow a
            // little over the engine's limit. The falloff is the one the ground and the models have (HdLights).
            light = clamp(light, vec3(0.0), vec3(1.0));
            for (int i = 0; i < count; ++i)
            {
                vec4 at = regs.p[3 + i * 2];
                vec3 to = at.xyz - p.xyz;
                float d = max(length(to), 0.0001);
                float reach = clamp((at.w - d) / max(at.w * 0.25, 0.01), 0.0, 1.0);
                float side = 0.5 + 0.5 * max(dot(n, to) / d, 0.0);
                light += regs.p[4 + i * 2].rgb * (side * reach / max(0.7 * d + 0.03 * d * d, 0.7));
            }
            light = min(light, vec3(1.5));
        }

        vColor = clamp(inColor * vec4(light, 1.0) + regs.v[29], vec4(0.0), vec4(1.5, 1.5, 1.5, 1.0));
    }

    vec3 t = vec3(inUV, 1.0);
    vUV = vec4(dot(regs.v[6].xyw, t), dot(regs.v[7].xyw, t), inUV2);
    vUV3Fog = vec4(inExtra.yz, f, p.z);

    // inExtra.x: step 2 bits (0 none, 1 the next column, 2 the start of the next row), log2 columns 3, log2 rows 3, blend 8, size 8
    int packed = int(inExtra.x + 0.5);
    int stepTo = packed & 3;
    float cols = float(1 << ((packed >> 2) & 7));
    float rows = float(1 << ((packed >> 5) & 7));
    float size = float((packed >> 16) & 255) / 255.0;
    vFrame.xy = stepTo == 1 ? vec2(1.0 / cols, 0.0) : stepTo == 2 ? vec2(1.0 / cols - 1.0, 1.0 / rows) : vec2(0.0);
    vFrame.z = stepTo == 0 ? 0.0 : float((packed >> 8) & 255) / 255.0;
    vFrame.w = 1.0 / clamp(size * size * 16.0 * regs.p[13].z, 0.02, max(regs.p[13].w, 0.02));
}

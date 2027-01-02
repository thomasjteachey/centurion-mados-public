// SPDX-License-Identifier: GPL-3.0-or-later
// Centurion: the present pass of an HDR picture (wxl/src/native/present/PresentPass.cpp). The back buffer is gamma
// encoded with 1 as the interface's white, so the interface blends over the world exactly as on a plain monitor; here
// it becomes light in nits, for the compositor: scRGB (1 is 80 nits) or HDR10 (BT.2020, PQ).
#version 450
layout(set=0,binding=0) uniform sampler2D backBuffer;
layout(set=0,binding=1) uniform sampler2D unused;
layout(push_constant) uniform Consts {vec4 level;} pc; // x 1 for HDR10, y the interface's white, z the peak (nits)
layout(location=0) in vec2 vUV;
layout(location=0) out vec4 outColor;
void main(){
    vec3 c=pow(max(texture(backBuffer,vUV).rgb,vec3(0)),vec3(2.2))*pc.level.y;
    float top=max(c.r,max(c.g,c.b));
    if(top>pc.level.z)c*=pc.level.z/top;
    if(pc.level.x!=0.0){
        const mat3 to2020=mat3(0.627404,0.069097,0.016391, 0.329283,0.919540,0.088013, 0.043313,0.011362,0.895595);
        vec3 y=pow(clamp(to2020*c/10000.0,0.0,1.0),vec3(0.1593017578125));
        c=pow((0.8359375+18.8515625*y)/(1.0+18.6875*y),vec3(78.84375));
    }else c/=80.0;
    outColor=vec4(c,1.0);
}

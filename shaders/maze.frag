#version 450
layout(location=0) in vec3 worldPosition;
layout(location=1) in vec3 worldNormal;
layout(location=2) flat in float surface;
layout(location=0) out vec4 outColor;
layout(push_constant) uniform Frame { mat4 viewProjection; vec4 eye; } frame;
layout(constant_id=0) const bool manualGamma=false;

// Analytic material patterns avoid shipping texture assets or image loaders.
// Use derivative-based antialiasing for thin panel seams.
float seam(float x,float width) {
    float d=abs(fract(x+0.5)-0.5);
    return 1.0-smoothstep(width,width+max(fwidth(x),0.0001),d);
}
float hash(vec2 p) { return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453); }
void main() {
    vec3 n=normalize(worldNormal);
    vec3 p=worldPosition;
    float horizontal=abs(n.x)>0.5?p.z:p.x;
    bool wall=surface<0.5 || surface>3.5;
    bool exitSurface=surface>2.5;
    vec3 base=vec3(0.18,0.21,0.22),emission=vec3(0.0);
    if(wall) {
        vec2 uv=vec2(horizontal,p.y);
        float panels=max(seam(uv.x/2.0,0.015),seam(uv.y/1.4,0.014));
        float grain=hash(floor(uv*70.0));
        base=mix(vec3(0.20,0.235,0.25),vec3(0.055,0.065,0.07),panels*0.9);
        base*=0.86+0.22*grain;
        float trim=1.0-smoothstep(0.025,0.04,abs(p.y-0.20));
        base=mix(base,vec3(0.32,0.25,0.13),trim);
        // A recessed strip on each wall panel, warm in normal corridors
        // and cyan around the exit cell.
        float strip=(1.0-smoothstep(0.035,0.06,abs(p.y-2.48)))*
                    (1.0-smoothstep(0.28,0.34,abs(fract(horizontal/2.0)-0.5)));
        emission+=strip*(exitSurface?vec3(0.08,1.3,0.95):vec3(1.4,0.68,0.20));
        base*=0.62+0.38*smoothstep(0.0,0.55,min(p.y,2.8-p.y));
    } else if(surface>1.5 && surface<2.5) {
        float lines=max(seam(p.x/2.0,0.02),seam(p.z/2.0,0.02));
        base=mix(vec3(0.12,0.145,0.15),vec3(0.035),lines);
    } else {
        float tiles=max(seam(p.x,0.015),seam(p.z,0.015));
        base=mix(vec3(0.14,0.16,0.17),vec3(0.035,0.04,0.045),tiles);
        base*=0.85+0.18*hash(floor(p.xz));
        if(exitSurface) {
            vec2 q=abs(fract(p.xz/2.0)-0.5);
            float border=1.0-smoothstep(0.022,0.038,abs(max(q.x,q.y)-0.40));
            emission+=border*vec3(0.03,1.5,1.0);
            base=mix(base,vec3(0.06,0.34,0.27),0.65);
        }
    }
    // A camera-mounted point light gives readable corners without shadow
    // maps. It is deliberately simple, so light can leak through walls.
    vec3 toEye=frame.eye.xyz-p;
    float distanceToEye=length(toEye);
    vec3 l=toEye/max(distanceToEye,0.001);
    float diffuse=max(dot(n,l),0.0);
    float attenuation=1.0/(1.0+0.17*distanceToEye+0.08*distanceToEye*distanceToEye);
    vec3 lit=base*(vec3(0.25,0.30,0.34)+diffuse*attenuation*vec3(1.6,1.3,0.95));
    lit+=emission;
    float fog=1.0-exp(-0.045*distanceToEye);
    vec3 color=mix(lit,vec3(0.025,0.038,0.043),fog);
    // Once the exit is reached, apply a persistent subtle green color wash.
    color=mix(color,color*vec3(0.68,1.25,0.98)+vec3(0.005,0.035,0.019),frame.eye.w*0.32);
    color=color/(1.0+color); // Simple Reinhard mapping for emissive highlights.
    if(manualGamma) color=pow(max(color,vec3(0.0)),vec3(1.0/2.2));
    outColor=vec4(color,1.0);
}

#version 450 core

#include "atmosphere_common.glsl"

layout(early_fragment_tests) in;

in vec3 vRay;
out vec4 FragColor;

layout(binding = 4) uniform samplerCube uSkybox;
layout(binding = 5) uniform sampler2D uSkyViewLut;

uniform vec3 uSkyTint;
uniform int uUseAtmosphere;
uniform int uSpaceSky;
uniform vec3 uSunDirection;
uniform vec3 uSunDiskColor;
uniform float uSunDiskIntensity;

float SpaceHash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.53);
    return fract(p.x * p.y);
}

vec2 SpaceHash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

vec2 SpaceOctUv(vec3 d) {
    vec3 n = d / max(abs(d.x) + abs(d.y) + abs(d.z), 1e-5);
    vec2 uv = n.xy;
    if (n.z < 0.0) {
        vec2 sgn = vec2(uv.x >= 0.0 ? 1.0 : -1.0, uv.y >= 0.0 ? 1.0 : -1.0);
        uv = (1.0 - abs(uv.yx)) * sgn;
    }
    return uv;
}

vec3 SpaceStarLayer(vec2 uv, float scale, float density, float crossChance) {
    vec2 gv = fract(uv * scale) - 0.5;
    vec2 id = floor(uv * scale);
    vec2 rnd = SpaceHash22(id);
    if (rnd.x > density) {
        return vec3(0.0);
    }
    vec2 offs = (rnd - 0.5) * 0.68;
    vec2 delta = gv - offs;
    float d = length(delta);
    float seed = SpaceHash21(id + 17.3);
    float radius = mix(0.014, 0.038, seed);
    float core = smoothstep(radius, 0.0, d);
    float star = core * core * mix(0.45, 1.25, seed * seed);

    // Multi-spectral deep-space stars: crisp blue-white, warm amber-gold, pale rose-red.
    float hue = SpaceHash21(id + 61.7);
    vec3 col = vec3(0.82, 0.90, 1.00);
    if (hue < 0.28) {
        col = vec3(1.00, 0.84, 0.56); // Warm gold
    } else if (hue < 0.42) {
        col = vec3(1.00, 0.62, 0.54); // Pale crimson-amber
    } else if (hue < 0.72) {
        col = vec3(0.66, 0.84, 1.00); // Ice-azure
    }

    if (seed > (1.0 - crossChance)) {
        float spH = exp(-abs(delta.y) * 145.0) * exp(-abs(delta.x) * 20.0);
        float spV = exp(-abs(delta.x) * 145.0) * exp(-abs(delta.y) * 20.0);
        star += (spH + spV) * 0.72 + exp(-d * 28.0) * 0.14;
    }
    return col * star;
}

uniform float uOrbitTime;

// Trilinear value noise in planet space keeps the poles and limb continuous.
float OrbitNoise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f*f*(3.0-2.0*f);
    vec2 q = i.xy + vec2(37, 113)*i.z;
    vec4 a = vec4(SpaceHash21(q), SpaceHash21(q+vec2(1,0)),
                  SpaceHash21(q+vec2(0,1)), SpaceHash21(q+1.0));
    q += vec2(37,113);
    vec4 b = vec4(SpaceHash21(q), SpaceHash21(q+vec2(1,0)),
                  SpaceHash21(q+vec2(0,1)), SpaceHash21(q+1.0));
    vec4 v = mix(a,b,f.z);
    return mix(mix(v.x,v.y,f.x),mix(v.z,v.w,f.x),f.y);
}

float OrbitCloud(vec3 p) {
    float sum = 0.0, w = 0.51;
    for(int i=0; i<6; ++i) {
        sum += w*OrbitNoise(p);
        p = 2.07*vec3(p.y,-p.z,p.x)+7.2;
        w *= 0.51;
    }
    return sum;
}

vec3 Dawn(vec3 d) {
    vec2 uv = SpaceOctUv(d);
    vec3 sky = vec3(0.004,0.009,0.021);
    sky += 0.25*SpaceStarLayer(uv,78.0,0.36,0.0);
    sky += 0.48*SpaceStarLayer(uv+0.31,38.0,0.21,0.025);
    sky += 0.67*SpaceStarLayer(uv-0.17,19.0,0.09,0.14);

    // Unit distance to the globe's centre. Place sunrise tangent to the limb.
    vec3 c = normalize(vec3(0.12,-0.98,-0.15));
    vec3 sun = normalize(vec3(0.32,-0.48,-0.85));
    float rim = dot(c,sun)+0.003;
    float mu = dot(c,d);
    float h = mu-rim;
    float r = length(d-sun);
    float dusk = exp(-r*4.8);
    vec3 air = mix(vec3(0.10,0.43,0.88),vec3(1.25,0.62,0.29),dusk);
    if (h>0.0) {
        float root = sqrt(h*(mu+rim));
        vec3 n = normalize(d*(mu-root)-c);
        vec3 p = n*12.0;
        float land = smoothstep(0.49,0.56,OrbitCloud(p));
        vec3 ocean = mix(vec3(0.015,0.062,0.138),vec3(0.095,0.135,0.15),land);
        vec3 q = p*3.4+vec3(uOrbitTime*0.023,0,0);
        q += 4.0*vec3(OrbitNoise(0.12*q),OrbitNoise(0.12*q+3.3),0);
        float clouds = smoothstep(0.43,0.74,OrbitCloud(q*vec3(1,2.7,1)));
        float light = exp(-h*10.0);
        sky = mix(ocean,vec3(0.63,0.72,0.83),clouds)
            * (0.044+light*(0.23+0.97*dusk));
        sky += vec3(0.006,0.013,0.028)+air*0.36*exp(-h*41.0);
    }
    sky += air*(1.45*exp(-abs(h)*370.0)+0.17*exp(-abs(h)*45.0));
    vec3 right = normalize(cross(c,sun));
    vec3 up = cross(right,sun);
    vec2 xy = vec2(dot(d,right),dot(d,up));
    float streak = exp(-abs(xy.y)*1200.0-r*10.0);
    sky += vec3(1.0,0.49,0.20)*(0.18*dusk+1.4*exp(-r*37.0)+streak);
    sky += vec3(8,6,4)*(1.0-smoothstep(0.009,0.0105,r));

    // A distant survey craft and its narrow exhaust trail, in angular units.
    float phase = fract(0.18+uOrbitTime/86.0);
    vec3 ship = normalize(sun+right*(0.045+phase*0.56)+up*(0.011+phase*0.18));
    vec3 along = normalize(right+up*0.321);
    vec2 v = vec2(dot(d-ship,along),dot(d,cross(ship,along)));
    if (dot(d,ship)>0.98) {
        float hull = max(abs(v.x)*0.46,abs(v.y)+0.32*v.x);
        float wing = max(abs(v.y)*0.55,abs(v.x+0.001+abs(v.y)*0.57)*1.45);
        hull = min(hull,wing);
        float tail = exp(-abs(v.y)*2300.0-abs(v.x)*24.0)*step(v.x,0.0);
        sky += (vec3(1.9,1.7,1.5)*(1.0-smoothstep(0.0016,0.0028,hull))
              + vec3(0.29,0.46,0.65)*tail)*smoothstep(0.0,0.09,min(phase,1.0-phase));
    }
    return sky;
}

void main() {
    vec3 dir = normalize(vRay);
    if (uSpaceSky != 0) {
        FragColor = vec4(Dawn(dir),1.0);
        return;
    }


    if (uUseAtmosphere == 0) {
        FragColor = vec4(textureLod(uSkybox, dir, 0.0).rgb * uSkyTint, 1.0);
        return;
    }

    // Shift virtual horizon downward slightly so the elevated RTS diorama camera
    // frames the physical Rayleigh sky, Mie sunset horizon glow, and sun disk behind the board.
    vec3 skyDir = normalize(vec3(dir.x, dir.y + 0.36, dir.z));
    vec2 skyUv = DirToSkyViewUv(skyDir);
    vec3 sky = max(textureLod(uSkyViewLut, skyUv, 0.0).rgb, vec3(0.0));

    // Add physical sun disk attenuated by atmospheric transmittance and horizon clip.
    if (uSunDiskIntensity > 0.001 && skyDir.y > -0.02) {
        vec3 sunDir = normalize(uSunDirection);
        float cosAngle = dot(skyDir, sunDir);
        float disk = smoothstep(cos(0.0155), cos(0.0092), cosAngle);
        float halo = pow(max(cosAngle, 0.0), 420.0) * 0.25;
        float horizonMask = smoothstep(-0.015, 0.015, skyDir.y);
        sky += uSunDiskColor * (disk * uSunDiskIntensity + halo * uSunDiskIntensity * 0.35) * horizonMask;
    }

    FragColor = vec4(sky, 1.0);
}

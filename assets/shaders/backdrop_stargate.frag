#version 450 core

in vec3 vWorldPosition;
in vec3 vLocalPosition;
in vec3 vNormal;
in vec2 vUv;
in vec4 vCurrClip;
in vec4 vPrevClip;

uniform vec3 uEye = vec3(0.0, 10.0, 10.0);
uniform vec3 uLightDirection = vec3(-0.4, 0.8, 0.4);
uniform float uAnimationTime = 0.0;
uniform bool uWriteGBuffer = true;
uniform vec4 uColorTint = vec4(1.0);
uniform int uStargateStyle = 0; // 0 = Sami Cresson 3D BlackHole, 1 = Rhine Lab Lonetrail Spiral Galaxy Nebula

layout(location = 0) out vec4 OutAlbedoAo;
layout(location = 1) out vec4 OutNormalRoughness;
layout(location = 2) out vec4 OutEmissiveMetallic;
layout(location = 3) out vec4 OutVelocity;

const float kPi = 3.14159265359;
const float kTwoPi = 6.28318530718;

vec3 SafeUnit(vec3 v, vec3 fallback) {
    float len2 = dot(v, v);
    return len2 > 1e-10 ? (v * inversesqrt(len2)) : fallback;
}

float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.53);
    return fract(p.x * p.y);
}

vec2 Hash22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float ValueNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = Hash21(i);
    float b = Hash21(i + vec2(1.0, 0.0));
    float c = Hash21(i + vec2(0.0, 1.0));
    float d = Hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float Fbm4(vec2 p) {
    float sum = 0.0;
    float amp = 0.52;
    const mat2 rot = mat2(0.80, -0.60, 0.60, 0.80);
    for (int i = 0; i < 4; ++i) {
        sum += amp * ValueNoise(p);
        p = rot * p * 2.04 + vec2(13.7, -9.2);
        amp *= 0.48;
    }
    return sum;
}

// Smooth seamless spherical-octahedral projection for bent deep-space sky rays (zero polar pinch).
vec2 DirToSkyUv(vec3 d) {
    vec3 n = d / max(abs(d.x) + abs(d.y) + abs(d.z), 1e-5);
    vec2 uv = n.xy;
    if (n.z < 0.0) {
        vec2 sgn = vec2(uv.x >= 0.0 ? 1.0 : -1.0, uv.y >= 0.0 ? 1.0 : -1.0);
        uv = (1.0 - abs(uv.yx)) * sgn;
    }
    return uv * 1.45;
}

vec3 StarFieldLayer(vec2 uv, float scale, float density, float t, float crossChance, bool cressonAccent) {
    vec2 gv = fract(uv * scale) - 0.5;
    vec2 id = floor(uv * scale);
    vec2 rnd = Hash22(id);
    if (rnd.x > density) {
        return vec3(0.0);
    }
    vec2 offs = (rnd - 0.5) * 0.66;
    vec2 delta = gv - offs;
    float d = length(delta);
    float seed = Hash21(id + 19.3);
    float size = mix(0.013, 0.044, seed);
    float core = smoothstep(size, 0.0, d);
    float star = core * core;

    vec3 col = mix(vec3(0.70, 0.84, 1.00), vec3(0.95, 0.97, 1.00), seed);

    // Sparse signature Cresson 4-point cross-diffraction stars (deep crimson / bright violet / cold white).
    if (seed > (1.0 - crossChance)) {
        float spikeH = exp(-abs(delta.y) * 105.0) * exp(-abs(delta.x) * 15.0);
        float spikeV = exp(-abs(delta.x) * 105.0) * exp(-abs(delta.y) * 15.0);
        float halo   = exp(-d * 20.0) * 0.28;
        star += (spikeH + spikeV) * 0.95 + halo;
        if (cressonAccent) {
            float huePick = Hash21(id + 73.1);
            if (huePick < 0.45) {
                col = vec3(0.98, 0.14, 0.30); // Cresson deep crimson star
            } else if (huePick < 0.82) {
                col = vec3(0.68, 0.30, 1.00); // Cresson bright stellar violet star
            } else {
                col = vec3(0.84, 0.95, 1.00); // Cold blue-white beacon star
            }
        }
    }

    float twinkle = 0.76 + 0.24 * sin(t * (1.1 + rnd.y * 2.2) + rnd.x * 41.0);
    return col * (star * twinkle);
}

// Evaluate 3D collapsing Cresson accretion disk color & optical density at a local disk point.
vec4 SampleAccretionDisk(vec3 rel, vec3 rayDir, vec3 diskU, vec3 diskV, vec3 diskN,
                         float rInner, float rOuter, float t) {
    float x = dot(rel, diskU);
    float y = dot(rel, diskV);
    float r = length(vec2(x, y));
    if (r < rInner || r > rOuter) {
        return vec4(0.0);
    }

    float radialT = clamp((r - rInner) / max(rOuter - rInner, 1e-4), 0.0, 1.0);
    float innerEdge = smoothstep(rInner, rInner + 0.055, r);
    float outerEdge = pow(1.0 - smoothstep(0.18, 1.0, radialT), 1.65);

    float angle = atan(y, x);
    // Differential Keplerian-like angular shear (faster infall near inner ISCO edge).
    float omega = mix(1.35, 0.42, sqrt(radialT));
    float spiralPhase = angle - log(max(r, 0.05)) * 4.8 + t * omega;

    // Multi-scale turbulent collapsing plasma & stardust streams.
    vec2 streamUvA = vec2(spiralPhase * 1.15, r * 6.5 - t * 0.28);
    vec2 streamUvB = vec2(spiralPhase * 2.35 - t * 0.18, r * 14.0 - t * 0.46);
    float fbmA = Fbm4(streamUvA);
    float fbmB = Fbm4(streamUvB + fbmA * 1.15);
    float rings = 0.55 + 0.45 * sin(r * 28.0 - t * 1.15 + fbmA * 5.2);
    float filaments = smoothstep(0.18, 0.86, fbmA * 0.52 + fbmB * 0.48) * (0.55 + 0.45 * rings);

    // Relativistic Doppler beaming (approaching limb glows brighter cold blue-white; receding shifts violet/crimson).
    vec3 tangentVel = SafeUnit(-sin(angle) * diskU + cos(angle) * diskV, diskU);
    float dopplerRaw = dot(tangentVel, -rayDir);
    float dopplerBoost = clamp(1.0 + dopplerRaw * 0.44, 0.54, 1.52);

    // Cresson aesthetic palette: blazing silver-ice inner ISCO -> deep abyssal sapphire -> royal Cresson violet
    // + sparse collapsing deep crimson & subtle dark-gold stardust tendrils (strictly zero pastel pink).
    vec3 iscoWhiteIce  = vec3(0.84, 0.94, 1.00);
    vec3 deepSapphire  = vec3(0.07, 0.34, 0.92);
    vec3 cressonViolet = vec3(0.30, 0.08, 0.68);
    vec3 deepCrimson   = vec3(0.62, 0.05, 0.18);
    vec3 darkGoldDust  = vec3(0.58, 0.30, 0.07);

    vec3 col = mix(iscoWhiteIce, deepSapphire, smoothstep(0.0, 0.24, radialT));
    col = mix(col, cressonViolet, smoothstep(0.16, 0.72, radialT) * (0.68 + 0.32 * fbmA));

    // Sparse collapsing deep crimson & dark-gold dust ribbons woven into outer-mid vortex.
    float crimsonStreak = smoothstep(0.50, 0.84, fbmB) * smoothstep(0.18, 0.80, radialT);
    float goldStreak    = smoothstep(0.64, 0.92, fbmA * fbmB * 1.50) * smoothstep(0.08, 0.56, radialT);
    col = mix(col, deepCrimson, crimsonStreak * 0.62);
    col = mix(col, darkGoldDust, goldStreak * 0.38);

    // Subtle Doppler color shift (approaching side slightly icier, receding side deeper violet).
    col = mix(col, col * vec3(0.88, 0.96, 1.12), max(dopplerRaw, 0.0) * 0.35);
    col = mix(col, col * vec3(1.04, 0.78, 1.08), max(-dopplerRaw, 0.0) * 0.30);

    // Intense crisp luminous inner ring near ISCO.
    float iscoRim = exp(-pow((r - (rInner + 0.036)) / 0.042, 2.0));
    float density = innerEdge * outerEdge * (0.28 + 1.15 * filaments + 1.05 * iscoRim);
    vec3 radiance = col * (0.88 + 1.65 * iscoRim + 0.78 * filaments) * dopplerBoost;

    return vec4(radiance, density);
}

vec3 LonetrailStarLayer(vec2 uv, float scale, float density, float t, float crossChance) {
    vec2 gv = fract(uv * scale) - 0.5;
    vec2 id = floor(uv * scale);
    vec2 rnd = Hash22(id);
    if (rnd.x > density) {
        return vec3(0.0);
    }
    vec2 offs = (rnd - 0.5) * 0.68;
    vec2 delta = gv - offs;
    float d = length(delta);
    float seed = Hash21(id + 23.7);
    float size = mix(0.011, 0.034, seed);
    float core = smoothstep(size, 0.0, d);
    float star = core * core * mix(0.45, 1.40, seed * seed);

    // Multi-spectral Lonetrail star colors: crisp blue-white, warm amber-gold, soft vermilion-red.
    float hue = Hash21(id + 71.3);
    vec3 col = vec3(0.86, 0.93, 1.00);
    if (hue < 0.32) {
        col = vec3(1.00, 0.80, 0.42); // Warm amber-gold star
    } else if (hue < 0.48) {
        col = vec3(1.00, 0.44, 0.34); // Pale crimson-vermilion star
    } else if (hue < 0.80) {
        col = vec3(0.52, 0.80, 1.00); // Deep-space ice-blue star
    }

    if (seed > (1.0 - crossChance)) {
        float spH = exp(-abs(delta.y) * 150.0) * exp(-abs(delta.x) * 20.0);
        float spV = exp(-abs(delta.x) * 150.0) * exp(-abs(delta.y) * 20.0);
        float halo = exp(-d * 26.0) * 0.22;
        star += (spH + spV) * 0.95 + halo;
    }

    float twinkle = 0.84 + 0.16 * sin(t * (0.85 + rnd.y * 1.6) + rnd.x * 37.0);
    return col * (star * twinkle);
}

mat2 Rot2D(float a) {
    float c = cos(a);
    float s = sin(a);
    return mat2(c, -s, s, c);
}

vec3 EvaluateLonetrailGalaxy(vec3 worldPos, vec3 eyePos, vec2 uv, float t) {
    vec3 V = SafeUnit(eyePos - worldPos, vec3(0.0, 1.0, 0.0));
    vec2 parallax = clamp(-V.xz, vec2(-1.2), vec2(1.2));

    // Seamless outer bowl fade to exact skybox deep-space void (zero visible edge line at any camera pitch!).
    vec2 planeP = (uv - 0.5) * 2.0;
    float edgeFade = 1.0 - smoothstep(0.42, 0.90, length(planeP));

    // Anchor galaxy hub slightly SW of board center so the blazing amber-gold core & crimson wings
    // shine gloriously beneath the SW void cutouts & left/bottom perimeter while sweeping diagonally
    // toward NE, leaving 65%~70% of the cosmos in deep pitch-black abyss.
    vec2 baseCoord = (worldPos.xz - vec2(-4.8, 3.2)) / 21.0;
    vec2 gPos = baseCoord + parallax * 0.13;

    // Diagonal galactic belt orientation (~-24 deg), slightly foreshortened like a real tilted spiral galaxy.
    vec2 rotG = Rot2D(-0.42) * gPos;
    vec2 diskP = vec2(rotG.x * 0.70, rotG.y * 1.48);

    float r = length(diskP);
    float ang = atan(diskP.y, diskP.x);

    // Gentle orbital drift strictly bound to uAnimationTime (exact zero pause diff).
    float slowT = t * 0.014;

    // Isotropic Cartesian domain-warped cosmic dust clouds (NO polar tangential smearing!).
    // Apply only a gentle bounded spiral twist so cloud puffs stay billowy and Hubble/JWST crisp.
    float gentleTwist = 1.15 / (0.55 + r) - slowT;
    vec2 cloudCoord = Rot2D(gentleTwist) * rotG * 1.85;
    float warpA = Fbm4(cloudCoord * 1.15 + vec2(3.2, -1.8));
    float warpB = Fbm4(cloudCoord * 2.10 + vec2(-2.4, 4.1) + vec2(warpA * 1.15, -warpA * 0.90));
    float fineCloud = Fbm4(rotG * 4.40 + vec2(warpB * 1.30, warpA * 1.05));
    float microGrit = ValueNoise(rotG * 22.0 + vec2(warpA * 2.5, -warpB * 2.5));

    // Grand two-arm spiral modulation over the isotropic nebula clouds.
    float spiralPhase = ang - log(max(r, 0.06)) * 2.65 + slowT;
    float armWave = 0.5 + 0.5 * cos(spiralPhase * 2.0 + (warpA - 0.5) * 2.4);
    float spiralArms = pow(armWave, 1.9);

    // Restrained diagonal galactic envelope: ~68% pitch-black cosmic void, ~32% luminous tri-color galaxy!
    float beltCross = exp(-pow((rotG.y + (warpA - 0.5) * 0.34) * 2.25, 2.0));
    float beltAlong = exp(-pow(rotG.x * 0.58, 2.0));
    float diskEnv = exp(-pow(r * 1.05, 1.75));
    float galaxyMask = clamp((diskEnv * (0.42 + 0.78 * spiralArms) + beltCross * beltAlong * 0.44) * edgeFade, 0.0, 1.35);

    // Crisp dark interstellar absorption dust rifts carved across the glowing nebula.
    float ridge = 1.0 - abs(warpB * 2.0 - 1.0);
    float dustRift = smoothstep(0.50, 0.90, ridge * (0.58 + 0.42 * fineCloud)) * smoothstep(0.06, 0.42, r);
    float absorption = 1.0 - dustRift * 0.80;

    // 1) Blazing Amber-Gold Galactic Nucleus & Warm Stardust Spine (Gold/Yellow).
    float coreGlow = exp(-pow(r * 2.40, 1.50)) * edgeFade;
    float coreHot  = exp(-pow(r * 5.40, 1.65)) * edgeFade;
    float goldClumps = smoothstep(0.32, 0.80, warpA * 0.60 + fineCloud * 0.40);
    float goldSpine = smoothstep(0.45, 0.86, armWave * warpA * 1.45) * smoothstep(0.05, 0.75, r) * (1.0 - smoothstep(0.65, 1.25, r));
    vec3 goldCore = vec3(1.36, 0.84, 0.20) * (coreGlow * (0.68 + 0.70 * goldClumps) + goldSpine * 0.85)
                  + vec3(1.62, 1.34, 0.78) * (coreHot * 1.05);

    // 2) Fiery Lonetrail Crimson & Vermilion-Orange Nebula Wings (prominent red/orange cosmic clouds!).
    float crimsonZone = smoothstep(0.08, 0.38, r) * (1.0 - smoothstep(0.68, 1.38, r));
    float crimsonBillow = smoothstep(0.28, 0.78, warpA * 0.45 + warpB * 0.55) * (0.45 + 0.65 * spiralArms);
    float crimsonKnots = smoothstep(0.52, 0.86, warpB * fineCloud * 1.55) * crimsonZone;
    // Also place a glowing crimson-orange nebula wing along the lower-mid galactic belt for vivid red presence.
    float redWingBias = smoothstep(-0.35, 0.45, -rotG.y + (warpA - 0.5) * 0.55);
    vec3 crimsonWing = vec3(1.06, 0.14, 0.12) * (crimsonBillow * crimsonZone * (0.65 + 0.65 * redWingBias) * 1.15)
                     + vec3(1.18, 0.40, 0.10) * (crimsonKnots * 1.25);

    // 3) Deep-Space Ice-Blue / Electric-Azure Outer Spiral Arms (distinct sapphire/cyan outer wing!).
    float azureZone = smoothstep(0.22, 0.62, r) * (1.0 - smoothstep(0.92, 1.68, r));
    float azureBillow = smoothstep(0.28, 0.80, warpB * 0.48 + fineCloud * 0.52) * (0.40 + 0.82 * spiralArms);
    float blueWingBias = smoothstep(-0.30, 0.50, rotG.y + (warpB - 0.5) * 0.55);
    float cyanSpark = smoothstep(0.56, 0.88, fineCloud) * azureZone * beltCross;
    vec3 azureArm = vec3(0.09, 0.44, 1.14) * (azureBillow * azureZone * (0.62 + 0.68 * blueWingBias) * 1.12)
                  + vec3(0.24, 0.80, 1.22) * (cyanSpark * 0.68);

    // Fine astronomical star-cluster granulation inside the luminous clouds.
    float clusterSparkle = pow(microGrit, 6.0) * galaxyMask * 0.55;
    vec3 nebula = (goldCore + crimsonWing + azureArm) * absorption * (0.28 + 0.72 * galaxyMask);
    nebula += mix(vec3(1.00, 0.82, 0.52), vec3(0.68, 0.86, 1.00), blueWingBias) * clusterSparkle;

    // Exact match to skybox.frag deep-space void so the bowl rim is 100% invisible!
    vec3 voidBg = vec3(0.0008, 0.0012, 0.0032);

    // Multi-depth parallax crisp starfields (fade cleanly to 0 at bowl edge).
    vec2 starUvDeep = baseCoord + parallax * 0.24;
    vec2 starUvMid  = baseCoord + parallax * 0.12;
    vec2 starUvNear = baseCoord + parallax * 0.04;

    float beltStarBoost = 0.48 + 1.18 * clamp(galaxyMask, 0.0, 1.0);
    vec3 starsDeep = LonetrailStarLayer(starUvDeep + vec2(3.1, -2.4), 28.0, 0.24, t * 0.90, 0.00) * (0.58 * edgeFade);
    vec3 starsMid  = LonetrailStarLayer(starUvMid  - vec2(1.9,  4.3), 16.0, 0.19, t * 1.10, 0.06) * (0.90 * beltStarBoost * edgeFade);
    vec3 starsNear = LonetrailStarLayer(starUvNear + vec2(5.7,  1.2),  8.0, 0.10, t * 0.75, 0.28) * (1.30 * edgeFade);

    vec3 total = voidBg + (nebula + starsDeep + starsMid + starsNear) * edgeFade;
    return min(total * clamp(uColorTint.rgb, vec3(0.5), vec3(1.5)), vec3(1.75, 1.65, 1.85));
}

void main() {
    vec3 N = SafeUnit(vNormal, vec3(0.0, 1.0, 0.0));
    float t = uAnimationTime;

    if (uStargateStyle == 1) {
        if (length((vUv - 0.5) * 2.0) > 0.94) {
            discard;
        }
        vec3 galaxyEmission = EvaluateLonetrailGalaxy(vWorldPosition, uEye, vUv, t);
        if (uWriteGBuffer) {
            // Pure emissive deep-space canvas: -Y normal, roughness=1.0, metallic=1.0, albedo=0, ao=0
            // guarantees zero sun/IBL grazing specular so the galaxy dissolves invisibly into the pitch-black skybox!
            OutAlbedoAo = vec4(vec3(0.0), 0.0);
            OutNormalRoughness = vec4(0.0, -1.0, 0.0, 1.0);
            OutEmissiveMetallic = vec4(galaxyEmission, 1.0);

            vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
            vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
            OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
            return;
        }
        OutAlbedoAo = vec4(galaxyEmission, 1.0);
        return;
    }

    // Disc normalized space p in [-1, 1]^2; r = 1.0 meets the inner rim of stargate_mega_ring.glb.
    vec2 p = (vUv - 0.5) * 2.0;
    float discR = length(p);
    if (discR > 1.02) {
        discard;
    }

    // Robust analytical orthonormal portal basis (T = +U East, B = +V South, N = outward normal).
    vec3 refRight = abs(N.x) < 0.95 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 0.0, 1.0);
    vec3 T = SafeUnit(refRight - N * dot(refRight, N), vec3(1.0, 0.0, 0.0));
    vec3 B = SafeUnit(cross(T, N), vec3(0.0, 0.0, 1.0));

    // Transform eye-to-fragment view ray into the Stargate's 3D virtual deep-space coordinate system.
    vec3 rayWorld = SafeUnit(vWorldPosition - uEye, -N);
    vec3 rdRaw = vec3(dot(rayWorld, T), dot(rayWorld, B), dot(rayWorld, N));

    // Optical portal refraction keeps 3D spatial parallax deep and natural from both 60-deg RTS overview
    // and low scenic orbits while keeping the centered singularity locked to the heart of the aperture.
    vec3 dir = SafeUnit(vec3(rdRaw.x * 0.48, rdRaw.y * 0.48, min(rdRaw.z, -0.34)), vec3(0.0, 0.0, -1.0));
    vec3 dirInit = dir;
    // Back off slightly along -dirInit so the ray enters strictly in front of the entire 3D accretion disk
    // (eliminates any front-bridge clipping notch across the pitch-black event horizon).
    vec3 pos = vec3(p.x, p.y, 0.0) - dirInit * 0.46;

    // Strictly centered Cresson Black Hole mass positioned behind the exact center (0, 0) of the Stargate.
    const vec3 bhPos = vec3(0.0, 0.0, -0.24);
    const float rHorizon = 0.215;
    const float rDiskInner = rHorizon * 1.15;
    const float rDiskOuter = 0.96;
    const float kGravity = 0.094;

    // 3D tilted equatorial accretion disk basis: yields iconic Interstellar upper/lower lensed arches
    // from both RTS overview and low cinematic horizon cameras.
    vec3 diskN = normalize(vec3(0.06, 0.87, -0.49));
    vec3 diskU = SafeUnit(cross(vec3(0.0, 0.0, 1.0), diskN), vec3(1.0, 0.0, 0.0));
    vec3 diskV = SafeUnit(cross(diskN, diskU), vec3(0.0, 1.0, 0.0));

    vec3 accumLight = vec3(0.0);
    float transmittance = 1.0;
    float minR = 10.0;
    bool hitHorizon = false;
    float prevH = dot(pos - bhPos, diskN);

    // 44-step relativistic gravitational-lensing raymarch inside the Stargate abyss.
    for (int stepIdx = 0; stepIdx < 44; ++stepIdx) {
        vec3 rel = pos - bhPos;
        float r2 = dot(rel, rel);
        float r = sqrt(max(r2, 1e-6));

        if (r < rHorizon) {
            minR = min(minR, r);
            hitHorizon = true;
            break;
        }
        if (r > 3.2 && stepIdx > 10) {
            break;
        }

        // Adaptive step size: fine resolution near the photon sphere & accretion disk, faster in outer void.
        float stepLen = clamp(r * 0.125, 0.020, 0.130);

        // Gravitational bending toward singularity (Schwarzschild-like enhanced pull near photon sphere).
        float gravForce = kGravity * (1.0 + 0.18 / max(r2, 0.024)) / max(r2, 0.018);
        dir = SafeUnit(dir - (rel / r) * (gravForce * stepLen), dir);

        vec3 nextPos = pos + dir * stepLen;
        vec3 nextRel = nextPos - bhPos;
        float nextH = dot(nextRel, diskN);

        // Continuous analytical segment-to-singularity closest approach (eliminates all discrete stepping bands!).
        vec3 seg = nextPos - pos;
        float segLen2 = max(dot(seg, seg), 1e-8);
        float segT = clamp(dot(bhPos - pos, seg) / segLen2, 0.0, 1.0);
        float segMinR = length(pos + seg * segT - bhPos);
        minR = min(minR, segMinR);

        // Volumetric accretion disk thickness + exact mid-plane crossing capture (zero thin-slice aliasing).
        float diskHalfThick = 0.036 + 0.032 * clamp(r, 0.0, 1.0);
        bool crossedPlane = (prevH * nextH <= 0.0);
        if (crossedPlane || abs(nextH) < diskHalfThick) {
            vec3 sampleRel = nextRel;
            float sliceWeight = 1.0;
            if (crossedPlane) {
                float frac = clamp(abs(prevH) / max(abs(prevH) + abs(nextH), 1e-5), 0.0, 1.0);
                sampleRel = mix(rel, nextRel, frac);
                sliceWeight = 1.45;
            } else {
                float vFade = exp(-pow(nextH / max(diskHalfThick * 0.55, 1e-4), 2.0));
                sliceWeight = vFade * (stepLen / 0.052);
            }

            // Only integrate disk plasma BEFORE the ray falls into the event horizon.
            if (length(sampleRel) >= rHorizon) {
                vec4 diskSample = SampleAccretionDisk(sampleRel, dir, diskU, diskV, diskN,
                                                      rDiskInner, rDiskOuter, t);
                if (diskSample.a > 1e-4) {
                    float alpha = 1.0 - exp(-diskSample.a * sliceWeight * 0.58);
                    accumLight += transmittance * diskSample.rgb * alpha;
                    transmittance *= (1.0 - alpha);
                    if (transmittance < 0.012) {
                        transmittance = 0.012;
                    }
                }
            }
        }

        if (segMinR < rHorizon) {
            hitHorizon = true;
            break;
        }

        pos = nextPos;
        prevH = nextH;
    }

    // 1) Glass-smooth, razor-sharp silver-white / ice-blue photon ring (strictly for escaping grazing rays!).
    if (!hitHorizon) {
        float ringDelta = max(minR - rHorizon, 0.0);
        float sharpPhotonRing = exp(-pow(ringDelta / 0.011, 2.0));
        float innerCyanSheath = exp(-pow(ringDelta / 0.034, 2.0));
        float outerVioletHalo = exp(-pow(ringDelta / 0.088, 2.0));
        vec3 photonRingCol = vec3(0.97, 0.99, 1.00) * (sharpPhotonRing * 1.65)
                           + vec3(0.28, 0.84, 1.00) * (innerCyanSheath * 0.55)
                           + vec3(0.32, 0.12, 0.72) * (outerVioletHalo * 0.22);
        accumLight += transmittance * photonRingCol;

        // 2) Escaping rays sample the deeply pitch-black bent Cresson cosmos (70%+ abyssal black void!).
        vec2 skyUv = DirToSkyUv(dir);
        float dustA = Fbm4(skyUv * 1.85 + vec2(t * 0.008, -t * 0.006));
        float dustB = Fbm4(skyUv * 3.40 - vec2(t * 0.010,  t * 0.009) + dustA * 1.25);

        // Extremely restrained abyssal background so the black hole & lensed disk dominate with cinema contrast.
        vec3 abyssVoid   = vec3(0.001, 0.002, 0.005);
        vec3 darkCosmic  = vec3(0.007, 0.016, 0.048);
        vec3 darkViolet  = vec3(0.032, 0.010, 0.080);
        vec3 bgNebula = mix(abyssVoid, darkCosmic, smoothstep(0.44, 0.88, dustA) * 0.68);
        bgNebula = mix(bgNebula, darkViolet, smoothstep(0.58, 0.92, dustB) * 0.50);

        // Bent background starfield: crisp fine blue-white stars + sparse Cresson crimson/violet 4-point cross stars.
        vec3 starsFine  = StarFieldLayer(skyUv + vec2( 2.3, -1.7), 22.0, 0.34, t,        0.05, false);
        vec3 starsDeep  = StarFieldLayer(skyUv - vec2( 5.1,  3.8), 44.0, 0.26, t * 1.15, 0.02, false);
        vec3 starsCress = StarFieldLayer(skyUv + vec2(-3.7,  6.2), 11.0, 0.16, t * 0.85, 0.55, true);

        vec3 bentSky = bgNebula + starsFine * 0.70 + starsDeep * 0.44 + starsCress * 1.20;
        accumLight += transmittance * bentSky;
    }

    // 3) Signature horizontal Cresson blue-white anamorphic flare cutting across the singularity's center.
    //    Anchored analytically to the 3D black hole's projected intersection point on the disc plane (strictly centered!).
    vec2 bhProj = -dirInit.xy / max(-dirInit.z, 0.25) * (-bhPos.z);
    vec2 qFlare = p - bhProj;
    float flareR = length(qFlare);
    float flareMask = smoothstep(rHorizon * 0.92, rHorizon * 1.25, flareR);
    float flareLine = exp(-abs(qFlare.y) * 62.0) * exp(-abs(qFlare.x) * 2.05) * flareMask;
    float flareSheen = exp(-abs(qFlare.y) * 18.0) * exp(-abs(qFlare.x) * 1.35) * flareMask;
    float flarePulse = 0.90 + 0.10 * sin(t * 0.62 + qFlare.x * 3.5);
    vec3 flareCol = mix(vec3(0.32, 0.84, 1.00), vec3(0.95, 0.98, 1.00), clamp(flareLine * 1.45, 0.0, 1.0));
    accumLight += flareCol * ((flareLine * 0.86 + flareSheen * 0.18) * flarePulse);

    // 4) Outer Precursor Stargate Ice-Blue / Electric-Cyan Spatial Rift Energy Ring hugging discR -> 1.0.
    float rimAngle = atan(p.y, p.x);
    float rimSwirlA = Fbm4(vec2(rimAngle * 5.0 + t * 0.22, discR * 20.0 - t * 0.18));
    float rimSwirlB = Fbm4(vec2(rimAngle * 12.0 - t * 0.34, discR * 30.0 + t * 0.24));
    float rimTurbulence = smoothstep(0.28, 0.84, rimSwirlA * 0.58 + rimSwirlB * 0.42);
    float rimBand = smoothstep(0.885, 0.978, discR);
    float rimCore = smoothstep(0.948, 0.994, discR);
    float rimPulse = 0.86 + 0.14 * sin(rimAngle * 10.0 - t * 0.78) * cos(rimAngle * 4.0 + t * 0.38);
    vec3 riftOuterCol = mix(vec3(0.06, 0.52, 0.96), vec3(0.26, 0.88, 1.00), rimTurbulence);
    vec3 riftCoreCol  = mix(vec3(0.38, 0.92, 1.00), vec3(0.84, 0.98, 1.00), rimCore);
    accumLight += riftOuterCol * (rimBand * (0.28 + 0.54 * rimTurbulence) * rimPulse);
    accumLight += riftCoreCol * (rimCore * (0.88 + 0.40 * rimSwirlB));

    // Restrained HDR clamp so photon ring, horizontal flare & outer ice-blue rim catch Bloom cleanly without whiteout.
    vec3 finalEmission = min(accumLight * clamp(uColorTint.rgb, vec3(0.5), vec3(1.5)), vec3(1.95, 2.12, 2.35));

    if (uWriteGBuffer) {
        // Zero albedo/AO + matte roughness 0.96 prevents sky/IBL/SSR washout over the pitch-black cosmic abyss.
        OutAlbedoAo = vec4(vec3(0.0), 0.0);
        OutNormalRoughness = vec4(N, 0.96);
        OutEmissiveMetallic = vec4(finalEmission, 0.0);

        vec2 currNdc = vCurrClip.xy / max(abs(vCurrClip.w), 1e-5) * (vCurrClip.w < 0.0 ? -1.0 : 1.0);
        vec2 prevNdc = vPrevClip.xy / max(abs(vPrevClip.w), 1e-5) * (vPrevClip.w < 0.0 ? -1.0 : 1.0);
        OutVelocity = vec4((currNdc - prevNdc) * 0.5, max(vPrevClip.w, 0.0), 0.0);
        return;
    }

    // Forward / Portal capture fallback path.
    OutAlbedoAo = vec4(finalEmission, 1.0);
}

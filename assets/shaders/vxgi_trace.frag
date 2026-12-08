#version 450 core
#include "vxgi.glsl"
#include "ssao_depth.glsl"

layout(binding = 12) uniform sampler2D uAlbedoAo;
layout(binding = 13) uniform sampler2D uNormalRoughness;
layout(binding = 14) uniform sampler2D uEmissiveMetallic;
layout(binding = 15) uniform sampler2D uDepth;
uniform mat4 uInvViewProjection;
uniform vec3 uEye;
uniform vec4 uTrace;
out vec4 FragColor;

void main() {
    FragColor = vec4(0);
    ivec2 full = textureSize(uDepth, 0);
    ivec2 p = GuidePixel(ivec2(gl_FragCoord.xy), max(ivec2(1), full / 2), full);
    float depth = texelFetch(uDepth, p, 0).r;
    if (depth >= SsaoFarDepth) return;
    vec2 uv = (vec2(p) + 0.5) / vec2(full);
    vec4 homogeneous = uInvViewProjection * vec4(uv * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec3 world = homogeneous.xyz / homogeneous.w;
    vec3 boxUv = (world - uVolumeMin) / uVolumeExtent;
    if (any(lessThan(boxUv, vec3(0))) || any(greaterThanEqual(boxUv, vec3(1)))) return;
    vec4 packedNormal = texelFetch(uNormalRoughness, p, 0);
    vec3 n = normalize(packedNormal.xyz);
    vec4 albedoAo = texelFetch(uAlbedoAo, p, 0);
    float metal = texelFetch(uEmissiveMetallic, p, 0).a;
    vec3 origin = world + n * (uTrace.w * VxgiVoxelSize());
    vec3 diffuse = VxgiDiffuse(origin, n, uTrace.z) * albedoAo.rgb * (1.0 - metal) * uTrace.x;
    vec3 specular = vec3(0);
    if (uTrace.y > 0.0) {
        vec3 toEye = normalize(uEye - world);
        float roughness = packedNormal.w;
        vec3 f0 = mix(vec3(0.04), albedoAo.rgb, metal);
        float grazing = pow(1.0 - max(dot(n, toEye), 0.0), 5.0);
        specular = TraceVxgiCone(origin, reflect(-toEye, n), mix(0.09, 0.7, roughness), uTrace.z).rgb *
                   mix(f0, vec3(1), grazing) * uTrace.y;
    }
    FragColor = vec4(min((diffuse + specular) * mix(0.65, 1.0, albedoAo.a), vec3(1.25)), 0);
}

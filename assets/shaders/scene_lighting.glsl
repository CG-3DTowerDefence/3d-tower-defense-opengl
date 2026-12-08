#include "dynamic_lights.glsl"
#include "spot_shadow.glsl"
#include "cloud_shadow.glsl"
#include "ltc.glsl"

#ifdef TD_TILED_DEFERRED
layout(std430, binding = 1) readonly buffer VisibleTileLights {
    TileLightList tileLists[];
};
uniform int uTileColumns;
#endif

LitSplit LightContributionSplit(PbrSample material, vec3 world, vec3 viewDirection, uint index) {
    vec3 offset = lights[index].positionRadius.xyz - world;
    float dist2 = dot(offset, offset);
    float radius2 = lights[index].positionRadius.w * lights[index].positionRadius.w;
    if (dist2 >= radius2) {
        return LitSplit(vec3(0.0), vec3(0.0));
    }
    vec3 toLight = offset * inversesqrt(max(dist2, 1e-6));
    float normalizedDist2 = dist2 / radius2;
    float window = 1.0 - normalizedDist2 * normalizedDist2;
    float attenuation = window * window / max(dist2, 0.16);
    if (lights[index].coneType.y > 0.5) {
        attenuation *= smoothstep(lights[index].directionOuter.w, lights[index].coneType.x,
                                  dot(-toLight, lights[index].directionOuter.xyz));
        if (attenuation <= 0.0) {
            return LitSplit(vec3(0.0), vec3(0.0));
        }
        int shadowSlot = int(floor(lights[index].coneType.z + 0.5));
        if (shadowSlot >= 0) {
            attenuation *= SampleSpotShadowPcf(shadowSlot, world, material.normal, toLight);
            if (attenuation <= 0.0) {
                return LitSplit(vec3(0.0), vec3(0.0));
            }
        }
    }
    vec4 radiance = lights[index].colorIntensity;
    vec3 scale = radiance.rgb * (radiance.w * attenuation);
    LitSplit brdf = CookTorranceSplit(material.base.rgb, material.metallic, material.roughness,
                                      material.normal, viewDirection, toLight);
    return LitSplit(brdf.diffuse * scale, brdf.specular * scale);
}

LitSplit LocalLightingSplit(PbrSample material, vec3 world, vec3 viewDirection) {
    LitSplit sum = LitSplit(vec3(0.0), vec3(0.0));
#ifdef TD_TILED_DEFERRED
    uvec2 cell = uvec2(gl_FragCoord.xy) / uint(TileSize);
    uint tile = TileIndex(cell, uint(uTileColumns));
    uint visible = tileLists[tile].count;
    // A saturated tile falls back to the full list so no light is lost.
    bool useTileList = visible <= MaxLightsPerTile;
    uint end = useTileList ? visible : uint(uLightCount);
#else
    uint end = uint(uLightCount);
#endif
    for (uint i = 0u; i < end; ++i) {
        uint index = i;
#ifdef TD_TILED_DEFERRED
        if (useTileList) {
            index = tileLists[tile].indices[i];
        }
#endif
        LitSplit c = LightContributionSplit(material, world, viewDirection, index);
        sum.diffuse += c.diffuse;
        sum.specular += c.specular;
    }
    return sum;
}

vec3 LocalLighting(PbrSample material, vec3 world, vec3 viewDirection) {
    LitSplit local = LocalLightingSplit(material, world, viewDirection);
    return local.diffuse + local.specular;
}

LitSplit ShadeSurfaceSplit(PbrSample material, vec3 world, vec3 dx, vec3 dy,
                           float contactAo, float surfaceSunVisibility) {
    if (uPbrDebugView != 0) {
        return LitSplit(PbrDebug(material), vec3(0.0));
    }
    vec3 v = SafeUnit(uEye - world, material.normal);
    LitSplit ltc = LtcLightingSplit(world, material.normal, v, material.roughness,
                                    mix(vec3(0.04), material.base.rgb, material.metallic),
                                    material.base.rgb * (1.0 - material.metallic));
    if (uViewLtcOnly) return ltc;
    float viewDepth = uUseCascades ? abs((uView * vec4(world, 1.0)).z) : 0.0;
    int layer = uUseCascades ? CascadeForDepth(viewDepth) : 0;
    float facing = max(dot(material.normal, uLightDirection), 0.0);
    float visibility = facing > 0.0 ? DirectVisibility(world, dx, dy, facing, layer, viewDepth) : 1.0;
    LitSplit sun = CookTorranceSplit(material.base.rgb, material.metallic, material.roughness,
                                     material.normal, v, uLightDirection);
    vec3 sunScale = uSunRadiance * (visibility * surfaceSunVisibility * CloudSunVisibility(world));
    LitSplit env = EnvironmentLightSplit(material, v);

    LitSplit total;
    total.diffuse = sun.diffuse * sunScale + env.diffuse * contactAo;
    total.specular = sun.specular * sunScale + env.specular * contactAo;
    if (uStormAtmosphere != 0) {
        vec3 tint = vec3(0.84, 0.57, 0.79);
        vec3 haze = vec3(0.17, 0.088, 0.20);
        total.diffuse = mix(total.diffuse * tint, haze, 0.3);
        total.specular = (total.specular * tint) * 0.7;
    }
    LitSplit local = LocalLightingSplit(material, world, v);
    total.diffuse += local.diffuse + ltc.diffuse;
    total.specular += local.specular + ltc.specular + material.emission;
    if (uVisualizeCascades) {
        total.diffuse = CascadeTint(layer, viewDepth, total.diffuse);
    }
    return total;
}

vec3 ShadeSurface(PbrSample material, vec3 world, vec3 dx, vec3 dy, float contactAo, float surfaceSunVisibility) {
    LitSplit split = ShadeSurfaceSplit(material, world, dx, dy, contactAo, surfaceSunVisibility);
    return split.diffuse + split.specular;
}

// Water surface: filtered wave slopes, Fresnel reflection, broken sun glitter, coastal color and foam.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "terrain_common.glsl"
#include "ocean_common.glsl"
#include "lighting.glsl"

layout(push_constant, scalar) uniform Push { FrameData frame; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec2 inFlat;
layout(location = 0) out vec4 outColor;

float foamPattern(FrameData f, vec2 p) {
    float a = ARR(f.textures.groundAlbedo, ANISO_REPEAT, vec3(p / 9.0 + f.time * vec2(0.012, 0.02), 2.0)).a;
    float b = ARR(f.textures.groundAlbedo, ANISO_REPEAT, vec3(p.yx / 23.0 - f.time * vec2(0.008, 0.005), 0.0)).a;
    return a * 0.6 + b * 0.55;
}

/// Zero in the calm water between the breakwaters, one in the open sea. Two circles follow the crests of the breakwaters.
float exposure(vec2 xz) {
    vec2 p = vec2(xz.x, -xz.y);
    return smoothstep(-26.0, 4.0, max(length(p - vec2(-1565.0, 2552.0)) - 489.0, length(p - vec2(-1617.0, 2589.0)) - 511.0));
}

void main() {
    FrameData f = pc.frame;
    vec3 world = f.camera + inRelative;
    float viewDistance = length(inRelative);
    vec3 view = -inRelative / viewDistance;
    float depth = max(-terrainHeight(f, world.xz), 0.0);

    // Mean slope from mipmaps, the lost variance widens the highlight and keeps it stable.
    vec2 slope = vec2(0.0);
    float variance = 0.0, crest = 0.0;
    float open = exposure(world.xz), calm = (0.18 + 0.82 * smoothstep(0.1, 5.0, depth)) * mix(0.62, 1.0, open);
    for (int c = 0; c < OCEAN_CASCADES; ++c) {
        vec4 s = ARR(f.textures.oceanSlope, ANISO_REPEAT, vec3(inFlat / OCEAN_LENGTH[c], c));
        slope += s.xy;
        variance += max(s.z - dot(s.xy, s.xy), 0.0);
        if (c < 2) crest = max(crest, s.a);
    }
    // Wind gusts darken and brighten patches of the sea.
    float gust = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3((world.xz - f.wind.xz * f.time * 1.6) / 1700.0, 1.0)).a;
    float streak = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(world.xz / vec2(260.0, 1300.0) - vec2(0.0, f.time * 0.004), 1.0)).a;
    float roughSea = mix(0.62, 1.30, smoothstep(0.30, 0.70, gust * 0.65 + streak * 0.35));
    slope *= calm * roughSea;
    variance *= square(calm * roughSea);

    // Impacts leave a ragged foam ring that breaks up while it spreads, and ripples that run ahead of it.
    float impactFoam = 0.0;
    for (uint i = 0u; i < f.foamCount; ++i) {
        vec2 offset = world.xz - f.foam[i].center;
        float radius = f.foam[i].radius, strength = f.foam[i].strength, d = length(offset);
        if (d > radius * 2.2) continue;
        vec2 outward = offset / max(d, 0.01);
        float ragged = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(outward * 0.21 + f.foam[i].center * 0.013, 1.0)).a
                     + 0.6 * ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(world.xz / 13.0, 2.0)).a - 0.8;
        float edge = radius * (0.92 + 0.34 * ragged), width = (0.13 + 0.16 * (1.0 - strength)) * radius + 0.4;
        float ring = exp(-square((d - edge) / width)) * saturate(0.75 + 1.4 * ragged + strength * 0.4);
        float inside = 0.62 * smoothstep(radius, radius * 0.15, d) * strength;
        impactFoam = max(impactFoam, max(ring, inside) * strength);
        float wave = cos((d - radius * 1.25) * 5.5 / (0.6 + 0.12 * radius)) * exp(-square((d - radius * 1.25) / (0.42 * radius + 0.5)));
        slope += outward * wave * 0.20 * strength;
    }
    vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));
    // Facets that face away from the viewer are hidden by the ones in front.
    float facing = dot(normal, view);
    if (facing < 0.02) normal = normalize(normal + view * (0.02 - facing));
    float nv = max(dot(normal, view), 0.02);

    float sunlight = cloudShadow(f, world) * ridgeShadow(f, world);
    if (viewDistance < 3500.0) sunlight *= sunShadow(f, inRelative, vec3(0.0, 1.0, 0.0));

    // Fresnel averaged over the unresolved slopes
    float spread = sqrt(variance);
    float fresnel = 0.02 + 0.98 * pow(1.0 - nv, 5.0) / (1.0 + 11.0 * spread);
    vec3 reflected = reflect(-view, normal);
    reflected.y = max(reflected.y, 0.0) + 0.35 * spread;
    reflected = normalize(reflected);
    vec3 sky = skyRadiance(f, reflected);
    vec3 local = ambientSpecular(f, reflected, saturate(0.18 + 1.6 * spread));
    vec3 mirror = mix(sky, local, 0.75);

    // Sun glitter with a Gaussian slope distribution
    vec3 h = normalize(view + f.sunDirection);
    float a2 = 2.0 * (variance + 0.0009);
    float nh = max(dot(normal, h), 1e-3), tan2 = (1.0 - nh * nh) / (nh * nh);
    float distribution = exp(-tan2 / a2) / (PI * a2 * square(nh * nh));
    float glint = distribution * (0.02 + 0.98 * pow(1.0 - max(dot(view, h), 0.0), 5.0)) / (4.0 * max(nv, 0.12) );
    // Sparkles stay bright close to the viewer, while the distant path keeps structure instead of clipping to white.
    vec3 sparkle = f.sunColor * min(glint, 60.0) * sunlight;
    sparkle /= 1.0 + luminance(sparkle) / mix(11.0, 3.2, smoothstep(250.0, 3500.0, viewDistance));
    vec3 color = mirror * fresnel + sparkle;

    // Water body: absorption reveals the sandy bottom near the coast.
    vec3 absorption = vec3(0.42, 0.085, 0.052);
    float path = depth * (1.0 + 0.6 / max(view.y, 0.25));
    vec3 through = exp(-absorption * path);
    vec3 skyLight = ambientDiffuse(f, vec3(0.0, 1.0, 0.0));
    vec3 light = f.sunColor * sunlight * f.sunDirection.y * 0.75 / PI + skyLight;
    vec3 deep = mix(vec3(0.0065, 0.030, 0.041), vec3(0.012, 0.052, 0.056), smoothstep(0.35, 0.75, gust));
    vec3 bottom = vec3(0.36, 0.30, 0.20) * (0.8 + 0.35 * ARR(f.textures.groundAlbedo, ANISO_REPEAT, vec3(world.xz / 21.0, 3.0)).a);
    vec3 murk = mix(vec3(0.030, 0.125, 0.115), deep, smoothstep(1.5, 26.0, depth));
    vec3 body = light * (bottom * through * through + murk * (1.0 - through * 0.9));
    // Sunlight shining through the crests
    float thin = saturate(inRelative.y + f.camera.y) * pow(saturate(dot(-view, f.sunDirection) * 0.5 + 0.5), 3.0);
    body += f.sunColor * sunlight * vec3(0.010, 0.055, 0.045) * thin;
    color += body * (1.0 - fresnel);

    // Foam: breaking swash along the shore, whitecaps, impact rings
    float foam = 0.0, pattern = foamPattern(f, world.xz);
    vec2 uv = terrainUv(world.xz);
    if (depth < 24.0 && all(greaterThan(uv, vec2(0.0))) && all(lessThan(uv, vec2(1.0)))) {
        float shore = TEX_LOD(f.textures.shoreDistance, LINEAR_CLAMP, uv, 0.0).r * 255.0;
        float wobble = 5.0 * ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(world.xz / 140.0, 1.0)).a;
        // Waves break against steep rock and leave drifting lace. They arrive at different moments along the coast.
        float steep = smoothstep(0.13, 0.36, depth / max(shore, 2.0));
        if (steep > 0.0) {
            float surge = 0.5 + 0.5 * sin(f.time * 0.80 + wobble * 5.0);
            float reach = mix(9.0, 24.0, surge);
            float broken = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(world.xz / 57.0 + f.time * vec2(0.0035, -0.0021), 0.0)).a * 0.6
                         + ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3(world.zx / 21.0 - f.time * vec2(0.006, 0.004), 1.0)).a * 0.4;
            float wash = smoothstep(reach, reach * 0.35, shore) * (0.55 + 0.35 * surge) + smoothstep(68.0, 8.0, shore) * smoothstep(0.42, 0.66, broken) * 0.66;
            foam = steep * saturate(wash) * smoothstep(23.0, 15.0, depth) * mix(0.10, 1.0, open);
        }
        float phase = fract((shore + wobble) / 26.0 + f.time * 0.085);
        float line = smoothstep(0.55, 0.96, phase) * smoothstep(1.0, 0.97, phase);
        float surf = smoothstep(5.5, 0.6, depth);
        foam = max(foam, line * surf * 0.95);
        foam = max(foam, smoothstep(0.75, 0.02, depth) * (0.75 + 0.25 * sin(f.time * 0.9 + wobble)));
    }
    float caps = smoothstep(0.30, 0.95, crest) * smoothstep(0.45, 0.8, gust * 0.6 + streak * 0.5);
    foam = max(foam, caps * 0.75 * smoothstep(9000.0, 1500.0, viewDistance));
    foam = max(foam, impactFoam);
    foam = saturate(foam) * smoothstep(1.0 - saturate(foam) - 0.12, 1.12 - saturate(foam), pattern);
    vec3 foamColor = vec3(0.80, 0.83, 0.84) * (f.sunColor * sunlight * f.sunDirection.y / PI + skyLight);
    color = mix(color, foamColor, foam * 0.92);

    // The last centimeters of water fade into wet sand.
    float film = smoothstep(0.0, 0.16, depth);
    vec3 wetSand = vec3(0.19, 0.155, 0.10) * light;
    color = mix(wetSand, color, max(film, foam));
    outColor = vec4(applyHaze(f, color, inRelative), 1.0);
}

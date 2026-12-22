#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - scenery surfaces. The vertex color gives the base tone; each material code adds its own
// procedural detail (cladding ribs, masonry, roof tiles, planks, window grids, hull paint, rock...).
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec2 vUv;
layout(location = 3) in vec3 vColor;
layout(location = 4) flat in int vMaterial;
layout(location = 0) out vec4 outColor;
layout(push_constant) uniform Push { mat4 model; vec4 params; } pc;

float aaLine(float x, float halfWidth) {
    float w = max(fwidth(x), 1e-4);
    return 1.0 - smoothstep(halfWidth - w, halfWidth + w, abs(x));
}

void main() {
    vec3 world = vRel + u.camPos.xyz;
    float dist = length(vRel);
    vec3 N = normalize(vNormal);
    if (!gl_FrontFacing) N = -N;
    vec3 albedo = vColor;
    float rough = 0.8, metal = 0.0;
    vec3 emissive = vec3(0.0);
    float detail = 1.0 - smoothstep(60.0, 260.0, dist);
    vec2 uv = vUv;
    vec4 nA = texture(uNoise, world.xz * 0.021 + world.y * 0.013);
    vec4 nB = texture(uNoise, vec2(dot(world.xz, vec2(0.61, 0.79)), world.y) * 0.19);
    // A horizontal tangent on the surface for normal perturbation of ribbed materials.
    vec3 T = normalize(cross(vec3(0.0, 1.0, 0.0), N) + vec3(1e-4, 0.0, 0.0));

    switch (vMaterial) {
        case 1: { // corrugated sheet: ribs across the first texture axis
            float phase = uv.x * (6.2831853 / 0.19);
            float rib = cos(phase);
            N = normalize(N + T * rib * 0.38 * detail);
            albedo *= 0.86 + 0.12 * sin(phase) * detail;
            float seam = aaLine(fract(uv.y / 2.4) - 0.5, 0.008) * detail;
            albedo *= 1.0 - 0.3 * seam;
            float rust = smoothstep(0.62, 0.86, nA.r * 0.6 + nB.g * 0.5);
            albedo = mix(albedo, vec3(0.30, 0.17, 0.09), rust * 0.55);
            rough = mix(0.48, 0.85, rust);
            metal = mix(0.55, 0.1, rust);
            break;
        }
        case 2: { // concrete and painted render
            albedo *= 0.82 + 0.32 * nA.g;
            float streak = texture(uNoise, vec2(dot(world.xz, vec2(0.7, 0.71)) * 0.35, world.y * 0.04)).b;
            albedo *= 1.0 - 0.25 * smoothstep(0.55, 0.9, streak);
            rough = 0.92;
            break;
        }
        case 3: { // masonry
            vec2 b = uv / vec2(0.46, 0.2);
            b.x += 0.5 * floor(mod(b.y, 2.0));
            vec2 f = fract(b) - 0.5;
            float mortar = max(aaLine(abs(f.x) - 0.5, 0.045), aaLine(abs(f.y) - 0.5, 0.09)) * detail;
            float tone = hash12(floor(b));
            albedo *= 0.8 + 0.4 * tone * detail + 0.15 * nA.r;
            albedo = mix(albedo, vec3(0.62, 0.60, 0.56), mortar * 0.7);
            rough = 0.93;
            break;
        }
        case 4: { // roof tiles: rows up the slope
            vec2 b = uv.yx / vec2(0.34, 0.26);
            b.y += 0.5 * floor(mod(b.x, 2.0));
            float row = fract(b.x);
            float tone = hash12(floor(b));
            albedo *= (0.72 + 0.4 * tone * detail) * (0.75 + 0.35 * row * detail) * (0.85 + 0.3 * nA.b);
            float moss = smoothstep(0.7, 0.92, nA.g + nB.r * 0.4);
            albedo = mix(albedo, vec3(0.14, 0.17, 0.08), moss * 0.45);
            rough = 0.88;
            break;
        }
        case 5: { // timber: vertical boards with grain
            float board = uv.x / 0.21;
            float tone = hash12(vec2(floor(board), 3.0));
            float grain = texture(uNoise, vec2(uv.x * 2.7, uv.y * 0.22)).a;
            albedo *= (0.78 + 0.35 * tone * detail) * (0.85 + 0.3 * grain * detail);
            albedo *= 1.0 - 0.45 * aaLine(abs(fract(board) - 0.5) - 0.5, 0.03) * detail;
            rough = 0.9;
            break;
        }
        case 6: { // rendered wall with a window grid (texture coordinates in meters)
            albedo *= 0.86 + 0.24 * nA.g;
            vec2 cell = uv / vec2(2.7, 2.9);
            vec2 f = fract(cell);
            vec2 wd = abs(f - vec2(0.5, 0.58)) - vec2(0.19, 0.22);
            float inWindow = (1.0 - smoothstep(-0.005, 0.01, max(wd.x, wd.y)));
            float frame = (1.0 - smoothstep(0.02, 0.035, abs(max(wd.x, wd.y)))) ;
            float bar = max(aaLine(f.x - 0.5, 0.012), aaLine(f.y - 0.58, 0.012)) * inWindow;
            // No windows on the lowest half meter or near wall ends that are too short.
            float valid = step(0.4, uv.y) * step(abs(N.y), 0.3);
            inWindow *= valid; frame *= valid; bar *= valid;
            float lit = step(0.83, hash12(floor(cell) + 11.0));
            vec3 glass = mix(vec3(0.02, 0.03, 0.035), vec3(0.55, 0.42, 0.22), lit * 0.35);
            albedo = mix(albedo, glass, inWindow);
            albedo = mix(albedo, vec3(0.80, 0.79, 0.75), max(frame, bar) * 0.9 * detail);
            rough = mix(0.9, 0.08, inWindow * (1.0 - bar));
            // Rain streaks below the window sills.
            albedo *= 1.0 - 0.18 * smoothstep(0.3, 0.0, f.y) * step(abs(f.x - 0.5), 0.2) * valid;
            break;
        }
        case 7: { // ship and boat hulls: anti-fouling paint, boot topping, streaks
            float y = world.y;
            vec3 base = albedo;
            float streak = texture(uNoise, vec2(dot(world.xz, vec2(0.6, 0.8)) * 0.55, y * 0.03)).r;
            base *= 0.85 + 0.25 * nA.b;
            base = mix(base, vec3(0.25, 0.12, 0.06), smoothstep(0.6, 0.95, streak) * 0.5);
            vec3 bottom = vec3(0.26, 0.055, 0.04) * (0.8 + 0.4 * nA.g);
            float wl = smoothstep(0.55, 0.75, y + (nB.r - 0.5) * 0.12);
            albedo = mix(bottom, base, wl);
            // Wet band at the water line.
            albedo *= 1.0 - 0.45 * (1.0 - smoothstep(0.0, 0.5, y));
            rough = mix(0.35, 0.62, wl);
            metal = 0.15;
            break;
        }
        case 8: { // glazing
            albedo = vColor * 0.5;
            rough = 0.06;
            metal = 0.0;
            break;
        }
        case 9: { // rock armor and dry stone walls
            float blocks = texture(uNoise, world.xz * 0.37 + world.y * 0.21).b;
            albedo *= 0.62 + 0.55 * blocks + 0.18 * nA.r;
            N = normalize(N + (vec3(nB.r, nB.g, nB.b) - 0.5) * 0.55 * detail);
            float wet = 1.0 - smoothstep(0.1, 1.1, world.y);
            albedo *= 1.0 - 0.5 * wet * step(world.y, 3.0);
            vec3 lichen = vec3(0.42, 0.40, 0.22);
            albedo = mix(albedo, lichen, smoothstep(0.72, 0.9, nA.a) * 0.3);
            rough = mix(0.95, 0.45, wet * 0.6);
            break;
        }
        case 10: { // lamps and beacons
            emissive = vColor * 22.0;
            albedo = vec3(0.0);
            rough = 0.3;
            break;
        }
        case 11: { // fabric
            albedo *= 0.85 + 0.25 * nB.a;
            rough = 1.0;
            break;
        }
        case 12: { // rubber
            rough = 0.92;
            break;
        }
        case 13: { // painted or bare metal parts
            float chips = smoothstep(0.74, 0.9, nB.g * 0.7 + nA.a * 0.5);
            albedo = mix(albedo * (0.85 + 0.25 * nA.g), vec3(0.20, 0.13, 0.08), chips * 0.6);
            rough = mix(0.42, 0.8, chips);
            metal = 0.35;
            if (pc.params.z > 0.5) {
                // Breakup fragments take the paint of the aircraft they came from.
                vec3 paint = pc.params.z < 1.5 ? vec3(0.60, 0.62, 0.64) : (pc.params.z < 2.5 ? vec3(0.17, 0.21, 0.12) : vec3(0.25, 0.31, 0.37));
                albedo = mix(vec3(0.25, 0.27, 0.22), paint, step(0.0, N.y * (gl_FrontFacing ? 1.0 : -1.0))) * (0.6 + 0.6 * pc.params.w);
                metal = pc.params.z < 1.5 ? 0.85 : 0.2;
                rough = 0.4;
            }
            break;
        }
        case 14: { // industrial cladding: panel seams and a band of high windows
            float panel = uv.x / 1.25;
            albedo *= 0.84 + 0.2 * hash12(vec2(floor(panel), 5.0)) * detail + 0.14 * nA.g;
            albedo *= 1.0 - 0.4 * aaLine(abs(fract(panel) - 0.5) - 0.5, 0.025) * detail;
            vec2 f = vec2(fract(uv.x / 4.2), uv.y);
            vec2 wd = abs(vec2(f.x - 0.5, f.y - 3.9)) - vec2(0.36, 0.5);
            float inWindow = (1.0 - smoothstep(-0.004, 0.01, max(wd.x, wd.y))) * step(abs(N.y), 0.3);
            float mullion = aaLine(fract(f.x * 6.0) - 0.5, 0.06) * inWindow;
            albedo = mix(albedo, vec3(0.03, 0.045, 0.05), inWindow);
            albedo = mix(albedo, vec3(0.25, 0.26, 0.25), mullion * detail);
            rough = mix(0.75, 0.1, inWindow * (1.0 - mullion));
            metal = mix(0.25, 0.0, inWindow);
            float rust = smoothstep(0.66, 0.9, nA.r * 0.55 + nB.b * 0.5) * (1.0 - inWindow);
            albedo = mix(albedo, vec3(0.28, 0.16, 0.09), rust * 0.5);
            break;
        }
        default: { // plain paint
            albedo *= 0.88 + 0.2 * nA.g;
            rough = 0.6;
            break;
        }
    }
    // Dirt gathers near the ground on everything that stands on land.
    float groundH = terrainHeightLod(world.xz, 0.0);
    float base = 1.0 - smoothstep(0.0, 1.6, world.y - max(groundH, 0.0));
    albedo *= 1.0 - 0.22 * base * step(0.0, groundH - 0.5);

    Surface s;
    s.albedo = albedo;
    s.normal = N;
    s.roughness = rough;
    s.metallic = metal;
    s.ao = 1.0 - 0.35 * base;
    s.emissive = emissive;
    float vis = sunVisibility(vRel, N);
    vec3 color = shadeSurface(s, vRel, vis, true);
    color = applyFog(color, vRel);
    color = applyClouds(color, gl_FragCoord.xy * u.viewport.zw, dist);
    outColor = vec4(color, 1.0);
}

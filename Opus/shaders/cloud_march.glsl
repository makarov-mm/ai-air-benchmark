// Finite-step integration of light through the bounded cloud layer.
#ifndef CLOUD_MARCH_GLSL
#define CLOUD_MARCH_GLSL

struct CloudResult { vec3 light; float transmittance; float distance; };

float henyey(float c, float g) { return (1.0 - g * g) / (4.0 * PI * pow(max(1.0 + g * g - 2.0 * g * c, 1e-3), 1.5)); }

CloudResult marchClouds(FrameData f, vec3 direction, float limit, float dither, int maximumSteps, float stepScale, bool fine) {
    CloudResult r;
    r.light = vec3(0.0);
    r.transmittance = 1.0;
    r.distance = 40000.0;

    float t0 = 0.0, t1 = min(limit, 38000.0);
    if (abs(direction.y) > 1e-4) {
        float a = (CLOUD_BOTTOM - f.camera.y) / direction.y, b = (CLOUD_TOP - f.camera.y) / direction.y;
        t0 = max(t0, min(a, b));
        t1 = min(t1, max(a, b));
    } else if (f.camera.y < CLOUD_BOTTOM || f.camera.y > CLOUD_TOP) {
        return r;
    }
    if (t0 >= t1) return r;

    float cosine = dot(direction, f.sunDirection);
    // Forward peak with a weak backward lobe, repeated with softer lobes for light scattered several times
    float phase0 = mix(henyey(cosine, 0.78), henyey(cosine, -0.25), 0.28) + 0.30 * henyey(cosine, 0.96) * 0.12;
    float phase1 = mix(henyey(cosine, 0.42), henyey(cosine, -0.12), 0.35);
    float phase2 = 1.0 / (4.0 * PI);
    vec3 skyLight = ambientDiffuse(f, vec3(0.0, 1.0, 0.0)), groundLight = ambientDiffuse(f, vec3(0.0, -1.0, 0.0));
    // Light that was scattered many times mixes with the sky and loses the warm hue of the low sun.
    vec3 scattered = mix(f.sunColor, vec3(luminance(f.sunColor)), 0.55);

    float t = t0, weighted = 0.0, weight = 0.0;
    float stride = clamp(t0 * 0.0095, 24.0, 170.0) * stepScale;
    t += stride * dither;
    float reached = t0;         // Everything before this distance is known to be clear or already integrated.
    int inside = 0;
    for (int i = 0; i < maximumSteps && t < t1; ++i) {
        vec3 p = f.camera + direction * t;
        float random = fract(dither + float(i + 1) * 0.61803399);
        if (inside == 0) {
            float clear = cloudClearance(f, p);
            stride = clamp(t * 0.0095, 24.0, 170.0) * stepScale;
            if (clear > stride) {
                // A random part of the step hides the layers that equal jumps would leave on the cloud surface.
                reached = t + clear * 0.9;
                t = reached + stride * random;
                continue;
            }
        }
        float detail = fine ? smoothstep(17000.0, 6000.0, t) + smoothstep(4200.0, 1500.0, t) : 0.0;
        float density = cloudDensity(f, p, detail);
        float dense = clamp(t * 0.0036, 9.0, 85.0) * stepScale;
        if (density > 0.004 && inside == 0 && stride > dense * 1.5) {
            // First contact: return to the last clear sample and continue with short steps.
            inside = 5;
            t = reached + dense * random;
            stride = dense;
            continue;
        }
        if (inside > 0) {
            stride = dense;
            inside = density > 0.004 ? 5 : inside - 1;
        }
        reached = t;
        if (density > 0.004) {
            // Air close to the camera thins out so that the player's aircraft stays visible.
            density *= smoothstep(4.0, 75.0, t);
            float extinction = max(density * CLOUD_EXTINCTION, 1e-6);
            float sunDepth = VOL_LOD(f.textures.cloudLight, LINEAR_REPEAT, cloudUv(f, p), 0.0).r;
            if (fine && t < 14000.0) {
                float near = cloudDensity(f, p + f.sunDirection * 26.0, detail) * 40.0 + cloudDensity(f, p + f.sunDirection * 78.0, 0.0) * 70.0;
                sunDepth = max(sunDepth * 0.82, near * CLOUD_EXTINCTION) + near * CLOUD_EXTINCTION * 0.30;
            }
            float height = saturate((p.y - 640.0) / 1300.0);
            float powder = 1.0 - 0.55 * exp(-sunDepth * 2.0 - density * 1.4);
            vec3 sun = f.sunColor * phase0 * exp(-sunDepth) + scattered * (0.55 * phase1 * exp(-sunDepth * 0.42) + 0.32 * phase2 * exp(-sunDepth * 0.13));
            sun *= PI * mix(powder, 1.0, 0.5 + 0.5 * cosine);
            vec3 ambient = mix(groundLight * 0.55 + skyLight * 0.16, skyLight * 0.62, smoothstep(0.0, 0.85, height)) * (0.55 + 0.45 * exp(-density * 1.2));
            vec3 source = (sun + ambient) * density * CLOUD_EXTINCTION;
            float through = exp(-extinction * stride);
            r.light += r.transmittance * source * (1.0 - through) / extinction;
            float absorbed = r.transmittance * (1.0 - through);
            weighted += t * absorbed;
            weight += absorbed;
            r.transmittance *= through;
            if (r.transmittance < 0.012) {
                r.transmittance = 0.0;
                break;
            }
        }
        t += stride;
    }
    if (weight > 0.0) {
        r.distance = weighted / weight;
        // Haze between the camera and the visible cloud surface
        vec3 relative = direction * r.distance, through = hazeTransmittance(f, relative);
        r.light = r.light * through + hazeColor(f, direction) * (1.0 - through) * (1.0 - r.transmittance);
    }
    return r;
}

#endif

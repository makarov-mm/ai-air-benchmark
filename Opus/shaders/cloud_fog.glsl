// Attenuation of transparent objects by the cloud layer, integrated with a few samples of the coarse field.
#ifndef CLOUD_FOG_GLSL
#define CLOUD_FOG_GLSL

float cloudVisibility(FrameData f, vec3 relative) {
    float distance_ = length(relative);
    float low = min(f.camera.y, f.camera.y + relative.y), high = max(f.camera.y, f.camera.y + relative.y);
    if (high < CLOUD_BOTTOM || low > CLOUD_TOP || distance_ < 20.0) return 1.0;
    const int SAMPLES = 14;
    float sum = 0.0;
    for (int i = 0; i < SAMPLES; ++i) {
        vec3 p = f.camera + relative * ((float(i) + 0.5) / float(SAMPLES));
        float shape = VOL_LOD(f.textures.cloudField, LINEAR_REPEAT, vec3((p.xz - f.wind.xz * f.cloudTime - CLOUD_ORIGIN) / CLOUD_PERIOD, clamp((p.y - CLOUD_BOTTOM) / (CLOUD_TOP - CLOUD_BOTTOM), 0.016, 0.984)), 0.0).r;
        sum += smoothstep(0.15, 0.48, shape);
    }
    return exp(-sum / float(SAMPLES) * distance_ * 0.034);
}

#endif

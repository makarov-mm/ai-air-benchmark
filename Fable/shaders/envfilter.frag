#version 450
// BREAKWATER - environment cube filtering: each mip level of the output holds a wider blur of the capture,
// so that rough surfaces can look up a matching pre-blurred reflection.
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0) uniform samplerCube uEnv;
layout(push_constant) uniform Push { vec4 right; vec4 up; vec4 forward; vec4 pad; } pc; // right.w = mip, up.w = face size
void main() {
    vec3 dir = normalize(pc.forward.xyz + pc.right.xyz * (vUv.x * 2.0 - 1.0) + pc.up.xyz * (1.0 - vUv.y * 2.0));
    float mip = pc.right.w;
    if (mip < 0.5) {
        outColor = vec4(textureLod(uEnv, dir, 0.0).rgb, 1.0);
        return;
    }
    vec3 t = normalize(cross(dir, abs(dir.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0)));
    vec3 b = cross(dir, t);
    float radius = 2.0 / pc.up.w * 1.7;
    vec3 sum = vec3(0.0);
    float wsum = 0.0;
    const int TAPS = 20;
    for (int i = 0; i < TAPS; ++i) {
        float r = sqrt((float(i) + 0.5) / float(TAPS));
        float a = float(i) * 2.39996;
        vec3 d = normalize(dir + (t * cos(a) + b * sin(a)) * (r * radius));
        float w = 1.0 - 0.55 * r * r;
        sum += textureLod(uEnv, d, mip - 0.5).rgb * w;
        wsum += w;
    }
    outColor = vec4(sum / wsum, 1.0);
}

// Paved surfaces of the home airfield, evaluated analytically so markings stay crisp at any distance.
// Local coordinates: x = east, y = north, meters.
#ifndef AIRFIELD_GLSL
#define AIRFIELD_GLSL

const vec2 RUNWAY_HALF = vec2(22.0, 800.0);
const float THRESHOLD = 664.0;      // Distance of the displaced thresholds from the runway midpoint

float boxDistance(vec2 p, vec2 center, vec2 halfSize) {
    vec2 d = abs(p - center) - halfSize;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0);
}
float segmentDistance(vec2 p, vec2 a, vec2 b) {
    vec2 q = p - a, d = b - a;
    return length(q - d * saturate(dot(q, d) / dot(d, d)));
}
float arcDistance(vec2 p, vec2 center, float radius, float from, float to) {
    vec2 q = p - center;
    float angle = atan(q.y, q.x), middle = 0.5 * (from + to), halfSpan = 0.5 * (to - from);
    float delta = mod(angle - middle + PI, 2.0 * PI) - PI;
    if (abs(delta) <= halfSpan) return abs(length(q) - radius);
    vec2 a = center + radius * vec2(cos(from), sin(from)), b = center + radius * vec2(cos(to), sin(to));
    return min(length(p - a), length(p - b));
}

/// Distance to the center line of the drainage ditches, identical to DitchDistance in src/world/terrain.cpp.
float ditchDistance(vec2 p) {
    float d = min(segmentDistance(p, vec2(66.0, -930.0), vec2(66.0, 1120.0)), segmentDistance(p, vec2(102.0, -620.0), vec2(102.0, 640.0)));
    return min(d, segmentDistance(p, vec2(66.0, 248.0), vec2(102.0, 248.0)));
}

/// Stroke distance of the runway numerals inside a cell of width 6 and height 10 with the origin at the lower left.
float digitDistance(vec2 p, int digit) {
    if (digit == 1) return min(segmentDistance(p, vec2(3.4, 0.0), vec2(3.4, 10.0)), segmentDistance(p, vec2(3.4, 10.0), vec2(1.6, 8.2)));
    if (digit == 3) return min(arcDistance(p, vec2(2.9, 7.35), 2.65, -1.35, 2.6), arcDistance(p, vec2(2.9, 2.65), 2.65, -2.6, 1.35));
    if (digit == 6) return min(arcDistance(p, vec2(3.0, 2.8), 2.8, -PI, PI), min(segmentDistance(p, vec2(0.25, 3.4), vec2(3.7, 10.0)), 100.0));
    return min(arcDistance(p, vec2(3.0, 7.45), 2.45, -PI, PI), arcDistance(p, vec2(3.0, 2.5), 2.6, -PI, PI));
}

/// Paint coverage of the runway markings.
float runwayPaint(vec2 p, float pixel) {
    float paint = 1e6;
    // Side stripes and dashed centerline
    paint = min(paint, max(abs(abs(p.x) - 20.6) - 0.45, abs(p.y) - 798.0));
    float dash = abs(mod(p.y + 25.0, 50.0) - 25.0) - 15.0;
    if (abs(p.y) < THRESHOLD - 86.0) paint = min(paint, max(abs(p.x) - 0.45, dash));
    // Each end is drawn in the direction of its own approach.
    vec2 q = p.y < 0.0 ? p : -p;
    float along = q.y + THRESHOLD;      // Zero at the threshold, positive toward the middle
    paint = min(paint, max(abs(along + 1.0) - 0.9, abs(q.x) - 20.0));
    float stripe = abs(mod(abs(q.x) - 1.9, 3.5) - 0.9) - 0.9;
    paint = min(paint, max(max(stripe, abs(along - 20.0) - 15.0), max(abs(q.x) - 19.0, 1.8 - abs(q.x))));
    // Arrows on the displaced part of the runway
    float a = mod(along + 126.0, 60.0);
    if (along > -132.0 && along < -8.0) {
        paint = min(paint, max(abs(q.x) - 0.45, abs(a - 24.0) - 14.0));
        paint = min(paint, max(abs(abs(q.x) + a - 42.0) - 0.8, max(30.0 - a, a - 42.4)));
    }
    // Numerals 36 and 18, eighteen meters tall
    vec2 n = (q - vec2(-12.4, -THRESHOLD + 46.0)) / 1.8;
    if (n.x > -1.5 && n.x < 15.5 && n.y > -1.5 && n.y < 11.5) {
        float digits = p.y < 0.0 ? min(digitDistance(n, 3), digitDistance(n - vec2(7.6, 0.0), 6)) : min(digitDistance(n, 1), digitDistance(n - vec2(7.6, 0.0), 8));
        paint = min(paint, (digits - 0.62) * 1.8);
    }
    // Touchdown zone blocks
    for (int i = 0; i < 3; ++i) paint = min(paint, boxDistance(vec2(abs(q.x), along), vec2(9.0, 150.0 + 75.0 * float(i)), vec2(3.0 - float(i) * 0.75, 11.0)));
    return saturate(0.5 - paint / pixel);
}

/// Rubber left by many landings, strongest between the threshold and the touchdown zone.
float tireStreaks(vec2 p, FrameData f) {
    vec2 q = p.y < 0.0 ? p : -p;
    float along = q.y + 800.0;
    float zone = smoothstep(20.0, 150.0, along) * smoothstep(760.0, 330.0, along);
    float lanes = 0.0;
    for (int i = 0; i < 7; ++i) {
        float h = unit(hash(uint(i) + (p.y < 0.0 ? 11u : 71u)));
        float start = 40.0 + 330.0 * unit(hash(uint(i) * 7u + 3u)), length_ = 130.0 + 260.0 * h;
        float drift = (h - 0.5) * 6.4 + sin(along * 0.006 + h * 9.0) * 0.7;
        float along01 = smoothstep(start, start + 26.0, along) * smoothstep(start + length_, start + length_ * 0.6, along);
        lanes += along01 * (exp(-square((q.x - drift - 1.78) / 0.17)) + exp(-square((q.x - drift + 1.78) / 0.17))) * (0.45 + 0.55 * h);
    }
    float haze = exp(-square(q.x / 4.6)) * 0.30;
    float broken = 0.65 + 0.7 * ARR(f.textures.groundAlbedo, ANISO_REPEAT, vec3(p * vec2(0.35, 0.03), 7.0)).a;
    return saturate((lanes * 0.85 + haze) * zone * broken);
}

struct Pavement {
    float asphalt;      // Runway and taxiways
    float concrete;     // Apron and hangar floors
    float edge;         // Signed distance to the closest paved edge, negative inside
    float asphaltEdge;  // The same for each kind of pavement
    float concreteEdge;
};

Pavement pavementAt(vec2 p, float pixel) {
    Pavement r;
    float runway = boxDistance(p, vec2(0.0), RUNWAY_HALF);
    float taxi = boxDistance(p, vec2(-78.0, -90.0), vec2(7.5, 640.0));
    taxi = min(taxi, boxDistance(p, vec2(-46.0, -722.0), vec2(39.5, 7.5)));
    taxi = min(taxi, boxDistance(p, vec2(-46.0, -196.0), vec2(39.5, 7.5)));
    taxi = min(taxi, boxDistance(p, vec2(-46.0, 352.0), vec2(39.5, 7.5)));
    taxi = min(taxi, boxDistance(p, vec2(-46.0, 542.0), vec2(39.5, 7.5)));
    float apron = boxDistance(p, vec2(-143.0, -184.0), vec2(58.0, 262.0));
    apron = min(apron, boxDistance(p, vec2(-226.0, -254.0), vec2(26.0, 142.0)));
    r.asphaltEdge = min(runway, taxi);
    r.concreteEdge = apron;
    r.edge = min(r.asphaltEdge, r.concreteEdge);
    r.asphalt = saturate(0.5 - r.asphaltEdge / pixel);
    r.concrete = saturate(0.5 - r.concreteEdge / pixel) * (1.0 - r.asphalt);
    return r;
}

#endif

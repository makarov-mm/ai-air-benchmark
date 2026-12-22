#include "assets/ProceduralAssets.h"

namespace bw {

namespace {

// Helper to append a mesh with all vertices offset by (-pivot) so it rotates cleanly around pivotLocal!
void FinalizeHingedPart(HingedPart& part, const Vec3& pivot, const Vec3& axis) {
    part.pivotLocal = pivot;
    part.axisLocal = axis.Normalized({1.0f, 0.0f, 0.0f});
    for (auto& v : part.mesh.vertices) {
        v.pos -= pivot;
    }
    part.mesh.FinalizeBoundsAndTangents();
}

void AppendMeshTransformed(MeshData& dst, const MeshData& src, const Vec3& offset = {0.0f, 0.0f, 0.0f}, const Quat& rot = Quat::Identity(), const Vec3& scale = {1.0f, 1.0f, 1.0f}) {
    uint32_t base = static_cast<uint32_t>(dst.vertices.size());
    for (const auto& sv : src.vertices) {
        MeshVertex v = sv;
        v.pos = offset + rot.Rotate(ComponentMul(sv.pos, scale));
        v.normal = rot.Rotate(sv.normal).Normalized();
        dst.vertices.push_back(v);
    }
    for (uint32_t idx : src.indices) {
        dst.indices.push_back(base + idx);
    }
}

// Build exposed structural spar, broken ribs & jagged torn skin stump at wing break plane xBreak
void BuildDamagedWingStump(
    MeshData& dst,
    float signX, // -1 left, +1 right
    float xRoot,
    float xBreak,
    float rootChord,
    float breakChord,
    float rootY,
    float breakY,
    float zLeadRoot,
    float zLeadBreak,
    const Vec4& topCol,
    const Vec4& botCol,
    const Vec4& skinPbr,
    const Vec2& uvMin,
    const Vec2& uvMax) {
    // Intact inner stub up to xBreak
    geom::AppendAirfoilWing(
        dst,
        {signX * xRoot, rootY, zLeadRoot}, rootChord, 0.14f,
        {signX * xBreak, breakY, zLeadBreak}, breakChord, 0.125f,
        0.022f, /*roundedTip=*/false, 4, 18,
        topCol, botCol, skinPbr,
        uvMin, {Lerp(uvMin.x, uvMax.x, 0.35f), uvMax.y});

    // Dark recessed interior cavity face at xBreak
    Vec4 darkInterior{0.035f, 0.038f, 0.042f, 1.0f};
    Vec4 matteMetal{0.65f, 0.65f, 0.0f, 0.35f};
    geom::AppendBox(
        dst,
        {signX * (xBreak - 0.02f), breakY, zLeadBreak + breakChord * 0.45f},
        {0.04f, breakChord * 0.052f, breakChord * 0.40f},
        darkInterior, {0.2f, 0.85f, 0.0f, 0.2f});

    // Exposed structural main I-beam spar & rear spar protruding past break!
    Vec4 sparAluminum{0.52f, 0.54f, 0.56f, 1.0f};
    geom::AppendBox(
        dst,
        {signX * (xBreak + 0.36f), breakY + 0.01f, zLeadBreak + breakChord * 0.28f},
        {0.42f, breakChord * 0.048f, 0.045f},
        sparAluminum, matteMetal);
    geom::AppendBox(
        dst,
        {signX * (xBreak + 0.22f), breakY, zLeadBreak + breakChord * 0.66f},
        {0.26f, breakChord * 0.032f, 0.035f},
        sparAluminum, matteMetal);

    // Broken airfoil ribs & jagged torn skin strips
    for (int r = 0; r < 2; ++r) {
        float rx = signX * (xBreak + 0.14f + 0.20f * static_cast<float>(r));
        geom::AppendBox(
            dst,
            {rx, breakY, zLeadBreak + breakChord * (0.42f - 0.06f * static_cast<float>(r))},
            {0.02f, breakChord * 0.044f, breakChord * 0.28f},
            {0.38f, 0.40f, 0.42f, 1.0f}, matteMetal,
            Quat::FromAxisAngle({0.0f, 0.0f, 1.0f}, signX * 0.12f * static_cast<float>(r + 1)));
    }
    for (int j = 0; j < 4; ++j) {
        float zOff = zLeadBreak + breakChord * (0.14f + 0.20f * static_cast<float>(j));
        geom::AppendBox(
            dst,
            {signX * (xBreak + 0.08f), breakY + ((j & 1) ? 0.07f : -0.06f), zOff},
            {0.11f, 0.012f, 0.07f},
            (j & 1) ? topCol : botCol, skinPbr,
            Quat::FromHeadingPitchRollDeg(j * 18.0f - 25.0f, (j & 1) ? 22.0f : -18.0f, 0.0f));
    }
}

void BuildCockpitInteriorAndPilot(MeshData& dst, const Vec3& cockpitOrigin, float scale = 1.0f) {
    Vec4 tubColor{0.10f, 0.12f, 0.11f, 1.0f};
    Vec4 pbrMatte{0.10f, 0.78f, 0.0f, 0.55f};

    // Cockpit tub floor, armored seat backrest, instrument panel coaming & control stick
    geom::AppendBox(dst, cockpitOrigin + Vec3{0.0f, -0.32f, 0.05f} * scale, Vec3{0.34f, 0.05f, 0.62f} * scale, tubColor, pbrMatte);
    geom::AppendBox(dst, cockpitOrigin + Vec3{0.0f,  0.04f, 0.44f} * scale, Vec3{0.28f, 0.36f, 0.05f} * scale, {0.16f, 0.18f, 0.15f, 1.0f}, pbrMatte);
    // Tan shoulder harness straps
    geom::AppendBox(dst, cockpitOrigin + Vec3{-0.10f, 0.06f, 0.40f} * scale, Vec3{0.035f, 0.26f, 0.02f} * scale, {0.58f, 0.48f, 0.30f, 1.0f}, pbrMatte);
    geom::AppendBox(dst, cockpitOrigin + Vec3{ 0.10f, 0.06f, 0.40f} * scale, Vec3{0.035f, 0.26f, 0.02f} * scale, {0.58f, 0.48f, 0.30f, 1.0f}, pbrMatte);
    // Instrument panel + control stick
    geom::AppendBox(dst, cockpitOrigin + Vec3{0.0f, 0.10f, -0.44f} * scale, Vec3{0.30f, 0.20f, 0.08f} * scale, {0.06f, 0.06f, 0.07f, 1.0f}, pbrMatte);
    geom::AppendCylinder(dst, cockpitOrigin + Vec3{0.0f, -0.28f, -0.14f} * scale, cockpitOrigin + Vec3{0.0f, 0.05f, -0.18f} * scale, 0.022f * scale, 0.018f * scale, 8, {0.15f, 0.15f, 0.16f, 1.0f}, pbrMatte);

    // Simple helmeted pilot silhouette (torso, shoulders, flight helmet, goggles)
    geom::AppendBox(dst, cockpitOrigin + Vec3{0.0f, -0.02f, 0.24f} * scale, Vec3{0.21f, 0.24f, 0.15f} * scale, {0.24f, 0.17f, 0.11f, 1.0f}, pbrMatte); // Leather flight jacket
    geom::AppendCylinder(dst, cockpitOrigin + Vec3{0.0f, 0.22f, 0.22f} * scale, cockpitOrigin + Vec3{0.0f, 0.44f, 0.22f} * scale, 0.135f * scale, 0.115f * scale, 12, {0.28f, 0.19f, 0.11f, 1.0f}, pbrMatte); // Helmet
    geom::AppendBox(dst, cockpitOrigin + Vec3{0.0f, 0.35f, 0.10f} * scale, Vec3{0.105f, 0.042f, 0.04f} * scale, {0.12f, 0.14f, 0.16f, 1.0f}, {0.4f, 0.2f, 0.0f, 1.0f}); // Goggles
}

void BuildPropellerMeshes(
    MeshData& outSpinner,
    MeshData& outBladesLowRpm,
    MeshData& outBlurDiskHighRpm,
    float radius,
    const Vec4& spinnerColor,
    const Vec4& tipPaintColor) {
    outSpinner.Clear();
    outBladesLowRpm.Clear();
    outBlurDiskHighRpm.Clear();

    // Smooth ogive spinner cone along -Z
    const int spinRings = 6;
    for (int i = 0; i < spinRings; ++i) {
        float t0 = static_cast<float>(i) / static_cast<float>(spinRings);
        float t1 = static_cast<float>(i + 1) / static_cast<float>(spinRings);
        float z0 = -0.68f * t0;
        float z1 = -0.68f * t1;
        float r0 = 0.34f * std::sqrt(std::max(0.0f, 1.0f - t0 * t0 * 0.96f));
        float r1 = (i == spinRings - 1) ? 0.015f : 0.34f * std::sqrt(std::max(0.0f, 1.0f - t1 * t1 * 0.96f));
        geom::AppendCylinder(outSpinner, {0.0f, 0.0f, z0}, {0.0f, 0.0f, z1}, r0, r1, 18,
                             spinnerColor, {0.15f, 0.24f, 0.0f, 1.0f}, i == 0, i == spinRings - 1);
    }
    outSpinner.FinalizeBoundsAndTangents();

    // Three twisted airfoil propeller blades with painted tips!
    Vec4 bladeDark{0.08f, 0.085f, 0.095f, 1.0f};
    Vec4 bladePbr{0.35f, 0.32f, 0.0f, 1.0f};
    for (int b = 0; b < 3; ++b) {
        float baseAngle = (static_cast<float>(b) / 3.0f) * kTwoPi;
        Quat rotZ = Quat::FromAxisAngle({0.0f, 0.0f, -1.0f}, baseAngle);

        // Hub shank + inner blade + painted tip
        MeshData singleBlade;
        geom::AppendCylinder(singleBlade, {0.0f, 0.18f, -0.22f}, {0.0f, 0.42f, -0.22f}, 0.055f, 0.065f, 10, bladeDark, bladePbr);

        // Twisted main blade body (pitch twist decreases toward tip)
        Quat pitchInner = Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, 24.0f * kDegToRad);
        Quat pitchTip   = Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, 12.0f * kDegToRad);
        geom::AppendBox(singleBlade, {0.0f, radius * 0.50f, -0.22f}, {0.115f, radius * 0.34f, 0.018f}, bladeDark, bladePbr, pitchInner);
        geom::AppendBox(singleBlade, {0.0f, radius * 0.89f, -0.22f}, {0.092f, radius * 0.09f, 0.014f}, tipPaintColor, {0.12f, 0.28f, 0.0f, 1.0f}, pitchTip);

        AppendMeshTransformed(outBladesLowRpm, singleBlade, {0.0f, 0.0f, 0.0f}, rotZ);
    }
    outBladesLowRpm.FinalizeBoundsAndTangents();

    // High-RPM translucent swept propeller disk (double-sided ring with UV encoding radial r in uv.x and angle theta in uv.y!)
    const int slices = 40;
    const float rInner = 0.32f;
    const float zPlane = -0.22f;
    for (int side = 0; side < 2; ++side) {
        float nz = (side == 0) ? -1.0f : 1.0f;
        float zOff = zPlane + nz * 0.005f;
        uint32_t base = static_cast<uint32_t>(outBlurDiskHighRpm.vertices.size());
        for (int i = 0; i <= slices; ++i) {
            float frac = static_cast<float>(i) / static_cast<float>(slices);
            float a = frac * kTwoPi;
            float ca = std::cos(a);
            float sa = std::sin(a);

            MeshVertex vi{}, vo{};
            vi.pos = {ca * rInner, sa * rInner, zOff};
            vi.normal = {0.0f, 0.0f, nz};
            vi.uv = {0.18f, frac};
            vi.color = {0.14f, 0.15f, 0.16f, 0.20f};
            vi.pbr = {0.2f, 0.4f, 2.0f, 1.0f}; // pbr.z == 2.0 flags prop blur disk shader treatment!

            vo.pos = {ca * radius, sa * radius, zOff};
            vo.normal = {0.0f, 0.0f, nz};
            vo.uv = {1.0f, frac};
            vo.color = {tipPaintColor.x, tipPaintColor.y, tipPaintColor.z, 0.34f};
            vo.pbr = {0.2f, 0.4f, 2.0f, 1.0f};

            outBlurDiskHighRpm.vertices.push_back(vi);
            outBlurDiskHighRpm.vertices.push_back(vo);
        }
        for (int i = 0; i < slices; ++i) {
            uint32_t a = base + static_cast<uint32_t>(i * 2);
            outBlurDiskHighRpm.indices.push_back(a);
            outBlurDiskHighRpm.indices.push_back(a + 2);
            outBlurDiskHighRpm.indices.push_back(a + 3);
            outBlurDiskHighRpm.indices.push_back(a);
            outBlurDiskHighRpm.indices.push_back(a + 3);
            outBlurDiskHighRpm.indices.push_back(a + 1);
        }
    }
    outBlurDiskHighRpm.FinalizeBoundsAndTangents();
}

void BuildLandingGearMeshes(
    ArticulatedAircraftModel& m,
    const AircraftTuning& t) {
    Vec4 strutSteel{0.62f, 0.65f, 0.68f, 1.0f};
    Vec4 strutPbr{0.85f, 0.28f, 0.0f, 1.0f};
    Vec4 tireRubber{0.075f, 0.078f, 0.082f, 1.0f};
    Vec4 tirePbr{0.02f, 0.88f, 0.0f, 0.85f};
    Vec4 doorColor{0.58f, 0.60f, 0.63f, 1.0f};

    for (int side = 0; side < 2; ++side) {
        float signX = (side == 0) ? -1.0f : 1.0f;
        Vec3 wheelCenter = t.wheelAttachLocal[side];
        Vec3 strutPivot = {wheelCenter.x, -0.20f, wheelCenter.z};
        HingedPart& strut = (side == 0) ? m.leftGearStrut : m.rightGearStrut;
        HingedPart& door  = (side == 0) ? m.leftGearDoor  : m.rightGearDoor;
        HingedPart& wheel = (side == 0) ? m.leftWheel     : m.rightWheel;

        // Oleo main strut + hydraulic side brace + torque scissor links + brake housing
        geom::AppendCylinder(strut.mesh, strutPivot, wheelCenter + Vec3{-signX * 0.08f, 0.0f, 0.0f}, 0.065f, 0.052f, 10, strutSteel, strutPbr);
        geom::AppendCylinder(strut.mesh, strutPivot + Vec3{-signX * 0.42f, 0.05f, 0.06f}, wheelCenter + Vec3{-signX * 0.06f, 0.45f, 0.0f}, 0.032f, 0.028f, 8, strutSteel, strutPbr);
        // Scissor torque links
        geom::AppendBox(strut.mesh, wheelCenter + Vec3{-signX * 0.08f, 0.26f, 0.09f}, {0.025f, 0.11f, 0.04f}, strutSteel, strutPbr, Quat::FromAxisAngle({1,0,0}, 0.45f));
        geom::AppendBox(strut.mesh, wheelCenter + Vec3{-signX * 0.08f, 0.14f, 0.09f}, {0.025f, 0.11f, 0.04f}, strutSteel, strutPbr, Quat::FromAxisAngle({1,0,0}, -0.45f));
        FinalizeHingedPart(strut, strutPivot, {0.0f, 0.0f, 1.0f}); // Folds inward around Z!

        // Outer gear well door hinged near wing outer well edge
        Vec3 doorPivot = strutPivot + Vec3{signX * 0.10f, -0.02f, 0.0f};
        geom::AppendBox(door.mesh, doorPivot + Vec3{signX * 0.03f, -0.52f, 0.0f}, {0.018f, 0.50f, 0.28f}, doorColor, {0.65f, 0.36f, 0.0f, 1.0f});
        FinalizeHingedPart(door, doorPivot, {0.0f, 0.0f, 1.0f});

        // Main tire + silver wheel hub + brake disc (rotates around local X axle!)
        float r = t.wheelRadius[side];
        geom::AppendCylinder(wheel.mesh, wheelCenter + Vec3{-0.11f, 0.0f, 0.0f}, wheelCenter + Vec3{0.11f, 0.0f, 0.0f}, r, r, 18, tireRubber, tirePbr);
        geom::AppendCylinder(wheel.mesh, wheelCenter + Vec3{-0.12f, 0.0f, 0.0f}, wheelCenter + Vec3{0.12f, 0.0f, 0.0f}, r * 0.52f, r * 0.52f, 14, strutSteel, strutPbr);
        // Spoke bar so wheel rotation on runway is visually unmistakable!
        geom::AppendBox(wheel.mesh, wheelCenter, {0.128f, r * 0.44f, 0.04f}, {0.22f, 0.24f, 0.26f, 1.0f}, strutPbr);
        FinalizeHingedPart(wheel, wheelCenter, {1.0f, 0.0f, 0.0f});
    }

    // Tailwheel strut & rotating tire
    Vec3 twCenter = t.wheelAttachLocal[2];
    Vec3 twPivot = {0.0f, -0.25f, twCenter.z - 0.12f};
    geom::AppendCylinder(m.tailGearStrut.mesh, twPivot, twCenter, 0.038f, 0.030f, 8, strutSteel, strutPbr);
    FinalizeHingedPart(m.tailGearStrut, twPivot, {1.0f, 0.0f, 0.0f});

    float tr = t.wheelRadius[2];
    geom::AppendCylinder(m.tailWheel.mesh, twCenter + Vec3{-0.055f, 0.0f, 0.0f}, twCenter + Vec3{0.055f, 0.0f, 0.0f}, tr, tr, 12, tireRubber, tirePbr);
    geom::AppendCylinder(m.tailWheel.mesh, twCenter + Vec3{-0.060f, 0.0f, 0.0f}, twCenter + Vec3{0.060f, 0.0f, 0.0f}, tr * 0.45f, tr * 0.45f, 10, strutSteel, strutPbr);
    FinalizeHingedPart(m.tailWheel, twCenter, {1.0f, 0.0f, 0.0f});
}

} // namespace

void GenerateAircraftModel(
    AircraftType type,
    ArticulatedAircraftModel& m,
    MeshData& outDetachedWing,
    MeshData& outDetachedTail) {
    m = ArticulatedAircraftModel{};
    m.type = type;
    outDetachedWing.Clear();
    outDetachedTail.Clear();

    const AircraftTuning& t = GetAircraftTuning(type);

    if (type == AircraftType::KestrelK1) {
        // =====================================================================
        // 1. KESTREL K-1 — 9.2 m long, 11.4 m span, brushed silver, navy spine/tips,
        //    yellow nose & spinner, red tail band, white "07", compass star emblem
        // =====================================================================
        const Vec2 fusUvMin{0.01f, 0.005f};
        const Vec2 fusUvMax{0.49f, 0.245f};
        const Vec2 wingUvMin{0.01f, 0.255f};
        const Vec2 wingUvMax{0.49f, 0.495f};
        const Vec4 atlasWhite{1.0f, 1.0f, 1.0f, 1.0f};
        const Vec4 kPbrAtlas{0.85f, 0.26f, 1.0f, 1.0f};

        // Shaped multi-station fuselage from z=-3.05 (cowling face) to z=+5.42 (tail cone) + 0.75m spinner = 9.22 m!
        static constexpr geom::LoftSection kSections[] = {
            {-3.05f,  0.00f, 0.46f, 0.46f, 0.46f, 1.00f}, // Cowling intake ring
            {-2.60f,  0.01f, 0.58f, 0.58f, 0.58f, 0.98f}, // Engine cowling barrel
            {-1.65f,  0.02f, 0.63f, 0.64f, 0.64f, 0.92f}, // Firewall / exhaust bay
            {-0.55f,  0.04f, 0.64f, 0.68f, 0.65f, 0.88f}, // Forward cockpit bulkhead
            { 0.45f,  0.05f, 0.61f, 0.62f, 0.64f, 0.88f}, // Mid cockpit / chin radiator
            { 1.65f,  0.07f, 0.52f, 0.64f, 0.56f, 0.92f}, // Rear turtledeck spine
            { 3.05f,  0.09f, 0.37f, 0.48f, 0.40f, 0.96f}, // Red tail band station
            { 4.35f,  0.11f, 0.22f, 0.33f, 0.25f, 1.00f}, // Fin root
            { 5.42f,  0.13f, 0.06f, 0.14f, 0.09f, 1.00f}  // Tail cone tip
        };
        geom::AppendLoftedFuselage(
            m.fuselageCore, kSections, static_cast<int>(sizeof(kSections) / sizeof(kSections[0])),
            24, atlasWhite, kPbrAtlas, fusUvMin, fusUvMax);

        // Dark recessed cowling cooling air intake & chin oil cooler / belly radiator scoop
        geom::AppendCylinder(m.fuselageCore, {0.0f, 0.0f, -3.07f}, {0.0f, 0.0f, -2.95f}, 0.36f, 0.36f, 18,
                             {0.05f, 0.05f, 0.06f, 1.0f}, {0.2f, 0.85f, 0.0f, 0.3f});
        geom::AppendBox(m.fuselageCore, {0.0f, -0.58f, -2.15f}, {0.24f, 0.13f, 0.46f}, {0.72f, 0.74f, 0.77f, 1.0f}, {0.85f, 0.28f, 0.0f, 1.0f});
        geom::AppendBox(m.fuselageCore, {0.0f, -0.59f, -2.62f}, {0.19f, 0.09f, 0.03f}, {0.04f, 0.04f, 0.05f, 1.0f}, {0.1f, 0.9f, 0.0f, 0.2f});
        // Belly ventral radiator housing (Mustang-inspired aerodynamic scoop)
        geom::AppendBox(m.fuselageCore, {0.0f, -0.60f, 0.65f}, {0.30f, 0.17f, 0.78f}, {0.70f, 0.72f, 0.75f, 1.0f}, {0.85f, 0.28f, 0.0f, 1.0f});
        geom::AppendBox(m.fuselageCore, {0.0f, -0.61f, -0.14f}, {0.25f, 0.12f, 0.03f}, {0.04f, 0.04f, 0.05f, 1.0f}, {0.1f, 0.9f, 0.0f, 0.2f});

        // Six bronze-steel exhaust stacks per side
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            for (int e = 0; e < 6; ++e) {
                float ez = -2.38f + 0.15f * static_cast<float>(e);
                geom::AppendCylinder(
                    m.fuselageCore,
                    {sx * 0.56f, 0.04f, ez},
                    {sx * 0.68f, 0.02f, ez + 0.08f},
                    0.042f, 0.036f, 8,
                    {0.22f, 0.16f, 0.13f, 1.0f}, {0.72f, 0.52f, 0.0f, 0.8f});
            }
        }

        // Wing root fillets + dark recessed wheel wells under inner fuselage/wing root
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            geom::AppendAirfoilWing(
                m.fuselageCore,
                {sx * 0.48f, -0.20f, -1.18f}, 2.55f, 0.15f,
                {sx * 1.15f, -0.22f, -1.04f}, 2.35f, 0.14f,
                0.024f, false, 3, 16,
                atlasWhite, atlasWhite, kPbrAtlas,
                wingUvMin, {Lerp(wingUvMin.x, wingUvMax.x, 0.18f), wingUvMax.y});

            // Dark recessed wheel well bay on underside
            geom::AppendBox(m.fuselageCore, {sx * 1.25f, -0.27f, -0.58f}, {0.48f, 0.04f, 0.44f},
                            {0.05f, 0.055f, 0.06f, 1.0f}, {0.2f, 0.85f, 0.0f, 0.25f});
        }

        // Cockpit interior & pilot + dorsal radio mast + antenna wire + tail white nav light
        BuildCockpitInteriorAndPilot(m.fuselageCore, {0.0f, 0.42f, -0.05f}, 1.0f);
        geom::AppendBox(m.fuselageCore, {0.0f, 0.96f, 1.35f}, {0.022f, 0.30f, 0.055f}, {0.04f, 0.07f, 0.16f, 1.0f}, {0.3f, 0.4f, 0.0f, 1.0f},
                        Quat::FromAxisAngle({1,0,0}, -0.18f));
        // Thin taut antenna wire from mast tip to vertical fin tip
        geom::AppendCylinder(m.fuselageCore, {0.0f, 1.24f, 1.40f}, {0.0f, 1.82f, 4.95f}, 0.006f, 0.006f, 5,
                             {0.18f, 0.18f, 0.20f, 1.0f}, {0.8f, 0.3f, 0.0f, 1.0f}, false, false);
        // White tail navigation light
        geom::AppendBox(m.fuselageCore, {0.0f, 0.16f, 5.44f}, {0.025f, 0.025f, 0.03f}, {1.6f, 1.6f, 1.5f, 1.0f}, {0.0f, 0.2f, 0.0f, 1.0f});
        m.fuselageCore.FinalizeBoundsAndTangents();

        // Curved Bubble Canopy Glass + Metal Frames
        static constexpr geom::LoftSection kCanopySecs[] = {
            {-0.82f, 0.62f, 0.28f, 0.10f, 0.02f, 0.95f},
            {-0.38f, 0.66f, 0.38f, 0.42f, 0.05f, 0.92f},
            { 0.18f, 0.66f, 0.37f, 0.44f, 0.05f, 0.95f},
            { 0.78f, 0.65f, 0.28f, 0.28f, 0.04f, 0.98f},
            { 1.22f, 0.63f, 0.14f, 0.08f, 0.02f, 1.00f}
        };
        geom::AppendLoftedFuselage(
            m.canopyGlass, kCanopySecs, 5, 16,
            {0.68f, 0.82f, 0.92f, 0.28f}, {0.05f, 0.06f, 0.0f, 1.0f},
            {0.0f, 0.0f}, {1.0f, 1.0f}, false, false);
        // Metal windscreen & sliding canopy arch frames (opaque-looking alpha=0.96 inside canopy mesh)
        geom::AppendBox(m.canopyGlass, {0.0f, 0.84f, -0.58f}, {0.36f, 0.20f, 0.025f}, {0.04f, 0.07f, 0.16f, 0.96f}, {0.3f, 0.35f, 0.0f, 1.0f},
                        Quat::FromAxisAngle({1,0,0}, 0.65f));
        geom::AppendBox(m.canopyGlass, {0.0f, 0.86f, -0.24f}, {0.39f, 0.23f, 0.022f}, {0.65f, 0.68f, 0.72f, 0.96f}, {0.85f, 0.28f, 0.0f, 1.0f});
        m.canopyGlass.FinalizeBoundsAndTangents();

        // Low Tapered Wings (11.4 m total span => tip at x = +/- 5.70 m, 5.5 deg dihedral, rounded tips!)
        for (int side = 0; side < 2; ++side) {
            float sx = (side == 0) ? -1.0f : 1.0f;
            MeshData& wing = (side == 0) ? m.leftWingIntact : m.rightWingIntact;
            MeshData& stump = (side == 0) ? m.leftWingStump : m.rightWingStump;

            // Main forward & mid wing box (leaving trailing-edge bays for hinged flap & aileron!)
            geom::AppendAirfoilWing(
                wing,
                {sx * 1.10f, -0.22f, -1.04f}, 1.82f, 0.145f,
                {sx * 5.45f,  0.21f, -0.52f}, 1.02f, 0.115f,
                0.024f, /*roundedTip=*/true, 10, 20,
                atlasWhite, atlasWhite, kPbrAtlas,
                {Lerp(wingUvMin.x, wingUvMax.x, 0.16f), wingUvMin.y},
                {wingUvMax.x, Lerp(wingUvMin.y, wingUvMax.y, 0.78f)});

            // Two wing-mounted gun barrels + dark muzzle openings + underside shell ejection chutes!
            const float gunX[2] = {2.05f, 2.55f};
            for (int g = 0; g < 2; ++g) {
                float gy = Lerp(-0.22f, 0.21f, (gunX[g] - 1.10f) / 4.35f) + 0.02f;
                float gz = Lerp(-1.04f, -0.52f, (gunX[g] - 1.10f) / 4.35f);
                geom::AppendCylinder(wing, {sx * gunX[g], gy, gz + 0.15f}, {sx * gunX[g], gy, gz - 0.24f},
                                     0.032f, 0.026f, 8, {0.14f, 0.15f, 0.17f, 1.0f}, {0.75f, 0.35f, 0.0f, 1.0f});
                // Underside ejection port
                geom::AppendBox(wing, {sx * gunX[g], gy - 0.10f, gz + 0.65f}, {0.03f, 0.015f, 0.08f},
                                {0.03f, 0.03f, 0.03f, 1.0f}, {0.1f, 0.9f, 0.0f, 0.2f});
            }

            // Pitot tube on left outer wing & colored wingtip navigation light (Red port / Green starboard)
            if (side == 0) {
                geom::AppendCylinder(wing, {-4.45f, 0.08f, -0.62f}, {-4.45f, 0.08f, -1.12f}, 0.015f, 0.009f, 6,
                                     {0.72f, 0.75f, 0.78f, 1.0f}, {0.9f, 0.25f, 0.0f, 1.0f});
            }
            Vec4 navCol = (side == 0) ? Vec4{1.8f, 0.12f, 0.08f, 1.0f} : Vec4{0.10f, 1.8f, 0.22f, 1.0f};
            geom::AppendBox(wing, {sx * 5.66f, 0.23f, -0.18f}, {0.045f, 0.032f, 0.065f}, navCol, {0.0f, 0.2f, 0.0f, 1.0f});
            wing.FinalizeBoundsAndTangents();

            // Hinged Flap (inner trailing edge x = 1.15 .. 3.15, leaving visible hinge gap!)
            HingedPart& flap = (side == 0) ? m.leftFlap : m.rightFlap;
            Vec3 flapInLead{sx * 1.16f, -0.21f, 0.80f};
            Vec3 flapOutLead{sx * 3.12f, -0.02f, 0.62f};
            geom::AppendAirfoilWing(
                flap.mesh,
                flapInLead, 0.54f, 0.11f,
                flapOutLead, 0.44f, 0.10f,
                0.015f, false, 4, 12,
                atlasWhite, atlasWhite, kPbrAtlas,
                {Lerp(wingUvMin.x, wingUvMax.x, 0.18f), Lerp(wingUvMin.y, wingUvMax.y, 0.78f)},
                {Lerp(wingUvMin.x, wingUvMax.x, 0.54f), wingUvMax.y});
            Vec3 flapPivot = (flapInLead + flapOutLead) * 0.5f;
            Vec3 flapAxis = (side == 0) ? (flapInLead - flapOutLead) : (flapOutLead - flapInLead);
            FinalizeHingedPart(flap, flapPivot, flapAxis);

            // Hinged Aileron (outer trailing edge x = 3.20 .. 5.25)
            HingedPart& ail = (side == 0) ? m.leftAileron : m.rightAileron;
            Vec3 ailInLead{sx * 3.20f, -0.01f, 0.61f};
            Vec3 ailOutLead{sx * 5.22f, 0.19f, 0.42f};
            geom::AppendAirfoilWing(
                ail.mesh,
                ailInLead, 0.42f, 0.10f,
                ailOutLead, 0.28f, 0.09f,
                0.010f, false, 4, 12,
                atlasWhite, atlasWhite, kPbrAtlas,
                {Lerp(wingUvMin.x, wingUvMax.x, 0.55f), Lerp(wingUvMin.y, wingUvMax.y, 0.78f)},
                {Lerp(wingUvMin.x, wingUvMax.x, 0.94f), wingUvMax.y});
            Vec3 ailPivot = (ailInLead + ailOutLead) * 0.5f;
            Vec3 ailAxis = (side == 0) ? (ailInLead - ailOutLead) : (ailOutLead - ailInLead);
            FinalizeHingedPart(ail, ailPivot, ailAxis);

            // Damaged Wing Stump (break at x = 2.05 m exposing main spar, broken ribs, torn skin & dark interior!)
            BuildDamagedWingStump(
                stump, sx, 1.10f, 2.05f, 2.30f, 1.98f, -0.22f, -0.13f, -1.04f, -0.92f,
                atlasWhite, atlasWhite, kPbrAtlas, wingUvMin, wingUvMax);
            stump.FinalizeBoundsAndTangents();
        }

        // Detached Wing Debris Mesh matching exact break plane x = 2.05..5.70!
        geom::AppendAirfoilWing(
            outDetachedWing,
            {-0.55f, -0.06f, -0.82f}, 1.98f, 0.13f,
            { 2.95f,  0.24f, -0.45f}, 1.02f, 0.11f,
            0.024f, true, 7, 16,
            atlasWhite, atlasWhite, kPbrAtlas,
            {Lerp(wingUvMin.x, wingUvMax.x, 0.35f), wingUvMin.y}, wingUvMax);
        geom::AppendBox(outDetachedWing, {-0.68f, -0.05f, -0.25f}, {0.18f, 0.06f, 0.05f}, {0.48f, 0.50f, 0.53f, 1.0f}, {0.7f, 0.5f, 0.0f, 1.0f});
        outDetachedWing.FinalizeBoundsAndTangents();

        // Tail Surfaces: Horizontal Stabilizer + Vertical Fin + Hinged Elevator & Rudder
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            geom::AppendAirfoilWing(
                m.tailIntact,
                {sx * 0.14f, 0.20f, 4.18f}, 0.86f, 0.11f,
                {sx * 1.88f, 0.22f, 4.48f}, 0.52f, 0.09f,
                0.0f, true, 5, 14,
                atlasWhite, atlasWhite, kPbrAtlas,
                {0.10f, 0.28f}, {0.42f, 0.42f});

            // Hinged Elevator half
            geom::AppendAirfoilWing(
                m.elevator.mesh,
                {sx * 0.18f, 0.20f, 5.06f}, 0.36f, 0.09f,
                {sx * 1.76f, 0.22f, 5.02f}, 0.24f, 0.08f,
                0.0f, false, 4, 10,
                atlasWhite, atlasWhite, kPbrAtlas,
                {0.12f, 0.42f}, {0.40f, 0.48f});
        }
        FinalizeHingedPart(m.elevator, {0.0f, 0.21f, 5.04f}, {1.0f, 0.0f, 0.0f});

        // Vertical Fin (built by rotating an airfoil 90 deg into vertical Y-Z plane!)
        {
            MeshData finLocal;
            geom::AppendAirfoilWing(
                finLocal,
                {0.15f, 0.0f, 3.85f}, 1.25f, 0.11f,
                {1.86f, 0.0f, 4.52f}, 0.62f, 0.09f,
                0.0f, true, 6, 14,
                atlasWhite, atlasWhite, kPbrAtlas,
                {0.05f, 0.28f}, {0.46f, 0.42f});
            AppendMeshTransformed(m.tailIntact, finLocal, {0.0f, 0.15f, 0.0f}, Quat::FromAxisAngle({0, 0, 1}, kHalfPi));
        }
        m.tailIntact.FinalizeBoundsAndTangents();
        outDetachedTail = m.tailIntact;

        // Damaged tail stump
        geom::AppendBox(m.tailStump, {0.0f, 0.25f, 4.25f}, {0.22f, 0.26f, 0.25f}, {0.05f, 0.05f, 0.06f, 1.0f}, {0.2f, 0.85f, 0.0f, 0.2f});
        geom::AppendBox(m.tailStump, {0.0f, 0.36f, 4.45f}, {0.03f, 0.28f, 0.18f}, {0.48f, 0.50f, 0.53f, 1.0f}, {0.8f, 0.4f, 0.0f, 1.0f});
        m.tailStump.FinalizeBoundsAndTangents();

        // Hinged Rudder
        {
            MeshData rudLocal;
            geom::AppendAirfoilWing(
                rudLocal,
                {0.18f, 0.0f, 5.12f}, 0.44f, 0.09f,
                {1.75f, 0.0f, 5.15f}, 0.30f, 0.08f,
                0.0f, false, 5, 10,
                atlasWhite, atlasWhite, kPbrAtlas,
                {0.12f, 0.42f}, {0.42f, 0.48f});
            AppendMeshTransformed(m.rudder.mesh, rudLocal, {0.0f, 0.15f, 0.0f}, Quat::FromAxisAngle({0, 0, 1}, kHalfPi));
        }
        FinalizeHingedPart(m.rudder, {0.0f, 0.95f, 5.13f}, {0.0f, 1.0f, 0.0f});

        // Landing gear, doors & wheels
        BuildLandingGearMeshes(m, t);

        // Nose-mounted 3-blade propeller (yellow spinner + yellow blade tips!)
        m.numProps = 1;
        m.propHubLocal[0] = {0.0f, 0.0f, -3.05f};
        BuildPropellerMeshes(m.propSpinner, m.propBladesLowRpm, m.propBlurDiskHighRpm,
                             1.58f, {0.94f, 0.69f, 0.05f, 1.0f}, {0.95f, 0.72f, 0.06f, 1.0f});

        // Underwing Rocket Rail & Removable Rocket Mesh
        geom::AppendBox(m.rocketRail, {0.0f, 0.07f, 0.0f}, {0.025f, 0.045f, 0.52f}, {0.45f, 0.48f, 0.52f, 1.0f}, {0.8f, 0.35f, 0.0f, 1.0f});
        m.rocketRail.FinalizeBoundsAndTangents();

        geom::AppendCylinder(m.rocketBody, {0.0f, 0.0f, 0.58f}, {0.0f, 0.0f, -0.45f}, 0.048f, 0.048f, 10,
                             {0.20f, 0.24f, 0.18f, 1.0f}, {0.35f, 0.48f, 0.0f, 1.0f});
        geom::AppendCylinder(m.rocketBody, {0.0f, 0.0f, -0.45f}, {0.0f, 0.0f, -0.76f}, 0.054f, 0.008f, 10,
                             {0.78f, 0.55f, 0.08f, 1.0f}, {0.25f, 0.38f, 0.0f, 1.0f});
        for (int f = 0; f < 4; ++f) {
            Quat rq = Quat::FromAxisAngle({0, 0, 1}, f * kHalfPi);
            geom::AppendBox(m.rocketBody, {0.0f, 0.0f, 0.48f}, {0.13f, 0.008f, 0.10f},
                            {0.55f, 0.58f, 0.60f, 1.0f}, {0.8f, 0.3f, 0.0f, 1.0f}, rq);
        }
        m.rocketBody.FinalizeBoundsAndTangents();
    }
    else if (type == AircraftType::ViperV3) {
        // =====================================================================
        // 2. VIPER V-3 — 8.8 m long, 10.6 m span, clipped wingtips, angular framed canopy,
        //    tall fin, dark olive upper, pale gray underside, orange nose, 2 white tail stripes
        // =====================================================================
        const Vec2 fusUvMin{0.51f, 0.005f};
        const Vec2 fusUvMax{0.99f, 0.245f};
        const Vec2 wingUvMin{0.51f, 0.255f};
        const Vec2 wingUvMax{0.99f, 0.495f};
        const Vec4 atlasWhite{1.0f, 1.0f, 1.0f, 1.0f};
        const Vec4 paleBelly{0.56f, 0.60f, 0.62f, 1.0f};
        const Vec4 vPbr{0.08f, 0.54f, 1.0f, 1.0f};

        static constexpr geom::LoftSection kSections[] = {
            {-2.95f,  0.00f, 0.40f, 0.40f, 0.40f, 1.00f},
            {-2.45f,  0.01f, 0.52f, 0.54f, 0.53f, 0.92f},
            {-1.45f,  0.03f, 0.58f, 0.62f, 0.58f, 0.84f},
            {-0.35f,  0.05f, 0.58f, 0.66f, 0.58f, 0.80f},
            { 0.75f,  0.07f, 0.53f, 0.64f, 0.54f, 0.82f},
            { 2.05f,  0.09f, 0.42f, 0.56f, 0.44f, 0.88f},
            { 3.45f,  0.11f, 0.26f, 0.40f, 0.28f, 0.94f},
            { 5.15f,  0.12f, 0.05f, 0.14f, 0.08f, 1.00f}
        };
        geom::AppendLoftedFuselage(m.fuselageCore, kSections, 8, 20, atlasWhite, vPbr, fusUvMin, fusUvMax);

        // Under-nose supercharger intake & exhaust stacks
        geom::AppendBox(m.fuselageCore, {0.0f, -0.52f, -1.95f}, {0.18f, 0.11f, 0.55f}, paleBelly, {0.08f, 0.55f, 0.0f, 1.0f});
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            for (int e = 0; e < 5; ++e) {
                geom::AppendCylinder(m.fuselageCore, {sx * 0.50f, -0.04f, -2.25f + 0.16f * e}, {sx * 0.62f, -0.06f, -2.18f + 0.16f * e},
                                     0.038f, 0.032f, 6, {0.20f, 0.15f, 0.12f, 1.0f}, {0.7f, 0.55f, 0.0f, 1.0f});
            }
            geom::AppendAirfoilWing(m.fuselageCore,
                {sx * 0.45f, -0.18f, -1.05f}, 2.25f, 0.14f,
                {sx * 1.05f, -0.20f, -0.95f}, 2.10f, 0.135f,
                0.020f, false, 2, 14, atlasWhite, paleBelly, vPbr, wingUvMin, {0.58f, 0.495f});
        }
        BuildCockpitInteriorAndPilot(m.fuselageCore, {0.0f, 0.40f, -0.05f}, 0.94f);
        geom::AppendBox(m.fuselageCore, {0.0f, 0.95f, 1.15f}, {0.02f, 0.28f, 0.05f}, {0.12f, 0.15f, 0.09f, 1.0f}, {0.1f, 0.55f, 0.0f, 1.0f});
        geom::AppendCylinder(m.fuselageCore, {0.0f, 1.21f, 1.18f}, {0.0f, 2.02f, 4.78f}, 0.006f, 0.006f, 5, {0.16f, 0.16f, 0.18f, 1.0f}, {0.7f, 0.4f, 0.0f, 1.0f}, false, false);
        m.fuselageCore.FinalizeBoundsAndTangents();

        // Angular Framed Greenhouse Canopy (distinct silhouette from Kestrel's bubble canopy!)
        static constexpr geom::LoftSection kAngularCanopy[] = {
            {-0.75f, 0.60f, 0.26f, 0.08f, 0.02f, 0.62f},
            {-0.32f, 0.64f, 0.34f, 0.39f, 0.04f, 0.58f},
            { 0.35f, 0.65f, 0.33f, 0.39f, 0.04f, 0.58f},
            { 1.02f, 0.64f, 0.24f, 0.16f, 0.02f, 0.65f}
        };
        geom::AppendLoftedFuselage(m.canopyGlass, kAngularCanopy, 4, 10,
                                   {0.66f, 0.78f, 0.84f, 0.30f}, {0.05f, 0.08f, 0.0f, 1.0f}, {0,0}, {1,1}, false, false);
        // Heavy dark-olive greenhouse canopy frames
        for (float fz : {-0.32f, 0.02f, 0.36f, 0.70f}) {
            geom::AppendBox(m.canopyGlass, {0.0f, 0.85f, fz}, {0.35f, 0.20f, 0.022f}, {0.12f, 0.15f, 0.09f, 0.96f}, {0.1f, 0.55f, 0.0f, 1.0f});
        }
        geom::AppendBox(m.canopyGlass, {0.0f, 1.03f, 0.18f}, {0.024f, 0.022f, 0.54f}, {0.12f, 0.15f, 0.09f, 0.96f}, {0.1f, 0.55f, 0.0f, 1.0f});
        m.canopyGlass.FinalizeBoundsAndTangents();

        // Clipped-Tip Wings (10.6 m span => exact clipped tip at x = +/- 5.30 m!)
        for (int side = 0; side < 2; ++side) {
            float sx = (side == 0) ? -1.0f : 1.0f;
            MeshData& wing = (side == 0) ? m.leftWingIntact : m.rightWingIntact;
            MeshData& stump = (side == 0) ? m.leftWingStump : m.rightWingStump;

            geom::AppendAirfoilWing(
                wing,
                {sx * 1.02f, -0.20f, -0.95f}, 1.65f, 0.135f,
                {sx * 5.30f,  0.19f, -0.45f}, 0.98f, 0.105f,
                0.020f, /*roundedTip=*/false, 9, 18,
                atlasWhite, paleBelly, vPbr,
                {0.58f, wingUvMin.y}, {wingUvMax.x, Lerp(wingUvMin.y, wingUvMax.y, 0.78f)});

            // Single wing gun barrel per side
            geom::AppendCylinder(wing, {sx * 1.95f, -0.10f, -0.75f}, {sx * 1.95f, -0.10f, -1.12f},
                                 0.032f, 0.026f, 8, {0.12f, 0.12f, 0.14f, 1.0f}, {0.7f, 0.35f, 0.0f, 1.0f});
            wing.FinalizeBoundsAndTangents();

            HingedPart& flap = (side == 0) ? m.leftFlap : m.rightFlap;
            Vec3 fIn{sx * 1.06f, -0.19f, 0.72f}, fOut{sx * 2.95f, -0.02f, 0.56f};
            geom::AppendAirfoilWing(flap.mesh, fIn, 0.46f, 0.10f, fOut, 0.38f, 0.09f, 0.01f, false, 3, 10,
                                    atlasWhite, paleBelly, vPbr, {0.58f, 0.44f}, {0.75f, 0.495f});
            FinalizeHingedPart(flap, (fIn + fOut) * 0.5f, (side == 0) ? (fIn - fOut) : (fOut - fIn));

            HingedPart& ail = (side == 0) ? m.leftAileron : m.rightAileron;
            Vec3 aIn{sx * 3.02f, -0.01f, 0.55f}, aOut{sx * 5.26f, 0.19f, 0.52f};
            geom::AppendAirfoilWing(ail.mesh, aIn, 0.38f, 0.09f, aOut, 0.28f, 0.08f, 0.01f, false, 3, 10,
                                    atlasWhite, paleBelly, vPbr, {0.76f, 0.44f}, {0.98f, 0.495f});
            FinalizeHingedPart(ail, (aIn + aOut) * 0.5f, (side == 0) ? (aIn - aOut) : (aOut - aIn));

            BuildDamagedWingStump(stump, sx, 1.02f, 1.95f, 2.08f, 1.78f, -0.20f, -0.11f, -0.95f, -0.84f,
                                  atlasWhite, paleBelly, vPbr, wingUvMin, wingUvMax);
            stump.FinalizeBoundsAndTangents();
        }

        geom::AppendAirfoilWing(outDetachedWing, {-0.50f, -0.05f, -0.75f}, 1.78f, 0.12f, {2.85f, 0.22f, -0.38f}, 0.98f, 0.10f,
                                0.020f, false, 6, 14, atlasWhite, paleBelly, vPbr, {0.66f, wingUvMin.y}, wingUvMax);
        outDetachedWing.FinalizeBoundsAndTangents();

        // Tall Angular Vertical Fin + Clipped Horizontal Stabilizers (shows 2 diagonal white tail stripes!)
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            geom::AppendAirfoilWing(m.tailIntact,
                {sx * 0.12f, 0.22f, 3.98f}, 0.80f, 0.10f,
                {sx * 1.68f, 0.22f, 4.22f}, 0.52f, 0.09f,
                0.0f, false, 4, 12, atlasWhite, paleBelly, vPbr, {0.60f, 0.28f}, {0.86f, 0.42f});
            geom::AppendAirfoilWing(m.elevator.mesh,
                {sx * 0.16f, 0.22f, 4.80f}, 0.34f, 0.08f,
                {sx * 1.66f, 0.22f, 4.76f}, 0.24f, 0.07f,
                0.0f, false, 3, 10, atlasWhite, paleBelly, vPbr, {0.60f, 0.42f}, {0.86f, 0.48f});
        }
        FinalizeHingedPart(m.elevator, {0.0f, 0.22f, 4.78f}, {1.0f, 0.0f, 0.0f});

        {
            // Tall angular fin mapped onto Viper tail stripe UV [0.85..0.98, 0.02..0.22]!
            MeshData finLocal;
            geom::AppendAirfoilWing(finLocal,
                {0.15f, 0.0f, 3.65f}, 1.22f, 0.10f,
                {2.08f, 0.0f, 4.35f}, 0.56f, 0.08f,
                0.0f, false, 5, 12, atlasWhite, atlasWhite, vPbr, {0.85f, 0.02f}, {0.98f, 0.22f});
            AppendMeshTransformed(m.tailIntact, finLocal, {0.0f, 0.14f, 0.0f}, Quat::FromAxisAngle({0,0,1}, kHalfPi));
        }
        m.tailIntact.FinalizeBoundsAndTangents();
        outDetachedTail = m.tailIntact;

        geom::AppendBox(m.tailStump, {0.0f, 0.24f, 3.95f}, {0.20f, 0.24f, 0.22f}, {0.05f, 0.05f, 0.06f, 1.0f}, {0.2f, 0.85f, 0.0f, 0.2f});
        m.tailStump.FinalizeBoundsAndTangents();

        {
            MeshData rudLocal;
            geom::AppendAirfoilWing(rudLocal,
                {0.18f, 0.0f, 4.89f}, 0.42f, 0.08f,
                {2.05f, 0.0f, 4.93f}, 0.28f, 0.07f,
                0.0f, false, 4, 10, atlasWhite, atlasWhite, vPbr, {0.91f, 0.04f}, {0.99f, 0.22f});
            AppendMeshTransformed(m.rudder.mesh, rudLocal, {0.0f, 0.14f, 0.0f}, Quat::FromAxisAngle({0,0,1}, kHalfPi));
        }
        FinalizeHingedPart(m.rudder, {0.0f, 1.10f, 4.91f}, {0.0f, 1.0f, 0.0f});

        BuildLandingGearMeshes(m, t);
        m.numProps = 1;
        m.propHubLocal[0] = {0.0f, 0.0f, -2.95f};
        BuildPropellerMeshes(m.propSpinner, m.propBladesLowRpm, m.propBlurDiskHighRpm,
                             1.48f, {0.88f, 0.31f, 0.04f, 1.0f}, {0.90f, 0.34f, 0.05f, 1.0f});
    }
    else {
        // =====================================================================
        // 3. MANTA M-2 — 13.8 m long, 18.6 m span, two wing-mounted engines,
        //    broad wings, glazed nose, twin fins (white chevrons), blue-gray camo, orange engine rings
        // =====================================================================
        const Vec2 fusUvMin{0.01f, 0.505f};
        const Vec2 fusUvMax{0.49f, 0.745f};
        const Vec2 wingUvMin{0.01f, 0.755f};
        const Vec2 wingUvMax{0.49f, 0.995f};
        const Vec4 atlasWhite{1.0f, 1.0f, 1.0f, 1.0f};
        const Vec4 lightBelly{0.62f, 0.66f, 0.69f, 1.0f};
        const Vec4 mPbr{0.10f, 0.48f, 1.0f, 1.0f};

        // Main fuselage from z=-5.15 (behind glazed bombardier nose) to z=+7.55 (13.8m total with glazed nose cone!)
        static constexpr geom::LoftSection kSections[] = {
            {-5.15f, -0.05f, 0.64f, 0.60f, 0.60f, 0.88f},
            {-3.85f,  0.00f, 0.86f, 0.88f, 0.82f, 0.80f},
            {-1.85f,  0.04f, 0.92f, 0.98f, 0.88f, 0.76f},
            { 0.65f,  0.05f, 0.90f, 0.95f, 0.86f, 0.78f},
            { 3.25f,  0.10f, 0.72f, 0.78f, 0.66f, 0.84f},
            { 5.65f,  0.18f, 0.46f, 0.54f, 0.42f, 0.90f},
            { 7.55f,  0.24f, 0.14f, 0.22f, 0.16f, 0.98f}
        };
        geom::AppendLoftedFuselage(m.fuselageCore, kSections, 7, 22, atlasWhite, mPbr, fusUvMin, {0.42f, fusUvMax.y});

        // Inner wing stubs + Two Wing-Mounted Radial Engine Nacelles at x = +/- 2.85 m with ORANGE ENGINE RINGS!
        Vec4 orangeRing{0.88f, 0.31f, 0.035f, 1.0f};
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            geom::AppendAirfoilWing(m.fuselageCore,
                {sx * 0.78f, 0.12f, -1.75f}, 3.45f, 0.15f,
                {sx * 3.35f, 0.16f, -1.55f}, 3.15f, 0.145f,
                0.025f, false, 4, 18, atlasWhite, lightBelly, mPbr,
                wingUvMin, {0.22f, wingUvMax.y});

            // Engine nacelle barrel + bright orange forward cowling ring + dark radial cylinder face
            float nx = sx * 2.85f;
            geom::AppendCylinder(m.fuselageCore, {nx, -0.06f, -2.75f}, {nx, -0.02f, 0.85f}, 0.68f, 0.42f, 18,
                                 {0.25f, 0.32f, 0.39f, 1.0f}, {0.12f, 0.46f, 0.0f, 1.0f});
            // Bright orange cowling ring!
            geom::AppendCylinder(m.fuselageCore, {nx, -0.06f, -3.15f}, {nx, -0.06f, -2.68f}, 0.64f, 0.69f, 18,
                                 orangeRing, {0.10f, 0.32f, 0.0f, 1.0f});
            // Dark radial crankcase & cooling fins inside cowling
            geom::AppendCylinder(m.fuselageCore, {nx, -0.06f, -3.17f}, {nx, -0.06f, -3.02f}, 0.50f, 0.50f, 16,
                                 {0.06f, 0.06f, 0.07f, 1.0f}, {0.3f, 0.8f, 0.0f, 0.3f});
        }

        BuildCockpitInteriorAndPilot(m.fuselageCore, {0.0f, 0.66f, -2.85f}, 1.05f);
        m.fuselageCore.FinalizeBoundsAndTangents();

        // Glazed Faceted Bombardier Nose Cone (z = -6.25 .. -5.10 -> 13.8 m total aircraft length!) + Pilot Canopy
        static constexpr geom::LoftSection kGlazedNose[] = {
            {-6.25f, -0.10f, 0.14f, 0.14f, 0.14f, 0.90f},
            {-5.85f, -0.08f, 0.44f, 0.42f, 0.42f, 0.85f},
            {-5.12f, -0.05f, 0.65f, 0.61f, 0.61f, 0.86f}
        };
        geom::AppendLoftedFuselage(m.canopyGlass, kGlazedNose, 3, 12,
                                   {0.66f, 0.80f, 0.88f, 0.34f}, {0.05f, 0.07f, 0.0f, 1.0f}, {0,0}, {1,1}, true, false);
        // Nose glazing metal framing ribs
        geom::AppendBox(m.canopyGlass, {0.0f, -0.08f, -5.70f}, {0.02f, 0.50f, 0.55f}, {0.22f, 0.28f, 0.34f, 0.95f}, {0.15f, 0.45f, 0.0f, 1.0f});
        geom::AppendBox(m.canopyGlass, {0.0f, -0.08f, -5.70f}, {0.52f, 0.02f, 0.55f}, {0.22f, 0.28f, 0.34f, 0.95f}, {0.15f, 0.45f, 0.0f, 1.0f});

        static constexpr geom::LoftSection kPilotCanopy[] = {
            {-3.75f, 0.84f, 0.42f, 0.08f, 0.02f, 0.70f},
            {-3.15f, 0.88f, 0.52f, 0.42f, 0.04f, 0.66f},
            {-2.15f, 0.90f, 0.50f, 0.40f, 0.04f, 0.68f},
            {-1.35f, 0.88f, 0.38f, 0.14f, 0.02f, 0.75f}
        };
        geom::AppendLoftedFuselage(m.canopyGlass, kPilotCanopy, 4, 12,
                                   {0.66f, 0.80f, 0.88f, 0.32f}, {0.05f, 0.07f, 0.0f, 1.0f}, {0,0}, {1,1}, false, false);
        geom::AppendBox(m.canopyGlass, {0.0f, 1.08f, -2.95f}, {0.53f, 0.22f, 0.025f}, {0.22f, 0.28f, 0.34f, 0.96f}, {0.15f, 0.45f, 0.0f, 1.0f});
        m.canopyGlass.FinalizeBoundsAndTangents();

        // Broad Outer Wings (18.6 m total span => tips at x = +/- 9.30 m!)
        for (int side = 0; side < 2; ++side) {
            float sx = (side == 0) ? -1.0f : 1.0f;
            MeshData& wing = (side == 0) ? m.leftWingIntact : m.rightWingIntact;
            MeshData& stump = (side == 0) ? m.leftWingStump : m.rightWingStump;

            geom::AppendAirfoilWing(
                wing,
                {sx * 3.30f, 0.16f, -1.55f}, 2.48f, 0.14f,
                {sx * 9.02f, 0.62f, -0.65f}, 1.32f, 0.11f,
                0.026f, true, 10, 18,
                atlasWhite, lightBelly, mPbr,
                {0.20f, wingUvMin.y}, {wingUvMax.x, Lerp(wingUvMin.y, wingUvMax.y, 0.78f)});
            wing.FinalizeBoundsAndTangents();

            HingedPart& flap = (side == 0) ? m.leftFlap : m.rightFlap;
            Vec3 fIn{sx * 3.36f, 0.16f, 0.95f}, fOut{sx * 6.05f, 0.38f, 0.72f};
            geom::AppendAirfoilWing(flap.mesh, fIn, 0.65f, 0.10f, fOut, 0.52f, 0.09f, 0.015f, false, 4, 10,
                                    atlasWhite, lightBelly, mPbr, {0.20f, 0.94f}, {0.34f, 0.995f});
            FinalizeHingedPart(flap, (fIn + fOut) * 0.5f, (side == 0) ? (fIn - fOut) : (fOut - fIn));

            HingedPart& ail = (side == 0) ? m.leftAileron : m.rightAileron;
            Vec3 aIn{sx * 6.15f, 0.39f, 0.71f}, aOut{sx * 8.85f, 0.61f, 0.52f};
            geom::AppendAirfoilWing(ail.mesh, aIn, 0.50f, 0.09f, aOut, 0.34f, 0.08f, 0.01f, false, 4, 10,
                                    atlasWhite, lightBelly, mPbr, {0.35f, 0.94f}, {0.48f, 0.995f});
            FinalizeHingedPart(ail, (aIn + aOut) * 0.5f, (side == 0) ? (aIn - aOut) : (aOut - aIn));

            BuildDamagedWingStump(stump, sx, 3.30f, 4.35f, 3.10f, 2.75f, 0.16f, 0.25f, -1.55f, -1.38f,
                                  atlasWhite, lightBelly, mPbr, wingUvMin, wingUvMax);
            stump.FinalizeBoundsAndTangents();
        }

        geom::AppendAirfoilWing(outDetachedWing, {-0.8f, 0.0f, -1.1f}, 2.75f, 0.13f, {4.55f, 0.42f, -0.35f}, 1.32f, 0.11f,
                                0.025f, true, 7, 14, atlasWhite, lightBelly, mPbr, {0.26f, wingUvMin.y}, wingUvMax);
        outDetachedWing.FinalizeBoundsAndTangents();

        // Wide Horizontal Stabilizer + TWIN ENDPLATE VERTICAL TAIL FINS bearing WHITE CHEVRONS!
        for (int side = -1; side <= 1; side += 2) {
            float sx = static_cast<float>(side);
            geom::AppendAirfoilWing(m.tailIntact,
                {sx * 0.16f, 0.38f, 5.85f}, 1.25f, 0.11f,
                {sx * 2.85f, 0.44f, 6.05f}, 1.05f, 0.10f,
                0.0f, false, 5, 14, atlasWhite, lightBelly, mPbr, {0.05f, 0.76f}, {0.35f, 0.92f});

            geom::AppendAirfoilWing(m.elevator.mesh,
                {sx * 0.20f, 0.38f, 7.12f}, 0.42f, 0.09f,
                {sx * 2.72f, 0.44f, 7.12f}, 0.38f, 0.08f,
                0.0f, false, 4, 10, atlasWhite, lightBelly, mPbr, {0.05f, 0.92f}, {0.35f, 0.98f});

            // Twin vertical tail fin at x = +/- 2.85 m mapped onto Manta chevron UV [0.39..0.49, 0.51..0.72]!
            MeshData twinFinLocal;
            geom::AppendAirfoilWing(twinFinLocal,
                {-0.65f, 0.0f, 5.75f}, 1.35f, 0.10f,
                { 1.48f, 0.0f, 6.05f}, 1.08f, 0.09f,
                0.0f, true, 6, 14, atlasWhite, atlasWhite, mPbr, {0.39f, 0.51f}, {0.49f, 0.72f});
            AppendMeshTransformed(m.tailIntact, twinFinLocal, {sx * 2.85f, 0.44f, 0.0f}, Quat::FromAxisAngle({0,0,1}, kHalfPi));

            // Twin rudders
            MeshData twinRudLocal;
            geom::AppendAirfoilWing(twinRudLocal,
                {-0.55f, 0.0f, 7.15f}, 0.40f, 0.08f,
                { 1.38f, 0.0f, 7.15f}, 0.36f, 0.08f,
                0.0f, false, 4, 10, atlasWhite, atlasWhite, mPbr, {0.46f, 0.52f}, {0.495f, 0.72f});
            AppendMeshTransformed(m.rudder.mesh, twinRudLocal, {sx * 2.85f, 0.44f, 0.0f}, Quat::FromAxisAngle({0,0,1}, kHalfPi));
        }
        FinalizeHingedPart(m.elevator, {0.0f, 0.41f, 7.12f}, {1.0f, 0.0f, 0.0f});
        FinalizeHingedPart(m.rudder, {0.0f, 0.85f, 7.15f}, {0.0f, 1.0f, 0.0f});

        m.tailIntact.FinalizeBoundsAndTangents();
        outDetachedTail = m.tailIntact;

        geom::AppendBox(m.tailStump, {0.0f, 0.35f, 5.75f}, {0.35f, 0.35f, 0.35f}, {0.05f, 0.05f, 0.06f, 1.0f}, {0.2f, 0.85f, 0.0f, 0.2f});
        m.tailStump.FinalizeBoundsAndTangents();

        BuildLandingGearMeshes(m, t);

        // Two Independent Wing-Mounted Tractor Propellers!
        m.numProps = 2;
        m.propHubLocal[0] = {-2.85f, -0.06f, -3.15f};
        m.propHubLocal[1] = { 2.85f, -0.06f, -3.15f};
        BuildPropellerMeshes(m.propSpinner, m.propBladesLowRpm, m.propBlurDiskHighRpm,
                             1.68f, {0.24f, 0.30f, 0.36f, 1.0f}, {0.92f, 0.35f, 0.05f, 1.0f});
    }

    // Build LOD1 (medium distance 250-900m) & LOD2 (distant silhouette > 900m) preserving exact silhouette & paint!
    m.lod1Mesh.Clear();
    AppendMeshTransformed(m.lod1Mesh, m.fuselageCore);
    AppendMeshTransformed(m.lod1Mesh, m.leftWingIntact);
    AppendMeshTransformed(m.lod1Mesh, m.rightWingIntact);
    AppendMeshTransformed(m.lod1Mesh, m.tailIntact);
    m.lod1Mesh.FinalizeBoundsAndTangents();

    m.lod2Mesh.Clear();
    Vec4 silCol = (type == AircraftType::KestrelK1) ? Vec4{0.72f, 0.75f, 0.78f, 1.0f}
                : (type == AircraftType::ViperV3)   ? Vec4{0.13f, 0.16f, 0.10f, 1.0f}
                                                    : Vec4{0.23f, 0.30f, 0.37f, 1.0f};
    Vec4 silPbr{type == AircraftType::KestrelK1 ? 0.8f : 0.1f, 0.42f, 0.0f, 1.0f};
    geom::AppendCylinder(m.lod2Mesh, {0.0f, 0.05f, -t.lengthM * 0.45f}, {0.0f, 0.12f, t.lengthM * 0.50f},
                         t.lengthM * 0.065f, t.lengthM * 0.020f, 8, silCol, silPbr);
    geom::AppendBox(m.lod2Mesh, {0.0f, 0.0f, -0.15f}, {t.wingspanM * 0.5f, 0.12f, t.wingAreaM2 / (t.wingspanM * 2.0f)}, silCol, silPbr);
    geom::AppendBox(m.lod2Mesh, {0.0f, 0.25f, t.lengthM * 0.45f}, {t.wingspanM * 0.17f, 0.08f, 0.45f}, silCol, silPbr);
    if (type == AircraftType::MantaM2) {
        geom::AppendBox(m.lod2Mesh, {-2.85f, 0.85f, 6.3f}, {0.08f, 0.85f, 0.55f}, silCol, silPbr);
        geom::AppendBox(m.lod2Mesh, { 2.85f, 0.85f, 6.3f}, {0.08f, 0.85f, 0.55f}, silCol, silPbr);
        geom::AppendCylinder(m.lod2Mesh, {-2.85f, -0.06f, -3.1f}, {-2.85f, -0.06f, 0.6f}, 0.62f, 0.4f, 8, silCol, silPbr);
        geom::AppendCylinder(m.lod2Mesh, { 2.85f, -0.06f, -3.1f}, { 2.85f, -0.06f, 0.6f}, 0.62f, 0.4f, 8, silCol, silPbr);
    } else {
        geom::AppendBox(m.lod2Mesh, {0.0f, 0.85f, t.lengthM * 0.44f}, {0.08f, 0.85f, 0.52f}, silCol, silPbr);
    }
    m.lod2Mesh.FinalizeBoundsAndTangents();
}

} // namespace bw

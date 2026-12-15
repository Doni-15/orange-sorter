#include "inspection/InspectionTools.hpp"
#include <cmath>

namespace sim {

void InspectionTools::init(const AppConfig& cfg) {
    g_ = cfg.geom;
}

void InspectionTools::setMeasurePoint(const glm::vec3& pt) {
    if (!hasPtA || hasPtB) {
        ptA = pt; hasPtA = true; hasPtB = false;
    } else {
        ptB = pt; hasPtB = true;
    }
}

float InspectionTools::measuredDistanceMm() const {
    return (hasPtA && hasPtB) ? glm::length(ptB - ptA) : 0.0f;
}

void InspectionTools::drawMeasureTool(LineBatch& lines) const {
    if (hasPtA) {
        lines.addLine(ptA - glm::vec3(8,0,0), ptA + glm::vec3(8,0,0), {1,0.1f,0.6f,1});
        lines.addLine(ptA - glm::vec3(0,8,0), ptA + glm::vec3(0,8,0), {1,0.1f,0.6f,1});
        lines.addLine(ptA - glm::vec3(0,0,8), ptA + glm::vec3(0,0,8), {1,0.1f,0.6f,1});
    }
    if (hasPtA && hasPtB) {
        lines.addLine(ptB - glm::vec3(8,0,0), ptB + glm::vec3(8,0,0), {1,0.1f,0.6f,1});
        lines.addLine(ptB - glm::vec3(0,8,0), ptB + glm::vec3(0,8,0), {1,0.1f,0.6f,1});
        lines.addLine(ptB - glm::vec3(0,0,8), ptB + glm::vec3(0,0,8), {1,0.1f,0.6f,1});
        lines.addArrow(ptA, ptB, {0.95f, 0.12f, 0.55f, 1.0f}, 9.0f);
        lines.addArrow(ptB, ptA, {0.95f, 0.12f, 0.55f, 1.0f}, 9.0f);
    }
}

std::vector<ClearanceCheckResult> InspectionTools::computeClearanceAudit(const Kinematics& /*kin*/) const {
    std::vector<ClearanceCheckResult> res;
    auto push = [&](const std::string& lbl, float nom, float wc) {
        res.push_back({lbl, nom, wc, wc >= g_.minReqWC});
    };
    push("PVC 4\" ID (107.8) vs Ø90 Max Orange",         g_.pvcID - g_.fruitMaxD, (g_.pvcID - 1.0f) - g_.fruitMaxD);
    float pinRearY = g_.s1YGate + g_.tAcr*0.5f + g_.s1PinProj;
    push("S1 Stopper Pin Rear (Y=368) to PVC Lip (376) [EC01]", g_.pvcYFront - pinRearY, (g_.pvcYFront - g_.tolCut) - (pinRearY + g_.tolMount));
    push("S1 Open (+90° OUTWARD Blade+Pins) vs Ø90",     g_.s1PivotX - (g_.xCenter + g_.fruitMaxD*0.5f), (g_.s1PivotX - g_.tolMount) - (g_.xCenter + g_.fruitMaxD*0.5f + g_.tolCut));
    push("S1 Open Outer (X=286) to Right Cheek (369)",   g_.fruitXMax - (g_.s1PivotX + g_.s1BoomH), (g_.fruitXMax - g_.tPlyTol - g_.tolMount) - (g_.s1PivotX + g_.s1BoomH + g_.tolCut + 4.0f));
    float wcRad = (g_.s2AngW3 + g_.tolServoDeg) * kDeg2Rad;
    float nomRad = g_.s2AngW3 * kDeg2Rad;
    push("S2 Projected Throat @ ±38° vs Ø90",            g_.s2ChuteThroatW*std::cos(nomRad) - g_.fruitMaxD, g_.s2ChuteThroatW*std::cos(wcRad) - g_.tolCut - g_.tolWarp - g_.fruitMaxD);
    push("S2 Crossbar Underside (h=108) above Ø90",      g_.s2GantryUnderH - g_.fruitMaxD, g_.s2GantryUnderH - (g_.tolCut + g_.tolMount + g_.tolWarp) - g_.fruitMaxD);
    push("S-P14 Guard Bottom (h=117) above Ø90 [F01]",   g_.guardHBot - g_.fruitMaxD, g_.guardHBot - (g_.tolCut + g_.tolMount + g_.tolWarp) - g_.fruitMaxD);
    push("S-P14 Rear (Y=270.2) Clear of MG996R (279.5)", (g_.s2PivotY - 10.5f) - g_.guardYR, (g_.s2PivotY - 10.5f - g_.tolMount) - (g_.guardYR + g_.tolCut));
    float hSphAtBrkt = 45.0f + std::sqrt(45.0f*45.0f - (57.0f - 29.0f)*(57.0f - 29.0f));
    push("S-P14B L-Brkt (h=97) vs Ø90 Sphere [F01]",     97.0f - hSphAtBrkt, 97.0f - 3.0f - hSphAtBrkt);
    push("Deck Lip (Z=92) above 75 mm Bin Rim",          g_.ramp.zLip - g_.binOuterH, g_.ramp.zLip - (g_.tolCut+g_.tolMount+g_.tolWarp) - (g_.binOuterH + 2.0f));
    float aRad = g_.hcElevAngleFromTopDeg * kDeg2Rad;
    float dMin90 = std::sqrt(g_.hcD0Perp*g_.hcD0Perp - 2.0f*g_.hcD0Perp*45.0f*std::cos(aRad) + 45.0f*45.0f) - 45.0f;
    push("EC-01 Side HC-SR04 Min Dist (Ø90) > 20 DeadZone", dMin90 - g_.hcDeadZone, dMin90 - g_.tolCut - g_.tolMount - g_.hcDeadZone);
    push("EC-01 Side HC-SR04 Outside PVC OD (+67.7 mm)",   67.7f, 67.7f - g_.tolCut - g_.tolMount);
    push("EC-01 15° Beam to 74 mm PVC Cutout Rim",         9.5f, 6.5f);
    return res;
}

void InspectionTools::drawDimensions(LineBatch& lines, std::vector<DimensionAnnotation>& outLabels) const {
    outLabels.clear();
    auto addDim = [&](const glm::vec3& a, const glm::vec3& b, const std::string& lbl, const glm::vec4& col) {
        lines.addArrow(a, b, col, 8.0f);
        lines.addArrow(b, a, col, 8.0f);
        outLabels.push_back({a, b, lbl, col});
    };
    const glm::vec4 blue{0.10f, 0.32f, 0.85f, 1.0f};
    const glm::vec4 green{0.08f, 0.62f, 0.28f, 1.0f};
    const glm::vec4 amb{0.82f, 0.44f, 0.05f, 1.0f};

    // Overall W=490, D=540, H=345
    addDim({0, -75, 4}, {g_.baseW, -75, 4}, "W = 490.0 mm", blue);
    addDim({g_.baseW + 40, 0, 4}, {g_.baseW + 40, g_.baseD, 4}, "D = 540.0 mm", blue);
    addDim({-45, g_.baseD, 0}, {-45, g_.baseD, g_.maxH}, "H = 345.0 mm", blue);
    // Fruit bay clear width 360 mm & Electronics bay 108 mm
    addDim({g_.fruitXMin, g_.baseD + 30, 12}, {g_.fruitXMax, g_.baseD + 30, 12}, "Fruit Clear = 360.0 mm", green);
    addDim({g_.elecXMin, g_.baseD + 30, 12}, {g_.elecXMax, g_.baseD + 30, 12}, "Elec = 108.0 mm", amb);
    // Deck lip height Z=92 mm & PVC length 165 mm
    addDim({-30, g_.ramp.yLip, 0}, {-30, g_.ramp.yLip, g_.ramp.zLip}, "Z_lip = 92.0 mm (+17 bins)", green);
    addDim(g_.ramp.toWorld(g_.xCenter + 78, g_.ramp.sFromY(g_.pvcYFront), g_.pvcOD*0.5f),
           g_.ramp.toWorld(g_.xCenter + 78, g_.ramp.sFromY(g_.pvcYFront) + g_.pvcLen, g_.pvcOD*0.5f),
           "PVC L = 165.0 mm (ID 107.8)", amb);
    // Guard height h = +117 mm
    addDim(g_.ramp.toWorldAtY(-25, 127, 0), g_.ramp.toWorldAtY(-25, 127, g_.guardHBot), "Guard h = 117.0 mm (AUD-F01)", green);
}

} // namespace sim

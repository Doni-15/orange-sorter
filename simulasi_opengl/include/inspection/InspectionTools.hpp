#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <string>
#include "core/Config.hpp"
#include "rendering/Mesh.hpp"
#include "mechanical/Kinematics.hpp"

namespace sim {

struct ClearanceCheckResult {
    std::string label;
    float nominalMm = 0.0f;
    float worstCaseMm = 0.0f;
    bool  pass = true;
};

struct DimensionAnnotation {
    glm::vec3 pA, pB;
    std::string label;
    glm::vec4 color;
};

class InspectionTools {
public:
    void init(const AppConfig& cfg);

    // Compute live engineering clearances from GeometrySpec & current servo positions
    std::vector<ClearanceCheckResult> computeClearanceAudit(const Kinematics& kin) const;

    // Draw interactive 3D engineering dimension callouts (L, W, H, Ø, angles, clearances)
    void drawDimensions(LineBatch& lines, std::vector<DimensionAnnotation>& outLabels) const;

    // 2-point interactive measurement tool (mm!)
    void setMeasurePoint(const glm::vec3& pt);
    void clearMeasure() { hasPtA = hasPtB = false; }
    void drawMeasureTool(LineBatch& lines) const;
    float measuredDistanceMm() const;

    bool hasPtA = false, hasPtB = false;
    glm::vec3 ptA{0.0f}, ptB{0.0f};
    bool measureModeActive = false;

private:
    GeometrySpec g_;
};

} // namespace sim

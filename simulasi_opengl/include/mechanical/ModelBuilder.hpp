#pragma once
#include "core/Config.hpp"
#include "scene/SceneGraph.hpp"
#include "rendering/Mesh.hpp"

namespace sim {

class ModelBuilder {
public:
    static void buildRevisionDSimplified(const AppConfig& cfg, SceneGraph& scene);

    // Draw illustrative (non-physical) sensor beam & FOV cones when toggled ON
    static void drawSensorVisualizations(const AppConfig& cfg, LineBatch& clippedLines,
                                         bool showHCSR04Cone, bool showTCS34725FOV);
};

} // namespace sim

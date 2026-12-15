#pragma once
#include <string>
#include <unordered_map>
#include <vector>
#include "core/Config.hpp"
#include "core/Logger.hpp"
#include "rendering/Renderer.hpp"
#include "camera/CameraController.hpp"
#include "scene/SceneGraph.hpp"
#include "mechanical/Kinematics.hpp"
#include "physics/PhysicsWorld.hpp"
#include "simulation/SortingController.hpp"
#include "inspection/InspectionTools.hpp"

namespace sim {

struct ViewOptions {
    RenderMode renderMode = RenderMode::SolidEdges;
    ClipPlanes clip;
    bool showGrid = true;
    bool showAxes = true;
    bool showHCSR04Cone = true;
    bool showTCS34725FOV = true;
    bool showDimensions = false;
    bool showStaticColliders = false;
    bool showKinematicColliders = false;
    bool showContacts = false;
    bool showServoAxes = false;
    bool showSweptEnvelope = false;
    bool showFruitLabel = true;

    int  selectedNodeId = -1;
    bool isolateSelected = false;

    float explodeFactor = 0.0f;
    std::string explodeScope = "Complete Assembly";

    bool  assemblyMode = false;
    int   assemblyStepIdx = 0; // index into SceneGraph::assemblySteps()
    bool  assemblyPlaying = false;
    float assemblyPlayTimer = 0.0f;

    std::unordered_map<std::string, bool> groupVis;
    std::unordered_map<std::string, float> opacityOverrides;

    bool requestScreenshot = false;
    int  activeRightTab = 2; // Opens Sorting Sim as DEFAULT right tab! (Section 6)
    bool showUI = true;
};

class DebugUI {
public:
    void init(const SceneGraph& scene);
    void render(const AppConfig& cfg,
                SceneGraph& scene,
                CameraController& cam,
                Kinematics& kin,
                const PhysicsWorld& phys,
                SortingController& simCtrl,
                InspectionTools& insp,
                Logger& logger,
                ViewOptions& opts,
                float fps,
                const glm::mat4& view,
                const glm::mat4& proj,
                int winW, int winH,
                const std::vector<DimensionAnnotation>& dimLabels);
};

} // namespace sim

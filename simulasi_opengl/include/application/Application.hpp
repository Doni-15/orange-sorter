#pragma once
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <string>
#include "core/Config.hpp"
#include "core/Logger.hpp"
#include "rendering/Renderer.hpp"
#include "camera/CameraController.hpp"
#include "scene/SceneGraph.hpp"
#include "mechanical/Kinematics.hpp"
#include "physics/PhysicsWorld.hpp"
#include "simulation/SortingController.hpp"
#include "inspection/InspectionTools.hpp"
#include "ui/DebugUI.hpp"

namespace sim {

class Application {
public:
    bool init(const std::string& projectRoot, int width = 1440, int height = 860);
    int  runInteractive();
    int  runCaptureShots(const std::string& outDir);
    void shutdown();

private:
    GLFWwindow* window_ = nullptr;
    int winW_ = 1440, winH_ = 860;
    std::string projectRoot_;

    AppConfig         cfg_;
    Logger            logger_;
    Renderer          renderer_;
    CameraController  cam_;
    SceneGraph        scene_;
    Kinematics        kin_;
    PhysicsWorld      phys_;
    SortingController simCtrl_;
    InspectionTools   insp_;
    DebugUI           ui_;
    ViewOptions       opts_;

    std::shared_ptr<Mesh> fruitUnitSphere_;
    LineBatch overlayLines_;
    LineBatch clippedLines_;
    std::vector<DimensionAnnotation> dimLabels_;

    // Mouse tracking for camera & picking
    double lastMouseX_ = 0.0, lastMouseY_ = 0.0;
    bool   firstMouse_ = true;
    double pressX_ = 0.0, pressY_ = 0.0;
    float  pendingScrollY_ = 0.0f;
    float  fps_ = 60.0f;
    bool   prevHotkeys_[5] = {false, false, false, false, false}; // edge-detect 1/2/3/4/9

    void renderOneFrame(float dt);
    void handleViewportClick(float mx, float my);
    static void scrollCallback(GLFWwindow* win, double xoff, double yoff);
    static void mouseBtnCallback(GLFWwindow* win, int btn, int action, int mods);
};

} // namespace sim

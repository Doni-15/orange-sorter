#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <string>
#include "core/MathUtils.hpp"

namespace sim {

enum class CameraMode {
    Orbit = 0,
    FreeFirstPerson = 1
};

enum class ProjectionMode {
    Perspective = 0,
    Orthographic = 1
};

enum class CameraPreset {
    Isometric = 0,
    Front,
    Rear,
    Left,
    Right,
    Top,
    Bottom,
    MeasurementChamber,
    ServoS1CloseUp,
    ServoS2CloseUp,
    RampCloseUp,
    ElectronicsCloseUp,
    SortingBins,
    HCSR04SideSensor,
    S1GateAndStopper,
    TunnelInterior,
    Count
};

struct InputState {
    bool forward = false, backward = false, left = false, right = false;
    bool down = false, up = false;
    bool fast = false, slow = false;
    bool lmbDown = false, mmbDown = false, rmbDown = false;
    float mouseDx = 0.0f, mouseDy = 0.0f;
    float scrollY = 0.0f;
};

class CameraController {
public:
    CameraController();

    void update(float dt, const InputState& in, const std::vector<OBB>& collisionBoxes);

    glm::mat4 viewMatrix() const;
    glm::mat4 projMatrix(float aspect) const;
    glm::vec3 position() const { return pos_; }
    glm::vec3 target()   const { return target_; }
    glm::vec3 forward()  const;

    // Generate unit world ray from screen pixel (mx, my) in viewport (vpW, vpH)
    void screenToRay(float mx, float my, float vpW, float vpH, glm::vec3& outOrig, glm::vec3& outDir) const;

    void applyPreset(CameraPreset preset);
    void focusPoint(const glm::vec3& pt, float distMm = 260.0f);
    void fitModel();
    void resetCamera() { applyPreset(CameraPreset::Isometric); }

    static const char* presetName(CameraPreset p);

    CameraMode     mode = CameraMode::Orbit;
    ProjectionMode projection = ProjectionMode::Perspective;
    bool           cameraCollision = false; // OFF by default so user can fly straight into PVC tunnel!
    float          moveSpeedMmS = 260.0f;
    float          fovDeg = 42.0f;
    float          orthoHalfHeight = 320.0f;

private:
    glm::vec3 pos_{620.0f, -340.0f, 440.0f};
    glm::vec3 target_{235.0f, 235.0f, 130.0f};
    float yawDeg_   = -52.0f;   // Orbit azimuth around +Z (Z-Up CAD)
    float pitchDeg_ = 28.0f;    // Elevation above XY plane
    float dist_     = 760.0f;   // Orbit distance (mm)

    // Free-cam orientation
    float fpYawDeg_   = 128.0f;
    float fpPitchDeg_ = -24.0f;

    void syncOrbitPos();
    void syncFreeFromOrbit();
};

} // namespace sim

#include "camera/CameraController.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace sim {

CameraController::CameraController() {
    applyPreset(CameraPreset::Isometric);
}

void CameraController::syncOrbitPos() {
    float yr = yawDeg_ * kDeg2Rad;
    float pr = pitchDeg_ * kDeg2Rad;
    glm::vec3 offset(
        dist_ * std::cos(pr) * std::cos(yr),
        dist_ * std::cos(pr) * std::sin(yr),
        dist_ * std::sin(pr)
    );
    pos_ = target_ + offset;
    orthoHalfHeight = std::clamp(dist_ * 0.42f, 40.0f, 900.0f);
}

void CameraController::syncFreeFromOrbit() {
    glm::vec3 dir = glm::normalize(target_ - pos_);
    fpPitchDeg_ = std::asin(std::clamp(dir.z, -0.999f, 0.999f)) * kRad2Deg;
    fpYawDeg_   = std::atan2(dir.y, dir.x) * kRad2Deg;
}

glm::vec3 CameraController::forward() const {
    if (mode == CameraMode::Orbit) {
        glm::vec3 d = target_ - pos_;
        return (glm::length(d) > 1e-4f) ? glm::normalize(d) : glm::vec3(0, 1, 0);
    }
    float yr = fpYawDeg_ * kDeg2Rad;
    float pr = fpPitchDeg_ * kDeg2Rad;
    return glm::normalize(glm::vec3(
        std::cos(pr) * std::cos(yr),
        std::cos(pr) * std::sin(yr),
        std::sin(pr)
    ));
}

void CameraController::update(float dt, const InputState& in, const std::vector<OBB>& collisionBoxes) {
    float speedMul = 1.0f;
    if (in.fast) speedMul *= 2.8f;
    if (in.slow) speedMul *= 0.25f;

    if (mode == CameraMode::Orbit) {
        if (in.lmbDown) {
            yawDeg_   -= in.mouseDx * 0.35f;
            pitchDeg_  = std::clamp(pitchDeg_ + in.mouseDy * 0.32f, -88.0f, 88.0f);
        }
        if (in.mmbDown || in.rmbDown) {
            glm::vec3 fwd = forward();
            glm::vec3 right = glm::normalize(glm::cross(fwd, glm::vec3(0,0,1)));
            glm::vec3 up = glm::normalize(glm::cross(right, fwd));
            float panScale = dist_ * 0.0014f;
            target_ -= right * (in.mouseDx * panScale);
            target_ += up    * (in.mouseDy * panScale);
        }
        if (std::fabs(in.scrollY) > 1e-4f) {
            dist_ *= std::pow(0.88f, in.scrollY);
            dist_ = std::clamp(dist_, 35.0f, 2400.0f);
        }
        // Allow WASD/QE target panning even in Orbit mode for effortless inspection!
        glm::vec3 fwd = forward();
        glm::vec3 fwdXY = glm::vec3(fwd.x, fwd.y, 0.0f);
        if (glm::length(fwdXY) > 1e-3f) fwdXY = glm::normalize(fwdXY); else fwdXY = {0,1,0};
        glm::vec3 right = glm::normalize(glm::cross(fwdXY, glm::vec3(0,0,1)));
        glm::vec3 move(0.0f);
        if (in.forward)  move += fwdXY;
        if (in.backward) move -= fwdXY;
        if (in.right)    move += right;
        if (in.left)     move -= right;
        if (in.up)       move.z += 1.0f;
        if (in.down)     move.z -= 1.0f;
        if (glm::length(move) > 1e-4f) {
            target_ += glm::normalize(move) * (moveSpeedMmS * speedMul * dt);
        }
        syncOrbitPos();
        syncFreeFromOrbit();
    } else {
        // First-Person Free Camera (WASD + QE + Mouse look on RMB or LMB drag)
        if (in.rmbDown || in.lmbDown) {
            fpYawDeg_   -= in.mouseDx * 0.22f;
            fpPitchDeg_  = std::clamp(fpPitchDeg_ - in.mouseDy * 0.22f, -88.0f, 88.0f);
        }
        glm::vec3 fwd = forward();
        glm::vec3 right = glm::normalize(glm::cross(fwd, glm::vec3(0,0,1)));
        glm::vec3 move(0.0f);
        if (in.forward)  move += fwd;
        if (in.backward) move -= fwd;
        if (in.right)    move += right;
        if (in.left)     move -= right;
        if (in.up)       move.z += 1.0f;
        if (in.down)     move.z -= 1.0f;

        if (std::fabs(in.scrollY) > 1e-4f) {
            moveSpeedMmS = std::clamp(moveSpeedMmS * std::pow(1.15f, in.scrollY), 25.0f, 1200.0f);
        }

        if (glm::length(move) > 1e-4f) {
            glm::vec3 nextPos = pos_ + glm::normalize(move) * (moveSpeedMmS * speedMul * dt);
            bool blocked = false;
            if (cameraCollision) {
                const float camR = 14.0f;
                if (nextPos.z < camR) nextPos.z = camR;
                for (const auto& b : collisionBoxes) {
                    glm::vec3 d = nextPos - b.center;
                    glm::vec3 loc(glm::dot(d, b.axes[0]), glm::dot(d, b.axes[1]), glm::dot(d, b.axes[2]));
                    glm::vec3 cl = glm::clamp(loc, -b.halfExtents, b.halfExtents);
                    if (glm::length(loc - cl) < camR) { blocked = true; break; }
                }
            }
            if (!blocked) pos_ = nextPos;
        }
        target_ = pos_ + fwd * 220.0f;
    }
}

glm::mat4 CameraController::viewMatrix() const {
    glm::vec3 up(0.0f, 0.0f, 1.0f);
    glm::vec3 fwd = forward();
    if (std::fabs(glm::dot(fwd, up)) > 0.995f) up = glm::vec3(0.0f, 1.0f, 0.0f);
    return glm::lookAt(pos_, pos_ + fwd * 100.0f, up);
}

glm::mat4 CameraController::projMatrix(float aspect) const {
    aspect = std::max(0.1f, aspect);
    if (projection == ProjectionMode::Perspective) {
        return glm::perspective(fovDeg * kDeg2Rad, aspect, 2.0f, 6000.0f);
    }
    float hh = orthoHalfHeight;
    float hw = hh * aspect;
    return glm::ortho(-hw, hw, -hh, hh, -3000.0f, 6000.0f);
}

void CameraController::screenToRay(float mx, float my, float vpW, float vpH, glm::vec3& outOrig, glm::vec3& outDir) const {
    float nx = (2.0f * mx) / std::max(1.0f, vpW) - 1.0f;
    float ny = 1.0f - (2.0f * my) / std::max(1.0f, vpH);
    glm::mat4 invVP = glm::inverse(projMatrix(vpW / std::max(1.0f, vpH)) * viewMatrix());
    glm::vec4 pNear = invVP * glm::vec4(nx, ny, -1.0f, 1.0f);
    glm::vec4 pFar  = invVP * glm::vec4(nx, ny,  1.0f, 1.0f);
    pNear /= pNear.w;
    pFar  /= pFar.w;
    outOrig = glm::vec3(pNear);
    outDir  = glm::normalize(glm::vec3(pFar - pNear));
}

void CameraController::focusPoint(const glm::vec3& pt, float distMm) {
    target_ = pt;
    dist_ = std::clamp(distMm, 55.0f, 1800.0f);
    syncOrbitPos();
    syncFreeFromOrbit();
}

void CameraController::fitModel() {
    applyPreset(CameraPreset::Isometric);
}

void CameraController::applyPreset(CameraPreset preset) {
    mode = CameraMode::Orbit;
    switch (preset) {
        case CameraPreset::Isometric:
            target_ = {235, 240, 145}; yawDeg_ = -52; pitchDeg_ = 27; dist_ = 820; break;
        case CameraPreset::Front:
            target_ = {245, 220, 155}; yawDeg_ = -90; pitchDeg_ = 6;  dist_ = 780; break;
        case CameraPreset::Rear:
            target_ = {245, 270, 175}; yawDeg_ =  90; pitchDeg_ = 12; dist_ = 780; break;
        case CameraPreset::Left:
            target_ = {189, 255, 165}; yawDeg_ = 180; pitchDeg_ = 8;  dist_ = 800; break;
        case CameraPreset::Right:
            target_ = {245, 255, 165}; yawDeg_ =   0; pitchDeg_ = 8;  dist_ = 800; break;
        case CameraPreset::Top:
            target_ = {245, 245, 120}; yawDeg_ = -90; pitchDeg_ = 87; dist_ = 880; break;
        case CameraPreset::Bottom:
            target_ = {245, 245, 120}; yawDeg_ = -90; pitchDeg_ = -85; dist_ = 850; break;
        case CameraPreset::MeasurementChamber:
            // Right in front of hollow PVC mouth looking straight down bore at HC-SR04 & TCS34725!
            target_ = {189, 415, 225}; yawDeg_ = -112; pitchDeg_ = 14; dist_ = 250; break;
        case CameraPreset::ServoS1CloseUp:
            // Unobstructed elevated 3/4 view of BOTH S1 (+90° outward blade+pins) & S2 chute!
            target_ = {205, 310, 215}; yawDeg_ = -45; pitchDeg_ = 36; dist_ = 350; break;
        case CameraPreset::ServoS2CloseUp:
            target_ = {189, 265, 235}; yawDeg_ = -58; pitchDeg_ = 24; dist_ = 300; break;
        case CameraPreset::RampCloseUp:
            target_ = {189, 170, 130}; yawDeg_ = -48; pitchDeg_ = 26; dist_ = 390; break;
        case CameraPreset::ElectronicsCloseUp:
            target_ = {436, 305, 48};  yawDeg_ = -28; pitchDeg_ = 38; dist_ = 360; break;
        case CameraPreset::SortingBins:
            target_ = {189, 45, 65};   yawDeg_ = -62; pitchDeg_ = 32; dist_ = 410; break;
        case CameraPreset::HCSR04SideSensor:
            // Dedicated EC-01 elevated upper-right HC-SR04 side mount + +67.8° PVC cutout & 15° beam view!
            target_ = {232, 403, 250}; yawDeg_ = -42; pitchDeg_ = 14; dist_ = 275; break;
        case CameraPreset::S1GateAndStopper:
            // Unobstructed close-up from front-right-above showing orange resting on S-P09B rounded dual pins & S1 gate!
            target_ = {196, 368, 206}; yawDeg_ = -38; pitchDeg_ = 36; dist_ = 215; break;
        case CameraPreset::TunnelInterior:
            // Unobstructed cutaway view from rear-left looking straight into X >= 189 hollow PVC bore (HC-SR04 + cutout + orange + S-P09B)!
            target_ = {210, 396, 224}; yawDeg_ = 138; pitchDeg_ = 14; dist_ = 260; break;
        default: break;
    }
    syncOrbitPos();
    syncFreeFromOrbit();
}

const char* CameraController::presetName(CameraPreset p) {
    static const char* kNames[] = {
        "Isometric", "Front", "Rear", "Left", "Right", "Top", "Bottom",
        "Measurement Chamber", "Servo S1 Close-Up", "Servo S2 Close-Up",
        "Ramp Close-Up", "Electronics Close-Up", "Sorting Bins",
        "EC-01 Side HC-SR04", "S1 Gate & Stopper", "Tunnel Interior"
    };
    int idx = static_cast<int>(p);
    return (idx >= 0 && idx < static_cast<int>(CameraPreset::Count)) ? kNames[idx] : "Isometric";
}

} // namespace sim

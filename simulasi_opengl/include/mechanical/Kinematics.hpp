#pragma once
#include <glm/glm.hpp>
#include "core/Config.hpp"
#include "rendering/Mesh.hpp"

namespace sim {

struct ServoState {
    float currentDeg  = 0.0f;
    float targetDeg   = 0.0f;
    float minDeg      = 0.0f;
    float maxDeg      = 90.0f;
    float speedDegS   = 133.3f;
    float angularVelDegS = 0.0f;
    float zeroDeg     = 0.0f;
    int   pwmMinUs    = 500;
    int   pwmMaxUs    = 1500;
    bool  stalledFault = false;
    float angularErrorDeg = 0.0f; // Injected fault offset

    int currentPwmUs() const;
    bool atTarget(float tolDeg = 0.6f) const;
};

struct CapsuleCollider {
    glm::vec3 p0{0.0f};
    glm::vec3 p1{0.0f};
    float     radius = 5.5f;
    float     friction = 0.12f;
    float     restitution = 0.16f;
    glm::vec3 pivot{0.0f};
    glm::vec3 velAngular{0.0f};
};

class Kinematics {
public:
    void init(const AppConfig& cfg);
    void update(float dt);

    // Command angles (with optional safety interlock preventing S1 opening while S2 is moving!)
    void commandS1(float deg, bool enforceInterlock = true);
    void commandS2(float deg, bool enforceInterlock = true);
    void setImmediate(float s1Deg, float s2Deg);

    // Exact hierarchical shaft world transforms (Body FIXED -> Shaft rotates around true axis!)
    glm::mat4 s1ShaftWorldTransform() const;
    glm::mat4 s2ShaftWorldTransform() const;

    // World pivot & unit rotation axis for kinematics overlay & physics angular velocity
    glm::vec3 s1PivotWorld() const;
    glm::vec3 s1AxisWorld()  const;
    glm::vec3 s2PivotWorld() const;
    glm::vec3 s2AxisWorld()  const;

    // Build real-time 3D kinematic colliders (in mm, ready to convert to SI meters for PhysicsWorld!)
    OBB buildS1GateBladeOBB_mm() const;
    void buildS1StopperPinCapsules_mm(std::vector<CapsuleCollider>& out) const;
    void buildS2ChuteOBBs_mm(std::vector<OBB>& out) const;

    // Draw rotation axes, swept envelopes & clearance boundaries into overlay LineBatch
    void drawKinematicOverlays(LineBatch& lines, bool showAxes, bool showSweptEnvelope) const;

    ServoState s1;
    ServoState s2;
    bool safetyInterlock = true;

private:
    GeometrySpec g_;
};

} // namespace sim

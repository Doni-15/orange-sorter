#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <vector>
#include <string>
#include "core/Config.hpp"
#include "core/MathUtils.hpp"
#include "mechanical/Kinematics.hpp"
#include "rendering/Mesh.hpp"

namespace sim {

enum class FruitOutcome {
    InTransit = 0,
    LandedW1,
    LandedW2,
    LandedW3,
    Jammed,
    DroppedOutside
};

struct ContactInfo {
    glm::vec3 pointMm{0.0f};
    glm::vec3 normal{0.0f, 0.0f, 1.0f};
    float     penetrationMm = 0.0f;
    std::string colliderName;
};

struct FruitBody {
    bool      active = false;
    int       fruitId = 0;
    int       trueCategory = 2;    // 0=Mentah, 1=Set.Matang, 2=Matang
    float     diameterMm = 70.0f;
    float     massG = 180.0f;
    float     oblate = 1.0f;       // 0.82..1.00 (1.0 = ideal sphere)
    float     frictionOverride = -1.0f;
    float     restitutionOverride = -1.0f;

    // SI Physics State (meters, m/s, rad/s)
    glm::vec3 posM{0.0f};
    glm::vec3 velM{0.0f};
    glm::quat orient{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 omega{0.0f};

    float     stuckTimerS = 0.0f;
    bool      releasedFromGate = false;
    FruitOutcome outcome = FruitOutcome::InTransit;

    glm::vec3 posMm() const { return mToMm(posM); }
    float     radiusM() const { return mmToM(diameterMm * 0.5f); }
    float     massKg()  const { return massG * 0.001f; }
};

struct PhysicsDiagnostics {
    int   activeContacts = 0;
    int   totalCollisionEvents = 0;
    float minClearanceMm = 999.0f;
    float fruitSpeedMmS = 0.0f;
    float fruitAngularVelRadS = 0.0f;
    bool  illegalOverlapDetected = false;
    std::vector<ContactInfo> contacts;
};

class PhysicsWorld {
public:
    void init(const AppConfig& cfg);
    void spawnFruit(FruitBody& f, float initialLateralOffsetMm = 0.0f) const;

    // Fixed-timestep SI rigid-body step (recommended fixedDt = 1/240 s)
    // Now resolves true mass-weighted multi-body settling inside the 3 hollow bins!
    void step(float fixedDt, FruitBody& fruit, const Kinematics& kin,
              std::vector<FruitBody>& settledFruits,
              float globalFrictionScale = 1.0f,
              float globalRestitutionScale = 1.0f);

    // Check which bin (0=W1, 1=W2, 2=W3) or outside (-1) the fruit has settled in
    FruitOutcome evaluateBinOutcome(const FruitBody& fruit) const;

    // Visualize static + live kinematic colliders and contact normals!
    void drawColliders(LineBatch& lines, const Kinematics& kin, bool showStatic, bool showKinematic, bool showContacts) const;

    const PhysicsDiagnostics& diagnostics() const { return diag_; }
    const std::vector<OBB>& staticCollidersMm() const { return staticOBBsMm_; }

private:
    struct StaticCollider {
        OBB obbM; // stored in SI meters!
        std::string name;
    };

    GeometrySpec g_;
    SimConfig    sc_;
    std::vector<StaticCollider> staticColliders_;
    std::vector<OBB> staticOBBsMm_; // mirror in mm for camera collision & visualization
    PhysicsDiagnostics diag_;

    void buildStaticColliders();
    void addStaticOBB_mm(const std::string& name, const glm::vec3& centerMm, const glm::vec3& halfExtMm,
                         const glm::mat3& axes, float fric, float rest);
    bool resolveSphereVsOBB(FruitBody& f, const OBB& obbM, const std::string& name,
                            float fricScale, float restScale, float dt);
    bool resolveSphereVsCapsule(FruitBody& f, const CapsuleCollider& capM, const std::string& name,
                                float fricScale, float restScale, float dt);
    bool resolveSphereVsHollowPVC(FruitBody& f, float fricScale, float restScale, float dt);
};

} // namespace sim

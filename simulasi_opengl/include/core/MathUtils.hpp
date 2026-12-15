#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

namespace sim {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDeg2Rad = kPi / 180.0f;
constexpr float kRad2Deg = 180.0f / kPi;

// Strict Unit Boundary: CAD geometry in mm <-> Physics engine in SI meters
inline float mmToM(float mm) { return mm * 0.001f; }
inline float mToMm(float m)  { return m  * 1000.0f; }
inline glm::vec3 mmToM(const glm::vec3& v) { return v * 0.001f; }
inline glm::vec3 mToMm(const glm::vec3& v) { return v * 1000.0f; }

// Ramp Coordinate Frame Helper (14.0° slope around +X axis, Z-Up CAD convention):
// Local Ramp coordinates:
//   x  = global X (0..490 mm)
//   s  = distance along ramp UPWARD from front lip (Y_lip = 55, Z_lip = 92)
//   h  = height PERPENDICULAR above top surface of 1.5 mm ramp liner
struct RampFrame {
    float angleDeg = 14.0f;
    float yLip     = 55.0f;
    float zLip     = 92.0f;

    float rad()  const { return angleDeg * kDeg2Rad; }
    float cosR() const { return std::cos(rad()); }
    float sinR() const { return std::sin(rad()); }
    float tanR() const { return std::tan(rad()); }

    // Global Z of liner top surface at horizontal coordinate Y
    float zDeckAtY(float y) const {
        return zLip + (y - yLip) * tanR();
    }

    // Distance along slope from Y_lip to given horizontal Y
    float sFromY(float y) const {
        return (y - yLip) / cosR();
    }

    // Convert ramp-local (x, s_from_lip, h_perp_above_liner) -> Global CAD (X, Y, Z)
    glm::vec3 toWorld(float x, float s, float h) const {
        float c = cosR(), sn = sinR();
        return glm::vec3(
            x,
            yLip + s * c - h * sn,
            zLip + s * sn + h * c
        );
    }

    // Convert (x, globalY_on_deck, h_perp_above_liner) -> Global CAD (X, Y, Z)
    glm::vec3 toWorldAtY(float x, float yOnDeck, float h) const {
        return toWorld(x, sFromY(yOnDeck), h);
    }

    // Orientation matrix aligning local +X=Right, +Y=Up-Slope, +Z=Ramp-Normal (rotation +angleDeg around +X)
    glm::mat4 basisMat4() const {
        return glm::rotate(glm::mat4(1.0f), rad(), glm::vec3(1.0f, 0.0f, 0.0f));
    }

    // Transform matrix positioned at ramp-local (x, s, h) and tilted parallel to ramp
    glm::mat4 transformAtSH(float x, float s, float h) const {
        return glm::translate(glm::mat4(1.0f), toWorld(x, s, h)) * basisMat4();
    }

    glm::mat4 transformAtYH(float x, float yOnDeck, float h) const {
        return transformAtSH(x, sFromY(yOnDeck), h);
    }
};

// Oriented Bounding Box (used for exact ray picking & rigid-body collision detection!)
struct OBB {
    glm::vec3 center{0.0f};       // World center (mm in CAD, or meters in Physics)
    glm::vec3 halfExtents{1.0f};  // Local half-sizes (hx, hy, hz)
    glm::mat3 axes{1.0f};         // Columns are orthonormal local X, Y, Z unit vectors in world space
    float     friction    = 0.20f;
    float     restitution = 0.25f;
    int       tagId       = -1;   // Scene node or collider tag
    glm::vec3 velLinear{0.0f};    // For kinematic colliders
    glm::vec3 velAngular{0.0f};   // For kinematic colliders (rad/s around pivot)
    glm::vec3 pivot{0.0f};        // World rotation pivot for kinematic velocity v = w x (p - pivot)
};

// Exact Slab-Method Ray-OBB Intersection (returns true & closest positive t along unit rayDir)
inline bool intersectRayOBB(const glm::vec3& rayOrig, const glm::vec3& rayDir, const OBB& box, float& tOut) {
    glm::vec3 p = box.center - rayOrig;
    float tMin = -1e20f;
    float tMax =  1e20f;
    for (int i = 0; i < 3; ++i) {
        glm::vec3 axis = box.axes[i];
        float e = glm::dot(axis, p);
        float f = glm::dot(axis, rayDir);
        if (std::fabs(f) > 1e-6f) {
            float t1 = (e + box.halfExtents[i]) / f;
            float t2 = (e - box.halfExtents[i]) / f;
            if (t1 > t2) std::swap(t1, t2);
            if (t1 > tMin) tMin = t1;
            if (t2 < tMax) tMax = t2;
            if (tMin > tMax || tMax < 0.0f) return false;
        } else {
            if (-e - box.halfExtents[i] > 0.0f || -e + box.halfExtents[i] < 0.0f) return false;
        }
    }
    tOut = (tMin > 0.0f) ? tMin : tMax;
    return tOut >= 0.0f;
}

} // namespace sim

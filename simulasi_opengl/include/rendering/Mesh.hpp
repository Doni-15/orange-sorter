#pragma once
#include <GL/glew.h>
#include <glm/glm.hpp>
#include <vector>
#include <memory>

namespace sim {

struct SolidVertex {
    glm::vec3 pos;
    glm::vec3 normal;
};

struct LineVertex {
    glm::vec3 pos;
    glm::vec4 color;
};

class Mesh {
public:
    Mesh() = default;
    ~Mesh();
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    Mesh(Mesh&& o) noexcept;
    Mesh& operator=(Mesh&& o) noexcept;

    void upload(const std::vector<SolidVertex>& verts,
                const std::vector<unsigned int>& indices,
                const std::vector<glm::vec3>& edgeLines = {});

    void drawSolid() const;
    void drawEdges() const;
    bool hasEdges() const { return edgeVertCount_ > 0; }
    glm::vec3 localMin() const { return bmin_; }
    glm::vec3 localMax() const { return bmax_; }
    glm::vec3 localHalfExtents() const { return 0.5f * (bmax_ - bmin_); }
    glm::vec3 localCenter() const { return 0.5f * (bmax_ + bmin_); }

private:
    GLuint vao_ = 0, vbo_ = 0, ebo_ = 0;
    GLsizei indexCount_ = 0;
    GLuint edgeVao_ = 0, edgeVbo_ = 0;
    GLsizei edgeVertCount_ = 0;
    glm::vec3 bmin_{0.0f}, bmax_{0.0f};
};

// Dynamic Line Batch for grid, axes, dimensions, sensor cones, swept envelopes, colliders, explode guides
class LineBatch {
public:
    LineBatch() = default;
    ~LineBatch();
    LineBatch(const LineBatch&) = delete;
    LineBatch& operator=(const LineBatch&) = delete;

    void clear() { verts_.clear(); }
    void addLine(const glm::vec3& a, const glm::vec3& b, const glm::vec4& col);
    void addBoxWire(const glm::vec3& center, const glm::vec3& halfExt, const glm::mat3& axes, const glm::vec4& col);
    void addCircle(const glm::vec3& center, const glm::vec3& uAxis, const glm::vec3& vAxis, float radius, int segs, const glm::vec4& col);
    void addArrow(const glm::vec3& a, const glm::vec3& b, const glm::vec4& col, float headLen = 10.0f);
    void uploadAndDraw() const;
    bool empty() const { return verts_.empty(); }

private:
    std::vector<LineVertex> verts_;
    mutable GLuint vao_ = 0, vbo_ = 0;
    mutable size_t capacity_ = 0;
};

namespace MeshFactory {
    std::shared_ptr<Mesh> createBox(float wX, float dY, float hZ);
    // Trapezoid spanning X in [-t/2..t/2], Y in [0..lenY], Z in [0..hFront] at Y=0 to [0..hRear] at Y=lenY
    std::shared_ptr<Mesh> createTrapezoidY(float thickX, float lenY, float hFront, float hRear);
    // V-Cradle spanning X in [-w/2..w/2], Y in [-t/2..t/2], Z in [0..h] with semicircular cut of radius R centered at (0, centerZ)
    std::shared_ptr<Mesh> createVCradle(float wX, float thickY, float hZ, float cutRadius, float cutCenterZ, int arcSegs = 28);
    // TRUE HOLLOW PVC PIPE along local +Y in [0..lenY], centered at (X=0, Z=0), with real EC-01 upper-right & side cutouts!
    std::shared_ptr<Mesh> createHollowPVC(float rIn, float rOut, float lenY,
                                          float ySensLocal, float hcCutLen, float hcCutArcW,
                                          float hcCutAngleFromTopDeg,
                                          float sideAngDeg, float sideCutW, float sideCutH);
    // TRUE 5-WALL HOLLOW OPEN-TOP BIN centered in X/Y, bottom at Z=0, top at Z=outerH
    std::shared_ptr<Mesh> createHollowBin(float outerW, float outerD, float outerH, float wallT);
    // Cylinder along axis ('X', 'Y', or 'Z'), centered at origin
    std::shared_ptr<Mesh> createCylinder(float radius, float length, int segs = 24, char axis = 'Z');
    // Hollow collar block (sizeX x sizeY x thickZ) with circular center bore of radius boreR
    std::shared_ptr<Mesh> createCollarBlock(float sizeX, float sizeY, float thickZ, float boreR, int segs = 24);
    // L-Bracket: vertical leg along +Z (legZ), horizontal leg along +X (legX), extruded in Y (width)
    std::shared_ptr<Mesh> createLBracket(float legX, float legZ, float widthY, float thick);
    // Semicircular 4" PVC U-Clamp arch around +Y pipe, feet extending in ±X
    std::shared_ptr<Mesh> createUClamp(float rPipe, float bandW, float bandT, float footLen, int segs = 24);
    // S1 Boom Paddle with 3 lightening cutouts: X in [-len..0], Y in [-t/2..t/2], Z in [0..height] (blade ABOVE shaft!)
    std::shared_ptr<Mesh> createLightenedBoom(float len, float height, float thick);
    // Smooth Sphere / Oblate Orange centered at origin
    std::shared_ptr<Mesh> createOblateSphere(float rx, float ry, float rz, int latSegs = 20, int lonSegs = 28);
    // 3D Tube Cable following polyline points
    std::shared_ptr<Mesh> createCableTube(const std::vector<glm::vec3>& pts, float radius, int radialSegs = 10);
}

} // namespace sim

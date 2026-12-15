#include "rendering/Mesh.hpp"
#include "core/MathUtils.hpp"
#include <algorithm>
#include <cmath>

namespace sim {

Mesh::~Mesh() {
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (ebo_) glDeleteBuffers(1, &ebo_);
    if (edgeVao_) glDeleteVertexArrays(1, &edgeVao_);
    if (edgeVbo_) glDeleteBuffers(1, &edgeVbo_);
}

Mesh::Mesh(Mesh&& o) noexcept
    : vao_(o.vao_), vbo_(o.vbo_), ebo_(o.ebo_), indexCount_(o.indexCount_),
      edgeVao_(o.edgeVao_), edgeVbo_(o.edgeVbo_), edgeVertCount_(o.edgeVertCount_),
      bmin_(o.bmin_), bmax_(o.bmax_) {
    o.vao_ = o.vbo_ = o.ebo_ = o.edgeVao_ = o.edgeVbo_ = 0;
    o.indexCount_ = o.edgeVertCount_ = 0;
}

Mesh& Mesh::operator=(Mesh&& o) noexcept {
    if (this != &o) {
        this->~Mesh();
        new (this) Mesh(std::move(o));
    }
    return *this;
}

void Mesh::upload(const std::vector<SolidVertex>& verts,
                  const std::vector<unsigned int>& indices,
                  const std::vector<glm::vec3>& edgeLines) {
    if (!verts.empty()) {
        bmin_ = bmax_ = verts[0].pos;
        for (const auto& v : verts) {
            bmin_ = glm::min(bmin_, v.pos);
            bmax_ = glm::max(bmax_, v.pos);
        }
    }
    if (!vao_) glGenVertexArrays(1, &vao_);
    if (!vbo_) glGenBuffers(1, &vbo_);
    if (!ebo_) glGenBuffers(1, &ebo_);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(SolidVertex), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), indices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SolidVertex), (void*)offsetof(SolidVertex, pos));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SolidVertex), (void*)offsetof(SolidVertex, normal));
    glBindVertexArray(0);
    indexCount_ = static_cast<GLsizei>(indices.size());

    if (!edgeLines.empty()) {
        if (!edgeVao_) glGenVertexArrays(1, &edgeVao_);
        if (!edgeVbo_) glGenBuffers(1, &edgeVbo_);
        std::vector<LineVertex> lv;
        lv.reserve(edgeLines.size());
        for (const auto& p : edgeLines) lv.push_back({p, glm::vec4(0.12f, 0.16f, 0.22f, 0.85f)});
        glBindVertexArray(edgeVao_);
        glBindBuffer(GL_ARRAY_BUFFER, edgeVbo_);
        glBufferData(GL_ARRAY_BUFFER, lv.size() * sizeof(LineVertex), lv.data(), GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), (void*)offsetof(LineVertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(LineVertex), (void*)offsetof(LineVertex, color));
        glBindVertexArray(0);
        edgeVertCount_ = static_cast<GLsizei>(lv.size());
    }
}

void Mesh::drawSolid() const {
    if (!vao_ || indexCount_ == 0) return;
    glBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);
}

void Mesh::drawEdges() const {
    if (!edgeVao_ || edgeVertCount_ == 0) return;
    glBindVertexArray(edgeVao_);
    glDrawArrays(GL_LINES, 0, edgeVertCount_);
    glBindVertexArray(0);
}

// =========================================================================
// LineBatch
// =========================================================================
LineBatch::~LineBatch() {
    if (vao_) glDeleteVertexArrays(1, &vao_);
    if (vbo_) glDeleteBuffers(1, &vbo_);
}

void LineBatch::addLine(const glm::vec3& a, const glm::vec3& b, const glm::vec4& col) {
    verts_.push_back({a, col});
    verts_.push_back({b, col});
}

void LineBatch::addBoxWire(const glm::vec3& c, const glm::vec3& h, const glm::mat3& ax, const glm::vec4& col) {
    glm::vec3 pts[8];
    int idx = 0;
    for (int sz = -1; sz <= 1; sz += 2)
      for (int sy = -1; sy <= 1; sy += 2)
        for (int sx = -1; sx <= 1; sx += 2)
          pts[idx++] = c + ax[0]*(sx*h.x) + ax[1]*(sy*h.y) + ax[2]*(sz*h.z);
    const int e[12][2] = {{0,1},{1,3},{3,2},{2,0},{4,5},{5,7},{7,6},{6,4},{0,4},{1,5},{2,6},{3,7}};
    for (auto& p : e) addLine(pts[p[0]], pts[p[1]], col);
}

void LineBatch::addCircle(const glm::vec3& c, const glm::vec3& u, const glm::vec3& v, float r, int segs, const glm::vec4& col) {
    for (int i = 0; i < segs; ++i) {
        float a0 = 2.0f * kPi * i / segs;
        float a1 = 2.0f * kPi * (i + 1) / segs;
        addLine(c + (u * std::cos(a0) + v * std::sin(a0)) * r,
                c + (u * std::cos(a1) + v * std::sin(a1)) * r, col);
    }
}

void LineBatch::addArrow(const glm::vec3& a, const glm::vec3& b, const glm::vec4& col, float headLen) {
    addLine(a, b, col);
    glm::vec3 d = b - a;
    float len = glm::length(d);
    if (len < 1e-4f) return;
    d /= len;
    glm::vec3 up = (std::fabs(d.z) < 0.9f) ? glm::vec3(0,0,1) : glm::vec3(1,0,0);
    glm::vec3 s1 = glm::normalize(glm::cross(d, up));
    glm::vec3 s2 = glm::cross(d, s1);
    float hl = std::min(headLen, len * 0.35f);
    addLine(b, b - d*hl + s1*(hl*0.4f), col);
    addLine(b, b - d*hl - s1*(hl*0.4f), col);
    addLine(b, b - d*hl + s2*(hl*0.4f), col);
    addLine(b, b - d*hl - s2*(hl*0.4f), col);
}

void LineBatch::uploadAndDraw() const {
    if (verts_.empty()) return;
    if (!vao_) {
        glGenVertexArrays(1, &vao_);
        glGenBuffers(1, &vbo_);
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), (void*)offsetof(LineVertex, pos));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(LineVertex), (void*)offsetof(LineVertex, color));
    } else {
        glBindVertexArray(vao_);
        glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    }
    if (verts_.size() > capacity_) {
        capacity_ = std::max(verts_.size(), capacity_ * 2 + 256);
        glBufferData(GL_ARRAY_BUFFER, capacity_ * sizeof(LineVertex), nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, verts_.size() * sizeof(LineVertex), verts_.data());
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(verts_.size()));
    glBindVertexArray(0);
}

// =========================================================================
// Procedural CAD Mesh Helpers
// =========================================================================
namespace {

void addQuad(std::vector<SolidVertex>& v, std::vector<unsigned int>& idx,
             const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3,
             const glm::vec3& n) {
    unsigned int base = static_cast<unsigned int>(v.size());
    v.push_back({p0, n}); v.push_back({p1, n}); v.push_back({p2, n}); v.push_back({p3, n});
    idx.push_back(base); idx.push_back(base+1); idx.push_back(base+2);
    idx.push_back(base); idx.push_back(base+2); idx.push_back(base+3);
}

void addBoxPart(std::vector<SolidVertex>& v, std::vector<unsigned int>& idx, std::vector<glm::vec3>& edges,
                const glm::vec3& mn, const glm::vec3& mx) {
    glm::vec3 p[8] = {
        {mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mn.x, mx.y, mn.z},
        {mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}
    };
    addQuad(v, idx, p[4], p[5], p[6], p[7], { 0, 0, 1});
    addQuad(v, idx, p[0], p[3], p[2], p[1], { 0, 0,-1});
    addQuad(v, idx, p[0], p[1], p[5], p[4], { 0,-1, 0});
    addQuad(v, idx, p[2], p[3], p[7], p[6], { 0, 1, 0});
    addQuad(v, idx, p[1], p[2], p[6], p[5], { 1, 0, 0});
    addQuad(v, idx, p[3], p[0], p[4], p[7], {-1, 0, 0});
    const int e[12][2] = {{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}};
    for (auto& pr : e) { edges.push_back(p[pr[0]]); edges.push_back(p[pr[1]]); }
}

} // namespace

namespace MeshFactory {

std::shared_ptr<Mesh> createBox(float wX, float dY, float hZ) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    addBoxPart(v, idx, ed, {-wX*0.5f, -dY*0.5f, -hZ*0.5f}, {wX*0.5f, dY*0.5f, hZ*0.5f});
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createTrapezoidY(float thickX, float lenY, float hFront, float hRear) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hx = thickX * 0.5f;
    glm::vec3 p[8] = {
        {-hx, 0,    0},      { hx, 0,    0},      { hx, lenY, 0},     {-hx, lenY, 0},
        {-hx, 0,    hFront}, { hx, 0,    hFront}, { hx, lenY, hRear}, {-hx, lenY, hRear}
    };
    glm::vec3 topN = glm::normalize(glm::cross(p[5] - p[4], p[7] - p[4]));
    addQuad(v, idx, p[4], p[5], p[6], p[7], topN);
    addQuad(v, idx, p[0], p[3], p[2], p[1], {0, 0,-1});
    addQuad(v, idx, p[0], p[1], p[5], p[4], {0,-1, 0});
    addQuad(v, idx, p[2], p[3], p[7], p[6], {0, 1, 0});
    addQuad(v, idx, p[1], p[2], p[6], p[5], {1, 0, 0});
    addQuad(v, idx, p[3], p[0], p[4], p[7], {-1,0, 0});
    const int e[12][2] = {{0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7}};
    for (auto& pr : e) { ed.push_back(p[pr[0]]); ed.push_back(p[pr[1]]); }
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createVCradle(float wX, float thickY, float hZ, float cutRadius, float cutCenterZ, int arcSegs) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hw = wX * 0.5f, hy = thickY * 0.5f;
    // Sample X across [-hw .. +hw] and compute top profile Z(x) = min(hZ, cutCenterZ - sqrt(R^2 - x^2)) where |x| < R
    std::vector<float> xs;
    xs.push_back(-hw);
    float xArcMax = std::min(hw - 4.0f, std::sqrt(std::max(1.0f, cutRadius*cutRadius - (cutCenterZ - hZ)*(cutCenterZ - hZ))));
    for (int i = 0; i <= arcSegs; ++i) {
        float t = static_cast<float>(i) / arcSegs;
        xs.push_back(-xArcMax + t * (2.0f * xArcMax));
    }
    xs.push_back(hw);

    auto topZ = [&](float x) {
        if (std::fabs(x) < cutRadius) {
            float zc = cutCenterZ - std::sqrt(std::max(0.0f, cutRadius*cutRadius - x*x));
            return std::clamp(zc, 6.0f, hZ);
        }
        return hZ;
    };

    for (size_t i = 0; i + 1 < xs.size(); ++i) {
        float x0 = xs[i], x1 = xs[i+1];
        float z0 = topZ(x0), z1 = topZ(x1);
        // Front face (-Y)
        addQuad(v, idx, {x0,-hy,0}, {x1,-hy,0}, {x1,-hy,z1}, {x0,-hy,z0}, {0,-1,0});
        // Rear face (+Y)
        addQuad(v, idx, {x1, hy,0}, {x0, hy,0}, {x0, hy,z0}, {x1, hy,z1}, {0, 1,0});
        // Bottom face (-Z)
        addQuad(v, idx, {x0, hy,0}, {x1, hy,0}, {x1,-hy,0}, {x0,-hy,0}, {0, 0,-1});
        // Top curved/flat face
        glm::vec3 tdir = glm::normalize(glm::vec3(x1 - x0, 0.0f, z1 - z0));
        glm::vec3 tn   = glm::vec3(-tdir.z, 0.0f, tdir.x);
        addQuad(v, idx, {x0,-hy,z0}, {x1,-hy,z1}, {x1, hy,z1}, {x0, hy,z0}, tn);
        ed.push_back({x0,-hy,z0}); ed.push_back({x1,-hy,z1});
        ed.push_back({x0, hy,z0}); ed.push_back({x1, hy,z1});
    }
    // Left & right vertical caps
    addQuad(v, idx, {-hw, hy,0}, {-hw,-hy,0}, {-hw,-hy,hZ}, {-hw, hy,hZ}, {-1,0,0});
    addQuad(v, idx, { hw,-hy,0}, { hw, hy,0}, { hw, hy,hZ}, { hw,-hy,hZ}, { 1,0,0});
    ed.push_back({-hw,-hy,0}); ed.push_back({hw,-hy,0});
    ed.push_back({-hw, hy,0}); ed.push_back({hw, hy,0});
    ed.push_back({-hw,-hy,0}); ed.push_back({-hw,-hy,hZ});
    ed.push_back({ hw,-hy,0}); ed.push_back({ hw,-hy,hZ});

    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createHollowPVC(float rIn, float rOut, float lenY,
                                      float ySensLocal, float hcCutLen, float hcCutArcW,
                                      float hcCutAngleFromTopDeg,
                                      float sideAngDeg, float sideCutW, float sideCutH) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    const int nTheta = 72;
    const int nY     = 38;
    // Angle convention: phi = 0 at TOP (+Z), +90° at RIGHT (+X), 180° at BOTTOM (-Z), -90° at LEFT (-X)
    // EC-01 HC-SR04 cutout centered at +hcCutAngleFromTopDeg (+67.8° Upper-Right!), arc width hcCutArcW (74 mm)
    float hcCenterPhi = hcCutAngleFromTopDeg * kDeg2Rad;
    float hcHalfPhi   = (hcCutArcW * 0.5f) / rOut;
    // Left 60° from bottom -> bottom is -Z (phi = -180°), 60° up on LEFT (-X) -> phi = -120°!
    float sideCenterPhi = (-180.0f + sideAngDeg) * kDeg2Rad;
    float sideHalfPhi   = (sideCutH * 0.5f) / rOut;

    auto isCutout = [&](float phi, float y) -> bool {
        while (phi >  kPi) phi -= 2.0f * kPi;
        while (phi < -kPi) phi += 2.0f * kPi;
        float dHc = phi - hcCenterPhi;
        while (dHc >  kPi) dHc -= 2.0f * kPi;
        while (dHc < -kPi) dHc += 2.0f * kPi;
        bool inHc = (std::fabs(dHc) < hcHalfPhi) && (std::fabs(y - ySensLocal) < hcCutLen * 0.5f);

        float dSide = phi - sideCenterPhi;
        while (dSide >  kPi) dSide -= 2.0f * kPi;
        while (dSide < -kPi) dSide += 2.0f * kPi;
        bool inSide = (std::fabs(dSide) < sideHalfPhi) && (std::fabs(y - ySensLocal) < sideCutW * 0.5f);
        return inHc || inSide;
    };

    auto ptCyl = [](float r, float phi, float y) {
        return glm::vec3(r * std::sin(phi), y, r * std::cos(phi));
    };

    std::vector<std::vector<bool>> solid(nY, std::vector<bool>(nTheta, true));
    for (int j = 0; j < nY; ++j) {
        float ym = (j + 0.5f) * lenY / nY;
        for (int i = 0; i < nTheta; ++i) {
            float pm = -kPi + (i + 0.5f) * 2.0f * kPi / nTheta;
            solid[j][i] = !isCutout(pm, ym);
        }
    }

    for (int j = 0; j < nY; ++j) {
        float y0 = j * lenY / nY;
        float y1 = (j + 1) * lenY / nY;
        for (int i = 0; i < nTheta; ++i) {
            if (!solid[j][i]) continue;
            float p0 = -kPi + i * 2.0f * kPi / nTheta;
            float p1 = -kPi + (i + 1) * 2.0f * kPi / nTheta;
            float pm = 0.5f * (p0 + p1);
            glm::vec3 nOut(std::sin(pm), 0.0f, std::cos(pm));
            glm::vec3 nIn = -nOut;

            // Smooth 15° front exit chamfer on bottom inner lip (j==0 & bottom arc)
            float rInFront = rIn;
            if (j == 0 && std::cos(pm) < -0.5f) rInFront = rIn + 1.8f;

            glm::vec3 o00 = ptCyl(rOut, p0, y0), o10 = ptCyl(rOut, p1, y0);
            glm::vec3 o11 = ptCyl(rOut, p1, y1), o01 = ptCyl(rOut, p0, y1);
            glm::vec3 i00 = ptCyl(rInFront, p0, y0), i10 = ptCyl(rInFront, p1, y0);
            glm::vec3 i11 = ptCyl(rIn, p1, y1), i01 = ptCyl(rIn, p0, y1);

            // Outer cylindrical shell
            addQuad(v, idx, o00, o10, o11, o01, nOut);
            // Inner hollow bore shell (opposite winding so inside is brightly lit!)
            addQuad(v, idx, i10, i00, i01, i11, nIn);

            // Front end ring or cutout front edge (-Y)
            if (j == 0 || !solid[j - 1][i]) {
                addQuad(v, idx, o00, i00, i10, o10, {0, -1, 0});
                ed.push_back(o00); ed.push_back(o10);
                ed.push_back(i00); ed.push_back(i10);
            }
            // Rear end ring or cutout rear edge (+Y)
            if (j == nY - 1 || !solid[j + 1][i]) {
                addQuad(v, idx, o11, i11, i01, o01, {0, 1, 0});
                ed.push_back(o01); ed.push_back(o11);
                ed.push_back(i01); ed.push_back(i11);
            }
            // Cutout circumferential wall thickness rims
            int iPrev = (i - 1 + nTheta) % nTheta;
            int iNext = (i + 1) % nTheta;
            if (!solid[j][iPrev]) {
                glm::vec3 nt(-std::cos(p0), 0.0f, std::sin(p0));
                addQuad(v, idx, o00, o01, i01, i00, nt);
                ed.push_back(o00); ed.push_back(o01);
            }
            if (!solid[j][iNext]) {
                glm::vec3 nt(std::cos(p1), 0.0f, -std::sin(p1));
                addQuad(v, idx, i10, i11, o11, o10, nt);
                ed.push_back(o10); ed.push_back(o11);
            }
        }
    }
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createHollowBin(float outerW, float outerD, float outerH, float wallT) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hw = outerW * 0.5f, hd = outerD * 0.5f, t = wallT;
    // Bottom slab
    addBoxPart(v, idx, ed, {-hw, -hd, 0.0f}, {hw, hd, t});
    // Left wall (-X)
    addBoxPart(v, idx, ed, {-hw, -hd, t}, {-hw + t, hd, outerH});
    // Right wall (+X)
    addBoxPart(v, idx, ed, {hw - t, -hd, t}, {hw, hd, outerH});
    // Front wall (-Y)
    addBoxPart(v, idx, ed, {-hw + t, -hd, t}, {hw - t, -hd + t, outerH});
    // Rear wall (+Y)
    addBoxPart(v, idx, ed, {-hw + t, hd - t, t}, {hw - t, hd, outerH});
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createCylinder(float radius, float length, int segs, char axis) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hl = length * 0.5f;
    auto mapPt = [&](float c, float s, float a) -> glm::vec3 {
        if (axis == 'X') return {a, c, s};
        if (axis == 'Y') return {c, a, s};
        return {c, s, a};
    };
    glm::vec3 capNPos = mapPt(0, 0, 1), capNNeg = mapPt(0, 0, -1);
    for (int i = 0; i < segs; ++i) {
        float a0 = 2.0f * kPi * i / segs, a1 = 2.0f * kPi * (i + 1) / segs;
        float am = 0.5f * (a0 + a1);
        glm::vec3 p0 = mapPt(radius*std::cos(a0), radius*std::sin(a0), -hl);
        glm::vec3 p1 = mapPt(radius*std::cos(a1), radius*std::sin(a1), -hl);
        glm::vec3 p2 = mapPt(radius*std::cos(a1), radius*std::sin(a1),  hl);
        glm::vec3 p3 = mapPt(radius*std::cos(a0), radius*std::sin(a0),  hl);
        glm::vec3 n  = glm::normalize(mapPt(std::cos(am), std::sin(am), 0));
        addQuad(v, idx, p0, p1, p2, p3, n);
        // Caps
        unsigned int b = static_cast<unsigned int>(v.size());
        v.push_back({mapPt(0,0, hl), capNPos}); v.push_back({p3, capNPos}); v.push_back({p2, capNPos});
        idx.push_back(b); idx.push_back(b+1); idx.push_back(b+2);
        b = static_cast<unsigned int>(v.size());
        v.push_back({mapPt(0,0,-hl), capNNeg}); v.push_back({p1, capNNeg}); v.push_back({p0, capNNeg});
        idx.push_back(b); idx.push_back(b+1); idx.push_back(b+2);
        ed.push_back(p0); ed.push_back(p1);
        ed.push_back(p3); ed.push_back(p2);
    }
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createCollarBlock(float sizeX, float sizeY, float thickZ, float boreR, int segs) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hx = sizeX * 0.5f, hy = sizeY * 0.5f, hz = thickZ * 0.5f;
    // Build ring from boreR to square boundary around 0..2pi
    auto sqPt = [&](float ang) {
        float c = std::cos(ang), s = std::sin(ang);
        float tx = (std::fabs(c) > 1e-5f) ? hx / std::fabs(c) : 1e9f;
        float ty = (std::fabs(s) > 1e-5f) ? hy / std::fabs(s) : 1e9f;
        float t = std::min(tx, ty);
        return glm::vec2(c * t, s * t);
    };
    for (int i = 0; i < segs; ++i) {
        float a0 = 2.0f * kPi * i / segs, a1 = 2.0f * kPi * (i + 1) / segs;
        float am = 0.5f * (a0 + a1);
        glm::vec2 o0 = sqPt(a0), o1 = sqPt(a1);
        glm::vec2 in0(boreR*std::cos(a0), boreR*std::sin(a0));
        glm::vec2 in1(boreR*std::cos(a1), boreR*std::sin(a1));
        addQuad(v, idx, {in0.x,in0.y, hz}, {o0.x,o0.y, hz}, {o1.x,o1.y, hz}, {in1.x,in1.y, hz}, {0,0, 1});
        addQuad(v, idx, {o0.x,o0.y,-hz}, {in0.x,in0.y,-hz}, {in1.x,in1.y,-hz}, {o1.x,o1.y,-hz}, {0,0,-1});
        glm::vec3 nIn(-std::cos(am), -std::sin(am), 0);
        addQuad(v, idx, {in1.x,in1.y,-hz}, {in0.x,in0.y,-hz}, {in0.x,in0.y, hz}, {in1.x,in1.y, hz}, nIn);
        glm::vec3 oDir = glm::normalize(glm::vec3(o1.x - o0.x, o1.y - o0.y, 0));
        glm::vec3 nOut(oDir.y, -oDir.x, 0);
        addQuad(v, idx, {o0.x,o0.y,-hz}, {o1.x,o1.y,-hz}, {o1.x,o1.y, hz}, {o0.x,o0.y, hz}, nOut);
        ed.push_back({in0.x,in0.y, hz}); ed.push_back({in1.x,in1.y, hz});
    }
    ed.push_back({-hx,-hy, hz}); ed.push_back({ hx,-hy, hz});
    ed.push_back({ hx,-hy, hz}); ed.push_back({ hx, hy, hz});
    ed.push_back({ hx, hy, hz}); ed.push_back({-hx, hy, hz});
    ed.push_back({-hx, hy, hz}); ed.push_back({-hx,-hy, hz});
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createLBracket(float legX, float legZ, float widthY, float thick) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hy = widthY * 0.5f;
    addBoxPart(v, idx, ed, {0, -hy, 0}, {legX, hy, thick});
    addBoxPart(v, idx, ed, {0, -hy, thick}, {thick, hy, legZ});
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createUClamp(float rPipe, float bandW, float bandT, float footLen, int segs) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hy = bandW * 0.5f;
    float rOut = rPipe + bandT;
    // Semicircle from left (-X, Z=0) over top (+Z) to right (+X, Z=0)
    for (int i = 0; i < segs; ++i) {
        float a0 = kPi * i / segs, a1 = kPi * (i + 1) / segs;
        float am = 0.5f * (a0 + a1);
        float c0 = -std::cos(a0), s0 = std::sin(a0);
        float c1 = -std::cos(a1), s1 = std::sin(a1);
        glm::vec3 nOut(-std::cos(am), 0, std::sin(am));
        glm::vec3 o00(rOut*c0,-hy,rOut*s0), o10(rOut*c1,-hy,rOut*s1), o11(rOut*c1,hy,rOut*s1), o01(rOut*c0,hy,rOut*s0);
        glm::vec3 i00(rPipe*c0,-hy,rPipe*s0), i10(rPipe*c1,-hy,rPipe*s1), i11(rPipe*c1,hy,rPipe*s1), i01(rPipe*c0,hy,rPipe*s0);
        addQuad(v, idx, o00, o10, o11, o01, nOut);
        addQuad(v, idx, i10, i00, i01, i11, -nOut);
        addQuad(v, idx, o00, i00, i10, o10, {0,-1,0});
        addQuad(v, idx, o11, i11, i01, o01, {0, 1,0});
        ed.push_back(o00); ed.push_back(o10);
    }
    // Left & right bolt feet resting on deck
    addBoxPart(v, idx, ed, {-rOut - footLen, -hy, 0}, {-rPipe, hy, bandT});
    addBoxPart(v, idx, ed, { rPipe, -hy, 0}, { rOut + footLen, hy, bandT});
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createLightenedBoom(float len, float height, float thick) {
    // Blade spans X in [-len..0], Y in [-t/2..t/2], Z in [0..height] (ABOVE shaft!)
    // Built from top rail, bottom rail, and 4 vertical ribs leaving 3 true open lightening windows!
    std::vector<SolidVertex> v; std::vector<unsigned int> idx; std::vector<glm::vec3> ed;
    float hy = thick * 0.5f;
    float rail = 8.0f;
    addBoxPart(v, idx, ed, {-len, -hy, 0.0f},         {0.0f, hy, rail});          // bottom rail
    addBoxPart(v, idx, ed, {-len, -hy, height - rail},{0.0f, hy, height});        // top rail
    const float ribs[4][2] = {{-len, -len+16.0f}, {-86.0f, -74.0f}, {-54.0f, -42.0f}, {-22.0f, 0.0f}};
    for (auto& r : ribs) addBoxPart(v, idx, ed, {r[0], -hy, rail}, {r[1], hy, height - rail});
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, ed);
    return m;
}

std::shared_ptr<Mesh> createOblateSphere(float rx, float ry, float rz, int latSegs, int lonSegs) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx;
    for (int i = 0; i <= latSegs; ++i) {
        float theta = kPi * i / latSegs;
        float st = std::sin(theta), ct = std::cos(theta);
        for (int j = 0; j <= lonSegs; ++j) {
            float phi = 2.0f * kPi * j / lonSegs;
            float sp = std::sin(phi), cp = std::cos(phi);
            glm::vec3 p(rx * st * cp, ry * st * sp, rz * ct);
            glm::vec3 n = glm::normalize(glm::vec3(st * cp / rx, st * sp / ry, ct / rz));
            v.push_back({p, n});
        }
    }
    int stride = lonSegs + 1;
    for (int i = 0; i < latSegs; ++i) {
        for (int j = 0; j < lonSegs; ++j) {
            unsigned int a = i * stride + j;
            unsigned int b = (i + 1) * stride + j;
            idx.push_back(a); idx.push_back(b); idx.push_back(a + 1);
            idx.push_back(b); idx.push_back(b + 1); idx.push_back(a + 1);
        }
    }
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, {});
    return m;
}

std::shared_ptr<Mesh> createCableTube(const std::vector<glm::vec3>& pts, float radius, int radialSegs) {
    std::vector<SolidVertex> v; std::vector<unsigned int> idx;
    if (pts.size() < 2) {
        auto m = std::make_shared<Mesh>();
        return m;
    }
    std::vector<std::vector<glm::vec3>> rings;
    for (size_t k = 0; k < pts.size(); ++k) {
        glm::vec3 t = (k == 0) ? (pts[1] - pts[0])
                    : (k + 1 == pts.size() ? (pts[k] - pts[k-1]) : (pts[k+1] - pts[k-1]));
        if (glm::length(t) < 1e-5f) t = {0, 1, 0};
        t = glm::normalize(t);
        glm::vec3 ref = (std::fabs(t.z) < 0.9f) ? glm::vec3(0,0,1) : glm::vec3(1,0,0);
        glm::vec3 u = glm::normalize(glm::cross(t, ref));
        glm::vec3 w = glm::cross(t, u);
        std::vector<glm::vec3> ring(radialSegs);
        for (int i = 0; i < radialSegs; ++i) {
            float a = 2.0f * kPi * i / radialSegs;
            ring[i] = pts[k] + (u * std::cos(a) + w * std::sin(a)) * radius;
        }
        rings.push_back(std::move(ring));
    }
    for (size_t k = 0; k + 1 < rings.size(); ++k) {
        for (int i = 0; i < radialSegs; ++i) {
            int i1 = (i + 1) % radialSegs;
            glm::vec3 p0 = rings[k][i], p1 = rings[k][i1], p2 = rings[k+1][i1], p3 = rings[k+1][i];
            glm::vec3 n = glm::normalize(glm::cross(p1 - p0, p3 - p0));
            addQuad(v, idx, p0, p1, p2, p3, n);
        }
    }
    auto m = std::make_shared<Mesh>();
    m->upload(v, idx, {});
    return m;
}

} // namespace MeshFactory
} // namespace sim

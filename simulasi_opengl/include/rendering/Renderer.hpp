#pragma once
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include "rendering/Shader.hpp"
#include "rendering/Mesh.hpp"

namespace sim {

enum class RenderMode {
    SolidEdges = 0,
    Solid      = 1,
    Wireframe  = 2,
    XRay       = 3
};

struct ClipPlanes {
    bool  enableX = false, flipX = false;
    float valX    = 245.0f;
    bool  enableY = false, flipY = false;
    float valY    = 398.0f;
    bool  enableZ = false, flipZ = false;
    float valZ    = 175.0f;
};

struct DrawItem {
    const Mesh* mesh = nullptr;
    glm::mat4   model{1.0f};
    glm::vec3   color{0.7f};
    float       alpha = 1.0f;
    float       shininess = 32.0f;
    float       spec = 0.3f;
    int         highlightMode = 0; // 0=none, 1=selected, 2=active assembly, 3=clash
    bool        drawEdges = true;
};

class Renderer {
public:
    bool init(const std::string& shaderDir, std::string& errOut);

    void beginFrame(int fbW, int fbH);
    void renderScene(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                     const std::vector<DrawItem>& items,
                     const LineBatch& overlayLines,
                     const LineBatch& clippedLines,
                     RenderMode mode,
                     const ClipPlanes& clip,
                     bool showGrid,
                     bool showAxes);

    bool saveFramebufferPNG(const std::string& outPath, int fbW, int fbH) const;

private:
    Shader solidShader_;
    Shader lineShader_;
    LineBatch gridBatch_;
    LineBatch axesBatch_;
    std::shared_ptr<Mesh> groundPlane_;

    void applyClipUniforms(const Shader& sh, const ClipPlanes& clip) const;
    void buildGridAndAxes();
};

} // namespace sim

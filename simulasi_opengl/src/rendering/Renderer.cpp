#include "rendering/Renderer.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace sim {

bool Renderer::init(const std::string& shaderDir, std::string& errOut) {
    if (!solidShader_.loadFiles(shaderDir + "/cad_solid.vert", shaderDir + "/cad_solid.frag", errOut)) return false;
    if (!lineShader_.loadFiles(shaderDir + "/line_overlay.vert", shaderDir + "/line_overlay.frag", errOut)) return false;
    buildGridAndAxes();
    groundPlane_ = MeshFactory::createBox(1600.0f, 1600.0f, 2.0f);
    return true;
}

void Renderer::buildGridAndAxes() {
    gridBatch_.clear();
    // 50 mm CAD grid on tabletop plane Z = 0.0 mm around machine (X: -200..700, Y: -250..750)
    for (int x = -200; x <= 700; x += 50) {
        bool major = (x % 100 == 0);
        glm::vec4 col = major ? glm::vec4(0.62f, 0.67f, 0.74f, 0.75f) : glm::vec4(0.75f, 0.79f, 0.84f, 0.45f);
        gridBatch_.addLine({(float)x, -250.0f, 0.2f}, {(float)x, 750.0f, 0.2f}, col);
    }
    for (int y = -250; y <= 750; y += 50) {
        bool major = (y % 100 == 0);
        glm::vec4 col = major ? glm::vec4(0.62f, 0.67f, 0.74f, 0.75f) : glm::vec4(0.75f, 0.79f, 0.84f, 0.45f);
        gridBatch_.addLine({-200.0f, (float)y, 0.2f}, {700.0f, (float)y, 0.2f}, col);
    }

    axesBatch_.clear();
    // Origin (0,0,0) RGB triad (120 mm arrows)
    axesBatch_.addArrow({0,0,0.5f}, {120,0,0.5f}, {0.90f, 0.16f, 0.16f, 1.0f}, 12.0f); // +X Red
    axesBatch_.addArrow({0,0,0.5f}, {0,120,0.5f}, {0.14f, 0.72f, 0.24f, 1.0f}, 12.0f); // +Y Green
    axesBatch_.addArrow({0,0,0.5f}, {0,0,120.5f}, {0.16f, 0.44f, 0.94f, 1.0f}, 12.0f); // +Z Blue
}

void Renderer::beginFrame(int fbW, int fbH) {
    glViewport(0, 0, fbW, fbH);
    // Clean FreeCAD / Fusion 360 light engineering studio background
    glClearColor(0.88f, 0.91f, 0.95f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_MULTISAMPLE);
}

void Renderer::applyClipUniforms(const Shader& sh, const ClipPlanes& c) const {
    sh.setInt("uClipXEnable", c.enableX ? 1 : 0);
    sh.setFloat("uClipXVal",  c.valX);
    sh.setInt("uClipXFlip",   c.flipX ? 1 : 0);
    sh.setInt("uClipYEnable", c.enableY ? 1 : 0);
    sh.setFloat("uClipYVal",  c.valY);
    sh.setInt("uClipYFlip",   c.flipY ? 1 : 0);
    sh.setInt("uClipZEnable", c.enableZ ? 1 : 0);
    sh.setFloat("uClipZVal",  c.valZ);
    sh.setInt("uClipZFlip",   c.flipZ ? 1 : 0);
}

void Renderer::renderScene(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                           const std::vector<DrawItem>& items,
                           const LineBatch& overlayLines,
                           const LineBatch& clippedLines,
                           RenderMode mode,
                           const ClipPlanes& clip,
                           bool showGrid,
                           bool showAxes) {
    // 1. Subtle matte tabletop ground plane at Z = -1.2 mm (below grid)
    if (showGrid && groundPlane_) {
        solidShader_.use();
        solidShader_.setMat4("uView", view);
        solidShader_.setMat4("uProj", proj);
        solidShader_.setVec3("uCamPos", camPos);
        ClipPlanes noClip;
        applyClipUniforms(solidShader_, noClip);
        glm::mat4 gm = glm::translate(glm::mat4(1.0f), glm::vec3(245.0f, 250.0f, -1.3f));
        solidShader_.setMat4("uModel", gm);
        solidShader_.setMat3("uNormalMat", glm::mat3(1.0f));
        solidShader_.setVec3("uBaseColor", {0.83f, 0.86f, 0.90f});
        solidShader_.setFloat("uAlpha", 1.0f);
        solidShader_.setFloat("uShininess", 8.0f);
        solidShader_.setFloat("uSpecStrength", 0.05f);
        solidShader_.setInt("uSelected", 0);
        solidShader_.setInt("uXRayMode", 0);
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        groundPlane_->drawSolid();
    }

    // 2. Grid & Coordinate Axes
    lineShader_.use();
    lineShader_.setMat4("uView", view);
    lineShader_.setMat4("uProj", proj);
    lineShader_.setMat4("uModel", glm::mat4(1.0f));
    lineShader_.setInt("uUseUniformColor", 0);
    lineShader_.setInt("uRespectClip", 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (showGrid) { glLineWidth(1.0f); gridBatch_.uploadAndDraw(); }
    if (showAxes) { glLineWidth(2.4f); axesBatch_.uploadAndDraw(); }

    // 3. Partition solid opaque vs transparent items (depth-sort transparent back-to-front!)
    std::vector<const DrawItem*> opaqueItems;
    std::vector<const DrawItem*> transItems;
    opaqueItems.reserve(items.size());
    for (const auto& it : items) {
        if (!it.mesh) continue;
        if (mode == RenderMode::XRay || it.alpha < 0.98f) transItems.push_back(&it);
        else opaqueItems.push_back(&it);
    }
    std::sort(transItems.begin(), transItems.end(), [&](const DrawItem* a, const DrawItem* b) {
        glm::vec3 pa = glm::vec3(a->model * glm::vec4(a->mesh->localCenter(), 1.0f));
        glm::vec3 pb = glm::vec3(b->model * glm::vec4(b->mesh->localCenter(), 1.0f));
        return glm::dot(pa - camPos, pa - camPos) > glm::dot(pb - camPos, pb - camPos);
    });

    solidShader_.use();
    solidShader_.setMat4("uView", view);
    solidShader_.setMat4("uProj", proj);
    solidShader_.setVec3("uCamPos", camPos);
    applyClipUniforms(solidShader_, clip);
    solidShader_.setInt("uXRayMode", mode == RenderMode::XRay ? 1 : 0);

    if (mode == RenderMode::Wireframe) {
        glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    } else {
        glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    }

    // Polygon offset so crisp CAD edge outlines NEVER z-fight with solid faces!
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 1.0f);

    auto drawOneSolid = [&](const DrawItem* it) {
        solidShader_.setMat4("uModel", it->model);
        solidShader_.setMat3("uNormalMat", glm::transpose(glm::inverse(glm::mat3(it->model))));
        solidShader_.setVec3("uBaseColor", it->color);
        solidShader_.setFloat("uAlpha", it->alpha);
        solidShader_.setFloat("uShininess", it->shininess);
        solidShader_.setFloat("uSpecStrength", it->spec);
        solidShader_.setInt("uSelected", it->highlightMode);
        it->mesh->drawSolid();
    };

    // Opaque pass (disable face culling so cross-section clipped interiors render both sides!)
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    for (const auto* it : opaqueItems) drawOneSolid(it);

    // CAD Edge Outlines for opaque parts (SolidEdges mode)
    if (mode == RenderMode::SolidEdges) {
        glDisable(GL_POLYGON_OFFSET_FILL);
        lineShader_.use();
        lineShader_.setMat4("uView", view);
        lineShader_.setMat4("uProj", proj);
        lineShader_.setInt("uUseUniformColor", 1);
        lineShader_.setInt("uRespectClip", 1);
        applyClipUniforms(lineShader_, clip);
        glLineWidth(1.1f);
        for (const auto* it : opaqueItems) {
            if (!it->drawEdges || !it->mesh->hasEdges()) continue;
            lineShader_.setMat4("uModel", it->model);
            glm::vec4 ec = (it->highlightMode == 1) ? glm::vec4(0.05f, 0.35f, 0.95f, 1.0f)
                         : (it->highlightMode == 2 ? glm::vec4(0.05f, 0.65f, 0.20f, 1.0f)
                                                   : glm::vec4(0.14f, 0.18f, 0.25f, 0.72f));
            lineShader_.setVec4("uUniformColor", ec);
            it->mesh->drawEdges();
        }
        glEnable(GL_POLYGON_OFFSET_FILL);
    }

    // Transparent / X-Ray pass
    if (!transItems.empty()) {
        solidShader_.use();
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        for (const auto* it : transItems) drawOneSolid(it);
        glDepthMask(GL_TRUE);

        if (mode == RenderMode::SolidEdges || mode == RenderMode::XRay) {
            lineShader_.use();
            lineShader_.setMat4("uView", view);
            lineShader_.setMat4("uProj", proj);
            lineShader_.setInt("uUseUniformColor", 1);
            lineShader_.setInt("uRespectClip", 1);
            applyClipUniforms(lineShader_, clip);
            glLineWidth(1.0f);
            for (const auto* it : transItems) {
                if (!it->drawEdges || !it->mesh->hasEdges()) continue;
                lineShader_.setMat4("uModel", it->model);
                lineShader_.setVec4("uUniformColor", {0.06f, 0.38f, 0.58f, 0.65f});
                it->mesh->drawEdges();
            }
        }
    }

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_POLYGON_OFFSET_FILL);

    // 4. Clipped Engineering Lines (e.g. sensor beams inside tunnel)
    if (!clippedLines.empty()) {
        lineShader_.use();
        lineShader_.setMat4("uView", view);
        lineShader_.setMat4("uProj", proj);
        lineShader_.setMat4("uModel", glm::mat4(1.0f));
        lineShader_.setInt("uUseUniformColor", 0);
        lineShader_.setInt("uRespectClip", 1);
        applyClipUniforms(lineShader_, clip);
        glEnable(GL_BLEND);
        glLineWidth(1.6f);
        clippedLines.uploadAndDraw();
    }

    // 5. Unclipped Engineering Overlay Lines (dimensions, 2-point ruler, swept envelopes, colliders, explode guides)
    if (!overlayLines.empty()) {
        lineShader_.use();
        lineShader_.setMat4("uView", view);
        lineShader_.setMat4("uProj", proj);
        lineShader_.setMat4("uModel", glm::mat4(1.0f));
        lineShader_.setInt("uUseUniformColor", 0);
        lineShader_.setInt("uRespectClip", 0);
        glEnable(GL_BLEND);
        glLineWidth(2.0f);
        overlayLines.uploadAndDraw();
    }
    glLineWidth(1.0f);
}

bool Renderer::saveFramebufferPNG(const std::string& outPath, int fbW, int fbH) const {
    if (fbW <= 0 || fbH <= 0) return false;
    std::vector<unsigned char> pixels(static_cast<size_t>(fbW) * fbH * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, fbW, fbH, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    stbi_flip_vertically_on_write(1);
    return stbi_write_png(outPath.c_str(), fbW, fbH, 3, pixels.data(), fbW * 3) != 0;
}

} // namespace sim

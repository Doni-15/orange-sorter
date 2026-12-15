#pragma once
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include "core/Config.hpp"
#include "core/MathUtils.hpp"
#include "rendering/Mesh.hpp"
#include "rendering/Renderer.hpp"

namespace sim {

enum class DynamicBinding {
    Static = 0,
    S1ShaftRig,   // Rotates with S1 shaft (horn, screw, boom S-P09)
    S2ShaftRig,   // Rotates with S2 shaft (25T horn, tie-bar, drop tabs, chute walls)
};

struct SceneNode {
    int id = 0;
    std::string partId;
    std::string name;
    std::string group;
    std::string materialName;
    MaterialDef material;
    ComponentMeta meta;

    std::shared_ptr<Mesh> mesh;
    glm::mat4 baseTransform{1.0f};      // Assembled transform in world space (or relative to servo shaft if dynamic!)
    glm::vec3 explodeOffset{0.0f};      // True directional disassembly vector (mm)
    DynamicBinding binding = DynamicBinding::Static;
    int assemblyStep = 1;               // 1..32 matching DS-1701..1704
    bool visible = true;
    bool pickable = true;
    bool isCasing = false;
    bool isFastener = false;

    // Live evaluated world transform for this frame
    glm::mat4 worldTransform{1.0f};
    OBB       worldOBB{};
};

struct AssemblyStepInfo {
    int step = 1;
    std::string title;
    std::string parts;
    std::string fasteners;
    std::string tools;
    std::string keyDims;
    std::string instructions;
};

class SceneGraph {
public:
    SceneGraph();

    int addNode(SceneNode node);
    void clear();

    void updateTransforms(const glm::mat4& s1ShaftWorld,
                          const glm::mat4& s2ShaftWorld,
                          float explodeFactor,
                          const std::string& explodeScope,
                          bool assemblyMode,
                          int currentAssemblyStep);

    void gatherDrawItems(std::vector<DrawItem>& out,
                         LineBatch& explodeGuides,
                         int selectedNodeId,
                         bool isolateSelected,
                         bool assemblyMode,
                         int currentAssemblyStep,
                         const std::unordered_map<std::string, bool>& groupVis,
                         const std::unordered_map<std::string, float>& opacityOverrides,
                         float explodeFactor,
                         const std::string& explodeScope) const;

    // Exact ray-OBB picking (returns node id or -1; writes hit world point!)
    int pick(const glm::vec3& rayOrig, const glm::vec3& rayDir, glm::vec3& outHitPoint,
             const std::unordered_map<std::string, bool>& groupVis,
             bool assemblyMode, int currentAssemblyStep) const;

    const std::vector<SceneNode>& nodes() const { return nodes_; }
    std::vector<SceneNode>& nodesMut() { return nodes_; }
    const SceneNode* findById(int id) const;

    const std::vector<std::string>& groups() const { return groups_; }
    const std::vector<AssemblyStepInfo>& assemblySteps() const { return assemblySteps_; }

private:
    std::vector<SceneNode> nodes_;
    std::vector<std::string> groups_;
    std::vector<AssemblyStepInfo> assemblySteps_;

    void initAssemblyManual();
    bool nodeMatchesExplodeScope(const SceneNode& n, const std::string& scope) const;
};

} // namespace sim

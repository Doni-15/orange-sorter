#include "ui/DebugUI.hpp"
#include <imgui.h>
#include <algorithm>
#include <cstdio>

namespace sim {

void DebugUI::init(const SceneGraph& scene) {
    (void)scene;
}

static bool projectToScreen(const glm::vec3& worldPt, const glm::mat4& vp, int w, int h, ImVec2& out) {
    glm::vec4 clip = vp * glm::vec4(worldPt, 1.0f);
    if (clip.w <= 0.001f) return false;
    glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if (ndc.z < -1.0f || ndc.z > 1.0f) return false;
    out.x = (ndc.x * 0.5f + 0.5f) * w;
    out.y = (1.0f - (ndc.y * 0.5f + 0.5f)) * h;
    return true;
}

void DebugUI::render(const AppConfig& cfg,
                     SceneGraph& scene,
                     CameraController& cam,
                     Kinematics& kin,
                     const PhysicsWorld& phys,
                     SortingController& simCtrl,
                     InspectionTools& insp,
                     Logger& logger,
                     ViewOptions& opts,
                     float fps,
                     const glm::mat4& view,
                     const glm::mat4& proj,
                     int winW, int winH,
                     const std::vector<DimensionAnnotation>& dimLabels) {
    // Use Dear ImGui logical display size (fixes Wayland/HiDPI clipping when framebuffer > logical size!)
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    int uiW = (ds.x > 10.0f) ? (int)ds.x : winW;
    int uiH = (ds.y > 10.0f) ? (int)ds.y : winH;

    // 0. Draw 3D Projected Dimension Labels & 2-Point Distance Label directly on background drawlist!
    glm::mat4 vp = proj * view;
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    if (opts.showDimensions) {
        for (const auto& d : dimLabels) {
            ImVec2 sp;
            if (projectToScreen(0.5f * (d.pA + d.pB), vp, uiW, uiH, sp)) {
                ImVec2 ts = ImGui::CalcTextSize(d.label.c_str());
                bg->AddRectFilled({sp.x - ts.x*0.5f - 5, sp.y - ts.y*0.5f - 3},
                                  {sp.x + ts.x*0.5f + 5, sp.y + ts.y*0.5f + 3}, IM_COL32(15,23,42,215), 4.0f);
                bg->AddText({sp.x - ts.x*0.5f, sp.y - ts.y*0.5f}, IM_COL32(255,255,255,255), d.label.c_str());
            }
        }
    }
    if (insp.hasPtA && insp.hasPtB) {
        ImVec2 sp;
        if (projectToScreen(0.5f * (insp.ptA + insp.ptB), vp, uiW, uiH, sp)) {
            char mbuf[64];
            std::snprintf(mbuf, sizeof(mbuf), "DIST = %.2f mm", insp.measuredDistanceMm());
            ImVec2 ts = ImGui::CalcTextSize(mbuf);
            bg->AddRectFilled({sp.x - ts.x*0.5f - 6, sp.y - ts.y*0.5f - 4},
                              {sp.x + ts.x*0.5f + 6, sp.y + ts.y*0.5f + 4}, IM_COL32(190,24,93,235), 4.0f);
            bg->AddText({sp.x - ts.x*0.5f, sp.y - ts.y*0.5f}, IM_COL32(255,255,255,255), mbuf);
        }
    }

    // 0b. Floating 3D Fruit Classification Label above Active Fruit (Section 9)
    if (opts.showFruitLabel && simCtrl.activeFruit().active) {
        const auto& af = simCtrl.activeFruit();
        const auto& sm = simCtrl.activeSummary();
        ImVec2 sp;
        glm::vec3 anchor = af.posMm() + glm::vec3(0.0f, 0.0f, af.diameterMm * 0.5f + 22.0f);
        if (projectToScreen(anchor, vp, uiW, uiH, sp)) {
            char l1[128], l2[128];
            std::snprintf(l1, sizeof(l1), "#%d | True: %s | Pred: %s",
                          sm.fruitId, SortingController::categoryName(sm.trueCategory),
                          sm.predictedCategory >= 0 ? SortingController::categoryName(sm.predictedCategory) : "Measuring...");
            std::snprintf(l2, sizeof(l2), "D=%.0f mm (%s) | Target: %s",
                          sm.diameterMm, sm.sizeCategory.c_str(),
                          sm.commandedBin >= 0 ? SortingController::binName(sm.commandedBin) : "Pending");
            ImVec2 ts1 = ImGui::CalcTextSize(l1), ts2 = ImGui::CalcTextSize(l2);
            float bw = std::max(ts1.x, ts2.x) + 14.0f;
            float bh = ts1.y + ts2.y + 12.0f;
            ImU32 borderCol = (sm.trueCategory == 0) ? IM_COL32(34, 197, 94, 255)
                            : (sm.trueCategory == 1 ? IM_COL32(234, 179, 8, 255) : IM_COL32(249, 115, 22, 255));
            bg->AddRectFilled({sp.x - bw*0.5f, sp.y - bh}, {sp.x + bw*0.5f, sp.y}, IM_COL32(15, 23, 42, 230), 5.0f);
            bg->AddRect({sp.x - bw*0.5f, sp.y - bh}, {sp.x + bw*0.5f, sp.y}, borderCol, 5.0f, 0, 2.0f);
            bg->AddText({sp.x - ts1.x*0.5f, sp.y - bh + 4.0f}, IM_COL32(255,255,255,255), l1);
            bg->AddText({sp.x - ts2.x*0.5f, sp.y - bh + 6.0f + ts1.y}, IM_COL32(186,230,253,255), l2);
        }
    }

    if (!opts.showUI) return;

    // 1. TOP ENGINEERING TOOLBAR (1-Click Color-Coded Multi-Class Buttons + Live FIFO Queue!)
    ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({(float)uiW, 40.0f}, ImGuiCond_Always);
    ImGui::Begin("##TopBar", nullptr,
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar);
    ImGui::TextColored({0.20f, 0.72f, 1.0f, 1.0f}, "ORANGE SORTER CAD");
    ImGui::SameLine(); ImGui::Text("| v1.2-SIM EC01 | %.0f FPS |", fps);
    ImGui::SameLine(); ImGui::TextColored({0.3f, 0.95f, 0.45f, 1.0f}, "%s", SortingController::stateName(simCtrl.state()));
    ImGui::SameLine();
    ImGui::TextColored(simCtrl.queueFullWarning() ? ImVec4(1,0.3f,0.3f,1) : ImVec4(0.95f,0.85f,0.35f,1),
                       "[Q:%zu/%zu]", simCtrl.queueSize(), SortingController::kMaxQueueCapacity);

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(22, 130, 62, 255));
    if (ImGui::Button("+ Mentah (1)")) simCtrl.enqueueCategoryWithCurrentSize(0);
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(176, 134, 14, 255));
    if (ImGui::Button("+ Set.Mat (2)")) simCtrl.enqueueCategoryWithCurrentSize(1);
    ImGui::PopStyleColor();

    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(214, 92, 18, 255));
    if (ImGui::Button("+ Matang (3)")) simCtrl.enqueueCategoryWithCurrentSize(2);
    ImGui::PopStyleColor();

    ImGui::SameLine();
    if (ImGui::Button("+ 3-Mix (4)")) simCtrl.enqueue3Mix();
    ImGui::SameLine();
    if (ImGui::Button("+ 9-Full (9)")) simCtrl.enqueue9FullCombinations();
    ImGui::SameLine();
    if (ImGui::Button(simCtrl.playing ? "Pause" : "Play")) simCtrl.playing = !simCtrl.playing;
    ImGui::SameLine();
    if (ImGui::Button("Reset")) simCtrl.resetAll();
    ImGui::SameLine();
    if (ImGui::Button("Fit")) cam.fitModel();
    ImGui::SameLine();
    if (ImGui::Button("Shot(F12)")) opts.requestScreenshot = true;
    ImGui::End();

    const float leftW  = 305.0f;
    const float rightW = 365.0f;
    const float panelH = std::max(300.0f, (float)uiH - 48.0f);

    // =========================================================================
    // 2. LEFT PANEL — SCENE INSPECTOR, CAMERA & VISIBILITY / CUTAWAY
    // =========================================================================
    ImGui::SetNextWindowPos({6.0f, 44.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({leftW, panelH}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Inspection & Camera", nullptr);

    if (ImGui::BeginTabBar("LeftTabs")) {
        // --- TAB 1: SCENE HIERARCHY & OBJECT PROPERTIES ---
        if (ImGui::BeginTabItem("Hierarchy")) {
            if (ImGui::Checkbox("Isolate Selected", &opts.isolateSelected)) {}
            ImGui::SameLine();
            if (ImGui::Button("Clear Sel")) { opts.selectedNodeId = -1; opts.isolateSelected = false; }
            ImGui::Separator();

            ImGui::BeginChild("TreeBox", {0, panelH * 0.45f}, true);
            for (const auto& grp : scene.groups()) {
                bool& gv = opts.groupVis[grp];
                ImGui::PushID(grp.c_str());
                ImGui::Checkbox("##vis", &gv);
                ImGui::SameLine();
                if (ImGui::TreeNode(grp.c_str())) {
                    for (auto& n : scene.nodesMut()) {
                        if (n.group != grp) continue;
                        ImGui::PushID(n.id);
                        ImGui::Checkbox("##nv", &n.visible);
                        ImGui::SameLine();
                        bool isSel = (opts.selectedNodeId == n.id);
                        std::string lbl = "[" + n.partId + "] " + n.name;
                        if (ImGui::Selectable(lbl.c_str(), isSel)) {
                            opts.selectedNodeId = n.id;
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }
            ImGui::EndChild();

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "SELECTED COMPONENT INSPECTOR");
            const SceneNode* sel = scene.findById(opts.selectedNodeId);
            if (sel) {
                ImGui::TextWrapped("Name: %s", sel->name.c_str());
                ImGui::Text("Part ID : %s | BOM Qty: %d", sel->partId.c_str(), sel->meta.bomQty);
                ImGui::Text("Group   : %s", sel->group.c_str());
                ImGui::Text("Material: %s", sel->materialName.c_str());
                ImGui::TextWrapped("Dims    : %s", sel->meta.dims.c_str());
                glm::vec3 c = sel->worldOBB.center;
                ImGui::Text("Center  : (%.1f, %.1f, %.1f) mm", c.x, c.y, c.z);
                ImGui::Text("Asm Step: Step %d", sel->assemblyStep);
                ImGui::TextWrapped("Function: %s", sel->meta.function.c_str());
                ImGui::TextColored({0.95f, 0.78f, 0.25f, 1.0f}, "Status  : %s", sel->meta.status.c_str());
                if (ImGui::Button("Focus Selected")) {
                    cam.focusPoint(sel->worldOBB.center, std::max(160.0f, glm::length(sel->worldOBB.halfExtents) * 3.2f));
                }
            } else {
                ImGui::TextDisabled("Click any 3D component (or select above)\nto inspect BOM, dimensions & coordinates.");
            }
            ImGui::EndTabItem();
        }

        // --- TAB 2: CAMERA & 13 PRESETS ---
        if (ImGui::BeginTabItem("Camera")) {
            int cm = (int)cam.mode;
            ImGui::RadioButton("Orbit Camera", &cm, 0); ImGui::SameLine();
            ImGui::RadioButton("Free FPS (WASD/QE)", &cm, 1);
            cam.mode = (CameraMode)cm;

            int pm = (int)cam.projection;
            ImGui::RadioButton("Perspective", &pm, 0); ImGui::SameLine();
            ImGui::RadioButton("Orthographic", &pm, 1);
            cam.projection = (ProjectionMode)pm;

            ImGui::Checkbox("Camera Collision (OFF = Enter Tunnel!)", &cam.cameraCollision);
            ImGui::SliderFloat("Move Speed (mm/s)", &cam.moveSpeedMmS, 30.0f, 900.0f, "%.0f");
            ImGui::SliderFloat("FOV (deg)", &cam.fovDeg, 20.0f, 75.0f, "%.0f");
            if (ImGui::Button("Reset Camera")) cam.resetCamera();
            ImGui::SameLine();
            if (ImGui::Button("Fit Entire Model")) cam.fitModel();

            glm::vec3 cp = cam.position();
            ImGui::Text("Pos: (%.0f, %.0f, %.0f) mm", cp.x, cp.y, cp.z);
            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "13 ENGINEERING PRESET VIEWS:");
            for (int i = 0; i < (int)CameraPreset::Count; ++i) {
                if (i % 2 == 1) ImGui::SameLine();
                if (ImGui::Button(CameraController::presetName((CameraPreset)i), {155.0f, 0.0f})) {
                    cam.applyPreset((CameraPreset)i);
                }
            }
            ImGui::Separator();
            ImGui::TextWrapped("Controls:\n• Orbit: LMB drag orbit, Wheel zoom, MMB/RMB pan, WASD/QE target pan.\n• Free FPS: WASD+QE move, RMB/LMB look, Shift fast, Ctrl slow.\n• Pick: Single-click LMB on any part (or 2-point measure mode).");
            ImGui::EndTabItem();
        }

        // --- TAB 3: VISIBILITY, OPACITY, CROSS-SECTION & MEASURE ---
        if (ImGui::BeginTabItem("View & Cut")) {
            const char* rmodes[] = {"Solid + Edges", "Solid", "Wireframe", "X-Ray"};
            int rm = (int)opts.renderMode;
            ImGui::Combo("Render Mode", &rm, rmodes, 4);
            opts.renderMode = (RenderMode)rm;

            ImGui::Checkbox("Ground Grid (50mm)", &opts.showGrid); ImGui::SameLine();
            ImGui::Checkbox("XYZ Axes", &opts.showAxes);
            ImGui::Checkbox("HC-SR04 15° Cone (Illustrative)", &opts.showHCSR04Cone);
            ImGui::Checkbox("TCS34725 FOV (Illustrative)", &opts.showTCS34725FOV);
            ImGui::Checkbox("3D Engineering Dimensions", &opts.showDimensions);
            ImGui::Checkbox("Floating 3D Fruit Label", &opts.showFruitLabel);

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "TRANSPARENCY CONTROLS");
            float& opGuard = opts.opacityOverrides["S-P14"];
            float& opPvc   = opts.opacityOverrides["Measurement Tunnel"];
            float& opFrame = opts.opacityOverrides["Supporting Frame"];
            float& opBins  = opts.opacityOverrides["Sorting Bins"];
            ImGui::SliderFloat("Front Guard S-P14", &opGuard, 0.05f, 1.0f);
            ImGui::SliderFloat("PVC Tunnel", &opPvc, 0.10f, 1.0f);
            ImGui::SliderFloat("Supporting Frame", &opFrame, 0.10f, 1.0f);
            ImGui::SliderFloat("Sorting Bins", &opBins, 0.15f, 1.0f);

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "INTERACTIVE CROSS-SECTION PLANES (mm)");
            ImGui::Checkbox("Clip X", &opts.clip.enableX); ImGui::SameLine(); ImGui::Checkbox("Flip X", &opts.clip.flipX);
            ImGui::SliderFloat("X Plane", &opts.clip.valX, -10.0f, 500.0f, "%.1f mm");
            ImGui::Checkbox("Clip Y", &opts.clip.enableY); ImGui::SameLine(); ImGui::Checkbox("Flip Y", &opts.clip.flipY);
            ImGui::SliderFloat("Y Plane", &opts.clip.valY, -50.0f, 550.0f, "%.1f mm");
            ImGui::Checkbox("Clip Z", &opts.clip.enableZ); ImGui::SameLine(); ImGui::Checkbox("Flip Z", &opts.clip.flipZ);
            ImGui::SliderFloat("Z Plane", &opts.clip.valZ, 0.0f, 355.0f, "%.1f mm");
            if (ImGui::Button("PVC Bore Cut (X=189)")) {
                opts.clip.enableX = true; opts.clip.flipX = false; opts.clip.valX = 189.0f;
            }
            ImGui::SameLine();
            if (ImGui::Button("Clear Cuts")) { opts.clip.enableX = opts.clip.enableY = opts.clip.enableZ = false; }

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "2-POINT DISTANCE MEASUREMENT (mm)");
            ImGui::Checkbox("Enable 2-Point Measure Mode", &insp.measureModeActive);
            if (insp.hasPtA) ImGui::Text("P1: (%.1f, %.1f, %.1f)", insp.ptA.x, insp.ptA.y, insp.ptA.z);
            if (insp.hasPtB) {
                glm::vec3 d = insp.ptB - insp.ptA;
                ImGui::Text("P2: (%.1f, %.1f, %.1f)", insp.ptB.x, insp.ptB.y, insp.ptB.z);
                ImGui::TextColored({1.0f, 0.45f, 0.75f, 1.0f}, "Distance = %.2f mm (dX=%.1f dY=%.1f dZ=%.1f)",
                                   insp.measuredDistanceMm(), d.x, d.y, d.z);
            }
            if (ImGui::Button("Clear Measure")) insp.clearMeasure();

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "COLLISION & KINEMATIC OVERLAYS");
            ImGui::Checkbox("Static Colliders", &opts.showStaticColliders); ImGui::SameLine();
            ImGui::Checkbox("Kinematic S1/S2", &opts.showKinematicColliders);
            ImGui::Checkbox("Contact Normals", &opts.showContacts); ImGui::SameLine();
            ImGui::Checkbox("Servo Axes", &opts.showServoAxes);
            ImGui::Checkbox("Swept Envelopes (S1 + S2 ±38°)", &opts.showSweptEnvelope);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();

    // =========================================================================
    // 3. RIGHT PANEL — MECHANICAL, ASSEMBLY, SORTING SIM, OLED & QA DIAGNOSTICS
    // =========================================================================
    ImGui::SetNextWindowPos({(float)uiW - rightW - 6.0f, 44.0f}, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize({rightW, panelH}, ImGuiCond_FirstUseEver);
    ImGui::Begin("Mechanism, Simulation & QA", nullptr);

    if (ImGui::BeginTabBar("RightTabs")) {
        // --- TAB 1: MECHANICAL SERVOS & EXPLODED VIEW ---
        ImGuiTabItemFlags mechFlags = (opts.activeRightTab == 0) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("Mech & Explode", nullptr, mechFlags)) {
            if (opts.activeRightTab == 0) opts.activeRightTab = -1;
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "MANUAL SERVO KINEMATICS");
            ImGui::Checkbox("Safety Interlock (Block S1 if S2 Moving)", &kin.safetyInterlock);

            float s1T = kin.s1.targetDeg;
            if (ImGui::SliderFloat("Servo S1 Gate", &s1T, 0.0f, 90.0f, "%.1f deg")) kin.commandS1(s1T, true);
            if (ImGui::Button("Close Gate (0°)")) kin.commandS1(0.0f, true);
            ImGui::SameLine();
            if (ImGui::Button("Open Gate (+90°)")) kin.commandS1(90.0f, true);
            ImGui::Text("S1 Sim: %.1f° | PWM: %d µs | vel: %.0f°/s", kin.s1.currentDeg, kin.s1.currentPwmUs(), kin.s1.angularVelDegS);

            ImGui::Separator();
            float s2T = kin.s2.targetDeg;
            if (ImGui::SliderFloat("Servo S2 Guide", &s2T, -38.0f, 38.0f, "%.1f deg")) kin.commandS2(s2T, true);
            if (ImGui::Button("W1 (-35°)")) { kin.commandS2(-35.0f, true); }
            ImGui::SameLine();
            if (ImGui::Button("W2 (0°)"))   { kin.commandS2(0.0f, true); }
            ImGui::SameLine();
            if (ImGui::Button("W3 (+35°)")) { kin.commandS2(35.0f, true); }
            ImGui::Text("S2 Sim: %.1f° | PWM: %d µs | vel: %.0f°/s", kin.s2.currentDeg, kin.s2.currentPwmUs(), kin.s2.angularVelDegS);

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "EXPLODED VIEW (TRUE ASSEMBLY VECTORS)");
            float expPct = opts.explodeFactor * 100.0f;
            if (ImGui::SliderFloat("Explode %", &expPct, 0.0f, 100.0f, "%.0f%%")) opts.explodeFactor = expPct * 0.01f;
            if (ImGui::Button("0%"))   { opts.explodeFactor = 0.0f; }
            ImGui::SameLine();
            if (ImGui::Button("25%"))  { opts.explodeFactor = 0.25f; }
            ImGui::SameLine();
            if (ImGui::Button("50%"))  { opts.explodeFactor = 0.50f; }
            ImGui::SameLine();
            if (ImGui::Button("75%"))  { opts.explodeFactor = 0.75f; }
            ImGui::SameLine();
            if (ImGui::Button("100%")) { opts.explodeFactor = 1.0f; }

            const char* scopes[] = {
                "Complete Assembly", "Supporting Frame", "Measurement Tunnel", "Sensor Assembly",
                "Servo S1", "Gate Assembly", "Servo S2", "Sorting Guide Assembly", "Electronics"
            };
            if (ImGui::BeginCombo("Explode Scope", opts.explodeScope.c_str())) {
                for (const char* sc : scopes) {
                    if (ImGui::Selectable(sc, opts.explodeScope == sc)) opts.explodeScope = sc;
                }
                ImGui::EndCombo();
            }
            ImGui::EndTabItem();
        }

        // --- TAB 2: INTERACTIVE 32-STEP ASSEMBLY MANUAL ---
    if (opts.activeRightTab == 1) {}
        ImGuiTabItemFlags asmFlags = (opts.activeRightTab == 1) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("Assembly", nullptr, asmFlags)) {
            if (opts.activeRightTab == 1) opts.activeRightTab = -1;
            ImGui::Checkbox("Enable Interactive Assembly Mode", &opts.assemblyMode);
            const auto& steps = scene.assemblySteps();
            int nSteps = (int)steps.size();
            opts.assemblyStepIdx = std::clamp(opts.assemblyStepIdx, 0, std::max(0, nSteps - 1));
            if (ImGui::Button("Prev") && opts.assemblyStepIdx > 0) opts.assemblyStepIdx--;
            ImGui::SameLine();
            if (ImGui::Button("Next") && opts.assemblyStepIdx + 1 < nSteps) opts.assemblyStepIdx++;
            ImGui::SameLine();
            if (ImGui::Button(opts.assemblyPlaying ? "Pause" : "Auto-Play")) opts.assemblyPlaying = !opts.assemblyPlaying;
            ImGui::SameLine();
            if (ImGui::Button("Reset")) { opts.assemblyStepIdx = 0; opts.assemblyPlaying = false; }

            if (nSteps > 0) {
                const auto& st = steps[opts.assemblyStepIdx];
                ImGui::SliderInt("Step Index", &opts.assemblyStepIdx, 0, nSteps - 1, ("Step " + std::to_string(st.step)).c_str());
                ImGui::Separator();
                ImGui::TextColored({0.30f, 0.92f, 0.45f, 1.0f}, "STEP %d: %s", st.step, st.title.c_str());
                ImGui::TextWrapped("Parts     : %s", st.parts.c_str());
                ImGui::TextWrapped("Fasteners : %s", st.fasteners.c_str());
                ImGui::TextWrapped("Tools     : %s", st.tools.c_str());
                ImGui::TextWrapped("Key Dims  : %s", st.keyDims.c_str());
                ImGui::Separator();
                ImGui::TextWrapped("Instruction:\n%s", st.instructions.c_str());
            }
            ImGui::EndTabItem();
        }

        // --- TAB 3: SORTING SIMULATION (DEFAULT OPEN TAB! INDEPENDENT MATURITY & SIZE) ---
        ImGuiTabItemFlags simTabFlags = (opts.activeRightTab == 2) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("Sorting Sim", nullptr, simTabFlags)) {
            if (opts.activeRightTab == 2) opts.activeRightTab = -1;

            int sm = (int)simCtrl.mode;
            ImGui::RadioButton("Physics Simulation", &sm, 0); ImGui::SameLine();
            ImGui::RadioButton("Demo Animation", &sm, 1);
            simCtrl.mode = (SimMode)sm;
            ImGui::TextColored(simCtrl.mode == SimMode::Physics ? ImVec4(0.35f,0.90f,0.45f,1) : ImVec4(0.95f,0.78f,0.25f,1),
                               simCtrl.mode == SimMode::Physics ? "Honest 6-DOF Rigid-Body (dt=1/240s, EC-01)"
                                                                : "Deterministic Demo Mode (Non-Physics)");

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "INDEPENDENT MATURITY & SIZE CONTROLS");
            const char* matModes[] = {"Mentah (W1)", "Setengah Matang (W2)", "Matang (W3)", "Random", "Cycle (W1->W2->W3)"};
            int mm = (int)simCtrl.spawnCfg.maturityMode;
            if (ImGui::Combo("Maturity Mode", &mm, matModes, 5)) simCtrl.spawnCfg.maturityMode = (MaturityMode)mm;

            const char* szModes[] = {"Kecil (55 mm)", "Sedang (70 mm)", "Besar (85 mm)", "Custom Diameter", "Random (52..88 mm)"};
            int szm = (int)simCtrl.spawnCfg.sizeMode;
            if (ImGui::Combo("Size Mode (Indep)", &szm, szModes, 5)) simCtrl.spawnCfg.sizeMode = (SizeMode)szm;

            if (simCtrl.spawnCfg.sizeMode == SizeMode::Custom) {
                ImGui::SliderFloat("Custom D (mm)", &simCtrl.spawnCfg.customDiameterMm, 50.0f, 90.0f, "%.0f mm");
                ImGui::SliderFloat("Custom Mass (g)", &simCtrl.spawnCfg.customMassG, 80.0f, 300.0f, "%.0f g");
            }
            ImGui::SliderFloat("Oblateness", &simCtrl.spawnCfg.oblate, 0.84f, 1.00f, "%.2f");
            ImGui::SliderFloat("Init Offset X", &simCtrl.spawnCfg.lateralOffsetMm, -10.0f, 10.0f, "%+.1f mm");

            int seedInt = (int)simCtrl.spawnCfg.randomSeed;
            ImGui::SetNextItemWidth(110.0f);
            if (ImGui::InputInt("RNG Seed", &seedInt)) {
                if (seedInt < 1) seedInt = 1;
                simCtrl.reseedRng((uint32_t)seedInt);
            }

            // 1-Click Color-Coded Quick-Insert (Uses Independent SizeMode!)
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(22, 130, 62, 255));
            if (ImGui::Button("Mentah", {100, 26})) simCtrl.enqueueCategoryWithCurrentSize(0);
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(176, 134, 14, 255));
            if (ImGui::Button("Set.Matang", {104, 26})) simCtrl.enqueueCategoryWithCurrentSize(1);
            ImGui::PopStyleColor();
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(214, 92, 18, 255));
            if (ImGui::Button("Matang", {100, 26})) simCtrl.enqueueCategoryWithCurrentSize(2);
            ImGui::PopStyleColor();

            if (ImGui::Button("Enqueue Configured", {154, 26})) simCtrl.enqueueConfiguredFruit();
            ImGui::SameLine();
            if (ImGui::Button("Clear Queue", {154, 26})) simCtrl.clearQueue();

            ImGui::Text("Test Batches (Balanced & Independent Size):");
            if (ImGui::Button("3-Mix"))  { simCtrl.enqueue3Mix(); } ImGui::SameLine();
            if (ImGui::Button("9-Full (3x3)")) { simCtrl.enqueue9FullCombinations(); } ImGui::SameLine();
            if (ImGui::Button("15-Mix")) { simCtrl.enqueueBalancedMix(5); } ImGui::SameLine();
            if (ImGui::Button("30-Mix")) { simCtrl.enqueueBalancedMix(10); }

            ImGui::TextColored(simCtrl.queueFullWarning() ? ImVec4(1,0.3f,0.3f,1) : ImVec4(0.65f,0.88f,1,1),
                               "FIFO Queue: %zu / %zu %s", simCtrl.queueSize(), SortingController::kMaxQueueCapacity,
                               simCtrl.queueFullWarning() ? "(FULL!)" : "(1 fruit / cycle)");

            // Last finished fruit card
            const auto& lf = simCtrl.lastFinishedSummary();
            if (lf.fruitId > 0) {
                ImGui::Text("Last #%d: %s(%s) -> %s", lf.fruitId, SortingController::categoryName(lf.trueCategory),
                            lf.sizeCategory.c_str(), SortingController::binName(lf.actualLandedBin));
            }

            ImGui::SliderFloat("Speed", &simCtrl.playbackSpeed, 0.1f, 5.0f, "%.2fx");
            if (ImGui::Button("0.25x")) { simCtrl.playbackSpeed = 0.25f; } ImGui::SameLine();
            if (ImGui::Button("0.5x"))  { simCtrl.playbackSpeed = 0.5f; }  ImGui::SameLine();
            if (ImGui::Button("1x"))    { simCtrl.playbackSpeed = 1.0f; }  ImGui::SameLine();
            if (ImGui::Button("2x"))    { simCtrl.playbackSpeed = 2.0f; }  ImGui::SameLine();
            if (ImGui::Button("5x"))    { simCtrl.playbackSpeed = 5.0f; }  ImGui::SameLine();
            if (ImGui::Button("Step"))  { simCtrl.playing = false; simCtrl.stepOnceFixed(); }

            ImGui::Separator();
            if (ImGui::CollapsingHeader("Failure & Edge-Case Scenarios")) {
                ImGui::Checkbox("Guide Not Ready (Early Release)", &simCtrl.failures.guideNotReady);
                ImGui::Checkbox("Gate Opens Too Early", &simCtrl.failures.gateOpensTooEarly);
                ImGui::Checkbox("Gate Closes Too Early", &simCtrl.failures.gateClosesTooEarly);
                ImGui::Checkbox("Fruit Stuck in Tunnel (Ø109 > ID)", &simCtrl.failures.fruitStuckInTunnel);
                ImGui::Checkbox("Fruit Stuck at Gate", &simCtrl.failures.fruitStuckAtGate);
                ImGui::Checkbox("Servo S1 Stalled", &simCtrl.failures.servoS1Stalled);
                ImGui::Checkbox("Servo S2 Stalled", &simCtrl.failures.servoS2Stalled);
                ImGui::Checkbox("Servo S2 Angular Error", &simCtrl.failures.servoS2AngularError);
                if (simCtrl.failures.servoS2AngularError)
                    ImGui::SliderFloat("S2 Error (°)", &simCtrl.failures.s2ErrorDeg, -20.0f, 20.0f, "%+.1f°");
                ImGui::Checkbox("Sensor Read Failure", &simCtrl.failures.sensorReadFailure);
                ImGui::Checkbox("WiFi Disconnected (Offline Mode)", &simCtrl.failures.wifiDisconnected);
                ImGui::SliderFloat("Friction Scale", &simCtrl.failures.frictionMultiplier, 0.3f, 3.5f, "%.2fx");
                ImGui::SliderFloat("Restitution Scale", &simCtrl.failures.restitutionMultiplier, 0.2f, 2.5f, "%.2fx");
            }
            ImGui::EndTabItem();
        }

        // --- TAB 4: VIRTUAL OLED & LOCAL IOT DASHBOARD ---
        ImGuiTabItemFlags oledFlags = (opts.activeRightTab == 3) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("OLED & Cloud", nullptr, oledFlags)) {
            if (opts.activeRightTab == 3) opts.activeRightTab = -1;
            const auto& sr = simCtrl.sensors().reading();
            const auto& st = simCtrl.stats();
            ImGui::Checkbox("Simulate WiFi Disconnected (Offline)", &simCtrl.failures.wifiDisconnected);

            // Virtual 128x64 SSD1306 OLED Display Box!
            ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(8, 22, 36, 255));
            ImGui::BeginChild("VirtualOLED", {0, 125.0f}, true);
            ImGui::TextColored({0.25f, 0.88f, 1.0f, 1.0f}, "ORANGE SORTER  [%s]", simCtrl.failures.wifiDisconnected ? "OFFLINE" : "ONLINE");
            ImGui::TextColored({0.75f, 0.95f, 1.0f, 1.0f}, "RGB: %3d,%3d,%3d  D: %.1fcm", sr.r, sr.g, sr.b, sr.estDiameterCm);
            ImGui::TextColored({0.35f, 1.0f, 0.55f, 1.0f}, "CLS: %s", sr.maturityCategory.c_str());
            ImGui::Text("Grade: %s", sr.businessSubGrade.c_str());
            ImGui::TextColored({0.95f, 0.88f, 0.35f, 1.0f}, "S1:%2.0f° S2:%+3.0f° | %s", kin.s1.currentDeg, kin.s2.currentDeg, SortingController::stateName(simCtrl.state()));
            ImGui::TextColored({0.75f, 0.95f, 1.0f, 1.0f}, "CNT: W1:%02d W2:%02d W3:%02d (T:%02d)", st.countW1, st.countW2, st.countW3, st.totalFruits);
            ImGui::TextColored({0.55f, 0.72f, 0.85f, 1.0f}, "TS : %s", simCtrl.simulatedTimestampStr().c_str());
            ImGui::EndChild();
            ImGui::PopStyleColor();

            ImGui::TextColored({0.95f, 0.75f, 0.25f, 1.0f}, "NOTE: SIMULATED SENSOR DATA (NOT PHYSICAL TEST)");
            ImGui::Text("Classifier: %s", simCtrl.sensors().classifierName());
            ImGui::Text("RGBC: (%d, %d, %d, C=%d)", sr.r, sr.g, sr.b, sr.c);
            ImGui::Text("HC-SR04 Dist: %.1f mm -> D=%.2f cm (%s)", sr.distanceMm, sr.estDiameterCm, sr.sizeCategory.c_str());
            ImGui::ProgressBar(sr.samplingProgress, {-1, 14}, "Sample Progress");

            ImGui::Separator();
            ImGui::Text("EVENT LOG (Local Dashboard):");
            ImGui::BeginChild("EvtLog", {0, 0}, true);
            for (auto it = logger.entries().rbegin(); it != logger.entries().rend(); ++it) {
                ImVec4 col = (it->level == LogLevel::Error) ? ImVec4(1,0.35f,0.35f,1)
                           : (it->level == LogLevel::Warn ? ImVec4(1,0.8f,0.25f,1) : ImVec4(0.85f,0.92f,1,1));
                ImGui::TextColored(col, "[%5.1fs] %s", it->simTimeSec, it->message.c_str());
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        // --- TAB 5: ENGINEERING DIAGNOSTICS, SEPARATED 3x3 MATRICES & CLEARANCE QA ---
        ImGuiTabItemFlags diagFlags = (opts.activeRightTab == 4) ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem("Diagnostics", nullptr, diagFlags)) {
            if (opts.activeRightTab == 4) opts.activeRightTab = -1;
            const auto& dg = phys.diagnostics();
            const auto& st = simCtrl.stats();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "REAL-TIME PHYSICS TELEMETRY");
            ImGui::Text("FPS: %.1f | Fixed dt: 1/240 s | Contacts: %d", fps, dg.activeContacts);
            ImGui::Text("Fruit Speed: %.1f mm/s | AngVel: %.2f rad/s", dg.fruitSpeedMmS, dg.fruitAngularVelRadS);
            if (dg.illegalOverlapDetected) ImGui::TextColored({1, 0.25f, 0.25f, 1}, "ILLEGAL OVERLAP / JAM DETECTED!");

            ImGui::Separator();
            ImGui::TextColored({0.95f, 0.78f, 0.25f, 1.0f}, "SEPARATED METRICS (ALL FAILURES INCLUDED!)");
            ImGui::Text("Total Processed: %d (W1:%d W2:%d W3:%d)", st.totalFruits, st.countW1, st.countW2, st.countW3);
            ImGui::Text("1) Synthetic Class Acc : %.1f%% (%d/%d) [SCRIPTED]", st.syntheticClassificationAccPct(), st.classCorrect, st.totalFruits);
            ImGui::Text("2) Mechanical Route Acc: %.1f%% (%d/%d)", st.mechanicalRoutingAccPct(), st.mechCorrect, st.mechAttempted);
            ImGui::Text("3) End-to-End Sort Acc : %.1f%% (%d/%d)", st.endToEndSortingAccPct(), st.endToEndCorrect, st.totalFruits);
            ImGui::TextColored({1.0f, 0.55f, 0.45f, 1.0f}, "Fails -> Wrong:%d Jam:%d Drop:%d T/O:%d Uncls:%d",
                               st.wrongBinCount, st.jammedCount, st.droppedOutsideCount, st.timeoutCount, st.unclassifiedCount);

            // Separated 3x3 Confusion Matrices
            if (ImGui::BeginTable("ClassCM", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("True\\Pred(Sim)"); ImGui::TableSetupColumn("Mnt"); ImGui::TableSetupColumn("Set"); ImGui::TableSetupColumn("Mtg");
                ImGui::TableHeadersRow();
                const char* rn[3] = {"Mentah", "Set.Mat", "Matang"};
                for (int r = 0; r < 3; ++r) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0); ImGui::Text("%s", rn[r]);
                    for (int c = 0; c < 3; ++c) {
                        ImGui::TableSetColumnIndex(c+1); ImGui::Text("%d", st.classCM[r][c]);
                    }
                }
                ImGui::EndTable();
            }
            if (ImGui::BeginTable("MechCM", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg)) {
                ImGui::TableSetupColumn("Cmd\\Land(Phys)"); ImGui::TableSetupColumn("W1"); ImGui::TableSetupColumn("W2"); ImGui::TableSetupColumn("W3");
                ImGui::TableHeadersRow();
                const char* rn[3] = {"Cmd W1", "Cmd W2", "Cmd W3"};
                for (int r = 0; r < 3; ++r) {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0); ImGui::Text("%s", rn[r]);
                    for (int c = 0; c < 3; ++c) {
                        ImGui::TableSetColumnIndex(c+1); ImGui::Text("%d", st.mechCM[r][c]);
                    }
                }
                ImGui::EndTable();
            }

            ImGui::Separator();
            ImGui::TextColored({0.25f, 0.78f, 1.0f, 1.0f}, "EC-01 CLEARANCE AUDIT (WC >= +5.0 mm)");
            ImGui::BeginChild("ClrTbl", {0, 0}, true);
            for (const auto& c : insp.computeClearanceAudit(kin)) {
                ImVec4 col = c.pass ? ImVec4(0.30f, 0.92f, 0.45f, 1.0f) : ImVec4(1.0f, 0.30f, 0.30f, 1.0f);
                ImGui::TextColored(col, "[%s] %+.1f / %+.1f WC", c.pass ? "PASS" : "FAIL", c.nominalMm, c.worstCaseMm);
                ImGui::TextWrapped("   %s", c.label.c_str());
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

} // namespace sim

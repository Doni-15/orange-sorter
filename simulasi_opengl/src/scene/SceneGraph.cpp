#include "scene/SceneGraph.hpp"
#include <algorithm>
#include <cmath>

namespace sim {

SceneGraph::SceneGraph() {
    groups_ = {
        "Supporting Frame",
        "Measurement Tunnel",
        "Sensor Assembly",
        "Gate Assembly",
        "Servo S1",
        "Sorting Guide Assembly",
        "Servo S2",
        "Ramp",
        "Sorting Bins",
        "Electronics",
        "Wiring",
        "Fasteners"
    };
    initAssemblyManual();
}

void SceneGraph::clear() { nodes_.clear(); }

int SceneGraph::addNode(SceneNode node) {
    node.id = static_cast<int>(nodes_.size()) + 1;
    nodes_.push_back(std::move(node));
    return nodes_.back().id;
}

const SceneNode* SceneGraph::findById(int id) const {
    for (const auto& n : nodes_) if (n.id == id) return &n;
    return nullptr;
}

bool SceneGraph::nodeMatchesExplodeScope(const SceneNode& n, const std::string& scope) const {
    if (scope == "Complete Assembly" || scope.empty()) return true;
    return n.group == scope;
}

void SceneGraph::updateTransforms(const glm::mat4& s1ShaftWorld,
                                  const glm::mat4& s2ShaftWorld,
                                  float explodeFactor,
                                  const std::string& explodeScope,
                                  bool assemblyMode,
                                  int currentAssemblyStep) {
    for (auto& n : nodes_) {
        glm::mat4 baseM = n.baseTransform;
        if (n.binding == DynamicBinding::S1ShaftRig) {
            baseM = s1ShaftWorld * n.baseTransform;
        } else if (n.binding == DynamicBinding::S2ShaftRig) {
            baseM = s2ShaftWorld * n.baseTransform;
        }

        glm::vec3 offset(0.0f);
        if (explodeFactor > 0.001f && nodeMatchesExplodeScope(n, explodeScope)) {
            offset = n.explodeOffset * explodeFactor;
        }
        // In Interactive Assembly Mode, parts belonging to the CURRENT step slide gently into place!
        if (assemblyMode && n.assemblyStep == currentAssemblyStep && explodeFactor < 0.001f) {
            offset = glm::vec3(0.0f);
        }

        n.worldTransform = glm::translate(glm::mat4(1.0f), offset) * baseM;

        if (n.mesh) {
            glm::vec3 lc = n.mesh->localCenter();
            glm::vec3 lh = n.mesh->localHalfExtents();
            n.worldOBB.center = glm::vec3(n.worldTransform * glm::vec4(lc, 1.0f));
            glm::mat3 rotScale = glm::mat3(n.worldTransform);
            for (int i = 0; i < 3; ++i) {
                float sc = glm::length(rotScale[i]);
                n.worldOBB.axes[i] = (sc > 1e-5f) ? (rotScale[i] / sc) : glm::vec3(i==0,i==1,i==2);
                n.worldOBB.halfExtents[i] = std::max(1.0f, lh[i] * sc);
            }
            n.worldOBB.tagId = n.id;
        }
    }
}

void SceneGraph::gatherDrawItems(std::vector<DrawItem>& out,
                                 LineBatch& explodeGuides,
                                 int selectedNodeId,
                                 bool isolateSelected,
                                 bool assemblyMode,
                                 int currentAssemblyStep,
                                 const std::unordered_map<std::string, bool>& groupVis,
                                 const std::unordered_map<std::string, float>& opacityOverrides,
                                 float explodeFactor,
                                 const std::string& explodeScope) const {
    for (const auto& n : nodes_) {
        if (!n.visible || !n.mesh) continue;
        if (isolateSelected && selectedNodeId > 0 && n.id != selectedNodeId) continue;

        auto git = groupVis.find(n.group);
        if (git != groupVis.end() && !git->second) continue;

        if (assemblyMode && n.assemblyStep > currentAssemblyStep) continue;

        float alpha = n.material.alpha;
        auto oit = opacityOverrides.find(n.group);
        if (oit != opacityOverrides.end()) alpha = std::min(alpha, oit->second);
        auto pit = opacityOverrides.find(n.partId);
        if (pit != opacityOverrides.end()) alpha = std::min(alpha, pit->second);

        int hl = 0;
        if (n.id == selectedNodeId) hl = 1;
        else if (assemblyMode && n.assemblyStep == currentAssemblyStep) hl = 2;

        DrawItem di;
        di.mesh = n.mesh.get();
        di.model = n.worldTransform;
        di.color = n.material.color;
        di.alpha = alpha;
        di.shininess = n.material.shininess;
        di.spec = n.material.spec;
        di.highlightMode = hl;
        di.drawEdges = !n.isFastener;
        out.push_back(di);

        // Draw assembly / disassembly guide lines when exploded > 5%!
        if (explodeFactor > 0.05f && !n.isFastener && nodeMatchesExplodeScope(n, explodeScope) && glm::length(n.explodeOffset) > 10.0f) {
            glm::vec3 pExploded = n.worldOBB.center;
            glm::vec3 pAssembled = pExploded - n.explodeOffset * explodeFactor;
            explodeGuides.addArrow(pExploded, pAssembled, {0.15f, 0.45f, 0.90f, 0.72f}, 8.0f);
        }
    }
}

int SceneGraph::pick(const glm::vec3& rayOrig, const glm::vec3& rayDir, glm::vec3& outHitPoint,
                     const std::unordered_map<std::string, bool>& groupVis,
                     bool assemblyMode, int currentAssemblyStep) const {
    int bestId = -1;
    float bestT = 1e20f;
    for (const auto& n : nodes_) {
        if (!n.visible || !n.pickable || !n.mesh) continue;
        auto git = groupVis.find(n.group);
        if (git != groupVis.end() && !git->second) continue;
        if (assemblyMode && n.assemblyStep > currentAssemblyStep) continue;
        float t = 0.0f;
        if (intersectRayOBB(rayOrig, rayDir, n.worldOBB, t)) {
            if (t < bestT) {
                bestT = t;
                bestId = n.id;
            }
        }
    }
    if (bestId >= 0) outHitPoint = rayOrig + rayDir * bestT;
    return bestId;
}

void SceneGraph::initAssemblyManual() {
    assemblySteps_ = {
        {1,  "DD-01..06 Hardware Caliper Check", "Raw 9mm Ply, 4\" PVC, Servos, PCBs, Bins", "None", "Vernier Caliper, Ruler", "t_ply=9.0±0.8, PVC ID>=104", "Measure actual hardware dimensions [DD-01..DD-06] before cutting dependent holes."},
        {2,  "Guillotine Cut All 21 Wood & 8 Acrylic Parts", "S-P01..S-P14B per DS-1203/1204", "None", "Hand Saw / Jigsaw, File", "Kerf >= 4.0 mm, nest 1196x835", "Rip 1x 900x1220 or 1/2 std sheet (1220x1220). Diagonal rip S-P03A/B block (480x335)."},
        {3,  "Place Baseboard Foundation (S-P01)", "S-P01 Baseboard", "None", "Square, Pencil", "540 x 490 x 9 mm", "Lay S-P01 flat on workbench; mark fruit bay X=9..369 and electronics bay X=382..490."},
        {4,  "Mount Left & Right Ramp Cheeks (S-P03A/B)", "S-P03A, S-P03B", "4x 40x40 L-brkt, 16x M4", "Drill Ø4.5, Screwdriver", "Clear width = 360.0 mm exact!", "Bolt cheeks vertical along X=0..9 & X=369..378, spanning Y=55..535 (H=105..225 mm)."},
        {5,  "Install 14.0° Sloped Ramp Deck (S-P02)", "S-P02 Ramp Deck", "4x 40x40 L-brkt, 16x M4", "Drill Ø4.5, Protractor", "495 x 360 x 9 mm, Z_lip=92", "Bolt S-P02 recessed 22 mm below cheek top edge so front lip sits at Y=55, Z=92 mm."},
        {6,  "Bond Smooth Liner & EVA Cheek Dampers", "S-L01 Liner + 3mm EVA strips", "Contact Adhesive", "Utility Knife, Roller", "1.5 mm smooth liner, 3 mm EVA", "Glue low-friction PVC/acrylic liner on S-P02 and 3 mm EVA dampers on lower inner cheeks."},
        {7,  "Mount Fixed Front Lane Dividers (S-P12)", "2x S-P12 (59x40x9 mm)", "4x 20x20 L-brkt, 8x M4", "Drill Ø4.5, Sandpaper", "X_div1=128, X_div2=250, R4.5", "Install rounded dividers at Y=55..112 mm; confirm 113–114.5 mm clear per lane."},
        {8,  "Cut & Bevel 4\" Class D PVC Tunnel (S-P05)", "S-P05 PVC Pipe", "None", "Hacksaw, Round File", "L=165, Top 80x68, 60° 24x24", "Cut pipe to 165 mm, cut HC-SR04 & TCS34725 windows per DS-402, file 15° bottom front bevel."},
        {9,  "Install PVC V-Cradles (S-P04A/B)", "2x S-P04 (142x62x9 mm)", "4x 20x20 L-brkt, 8x M4", "Drill Ø4.5, Caliper [DD-02]", "Y=405 & Y=505, CL X=189", "Bolt semicircular cradles centered on X=189.0 mm along ramp deck."},
        {10, "Clamp Hollow PVC Tunnel with 4\" U-Clamps", "S-P05 + 2x 4\" U-Clamps", "4x M6x25 Bolts/Nuts", "Drill Ø6.5, 10mm Wrench", "Y=374..534.1 mm, SF=9.3x", "Seat PVC pipe flush on cradles with front mouth at Y=374 mm; torque 2x U-clamps evenly."},
        {11, "Assemble HC-SR04 Flat Bridge Cap (S-P06/06B)", "S-P06, 2x S-P06B, HC-SR04", "4x M3x20 Bolts/Nuts", "Hole Saw Ø16.5 [DD-05]", "d0 = 140.0 mm perp to bore!", "Verify exact 140.0 mm perpendicular distance from transducer face to inner PVC floor!"},
        {12, "Install TCS34725 Bracket (S-P07) & EVA Hood", "S-P07, TCS34725, EVA Hood", "2x M2.5, 2x M3", "Screwdriver, Knife", "60° Left, 10 mm ±10 slot", "Mount TCS34725 in 60° left port; tape matte-black EVA optical hood & front exit light skirt."},
        {13, "Mount S1 Servo Post (S-P08A) & 12° Stopper", "S-P08A, S-P08B (PTFE tape)", "4x 20x20 L-brkt, 8x M4", "Drill Ø4.5, Screwdriver", "X_s1=252, X_stop=132, Y=364", "Mount post right of PVC mouth & 12° beveled stopper left of corridor; apply PTFE tape."},
        {14, "Mount SG90 Servo & Bench-Zero at 500 µs", "Servo S1 (SG90)", "2x M2x10 Screws", "Small Phillips", "Shaft CL h_s1 = 18.0 mm!", "AUD-F03: Seat SG90 so output shaft sits at h=18.0 mm above liner; power-zero at 500 µs."},
        {16, "Attach S1 Boom Blade (S-P09) ABOVE Shaft", "S-P09 (124x34x3, 18g)", "2x M2x8 Horn Screws", "Small Phillips", "Blade v=0..+34 -> OUTWARD!", "Mount lightened blade ABOVE shaft so +90° (1500 µs) swings OUTWARD X=252..286 (+15 WC!)."},
        {17, "Install S2 Gantry Posts (S-P10B w/ 14° Bevel)", "2x S-P10B (110.2..118.9)", "2x 20x20 L-brkt, 4x M4", "Protractor 14°, Drill", "14.0° Top Bevel (DS-1204)", "Bolt beveled posts on cheeks at Y=272..307 so top aligns strictly parallel to 14° ramp."},
        {18, "Mount Widened Crossbar (S-P10A) & Collar (S-P10C)", "S-P10A (378x62), S-P10C", "2x 20x20 L-brkt, 8x M4", "Drill Ø4.5, Hole Ø12.5", "h=108..117, 14.2mm front lip", "Crossbar spans cheeks leaving 14.2 mm front landing strip for S-P14; fit collar beneath."},
        {19, "Install MG996R Servo & 25T Metal Horn (1500 µs)", "Servo S2 (MG996R + 25T)", "4x M4x25 Bolts/Nuts", "Screwdriver, Caliper [DD-03]", "Pivot (X=189, Y=290), 0°=1500µs", "Drop MG996R through S-P10A slot; bench-zero at 1500 µs; secure 25T aluminum horn via collar."},
        {20, "Assemble & Hang S2 Sweeping Chute (S-P11A..D)", "S-P11 Walls, Tie-Bar, Tabs", "4x 15x15 L-brkt, 12x M3", "Screwdriver, Feeler 5mm", "130->102 W, +5.0 mm hover", "Bolt chute to 25T horn; sweep -35°/0°/+35° confirming +5.0 mm floor hover & +26 WC cheeks."},
        {21, "Position 3x Commercial Sorting Bins (W1–W3)", "3x 114x160x75 Plastic Bins", "None (Tabletop Seated)", "Ruler [DD-06]", "Y=-45..115, +17 mm lip drop", "Place hollow bins flat on tabletop under front lip; zero cantilever load on baseboard."},
        {22, "Mount Electronics Sub-Panel (S-P13) & OLED Pedestal", "S-P13 (330x108), S-P13B", "4x M3x12 + L-brkt", "Drill Ø3.2, Screwdriver", "X=382..490, Y=150..480, 30°", "Mount open right tray (+39.8 mm WC clear of S2) & 30° angled OLED pedestal at front."},
        {23, "Mount ESP32, Breadboard, Divider & OLED Display", "ESP32, 400-pt BB, OLED", "6x M3/M2.5 Standoffs", "Small Phillips", "1kΩ / 2kΩ ECHO Divider", "Straddle ESP32 across breadboard; install 1kΩ/2kΩ voltage divider; mount OLED on S-P13B."},
        {25, "Install Dual-Rail 5V/3A PSU, 4A Fuse, Caps & Star GND", "PSU A/B, 1000µF, Fuse, SW", "Terminal Screws", "Multimeter (DMM!), Stripper", "Rail A != Rail B +5V!", "Wire 10A switch -> 4A fuse -> 1000µF + 100nF -> servo rail; tie ALL 5 grounds at Star GND."},
        {26, "Route Separated Signal (Top) & Power (Bottom) Looms", "20 AWG Power + 24 AWG I2C", "6x Zip Ties", "Wire Cutters, DMM", ">= 35 mm loom separation", "VERIFY 3.33 V on ECHO divider w/ DMM BEFORE plugging ESP32! Route cables cleanly on S-P03B."},
        {27, "Install S-P14B Front Posts & Clear Guard (S-P14)", "2x S-P14B, S-P14 (378x160)", "2x 40x16 plt, 2x 20x20, 4x Thumb", "Screwdriver", "h=+117 (+13.8 WC sphere!)", "AUD-F01: Splice S-P14B onto cheek tops via outer 40x16 plates; fasten S-P14 w/ 4x thumbscrews!"},
        {32, "Final Bench Power, Calibration & 30-Orange QA Test", "Complete System", "Test Oranges (30 pcs)", "DMM, Caliper, Phone (Blynk)", "Rail B >=4.75V, 30-fruit CM", "Verify Rail B >=4.75V under load, calibrate 9 RGB/Size oranges, run 15-fruit Blynk & 30-fruit test!"}
    };
}

} // namespace sim

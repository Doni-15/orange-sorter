#include "mechanical/ModelBuilder.hpp"
#include "core/MathUtils.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>

namespace sim {

void ModelBuilder::buildRevisionDSimplified(const AppConfig& cfg, SceneGraph& scene) {
    scene.clear();
    const auto& g = cfg.geom;

    auto addPart = [&](const std::string& partId,
                       const std::string& customName,
                       const std::string& matName,
                       std::shared_ptr<Mesh> mesh,
                       const glm::mat4& transform,
                       DynamicBinding bind = DynamicBinding::Static,
                       bool isFastener = false,
                       const std::string& groupOverride = "",
                       int stepOverride = -1,
                       glm::vec3 explodeOverride = glm::vec3(9999.0f)) {
        SceneNode n;
        n.partId = partId;
        n.meta = cfg.getComponent(partId);
        n.name = customName.empty() ? n.meta.name : customName;
        n.group = groupOverride.empty() ? n.meta.group : groupOverride;
        n.materialName = matName.empty() ? n.meta.material : matName;
        n.material = cfg.getMaterial(n.materialName);
        n.mesh = std::move(mesh);
        n.baseTransform = transform;
        n.binding = bind;
        n.assemblyStep = (stepOverride > 0) ? stepOverride : n.meta.assemblyStep;
        n.explodeOffset = (explodeOverride.x < 9000.0f) ? explodeOverride : n.meta.explodeOffset;
        n.isFastener = isFastener;
        n.isCasing = (partId == "S-P14" || partId == "S-P03A" || partId == "S-P03B");
        scene.addNode(std::move(n));
    };

    const glm::mat4 I(1.0f);
    auto T = [](float x, float y, float z) { return glm::translate(glm::mat4(1.0f), glm::vec3(x,y,z)); };
    auto Rx = [](float deg) { return glm::rotate(glm::mat4(1.0f), deg * kDeg2Rad, glm::vec3(1,0,0)); };
    auto Ry = [](float deg) { return glm::rotate(glm::mat4(1.0f), deg * kDeg2Rad, glm::vec3(0,1,0)); };
    auto Rz = [](float deg) { return glm::rotate(glm::mat4(1.0f), deg * kDeg2Rad, glm::vec3(0,0,1)); };

    // Shared small fastener meshes
    auto boltM4Mesh  = MeshFactory::createCylinder(2.2f, 14.0f, 10, 'Z');
    auto headM4Mesh  = MeshFactory::createCylinder(4.0f, 3.2f, 6, 'Z');
    auto thumbMesh   = MeshFactory::createCylinder(6.0f, 7.0f, 14, 'Z');
    auto l40Mesh     = MeshFactory::createLBracket(40.0f, 40.0f, 16.0f, 2.0f);
    auto l20Mesh     = MeshFactory::createLBracket(20.0f, 20.0f, 14.0f, 1.8f);
    auto l15Mesh     = MeshFactory::createLBracket(15.0f, 15.0f, 12.0f, 1.5f);

    // =========================================================================
    // 5.1 SUPPORTING FRAME (S-P01, S-P03A/B, S-P14, S-P14B, Mending Plates & L-Brackets)
    // =========================================================================
    // S-P01 Baseboard: X=[0..490], Y=[0..540], Z=[0..9]
    addPart("S-P01", "Baseboard S-P01 (540x490x9)", "plywood",
            MeshFactory::createBox(g.baseW, g.baseD, g.tPly),
            T(g.baseW*0.5f, g.baseD*0.5f, g.tPly*0.5f));

    // S-P03A Left Cheek (X=0..9) & S-P03B Right Cheek (X=369..378), spanning Y=55..535, Z=9 .. z_deck+22
    float cheekFrontZ = (g.ramp.zDeckAtY(g.ramp.yLip) + g.cheekAboveLiner) - g.tPly; // 105.0 mm exact!
    float cheekRearZ  = (g.ramp.zDeckAtY(g.rampYRear) + g.cheekAboveLiner) - g.tPly; // 224.7 mm!
    auto cheekMesh = MeshFactory::createTrapezoidY(g.tPly, g.rampHorizSpan, cheekFrontZ, cheekRearZ);
    addPart("S-P03A", "Left Ramp Cheek S-P03A (480x105..225x9)", "plywood", cheekMesh,
            T(g.tPly*0.5f, g.ramp.yLip, g.tPly));
    addPart("S-P03B", "Right Ramp Cheek S-P03B (480x105..225x9)", "plywood", cheekMesh,
            T(g.fruitXMax + g.tPly*0.5f, g.ramp.yLip, g.tPly));

    // 4x 40x40 L-brackets securing Cheeks to Baseboard (outer & inner lower joints)
    for (float yBr : {140.0f, 460.0f}) {
        addPart("S-HW", "40x40 L-Bracket (Left Cheek Base)", "metal", l40Mesh,
                T(g.fruitXMin, yBr, g.tPly), DynamicBinding::Static, true, "Fasteners", 4, {-40,0,-20});
        addPart("S-HW", "40x40 L-Bracket (Right Cheek Base)", "metal", l40Mesh,
                T(g.fruitXMax, yBr, g.tPly) * Rz(180.0f), DynamicBinding::Static, true, "Fasteners", 4, {40,0,-20});
        addPart("S-HW", "M4 Bolt+Nut (Cheek Base)", "metal", headM4Mesh,
                T(g.fruitXMin + 18.0f, yBr, g.tPly + 3.5f), DynamicBinding::Static, true, "Fasteners", 4, {-40,0,-20});
        addPart("S-HW", "M4 Bolt+Nut (Cheek Base)", "metal", headM4Mesh,
                T(g.fruitXMax - 18.0f, yBr, g.tPly + 3.5f), DynamicBinding::Static, true, "Fasteners", 4, {40,0,-20});
    }

    // =========================================================================
    // 5.6 FIXED INCLINED RAMP (S-P02, S-L01 Liner, EVA Cheek Dampers, 2x S-P12 Dividers)
    // =========================================================================
    float sMidRamp = g.rampCutLen * 0.5f;
    // S-P02 Deck underside sits at h = -(tLiner + tPly/2) below liner top surface (h = 0!)
    addPart("S-P02", "Inclined Ramp Deck S-P02 (495x360x9 @ 14°)", "plywood_dark",
            MeshFactory::createBox(g.rampDeckW, g.rampCutLen, g.tPly),
            g.ramp.transformAtSH(g.xCenter, sMidRamp, -(g.tLiner + g.tPly*0.5f)));

    // S-L01 Smooth 1.5 mm Liner (top surface strictly at h = 0.0 mm!)
    addPart("S-L01", "Smooth Low-Friction Liner S-L01 (1.5 mm)", "liner",
            MeshFactory::createBox(g.rampDeckW - 0.6f, g.rampCutLen, g.tLiner),
            g.ramp.transformAtSH(g.xCenter, sMidRamp, -g.tLiner*0.5f));

    // 4x 40x40 L-brackets under Ramp Deck to Cheeks
    for (float sBr : {110.0f, 380.0f}) {
        addPart("S-HW", "40x40 L-Bracket (Ramp Support L)", "metal", l40Mesh,
                g.ramp.transformAtSH(g.fruitXMin, sBr, -(g.tLiner + g.tPly)) * Rx(180.0f),
                DynamicBinding::Static, true, "Fasteners", 5, {-30,0,20});
        addPart("S-HW", "40x40 L-Bracket (Ramp Support R)", "metal", l40Mesh,
                g.ramp.transformAtSH(g.fruitXMax, sBr, -(g.tLiner + g.tPly)) * Rx(180.0f) * Rz(180.0f),
                DynamicBinding::Static, true, "Fasteners", 5, {30,0,20});
    }

    // 3 mm Matte-Black EVA Cheek Damper Strips along lower fruit bay cheeks (h = 0..22 mm)
    auto evaStripMesh = MeshFactory::createBox(g.tEva, g.rampCutLen * 0.68f, g.cheekAboveLiner);
    addPart("S-L01", "EVA Cheek Damper Strip (Left)", "eva_black", evaStripMesh,
            g.ramp.transformAtSH(g.fruitXMin + g.tEva*0.5f, g.rampCutLen*0.34f, g.cheekAboveLiner*0.5f),
            DynamicBinding::Static, false, "Ramp", 6, {-20,0,35});
    addPart("S-L01", "EVA Cheek Damper Strip (Right)", "eva_black", evaStripMesh,
            g.ramp.transformAtSH(g.fruitXMax - g.tEva*0.5f, g.rampCutLen*0.34f, g.cheekAboveLiner*0.5f),
            DynamicBinding::Static, false, "Ramp", 6, {20,0,35});

    // 2x S-P12 Fixed Front Lane Dividers (59 x 40 x 9 mm along 14° slope, Y = 55..112 mm)
    auto divMesh = MeshFactory::createBox(g.divT, g.divSlopeL, g.divH);
    addPart("S-P12", "Fixed Lane Divider L S-P12 (X=128, 59x40x9)", "plywood", divMesh,
            g.ramp.transformAtSH(g.divX1, g.divSlopeL*0.5f, g.divH*0.5f));
    addPart("S-P12", "Fixed Lane Divider R S-P12 (X=250, 59x40x9)", "plywood", divMesh,
            g.ramp.transformAtSH(g.divX2, g.divSlopeL*0.5f, g.divH*0.5f));
    for (float xDiv : {g.divX1, g.divX2}) {
        addPart("S-HW", "20x20 L-Bracket (Divider)", "metal", l20Mesh,
                g.ramp.transformAtSH(xDiv + g.divT*0.5f, g.divSlopeL*0.5f, 0.0f),
                DynamicBinding::Static, true, "Fasteners", 7, {0,-40,35});
    }

    // =========================================================================
    // 5.2 PVC MEASUREMENT TUNNEL (TRUE HOLLOW S-P05 + S-P04A/B V-Cradles + U-Clamps + EVA)
    // =========================================================================
    float pvcROut = g.pvcOD * 0.5f;   // 57.0 mm
    float pvcRIn  = g.pvcID * 0.5f;   // 53.9 mm
    float sPvcFront = g.ramp.sFromY(g.pvcYFront);
    float ySensLocalInPvc = g.ramp.sFromY(g.ySensPlane) - sPvcFront; // ~24.7 mm from front pipe lip

    // Pipe centerline rests at h = pvcROut (57.0 mm) above ramp liner (so outer bottom touches liner!)
    auto pvcMesh = MeshFactory::createHollowPVC(
        pvcRIn, pvcROut, g.pvcLen, ySensLocalInPvc,
        g.pvcTopCutLen, g.pvcTopCutW, g.pvcHcCutAngleDeg,
        g.pvcSideAngleDeg, g.pvcSideCutW, g.pvcSideCutH);
    addPart("S-P05", "4\" Class D Hollow PVC Tunnel S-P05 (EC-01 Upper-Right Port)", "pvc", pvcMesh,
            g.ramp.transformAtSH(g.xCenter, sPvcFront, pvcROut));

    // 2x S-P04A/B Semicircular V-Cradles (142 x 62 x 9 mm, R = 57.5 mm) + 2x 4" Steel U-Clamps
    auto cradleMesh = MeshFactory::createVCradle(g.cradleW, g.tPly, g.cradleH, pvcROut + 0.5f, pvcROut);
    auto uClampMesh = MeshFactory::createUClamp(pvcROut + 0.5f, 18.0f, 2.5f, 18.0f);
    for (int i = 0; i < 2; ++i) {
        float yc = g.cradleY[i];
        std::string nm = (i == 0) ? "PVC V-Cradle Front S-P04A (Y=410)" : "PVC V-Cradle Rear S-P04B (Y=508)";
        addPart("S-P04", nm, "plywood", cradleMesh, g.ramp.transformAtYH(g.xCenter, yc, 0.0f));
        addPart("S-HW", i==0 ? "4\" Steel U-Clamp Front" : "4\" Steel U-Clamp Rear", "metal", uClampMesh,
                g.ramp.transformAtYH(g.xCenter, yc + 16.0f, pvcROut),
                DynamicBinding::Static, true, "Fasteners", 10, {0,60,145});
        for (float sx : {-1.0f, 1.0f}) {
            addPart("S-HW", "M6x25 U-Clamp Bolt", "metal", boltM4Mesh,
                    g.ramp.transformAtYH(g.xCenter + sx*(pvcROut + 10.0f), yc + 16.0f, 4.0f),
                    DynamicBinding::Static, true, "Fasteners", 10, {0,60,155});
        }
    }

    // Matte-black EVA Front Exit Light Baffle Collar (soft flexible skirt Y=370..376 mm)
    addPart("S-EVA", "Matte-Black EVA Front Exit Light Baffle", "eva_black",
            MeshFactory::createBox(g.pvcOD * 0.92f, 6.0f, 24.0f),
            g.ramp.transformAtSH(g.xCenter, sPvcFront - 3.0f, g.pvcOD - 12.0f));

    // =========================================================================
    // 5.3 MEASUREMENT CHAMBER SENSORS (EC-01 ELEVATED UPPER-RIGHT SIDE HC-SR04 + LEFT TCS34725)
    // =========================================================================
    float sSens = g.ramp.sFromY(g.ySensPlane);
    // EC-01 Elevated Upper-Right Side HC-SR04:
    //   Aimed from Upper-Right (+X, +h) directly at Bottom-Center Reference P_ref = (X_c=189, Y_sens=403, h=3.1 mm)
    //   Angle from vertical top (+Z_ramp): alpha = +35.0 deg -> Ry(+35°) rotates +Z_ramp to (+sin35, 0, +cos35)!
    //   Face center sits at (X = 189 + 165*sin35 = 283.6, h = 3.1 + 165*cos35 = 138.3 mm) -> +67.7 mm OUTSIDE 4" PVC OD!
    float alphaRad = g.hcElevAngleFromTopDeg * kDeg2Rad;
    float xHcFace  = g.xCenter + g.hcD0Perp * std::sin(alphaRad); // 283.6 mm
    float hHcFace  = g.pvcWall + g.hcD0Perp * std::cos(alphaRad); // 138.3 mm
    glm::mat4 hcFrame = g.ramp.transformAtSH(xHcFace, sSens, hHcFace) * Ry(g.hcElevAngleFromTopDeg);

    // Side Cantilever Support Tower bolted solidly on top of Right Ramp Cheek (X=369..378, Y=363..443)
    float armH = hHcFace - 3.5f;
    float towerH = (armH + g.tPly * 0.5f) - g.cheekAboveLiner;
    addPart("S-P06", "EC-01 HC-SR04 Right-Cheek Side Tower S-P06A", "plywood",
            MeshFactory::createBox(g.tPly, g.hcCleatLen, towerH),
            g.ramp.transformAtSH(g.fruitXMax + g.tPly*0.5f, sSens, g.cheekAboveLiner + towerH*0.5f));
    // Horizontal Cantilever Arm spanning inward from Right Cheek (X=369) cleanly flush to rear face of angled plate (X=305)
    float armLen = std::max(30.0f, g.fruitXMax - (xHcFace + 21.5f));
    addPart("S-P06", "EC-01 HC-SR04 Side Cantilever Arm S-P06B", "plywood",
            MeshFactory::createBox(armLen, g.hcCleatLen * 0.7f, g.tPly),
            g.ramp.transformAtSH(g.fruitXMax - armLen*0.5f, sSens, armH));
    // 35°-Angled Flat HC-SR04 Sensor Mounting Plate (76 W x 90 L x 9 T mm) — strictly normal to beam!
    addPart("S-P06", "EC-01 HC-SR04 35° Angled Sensor Plate S-P06C", "plywood_dark",
            MeshFactory::createBox(g.hcCapW, g.hcCapLen, g.tPly),
            hcFrame * T(0.0f, 0.0f, g.tPly*0.5f));
    // HC-SR04 PCB (45 x 20 x 2 mm) on outer face & Dual Ø16 mm Silver Transducer Cans protruding cleanly inward toward orange!
    addPart("S-HC04", "HC-SR04 Ultrasonic PCB (EC-01 alpha=35°, d0=165)", "pcb_blue",
            MeshFactory::createBox(g.hcPcbH, g.hcPcbW, 2.0f),
            hcFrame * T(0.0f, 0.0f, g.tPly + 1.5f));
    auto hcCanMesh = MeshFactory::createCylinder(g.hcTransOD*0.5f, 12.5f, 20, 'Z');
    for (float sy : {-g.hcTransPitch*0.5f, +g.hcTransPitch*0.5f}) {
        addPart("S-HC04", sy < 0 ? "HC-SR04 Transducer TX (Ø16, EC-01)" : "HC-SR04 Transducer RX (Ø16, EC-01)", "metal",
                hcCanMesh, hcFrame * T(0.0f, sy, 4.25f));
    }
    // 20x20 L-brackets securing side tower onto Right Ramp Cheek
    addPart("S-HW", "20x20 L-Bracket (EC-01 HC-SR04 Tower)", "metal", l20Mesh,
            g.ramp.transformAtSH(g.fruitXMax, sSens, g.cheekAboveLiner) * Rz(180.0f),
            DynamicBinding::Static, true, "Fasteners", 11, {95, 75, 110});

    // TCS34725 Adjustable Side Bracket S-P07 + Sensor PCB + EVA Optical Hood at 60° from bottom on LEFT (-X) pipe wall!
    // Angle from bottom (-Z): 60° on left -> radial outward vector = (-sin(60°), 0, -cos(60°)) = (-0.866, 0, -0.500)
    float rTcsMount = pvcRIn + g.tcsSetback; // 63.9 mm from pipe center
    glm::mat4 pipeSensCenter = g.ramp.transformAtSH(g.xCenter, sSens, pvcROut);
    // Rotate around +Y so local -X points along (-sin60, 0, -cos60): angle = -(90 - 60) = -30° around +Y?
    // Check: Ry(+30°) maps (-1,0,0) -> (-cos30, 0, +sin30)... we want (-sin60, 0, -cos60) = (-0.866, 0, -0.5).
    // Ry(-30°) maps (-1,0,0) -> (-cos30, 0, -sin30) = (-0.866, 0, -0.500)!! EXACT!
    glm::mat4 tcsFrame = pipeSensCenter * Ry(-30.0f) * T(-rTcsMount, 0.0f, 0.0f);
    addPart("S-P07", "TCS34725 Adjustable Bracket S-P07 (52x36x3)", "acrylic",
            MeshFactory::createBox(g.tAcr, g.tcsBrktW, g.tcsBrktH),
            tcsFrame * T(-4.0f, 0.0f, 0.0f));
    addPart("S-TCS", "TCS34725 RGB Sensor PCB (20.4x20.4, 0x29)", "pcb_purple",
            MeshFactory::createBox(2.2f, g.tcsPcbW, g.tcsPcbH),
            tcsFrame * T(-1.0f, 0.0f, 0.0f));
    addPart("S-TCS", "TCS34725 White Illumination LED", "horn_white",
            MeshFactory::createBox(2.0f, 4.0f, 4.0f),
            tcsFrame * T(1.0f, 4.5f, 0.0f));
    // Matte-black EVA optical light hood bridging TCS34725 to PVC cutout
    addPart("S-EVA", "TCS34725 Matte-Black EVA Optical Hood", "eva_black",
            MeshFactory::createBox(12.0f, 28.0f, 28.0f),
            tcsFrame * T(5.0f, 0.0f, 0.0f));

    // =========================================================================
    // 5.4 SERVO S1 — MAIN RELEASE GATE (AUD-F03: SHAFT h=18, BLADE ABOVE v=0..+34!)
    // =========================================================================
    float sGate = g.ramp.sFromY(g.s1YGate);
    // S-P08A Servo Mounting Post on RIGHT side (X = 252 + 8..270, sits behind/around SG90 body!)
    addPart("S-P08A", "S1 Servo Mounting Post S-P08A (75x35x9)", "plywood",
            MeshFactory::createBox(g.s1PostW, g.tPly, g.s1PostH),
            g.ramp.transformAtSH(g.s1PivotX + 12.0f, sGate - 9.0f, g.s1PostH*0.5f));
    // S-P08B 12° Beveled Stopper Block on LEFT side (contact at X_stop = 132 mm!)
    addPart("S-P08B", "S1 12° Beveled Stopper Block S-P08B (60x35x9)", "plywood",
            MeshFactory::createBox(g.s1StopW, g.tPly, g.s1StopH),
            g.ramp.transformAtSH(g.s1StopX - g.s1StopW*0.5f, sGate - 5.0f, g.s1StopH*0.5f));
    // Low-friction PTFE tape pad on stopper face
    addPart("S-P08B", "PTFE Anti-Friction Stopper Pad", "liner",
            MeshFactory::createBox(12.0f, 1.5f, 34.0f),
            g.ramp.transformAtSH(g.s1StopX - 4.0f, sGate - 0.5f, g.s1ShaftH + 17.0f));

    // FIXED SG90 Servo Body (shaft axis strictly at X=252, Y_gate=364, h=18.0 mm!)
    glm::mat4 s1PivotBase = g.ramp.transformAtYH(g.s1PivotX, g.s1YGate, g.s1ShaftH);
    addPart("S-SG90", "Servo S1 SG90 Body (FIXED)", "servo_blue",
            MeshFactory::createBox(g.s1BodyL, g.s1BodyH, g.s1BodyW),
            s1PivotBase * T(5.5f, -g.s1BodyH*0.5f - 4.0f, 0.0f));
    // SG90 Mounting Ears (fixed flanges)
    addPart("S-SG90", "Servo S1 SG90 Mounting Ears", "servo_blue",
            MeshFactory::createBox(32.5f, 2.5f, g.s1BodyW),
            s1PivotBase * T(5.5f, -8.0f, 0.0f));

    // DYNAMIC S1 SHAFT RIG (Rotates rigidly around S1 shaft axis via Kinematics::s1ShaftWorldTransform!)
    // Shaft cylinder along local +Y
    addPart("S-SG90", "Servo S1 Output Shaft (ROTATING)", "horn_white",
            MeshFactory::createCylinder(2.5f, 9.0f, 14, 'Y'),
            T(0.0f, -2.0f, 0.0f), DynamicBinding::S1ShaftRig);
    // White SG90 Horn Arm extending -X along boom bottom edge
    addPart("S-SG90", "Servo S1 Horn Arm (ROTATING)", "horn_white",
            MeshFactory::createBox(26.0f, 2.2f, 6.0f),
            T(-10.0f, 2.5f, 4.0f), DynamicBinding::S1ShaftRig);
    // Horn center screw
    addPart("S-HW", "S1 Horn Center Screw M2", "metal",
            MeshFactory::createCylinder(1.8f, 3.0f, 10, 'Y'),
            T(0.0f, 4.0f, 0.0f), DynamicBinding::S1ShaftRig, true, "Fasteners", 16);
    // S-P09 Lightened Boom Blade (124 x 34 x 3 mm, mounted ABOVE shaft v=0..+34 so +90° swings OUTWARD!)
    addPart("S-P09", "S1 Boom Release Paddle S-P09 (124x34x3, v=0..+34)", "acrylic",
            MeshFactory::createLightenedBoom(g.s1BoomLen, g.s1BoomH, g.tAcr),
            T(0.0f, 0.0f, 0.0f), DynamicBinding::S1ShaftRig);

    // EC-01 S-P09B: Gate-Integrated Rounded Dual-Pin Self-Centering Cradle Stopper!
    // 2x smooth Ø11 mm (R=5.5) x 16 mm golden-nylon vertical bumper cylinders at X = X_c ± 14 (u = -63 ± 14 = -77 & -49),
    // v = +8..+24 (h = 26..42 mm when closed), projecting +5.5 mm upstream (+Y_ramp) — retracts OUTWARD w/ S-P09!
    float uCenter = g.xCenter - g.s1PivotX; // 189 - 252 = -63.0 mm
    float vPinMid = 0.5f * (g.s1PinVMin + g.s1PinVMax); // 16.0 mm
    float pinH    = g.s1PinVMax - g.s1PinVMin;          // 16.0 mm
    float yPinCenter = g.tAcr * 0.5f + g.s1PinProj - g.s1PinRadius; // front tangent on blade rear, rear tangent at +5.5 mm!
    auto roundPinMesh = MeshFactory::createCylinder(g.s1PinRadius, pinH, 20, 'Z');
    auto pinCapMesh   = MeshFactory::createOblateSphere(g.s1PinRadius, g.s1PinRadius, 3.0f, 10, 16);
    for (int side : {-1, +1}) {
        float uPin = uCenter + side * g.s1PinHalfSpan;
        std::string pName = (side < 0) ? "S1 Rounded Stopper Pin Left S-P09B (Ø11, EC-01)"
                                       : "S1 Rounded Stopper Pin Right S-P09B (Ø11, EC-01)";
        addPart("S-P09B", pName, "nylon_stopper", roundPinMesh,
                T(uPin, yPinCenter, vPinMid), DynamicBinding::S1ShaftRig);
        // Smooth domed top & bottom end-caps (zero sharp edges!)
        addPart("S-P09B", "Rounded Pin Dome Cap Top", "nylon_stopper", pinCapMesh,
                T(uPin, yPinCenter, g.s1PinVMax), DynamicBinding::S1ShaftRig);
        addPart("S-P09B", "Rounded Pin Dome Cap Bottom", "nylon_stopper", pinCapMesh,
                T(uPin, yPinCenter, g.s1PinVMin), DynamicBinding::S1ShaftRig);
        // M2 fastening screw from front face of S-P09 blade into stopper pin
        addPart("S-HW", "M2 Stopper Pin Screw", "metal",
                MeshFactory::createCylinder(1.4f, 6.0f, 8, 'Y'),
                T(uPin, -1.5f, vPinMid), DynamicBinding::S1ShaftRig, true, "Fasteners", 16);
    }
    // Slim rear stiffening bar tying the two stopper pins across S-P09 center
    addPart("S-P09B", "S-P09B Stopper Backing Saddle (38x14x2)", "nylon_stopper",
            MeshFactory::createBox(2.0f * g.s1PinHalfSpan + 8.0f, 2.0f, pinH - 2.0f),
            T(uCenter, g.tAcr*0.5f + 1.0f, vPinMid), DynamicBinding::S1ShaftRig);

    // =========================================================================
    // 5.5 SERVO S2 — OVERHEAD GANTRY & FLOORLESS SWEEPING CHUTE
    // =========================================================================
    // 2x S-P10B Gantry Posts with EXACT 14.0° Top Bevel (110.2 F -> 118.9 R mm) on top of Left & Right Cheeks!
    float postSpanY = g.s2PostW; // 35 mm
    float postYStart = g.s2PivotY - postSpanY * 0.5f;
    float hBaseAtPostF = g.ramp.zDeckAtY(postYStart) + g.cheekAboveLiner; // cheek top edge Z!
    // Post sits flush on cheek top (h = +22) up to gantry crossbar underside (h = +108 -> net perp height = 86 mm!)
    float postVerticalH = (g.s2GantryUnderH - g.cheekAboveLiner) / g.ramp.cosR(); // ~88.6 mm
    auto s2PostMesh = MeshFactory::createTrapezoidY(g.tPly, postSpanY, postVerticalH, postVerticalH + postSpanY * g.ramp.tanR());
    addPart("S-P10B", "S2 Gantry Post Left S-P10B (14° Top Bevel)", "plywood", s2PostMesh,
            T(g.tPly*0.5f, postYStart, hBaseAtPostF));
    addPart("S-P10B", "S2 Gantry Post Right S-P10B (14° Top Bevel)", "plywood", s2PostMesh,
            T(g.fruitXMax + g.tPly*0.5f, postYStart, hBaseAtPostF));

    // S-P10A Widened Gantry Crossbar (378 W x 62 D x 9 T mm, Y = 256..318 -> extra 6 mm front lip for S-P14!)
    float yCrossMid = 0.5f * (g.s2GantryYF + g.s2GantryYR); // 287.0 mm
    addPart("S-P10A", "S2 Overhead Crossbar S-P10A (378x62x9, AUD-F01)", "plywood",
            MeshFactory::createBox(g.s2CrossW, g.s2CrossD, g.tPly),
            g.ramp.transformAtYH(g.xCenter, yCrossMid, g.s2GantryUnderH + g.tPly*0.5f));

    // 4x 20x20 L-brackets joining S-P10B posts to S-P10A crossbar
    addPart("S-HW", "20x20 L-Bracket (Gantry Corner L)", "metal", l20Mesh,
            g.ramp.transformAtYH(g.fruitXMin, g.s2PivotY, g.s2GantryUnderH) * Rx(180.0f),
            DynamicBinding::Static, true, "Fasteners", 18, {-25,0,120});
    addPart("S-HW", "20x20 L-Bracket (Gantry Corner R)", "metal", l20Mesh,
            g.ramp.transformAtYH(g.fruitXMax, g.s2PivotY, g.s2GantryUnderH) * Rx(180.0f) * Rz(180.0f),
            DynamicBinding::Static, true, "Fasteners", 18, {25,0,120});

    // S-P10C Plywood Collar Support Block (46 x 46 x 9 mm, Ø12.5 mm bore) directly beneath S-P10A at (X=189, Y=290)
    addPart("S-P10C", "S2 Collar Support Block S-P10C (46x46x9, Ø12.5)", "plywood_dark",
            MeshFactory::createCollarBlock(g.s2CollarSize, g.s2CollarSize, g.tPly, g.s2CollarBore*0.5f),
            g.ramp.transformAtYH(g.s2PivotX, g.s2PivotY, g.s2GantryUnderH - g.tPly*0.5f));

    // FIXED MG996R Metal Gear Servo Body seated through S-P10A at (X=189, Y=290)
    glm::mat4 s2ServoMount = g.ramp.transformAtYH(g.s2PivotX, g.s2PivotY, g.s2GantryTopH);
    addPart("S-MG99", "Servo S2 MG996R Body (FIXED)", "servo_black",
            MeshFactory::createBox(g.s2BodyL, g.s2BodyW, g.s2BodyH),
            s2ServoMount * T(0.0f, 0.0f, g.s2BodyH*0.5f - 8.0f));
    // MG996R Mounting Flanges + 4x M4 bolts
    addPart("S-MG99", "Servo S2 MG996R Mounting Flanges", "servo_black",
            MeshFactory::createBox(54.5f, g.s2BodyW, 3.0f),
            s2ServoMount * T(0.0f, 0.0f, 1.5f));
    for (float sx : {-24.5f, 24.5f}) for (float sy : {-5.0f, 5.0f}) {
        addPart("S-HW", "M4x25 MG996R Mounting Bolt", "metal", headM4Mesh,
                s2ServoMount * T(sx, sy, 4.5f), DynamicBinding::Static, true, "Fasteners", 19, {0,0,180});
    }

    // DYNAMIC S2 SHAFT RIG (Relative to S2 shaft world transform at h=0 on liner, rotating around +Z_ramp!)
    // Output spline shaft extending downward from MG996R through S-P10C collar
    addPart("S-MG99", "Servo S2 Output Shaft (ROTATING)", "metal",
            MeshFactory::createCylinder(3.0f, 18.0f, 16, 'Z'),
            T(0.0f, 0.0f, g.s2GantryUnderH - 6.0f), DynamicBinding::S2ShaftRig);
    // 25T Aluminum Metal Disc Horn (Ø20 mm)
    addPart("S-MG99", "25T Aluminum Servo Horn (ROTATING)", "metal",
            MeshFactory::createCylinder(10.5f, 5.0f, 20, 'Z'),
            T(0.0f, 0.0f, g.s2GantryUnderH - g.tPly - 2.5f), DynamicBinding::S2ShaftRig);
    // S-P11C Top Acrylic Tie-Bar (136 x 28 x 3 mm) bolted directly under 25T horn (h = 94.5 mm!)
    float hTieBar = g.s2GantryUnderH - g.tPly - 6.5f; // ~92.5 mm
    addPart("S-P11", "S2 Chute Top Tie-Bar S-P11C (136x28x3)", "acrylic",
            MeshFactory::createBox(g.s2TieBarW, g.s2TieBarD, g.tAcr),
            T(0.0f, 0.0f, hTieBar), DynamicBinding::S2ShaftRig);

    // 2x S-P11D Vertical Acrylic Drop Tabs (56 H x 25 W x 3 T mm) connecting Tie-Bar down to Chute Walls!
    float halfThr = g.s2ChuteThroatW * 0.5f;
    float halfTip = g.s2ChuteTipW * 0.5f;
    float Ltot    = g.s2ChuteLFront + g.s2ChuteLRear;
    float taperDeg = std::atan2(halfThr - halfTip, Ltot) * kRad2Deg;
    float wallLen  = std::hypot(Ltot, halfThr - halfTip);
    float yWallMid = (g.s2ChuteLRear - g.s2ChuteLFront) * 0.5f;
    float xWallMid = 0.5f * (halfThr + halfTip) + g.tAcr * 0.5f;
    float zWallMid = g.s2ChuteHoverH + g.s2ChuteWallH * 0.5f;

    auto dropTabMesh = MeshFactory::createBox(g.tAcr, g.s2DropTabW, g.s2DropTabH);
    auto chuteWallMesh = MeshFactory::createBox(g.tAcr, wallLen, g.s2ChuteWallH);
    for (int side : {-1, +1}) {
        addPart("S-P11", side < 0 ? "S2 Chute Drop Tab L S-P11D" : "S2 Chute Drop Tab R S-P11D", "acrylic",
                dropTabMesh, T(side * (halfThr + g.tAcr*0.5f), 0.0f, hTieBar - g.s2DropTabH*0.5f), DynamicBinding::S2ShaftRig);
        // 15x15 L-bracket at tie-bar / drop-tab corner
        addPart("S-HW", "15x15 L-Bracket (S2 Chute)", "metal", l15Mesh,
                T(side * halfThr, 0.0f, hTieBar - g.tAcr*0.5f) * Rx(180.0f) * Rz(side < 0 ? 0.0f : 180.0f),
                DynamicBinding::S2ShaftRig, true, "Fasteners", 20);
        // Tapered S-P11A/B Chute Side Wall (floats +5.0 mm above ramp liner!)
        addPart("S-P11", side < 0 ? "S2 Chute Wall Left S-P11A (174x48x3)" : "S2 Chute Wall Right S-P11B (174x48x3)", "acrylic",
                chuteWallMesh,
                T(side * xWallMid, yWallMid, zWallMid) * Rz(-side * taperDeg),
                DynamicBinding::S2ShaftRig);
    }

    // =========================================================================
    // AUD-F01 REMEDIATED FRONT-BAY OVERHEAD GUARD (S-P14 + 2x S-P14B + 40x16 Plates + Thumbscrews)
    // =========================================================================
    float sGuardMid = g.ramp.sFromY(g.guardYF) + g.guardSlopeL * 0.5f;
    // S-P14 Pure Rectangle Clear Acrylic Guard (378 W x 160 L x 3 T mm at h = +117.0..+120.0 mm!)
    addPart("S-P14", "Front-Bay Clear Acrylic Guard S-P14 (378x160x3 @ h=+117)", "acrylic_clear",
            MeshFactory::createBox(g.guardW, g.guardSlopeL, g.tAcr),
            g.ramp.transformAtSH(g.xCenter, sGuardMid, g.guardHBot + g.tAcr*0.5f));

    // 2x S-P14B Front Guard Support Posts (95 H x 24 W x 9 T mm flush ON TOP of Ramp Cheeks h=22..117!)
    float yPostMid = 0.5f * (g.guardPostYF + g.guardPostYR); // 127.0 mm
    auto guardPostMesh = MeshFactory::createBox(g.tPly, g.guardPostW, g.guardPostH);
    auto mendPlateMesh = MeshFactory::createBox(g.tMending, g.mendingW, g.mendingH);
    for (int side : {-1, +1}) {
        float xPost = (side < 0) ? (g.tPly * 0.5f) : (g.fruitXMax + g.tPly * 0.5f);
        float xOuterFace = (side < 0) ? (-g.tMending * 0.5f) : (g.fruitXMax + g.tPly + g.tMending * 0.5f);
        float xInnerFace = (side < 0) ? g.fruitXMin : g.fruitXMax;
        addPart("S-P14B", side < 0 ? "Front Guard Post Left S-P14B (95x24x9)" : "Front Guard Post Right S-P14B (95x24x9)", "plywood",
                guardPostMesh, g.ramp.transformAtYH(xPost, yPostMid, g.cheekAboveLiner + g.guardPostH*0.5f));
        // Outer 40x16x1.5 mm steel mending plate splicing S-P14B to outer Ramp Cheek face!
        addPart("S-HW", side < 0 ? "40x16 Steel Mending Plate L (AUD-F01)" : "40x16 Steel Mending Plate R (AUD-F01)", "metal",
                mendPlateMesh, g.ramp.transformAtYH(xOuterFace, yPostMid, g.cheekAboveLiner),
                DynamicBinding::Static, true, "Fasteners", 27, {side*45.0f, -55.0f, 120.0f});
        // Top inward 20x20 L-bracket at h = 97..117 mm (+13.8 mm WC exact-sphere clearance above Ø90!)
        addPart("S-HW", "20x20 L-Bracket (Guard Top Support)", "metal", l20Mesh,
                g.ramp.transformAtYH(xInnerFace, yPostMid, g.guardHBot) * Rx(180.0f) * Rz(side < 0 ? 0.0f : 180.0f),
                DynamicBinding::Static, true, "Fasteners", 27, {side*20.0f, -55.0f, 160.0f});
    }
    // 4x M4 Tool-Free Thumbscrews securing S-P14 to S-P14B front posts & widened S-P10A front lip
    const float thPts[4][2] = {{18.0f, 127.0f}, {360.0f, 127.0f}, {45.0f, 263.5f}, {333.0f, 263.5f}};
    for (int i = 0; i < 4; ++i) {
        addPart("S-HW", "M4 Thumbscrew (Guard Fastener)", "servo_black", thumbMesh,
                g.ramp.transformAtYH(thPts[i][0], thPts[i][1], g.guardHBot + g.tAcr + 3.5f),
                DynamicBinding::Static, true, "Fasteners", 27, {0, -55, 225});
    }

    // =========================================================================
    // 5.7 SORTING BINS (3 TRUE HOLLOW 5-WALL COMMERCIAL CONTAINERS ON TABLETOP Z=0!)
    // =========================================================================
    auto binMesh = MeshFactory::createHollowBin(g.binOuterW, g.binOuterD, g.binOuterH, g.binWall);
    const char* binMats[3] = {"bin_w1", "bin_w2", "bin_w3"};
    float yBinMid = 0.5f * (g.binYF + g.binYR); // 35.0 mm (spans -45..+115 mm)
    for (size_t i = 0; i < g.bins.size() && i < 3; ++i) {
        float xBinMid = 0.5f * (g.bins[i].xMin + g.bins[i].xMax);
        std::string bName = "Hollow Sorting Bin " + g.bins[i].id + " — " + g.bins[i].name + " (114x160x75)";
        addPart("S-BIN", bName, binMats[i], binMesh,
                T(xBinMid, yBinMid, g.binZBot),
                DynamicBinding::Static, false, "Sorting Bins", 21, {(i==0?-40.0f:(i==2?40.0f:0.0f)), -145.0f, 0.0f});
    }

    // =========================================================================
    // 5.8 OPEN ELECTRONICS BAY (X = 382..490, Y = 150..480) & ROUTED WIRING LOOMS
    // =========================================================================
    float xElecMid = 0.5f * (g.elecXMin + g.elecXMax); // 436.0 mm
    float yElecMid = 0.5f * (g.elecYMin + g.elecYMax); // 315.0 mm
    float zElecTop = g.tPly * 2.0f; // 18.0 mm (Baseboard 9 mm + Sub-panel 9 mm)

    // S-P13 Open Electronics Sub-Panel (330 x 108 x 9 mm)
    addPart("S-P13", "Open Electronics Sub-Panel S-P13 (330x108x9)", "plywood",
            MeshFactory::createBox(g.elecPanelW, g.elecPanelL, g.tPly),
            T(xElecMid, yElecMid, g.tPly + g.tPly*0.5f));

    // S-P13B OLED 30° Angled Pedestal at front of Electronics Bay (Y = 175 mm, tilted toward front -Y operator!)
    glm::mat4 oledFrame = T(xElecMid, 175.0f, zElecTop + 18.0f) * Rx(-g.oledTiltDeg);
    addPart("S-P13B", "OLED 30° Angled Pedestal S-P13B (82x40x9)", "plywood",
            MeshFactory::createBox(g.oledPedW, g.tPly, g.oledPedH), oledFrame);
    addPart("S-OLED", "0.96\" SSD1306 OLED PCB (27x27, 0x3C)", "pcb_blue",
            MeshFactory::createBox(g.oledPcb, 2.0f, g.oledPcb), oledFrame * T(0.0f, -5.5f, 1.0f));
    addPart("S-OLED", "OLED Active Screen Glass (128x64)", "pcb_dark",
            MeshFactory::createBox(23.0f, 1.2f, 14.0f), oledFrame * T(0.0f, -6.8f, 2.0f));

    // 400-pt Breadboard (83 x 55 x 9 mm) + ESP32 DOIT DevKit V1 (51.5 x 28 x 3 mm) + RF Shield + USB + 1k/2k Divider
    addPart("S-ESP", "400-pt Solderless Breadboard (83x55)", "breadboard",
            MeshFactory::createBox(g.bbW, g.bbL, 9.0f), T(xElecMid, 260.0f, zElecTop + 4.5f));
    addPart("S-ESP", "ESP32 DOIT DevKit V1 30-Pin PCB", "pcb_dark",
            MeshFactory::createBox(g.esp32W, g.esp32L, 2.5f), T(xElecMid, 258.0f, zElecTop + 15.0f));
    addPart("S-ESP", "ESP32 WROOM-32 Metal RF Shield", "metal",
            MeshFactory::createBox(18.0f, 22.0f, 3.2f), T(xElecMid, 270.0f, zElecTop + 17.8f));
    addPart("S-ESP", "ESP32 Micro-USB Port (Rail A 5V/2A)", "metal",
            MeshFactory::createBox(8.0f, 6.0f, 3.2f), T(xElecMid, 232.0f, zElecTop + 17.4f));
    // 1kΩ & 2kΩ ECHO Voltage Divider Resistors on breadboard
    addPart("S-ESP", "R1 = 1.0 kΩ ECHO Divider Resistor", "brass",
            MeshFactory::createCylinder(1.5f, 9.0f, 10, 'Y'), T(xElecMid - 20.0f, 278.0f, zElecTop + 11.5f));
    addPart("S-ESP", "R2 = 2.0 kΩ ECHO Divider Resistor", "brass",
            MeshFactory::createCylinder(1.5f, 9.0f, 10, 'Y'), T(xElecMid - 20.0f, 290.0f, zElecTop + 11.5f));

    // Power Distribution Section (Rear half of S-P13: Y = 330..470 mm)
    // 6-Way Star GND Screw Terminal Block
    addPart("S-PWR", "6-Way Star GND Screw Terminal Block", "servo_black",
            MeshFactory::createBox(54.0f, 22.0f, 14.0f), T(xElecMid, 345.0f, zElecTop + 7.0f));
    // 1000 µF 16V Electrolytic Buffer Capacitor (cylindrical radial can) + 100 nF Ceramic Cap
    addPart("S-PWR", "1000 µF / 16V Servo Buffer Capacitor", "servo_blue",
            MeshFactory::createCylinder(6.5f, 20.0f, 16, 'Z'), T(xElecMid - 20.0f, 382.0f, zElecTop + 10.0f));
    addPart("S-PWR", "100 nF Ceramic Noise-Shunt Capacitor", "brass",
            MeshFactory::createBox(4.0f, 6.0f, 6.0f), T(xElecMid + 2.0f, 382.0f, zElecTop + 5.0f));
    // 4A Inline Fuse Holder
    addPart("S-PWR", "4A Inline Blade/Glass Fuse Holder", "wire_red",
            MeshFactory::createBox(12.0f, 34.0f, 12.0f), T(xElecMid + 24.0f, 388.0f, zElecTop + 6.0f));
    // 10A Rocker Power Switch (Rail B Servo Power)
    addPart("S-PWR", "10A Rocker Switch (Servo Rail B)", "wire_red",
            MeshFactory::createBox(15.0f, 22.0f, 16.0f), T(xElecMid + 22.0f, 438.0f, zElecTop + 8.0f));
    // DC 5V/3A Barrel Jack Adapter Input Block
    addPart("S-PWR", "DC 5V/3A Barrel Power Jack (Rail B)", "servo_black",
            MeshFactory::createBox(18.0f, 24.0f, 14.0f), T(xElecMid - 18.0f, 452.0f, zElecTop + 7.0f));

    // Separated Physical Wiring Looms (Top I2C/ECHO Signal Loom >= 35 mm above Bottom 20 AWG Servo Power Loom!)
    // 1) I2C & ECHO Signal Loom (Blue) from ESP32 -> up Right Cheek -> EC-01 Side HC-SR04 (shorter!) & TCS34725
    addPart("S-WIRE", "I2C & ECHO Top Signal Loom (24 AWG, >=35mm sep)", "wire_blue",
            MeshFactory::createCableTube({
                {xElecMid - 15.0f, 275.0f, zElecTop + 18.0f},
                {382.0f, 340.0f, 155.0f},
                {374.0f, g.ySensPlane, 225.0f},
                {xHcFace + 18.0f, g.ySensPlane, g.ramp.zDeckAtY(g.ySensPlane) + hHcFace + 10.0f}
            }, 2.0f), I);
    // 2) OLED I2C Short Ribbon (Yellow)
    addPart("S-WIRE", "OLED I2C Bus Cable (SDA21/SCL22)", "wire_yellow",
            MeshFactory::createCableTube({
                {xElecMid - 6.0f, 232.0f, zElecTop + 15.0f},
                {xElecMid - 6.0f, 200.0f, zElecTop + 18.0f},
                {xElecMid,        180.0f, zElecTop + 22.0f}
            }, 1.8f), I);
    // 3) High-Current 20 AWG Servo +5V Power Loom (Red) along LOWER Right Cheek -> S2 MG996R & S1 SG90
    addPart("S-WIRE", "Servo Rail B +5V Power Loom (20 AWG Red)", "wire_red",
            MeshFactory::createCableTube({
                {xElecMid - 15.0f, 382.0f, zElecTop + 10.0f},
                {383.0f, 355.0f, 95.0f},
                {374.0f, 295.0f, 115.0f},
                {365.0f, 290.0f, g.ramp.zDeckAtY(290.0f) + g.s2GantryTopH + 12.0f},
                {212.0f, 290.0f, g.ramp.zDeckAtY(290.0f) + g.s2GantryTopH + 15.0f}
            }, 2.4f), I);
    // 4) S1 Servo PWM + Power Cable (Orange)
    addPart("S-WIRE", "Servo S1 Cable (GPIO 23 + Rail B)", "wire_orange",
            MeshFactory::createCableTube({
                {xElecMid - 10.0f, 345.0f, zElecTop + 12.0f},
                {382.0f, 360.0f, 118.0f},
                {358.0f, 360.0f, g.ramp.zDeckAtY(360.0f) + 20.0f},
                {g.s1PivotX + 18.0f, g.s1YGate - 10.0f, g.ramp.zDeckAtY(g.s1YGate) + 20.0f}
            }, 2.0f), I);
    // 5) Star GND Return Cable (Black, 20 AWG)
    addPart("S-WIRE", "Star GND Main Return (20 AWG Black)", "wire_black",
            MeshFactory::createCableTube({
                {xElecMid - 18.0f, 445.0f, zElecTop + 8.0f},
                {xElecMid - 18.0f, 348.0f, zElecTop + 12.0f},
                {xElecMid + 12.0f, 285.0f, zElecTop + 12.0f}
            }, 2.3f), I);
}

void ModelBuilder::drawSensorVisualizations(const AppConfig& cfg, LineBatch& clippedLines,
                                            bool showHCSR04Cone, bool showTCS34725FOV) {
    const auto& g = cfg.geom;
    float sSens = g.ramp.sFromY(g.ySensPlane);
    float pvcROut = g.pvcOD * 0.5f;
    float pvcRIn  = g.pvcID * 0.5f;

    if (showHCSR04Cone) {
        // EC-01 Illustrative 15° half-angle ultrasonic cone shooting from Elevated Upper-Right Side (alpha=35°, d0=165 mm)
        // straight through the +67.8° PVC window onto the inner bottom-center reference P_ref = (X=189, Y=403, h=3.1 mm)!
        float alphaRad = g.hcElevAngleFromTopDeg * kDeg2Rad;
        float xHc = g.xCenter + g.hcD0Perp * std::sin(alphaRad);
        float hHc = g.pvcWall + g.hcD0Perp * std::cos(alphaRad);
        glm::mat4 hcF = g.ramp.transformAtSH(xHc, sSens, hHc)
                      * glm::rotate(glm::mat4(1.0f), alphaRad, glm::vec3(0, 1, 0));
        glm::vec3 apex = glm::vec3(hcF * glm::vec4(0, 0, 0, 1));
        glm::vec3 u = glm::normalize(glm::vec3(hcF[0]));
        glm::vec3 v = glm::normalize(glm::vec3(hcF[1]));
        glm::vec3 aimDown = -glm::normalize(glm::vec3(hcF[2])); // points directly at P_ref!

        // Red 20 mm dead-zone ring (cleanly OUTSIDE the 4" PVC OD!)
        float rDead = 8.0f + g.hcDeadZone * std::tan(g.hcBeamHalfDeg * kDeg2Rad);
        clippedLines.addCircle(apex + aimDown * g.hcDeadZone, u, v, rDead, 24, {0.95f, 0.20f, 0.20f, 0.90f});
        // Cyan 15° beam cone reaching P_ref at d0 = 165.0 mm
        float rRef = 8.0f + g.hcD0Perp * std::tan(g.hcBeamHalfDeg * kDeg2Rad);
        glm::vec3 cRef = apex + aimDown * g.hcD0Perp;
        clippedLines.addCircle(cRef, u, v, rRef, 28, {0.05f, 0.72f, 0.92f, 0.85f});
        for (int i = 0; i < 8; ++i) {
            float a = 2.0f * kPi * i / 8.0f;
            glm::vec3 rim = cRef + (u * std::cos(a) + v * std::sin(a)) * rRef;
            clippedLines.addLine(apex, rim, {0.05f, 0.72f, 0.92f, 0.65f});
        }
        // Centerline ray & small golden target cross at P_ref
        clippedLines.addArrow(apex, cRef, {0.02f, 0.50f, 0.98f, 0.95f}, 10.0f);
        clippedLines.addCircle(cRef, u, v, 5.0f, 12, {0.98f, 0.80f, 0.12f, 1.0f});
    }

    if (showTCS34725FOV) {
        // Illustrative TCS34725 Field of View cone pointing radially inward from 60° left port toward orange center
        glm::mat4 pipeC = g.ramp.transformAtSH(g.xCenter, sSens, pvcROut);
        glm::mat4 tcsF  = pipeC * glm::rotate(glm::mat4(1.0f), -30.0f * kDeg2Rad, glm::vec3(0,1,0))
                                * glm::translate(glm::mat4(1.0f), glm::vec3(-(pvcRIn + g.tcsSetback), 0, 0));
        glm::vec3 apex  = glm::vec3(tcsF * glm::vec4(0, 0, 0, 1));
        glm::vec3 aim   = glm::normalize(glm::vec3(tcsF[0]));  // Points inward toward pipe center!
        glm::vec3 u     = glm::normalize(glm::vec3(tcsF[1]));
        glm::vec3 v     = glm::normalize(glm::vec3(tcsF[2]));

        float reach = 45.0f; // Illustrative sample reach into fruit skin
        float rCone = reach * std::tan(g.tcsFovHalfDeg * kDeg2Rad);
        glm::vec3 cEnd = apex + aim * reach;
        clippedLines.addCircle(cEnd, u, v, rCone, 24, {0.70f, 0.22f, 0.92f, 0.85f});
        for (int i = 0; i < 8; ++i) {
            float a = 2.0f * kPi * i / 8.0f;
            clippedLines.addLine(apex, cEnd + (u * std::cos(a) + v * std::sin(a)) * rCone, {0.70f, 0.22f, 0.92f, 0.65f});
        }
        clippedLines.addArrow(apex, cEnd, {0.85f, 0.15f, 0.95f, 0.95f}, 8.0f);
    }
}

} // namespace sim

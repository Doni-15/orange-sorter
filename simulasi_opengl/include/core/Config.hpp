#pragma once
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <unordered_map>
#include "core/MathUtils.hpp"

namespace sim {

struct BinSpec {
    std::string id;
    std::string name;
    float xMin = 0.0f;
    float xMax = 0.0f;
    float targetDeg = 0.0f;
};

struct GeometrySpec {
    std::string designRevision;
    std::string sourceFigma;

    // Thicknesses (mm)
    float tPly = 9.0f;
    float tPlyTol = 0.8f;
    float tAcr = 3.0f;
    float tLiner = 1.5f;
    float tEva = 3.0f;
    float tMending = 1.5f;

    // Overall Envelope (mm)
    float baseW = 490.0f;
    float baseD = 540.0f;
    float maxH  = 345.0f;
    float fruitXMin = 9.0f;
    float fruitXMax = 369.0f;
    float fruitClearW = 360.0f;
    float xCenter = 189.0f;
    float elecXMin = 382.0f;
    float elecXMax = 490.0f;
    float elecClearW = 108.0f;

    // Ramp
    RampFrame ramp;
    float rampYRear = 535.0f;
    float rampHorizSpan = 480.0f;
    float rampSlopeLen = 494.69f;
    float rampCutLen = 495.0f;
    float rampDeckW = 360.0f;
    float cheekFrontH = 105.0f;
    float cheekRearH  = 225.0f;
    float cheekAboveLiner = 22.0f;

    // PVC Tunnel
    float pvcOD = 114.0f;
    float pvcWall = 3.10f;
    float pvcID = 107.8f;
    float pvcLen = 165.0f;
    float pvcYFront = 374.0f;
    float pvcYRear  = 534.10f;
    float pvcFrontBevelDeg = 15.0f;
    float pvcTopCutLen = 80.0f;
    float pvcTopCutW   = 74.0f;
    float pvcHcCutAngleDeg = 67.8f; // EC-01 upper-right cutout center from +Z top
    float pvcSideAngleDeg = 60.0f;
    float pvcSideCutW = 24.0f;
    float pvcSideCutH = 24.0f;
    float cradleW = 142.0f;
    float cradleH = 62.0f;
    float cradleY[2] = {405.0f, 505.0f};
    float evaBaffleYFront = 366.0f;

    // Sensors
    float sSensUpstream = 35.0f;
    float ySensPlane = 398.0f;
    float hcD0Perp = 165.0f;
    float hcElevAngleFromTopDeg = 35.0f; // EC-01 elevated upper-right side angle from +Z top
    float hcCapLen = 90.0f;
    float hcCapW   = 76.0f;
    float hcCleatLen = 115.0f;
    float hcCleatH = 36.0f;
    float hcPcbW = 45.0f;
    float hcPcbH = 20.0f;
    float hcTransOD = 16.0f;
    float hcTransPitch = 26.0f;
    float hcBeamHalfDeg = 15.0f;
    float hcDeadZone = 20.0f;

    float tcsAngleDeg = 60.0f;
    float tcsSetback = 10.0f;
    float tcsBrktW = 52.0f;
    float tcsBrktH = 36.0f;
    float tcsPcbW = 20.4f;
    float tcsPcbH = 20.4f;
    float tcsFovHalfDeg = 35.0f;

    // Servo S1 (AUD-F03 Remediated!)
    float s1YGate = 364.0f;
    float s1PivotX = 252.0f;
    float s1ShaftH = 18.0f;
    float s1StopX = 132.0f;
    float s1StopBevelDeg = 12.0f;
    float s1BoomLen = 124.0f;
    float s1BoomH = 34.0f;
    float s1BoomVMin = 0.0f;
    float s1BoomVMax = 34.0f;
    float s1BoomMassG = 22.0f;
    float s1PinRadius = 5.5f;
    float s1PinHalfSpan = 14.0f;
    float s1PinProj = 5.5f;
    float s1PinVMin = 8.0f;
    float s1PinVMax = 24.0f;
    float s1PostH = 75.0f;
    float s1PostW = 35.0f;
    float s1StopH = 60.0f;
    float s1StopW = 35.0f;
    float s1BodyL = 22.8f, s1BodyW = 12.2f, s1BodyH = 22.5f;
    float s1AngClosed = 0.0f, s1AngOpen = 90.0f;
    int   s1PwmClosed = 500, s1PwmOpen = 1500;

    // Servo S2 (AUD-F01 widened crossbar 62 mm + AUD-F05 14° post bevel!)
    float s2PivotX = 189.0f;
    float s2PivotY = 290.0f;
    float s2CrossW = 378.0f;
    float s2CrossD = 62.0f;
    float s2GantryYF = 256.0f;
    float s2GantryYR = 318.0f;
    float s2GantryUnderH = 108.0f;
    float s2GantryTopH = 117.0f;
    float s2PostW = 35.0f;
    float s2PostHFront = 110.2f;
    float s2PostHRear  = 118.9f;
    float s2CollarSize = 46.0f;
    float s2CollarBore = 12.5f;
    float s2BodyL = 40.7f, s2BodyW = 19.7f, s2BodyH = 42.9f;
    float s2ChuteLFront = 162.0f;
    float s2ChuteLRear  = 12.0f;
    float s2ChuteWallLen = 174.0f;
    float s2ChuteWallH   = 48.0f;
    float s2ChuteHoverH  = 5.0f;
    float s2ChuteThroatW = 130.0f;
    float s2ChuteTipW    = 102.0f;
    float s2TieBarW = 136.0f, s2TieBarD = 28.0f;
    float s2DropTabH = 56.0f, s2DropTabW = 25.0f;
    float s2AngW1 = -35.0f, s2AngW2 = 0.0f, s2AngW3 = 35.0f;
    int   s2PwmW1 = 1110, s2PwmW2 = 1500, s2PwmW3 = 1890;

    // Front Safety Guard (AUD-F01 Remediated!)
    float guardW = 378.0f;
    float guardSlopeL = 160.0f;
    float guardYF = 115.0f;
    float guardYR = 270.25f;
    float guardHBot = 117.0f;
    float guardPostH = 95.0f;
    float guardPostW = 24.0f;
    float guardPostYF = 115.0f;
    float guardPostYR = 139.0f;
    float mendingH = 40.0f, mendingW = 16.0f;

    // Fixed Lane Dividers S-P12
    float divX1 = 128.0f, divX2 = 250.0f;
    float divYF = 55.0f, divYR = 112.0f;
    float divSlopeL = 59.0f, divH = 40.0f, divT = 9.0f;

    // Commercial Front Bins
    float binOuterW = 114.0f, binOuterD = 160.0f, binOuterH = 75.0f, binWall = 2.0f;
    float binYF = -45.0f, binYR = 115.0f, binZBot = 0.0f;
    std::vector<BinSpec> bins;

    // Electronics Bay
    float elecPanelW = 108.0f, elecPanelL = 330.0f;
    float elecYMin = 150.0f, elecYMax = 480.0f;
    float oledPedW = 82.0f, oledPedH = 40.0f, oledTiltDeg = 30.0f;
    float esp32L = 51.5f, esp32W = 28.0f;
    float bbL = 83.0f, bbW = 55.0f;
    float oledPcb = 27.0f;

    // Fruit & Tolerances
    float fruitMinD = 50.0f, fruitNomD = 70.0f, fruitMaxD = 90.0f;
    float fruitMinG = 80.0f, fruitNomG = 180.0f, fruitMaxG = 300.0f;
    float sizeSmallMaxCm = 6.0f, sizeMedMaxCm = 8.0f;
    float tolCut = 1.5f, tolMount = 1.5f, tolWarp = 1.2f, tolServoDeg = 3.0f, tolBinPos = 3.0f, minReqWC = 5.0f;
};

struct MaterialDef {
    glm::vec3 color{0.7f};
    float alpha = 1.0f;
    float shininess = 32.0f;
    float spec = 0.3f;
    float friction = 0.2f;
    float restitution = 0.25f;
};

struct ComponentMeta {
    std::string partId;
    std::string name;
    std::string group;
    std::string material;
    int bomQty = 1;
    std::string dims;
    std::string function;
    int assemblyStep = 1;
    std::string status;
    glm::vec3 explodeOffset{0.0f};
};

struct FruitPreset {
    std::string name;
    float diameterMm = 70.0f;
    float massG = 180.0f;
    int category = 2; // 0=Mentah, 1=Set.Matang, 2=Matang
    float oblate = 1.0f;
};

struct SimConfig {
    float fixedDt = 1.0f / 240.0f;
    float gravity = 9.81f;
    float rollingFriction = 0.055f;
    float slidingFriction = 0.22f;
    float restitution = 0.22f;
    float jamSpeedThresh = 0.015f;
    float jamTimeout = 2.2f;
    float s1SpeedDegS = 133.3f;
    float s2SpeedDegS = 133.3f;
    float s1MinDeg = 0.0f, s1MaxDeg = 90.0f;
    float s2MinDeg = -38.0f, s2MaxDeg = 38.0f;
    float stabilizeS = 0.30f;
    float colorSampleS = 0.35f;
    float sizeMeasureS = 0.25f;
    float guideSettleS = 0.20f;
    float transitHoldS = 1.20f;
    float resetS = 0.35f;
    std::vector<FruitPreset> presets;
};

struct AppConfig {
    GeometrySpec geom;
    SimConfig sim;
    std::unordered_map<std::string, MaterialDef> materials;
    std::unordered_map<std::string, ComponentMeta> components;

    bool loadFromDir(const std::string& configDir, std::string& errOut);
    MaterialDef getMaterial(const std::string& name) const;
    ComponentMeta getComponent(const std::string& partId) const;
};

} // namespace sim

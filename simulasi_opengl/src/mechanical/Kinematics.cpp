#include "mechanical/Kinematics.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace sim {

int ServoState::currentPwmUs() const {
    float span = std::max(1.0f, maxDeg - minDeg);
    float t = std::clamp((currentDeg - minDeg) / span, 0.0f, 1.0f);
    return static_cast<int>(std::round(pwmMinUs + t * (pwmMaxUs - pwmMinUs)));
}

bool ServoState::atTarget(float tolDeg) const {
    return std::fabs(currentDeg - targetDeg) <= tolDeg;
}

void Kinematics::init(const AppConfig& cfg) {
    g_ = cfg.geom;

    s1.minDeg = cfg.sim.s1MinDeg;
    s1.maxDeg = cfg.sim.s1MaxDeg;
    s1.speedDegS = cfg.sim.s1SpeedDegS;
    s1.zeroDeg = g_.s1AngClosed;
    s1.currentDeg = g_.s1AngClosed;
    s1.targetDeg  = g_.s1AngClosed;
    s1.pwmMinUs   = g_.s1PwmClosed;
    s1.pwmMaxUs   = g_.s1PwmOpen;

    s2.minDeg = cfg.sim.s2MinDeg;
    s2.maxDeg = cfg.sim.s2MaxDeg;
    s2.speedDegS = cfg.sim.s2SpeedDegS;
    s2.zeroDeg = g_.s2AngW2;
    s2.currentDeg = g_.s2AngW2;
    s2.targetDeg  = g_.s2AngW2;
    s2.pwmMinUs   = g_.s2PwmW1;
    s2.pwmMaxUs   = g_.s2PwmW3;
}

void Kinematics::commandS1(float deg, bool enforceInterlock) {
    float clamped = std::clamp(deg, s1.minDeg, s1.maxDeg);
    if (enforceInterlock && safetyInterlock && clamped > 5.0f && !s2.atTarget(2.0f)) {
        return; // Safety interlock: do not open gate while S2 guide is still moving!
    }
    s1.targetDeg = clamped;
}

void Kinematics::commandS2(float deg, bool enforceInterlock) {
    float clamped = std::clamp(deg, s2.minDeg, s2.maxDeg);
    if (enforceInterlock && safetyInterlock && s1.currentDeg > 10.0f) {
        return; // Safety interlock: do not sweep guide while gate is open!
    }
    s2.targetDeg = clamped;
}

void Kinematics::setImmediate(float s1Deg, float s2Deg) {
    s1.currentDeg = s1.targetDeg = std::clamp(s1Deg, s1.minDeg, s1.maxDeg);
    s2.currentDeg = s2.targetDeg = std::clamp(s2Deg, s2.minDeg, s2.maxDeg);
    s1.angularVelDegS = s2.angularVelDegS = 0.0f;
}

void Kinematics::update(float dt) {
    auto stepServo = [&](ServoState& sv) {
        if (sv.stalledFault) { sv.angularVelDegS = 0.0f; return; }
        float desired = std::clamp(sv.targetDeg + sv.angularErrorDeg, sv.minDeg - 15.0f, sv.maxDeg + 15.0f);
        float diff = desired - sv.currentDeg;
        float maxStep = sv.speedDegS * dt;
        if (std::fabs(diff) <= maxStep) {
            sv.angularVelDegS = (dt > 1e-6f) ? (diff / dt) : 0.0f;
            sv.currentDeg = desired;
        } else {
            float dir = (diff > 0.0f) ? 1.0f : -1.0f;
            sv.currentDeg += dir * maxStep;
            sv.angularVelDegS = dir * sv.speedDegS;
        }
    };
    stepServo(s1);
    stepServo(s2);
}

glm::vec3 Kinematics::s1PivotWorld() const {
    return g_.ramp.toWorldAtY(g_.s1PivotX, g_.s1YGate, g_.s1ShaftH);
}

glm::vec3 Kinematics::s1AxisWorld() const {
    // S1 output shaft runs strictly parallel to the 14.0° ramp slope (+Y_ramp)
    return glm::normalize(glm::vec3(0.0f, g_.ramp.cosR(), g_.ramp.sinR()));
}

glm::mat4 Kinematics::s1ShaftWorldTransform() const {
    // Ramp-aligned pivot at (X=252, Y=364, h=18.0 mm):
    // Rotating around local +Y by +angleDeg:
    //   X' = u*cos(a) + v*sin(a), h' = -u*sin(a) + v*cos(a)  [EXACT det=+1 ORTHOGONAL MATRIX — AUD-F03!]
    //   For boom u in [-124..0] and v in [0..+34] (ABOVE shaft):
    //     at a = 0°  -> X in [128..252], h in [18..52] (CLOSED across corridor!)
    //     at a = +90° -> X in [252..286], h in [18..142] (SWINGS OUTWARD +18 mm clear of Ø90!)
    glm::mat4 base = g_.ramp.transformAtYH(g_.s1PivotX, g_.s1YGate, g_.s1ShaftH);
    return base * glm::rotate(glm::mat4(1.0f), s1.currentDeg * kDeg2Rad, glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::vec3 Kinematics::s2PivotWorld() const {
    // S2 shaft passes perpendicularly downward from MG996R through S-P10A/S-P10C at (X=189, Y=290)
    return g_.ramp.toWorldAtY(g_.s2PivotX, g_.s2PivotY, g_.s2GantryUnderH);
}

glm::vec3 Kinematics::s2AxisWorld() const {
    // Strictly perpendicular to 14.0° ramp deck (+Z_ramp)
    return glm::normalize(glm::vec3(0.0f, -g_.ramp.sinR(), g_.ramp.cosR()));
}

glm::mat4 Kinematics::s2ShaftWorldTransform() const {
    // Ramp-aligned pivot at (X=189, Y=290, h=0 on liner top):
    // In local ramp coords, forward downhill direction toward bins is -Y_ramp!
    // Rotating by +thetaDeg around +Z_ramp maps (0, -L_front, 0) -> (+L_front*sin(theta), -L_front*cos(theta), 0):
    //   theta = -35° -> tip shifts LEFT (-X -> W1 Mentah!)
    //   theta =   0° -> tip aims CENTER (X=189 -> W2 Setengah Matang!)
    //   theta = +35° -> tip shifts RIGHT (+X -> W3 Matang!)
    glm::mat4 base = g_.ramp.transformAtYH(g_.s2PivotX, g_.s2PivotY, 0.0f);
    return base * glm::rotate(glm::mat4(1.0f), s2.currentDeg * kDeg2Rad, glm::vec3(0.0f, 0.0f, 1.0f));
}

OBB Kinematics::buildS1GateBladeOBB_mm() const {
    glm::mat4 M = s1ShaftWorldTransform();
    glm::vec3 localCenter(-g_.s1BoomLen * 0.5f, 0.0f, g_.s1BoomH * 0.5f);
    OBB b;
    b.center = glm::vec3(M * glm::vec4(localCenter, 1.0f));
    b.halfExtents = glm::vec3(g_.s1BoomLen * 0.5f, g_.tAcr * 0.5f + 1.0f, g_.s1BoomH * 0.5f);
    b.axes = glm::mat3(M);
    b.friction = 0.12f; // PTFE taped boom face
    b.restitution = 0.18f;
    b.pivot = s1PivotWorld();
    b.velAngular = s1AxisWorld() * (s1.angularVelDegS * kDeg2Rad);
    return b;
}

void Kinematics::buildS1StopperPinCapsules_mm(std::vector<CapsuleCollider>& out) const {
    glm::mat4 M = s1ShaftWorldTransform();
    float uCenter = g_.xCenter - g_.s1PivotX; // -63.0 mm
    float yPin    = g_.tAcr * 0.5f + g_.s1PinProj - g_.s1PinRadius; // smooth rear tangent at +5.5 mm upstream
    glm::vec3 pivW = s1PivotWorld();
    glm::vec3 wVel = s1AxisWorld() * (s1.angularVelDegS * kDeg2Rad);
    for (int side : {-1, +1}) {
        float uPin = uCenter + side * g_.s1PinHalfSpan;
        CapsuleCollider cap;
        cap.p0 = glm::vec3(M * glm::vec4(uPin, yPin, g_.s1PinVMin, 1.0f));
        cap.p1 = glm::vec3(M * glm::vec4(uPin, yPin, g_.s1PinVMax, 1.0f));
        cap.radius = g_.s1PinRadius;
        cap.friction = 0.12f;
        cap.restitution = 0.15f;
        cap.pivot = pivW;
        cap.velAngular = wVel;
        out.push_back(cap);
    }
}

void Kinematics::buildS2ChuteOBBs_mm(std::vector<OBB>& out) const {
    glm::mat4 M = s2ShaftWorldTransform();
    float halfThroat = g_.s2ChuteThroatW * 0.5f;
    float halfTip    = g_.s2ChuteTipW * 0.5f;
    float Ltot = g_.s2ChuteLFront + g_.s2ChuteLRear; // 174 mm
    // Taper half-angle along chute wall
    float taperRad = std::atan2(halfThroat - halfTip, Ltot);
    float wallLen  = std::hypot(Ltot, halfThroat - halfTip);
    float zMid     = g_.s2ChuteHoverH + g_.s2ChuteWallH * 0.5f;
    float yMid     = (g_.s2ChuteLRear - g_.s2ChuteLFront) * 0.5f; // local +Y is rear (+12), -Y is front (-162)
    float xMid     = 0.5f * (halfThroat + halfTip) + g_.tAcr * 0.5f;

    glm::vec3 pivW = s2PivotWorld();
    glm::vec3 wVel = s2AxisWorld() * (s2.angularVelDegS * kDeg2Rad);

    for (int side : {-1, +1}) {
        // Left wall (-1) tapers INWARD (+X) as Y goes toward -L_front -> rotate by -side * taperRad around +Z
        glm::mat4 wallLocal = glm::translate(glm::mat4(1.0f), glm::vec3(side * xMid, yMid, zMid))
                            * glm::rotate(glm::mat4(1.0f), -side * taperRad, glm::vec3(0.0f, 0.0f, 1.0f));
        glm::mat4 W = M * wallLocal;
        OBB obb;
        obb.center = glm::vec3(W[3]);
        obb.halfExtents = glm::vec3(g_.tAcr * 0.5f + 0.5f, wallLen * 0.5f, g_.s2ChuteWallH * 0.5f);
        obb.axes = glm::mat3(W);
        obb.friction = 0.10f;
        obb.restitution = 0.22f;
        obb.pivot = pivW;
        obb.velAngular = wVel;
        out.push_back(obb);
    }
}

void Kinematics::drawKinematicOverlays(LineBatch& lines, bool showAxes, bool showSweptEnvelope) const {
    if (showAxes) {
        // S1 rotation axis (Cyan arrow)
        glm::vec3 p1 = s1PivotWorld(), a1 = s1AxisWorld();
        lines.addArrow(p1 - a1 * 45.0f, p1 + a1 * 65.0f, {0.0f, 0.80f, 0.95f, 1.0f}, 9.0f);
        // S2 rotation axis (Magenta arrow)
        glm::vec3 p2 = s2PivotWorld(), a2 = s2AxisWorld();
        lines.addArrow(p2 + a2 * 55.0f, p2 - a2 * 115.0f, {0.88f, 0.15f, 0.85f, 1.0f}, 9.0f);
    }
    if (showSweptEnvelope) {
        // S1 boom outer corner & S-P09B stopper pin swept arcs (0°..+90° at 3° step — proves OUTWARD pinch-free clearance!)
        glm::mat4 s1Base = g_.ramp.transformAtYH(g_.s1PivotX, g_.s1YGate, g_.s1ShaftH);
        glm::vec3 prevTip, prevPinL, prevPinR;
        float uC = g_.xCenter - g_.s1PivotX;
        float yPin = g_.tAcr * 0.5f + g_.s1PinProj;
        for (int d = 0; d <= 90; d += 3) {
            glm::mat4 R = s1Base * glm::rotate(glm::mat4(1.0f), d * kDeg2Rad, glm::vec3(0,1,0));
            glm::vec3 tip  = glm::vec3(R * glm::vec4(-g_.s1BoomLen, 0.0f, g_.s1BoomH, 1.0f));
            glm::vec3 pinL = glm::vec3(R * glm::vec4(uC - g_.s1PinHalfSpan, yPin, g_.s1PinVMax, 1.0f));
            glm::vec3 pinR = glm::vec3(R * glm::vec4(uC + g_.s1PinHalfSpan, yPin, g_.s1PinVMax, 1.0f));
            if (d > 0) {
                lines.addLine(prevTip, tip, {0.05f, 0.72f, 0.32f, 0.9f});
                lines.addLine(prevPinL, pinL, {0.96f, 0.76f, 0.10f, 0.95f});
                lines.addLine(prevPinR, pinR, {0.96f, 0.76f, 0.10f, 0.95f});
            }
            prevTip = tip; prevPinL = pinL; prevPinR = pinR;
        }
        // S2 chute swept envelope across -38°..+38° (worst-case ±3° backlash!)
        glm::mat4 s2Base = g_.ramp.transformAtYH(g_.s2PivotX, g_.s2PivotY, 0.0f);
        float hwTip = g_.s2ChuteTipW * 0.5f + g_.tAcr;
        float hwThr = g_.s2ChuteThroatW * 0.5f + g_.tAcr;
        glm::vec3 prevL, prevR;
        for (int d = -38; d <= 38; d += 2) {
            glm::mat4 R = s2Base * glm::rotate(glm::mat4(1.0f), d * kDeg2Rad, glm::vec3(0,0,1));
            glm::vec3 pL = glm::vec3(R * glm::vec4(-hwTip, -g_.s2ChuteLFront, g_.s2ChuteHoverH + 24.0f, 1.0f));
            glm::vec3 pR = glm::vec3(R * glm::vec4( hwTip, -g_.s2ChuteLFront, g_.s2ChuteHoverH + 24.0f, 1.0f));
            if (d > -38) {
                lines.addLine(prevL, pL, {0.95f, 0.55f, 0.05f, 0.88f});
                lines.addLine(prevR, pR, {0.95f, 0.55f, 0.05f, 0.88f});
            }
            if (d == -38 || d == 38) {
                glm::vec3 rL = glm::vec3(R * glm::vec4(-hwThr, g_.s2ChuteLRear, g_.s2ChuteHoverH + 24.0f, 1.0f));
                glm::vec3 rR = glm::vec3(R * glm::vec4( hwThr, g_.s2ChuteLRear, g_.s2ChuteHoverH + 24.0f, 1.0f));
                lines.addLine(rL, pL, {0.95f, 0.55f, 0.05f, 0.70f});
                lines.addLine(rR, pR, {0.95f, 0.55f, 0.05f, 0.70f});
            }
            prevL = pL; prevR = pR;
        }
    }
}

} // namespace sim

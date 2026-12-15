#include "simulation/SensorSimulator.hpp"
#include <algorithm>
#include <cmath>

namespace sim {

int MockThresholdClassifier::classify(float rNorm, float gNorm, float /*bNorm*/, float /*diameterCm*/) const {
    // Transparent synthetic threshold mock for pipeline demonstration (NOT claimed as physical RF!)
    if (gNorm > rNorm * 1.12f) return 0; // Mentah (Green-dominant)
    if (rNorm > gNorm * 1.38f) return 2; // Matang (Orange-dominant)
    return 1;                            // Setengah Matang (Yellow-Green)
}

void SensorSimulator::init(const AppConfig& cfg) {
    g_ = cfg.geom;
    reset();
}

void SensorSimulator::reset() {
    reading_ = SensorReading{};
    reading_.distanceMm = g_.hcD0Perp;
    reading_.isSimulatedData = true;
}

void SensorSimulator::sampleColor(const FruitBody& f, float progress, bool sensorFault) {
    reading_.samplingProgress = std::clamp(progress, 0.0f, 1.0f);
    reading_.isSimulatedData = true;
    if (sensorFault) {
        reading_.valid = false;
        reading_.r = reading_.g = reading_.b = reading_.c = 0;
        return;
    }
    // Deterministic synthetic RGBC profiles with mild realistic variation by fruitId
    int j = ((f.fruitId * 17) % 11) - 5;
    if (f.trueCategory == 0) { // Mentah (Green)
        reading_.r = 68 + j; reading_.g = 176 + j; reading_.b = 58 - j/2;
    } else if (f.trueCategory == 1) { // Setengah Matang (Yellow-Green)
        reading_.r = 192 + j; reading_.g = 172 - j/2; reading_.b = 46 + j/2;
    } else { // Matang (Orange)
        reading_.r = 228 + j/2; reading_.g = 122 + j; reading_.b = 34 - j/2;
    }
    reading_.c = reading_.r + reading_.g + reading_.b + 40;
    float sum = static_cast<float>(std::max(1, reading_.r + reading_.g + reading_.b));
    reading_.rNorm = reading_.r / sum;
    reading_.gNorm = reading_.g / sum;
    reading_.bNorm = reading_.b / sum;
    reading_.valid = true;
}

void SensorSimulator::sampleSize(const FruitBody& f, float progress, bool sensorFault) {
    reading_.samplingProgress = std::clamp(progress, 0.0f, 1.0f);
    reading_.isSimulatedData = true;
    if (sensorFault) {
        reading_.valid = false;
        reading_.distanceMm = 0.0f;
        reading_.estDiameterCm = 0.0f;
        return;
    }
    // EC-01 Elevated Upper-Right Side HC-SR04 Acoustic Geometry (alpha=35°, d0=165 mm):
    //   Compute true 3D nearest-surface distance from elevated transducer face to live fruit center!
    //   Then recover estimated diameter using exact closed-form angled sphere inverse formula:
    //     D_est = (d0^2 - d_meas^2) / (d_meas + d0 * cos(alpha))
    float alphaRad = g_.hcElevAngleFromTopDeg * kDeg2Rad;
    float d0       = g_.hcD0Perp; // 165.0 mm
    float xHc      = g_.xCenter + d0 * std::sin(alphaRad);
    float hHc      = g_.pvcWall + d0 * std::cos(alphaRad);
    float sSens    = g_.ramp.sFromY(g_.ySensPlane);
    glm::vec3 hcWorld = g_.ramp.toWorld(xHc, sSens, hHc);

    // Project fruit position onto sensor cross-section plane (radial distance in X-h plane, plus slight axial sensitivity)
    glm::vec3 fPos = f.posMm();
    float rEff = (f.diameterMm * 0.5f) * (0.5f + 0.5f * f.oblate);
    // True 3D center distance minus effective orange radius (models real ultrasonic specular reflection off convex skin!)
    float dCenter = glm::length(hcWorld - fPos);
    float dMeas = std::clamp(dCenter - rEff, g_.hcDeadZone, d0);
    reading_.distanceMm = dMeas;

    // Exact closed-form inverse formula for elevated side mount (reduces to d0 - d when alpha = 0°!)
    float denom = std::max(1.0f, dMeas + d0 * std::cos(alphaRad));
    float dEstMm = std::max(0.0f, (d0 * d0 - dMeas * dMeas) / denom);
    reading_.estDiameterCm = dEstMm * 0.1f;

    if (reading_.estDiameterCm < g_.sizeSmallMaxCm)      reading_.sizeCategory = "Kecil";
    else if (reading_.estDiameterCm <= g_.sizeMedMaxCm)  reading_.sizeCategory = "Sedang";
    else                                                 reading_.sizeCategory = "Besar";
    reading_.valid = true;
}

void SensorSimulator::runClassification(bool sensorFault) {
    if (sensorFault || !reading_.valid) {
        reading_.predictedClass = -1;
        reading_.maturityCategory = "SENSOR ERROR";
        reading_.businessSubGrade = "REJECT / RE-CHECK";
        return;
    }
    reading_.predictedClass = classifier_.classify(reading_.rNorm, reading_.gNorm, reading_.bNorm, reading_.estDiameterCm);
    const char* matNames[3] = {"Mentah", "Setengah Matang", "Matang"};
    reading_.maturityCategory = matNames[std::clamp(reading_.predictedClass, 0, 2)];

    // Stage 9: Maturity determines the bin. Commercial grades apply to ripe fruit.
    reading_.businessSubGrade = "N/A";
    if (reading_.predictedClass == 2) {
        reading_.businessSubGrade = (reading_.sizeCategory == "Besar") ? "Premium"
                                 : (reading_.sizeCategory == "Sedang" ? "Standar" : "Ekonomis");
    }
}

} // namespace sim

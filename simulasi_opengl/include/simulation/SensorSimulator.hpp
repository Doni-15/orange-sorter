#pragma once
#include <string>
#include "core/Config.hpp"
#include "physics/PhysicsWorld.hpp"

namespace sim {

struct SensorReading {
    bool  valid = false;
    bool  isSimulatedData = true; // Always explicitly marked SIMULATED!
    int   r = 0, g = 0, b = 0, c = 0;
    float rNorm = 0.0f, gNorm = 0.0f, bNorm = 0.0f;
    float distanceMm = 140.0f;
    float estDiameterCm = 0.0f;
    std::string sizeCategory = "—";       // Kecil / Sedang / Besar
    std::string maturityCategory = "—";   // Mentah / Setengah Matang / Matang
    std::string businessSubGrade = "—";   // Ekonomis / Standar / Premium (Matang), N/A (W1/W2)
    int   predictedClass = -1;            // 0=W1, 1=W2, 2=W3, -1=Error
    float samplingProgress = 0.0f;        // 0..1
};

// Pluggable Classifier Adapter Interface (defaults to transparent rule-based mock; ready for RF C++ header!)
class IOrangeClassifier {
public:
    virtual ~IOrangeClassifier() = default;
    virtual int classify(float rNorm, float gNorm, float bNorm, float diameterCm) const = 0;
    virtual const char* modelName() const = 0;
};

class MockThresholdClassifier : public IOrangeClassifier {
public:
    int classify(float rNorm, float gNorm, float bNorm, float diameterCm) const override;
    const char* modelName() const override { return "Synthetic / Scripted Mock Adapter (NOT Real AI)"; }
};

class SensorSimulator {
public:
    void init(const AppConfig& cfg);
    void reset();

    // Synthesize realistic TCS34725 RGBC & HC-SR04 readings from current fruit inside PVC tunnel
    void sampleColor(const FruitBody& fruit, float progress, bool sensorFault);
    void sampleSize(const FruitBody& fruit, float progress, bool sensorFault);
    void runClassification(bool sensorFault);

    const SensorReading& reading() const { return reading_; }
    const char* classifierName() const { return classifier_.modelName(); }

private:
    GeometrySpec g_;
    SensorReading reading_;
    MockThresholdClassifier classifier_;
};

} // namespace sim

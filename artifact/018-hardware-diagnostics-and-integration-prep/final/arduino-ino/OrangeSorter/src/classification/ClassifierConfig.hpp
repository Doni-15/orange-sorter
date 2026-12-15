#pragma once

#include "../calibration/ColorCalibration.hpp"
#include "../calibration/Ec01Diameter.hpp"
#include "../models/FruitMeasurement.hpp"

#if defined(ORANGE_SORTER_NATIVE_CLASSIFICATION_TEST) && (defined(ARDUINO) || defined(ESP_PLATFORM))
#error "Stage 8A synthetic classifier binding is native-only"
#endif

namespace orange_sorter::classification {
    struct ClassifierCalibration {
        models::MeasurementProvenance provenance{};
        calibration::ColorReference black{};
        calibration::ColorReference white{};
        calibration::SizeCalibration chamber{};
    };

    struct SizeBands {
        float minDiameterMm = 0.0f;
        float smallLimitMm = 0.0f;
        float largeLimitMm = 0.0f;
        float maxDiameterMm = 0.0f;
    };
}  // namespace orange_sorter::classification

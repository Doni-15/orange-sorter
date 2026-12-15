#pragma once

#include "classification/ClassifierConfig.hpp"
#include "models/ClassificationResult.hpp"

namespace orange_sorter::classification::detail {

bool sameProvenance(models::MeasurementProvenance left, models::MeasurementProvenance right);
bool validCalibration(const ClassifierCalibration& profile);
bool validSyntheticVersion(const char* version);

bool validateMeasurement(
    const models::FruitMeasurement& measurement,
    const ClassifierCalibration& profile, 
    calibration::CalibratedColor& color
);

bool validSizeBands(const SizeBands& bands, const calibration::SizeCalibration& chamber);
models::SizeCategory classifySize(float diameterMm, const SizeBands& bands);

}  // namespace orange_sorter::classification::detail

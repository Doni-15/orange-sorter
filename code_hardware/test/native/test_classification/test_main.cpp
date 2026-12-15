#include "Fixtures.hpp"
#include "InputChecks.hpp"
#include "RuleChecks.hpp"
#include "RfChecks.hpp"
#include "IntegrationChecks.hpp"

using namespace stage8_test;

namespace {
void test_admission_classifies_current_attempt_and_clears_stale_result() {
    const RuleBaselineClassifier rule(kRules);
    ClassificationResult out = dirty();
    const auto attempt = acquire();
    TEST_ASSERT_TRUE(classifyCurrentAttempt(attempt, 9, 135, 25, rule, out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Mentah, SizeCategory::Sedang);
    TEST_ASSERT_TRUE(classifyCurrentAttempt(attempt, 9, 136, 25, rule, out) == ClassifierError::InvalidInput);
    assertCleared(out);
}

void test_rule_threshold_bands_include_boundary() {
    const RuleBaselineClassifier rule(kRules);
    TEST_ASSERT_TRUE(rule.isReady());
    ClassificationResult out;
    TEST_ASSERT_TRUE(rule.classify(measure(250, 60), out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::SetengahMatang, SizeCategory::Sedang);
    TEST_ASSERT_TRUE(rule.classify(measure(500), out) == ClassifierError::OutOfDomain);
    assertCleared(out);
}

void test_rf_validates_original_integer_and_unbound_fails_closed() {
    const RandomForestClassifier rf(kCalibration, kBands, kRfBinding, kSchema, kRfVersion);
    const RandomForestClassifier missing;
    ClassificationResult out = dirty();
    TEST_ASSERT_TRUE(rf.isReady());
    fixturePrediction = {ClassifierError::Ok, 2};
    TEST_ASSERT_TRUE(rf.classify(measure(), out) == ClassifierError::Ok);
    assertLabels(out, MaturityCategory::Matang, SizeCategory::Sedang, kRfVersion);
    fixturePrediction = {ClassifierError::Ok, 256};
    TEST_ASSERT_TRUE(rf.classify(measure(), out) == ClassifierError::OutOfDomain);
    assertCleared(out);
    out = dirty();
    TEST_ASSERT_TRUE(missing.classify(measure(), out) == ClassifierError::ModelNotReady);
    assertCleared(out);
}
}

void setUp() { fixturePrediction = {ClassifierError::Ok, 2}; rfCalls = 0; }
void tearDown() {}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_admission_classifies_current_attempt_and_clears_stale_result);
    RUN_TEST(test_rule_threshold_bands_include_boundary);
    RUN_TEST(test_rf_validates_original_integer_and_unbound_fails_closed);
    RUN_TEST(test_attempt_rejects_faults_identity_and_inconsistent_metadata);
    RUN_TEST(test_freshness_uses_oldest_capture_and_wraps_on_same_epoch);
    RUN_TEST(test_classification_admission_rejects_unauthorized_output_and_recovers);
    RUN_TEST(test_both_classifiers_reject_incomplete_provenance_and_numeric_faults);
    RUN_TEST(test_calibration_readiness_and_optical_domains);
    RUN_TEST(test_ready_size_domain_must_fit_ec01_profile);
    RUN_TEST(test_exhaustive_small_domain_and_repeatable_independent_labels);
    RUN_TEST(test_each_optical_axis_obeys_half_open_and_endpoint_rules);
    RUN_TEST(test_rule_configuration_rejects_degenerate_ranges_and_overlap);
    RUN_TEST(test_size_config_domain_cutoffs_and_nearest_echo_partitions);
    RUN_TEST(test_rule_corrects_unitless_values_with_snapshot_profile);
    RUN_TEST(test_rf_binding_requires_ready_metadata_and_compatible_profile);
    RUN_TEST(test_rf_original_integer_domain_and_reused_output);
    RUN_TEST(test_synthetic_adapter_feature_order_units_rounding_and_split);
    RUN_TEST(test_both_classifiers_preserve_measurement_and_separate_size);
    RUN_TEST(test_stage6_stage8_integration_preserves_attempt_and_recovers);
    RUN_TEST(test_seeded_numeric_and_recovery_scenarios_against_partition_oracle);
    return UNITY_END();
}

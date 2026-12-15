#include <unity.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "diagnostics/TimingHistogram.hpp"

using orange_sorter::diagnostics::TimingHistogram;
using orange_sorter::diagnostics::elapsedMicros;
using orange_sorter::diagnostics::isPlaceholderCredential;
using orange_sorter::diagnostics::kTimingHistogramCapacity;

namespace {
uint32_t oraclePercentile(std::vector<uint32_t> values, uint8_t p) {
    if (values.empty()) {
        return 0u;
    }
    std::sort(values.begin(), values.end());
    if (p == 0u) {
        return values.front();
    }
    if (p >= 100u) {
        return values.back();
    }
    const std::size_t rank = (static_cast<std::size_t>(p) * values.size() + 99u) / 100u;
    const std::size_t idx = (rank == 0u) ? 0u : (rank - 1u);
    return values[idx < values.size() ? idx : (values.size() - 1u)];
}
}  // namespace

void setUp() {}
void tearDown() {}

void test_empty_and_single_sample() {
    TimingHistogram h;
    TEST_ASSERT_EQUAL_UINT32(0u, h.totalCount());
    TEST_ASSERT_EQUAL_UINT32(0u, h.minUs());
    TEST_ASSERT_EQUAL_UINT32(0u, h.maxUs());
    TEST_ASSERT_EQUAL_UINT32(0u, h.percentileUs(50u));
    TEST_ASSERT_EQUAL_UINT32(0u, h.percentileUs(95u));

    h.record(1234u);
    TEST_ASSERT_EQUAL_UINT32(1u, h.totalCount());
    TEST_ASSERT_EQUAL_UINT32(1u, static_cast<uint32_t>(h.storedCount()));
    TEST_ASSERT_EQUAL_UINT32(0u, h.droppedCount());
    TEST_ASSERT_EQUAL_UINT32(1234u, h.minUs());
    TEST_ASSERT_EQUAL_UINT32(1234u, h.maxUs());
    TEST_ASSERT_EQUAL_UINT32(1234u, h.meanUs());
    TEST_ASSERT_EQUAL_UINT32(1234u, h.percentileUs(50u));
    TEST_ASSERT_EQUAL_UINT32(1234u, h.percentileUs(95u));
    TEST_ASSERT_EQUAL_UINT32(1234u, h.percentileUs(99u));
}

void test_unsorted_distribution_matches_independent_oracle() {
    TimingHistogram h;
    std::vector<uint32_t> ref;
    for (uint32_t i = 0u; i < 100u; ++i) {
        // Deterministic pseudo-shuffled sequence.
        const uint32_t sample = ((i * 37u + 13u) % 100u) * 50u + 100u;
        h.record(sample);
        ref.push_back(sample);
    }

    TEST_ASSERT_EQUAL_UINT32(100u, h.totalCount());
    TEST_ASSERT_EQUAL_UINT32(100u, static_cast<uint32_t>(h.storedCount()));
    TEST_ASSERT_EQUAL_UINT32(0u, h.droppedCount());
    TEST_ASSERT_EQUAL_UINT32(100u, h.minUs());
    TEST_ASSERT_EQUAL_UINT32(5050u, h.maxUs());
    TEST_ASSERT_EQUAL_UINT32(oraclePercentile(ref, 50u), h.percentileUs(50u));
    TEST_ASSERT_EQUAL_UINT32(oraclePercentile(ref, 95u), h.percentileUs(95u));
    TEST_ASSERT_EQUAL_UINT32(oraclePercentile(ref, 99u), h.percentileUs(99u));
    TEST_ASSERT_EQUAL_UINT32(oraclePercentile(ref, 100u), h.percentileUs(100u));
}

void test_capacity_saturation_tracks_global_extremes_and_drops() {
    TimingHistogram h;
    for (uint32_t i = 0u; i < kTimingHistogramCapacity; ++i) {
        h.record(1000u + i);
    }
    // Additional samples beyond 256 should increment droppedCount yet update global min/max/total.
    h.record(50u);
    h.record(99999u);

    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(kTimingHistogramCapacity + 2u), h.totalCount());
    TEST_ASSERT_EQUAL_UINT32(static_cast<uint32_t>(kTimingHistogramCapacity), static_cast<uint32_t>(h.storedCount()));
    TEST_ASSERT_EQUAL_UINT32(2u, h.droppedCount());
    TEST_ASSERT_EQUAL_UINT32(50u, h.minUs());
    TEST_ASSERT_EQUAL_UINT32(99999u, h.maxUs());

    h.reset();
    TEST_ASSERT_EQUAL_UINT32(0u, h.totalCount());
    TEST_ASSERT_EQUAL_UINT32(0u, static_cast<uint32_t>(h.storedCount()));
    TEST_ASSERT_EQUAL_UINT32(0u, h.droppedCount());
    TEST_ASSERT_EQUAL_UINT32(0u, h.maxUs());
}

void test_elapsed_micros_handles_uint32_rollover() {
    TEST_ASSERT_EQUAL_UINT32(500u, elapsedMicros(1000u, 1500u));
    TEST_ASSERT_EQUAL_UINT32(0u, elapsedMicros(0xFFFFFFFFu, 0xFFFFFFFFu));
    TEST_ASSERT_EQUAL_UINT32(48u, elapsedMicros(0xFFFFFFF0u, 0x00000020u));
}

void test_placeholder_credential_detection() {
    TEST_ASSERT_TRUE(isPlaceholderCredential(nullptr));
    TEST_ASSERT_TRUE(isPlaceholderCredential(""));
    TEST_ASSERT_TRUE(isPlaceholderCredential("TMPL_REPLACE_ME"));
    TEST_ASSERT_TRUE(isPlaceholderCredential("REPLACE_WITH_BLYNK_AUTH_TOKEN"));
    TEST_ASSERT_TRUE(isPlaceholderCredential("REPLACE_WITH_WIFI_SSID"));
    TEST_ASSERT_TRUE(isPlaceholderCredential("REPLACE_WITH_WIFI_PASSWORD"));
    TEST_ASSERT_FALSE(isPlaceholderCredential("Wokwi-GUEST"));
    TEST_ASSERT_FALSE(isPlaceholderCredential("TMPL6xYzAbC12"));
    TEST_ASSERT_FALSE(isPlaceholderCredential("realTokenValue123456"));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_empty_and_single_sample);
    RUN_TEST(test_unsorted_distribution_matches_independent_oracle);
    RUN_TEST(test_capacity_saturation_tracks_global_extremes_and_drops);
    RUN_TEST(test_elapsed_micros_handles_uint32_rollover);
    RUN_TEST(test_placeholder_credential_detection);
    return UNITY_END();
}

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace orange_sorter::diagnostics {

inline constexpr std::size_t kTimingHistogramCapacity = 256u;

inline uint32_t elapsedMicros(uint32_t startUs, uint32_t endUs) {
    return static_cast<uint32_t>(endUs - startUs);
}

inline bool isPlaceholderCredential(const char* value) {
    if (value == nullptr || value[0] == '\0') {
        return true;
    }
    return std::strstr(value, "REPLACE_ME") != nullptr ||
           std::strstr(value, "REPLACE_WITH_") != nullptr;
}

class TimingHistogram {
public:
    void reset() {
        totalCount_ = 0u;
        storedCount_ = 0u;
        droppedCount_ = 0u;
        minUs_ = 0u;
        maxUs_ = 0u;
        sumUs_ = 0u;
    }

    void record(uint32_t sampleUs) {
        if (totalCount_ == 0u) {
            minUs_ = sampleUs;
            maxUs_ = sampleUs;
        } else {
            if (sampleUs < minUs_) {
                minUs_ = sampleUs;
            }
            if (sampleUs > maxUs_) {
                maxUs_ = sampleUs;
            }
        }
        ++totalCount_;
        sumUs_ += static_cast<uint64_t>(sampleUs);
        if (storedCount_ < kTimingHistogramCapacity) {
            samples_[storedCount_++] = sampleUs;
        } else {
            ++droppedCount_;
        }
    }

    uint32_t totalCount() const { return totalCount_; }
    std::size_t storedCount() const { return storedCount_; }
    uint32_t droppedCount() const { return droppedCount_; }
    uint32_t minUs() const { return totalCount_ == 0u ? 0u : minUs_; }
    uint32_t maxUs() const { return totalCount_ == 0u ? 0u : maxUs_; }
    uint32_t meanUs() const {
        if (totalCount_ == 0u) {
            return 0u;
        }
        return static_cast<uint32_t>(sumUs_ / static_cast<uint64_t>(totalCount_));
    }

    uint32_t percentileUs(uint8_t percentile) const {
        if (storedCount_ == 0u) {
            return 0u;
        }
        std::array<uint32_t, kTimingHistogramCapacity> sorted{};
        for (std::size_t i = 0u; i < storedCount_; ++i) {
            sorted[i] = samples_[i];
        }
        std::sort(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(storedCount_));
        if (percentile == 0u) {
            return sorted[0u];
        }
        if (percentile >= 100u) {
            return sorted[storedCount_ - 1u];
        }
        const std::size_t rank =
            (static_cast<std::size_t>(percentile) * storedCount_ + 99u) / 100u;
        const std::size_t idx = (rank == 0u) ? 0u : (rank - 1u);
        return sorted[idx < storedCount_ ? idx : (storedCount_ - 1u)];
    }

private:
    std::array<uint32_t, kTimingHistogramCapacity> samples_{};
    uint32_t totalCount_ = 0u;
    std::size_t storedCount_ = 0u;
    uint32_t droppedCount_ = 0u;
    uint32_t minUs_ = 0u;
    uint32_t maxUs_ = 0u;
    uint64_t sumUs_ = 0u;
};

}  // namespace orange_sorter::diagnostics

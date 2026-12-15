#include "hardware/SortingActuator.hpp"

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "detail/ServoMotion.hpp"

namespace orange_sorter::hardware {
    namespace {
        using config::HardwareConfig;
        using config::Pins;
        using models::TargetBin;

        constexpr auto kPin = Pins::kServoGuideS2Pwm;
        constexpr auto kStandbyDeg = HardwareConfig::kServoS2ProvisionalW2Deg;
    }

    ActuatorError SortingActuator::begin() {
        if (detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
            return ActuatorError::Ok;
        }
        if (!detail::attachPwm(
            servo_, kPin, detail::s2PulseRange(),
            detail::s2PulseUs(kStandbyDeg), pwmChannel_)
        ){
            targetAngleDeg_ = currentAngleDeg_;
            slewClockStarted_ = false;
            status_ = ActuatorError::HardwareFault;
            return status_;
        }

        currentAngleDeg_ = targetAngleDeg_ = kStandbyDeg;
        slewClockStarted_ = false;
        status_ = ActuatorError::Ok;
        return status_;
    }

    void SortingActuator::detach() {
        targetAngleDeg_ = currentAngleDeg_;
        slewClockStarted_ = false;

        status_ = detail::detachPwm(servo_, kPin, pwmChannel_)
            ? ActuatorError::NotInitialized
            : ActuatorError::HardwareFault
        ;
    }

    void SortingActuator::enterFault() {
        detach();
        status_ = ActuatorError::HardwareFault;
    }

    std::optional<float> SortingActuator::angleForBin(TargetBin bin) {
        switch (bin) {
            case TargetBin::W1_Mentah: return HardwareConfig::kServoS2ProvisionalW1Deg;
            case TargetBin::W2_SetengahMatang: return kStandbyDeg;
            case TargetBin::W3_Matang: return HardwareConfig::kServoS2ProvisionalW3Deg;
            default: return std::nullopt;
        }
    }

    ActuatorError SortingActuator::commandBin(TargetBin bin) {
        const auto target = angleForBin(bin);
        if (!target) {
            return ActuatorError::AngleOutOfBounds;
        }
        const float targetDeg = *target;

        if (status_ != ActuatorError::Ok) {
            return status_;
        }

        if (!detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
            enterFault();
            return status_;
        }

        if (!detail::s2PulseRange().contains(detail::s2PulseUs(targetDeg))) {
            return ActuatorError::AngleOutOfBounds;
        }

        if (targetDeg == targetAngleDeg_) {
            return ActuatorError::Ok;
        }

        if (isMoving()) {
            return ActuatorError::Busy;
        }

        targetAngleDeg_ = targetDeg;
        slewClockStarted_ = false;
        return ActuatorError::Ok;
    }

    ActuatorError SortingActuator::commandStandby() {
        return commandBin(TargetBin::W2_SetengahMatang);
    }

    void SortingActuator::tick(uint32_t nowMs) {
        if (status_ != ActuatorError::Ok) {
            return;
        }

        if (!detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
            enterFault();
            return;
        }

        if (!isMoving() || !detail::stepDue(nowMs, lastStepAtMs_, slewClockStarted_)) {
            return;
        }

        const float nextDeg = detail::stepToward(currentAngleDeg_, targetAngleDeg_);
        const int pulseUs = detail::s2PulseUs(nextDeg);
        if (!detail::s2PulseRange().contains(pulseUs)) {
            enterFault();
            return;
        }

        servo_.writeMicroseconds(pulseUs);
        currentAngleDeg_ = nextDeg;
    }

    float SortingActuator::currentAngleDeg() const {
        return currentAngleDeg_;
    }

    bool SortingActuator::isMoving() const {
        return status_ == ActuatorError::Ok && currentAngleDeg_ != targetAngleDeg_;
    }

    bool SortingActuator::isReady() {
        return status_ == ActuatorError::Ok && detail::pwmIsRouted(servo_, kPin, pwmChannel_);
    }

    void SortingActuator::holdCommand() {
        targetAngleDeg_ = currentAngleDeg_;
        slewClockStarted_ = false;
    }
}

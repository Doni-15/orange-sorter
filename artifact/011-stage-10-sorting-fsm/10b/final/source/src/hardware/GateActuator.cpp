#include "hardware/GateActuator.hpp"

#include "config/HardwareConfig.hpp"
#include "config/Pins.hpp"
#include "detail/ServoMotion.hpp"

namespace orange_sorter::hardware {
    namespace {
        using config::HardwareConfig;
        using config::Pins;

        constexpr auto kPin = Pins::kServoGateS1Pwm;
        constexpr auto kClosedDeg = HardwareConfig::kServoS1MinAngleDeg;
        constexpr auto kOpenDeg = HardwareConfig::kServoS1MaxAngleDeg;
    }

    ActuatorError GateActuator::begin() {
        if (detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
            return ActuatorError::Ok;
        }

        if (!detail::attachPwm(
            servo_, kPin, detail::kS1PulseRange,
            detail::s1PulseUs(kClosedDeg), pwmChannel_)
        ){
            state_ = GateState::Fault;
            targetAngleDeg_ = currentAngleDeg_;
            slewClockStarted_ = false;
            return ActuatorError::HardwareFault;
        }

        currentAngleDeg_ = targetAngleDeg_ = kClosedDeg;
        slewClockStarted_ = false;
        state_ = GateState::Closed;
        return ActuatorError::Ok;
    }

    void GateActuator::detach() {
        targetAngleDeg_ = currentAngleDeg_;
        slewClockStarted_ = false;
        state_ = detail::detachPwm(servo_, kPin, pwmChannel_) ? GateState::Detached : GateState::Fault;
    }

    void GateActuator::enterFault() {
        detach();
        state_ = GateState::Fault;
    }

    ActuatorError GateActuator::commandClose() {
        return commandAngle(kClosedDeg);
    }

    ActuatorError GateActuator::commandOpen() {
        return commandAngle(kOpenDeg);
    }

    ActuatorError GateActuator::commandAngle(float targetDeg) {
        if (state_ == GateState::Detached) {
            return ActuatorError::NotInitialized;
        }

        if (state_ == GateState::Fault || !detail::pwmIsRouted(servo_, kPin, pwmChannel_)) {
            enterFault();
            return ActuatorError::HardwareFault;
        }

        if (!detail::kS1PulseRange.contains(detail::s1PulseUs(targetDeg))) {
            return ActuatorError::AngleOutOfBounds;
        }

        if (targetDeg == targetAngleDeg_) {
            return ActuatorError::Ok;
        }

        if (state_ == GateState::Closing) {
            return ActuatorError::Busy;
        }

        if (!isMoving()) {
            slewClockStarted_ = false;
        }

        targetAngleDeg_ = targetDeg;
        if (targetDeg == currentAngleDeg_) {
            state_ = GateState::Closed;
        } 
        else {
            state_ = targetDeg == kClosedDeg ? GateState::Closing : GateState::Opening;
        }

        return ActuatorError::Ok;
    }

    void GateActuator::tick(uint32_t nowMs) {
        if (state_ == GateState::Detached || state_ == GateState::Fault) {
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
        const int pulseUs = detail::s1PulseUs(nextDeg);
        if (!detail::kS1PulseRange.contains(pulseUs)) {
            enterFault();
            return;
        }

        servo_.writeMicroseconds(pulseUs);
        currentAngleDeg_ = nextDeg;
        if (currentAngleDeg_ == targetAngleDeg_) {
            state_ = targetAngleDeg_ == kClosedDeg ? GateState::Closed : GateState::Open;
        }
    }

    GateState GateActuator::state() const {
        return state_;
    }

    float GateActuator::currentAngleDeg() const {
        return currentAngleDeg_;
    }

    bool GateActuator::isMoving() const {
        return state_ == GateState::Opening || state_ == GateState::Closing;
    }

    bool GateActuator::isReady() {
        return state_ != GateState::Detached && state_ != GateState::Fault &&
               detail::pwmIsRouted(servo_, kPin, pwmChannel_);
    }

    void GateActuator::holdCommand() {
        if (isMoving()) {
            targetAngleDeg_ = currentAngleDeg_;
            slewClockStarted_ = false;
            state_ = currentAngleDeg_ == kClosedDeg ? GateState::Closed :
                     currentAngleDeg_ == kOpenDeg ? GateState::Open : GateState::Held;
        }
    }
}

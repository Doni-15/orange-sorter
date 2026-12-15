#include "application/SortingOutcomePipeline.hpp"

namespace orange_sorter::application {
namespace {

bool configValid(const EventLoggerConfig& cfg) {
    return (cfg.format == EventLogFormat::CsvRow || cfg.format == EventLogFormat::EventLine) &&
           cfg.maxBytesPerPump > 0u;
}

}  // namespace

SortingOutcomePipeline::SortingOutcomePipeline(
    SerialOutputPort sink,
    EventLoggerConfig logConfig,
    hardware::SortingCountersSnapshot initialCounters
)
    : sink_(sink), logConfig_(logConfig), counters_(initialCounters), logger_(sink, logConfig) {}

PipelineStepResult SortingOutcomePipeline::poll(OrangeSorter& sorter) {
    if (!configValid(logConfig_)) {
        return {false, false, CounterError::Ok, {}, EventLogError::InvalidConfig, displayDirty_};
    }
    if (logger_.hasPending()) {
        const auto err = logger_.pump();
        return {false, false, CounterError::Ok, {}, err, displayDirty_};
    }
    if (!sink_.bound() || !sink_.ready(sink_.context)) {
        return {false, false, CounterError::Ok, {}, EventLogError::SinkUnavailable, displayDirty_};
    }
    if (sink_.availableForWrite(sink_.context) == 0u) {
        return {false, false, CounterError::Ok, {}, EventLogError::PartialWrite, displayDirty_};
    }
    if (logConfig_.emitCsvHeaderFirst && logConfig_.format == EventLogFormat::CsvRow && !logger_.headerEmitted()) {
        const auto q = logger_.queueCsvHeader();
        if (q != EventLogError::Ok) {
            return {false, false, CounterError::Ok, {}, q, displayDirty_};
        }
        return {false, false, CounterError::Ok, {}, logger_.pump(), displayDirty_};
    }

    const auto outcome = sorter.takeOutcome();
    if (!outcome) {
        return {false, false, CounterError::Ok, {}, EventLogError::Ok, displayDirty_};
    }
    return ingest(*outcome);
}

PipelineStepResult SortingOutcomePipeline::ingest(const CycleOutcome& outcome) {
    if (!configValid(logConfig_)) {
        return {false, false, CounterError::Ok, {}, EventLogError::InvalidConfig, displayDirty_};
    }
    if (logger_.hasPending()) {
        return {false, false, CounterError::Ok, {}, EventLogError::Busy, displayDirty_};
    }

    SortingEventRecord event{};
    const auto mapped = mapOutcomeToEventRecord(outcome, event);
    if (mapped != EventLogError::Ok) {
        return {true, false, CounterError::InvalidEvent, {}, mapped, displayDirty_};
    }

    CounterBucket candidateBucket = CounterBucket::None;
    const auto check = counters_.validateCandidate(event, candidateBucket);
    if (check != CounterError::Ok) {
        if (check == CounterError::CounterOverflow) {
            CounterUpdate ovUpdate{};
            counters_.apply(event, ovUpdate);
            return {true, false, CounterError::CounterOverflow, ovUpdate, EventLogError::Ok, displayDirty_};
        }
        const auto logErr = (check == CounterError::DuplicateCycle || check == CounterError::StaleOrOutOfOrderCycle)
            ? EventLogError::DuplicateCycle
            : EventLogError::InvalidOutcome;
        return {true, false, check, {}, logErr, displayDirty_};
    }

    const auto accepted = logger_.accept(outcome);
    if (accepted != EventLogError::Ok) {
        const auto cErr = (accepted == EventLogError::DuplicateCycle)
            ? CounterError::DuplicateCycle
            : CounterError::InvalidEvent;
        return {true, false, cErr, {}, accepted, displayDirty_};
    }

    CounterUpdate update{};
    const auto applied = counters_.apply(event, update);
    if (applied == CounterError::Ok) {
        lastEvent_ = event;
        ++snapshotVersion_;
        displayDirty_ = true;
    }

    const auto pumped = logger_.pump();
    return {true, true, applied, update, pumped, displayDirty_};
}

EventLogError SortingOutcomePipeline::pumpLogger() {
    return logger_.pump();
}

void SortingOutcomePipeline::discardPendingLog() {
    logger_.discardPending();
}

void SortingOutcomePipeline::resetSession() {
    counters_.reset();
    logger_.resetSession();
    lastEvent_.reset();
    snapshotVersion_ = 0u;
    syncedSnapshotVersion_ = 0u;
    stagedSnapshotVersion_ = 0u;
    lastStagedDisplayFrameSeq_ = 0u;
    hasStagedDisplayFrame_ = false;
    lastSyncedOnline_.reset();
    stagedOnline_.reset();
    displayDirty_ = false;
}

void SortingOutcomePipeline::invalidateDisplayStage() {
    hasStagedDisplayFrame_ = false;
    lastStagedDisplayFrameSeq_ = 0u;
    stagedOnline_.reset();
    if (lastEvent_.has_value()) {
        displayDirty_ = true;
    }
}

bool SortingOutcomePipeline::canFlushFullDisplay(SystemState state, bool sensorBusIdle) {
    return sensorBusIdle && (state == SystemState::Hold || state == SystemState::Fault);
}

bool SortingOutcomePipeline::canStepIncrementalDisplay(SystemState state, bool sensorBusIdle) {
    return sensorBusIdle &&
           (state == SystemState::Idle || state == SystemState::Hold || state == SystemState::Fault);
}

hardware::DisplayError SortingOutcomePipeline::syncDisplayIncremental(
    hardware::Display& display,
    SystemState sorterState,
    bool sensorBusIdle,
    bool isOnline,
    bool& outChunkSent,
    bool& outFrameCompleted,
    const hardware::DisplayClockPort* optionalClock
) {
    outChunkSent = false;
    outFrameCompleted = false;
    if (!lastEvent_.has_value()) {
        return hardware::DisplayError::Ok;
    }
    if (!display.isInitialized()) {
        return hardware::DisplayError::NotInitialized;
    }

    const uint32_t dispFrameSeq = display.incrementalStats().frameSequence;
    const bool needsStage = !hasStagedDisplayFrame_ ||
                            (lastStagedDisplayFrameSeq_ != dispFrameSeq) ||
                            (stagedSnapshotVersion_ != snapshotVersion_) ||
                            !stagedOnline_.has_value() ||
                            (*stagedOnline_ != isOnline);
    if (needsStage) {
        const auto stageErr =
            display.stageSortingSummaryFrame(lastEvent_->record, counters_.snapshot(), isOnline);
        if (stageErr != hardware::DisplayError::Ok) {
            return stageErr;
        }
        stagedSnapshotVersion_ = snapshotVersion_;
        stagedOnline_ = isOnline;
        hasStagedDisplayFrame_ = true;
        lastStagedDisplayFrameSeq_ = display.incrementalStats().frameSequence;
        if (!display.hasPendingIncrementalFlush()) {
            displayDirty_ = false;
            syncedSnapshotVersion_ = stagedSnapshotVersion_;
            lastSyncedOnline_ = stagedOnline_;
            return hardware::DisplayError::Ok;
        }
    }

    const bool allowed = canStepIncrementalDisplay(sorterState, sensorBusIdle);
    if (!allowed) {
        if (display.hasPendingIncrementalFlush()) {
            (void)display.stepIncrementalFlush(false, outChunkSent, outFrameCompleted, optionalClock);
        }
        return hardware::DisplayError::Ok;
    }

    const auto stepErr =
        display.stepIncrementalFlush(true, outChunkSent, outFrameCompleted, optionalClock);
    if (stepErr == hardware::DisplayError::Ok && !display.hasPendingIncrementalFlush()) {
        displayDirty_ = false;
        syncedSnapshotVersion_ = stagedSnapshotVersion_;
        lastSyncedOnline_ = stagedOnline_;
    }
    return stepErr;
}

hardware::DisplayError SortingOutcomePipeline::syncDisplayIfAllowed(
    hardware::Display& display,
    SystemState sorterState,
    bool sensorBusIdle,
    bool isOnline,
    bool& outFlushed
) {
    outFlushed = false;
    const bool needsSync = displayDirty_ || !lastSyncedOnline_.has_value() || *lastSyncedOnline_ != isOnline;
    if (!needsSync || !lastEvent_.has_value() || !canFlushFullDisplay(sorterState, sensorBusIdle)) {
        return hardware::DisplayError::Ok;
    }

    const auto err = display.showSortingSummary(lastEvent_->record, counters_.snapshot(), isOnline);
    if (err == hardware::DisplayError::Ok) {
        displayDirty_ = false;
        syncedSnapshotVersion_ = snapshotVersion_;
        lastSyncedOnline_ = isOnline;
        outFlushed = true;
    }
    return err;
}

}  // namespace orange_sorter::application

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <sys/time.h>

#include "cloud/Esp32NetworkWorker.hpp"

namespace orange_sorter::cloud {
namespace {

enum WiFiStatus { WL_DISCONNECTED, WL_CONNECTED };
struct FakeWiFi {
    WiFiStatus link = WL_CONNECTED;
    WiFiStatus status() const { return link; }
} WiFi;

enum sntp_sync_status_t { SNTP_SYNC_STATUS_RESET, SNTP_SYNC_STATUS_COMPLETED, SNTP_SYNC_STATUS_IN_PROGRESS };
constexpr int ERR_OK = 0;
constexpr int ERR_MEM = -1;

struct FakeSntp {
    bool running = false;
    bool coreLocked = false;
    bool failWait = false;
    bool checkedBeforeStop = false;
    bool namesAtStopMatch = true;
    bool copyBeforeStop = false;
    bool firstConfigClearedStatus = false;
    unsigned synchronousStops = 0;
    unsigned starts = 0;
    std::array<const char*, 3> servers{};
    std::array<bool, 3> hasCachedAddress{};
    std::array<std::string, 2> receivedNames{};
    std::array<std::string, 2> dnsTableNames{};
    sntp_sync_status_t syncStatus = SNTP_SYNC_STATUS_RESET;
    int64_t epoch = 1743456729;

    std::string readName(unsigned slot) const {
        return servers[slot] == nullptr ? "" : servers[slot];
    }

    // Models the locked vendor's memcpy of the query name into its DNS table.
    void queueDelayedDns(unsigned slot) {
        dnsTableNames.at(slot) = readName(slot);
    }
} vendor;

// Locked Arduino forwards host pointers to lwIP, while lwIP configuration retains those addresses.
void configTime(long, int, const char* primary, const char* backup, const char* third = nullptr) {
    vendor.firstConfigClearedStatus = vendor.syncStatus == SNTP_SYNC_STATUS_RESET;
    if (vendor.running) {
        vendor.copyBeforeStop = true;
    }
    vendor.running = true;
    vendor.servers = {primary, backup, third};
    vendor.receivedNames = {vendor.readName(0), vendor.readName(1)};
    ++vendor.starts;
}

int tcpip_callback_wait(void (*fn)(void*), void* ctx) {
    if (vendor.failWait) {
        vendor.failWait = false;
        return ERR_MEM;
    }
    vendor.coreLocked = true;
    fn(ctx);
    vendor.coreLocked = false;
    return ERR_OK;
}

void sntp_stop() {
    if (!vendor.coreLocked) {
        return;
    }
    if (vendor.running) {
        vendor.checkedBeforeStop = true;
        vendor.namesAtStopMatch &= vendor.readName(0) == vendor.receivedNames[0] &&
                                   vendor.readName(1) == vendor.receivedNames[1];
        ++vendor.synchronousStops;
    }
    vendor.running = false;
}

void sntp_setserver(uint8_t slot, const void* ip) {
    if (vendor.coreLocked) {
        vendor.servers.at(slot) = nullptr;
        vendor.hasCachedAddress.at(slot) = ip != nullptr;
    }
}

sntp_sync_status_t sntp_get_sync_status() {
    const auto status = vendor.syncStatus;
    if (status == SNTP_SYNC_STATUS_COMPLETED) {
        vendor.syncStatus = SNTP_SYNC_STATUS_RESET;
    }
    return status;
}

void sntp_set_sync_status(sntp_sync_status_t status) {
    vendor.syncStatus = status;
}

int fakeGettimeofday(timeval* tv, void*) {
    tv->tv_sec = vendor.epoch;
    return 0;
}

// Compile the exact audited declarations and function bodies against the vendor seam.
#define gettimeofday fakeGettimeofday
#include "n02-worker-flags.inc"
#include "n02-worker-functions.inc"
#undef gettimeofday

unsigned checks = 0;
unsigned failures = 0;
void verify(bool actual, const char* expectation) {
    ++checks;
    if (!actual) {
        ++failures;
        std::cout << "FAIL " << expectation << '\n';
    }
}

bool addressInState(const Esp32BackendState& state, const char* ptr) {
    const uintptr_t begin = reinterpret_cast<uintptr_t>(&state);
    const uintptr_t address = reinterpret_cast<uintptr_t>(ptr);
    return address >= begin && address < begin + sizeof(state);
}

struct Fixture {
    Esp32BackendState state{};
    NetworkWorkerBridge bridge;
    std::string primaryDuringReuse;
    std::string backupDuringReuse;
    WorkerBackendPort port{
        this,
        [](void*, const char*, const char*, uint8_t) { return true; },
        [](void*) {},
        [](void*, uint32_t&) { return WifiTransportStatus::Connected; },
        [](void* ctx, const char* p, const char* b, int32_t utc, int32_t dst) {
            auto& self = *static_cast<Fixture*>(ctx);
            return backendNtpStart(&self.state, p, b, utc, dst);
        },
        [](void* ctx) {
            auto& self = *static_cast<Fixture*>(ctx);
            backendNtpStop(&self.state);
        },
        [](void* ctx, int64_t& epoch, uint32_t& seq) {
            auto& self = *static_cast<Fixture*>(ctx);
            return backendNtpPollEpoch(&self.state, epoch, seq);
        },
        [](void* ctx, const char*, const char*, const char*, uint16_t, bool) {
            auto& self = *static_cast<Fixture*>(ctx);
            self.primaryDuringReuse = vendor.readName(0);
            self.backupDuringReuse = vendor.readName(1);
            return true;
        },
        [](void*) {},
        [](void*) { return BlynkTransportStatus::Disconnected; },
        [](void*, const BlynkPinWrite&) { return false; },
        nullptr
    };

    Fixture() { vendor = {}; WiFi.link = WL_CONNECTED; }
    bool start(const char* primary, const char* backup = nullptr) {
        return backendNtpStart(&state, primary, backup, 7 * 3600, 0);
    }
    void stop() { backendNtpStop(&state); }
};

void commandReuseAndReset() {
    Fixture test;
    auto ntp = test.bridge.ntpPort();
    auto blynk = test.bridge.blynkPort();
    auto cfg = NtpConfig{};
    cfg.primaryServer = "primary.audit.test";
    cfg.backupServer = "backup.audit.test";
    verify(ntp.startSync(ntp.context, cfg, TimezoneConfig{}, 11u), "admit NTP start");
    verify(blynk.beginConnect(blynk.context, {"fixture", "fixture", "fixture"}, {}, 77u), "admit subsequent control command");
    test.bridge.stepWorker(test.port, 12u);
    verify(test.primaryDuringReuse == cfg.primaryServer, "primary hostname survives in-pass command reuse");
    verify(test.backupDuringReuse == cfg.backupServer, "backup hostname survives in-pass command reuse");
    const bool owned = addressInState(test.state, vendor.servers[0]) && addressInState(test.state, vendor.servers[1]);
    verify(owned, "both hostnames are owned by backend state");
    if (owned) {
        verify(vendor.readName(0) == cfg.primaryServer && vendor.readName(1) == cfg.backupServer,
               "vendor can read both names after the worker returns");
    } else {
        // The old implementation's saved pointers are out of scope after stepWorker.
        // Report the ownership failure without dereferencing them.
        vendor.servers = {};
    }

    int64_t epoch = -1;
    uint32_t seq = 0;
    vendor.syncStatus = SNTP_SYNC_STATUS_COMPLETED;
    verify(backendNtpPollEpoch(&test.state, epoch, seq) && seq != 0u, "first genuine completion published");
    verify(test.bridge.requestWorkerReset(), "accept worker reset");
    test.bridge.stepWorker(test.port, 13u);
    verify(!vendor.running && vendor.synchronousStops == 1u, "worker reset synchronously stops vendor");
    verify(!backendNtpPollEpoch(&test.state, epoch, seq), "reset invalidates epoch adapter");
}

void restartAndEpoch() {
    Fixture test;
    char primary[] = "first.test";
    char backup[] = "spare.test";
    vendor.syncStatus = SNTP_SYNC_STATUS_COMPLETED;
    verify(test.start(primary, backup), "start while WiFi connected");
    std::memset(primary, 'P', sizeof(primary) - 1u);
    std::memset(backup, 'B', sizeof(backup) - 1u);
    verify(vendor.readName(0) == "first.test" && vendor.readName(1) == "spare.test",
           "delayed vendor read survives mutation of both caller-owned strings");
    verify(vendor.firstConfigClearedStatus, "warm completion cleared before configTime starts");
    int64_t epoch = -1;
    uint32_t seq = std::numeric_limits<uint32_t>::max();
    verify(!backendNtpPollEpoch(&test.state, epoch, seq), "valid warm RTC alone insufficient");
    vendor.syncStatus = SNTP_SYNC_STATUS_COMPLETED;
    verify(backendNtpPollEpoch(&test.state, epoch, seq) && epoch == vendor.epoch, "accept genuine SNTP completion");
    const uint32_t firstSeq = seq;
    verify(backendNtpPollEpoch(&test.state, epoch, seq) && seq == firstSeq,
           "published sync sequence is stable between genuine completions");
    vendor.syncStatus = SNTP_SYNC_STATUS_COMPLETED;
    vendor.queueDelayedDns(0);
    vendor.queueDelayedDns(1);
    vendor.hasCachedAddress[1] = true;
    test.stop();
    verify(!vendor.running && !vendor.servers[0] && !vendor.servers[1] && !vendor.hasCachedAddress[1],
           "stop detaches both server pointers and cached address before restart");
    verify(test.start("replacement.test", ""), "reconfigure with optional empty backup");
    verify(vendor.checkedBeforeStop && vendor.namesAtStopMatch && !vendor.copyBeforeStop,
           "previous vendor session stops before owned hostname changes");
    verify(vendor.readName(0) == "replacement.test" && vendor.servers[1] == nullptr &&
           !vendor.hasCachedAddress[1], "empty backup detaches hostname and clears previous resolved address");
    verify(vendor.dnsTableNames[0] == "first.test" && vendor.dnsTableNames[1] == "spare.test",
           "DNS work queued before stop retains only its own unchanged string copies");
    verify(!backendNtpPollEpoch(&test.state, epoch, seq), "reconfigure cannot reuse stale completion");
    vendor.syncStatus = SNTP_SYNC_STATUS_COMPLETED;
    vendor.epoch = 1;
    verify(!backendNtpPollEpoch(&test.state, epoch, seq), "invalid synchronized epoch remains unpublishable");
    vendor.epoch = 1743456730;
    verify(backendNtpPollEpoch(&test.state, epoch, seq) && seq > firstSeq, "fresh valid epoch after restart");
    test.stop();
    const auto stops = vendor.synchronousStops;
    verify(!vendor.running && !vendor.servers[0] && !vendor.servers[1], "stop removes vendor timer/PCB and stored hostname references");
    test.stop();
    verify(stops == vendor.synchronousStops, "repeated stop is idempotent");
}

void linkAndQuiescenceFailure() {
    Fixture test;
    verify(test.start("first.test", "spare.test"), "start before simulated worker failure");
    vendor.failWait = true;
    verify(!test.start("different.test", nullptr), "replacement rejected if synchronous stop cannot execute");
    verify(vendor.starts == 1u && vendor.readName(0) == "first.test" && vendor.readName(1) == "spare.test",
           "previous vendor-owned string preserved on stop failure");
    vendor.syncStatus = SNTP_SYNC_STATUS_COMPLETED;
    int64_t epoch = -1;
    uint32_t seq = 0;
    verify(!backendNtpPollEpoch(&test.state, epoch, seq), "a failed stop cannot publish epoch");
    WiFi.link = WL_DISCONNECTED;
    verify(!test.start("different.test"), "reconnect start requires WiFi link");
    verify(!vendor.running, "reconnect failure still stops prior session");
    WiFi.link = WL_CONNECTED;
    std::string maxName(kMaxNtpServerLen, 'a');
    std::string overlong(kMaxNtpServerLen + 1u, 'a');
    verify(!test.start(overlong.c_str()), "overlong primary rejected without truncation");
    verify(!test.start("first.test", overlong.c_str()), "overlong backup rejected without truncation");
    verify(test.start(maxName.c_str(), maxName.c_str()), "64-character hostnames in both slots work");
    verify(vendor.readName(0) == maxName && vendor.readName(1) == maxName, "both maximum-length fields round trip");
    test.state.ntpSyncSeq = std::numeric_limits<uint32_t>::max();
    vendor.syncStatus = SNTP_SYNC_STATUS_COMPLETED;
    verify(backendNtpPollEpoch(&test.state, epoch, seq) && seq == 1u, "sequence rollover skips reserved zero");
    verify(!test.start(nullptr), "missing primary fails closed");
    verify(!vendor.running && !backendNtpPollEpoch(&test.state, epoch, seq), "no old epoch after failed reconfiguration");
}

}  // namespace
}  // namespace orange_sorter::cloud

int main() {
    using namespace orange_sorter::cloud;
    commandReuseAndReset();
    restartAndEpoch();
    linkAndQuiescenceFailure();
    std::cout << (failures == 0u ? "PASS" : "FAIL") << " N-02 " << checks
              << " checks, " << failures << " failures\n";
    return failures == 0u ? 0 : 1;
}

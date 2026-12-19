#pragma once

#include <stdint.h>

// Nur RAM. Der Aufrufer synchronisiert die Ereignisse und das Lesen des Snapshots.
class NetworkDiagnostics {
 public:
  struct Snapshot {
    uint32_t timeSyncs = 0;
    uint32_t disconnects = 0;
    uint32_t reacquisitions = 0;
    uint8_t lastDisconnectReason = 0;
    uint64_t lastTimeSyncMs = 0;
    uint64_t lastDisconnectMs = 0;
    uint64_t lastReacquisitionMs = 0;
  };

  void onTimeSync(uint64_t uptimeMs) {
    ++events_.timeSyncs;
    events_.lastTimeSyncMs = uptimeMs;
  }

  void onStationDisconnected(uint64_t uptimeMs, uint8_t reason) {
    ++events_.disconnects;
    events_.lastDisconnectReason = reason;
    events_.lastDisconnectMs = uptimeMs;
    waitingForIp_ = hadIp_;
  }

  void onStationGotIp(uint64_t uptimeMs) {
    // Erste IP und DHCP-Erneuerungen ohne Trennung sind keine Wiederverbindung.
    if (waitingForIp_) {
      ++events_.reacquisitions;
      events_.lastReacquisitionMs = uptimeMs;
    }
    hadIp_ = true;
    waitingForIp_ = false;
  }

  Snapshot snapshot() const { return events_; }

 private:
  Snapshot events_;
  bool hadIp_ = false;
  bool waitingForIp_ = false;
};

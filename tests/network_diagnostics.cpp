#include "network_diagnostics.h"

#include <cassert>

static void timeSyncRequiresNotificationInThisBoot() {
  NetworkDiagnostics boot;
  assert(boot.snapshot().timeSyncs == 0);
  boot.onTimeSync(0);  // An event at uptime zero is not the same as no event.
  const auto first = boot.snapshot();
  assert(first.timeSyncs == 1 && first.lastTimeSyncMs == 0);
  boot.onTimeSync(0x100000005ULL);  // Monotonic uptime does not wrap at 32 bits.
  const auto second = boot.snapshot();
  assert(second.timeSyncs == 2 && second.lastTimeSyncMs == 0x100000005ULL);

  const NetworkDiagnostics nextBoot;
  assert(nextBoot.snapshot().timeSyncs == 0);
}

static void onlyIpAfterAnEstablishedStationDisconnectCountsAsRecovery() {
  NetworkDiagnostics boot;
  boot.onStationDisconnected(5, 0);  // Startup failure before the station ever had an IP.
  boot.onStationGotIp(10);
  boot.onStationGotIp(20);  // Renewal without a disconnect.
  assert(boot.snapshot().disconnects == 1);
  assert(boot.snapshot().reacquisitions == 0);

  boot.onStationDisconnected(30, 7);
  const auto pending = boot.snapshot();
  assert(pending.disconnects == 2 && pending.lastDisconnectMs == 30 && pending.lastDisconnectReason == 7);
  assert(pending.reacquisitions == 0);
  boot.onStationDisconnected(40, 8);  // Another failed connection attempt while offline.
  boot.onStationGotIp(50);
  boot.onStationGotIp(55);
  const auto recovered = boot.snapshot();
  assert(recovered.disconnects == 3 && recovered.lastDisconnectMs == 40 && recovered.lastDisconnectReason == 8);
  assert(recovered.reacquisitions == 1 && recovered.lastReacquisitionMs == 50);

  boot.onStationDisconnected(60, 9);
  assert(boot.snapshot().lastReacquisitionMs == 50);
  boot.onStationGotIp(70);
  assert(boot.snapshot().reacquisitions == 2 && boot.snapshot().lastReacquisitionMs == 70);
  assert(boot.snapshot().timeSyncs == 0);  // Network events don't imply time sync.

  NetworkDiagnostics nextBoot;
  nextBoot.onStationGotIp(1);
  assert(nextBoot.snapshot().disconnects == 0 && nextBoot.snapshot().reacquisitions == 0);
}

int main() {
  timeSyncRequiresNotificationInThisBoot();
  onlyIpAfterAnEstablishedStationDisconnectCountsAsRecovery();
}

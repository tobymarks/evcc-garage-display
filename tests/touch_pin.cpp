#include "touch_pin.h"

#include <cassert>
#include <cstring>

using namespace touchpin;

struct Store {
  Record record{};
  Stored state = Stored::Absent;
  bool writable = true;
  static bool save(void* ctx, const Record* value) {
    auto& self = *static_cast<Store*>(ctx);
    if (!self.writable) return false;
    self.state = value ? Stored::Present : Stored::Absent;
    if (value) self.record = *value;
    return true;
  }
  static void salt(uint8_t* out, size_t size) { memset(out, 42, size); }
  // Deterministic host double; firmware uses its SDK's SHA-256 implementation.
  static bool digest(const uint8_t* salt, const char* text, size_t size, uint8_t* out) {
    memset(out, salt[0], sizeof(Record::digest));
    memcpy(out, text, size);
    return true;
  }
  Gate boot() { return Gate({this, save, salt, digest}, state, record); }
};

int main() {
  Store store;
  auto gate = store.boot();
  assert(gate.allows(0) && gate.allowsPortal());
  assert(gate.enroll("00000", 5) == Result::Invalid);
  assert(gate.enroll("00000X", 6) == Result::Invalid);
  store.writable = false;
  assert(gate.enroll("00000*", 6) == Result::Fault && gate.allows(0));
  store.writable = true;
  assert(gate.enroll("00000*", 6) == Result::Ok);
  assert(!gate.allows(0) && !gate.allowsPortal());
  auto reboot = store.boot();
  assert(!reboot.allows(100) && !reboot.allowsPortal());
  assert(reboot.unlock("00000#", 6, 100) == Result::Wrong);
  assert(reboot.unlock("00000*", 6, 101) == Result::Wait);
  const uint32_t t = 100 + RetryMs;
  assert(reboot.unlock("00000*", 6, t) == Result::Ok);
  assert(reboot.allows(t) && !reboot.allowsPortal());
  const auto session = reboot.generation();
  assert(reboot.permits(session, t));
  reboot.notePress(t + IdleMs - 1);
  assert(reboot.allows(t + IdleMs));
  assert(!reboot.allows(t + 2 * IdleMs - 1));
  reboot.notePress(t + 2 * IdleMs - 1);
  assert(!reboot.allows(t + 2 * IdleMs - 1));
  assert(reboot.generation() != session);
  const uint32_t wrap = UINT32_MAX - 100;
  assert(reboot.unlock("00000*", 6, wrap) == Result::Ok);
  assert(!reboot.permits(session, wrap)); // a queued write cannot inherit a later unlock
  assert(!reboot.permits(reboot.generation(), wrap + IdleMs)); // reject at dispatch even before expire()
  assert(reboot.allows(wrap + IdleMs - 1));
  assert(!reboot.allows(wrap + IdleMs));
  assert(reboot.disable("00000*", 6, wrap + IdleMs) == Result::Locked);
  assert(reboot.unlock("00000*", 6, wrap + IdleMs) == Result::Ok);
  assert(reboot.disable("00000#", 6, wrap + IdleMs) == Result::Wrong);
  assert(reboot.disable("00000*", 6, wrap + IdleMs) == Result::Locked);
  const uint32_t next = wrap + IdleMs + RetryMs;
  assert(reboot.unlock("00000*", 6, next) == Result::Ok);
  store.writable = false;
  assert(reboot.disable("00000*", 6, next) == Result::Fault);
  assert(!reboot.allowsPortal());
  store.writable = true;
  assert(reboot.disable("00000*", 6, next) == Result::Ok);
  assert(store.boot().allowsPortal());
  store.state = Stored::Fault;
  auto corrupt = store.boot();
  assert(!corrupt.allows(0) && !corrupt.allowsPortal());
  assert(corrupt.unlock("00000*", 6, 0) == Result::Fault);
  assert(corrupt.enroll("00000*", 6) == Result::Locked);
}

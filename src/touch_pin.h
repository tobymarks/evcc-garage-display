#pragma once

#include <stddef.h>
#include <stdint.h>

namespace touchpin {
constexpr uint32_t IdleMs = 60000;
constexpr uint32_t RetryMs = 5000;
constexpr size_t MinLength = 6;
constexpr size_t MaxLength = 10;

enum class Stored { Absent, Present, Fault };
enum class Result { Ok, Locked, Invalid, Wrong, Wait, Fault };

struct Record {
  uint8_t salt[16];
  uint8_t digest[32];
};

inline void wipe(void* memory, size_t size) {
  auto* p = static_cast<volatile uint8_t*>(memory);
  while (size--) *p++ = 0;
}

inline bool valid(const char* pin, size_t size) {
  if (size < MinLength || size > MaxLength) return false;
  for (size_t i = 0; i < size; ++i)
    if ((pin[i] < '0' || pin[i] > '9') && pin[i] != '*' && pin[i] != '#') return false;
  return true;
}

struct Backend {
  void* context;
  bool (*save)(void*, const Record*);  // nullptr removes the record
  void (*salt)(uint8_t*, size_t);
  bool (*digest)(const uint8_t*, const char*, size_t, uint8_t*);
};

// Published without credential material so the network task can check a queued touch command.
struct Lease {
  uint32_t generation, activity;
  bool disabled, unlocked;

  bool permits(uint32_t ticket, uint32_t now) const {
    return generation == ticket && (disabled || (unlocked && now - activity < IdleMs));
  }
};

class Gate {
 public:
  Gate(const Backend& backend, Stored state, const Record& record)
      : backend_(backend), record_(record), state_(state) {}

  bool allowsPortal() const { return state_ == Stored::Absent; }
  Lease lease() const { return {generation_, activity_, allowsPortal(), unlocked_}; }
  bool permits(uint32_t ticket, uint32_t now) const { return lease().permits(ticket, now); }
  bool allows(uint32_t now) const { return permits(generation_, now); }
  uint32_t generation() const { return generation_; }
  void observe(void (*observer)(Lease)) {
    observer_ = observer;
    publish();
  }

  void lock() {
    if (!unlocked_) return;
    ++generation_;
    unlocked_ = false;
    publish();
  }

  void expire(uint32_t now) {
    if (!allows(now)) lock();
    if (retry_ && now - failedAt_ >= RetryMs) retry_ = false;
  }

  // Only a new physical press counts. A held press cannot revive an expired session.
  void notePress(uint32_t now) {
    expire(now);
    if (unlocked_) {
      activity_ = now;
      publish();
    }
  }

  Result enroll(const char* pin, size_t size) {
    if (!allowsPortal()) return Result::Locked;
    if (!valid(pin, size)) return Result::Invalid;
    Record next{};
    backend_.salt(next.salt, sizeof(next.salt));
    if (!backend_.digest(next.salt, pin, size, next.digest) || !backend_.save(backend_.context, &next))
      return Result::Fault;
    record_ = next;
    state_ = Stored::Present;
    ++generation_;
    publish();
    return Result::Ok;  // starts locked
  }

  Result unlock(const char* pin, size_t size, uint32_t now) {
    if (state_ == Stored::Fault) return Result::Fault;
    if (state_ != Stored::Present) return Result::Locked;
    expire(now);
    const Result result = check(pin, size, now);
    if (result == Result::Ok) {
      ++generation_;
      activity_ = now;
      unlocked_ = true;
      publish();
    }
    return result;
  }

  Result disable(const char* pin, size_t size, uint32_t now) {
    expire(now);
    if (!unlocked_) return Result::Locked;
    const Result result = check(pin, size, now);
    if (result != Result::Ok) return result;
    if (!backend_.save(backend_.context, nullptr)) return Result::Fault;
    wipe(&record_, sizeof(record_));
    unlocked_ = false;
    ++generation_;
    state_ = Stored::Absent;
    publish();
    return Result::Ok;
  }

 private:
  void publish() const { if (observer_) observer_(lease()); }

  Result check(const char* pin, size_t size, uint32_t now) {
    if (retry_ && now - failedAt_ < RetryMs) return Result::Wait;
    if (!valid(pin, size)) return Result::Invalid;
    uint8_t digest[sizeof(record_.digest)]{};
    const bool calculated = backend_.digest(record_.salt, pin, size, digest);
    uint8_t mismatch = 0;
    for (size_t i = 0; i < sizeof(digest); ++i) mismatch |= digest[i] ^ record_.digest[i];
    wipe(digest, sizeof(digest));
    if (!calculated) return Result::Fault;
    if (!mismatch) return Result::Ok;
    lock();
    failedAt_ = now;
    retry_ = true;
    return Result::Wrong;
  }

  Backend backend_;
  void (*observer_)(Lease) = nullptr;
  Record record_;
  Stored state_;
  uint32_t activity_ = 0, failedAt_ = 0, generation_ = 0;
  bool unlocked_ = false, retry_ = false;
};
}  // namespace touchpin

#!/usr/bin/env python3
"""Host baseline for evcc_client's command mailbox; no hardware/network access.

Run: python3 tests/command_slot_probe.py
Compile the actual mailbox, request functions and single scan from evcc_client.
Stubs model the lock and dispatch, not the mailbox. A callback enqueues requests
while a command is in flight, at a deterministic point outside the lock.
"""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'src/evcc_client.cpp').read_text()
header = (ROOT / 'src/evcc_client.h').read_text()
config = (ROOT / 'src/config.h').read_text()


def between(text, start, end):
    start_at = text.index(start)
    return text[start_at:text.index(end, start_at)]


preamble = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "charge_plan.h"
#include "price_limit.h"
using std::size_t;
static uint8_t lpCount = 2;
static bool locked = false;
static constexpr int lock = 1, portMAX_DELAY = 0;
static void xSemaphoreTake(int, int) { assert(!locked); locked = true; }
static void xSemaphoreGive(int) { assert(locked); locked = false; }
static uint32_t now = 0;
static uint32_t millis() { return now; }
#define strlcpy probe_strlcpy
static size_t probe_strlcpy(char* out, const char* in, size_t cap) {
  const size_t len = std::strlen(in);
  if (cap) { const size_t n = len < cap ? len : cap - 1; std::memcpy(out, in, n); out[n] = 0; }
  return len;
}
static bool wifi = true;
static constexpr int WL_CONNECTED = 1;
static struct { int status() const { assert(!locked); return wifi; } } WiFi;
static uint32_t acceptedSession = 22;
static bool allowTouchDispatch(uint32_t session) { assert(!locked); return session == acceptedSession; }
'''

stubs = r'''
namespace evcc {
uint32_t requestMode(uint8_t, ChargeMode, uint32_t);
uint32_t requestBoost(uint8_t, bool, uint32_t);
uint32_t requestVehicle(uint8_t, const char*, uint32_t);
uint32_t requestLimit(uint8_t, bool, float, uint32_t);
uint32_t requestCo2(uint8_t, double, int, uint32_t);
uint32_t requestPrice(uint8_t, const pricelimit::Limit&, int, uint32_t);
uint32_t requestPhases(uint8_t, int, int, uint32_t);
uint32_t requestPlan(uint8_t, const chargeplan::Plan&, const chargeplan::Plan&, const char*, uint32_t);
CommandStatus status(Command, uint8_t);
}
static int modeCalls = 0, boostCalls = 0, vehicleCalls = 0, payloadCalls = 0;
static uint32_t replaced = 0, newest = 0;
static bool setMode(uint8_t index, ChargeMode mode) {
  assert(!locked);
  ++modeCalls;
  if (index == 1) { assert(mode == ChargeMode::Slow); return true; }
  if (modeCalls == 1) {
    assert(mode == ChargeMode::Smart);
    // Leave this scan's mode request in flight while overwriting that same slot.
    replaced = evcc::requestMode(0, ChargeMode::Off, 11);
    newest = evcc::requestMode(0, ChargeMode::Fast, 22);
    assert(evcc::status(Command::Mode, 0).id == 0);
    return false;
  }
  assert(mode == ChargeMode::Fast);
  return true;
}
static bool setBoost(uint8_t index, bool value) { assert(!locked && index == 0 && value); ++boostCalls; return true; }
static bool setVehicle(uint8_t index, const char* value) {
  assert(!locked && index == 0 && std::strcmp(value, "last") == 0); ++vehicleCalls; return true;
}
static bool setLimit(uint8_t i, bool energy, float value) {
  assert(!locked && i == 1 && energy && value == 12.5f); ++payloadCalls; return true;
}
static bool setCo2(uint8_t i, const Co2Request& r, uint32_t session) {
  assert(!locked && i == 0 && session == 22 && r.before == 135.5 && r.value == 220 && r.requestedMs == 42);
  ++payloadCalls; return true;
}
static bool setPrice(uint8_t i, const PriceRequest& r, uint32_t session) {
  assert(!locked && i == 1 && session == 22 && r.before.supported && r.before.set && r.before.value == .125);
  assert(r.milli == -15 && r.requestedMs == 42); ++payloadCalls; return true;
}
static bool setPhases(uint8_t i, const PhasesRequest& r, uint32_t session) {
  assert(!locked && i == 0 && session == 22 && r.before == 3 && r.value == 1 && r.requestedMs == 42);
  ++payloadCalls; return true;
}
static bool setPlan(uint8_t i, const PlanRequest& r, uint32_t session) {
  assert(!locked && i == 1 && session == 22 && r.requestedMs == 42 && std::strcmp(r.vehicle, "example") == 0);
  assert(r.before.supported && r.before.soc && r.before.time == 2300000000LL && r.before.goal == 70);
  assert(r.target.supported && !r.target.soc && r.target.time == 2400000000LL && r.target.goal == 22.5f);
  ++payloadCalls; return true;
}
'''

cases = r'''
static void expect(Command command, uint8_t index, uint32_t id, CommandResult result, uint32_t doneMs) {
  const auto status = evcc::status(command, index);
  assert(status.id == id && status.result == result && status.doneMs == doneMs);
}
int main() {
  using namespace evcc;
  const auto skipped = requestMode(0, ChargeMode::Off, 11);
  const auto first = requestMode(0, ChargeMode::Smart, 22);
  const auto other = requestMode(1, ChargeMode::Slow, 22);
  const auto boost = requestBoost(0, true, 22);
  requestVehicle(0, "first", 11);
  const auto vehicle = requestVehicle(0, "last", 22);
  now = 42;
  const auto limit = requestLimit(1, true, 12.5f, 22);
  const auto co2 = requestCo2(0, 135.5, 220, 22);
  const auto price = requestPrice(1, {true, true, .125}, -15, 22);
  const auto phases = requestPhases(0, 3, 1, 22);
  char planVehicle[] = "example";
  const auto plan = requestPlan(1, {true, true, 2300000000LL, 70},
                               {true, false, 2400000000LL, 22.5f}, planVehicle, 22);
  planVehicle[0] = 'X';  // the queued command must own its copy
  assert(skipped != 0 && first != skipped && other != first);
  assert(requestMode(2, ChargeMode::Off, 22) == 0);
  expect(Command::Mode, 2, 0, CommandResult::None, 0);
  now = 100;
  scan();
  assert(modeCalls == 2 && boostCalls == 1 && vehicleCalls == 1);
  assert(newest && replaced && newest != replaced && newest != first);
  expect(Command::Mode, 0, first, CommandResult::Failed, 100);
  expect(Command::Mode, 1, other, CommandResult::Ok, 100);
  expect(Command::Boost, 0, boost, CommandResult::Ok, 100);
  expect(Command::Vehicle, 0, vehicle, CommandResult::Ok, 100);
  assert(payloadCalls == 5);
  expect(Command::Limit, 1, limit, CommandResult::Ok, 100);
  expect(Command::Co2, 0, co2, CommandResult::Ok, 100);
  expect(Command::Price, 1, price, CommandResult::Ok, 100);
  expect(Command::Phases, 0, phases, CommandResult::Ok, 100);
  expect(Command::Plan, 1, plan, CommandResult::Ok, 100);
  now = 200;
  scan();
  assert(modeCalls == 3 && boostCalls == 1 && vehicleCalls == 1);
  expect(Command::Mode, 0, newest, CommandResult::Ok, 200);
  expect(Command::Mode, 1, other, CommandResult::Ok, 100);
  now = 300;
  scan();
  expect(Command::Mode, 0, newest, CommandResult::Ok, 200);
  const auto expired = requestMode(0, ChargeMode::Off, 11);
  scan();
  expect(Command::Mode, 0, expired, CommandResult::Failed, 300);
  nextId = UINT32_MAX;
  const auto offline = requestMode(0, ChargeMode::Off, 22);
  assert(offline == 1);
  now = 400;
  wifi = false;
  scan();
  expect(Command::Mode, 0, offline, CommandResult::Failed, 400);
  assert(!locked && modeCalls == 3);
  std::printf("command mailbox: all 8 payloads, overwrite/isolation, in-flight completion, PIN session, offline and ID wrap passed; %zu bytes\n", mailboxBytes);
  if (mailboxBytes > 2500) { std::fputs("command mailbox exceeds 2500 byte host budget\n", stderr); return 1; }
}
'''

scan = between(source, '    for (int c = 0;', '    if (WiFi.status() == WL_CONNECTED && (lastPoll')
compact = 'static Payloads payloads[' in source
request_start = ('template <typename T>\nstatic uint32_t request(Command' if compact
                 else 'static uint32_t request(Command')
translation_unit = '\n'.join([
    preamble,
    between(header, 'enum class ChargeMode', '#define MAX_VEHICLES'),
    next(line for line in config.splitlines() if line.startswith('#define MAX_LOADPOINTS ')),
    between(header, 'enum class CommandResult', '// Verlauf der Abfragen'),
    between(source, 'struct Co2Request', 'static TaskHandle_t taskHandle;'),
    'static constexpr auto mailboxBytes = sizeof(slots)' + (' + sizeof(payloads)' if compact else '') + ';',
    stubs,
    'static void scan() { [[maybe_unused]] uint32_t lastPoll = 1;\n' + scan + '}\n',
    between(source, request_start, 'uint32_t evcc::stackFree()'),
    cases,
])

with tempfile.TemporaryDirectory(prefix='evcc-command-slot-') as tmp:
    cpp = Path(tmp) / 'probe.cpp'
    executable = cpp.with_suffix('')
    compile_args = [os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-I', str(ROOT / 'src'), str(cpp), '-o', str(executable)]
    cpp.write_text(translation_unit)
    subprocess.run(compile_args, check=True)
    subprocess.run([str(executable)], check=True)

    if os.environ.get('CHECK_MUTATION') == '1':
        # Completing an in-flight command must NOT clear the queued successor.
        original = 'slot.done.id = id;'
        assert translation_unit.count(original) == 1
        cpp.write_text(translation_unit.replace(original, 'slot.wantedId = 0; ' + original))
        subprocess.run(compile_args, check=True)
        mutant = subprocess.run([str(executable)], capture_output=True, text=True, cwd=tmp)
        assert mutant.returncode != 0 and 'modeCalls == 3 && boostCalls == 1' in mutant.stderr, mutant.stderr
        print('negative control: probe detected a successor dropped on completion')

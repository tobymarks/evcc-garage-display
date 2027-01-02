#!/usr/bin/env python3
"""Compile the production OTA install, worker, scheduler and /update handler on host.

Only transport, flash, manifest results, clock and UI/RTOS boundaries are faked.
Run: python3 tests/update_download.py [success|missing|manifest-recheck|manifest-invalid]
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def between(text, start, end):
    start_at = text.index(start)
    return text[start_at:text.index(end, start_at)]


STUBS = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "update_schedule.h"

#define FW_VERSION "host"
#define ICON_SETTINGS "settings"
struct String : std::string {
  using std::string::string;
  explicit String(unsigned long n) : std::string(std::to_string(n)) {}
};
constexpr int bytes = 4096;
constexpr auto checksum = "00000000000000000000000000000000";
constexpr auto candidate = "test-candidate";
static bool missing;
static std::string calls;
struct esp_partition_t {};
static esp_partition_t target;
static const esp_partition_t* esp_ota_get_next_update_partition(void*) { return &target; }
struct NetworkClientSecure {};
struct Stream {};
constexpr int HTTP_CODE_OK = 200, U_FLASH = 0;
struct HTTPClient {
  bool open = false;
  Stream stream;
  int GET() { assert(!open); open = true; calls += "get "; return HTTP_CODE_OK; }
  int getSize() const { assert(open); return bytes; }
  Stream* getStreamPtr() { assert(open); calls += "stream "; return missing ? nullptr : &stream; }
  void end() { assert(open); open = false; calls += "close "; }
};
static void begin(HTTPClient&, NetworkClientSecure&, const String& url) { assert(url == "app.bin"); }
static struct {
  bool active = false;
  bool md5Set = false;
  bool begin(int len, int mode) {
    assert(!active && len == bytes && mode == U_FLASH);
    active = true;
    calls += "begin ";
    return true;
  }
  const char* errorString() const { return "flash error"; }
  void setMD5(const char* md5) { assert(active && md5 == std::string(checksum)); md5Set = true; }
  size_t writeStream(Stream&) { assert(active && md5Set && !missing); calls += "write "; return bytes; }
  bool end() { assert(active && md5Set); active = md5Set = false; calls += "finish "; return true; }
  void abort() { assert(active); active = md5Set = false; calls += "abort "; }
} Update;
static bool flashMatches(const esp_partition_t* p, size_t n, const String& md5) {
  assert(p == &target && n == bytes && md5 == checksum);
  calls += "readback ";
  return true;
}
using TaskHandle_t = int;
constexpr int pdTRUE = 1, pdPASS = 1, portMAX_DELAY = 0, WL_CONNECTED = 1;
static bool notified = false;
struct WorkerIdle {};
static void ulTaskNotifyTake(int, int) {
  if (!notified) throw WorkerIdle{};
  notified = false;
}
static void xTaskNotifyGive(int handle) { assert(handle && !notified); notified = true; }
static int xTaskCreatePinnedToCore(void (*)(void*), const char*, int, void*, int, int* h, int) {
  *h = 1;
  return pdPASS;
}
static uint32_t now = UPDATE_IDLE_MS, lastActivity, restartAt;
static uint32_t millis() { return now; }
static struct { int status() const { return WL_CONNECTED; } } WiFi;
namespace settings {
static struct { bool autoUpdate = true, dailyUpdateCheck = false; } options;
static const decltype(options)& get() { return options; }
}
static bool portalActive = false;
static bool previewActive() { return false; }
static bool anyPending() { return false; }
static bool anyCharging() { return false; }
static const char* tr(const char* text) { return text; }
namespace ui {
static int messages, returnsToMain;
static void showMessage(const char*, const char*, const char*) { ++messages; }
static void showMain() { ++returnsToMain; }
}
static struct {
  bool checkArg = false, installArg = false;
  int code = 0;
  std::string type, body;
  bool hasArg(const char* key) { return !strcmp(key, "check") ? checkArg : installArg; }
  void send(int c, const char* t, const String& b) { code = c; type = t; body = b; }
} web;
'''

FIXTURES = r'''
static void noteAttempt(bool readbackOk) { assert(readbackOk); ++triedCount; calls += "attempt "; }
static bool manifestFails, manifestInvalid;
static void check() {
  calls += "check ";
  if (manifestFails) {
    calls += "manifest-error ";
    // The production non-200 branch is inserted here by the harness.
    HTTPClient http;
    http.GET();
    const int code = -1;
    MANIFEST_HTTP_ERROR
  }
  if (manifestInvalid) INVALID_MANIFEST_BODY
  std::strcpy(available, candidate);
  binUrl = "app.bin";
  binMd5 = checksum;
  binSize = bytes;
}
'''

TEST = r'''
static void runJob() {
  assert(updater::working() && notified);
  try { task(nullptr); } catch (const WorkerIdle&) {}
  assert(!updater::working() && !notified);
}

static void expectWire(const char* line) {
  updateRoute();
  assert(web.code == 200 && web.type == "text/plain; charset=utf-8");
  assert(web.body == std::string("Firmware host\nAutomatische Updates: an\nLetzte Prüfung: ") + line + "\n");
}

int main(int argc, char** argv) {
  assert(argc == 2);
  missing = !strcmp(argv[1], "missing");
  if (!strcmp(argv[1], "manifest-recheck") || !strcmp(argv[1], "manifest-invalid")) {
    settings::options.autoUpdate = false;
    web.checkArg = true;
    updateRoute();
    web.checkArg = false;
    handleUpdates();
    runJob();
    handleUpdates();
    assert(!updater::working() && *updater::availableVersion());

    manifestInvalid = !strcmp(argv[1], "manifest-invalid");
    manifestFails = !manifestInvalid;
    calls.clear();
    web.checkArg = web.installArg = true;
    updateRoute();
    web.checkArg = web.installArg = false;
    handleUpdates();
    runJob();
    updateRoute();
    const char* message = manifestInvalid ? "update.json unlesbar" : "Prüfung fehlgeschlagen (HTTP -1)";
    assert(web.body == std::string("Firmware host\nAutomatische Updates: aus\nLetzte Prüfung: ") + message + "\n");
    handleUpdates();
    assert(!updater::working() && "failed recheck must not queue an install of the previous offer");
    assert(!*updater::availableVersion() && !restartAt && !forceInstall);
    assert(calls == (manifestInvalid ? "check " : "check manifest-error get close "));

    // The failed manual request must not be carried over to a later successful check.
    manifestFails = manifestInvalid = false;
    now += UPDATE_CHECK_INTERVAL_MS;
    handleUpdates();
    runJob();
    handleUpdates();
    assert(*updater::availableVersion() && !updater::working() && !restartAt);
    std::puts(argv[1]);
    return 0;
  }
  // Use the ordinary manual check/installation request, with a successful manifest check.
  web.checkArg = web.installArg = true;
  updateRoute();
  web.checkArg = web.installArg = false;
  handleUpdates();
  runJob();
  handleUpdates();
  assert(ui::messages == 1);
  runJob();
  handleUpdates();
  if (missing) {
    assert(calls == "check get begin stream abort close ");
    assert(!Update.active && !restartPending && !restartAt && triedCount == 0);
    assert(ui::returnsToMain == 1 && !forceInstall && !*updater::availableVersion());
    expectWire("Download abgebrochen: kein Datenstrom");

    // No tight retry. The next scheduled check must run before a new installation.
    now += UPDATE_CHECK_INTERVAL_MS - 1;
    handleUpdates();
    assert(!updater::working());
    ++now;
    calls.clear();
    handleUpdates();
    assert(job == Job::Check);
    runJob();
    missing = false;
    handleUpdates();
    assert(ui::messages == 2);
    runJob();
    handleUpdates();
  }
  assert(calls == "check get begin stream write close finish readback attempt ");
  assert(!Update.active && restartPending && restartAt == now + 1000 && triedCount == 1);
  assert(ui::returnsToMain == (strcmp(argv[1], "missing") ? 0 : 1));
  expectWire("test-candidate installiert");
  std::puts(argv[1]);
}
'''


def main():
    updater = (ROOT / 'src/updater.cpp').read_text()
    header = (ROOT / 'src/updater.h').read_text()
    app = (ROOT / 'src/main.cpp').read_text()
    wire = between(app, 'guarded("/update", []() {', '  });')
    route = wire.replace('guarded("/update", []()', 'static void updateRoute()', 1) + '}\n'
    check = between(updater, 'static void check()', 'static bool install()')
    http_error = between(check, '  if (code != HTTP_CODE_OK)', '  JsonDocument doc;')
    invalid_manifest = between(check, '  if (err || !*version', '  if (!strcmp(version, FW_VERSION))')
    source = '\n'.join([
        STUBS,
        header[header.index('namespace updater {'):],
        between(updater, 'enum class Job', 'static void clearAttempts()'),
        FIXTURES.replace('MANIFEST_HTTP_ERROR', http_error).replace(
            'INVALID_MANIFEST_BODY', '{' + invalid_manifest.split('{', 1)[1]),
        between(updater, 'static bool install()', 'void updater::begin()'),
        between(updater, 'updater::Event updater::loop(', 'void updater::confirm()'),
        'void updater::confirm() { confirmed = true; }',
        updater[updater.index('void updater::installNow()'):],
        route,
        between(app, 'static void handleUpdates() {', 'void loop() {'),
        TEST,
    ])
    with tempfile.TemporaryDirectory(prefix='evcc-update-') as tmp:
        src = Path(tmp) / 'update.cpp'
        exe = Path(tmp) / 'update'
        src.write_text(source)
        subprocess.run([
            os.environ.get('CXX', 'c++'), '-std=c++11', '-Wall', '-Wextra', '-Werror',
            '-fsanitize=null', '-fno-sanitize-recover=null', '-I', str(ROOT / 'src'),
            src, '-o', exe,
        ], check=True)
        for scenario in sys.argv[1:] or ('success', 'missing', 'manifest-recheck', 'manifest-invalid'):
            subprocess.run([exe, scenario], check=True)


if __name__ == '__main__':
    main()

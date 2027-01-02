'use strict';

// Compile the actual /settings GET render excerpts and language table. Stub only
// Arduino String, time and diagnostics; run the rendered updater in a fake DOM.
const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const vm = require('node:vm');

const src = path.join(__dirname, '../src');
const source = fs.readFileSync(path.join(src, 'main.cpp'), 'utf8');
function between(text, start, end) {
  const a = text.indexOf(start), b = text.indexOf(end, a + start.length);
  assert.ok(a >= 0 && b > a, `Missing renderer markers: ${start} … ${end}`);
  return text.slice(a, b);
}
const handler = between(source, 'static void handleSettings()', '// ---------- Solarseite einrichten');
const build = fs.mkdtempSync(path.join(os.tmpdir(), 'settings-versions-'));
const cpp = path.join(build, 'render.cpp'), binary = path.join(build, 'render');
const installed = '2026-12-29-abcdef0', evcc = '0.321.1', next = '2026-12-29-fedcba0';
const news = 'https://tobymarks.github.io/evcc-garage-display/neuerungen.html';

async function checkRenderAndUpdate() {
  fs.writeFileSync(cpp, `
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include "lang.h"
#include "config.h"
#define PROGMEM
#define FW_VERSION "${installed}"
struct String : std::string {
  using std::string::string;
  String(const std::string& value) : std::string(value) {}
  void concat(const char* text, size_t count) { append(text, count); }
};
namespace evcc {
  struct Diagnostics { uint32_t lastOkMs; char version[24]; };
  Diagnostics fixture{0, "${evcc}"};
  Diagnostics diagnostics() { return fixture; }
}
uint32_t millis() { return 240000; }
${between(source, 'static const char SETTINGS_HEAD[]', '// Beschriftung eines Felds')}
${between(source, 'static String fmt(', 'static String timeoutLabel(')}
${between(source, 'static const char UPDATE_SCRIPT[]', '\n#endif\nstatic void handleSettings()')}
int main(int argc, char** argv) {
  if (argc != 3) return 2;
  lang::set(argv[1][0] == 'e' ? Lang::En : Lang::De);
  evcc::fixture.lastOkMs = std::stoul(argv[2]);
  String h = page(SETTINGS_HEAD);
  ${between(handler, '  h += String("<form', '  h += String("<div class=')}
  ${between(handler, '  h += "<h2>Firmware', '  h += toggle("updaily"')}
  h += page(UPDATE_SCRIPT);
  puts(h.c_str());
}
`);
  execFileSync('c++', ['-std=c++11', '-Wall', '-Wextra', '-Werror', '-I' + src, cpp,
    path.join(src, 'lang.cpp'), path.join(src, 'lang_en.cpp'), '-o', binary], { stdio: 'inherit' });

  const texts = {
    de: ['Verbindung', 'Verbunden mit evcc', 'evcc antwortet nicht mehr', 'Noch keine Antwort von evcc',
      'Installierte Display-Firmware:', 'Neuerungen', 'Jetzt aktualisieren', 'Aktualisiert auf Version'],
    en: ['Connection', 'Connected to evcc', 'evcc has stopped responding', 'No response from evcc yet',
      'Installed display firmware:', 'Release notes', 'Update now', 'Updated to version'],
  };
  for (const [lang, words] of Object.entries(texts)) {
    for (const [lastOk, status] of [[239000, words[1] + ' ' + evcc], [150000, words[2]], [0, words[3]]]) {
      const html = execFileSync(binary, [lang, String(lastOk)], { encoding: 'utf8' });
      assert.ok(html.includes(`<html lang="${lang}">`));
      const top = between(html, `<h2>${words[0]}</h2>`, '<h2>Firmware</h2>');
      assert.ok(top.match(/<p class="st(?: bad)?">([^<]+)<\/p>/)[1].startsWith(status));
      assert.equal(top.includes(evcc), lastOk === 239000, 'only a current evcc connection shows its version');
      const line = top.match(/<p[^>]*>([^<]+)<span id="fwv-top">([^<]+)<\/span>[^<]*<a href="([^"]+)"[^>]*>([^<]+)<\/a><\/p>/);
      assert.ok(line, 'the connection group must render a separately labeled firmware version and adjacent link');
      assert.deepEqual(line.slice(1).map(s => s.trim()), [words[4], installed, news, words[5]]);
      assert.ok(html.includes(`<button type="button" class="plain" id="upd">${words[6]}</button>`));

      const nodes = { 'fwv-top': { textContent: line[2] }, fwv: { textContent: html.match(/id="fwv">([^<]+)/)[1] },
        upd: {}, updmsg: { hidden: true } };
      assert.equal(nodes.fwv.textContent, installed);
      const urls = [];
      let poll;
      vm.runInNewContext(html.match(/<script>([\s\S]+)<\/script>/)[1], {
        document: { getElementById: id => nodes[id] },
        fetch: async url => { urls.push(url); return { text: async () => `Firmware ${next}\n` }; },
        setInterval: callback => { poll = callback; return 1; }, clearInterval: () => { poll = null; },
      });
      assert.deepEqual(urls, [], 'rendering does not trigger an update');
      await nodes.upd.onclick();
      assert.equal(nodes.upd.disabled, true);
      await poll();
      assert.deepEqual(urls, ['/update?check=1&install=1', '/update']);
      assert.equal(poll, null);
      assert.equal(nodes.upd.disabled, false);
      assert.equal(nodes.updmsg.textContent, `${words[7]} ${next}.`);
      assert.equal(nodes.fwv.textContent, next);
      assert.equal(nodes['fwv-top'].textContent, next);
    }
  }
  console.log('Settings versions: DE/EN, online/stale/offline evcc, link and update flow OK');
}

(async () => {
  try { await checkRenderAndUpdate(); }
  finally { fs.rmSync(build, { recursive: true, force: true }); }
})().catch(error => { console.error(error); process.exitCode = 1; });

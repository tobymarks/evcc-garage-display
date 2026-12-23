'use strict';

// Run the actual inline editor script without an ESP32 or a browser.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const source = fs.readFileSync(path.join(__dirname, '../src/main.cpp'), 'utf8');
const script = source.match(/SOLAR_EDITOR_TAIL\[\] PROGMEM = R"HTML\(([\s\S]*?)<\/script>/)[1].replace('{{@locale}}', 'de-DE');

function preview(config) {
  const nodes = Object.fromEntries(['aBig', 'aMid', 'aTiles', 'cap', 'clock', 'dirty', 'dots', 'editorTitle', 'leave', 'ldrop', 'lsave', 'off', 'real', 'reset', 's480', 'saved', 'screen', 'shot', 'slots', 'undo'].map(id => [id, {}]));
  const form = {
    querySelectorAll: () => [],
    elements: Object.fromEntries(['big', 'mid', 't1', 't2', 't3'].map(id => [id, {}])),
  };
  const urls = [];
  vm.runInNewContext('const C=' + JSON.stringify(config) + script, {
    document: { forms: [form], getElementById: id => nodes[id], querySelectorAll: () => [] },
    addEventListener() {},
    ResizeObserver: class { observe() {} },
    history: { replaceState: (_state, _title, url) => urls.push(url) },
    fetch: url => { urls.push(url); return Promise.reject(new Error('no device')); },
  });
  return { tiles: nodes.aTiles.innerHTML, slots: nodes.slots.innerHTML, savedMiddle: form.elements.t2.value,
    nodes, urls };
}

const base = { big: 0, mid: 1, t: [9, 1, 9], on: 1, saved: 0, has: { fc: 1 },
  v: { pv: 0, sur: 0, home: 450, grid: 450, batp: 0, soc: 0, today: 10, rest: 0, tom: 2, fc: 10 } };

const evening = preview({ ...base, hideRest: 1 });
assert.doesNotMatch(evening.tiles, /0\{\{@dec\}\}0 kWh/, 'hidden forecast must not look like a numeric prediction');
assert.match(evening.tiles, /\{\{Ausgeblendet\}\}/);
assert.match(evening.tiles, /data-slot="t2"/, 'middle tile remains clickable');
assert.match(evening.slots, /name="r_t2" value="1" checked>/, 'forecast option remains selectable');
const restOption = evening.slots.match(/name="r_t2" value="1"[^<]*>(.*?)<\/label>/)[1];
assert.match(restOption, /\{\{Ausgeblendet\}\}/, 'the forecast option also marks the tile as hidden');
assert.equal(evening.savedMiddle, 1, 'saving still preserves the selected forecast');
assert.match(preview({ ...base, hideRest: 0, v: { ...base.v, rest: 0.1 } }).tiles, /0\{\{@dec\}\}1 kWh/);
assert.match(preview({ ...base, hideRest: 0, v: null }).tiles, /4\{\{@dec\}\}3 kWh/);
assert.match(preview({ ...base, hideRest: 1, t: [9, 6, 9] }).tiles, /\{\{VERBRAUCH\}\}/);
const priced = preview({ ...base, t: [9, 11, 9], has: { price: 1 }, v: { ...base.v, price: '-2,5 ct' } });
assert.match(priced.tiles, /\{\{NETZPREIS\}\}<\/span><span class="w">-2,5 ct</, 'negative prices are real prices');
assert.match(priced.slots, /name="r_t2" value="11" checked>/);
const unpriced = preview({ ...base, has: { price: 0 }, v: { ...base.v, price: '' } });
assert.match(unpriced.slots, /name="r_t2" value="11" disabled>/, 'no current price: not selectable');
const second = preview({ ...base, second: 1, saved: 1, big: 2, page: 7, pages: 8 });
assert.deepEqual(preview({ ...base, saved: 1 }).urls, ['/solar']);
assert.deepEqual(second.urls, ['/solar2'], 'saving must keep later posts on the second editor');
assert.equal(second.nodes.editorTitle.textContent, '{{Zweite Solarseite einrichten}}');
assert.equal(second.nodes.dots.innerHTML, '<i></i>'.repeat(7) + '<i class="on"></i>');
second.nodes.real.onclick();
assert.equal(second.urls[1], '/preview?s=pvlive&view=2&cfg=2,1,9,1,9');
console.log('Solar preview: forecast, selection, independent routes and pagination OK');

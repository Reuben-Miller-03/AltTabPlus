// node --test extensions/vscode/test
'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { buildState, TabIds, frame, Reader, hostFromManifest, manifestFromRegOutput } = require('../extension.js');

const tab = (label, uri, isActive = false) => ({ label, isActive, input: { uri } });

test('state lists every group\'s tabs without paths', () => {
  const first = { viewColumn: 1, tabs: [tab('a.cpp', 'file:///c:/secret/a.cpp', true), tab('b.h', 'file:///c:/secret/b.h')] };
  const second = { viewColumn: 2, tabs: [tab('a.cpp', 'file:///c:/secret/a.cpp', true)] };
  const state = buildState([first, second], second, 'alttab', true, new TabIds());
  const window = state.windows[0];
  assert.strictEqual(window.name, 'alttab');
  assert.deepStrictEqual(window.tabs.map((t) => [t.index, t.title, t.active]),
    [[0, 'a.cpp', false], [1, 'b.h', false], [2, 'a.cpp', true]]);
  assert.strictEqual(new Set(window.tabs.map((t) => t.id)).size, 3);
  assert.ok(!JSON.stringify(state).includes('secret'));
});

test('ids stay with their tab and are never used again', () => {
  const ids = new TabIds();
  const [a, b] = ids.assign(['a', 'b']);
  assert.deepStrictEqual(ids.assign(['b', 'c', 'c']).slice(0, 1), [b]);
  const again = ids.assign(['a'])[0];
  assert.ok(again !== a && again !== b);
});

test('messages survive being split anywhere', () => {
  const bytes = Buffer.concat([frame({ type: 'activate', tabId: 1 }), frame({ title: 'ü' })]);
  const reader = new Reader();
  const got = [];
  for (const byte of bytes) got.push(...reader.push(Buffer.from([byte])));
  assert.deepStrictEqual(got, [{ type: 'activate', tabId: 1 }, { title: 'ü' }]);
  assert.strictEqual(new Reader().push(Buffer.from([255, 255, 255, 255])), null);
});

test('only the AltTab+ helper is ever started', () => {
  const file = (path) => hostFromManifest(JSON.stringify({ path }));
  assert.strictEqual(file('C:\\Program Files\\AltTabPlus\\AltTabPlus.TabHost.exe'),
    'C:\\Program Files\\AltTabPlus\\AltTabPlus.TabHost.exe');
  assert.strictEqual(file('C:\\Windows\\System32\\cmd.exe'), null);
  assert.strictEqual(hostFromManifest('nonsense'), null);
  assert.strictEqual(manifestFromRegOutput('\r\nHKEY_CURRENT_USER\\Software\\X\r\n    (Default)    REG_SZ    D:\\My apps\\data\\browser\\a.json\r\n\r\n'),
    'D:\\My apps\\data\\browser\\a.json');
  assert.strictEqual(manifestFromRegOutput(undefined), '');
});

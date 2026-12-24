// node --test extensions/browser/test
'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { buildState, parseCommand, missingIcons, iconKey, toBase64 } = require('../background.js');

test('state lists normal windows with tab titles and no addresses', () => {
  const state = buildState([
    {
      id: 1, focused: true, state: 'normal', type: 'normal', left: 10, top: 20, width: 800, height: 600,
      tabs: [
        { id: 5, index: 0, title: 'Docs', url: 'https://example.com/secret', active: true },
        { id: 6, index: 1, title: 'Mail', url: 'https://mail.example.com', active: false },
      ],
    },
  ]);
  assert.strictEqual(state.type, 'state');
  assert.deepStrictEqual(state.windows[0], {
    id: 1, focused: true, minimized: false, left: 10, top: 20, width: 800, height: 600,
    tabs: [
      { id: 5, index: 0, title: 'Docs', active: true },
      { id: 6, index: 1, title: 'Mail', active: false },
    ],
  });
  assert.ok(!JSON.stringify(state).includes('example.com'));
});

test('private and non-normal windows are left out', () => {
  const state = buildState([
    { id: 1, incognito: true, type: 'normal', tabs: [] },
    { id: 2, type: 'popup', tabs: [] },
    { id: 3, type: 'normal', state: 'minimized', tabs: [] },
  ]);
  assert.deepStrictEqual(state.windows.map((w) => w.id), [3]);
  assert.strictEqual(state.windows[0].minimized, true);
});

test('long and missing titles are tidied', () => {
  const state = buildState([{ id: 1, tabs: [{ id: 2, index: 0, title: 'x'.repeat(2000) }, { id: 3, index: 1 }] }]);
  assert.strictEqual(state.windows[0].tabs[0].title.length, 512);
  assert.strictEqual(state.windows[0].tabs[1].title, '');
});

test('commands are checked before use', () => {
  assert.deepStrictEqual(parseCommand({ type: 'activate', tabId: 7, windowId: 1 }), { kind: 'activate', tabId: 7 });
  assert.deepStrictEqual(parseCommand({ type: 'close', tabId: 8 }), { kind: 'close', tabId: 8 });
  assert.strictEqual(parseCommand({ type: 'navigate', tabId: 8 }), null);
  assert.strictEqual(parseCommand({ type: 'close', tabId: 'all' }), null);
  assert.strictEqual(parseCommand(null), null);
});

test('icons and addresses are sent only when AltTab+ asked', () => {
  const windows = [{ id: 1, tabs: [
    { id: 5, index: 0, title: 'Docs', url: 'https://example.com/a', favIconUrl: 'https://example.com/i.ico' },
    { id: 6, index: 1, title: 'Settings', url: 'chrome://settings/', favIconUrl: 'x' },
    { id: 7, index: 2, title: 'Long', url: 'https://example.com/' + 'a'.repeat(3000) },
  ] }];
  const keys = new Map([['https://example.com/i.ico', 'k1']]);
  assert.ok(!JSON.stringify(buildState(windows, {}, keys)).includes('example.com'));
  assert.ok(!JSON.stringify(buildState(windows, {}, keys)).includes('k1'));
  const icons = buildState(windows, { icons: true }, keys);
  assert.strictEqual(icons.windows[0].tabs[0].icon, 'k1');
  assert.ok(!('icon' in icons.windows[0].tabs[1]));
  assert.ok(!JSON.stringify(icons).includes('example.com'));
  const addresses = buildState(windows, { addresses: true }, keys);
  assert.deepStrictEqual(addresses.windows[0].tabs.map((t) => t.url), ['https://example.com/a', undefined, undefined]);
  assert.deepStrictEqual(parseCommand({ type: 'options', icons: true, addresses: 1 }),
    { kind: 'options', icons: true, addresses: false });
});

test('each icon is looked up once, never for private windows', () => {
  const windows = [
    { id: 1, tabs: [{ id: 1, favIconUrl: 'a' }, { id: 2, favIconUrl: 'a' }, { id: 3, favIconUrl: 'b' }, { id: 4 }] },
    { id: 2, incognito: true, tabs: [{ id: 5, favIconUrl: 'c' }] },
  ];
  assert.deepStrictEqual(missingIcons(windows, new Map([['b', null]])).map((t) => t.id), [1]);
});

test('icon names come from the pixels', () => {
  const one = new Uint8Array(4096).fill(7);
  const two = one.slice();
  two[4095] = 8;
  assert.strictEqual(iconKey(one), iconKey(one.slice()));
  assert.notStrictEqual(iconKey(one), iconKey(two));
  assert.match(iconKey(two), /^[0-9a-f]{16}$/);
  assert.strictEqual(Buffer.from(toBase64(two), 'base64').compare(Buffer.from(two)), 0);
});

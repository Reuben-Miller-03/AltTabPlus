// AltTab+ tabs: tells AltTab+ (through its native messaging host, AltTabPlus.TabHost.exe) which
// tabs each normal browser window has, and selects or closes a tab when AltTab+ asks.
// Sends titles, small pictures of site icons, and nothing from private windows. Addresses are sent
// only while AltTab+'s "Workspaces remember browser tabs" setting is on (off by default); it asks
// with an 'options' message. Event-driven: a burst of tab events becomes one message; nothing
// runs while the tabs don't change.
'use strict';

const HOST = 'com.alttabplus.tabs';
const SEND_DELAY_MS = 100;           // coalesce bursts (a window with 50 tabs restoring)
const RETRY_AFTER_FAILURE_MS = 60000; // AltTab+ not installed: don't try on every tab event
const MAX_TITLE = 512;
const MAX_ADDRESS = 2048;
const ICON_SIZE = 32;   // pixels, as raw RGBA: AltTab+ never decodes pictures
const MAX_ICONS = 250;  // looked up before starting again; AltTab+ keeps up to 500
const ICONS_AT_ONCE = 6; // looked up in parallel

// What AltTab+ needs from windows.getAll({populate: true}). `options`: what AltTab+ asked for.
// `iconKeys`: a tab's favIconUrl → the key its picture was sent under. Pure, so Node can test it.
function buildState(windows, options = {}, iconKeys = new Map()) {
  return {
    type: 'state',
    windows: (windows || [])
      .filter((w) => w && !w.incognito && (w.type === undefined || w.type === 'normal'))
      .map((w) => ({
        id: w.id,
        focused: !!w.focused,
        minimized: w.state === 'minimized',
        left: w.left | 0,
        top: w.top | 0,
        width: w.width | 0,
        height: w.height | 0,
        tabs: (w.tabs || []).map((t) => {
          const tab = {
            id: t.id,
            index: t.index,
            title: String(t.title || '').slice(0, MAX_TITLE),
            active: !!t.active,
          };
          const icon = options.icons && t.favIconUrl ? iconKeys.get(t.favIconUrl) : undefined;
          if (icon) tab.icon = icon;
          const address = options.addresses ? String(t.url || '') : '';
          if (/^https?:/.test(address) && address.length <= MAX_ADDRESS) tab.url = address;
          return tab;
        }),
      })),
  };
}

// A command from AltTab+ as the browser call to make, or null if it isn't one. Pure.
function parseCommand(message) {
  if (!message || typeof message !== 'object') return null;
  if (message.type === 'options') {
    return { kind: 'options', icons: message.icons === true, addresses: message.addresses === true };
  }
  const tabId = Number(message.tabId);
  if (!Number.isInteger(tabId) || tabId < 0) return null;
  if (message.type === 'activate') return { kind: 'activate', tabId };
  if (message.type === 'close') return { kind: 'close', tabId };
  return null;
}

// The tabs whose site icon hasn't been looked up yet, one per icon. Pure.
function missingIcons(windows, known) {
  const missing = new Map();
  for (const w of windows || []) {
    if (!w || w.incognito) continue;
    for (const t of w.tabs || []) {
      if (t.favIconUrl && !known.has(t.favIconUrl) && !missing.has(t.favIconUrl)) missing.set(t.favIconUrl, t);
    }
  }
  return [...missing.values()].slice(0, MAX_ICONS);
}

// A short name for a picture, from its pixels (FNV-1a), so it says nothing about the address and
// sites with the same icon share it. Pure.
function iconKey(bytes) {
  let a = 0x811c9dc5;
  let b = 0x01000193;
  for (const byte of bytes) {
    a = Math.imul(a ^ byte, 0x01000193) >>> 0;
    b = Math.imul(b + byte, 0x01000193) >>> 0;
    b ^= b >>> 13;
  }
  return a.toString(16).padStart(8, '0') + (b >>> 0).toString(16).padStart(8, '0');
}

function toBase64(bytes) {
  let text = '';
  for (let i = 0; i < bytes.length; i += 4096) text += String.fromCharCode(...bytes.subarray(i, i + 4096));
  return btoa(text);
}

if (typeof module !== 'undefined') {
  module.exports = { buildState, parseCommand, missingIcons, iconKey, toBase64 };
} else {
  const api = globalThis.browser ?? globalThis.chrome;
  let port = null;
  let timer = null;
  let failedAt = 0;
  let options = { icons: false, addresses: false }; // until AltTab+ says otherwise
  const iconKeys = new Map(); // favIconUrl → key, or null when there's no picture
  const sentIcons = new Set(); // keys sent over this connection
  let loadingIcons = false;

  const connect = () => {
    if (port) return true;
    if (failedAt && Date.now() - failedAt < RETRY_AFTER_FAILURE_MS) return false;
    try {
      port = api.runtime.connectNative(HOST);
    } catch (e) {
      failedAt = Date.now();
      return false;
    }
    const opened = Date.now();
    port.onMessage.addListener(onCommand);
    port.onDisconnect.addListener(() => {
      // Disconnected at once: the host isn't registered (AltTab+ not installed or the setting
      // is off). Later: AltTab+ quit the host; connect again on the next tab event.
      if (Date.now() - opened < 1000) failedAt = Date.now();
      port = null;
      options = { icons: false, addresses: false };
      sentIcons.clear();
    });
    failedAt = 0;
    return true;
  };

  const send = async () => {
    timer = null;
    if (!connect()) return;
    try {
      const windows = await api.windows.getAll({ populate: true, windowTypes: ['normal'] });
      port?.postMessage(buildState(windows, options, sentKeys()));
      if (options.icons) loadIcons(windows);
    } catch (e) {
      // The browser is shutting down or the port closed meanwhile; the next event retries.
    }
  };

  // Only keys AltTab+ has the picture for.
  const sentKeys = () => new Map([...iconKeys].filter(([, key]) => key && sentIcons.has(key)));

  // The browser's own copy of a site's icon: nothing is fetched from the web.
  const iconSource = (tab) => {
    if (tab.favIconUrl.startsWith('data:image/')) return tab.favIconUrl; // Firefox
    if (!/^https?:/.test(tab.url || '') || !api.runtime.getURL('').startsWith('chrome-extension:')) return null;
    return api.runtime.getURL(`/_favicon/?pageUrl=${encodeURIComponent(tab.url)}&size=${ICON_SIZE}`);
  };

  const readIcon = async (tab) => {
    const source = iconSource(tab);
    if (!source) return null;
    try {
      const blob = await (await fetch(source)).blob();
      const picture = await createImageBitmap(blob, {
        resizeWidth: ICON_SIZE, resizeHeight: ICON_SIZE, resizeQuality: 'high',
      });
      const context = new OffscreenCanvas(ICON_SIZE, ICON_SIZE).getContext('2d');
      context.drawImage(picture, 0, 0);
      picture.close();
      const bytes = new Uint8Array(context.getImageData(0, 0, ICON_SIZE, ICON_SIZE).data.buffer);
      return { key: iconKey(bytes), rgba: toBase64(bytes) };
    } catch (e) {
      return null; // an SVG or a broken picture: the tab keeps the browser's icon
    }
  };

  // Looks up the icons not seen yet, sends the new pictures, then the state that names them.
  const loadIcons = async (windows) => {
    if (loadingIcons) return; // the state sent after it finds the rest
    if (iconKeys.size >= MAX_ICONS) {
      // Full: start again when that makes room, or leave it (hundreds of sites open at once).
      if (missingIcons(windows, new Map()).length > MAX_ICONS / 2) return;
      if (!missingIcons(windows, iconKeys).length) return;
      resetIcons();
    }
    const tabs = missingIcons(windows, iconKeys);
    if (!tabs.length) return;
    loadingIcons = true;
    try {
      const pictures = [];
      for (let i = 0; i < tabs.length; i += ICONS_AT_ONCE) {
        const part = tabs.slice(i, i + ICONS_AT_ONCE);
        const read = await Promise.all(part.map(readIcon));
        read.forEach((icon, n) => {
          iconKeys.set(part[n].favIconUrl, icon ? icon.key : null);
          if (icon && !sentIcons.has(icon.key)) {
            sentIcons.add(icon.key);
            pictures.push(icon);
          }
        });
      }
      if (pictures.length) port?.postMessage({ type: 'icons', icons: pictures });
    } finally {
      loadingIcons = false;
      schedule(); // now with the icons
    }
  };

  const resetIcons = () => {
    sentIcons.clear();
    iconKeys.clear();
  };

  const schedule = () => {
    if (!timer) timer = setTimeout(send, SEND_DELAY_MS);
  };

  const onCommand = async (message) => {
    const command = parseCommand(message);
    if (!command) return;
    if (command.kind === 'options') {
      options = command;
      resetIcons(); // a new AltTab+: it has none of the pictures
      schedule();
      return;
    }
    try {
      if (command.kind === 'activate') await api.tabs.update(command.tabId, { active: true });
      else await api.tabs.remove(command.tabId);
    } catch (e) {
      schedule(); // the tab is gone: AltTab+ gets the current list
    }
  };

  // Registered at the top level so an event wakes the background page or service worker.
  api.tabs.onCreated.addListener(schedule);
  api.tabs.onRemoved.addListener(schedule);
  api.tabs.onActivated.addListener(schedule);
  api.tabs.onMoved.addListener(schedule);
  api.tabs.onAttached.addListener(schedule);
  api.tabs.onDetached.addListener(schedule);
  api.tabs.onUpdated.addListener((id, change) => {
    if ('title' in change || 'favIconUrl' in change || (options.addresses && 'url' in change)) schedule();
  });
  api.windows.onCreated.addListener(schedule);
  api.windows.onRemoved.addListener(schedule);
  api.windows.onFocusChanged.addListener(schedule);
  api.windows.onBoundsChanged?.addListener(schedule); // Chromium only; Firefox has no event
  api.runtime.onStartup.addListener(schedule);
  api.runtime.onInstalled.addListener(schedule);
  schedule();
}

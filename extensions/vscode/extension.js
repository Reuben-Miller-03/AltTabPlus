// AltTab+ tabs for VS Code (and the editors made from it): tells AltTab+ which editor tabs this
// window has, and selects or closes one when AltTab+ asks. The same messages as the browser
// extension (extensions/browser/background.js), through the same helper, AltTabPlus.TabHost.exe,
// which this starts. Sends tab names and the open folder's name, never paths or contents.
// Event-driven: nothing runs while the tabs don't change.
'use strict';

const SEND_DELAY_MS = 100;
const RETRY_MS = 60000; // AltTab+ not installed or its setting off: don't try on every tab change
const MAX_TITLE = 512;
const MAX_MESSAGE = 1024 * 1024;

// Tabs have no id of their own: one is given to each (group, kind, name, document) and kept.
class TabIds {
  constructor() {
    this.ids = new Map();
    this.next = 1;
  }
  // The ids for these keys, forgetting the rest. The same key twice gets two ids.
  assign(keys) {
    const used = new Map();
    const result = keys.map((key) => {
      const n = (used.get(key) || 0) + 1;
      used.set(key, n);
      const unique = `${key}\n${n}`;
      if (!this.ids.has(unique)) this.ids.set(unique, this.next++);
      return unique;
    });
    const keep = new Set(result);
    for (const key of [...this.ids.keys()]) if (!keep.has(key)) this.ids.delete(key);
    return result.map((key) => this.ids.get(key));
  }
}

function keyOf(tab, viewColumn) {
  const input = tab.input || {};
  const uri = input.uri || input.modified || input.viewType || '';
  return `${viewColumn}\n${tab.label}\n${uri.toString()}`;
}

// Every tab of the window as { group, index, tab }, left to right.
function listTabs(groups) {
  return groups.flatMap((group) => group.tabs.map((tab, index) => ({ group, index, tab })));
}

// The message for AltTab+. Pure, so Node can test it.
function buildState(groups, activeGroup, workspaceName, focused, ids) {
  const all = listTabs(groups);
  const assigned = ids.assign(all.map(({ group, tab }) => keyOf(tab, group.viewColumn)));
  return {
    type: 'state',
    windows: [{
      id: 1,
      name: String(workspaceName || '').slice(0, MAX_TITLE),
      focused: !!focused,
      tabs: all.map(({ group, tab }, i) => ({
        id: assigned[i],
        index: i,
        title: String(tab.label || '').slice(0, MAX_TITLE),
        active: group === activeGroup && !!tab.isActive,
      })),
    }],
  };
}

// One native message: its length, then its JSON.
function frame(message) {
  const body = Buffer.from(JSON.stringify(message), 'utf8');
  const head = Buffer.alloc(4);
  head.writeUInt32LE(body.length);
  return Buffer.concat([head, body]);
}

// Splits what the helper sends into messages; null when it can't be trusted any more.
class Reader {
  constructor() {
    this.buffer = Buffer.alloc(0);
  }
  push(chunk) {
    this.buffer = Buffer.concat([this.buffer, chunk]);
    const messages = [];
    while (this.buffer.length >= 4) {
      const size = this.buffer.readUInt32LE(0);
      if (size > MAX_MESSAGE) return null;
      if (this.buffer.length < 4 + size) break;
      try {
        messages.push(JSON.parse(this.buffer.subarray(4, 4 + size).toString('utf8')));
      } catch (e) {
        return null;
      }
      this.buffer = this.buffer.subarray(4 + size);
    }
    return messages;
  }
}

// The helper's path from the file AltTab+ writes for browsers. Only that exe is ever started.
function hostFromManifest(text) {
  try {
    const path = JSON.parse(text).path;
    return typeof path === 'string' && /[\\/]AltTabPlus\.TabHost\.exe$/i.test(path) ? path : null;
  } catch (e) {
    return null;
  }
}

// The file's path in what `reg query … /ve` prints ('' if it isn't there).
function manifestFromRegOutput(text) {
  const match = /REG_SZ\s+(.+\.json)\s*$/m.exec(text || '');
  return match ? match[1] : '';
}

function activate(context) {
  const vscode = require('vscode');
  const { spawn, spawnSync } = require('child_process');
  const fs = require('fs');
  const path = require('path');
  const ids = new TabIds();
  let host = null;
  let timer = null;
  let failedAt = 0;
  let last = '';
  let disposed = false;

  // The portable AltTab+ keeps that file beside itself; the browsers' registry key says where.
  const manifestFromRegistry = () => {
    const key = 'HKCU\\Software\\Microsoft\\Edge\\NativeMessagingHosts\\com.alttabplus.tabs';
    const found = spawnSync(path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'reg.exe'),
      ['query', key, '/ve'], { encoding: 'utf8', windowsHide: true, timeout: 2000 });
    return manifestFromRegOutput(found.stdout);
  };

  const hostPath = () => {
    const own = vscode.workspace.getConfiguration('alttabplus').get('hostPath');
    if (own) return hostFromManifest(JSON.stringify({ path: own }));
    const manifest = path.join(process.env.LOCALAPPDATA || '', 'AltTabPlus', 'browser', 'com.alttabplus.tabs.chromium.json');
    try {
      return hostFromManifest(fs.readFileSync(fs.existsSync(manifest) ? manifest : manifestFromRegistry(), 'utf8'));
    } catch (e) {
      return null; // AltTab+ isn't installed, or the setting is off
    }
  };

  const connect = () => {
    if (host) return true;
    if (disposed || (failedAt && Date.now() - failedAt < RETRY_MS)) return false;
    failedAt = Date.now();
    const exe = hostPath();
    if (!exe) return false;
    const child = spawn(exe, ['vscode', '--editor'], { stdio: ['pipe', 'pipe', 'ignore'], windowsHide: true });
    const reader = new Reader();
    const gone = () => {
      if (host === child) host = null;
      last = '';
    };
    child.on('error', gone);
    child.on('exit', gone);
    child.stdin.on('error', gone);
    child.stdout.on('data', (chunk) => {
      const messages = reader.push(chunk);
      if (messages) messages.forEach(onCommand);
      else child.kill();
    });
    host = child;
    return true;
  };

  const send = () => {
    timer = null;
    if (!connect()) return;
    const tabs = vscode.window.tabGroups;
    const name = vscode.workspace.name || '';
    const state = buildState(tabs.all, tabs.activeTabGroup, name, vscode.window.state.focused, ids);
    const text = JSON.stringify(state);
    if (text === last) return;
    last = text;
    host.stdin.write(frame(state));
  };

  const schedule = () => {
    if (!timer) timer = setTimeout(send, SEND_DELAY_MS);
  };

  const find = (tabId) => {
    const all = listTabs(vscode.window.tabGroups.all);
    const assigned = ids.assign(all.map(({ group, tab }) => keyOf(tab, group.viewColumn)));
    return all[assigned.indexOf(tabId)];
  };

  const FOCUS_GROUP = ['First', 'Second', 'Third', 'Fourth', 'Fifth', 'Sixth', 'Seventh', 'Eighth'];

  const onCommand = async (message) => {
    const found = message && Number.isInteger(message.tabId) ? find(message.tabId) : undefined;
    if (!found) return;
    try {
      if (message.type === 'close') {
        await vscode.window.tabGroups.close(found.tab); // asks about unsaved changes itself
      } else if (message.type === 'activate') {
        // By place, so it works for every kind of tab (settings, diffs, web views), not only files.
        const group = FOCUS_GROUP[found.group.viewColumn - 1];
        if (group) await vscode.commands.executeCommand(`workbench.action.focus${group}EditorGroup`);
        await vscode.commands.executeCommand('workbench.action.openEditorAtIndex', found.index);
      }
    } catch (e) {
      last = '';
      schedule(); // the tab is gone: AltTab+ gets the current list
    }
  };

  context.subscriptions.push(
    vscode.window.tabGroups.onDidChangeTabs(schedule),
    vscode.window.tabGroups.onDidChangeTabGroups(schedule),
    vscode.window.onDidChangeWindowState(schedule),
    vscode.workspace.onDidChangeWorkspaceFolders(schedule),
    {
      dispose: () => {
        disposed = true;
        clearTimeout(timer);
        if (host) host.stdin.end(); // the helper quits when its input closes
      },
    });
  schedule();
}

module.exports = { activate, deactivate() {}, buildState, TabIds, frame, Reader, hostFromManifest, manifestFromRegOutput };

// npm run test:tools (node --test)
'use strict';

const test = require('node:test');
const assert = require('node:assert');
const { spawnSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { DEFAULTS, findStreamFile, readStreamSettings, proxyConfig } = require('./stream-settings.cjs');

const SLOT = Object.freeze({
  ui: { port: 4211, walkthroughPort: 4311 },
  server: { port: 18181, bindAddress: '127.0.0.1' },
});

/** A checkout in the temp folder, removed after the test: `root` with its `ui`, and a stream.json when given one. */
function scratch(t, streamJson) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'cf-stream-settings-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  const ui = path.join(root, 'ui');
  fs.mkdirSync(ui);
  if (streamJson !== undefined) {
    fs.writeFileSync(path.join(root, 'stream.json'),
      typeof streamJson === 'string' ? streamJson : JSON.stringify(streamJson));
  }
  return { root, ui };
}

test('no stream.json: your own checkout keeps 4201, 4301 and the server on 18081', (t) => {
  const { ui } = scratch(t);
  assert.strictEqual(findStreamFile(ui), null, 'a stream.json was left above the temp folder');
  assert.deepStrictEqual(readStreamSettings(ui), {
    file: null, uiPort: 4201, walkthroughPort: 4301, serverUrl: 'http://127.0.0.1:18081',
  });
});

test("a slot's stream.json sets the ports and the API server", (t) => {
  const { root, ui } = scratch(t, SLOT);
  assert.deepStrictEqual(readStreamSettings(ui), {
    file: path.join(root, 'stream.json'),
    uiPort: 4211, walkthroughPort: 4311, serverUrl: 'http://127.0.0.1:18181',
  });
});

test('a server listening on every address is still reached through 127.0.0.1', (t) => {
  const { ui } = scratch(t, { ...SLOT, server: { port: 18281, bindAddress: '0.0.0.0' } });
  assert.strictEqual(readStreamSettings(ui).serverUrl, 'http://127.0.0.1:18281');
});

test('a bad port is refused, never replaced by a default', (t) => {
  for (const bad of ['four', '4211', 0, 70000, 42.5, null]) {
    const { ui } = scratch(t, { ...SLOT, ui: { ...SLOT.ui, port: bad } });
    assert.throws(() => readStreamSettings(ui), /ui\.port must be a port number/, String(bad));
    const { ui: ui2 } = scratch(t, { ...SLOT, server: { port: bad } });
    assert.throws(() => readStreamSettings(ui2), /server\.port must be a port number/, String(bad));
  }
});

test('a port left out is refused too: it would mean your own server', (t) => {
  const { ui } = scratch(t, { ui: SLOT.ui });
  assert.throws(() => readStreamSettings(ui), /server\.port must be a port number, not missing/);
  const { ui: ui2 } = scratch(t, { server: SLOT.server, ui: { port: 4211 } });
  assert.throws(() => readStreamSettings(ui2), /ui\.walkthroughPort must be a port number, not missing/);
  const { ui: ui3 } = scratch(t, 'null');
  assert.throws(() => readStreamSettings(ui3), /server\.port must be a port number, not missing/);
});

test('a stream.json that is not JSON is refused', (t) => {
  const { ui } = scratch(t, '{ not json');
  assert.throws(() => readStreamSettings(ui), /isn't valid JSON/);
});

test('a stream.json written by Windows PowerShell with a byte-order mark is read', (t) => {
  const { ui } = scratch(t, '\uFEFF' + JSON.stringify(SLOT));
  assert.strictEqual(readStreamSettings(ui).uiPort, 4211);
});

test('the proxy table sends /api, robots.txt, sitemap.xml and the manifest to the server', () => {
  const table = proxyConfig('http://127.0.0.1:18181');
  assert.deepStrictEqual(
    Object.keys(table), ['/api', '/robots.txt', '/sitemap.xml', '/manifest.webmanifest']);
  for (const entry of Object.values(table)) {
    assert.deepStrictEqual(entry, { target: 'http://127.0.0.1:18181', secure: false, changeOrigin: true });
  }
});

test("src/proxy.conf.cjs is the same table, aimed at this checkout's server", () => {
  assert.deepStrictEqual(require('../src/proxy.conf.cjs'), proxyConfig(readStreamSettings().serverUrl));
});

test('ng serve -c development reads that proxy, and your own ports in angular.json are the defaults', () => {
  const angular = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'angular.json'), 'utf8'));
  const { development, local } = angular.projects['communityfinder-ui'].architect.serve.configurations;
  assert.strictEqual(development.proxyConfig, 'src/proxy.conf.cjs');
  assert.strictEqual(development.port, DEFAULTS.uiPort);
  // npm start: the offline demo, with no server behind it.
  assert.strictEqual(local.port, DEFAULTS.uiPort);
  assert.strictEqual(local.proxyConfig, undefined);
});

/** tools/ and src/proxy.conf.cjs copied into the scratch checkout, then serve:stream run there. */
function serveIn(ui) {
  fs.cpSync(__dirname, path.join(ui, 'tools'), { recursive: true });
  return spawnSync(process.execPath, [path.join(ui, 'tools', 'serve.cjs')], { encoding: 'utf8', timeout: 30_000 });
}

test('serve:stream stops with a message on a stream.json it cannot use, and serves nothing', (t) => {
  for (const [streamJson, message] of [
    ['{ not json', /^serve:stream stopped: stream\.json isn't valid JSON/],
    [{ ...SLOT, server: { port: 'x' } }, /^serve:stream stopped: stream\.json's server\.port must be a port number/],
  ]) {
    const { ui } = scratch(t, streamJson);
    const result = serveIn(ui);
    assert.strictEqual(result.status, 1);
    assert.match(result.stderr, message);
    assert.strictEqual(result.stdout, '');
  }
});

test("serve:stream runs the development configuration on the slot's port, then your own arguments", () => {
  const { serveArguments } = require('./serve.cjs');
  assert.deepStrictEqual(serveArguments({ uiPort: 4211 }, ['--open']),
    ['ng', 'serve', '-c', 'development', '--port', '4211', '--open']);
});

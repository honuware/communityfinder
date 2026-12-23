// The settings an agentic stream's slot gives this UI: the ng serve port, the
// walkthrough (Playwright) port and the API server the dev proxy points at.
//
// A slot's worktree (C:\Users\mason\wt\cf\a) has a stream.json in its root,
// written by workstation_tools. Your own checkout has none, and gets the
// defaults: ng serve 4201, the walkthrough 4301, the server on 127.0.0.1:18081.
// Read by src/proxy.conf.cjs and tools/serve.cjs.
//
// Copied from Knotty Yoga's ui/tools, with one difference: here a stream.json
// must give all three ports. One left out would mean your own checkout's.
//
// Plain CommonJS with no dependencies, so the Angular dev server, Playwright
// and node can all load it. Tests: tools/stream-settings.test.cjs
// (npm run test:tools).
'use strict';

const fs = require('fs');
const path = require('path');

const DEFAULTS = Object.freeze({
  file: null,
  uiPort: 4201,
  walkthroughPort: 4301,
  serverUrl: 'http://127.0.0.1:18081',
});

/** stream.json in `start` or the nearest folder above it, or null. */
function findStreamFile(start) {
  let dir = path.resolve(start);
  for (;;) {
    const candidate = path.join(dir, 'stream.json');
    if (fs.existsSync(candidate)) return candidate;
    const parent = path.dirname(dir);
    if (parent === dir) return null;
    dir = parent;
  }
}

function port(value, name, file) {
  if (!Number.isInteger(value) || value < 1 || value > 65535) {
    const found = value === undefined ? 'missing' : JSON.stringify(value);
    throw new Error(`stream.json's ${name} must be a port number, not ${found}: ${file}`);
  }
  return value;
}

/**
 * The settings, from the stream.json found from `start` (default: this ui
 * folder) upwards, or the defaults when there is none. A stream.json that
 * isn't valid, or whose ports aren't all there and right, throws: a slot must
 * never quietly use your own checkout's server.
 */
function readStreamSettings(start = path.join(__dirname, '..')) {
  const file = findStreamFile(start);
  if (!file) return { ...DEFAULTS };
  let json;
  try {
    json = JSON.parse(fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, ''));
  } catch (error) {
    throw new Error(`stream.json isn't valid JSON: ${file}: ${error.message}`);
  }
  const ui = json?.ui ?? {};
  const server = json?.server ?? {};
  const serverPort = port(server.port, 'server.port', file);
  const host = server.bindAddress && server.bindAddress !== '0.0.0.0' ? server.bindAddress : '127.0.0.1';
  return {
    file,
    uiPort: port(ui.port, 'ui.port', file),
    walkthroughPort: port(ui.walkthroughPort, 'ui.walkthroughPort', file),
    serverUrl: `http://${host}:${serverPort}`,
  };
}

/** The dev server's proxy table, aimed at `serverUrl`. */
function proxyConfig(serverUrl) {
  const entry = { target: serverUrl, secure: false, changeOrigin: true };
  return {
    '/api': { ...entry },
    '/robots.txt': { ...entry },
    '/sitemap.xml': { ...entry },
    '/manifest.webmanifest': { ...entry },
  };
}

module.exports = { DEFAULTS, findStreamFile, readStreamSettings, proxyConfig };

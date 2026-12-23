// `npm run serve:stream`: ng serve against the real server (-c development) on
// the slot's ui port from stream.json, or 4201 with no stream.json. Extra
// arguments pass through (npm run serve:stream -- --open). A stream.json that
// can't be used stops it here, before anything is served.
'use strict';

const { spawn } = require('child_process');
const path = require('path');
const { readStreamSettings } = require('./stream-settings.cjs');

/** ng's arguments for these settings, then the caller's own. */
function serveArguments(settings, extra = []) {
  return ['ng', 'serve', '-c', 'development', '--port', String(settings.uiPort), ...extra];
}

function main() {
  let settings;
  try {
    settings = readStreamSettings();
  } catch (error) {
    console.error(`serve:stream stopped: ${error.message}`);
    process.exit(1);
  }
  console.log(`ng serve on port ${settings.uiPort}, API at ${settings.serverUrl}` +
    (settings.file ? ` (from ${settings.file})` : ' (no stream.json: your own checkout)'));
  const child = spawn('npx', serveArguments(settings, process.argv.slice(2)),
    { cwd: path.join(__dirname, '..'), stdio: 'inherit', shell: true });
  child.on('exit', (code) => process.exit(code ?? 1));
}

if (require.main === module) main();

module.exports = { serveArguments };

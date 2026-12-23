// `node --test`: the page the site serves asks for its web manifest.
//
// The server makes /manifest.webmanifest from the site's own settings (its name,
// its Site Theme and its logo), but a phone only reads it if the page names it.
const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const test = require('node:test');

const html = readFileSync(join(__dirname, '..', 'src', 'index.html'), 'utf8');

test('index.html links the web manifest the server makes', () => {
  assert.match(html, /<link rel="manifest" href="\/manifest\.webmanifest">/);
});

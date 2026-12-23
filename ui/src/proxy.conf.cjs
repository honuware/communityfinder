// The dev server's proxy (ng serve -c development): /api, robots.txt,
// sitemap.xml and the web manifest go to the API server. That's 127.0.0.1:18081
// in your own checkout; in an agentic stream's slot, the server port from its
// stream.json (tools/stream-settings.cjs).
const { readStreamSettings, proxyConfig } = require('../tools/stream-settings.cjs');

module.exports = proxyConfig(readStreamSettings().serverUrl);

// The site's settings for the browser build (index.html loads this file; edit the copy next to it).
// `make web` copies it to dist/web/ only when there is none yet, so a deployed one is kept.
//
// Online play needs a vnet relay (ext/vnet/relay). Leave `relay` empty to use the page's own
// host: wss://<this host>/vnet on https, ws://<this host>/vnet on http (a relay behind the same
// reverse proxy as the page). URL parameters (?relay=, ?relaywt=, ?certhash=) override these.
window.NBA_CONFIG = {
  relay: '',      // the relay's WebSocket URL, e.g. 'wss://relay.example.org/vnet'
  relayWt: '',    // its WebTransport URL when it is not the relay URL with https:// (another port)
  certHash: ''    // development only: the SHA-256 of the relay's -dev-cert certificate
};

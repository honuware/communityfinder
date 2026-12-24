import { Injectable } from '@angular/core';

// The offline stand-in for what the server keeps about 18+ events (EV7). One
// instance for the whole app, so a change at /admin/settings or on My Account
// shows on the mock's public pages too.
@Injectable({ providedIn: 'root' })
export class AdultEventsMockStore {
  // The site's "List 18+ events" switch, off by default as on the server.
  listed = false;
  // The demo member turned them on. Kept when they sign out, as the server does.
  optedIn = false;
  // Whether the visitor is signed in; the offline app wires the real answer.
  isSignedIn: () => boolean = () => true;

  get shownToVisitor(): boolean {
    return this.listed && this.optedIn && this.isSignedIn();
  }
}

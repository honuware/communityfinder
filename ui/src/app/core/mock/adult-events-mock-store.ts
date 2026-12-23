import { Injectable } from '@angular/core';

// The offline stand-in for the site's "List 18+ events" switch (EV7;
// adult_events_listed in config_secrets), off by default as on the server. One
// instance for the whole app, so turning it on at /admin/settings changes the
// mock's public pages too.
@Injectable({ providedIn: 'root' })
export class AdultEventsMockStore {
  listed = false;
}

import { Component, inject } from '@angular/core';
import { toSignal } from '@angular/core/rxjs-interop';
import { RouterLink } from '@angular/router';
import { map } from 'rxjs';
import { AuthService } from '@honuware/ui/auth';

// On an 18+ event's gate (EV7): where a signed-in member can stop being asked.
// Nothing for a signed-out visitor, who has no account to save it on.
@Component({
  selector: 'app-adult-gate-hint',
  imports: [RouterLink],
  template: `
    @if (signedIn()) {
      <p class="adult-gate-hint">
        Turn on 18+ events in
        <a routerLink="/account" fragment="adult-events">My Account</a> to skip this.
      </p>
    }
  `,
})
export class AdultGateHint {
  readonly signedIn = toSignal(inject(AuthService).authData$.pipe(map((data) => data.isAuth)), {
    initialValue: false,
  });
}

import { Component, inject } from '@angular/core';
import { toSignal } from '@angular/core/rxjs-interop';
import { map } from 'rxjs';
import { RegisterComponent } from '@honuware/ui/auth';
import { EventSettingsService } from '../../core/services/event-settings.service';

// /register: @honuware/ui's registration form, and, while the site lists 18+
// events (EV7), a line on where to turn them on. It asks nothing: the choice is
// made on My Account, signed in.
@Component({
  selector: 'app-register-page',
  imports: [RegisterComponent],
  template: `
    <hw-register />
    @if (adultEventsListed()) {
      <p class="register-page__adult">
        18 or older? Once you've signed in, you can turn on 18+ events in My Account.
      </p>
    }
  `,
  styles: `
    .register-page__adult {
      max-width: 420px;
      margin: 16px auto;
      padding: 0 16px;
      text-align: center;
      font-size: 0.9rem;
    }
  `,
})
export class RegisterPage {
  readonly adultEventsListed = toSignal(
    inject(EventSettingsService).settings$.pipe(map((settings) => settings.adult_events_listed)),
    { initialValue: false },
  );
}

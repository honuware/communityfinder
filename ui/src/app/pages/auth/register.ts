import { Component, inject, viewChild } from '@angular/core';
import { toSignal } from '@angular/core/rxjs-interop';
import { map } from 'rxjs';
import { RegisterComponent } from '@honuware/ui/auth';
import { EventSettingsService } from '../../core/services/event-settings.service';

const FIELDS = [
  ['email', 'email'],
  ['first_name', 'first name'],
  ['last_name', 'last name'],
  ['password', 'password'],
  ['password2', 'password again'],
] as const;

// @honuware/ui's register page only turns an unfilled field red. This says in
// words what's missing, once somebody has tried to register. While the site
// lists 18+ events (EV7), it also says where to turn them on. It asks nothing:
// the choice is made on My Account, signed in.
@Component({
  selector: 'app-register',
  imports: [RegisterComponent],
  template: `
    <hw-register (submit)="tried = true" />
    <div class="auth-note auth-problem" role="status" data-test="register-problem">{{ problem }}</div>
    @if (adultEventsListed()) {
      <p class="auth-note register-adult">
        18 or older? Once you've signed in, you can turn on 18+ events in My Account.
      </p>
    }
  `,
  styleUrl: './auth-pages.scss',
})
export class RegisterPage {
  private readonly register = viewChild.required(RegisterComponent);
  readonly adultEventsListed = toSignal(
    inject(EventSettingsService).settings$.pipe(map((settings) => settings.adult_events_listed)),
    { initialValue: false },
  );

  // The form's submit event bubbles up to <hw-register>.
  tried = false;

  get problem(): string {
    if (!this.tried) {
      return '';
    }
    const form = this.register().form;
    const missing = FIELDS.filter(([name]) => form.get(name)?.hasError('required')).map(
      ([, label]) => label,
    );
    return missing.length > 0 ? `To register, fill in your ${missing.join(', ')}.` : '';
  }
}

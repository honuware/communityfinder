import { Component, viewChild } from '@angular/core';
import { RegisterComponent } from '@honuware/ui/auth';

const FIELDS = [
  ['email', 'email'],
  ['first_name', 'first name'],
  ['last_name', 'last name'],
  ['password', 'password'],
  ['password2', 'password again'],
] as const;

// @honuware/ui's register page only turns an unfilled field red. This says in
// words what's missing, once somebody has tried to register.
@Component({
  selector: 'app-register',
  imports: [RegisterComponent],
  template: `
    <hw-register (submit)="tried = true" />
    <div class="auth-note auth-problem" role="status" data-test="register-problem">{{ problem }}</div>
  `,
  styleUrl: './auth-pages.scss',
})
export class RegisterPage {
  private readonly register = viewChild.required(RegisterComponent);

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
    if (missing.length > 0) {
      return `To register, fill in your ${missing.join(', ')}.`;
    }
    return form.get('email')?.hasError('email') ? 'That email address isn’t complete.' : '';
  }
}

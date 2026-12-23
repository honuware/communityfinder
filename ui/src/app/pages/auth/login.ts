import { AfterViewInit, Component, ElementRef, inject } from '@angular/core';
import { LoginComponent } from '@honuware/ui/auth';

// @honuware/ui's login page, with two things it leaves out.
//
// The server says the same for a wrong password and for an account whose
// activation link hasn't been opened, on purpose: anything else would tell a
// stranger who has an account. So the page mentions the email to everyone.
@Component({
  selector: 'app-login',
  imports: [LoginComponent],
  template: `
    <hw-login />
    <p class="auth-note" data-test="activation-note">
      Just registered? Open the activation link in the email we sent you before you log in.
    </p>
  `,
  styleUrl: './auth-pages.scss',
})
export class LoginPage implements AfterViewInit {
  private readonly host = inject<ElementRef<HTMLElement>>(ElementRef);

  // The show-password button sits inside the password's form field, which
  // focuses its input on any click that reaches it. Stopping the click at the
  // button keeps the focus there, where a keyboard user pressed it.
  ngAfterViewInit(): void {
    this.host.nativeElement
      .querySelector('.password-toggle')
      ?.addEventListener('click', (event) => event.stopPropagation());
  }
}

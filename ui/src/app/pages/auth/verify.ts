import { Component, OnInit, inject } from '@angular/core';
import { ActivatedRoute, Router } from '@angular/router';
import { ToastService } from '@honuware/ui/foundation';
import { AUTH_ROUTES, AuthService } from '@honuware/ui/auth';

// Where the activation email's link lands. This is @honuware/ui's VerifyComponent
// with its own words for a link that no longer works: the library's say to try
// again, which can't help, and most often the link was simply opened twice.
@Component({
  selector: 'app-verify',
  template: `<p class="auth-note">Verifying your email...</p>`,
  styleUrl: './auth-pages.scss',
})
export class VerifyPage implements OnInit {
  private readonly route = inject(ActivatedRoute);
  private readonly router = inject(Router);
  private readonly authService = inject(AuthService);
  private readonly toast = inject(ToastService);
  private readonly loginPath = inject(AUTH_ROUTES).loginPath;

  ngOnInit(): void {
    const query = this.route.snapshot.queryParamMap;
    const email = query.get('email') ?? '';
    const secret = query.get('secret') ?? '';
    // Keep the secret out of the address bar and the history, whatever the
    // answer turns out to be.
    window.history.replaceState({}, '', '/verify-success');
    if (!email || !secret) {
      this.toast.error('Verification link is missing required parameters.');
      this.router.navigate([this.loginPath]);
      return;
    }
    this.authService.verify(email, secret).subscribe({
      next: () => {
        this.toast.success('Email verified — please log in.');
        this.router.navigate([this.loginPath]);
      },
      error: (error: { status?: number }) => {
        // The server answers 400 for a wrong, an expired and a used link alike,
        // so this names no one of them. Anything else (too many tries, no
        // connection) says nothing about the link.
        this.toast.error(
          error.status === 400
            ? 'This link has expired or was already used. If you’ve opened it before, your email is verified: just log in.'
            : 'We couldn’t verify your email just now. Please open the link again in a few minutes.',
          10000,
        );
        this.router.navigate([this.loginPath]);
      },
    });
  }
}

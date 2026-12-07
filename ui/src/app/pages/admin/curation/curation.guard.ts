import { inject } from '@angular/core';
import { CanActivateFn, Router } from '@angular/router';
import { AUTH_ROUTES, AuthService } from '@honuware/ui/auth';
import { canCurate, curationKind } from './curation-kinds';

// The curator editors (/admin/edit/:kind…, AD1): a kind the person's
// permissions reach. An unknown kind goes back to the dashboard; a kind out of
// reach goes where a signed-out visitor would, as AdminGuard sends them. The
// server checks the table grant on every read and write; this decides what the
// site offers.
export const CurationGuard: CanActivateFn = (route) => {
  const router = inject(Router);
  const kind = curationKind(route.paramMap.get('kind'));
  if (!kind) {
    return router.parseUrl('/admin');
  }
  if (canCurate(inject(AuthService).authData, kind.audience)) {
    return true;
  }
  return router.parseUrl(inject(AUTH_ROUTES).postLogoutPath);
};

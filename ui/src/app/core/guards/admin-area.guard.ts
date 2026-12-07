import { inject } from '@angular/core';
import { CanActivateFn, Router } from '@angular/router';
import { AUTH_ROUTES, AuthData, AuthService, MANAGE_DATA_PERMISSION } from '@honuware/ui/auth';
import { canManageEvents } from './manage-events.guard';

// The permission the guide's tables need (GD2 OQ3): the guide's ten tables,
// plus venues.
export const MANAGE_GUIDE_PERMISSION = 'manage_guide';

// Whether this person curates the guide: an admin, or anyone holding
// manage_guide.
export function canManageGuide(authData: AuthData): boolean {
  return (
    authData.isAuth &&
    (authData.isAdmin || (authData.permissions ?? []).includes(MANAGE_GUIDE_PERMISSION))
  );
}

// AD1: whether this person may use Manage Data, the raw tables: anyone holding
// manage_data (the Developer role), admins no exception. Read as the others
// are, so a session whose permissions weren't sent holds none; honuware's
// hasManageData assumes the list is there.
export function canManageData(authData: AuthData): boolean {
  return authData.isAuth && (authData.permissions ?? []).includes(MANAGE_DATA_PERMISSION);
}

// CM3 OQ24: whether this person may use the admin area at all: an admin, an
// events curator, a guide curator, or (AD1) a developer, whose Manage Data is
// in there. The server checks the permission on every call; this decides what
// the site offers.
export function canUseAdminArea(authData: AuthData): boolean {
  return canManageEvents(authData) || canManageGuide(authData) || canManageData(authData);
}

// The admin area's door (/admin).
// - Everyone it lets in gets the dashboard and the feedback queue.
// - ManageEventsGuard keeps the Events pages to events curators, and
//   CurationGuard each curator editor to whoever its tables' grants reach.
// - ManageDataGuard (honuware) keeps Manage Data to developers (AD1).
// - AdminGuard keeps Users, Roles and Site settings to admins.
// Anyone else goes where a signed-out visitor would, as AdminGuard sends them.
export const AdminAreaGuard: CanActivateFn = () => {
  const authService = inject(AuthService);
  if (canUseAdminArea(authService.authData)) {
    return true;
  }
  return inject(Router).parseUrl(inject(AUTH_ROUTES).postLogoutPath);
};

import { Component } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter, Route, Router } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { of } from 'rxjs';
import { AuthService } from '@honuware/ui/auth';
import { routes as appRoutes } from '../../app.routes';
import { canManageData, canManageGuide, canUseAdminArea } from './admin-area.guard';

@Component({ template: '' })
class Blank {}

const ADMIN = {
  isAuth: true,
  personId: 1,
  isAdmin: true,
  permissions: ['admin_portal', 'manage_events', 'manage_guide'],
};
const EVENTS_CURATOR = {
  isAuth: true,
  personId: 4,
  isAdmin: false,
  permissions: ['manage_events'],
};
const GUIDE_CURATOR = { isAuth: true, personId: 5, isAdmin: false, permissions: ['manage_guide'] };
const MEMBER = { isAuth: true, personId: 2, isAdmin: false, permissions: [] };
// AD1: Manage Data takes manage_data, which the Developer role holds.
const DEVELOPER = { ...ADMIN, permissions: [...ADMIN.permissions, 'manage_data'] };
const DEVELOPER_ONLY = { isAuth: true, personId: 6, isAdmin: false, permissions: ['manage_data'] };

// The app's own /admin entry, its guards and its lazy children (with their own
// guards), with the pages it lands on swapped for a blank one so nothing loads
// data; where a visit ends up is what's checked.
async function visit(url: string, authData: object): Promise<string> {
  const admin = appRoutes.find((route) => route.path === 'admin')!;
  const children = ((await import('../../pages/admin/admin.routes')).default as Route[]).map(
    (route) => ({ ...route, component: Blank, children: undefined }),
  );
  TestBed.configureTestingModule({
    providers: [
      provideRouter([
        { path: '', component: Blank },
        { path: 'login', component: Blank },
        { path: 'admin', canActivate: admin.canActivate, children },
      ]),
      provideNoopAnimations(),
      { provide: AuthService, useValue: { authData, authData$: of(authData) } },
    ],
  });
  const harness = await RouterTestingHarness.create();
  await harness.navigateByUrl(url);
  return TestBed.inject(Router).url;
}

async function expectVisits(urls: string[], authData: object, landing?: string): Promise<void> {
  for (const url of urls) {
    TestBed.resetTestingModule();
    expect(await visit(url, authData), url).toBe(landing ?? url);
  }
}

describe('AdminAreaGuard (CM3 Phase 2 §12.5, OQ24; AD1)', () => {
  const EVENTS_EDITORS = [
    '/admin/edit/series',
    '/admin/edit/series/11',
    '/admin/edit/series/new',
    '/admin/edit/categories',
    '/admin/edit/scene-tags',
    '/admin/edit/neighborhoods',
    '/admin/edit/event-sources',
  ];
  const GUIDE_EDITORS = [
    '/admin/edit/guide-pages',
    '/admin/edit/venue-profiles/201',
    '/admin/edit/organizations/new',
    '/admin/edit/places',
    '/admin/edit/services',
  ];

  it('lets an events curator into the dashboard, the Events pages and the events editors', async () => {
    await expectVisits(
      [
        '/admin',
        '/admin/events',
        '/admin/events/settings',
        '/admin/edit/venues',
        ...EVENTS_EDITORS,
      ],
      EVENTS_CURATOR,
    );
  });

  it('keeps an events curator out of Manage Data, the guide editors and the admin-only pages', async () => {
    await expectVisits(
      ['/admin/tables', '/admin/users', '/admin/roles', '/admin/settings', ...GUIDE_EDITORS],
      EVENTS_CURATOR,
      '/',
    );
  });

  it('lets a guide curator into the dashboard, venues and the guide editors', async () => {
    await expectVisits(
      ['/admin', '/admin/edit/venues', '/admin/edit/venues/1', ...GUIDE_EDITORS],
      GUIDE_CURATOR,
    );
  });

  it('keeps a guide curator out of Manage Data, the events pages and editors, and the admin-only pages', async () => {
    await expectVisits(
      [
        '/admin/tables',
        '/admin/events',
        '/admin/events/settings',
        '/admin/users',
        '/admin/roles',
        '/admin/settings',
        ...EVENTS_EDITORS,
      ],
      GUIDE_CURATOR,
      '/',
    );
  });

  it('lets someone holding both into every editor, but not Manage Data', async () => {
    const both = { ...EVENTS_CURATOR, permissions: ['manage_events', 'manage_guide'] };
    await expectVisits(['/admin', '/admin/events', ...EVENTS_EDITORS, ...GUIDE_EDITORS], both);
    await expectVisits(['/admin/users', '/admin/tables'], both, '/');
  });

  it('lets an admin in everywhere but Manage Data, which takes the Developer role', async () => {
    await expectVisits(
      [
        '/admin',
        '/admin/users',
        '/admin/roles',
        '/admin/events',
        '/admin/events/settings',
        '/admin/settings',
        '/admin/edit/venues',
        ...EVENTS_EDITORS,
        ...GUIDE_EDITORS,
      ],
      ADMIN,
    );
    await expectVisits(['/admin/tables'], ADMIN, '/');
  });

  it('lets a developer into Manage Data, admin or not', async () => {
    await expectVisits(['/admin/tables'], DEVELOPER);
    await expectVisits(['/admin', '/admin/tables'], DEVELOPER_ONLY);
    await expectVisits(['/admin/events', '/admin/edit/venues'], DEVELOPER_ONLY, '/');
  });

  it('sends an unknown editor back to the dashboard', async () => {
    await expectVisits(['/admin/edit/gallery-photos', '/admin/edit/people/1'], ADMIN, '/admin');
  });

  it('sends a member home, and a signed-out visitor to sign in', async () => {
    await expectVisits(['/admin', '/admin/tables', '/admin/edit/venues'], MEMBER, '/');
    TestBed.resetTestingModule();
    expect(await visit('/admin', { isAuth: false })).toBe('/login?returnUrl=%2Fadmin');
  });

  it('reads an admin, or anyone holding manage_guide, as a guide curator', () => {
    expect(canManageGuide(ADMIN as never)).toBe(true);
    expect(canManageGuide(GUIDE_CURATOR as never)).toBe(true);
    expect(canManageGuide(EVENTS_CURATOR as never)).toBe(false);
    // An admin whose permissions weren't sent still counts.
    expect(canManageGuide({ isAuth: true, isAdmin: true } as never)).toBe(true);
    expect(canManageGuide({ isAuth: false })).toBe(false);
  });

  it('opens the admin area to admins, either kind of curator, and developers', () => {
    expect(canUseAdminArea(ADMIN as never)).toBe(true);
    expect(canUseAdminArea(EVENTS_CURATOR as never)).toBe(true);
    expect(canUseAdminArea(GUIDE_CURATOR as never)).toBe(true);
    expect(canUseAdminArea(DEVELOPER_ONLY as never)).toBe(true);
    expect(canUseAdminArea(MEMBER as never)).toBe(false);
    expect(canUseAdminArea({ isAuth: false })).toBe(false);
  });

  it('reads Manage Data from manage_data alone, a missing permission list holding none', () => {
    expect(canManageData(DEVELOPER as never)).toBe(true);
    expect(canManageData(DEVELOPER_ONLY as never)).toBe(true);
    expect(canManageData(ADMIN as never)).toBe(false);
    expect(canManageData(EVENTS_CURATOR as never)).toBe(false);
    expect(canManageData({ isAuth: true, isAdmin: true } as never)).toBe(false);
    expect(canManageData({ isAuth: false })).toBe(false);
    expect(canUseAdminArea({ isAuth: true, personId: 2, isAdmin: false } as never)).toBe(false);
  });
});

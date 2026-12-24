import { TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { NEVER, Observable, of, throwError } from 'rxjs';
import { AuthService } from '@honuware/ui/auth';
import { FEEDBACK_ACCESS, FeedbackSummary } from '../../core/feedback-access/feedback-access';
import { AdminDashboard } from './admin-dashboard';

const ADMIN = {
  isAuth: true,
  personId: 1,
  isAdmin: true,
  permissions: ['admin_portal', 'manage_events', 'manage_guide'],
};
// AD1: an admin who also holds the Developer role, and so manage_data.
const DEVELOPER = { ...ADMIN, permissions: [...ADMIN.permissions, 'manage_data'] };
// The Curator role (CM3 Phase 2 §12.1): manage_events and nothing else.
const CURATOR = { isAuth: true, personId: 4, isAdmin: false, permissions: ['manage_events'] };
// CM3 OQ24: someone who curates only the guide.
const GUIDE_CURATOR = { isAuth: true, personId: 5, isAdmin: false, permissions: ['manage_guide'] };

function render(
  authData: object = ADMIN,
  summary: Observable<FeedbackSummary> = of({ new_reports: 0, pending_claims: 0 }),
) {
  TestBed.configureTestingModule({
    imports: [AdminDashboard],
    providers: [
      provideRouter([]),
      provideNoopAnimations(),
      { provide: AuthService, useValue: { authData, authData$: of(authData) } },
      { provide: FEEDBACK_ACCESS, useValue: { getSummary: () => summary } },
    ],
  });
  const fixture = TestBed.createComponent(AdminDashboard);
  fixture.detectChanges();
  const element = fixture.nativeElement as HTMLElement;
  return {
    element,
    hrefs: () => Array.from(element.querySelectorAll('a')).map((a) => a.getAttribute('href')),
  };
}

describe('AdminDashboard', () => {
  it('renders the Roles & Permissions tile linking to the bespoke role page', () => {
    const { element, hrefs } = render();
    expect(element.textContent ?? '').toContain('Roles & Permissions');
    expect(hrefs()).toContain('/admin/roles');
  });

  it('renders the Events tile linking to the event editor', () => {
    const { element, hrefs } = render();
    expect(element.textContent ?? '').toContain('Review, add, and edit events');
    expect(hrefs()).toContain('/admin/events');
  });

  it('gives an admin every tile but Manage Data, a developer tool', () => {
    const { hrefs } = render();
    expect(hrefs()).toEqual([
      '/admin/roles',
      '/admin/users',
      '/admin/events',
      '/admin/edit/venues',
      '/admin/edit/series',
      '/admin/edit/categories',
      '/admin/edit/event-sources',
      '/admin/edit/guide-pages',
      '/admin/feedback',
      '/admin/settings',
    ]);
  });

  // AD1: Manage Data takes manage_data (the Developer role), admins included.
  it('gives a developer Manage Data, marked as a developer tool', () => {
    const { element, hrefs } = render(DEVELOPER);
    expect(hrefs().at(-1)).toBe('/admin/tables');
    const tile = element.querySelector('a[href="/admin/tables"]')!;
    expect(tile.textContent ?? '').toContain('Developer tool: the raw tables, with no undo');
  });

  // CM1 §5.7.
  it('counts what waits on the Feedback tile: new reports and pending claims', () => {
    const { element } = render(CURATOR, of({ new_reports: 3, pending_claims: 2 }));
    const tile = element.querySelector('a[href="/admin/feedback"]')!;
    expect(tile.textContent ?? '').toContain('Reports, tips and claims about listings');
    expect(tile.querySelector('.admin-dashboard__count')?.textContent?.trim()).toBe('5 waiting');
  });

  it('shows no count when nothing waits, or the count fails to load', () => {
    const quiet = render(CURATOR);
    expect(quiet.element.querySelector('.admin-dashboard__count')).toBeNull();
    TestBed.resetTestingModule();
    const failed = render(
      CURATOR,
      throwError(() => new Error('down')),
    );
    expect(failed.element.querySelector('a[href="/admin/feedback"]')).not.toBeNull();
    expect(failed.element.querySelector('.admin-dashboard__count')).toBeNull();
  });

  // The count comes in after the tiles, and pushed the ones below it down.
  it("keeps the count's line on the Feedback tile, and no other, while it loads", () => {
    const { element } = render(CURATOR, NEVER);
    const lines = element.querySelectorAll('.admin-dashboard__count-line');
    expect(lines.length).toBe(1);
    expect(lines[0].closest('a')?.getAttribute('href')).toBe('/admin/feedback');
    expect(getComputedStyle(lines[0]).minHeight).toBe('24px');
    expect(element.querySelector('.admin-dashboard__count')).toBeNull();
  });

  // CM3 Phase 2 §12.5; AD1: the curator editors, and no Manage Data.
  it('gives an events curator the events editors and no Manage Data', () => {
    const { element, hrefs } = render(CURATOR);
    expect(hrefs()).toEqual([
      '/admin/events',
      '/admin/edit/venues',
      '/admin/edit/series',
      '/admin/edit/categories',
      '/admin/edit/event-sources',
      '/admin/feedback',
    ]);
    expect(element.textContent ?? '').toContain('Categories, scenes, and neighborhoods');
    expect(element.textContent ?? '').not.toContain('Roles & Permissions');
  });

  // CM3 OQ24; AD1: venues (both curators verify them) and the guide.
  it('gives a guide curator Venues and Guide, and no Manage Data', () => {
    const { element, hrefs } = render(GUIDE_CURATOR);
    expect(hrefs()).toEqual(['/admin/edit/venues', '/admin/edit/guide-pages', '/admin/feedback']);
    expect(element.textContent ?? '').toContain(
      'Pages, venue profiles, organizations, places, and services',
    );
    expect(element.textContent ?? '').not.toContain('Review, add, and edit events');
  });

  it('gives someone curating both every editor, still without Manage Data', () => {
    const { hrefs } = render({ ...CURATOR, permissions: ['manage_events', 'manage_guide'] });
    expect(hrefs()).toEqual([
      '/admin/events',
      '/admin/edit/venues',
      '/admin/edit/series',
      '/admin/edit/categories',
      '/admin/edit/event-sources',
      '/admin/edit/guide-pages',
      '/admin/feedback',
    ]);
  });
});

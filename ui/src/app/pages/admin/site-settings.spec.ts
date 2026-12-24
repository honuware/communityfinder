import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { HonuwareAccessMocks, provideHonuwareAccessMock } from '@honuware/ui/testing';
import { of } from 'rxjs';
import { FEEDBACK_ACCESS } from '../../core/feedback-access/feedback-access';
import { FeedbackMockAccess } from '../../core/feedback-access/feedback-access.mock';
import { provideEventsAdminAccess } from '../../core/events-admin-access/events-admin-access.providers';
import { SiteSettingsPage } from './site-settings';

const MB = 1024 * 1024;

const ADMIN: AuthData = {
  isAuth: true,
  personId: 1,
  firstName: 'Ada',
  lastName: 'Admin',
  email: 'ada@example.com',
  createdAt: '',
  isAdmin: true,
  roles: [],
  permissions: ['admin_portal'],
  mustChangePassword: false,
};

// CM3 Phase 2 §13.3 (OQ21). The card itself is @honuware/ui's, with its own
// specs; this is the page holding it.
describe('SiteSettingsPage', () => {
  function render() {
    let mocks: HonuwareAccessMocks | undefined;
    TestBed.configureTestingModule({
      imports: [SiteSettingsPage],
      providers: [
        provideRouter([]),
        provideNoopAnimations(),
        provideHonuwareAccessMock({}, (captured) => (mocks = captured)),
        // The Feedback card's own specs drive it; here it just needs its seam.
        { provide: AuthService, useValue: { authData: ADMIN, authData$: of(ADMIN) } },
        { provide: FEEDBACK_ACCESS, useClass: FeedbackMockAccess },
        provideEventsAdminAccess(true),
      ],
    });
    const fixture = TestBed.createComponent(SiteSettingsPage);
    fixture.detectChanges();
    return { fixture, element: fixture.nativeElement as HTMLElement, mocks: mocks! };
  }

  it('holds the upload-limit card, showing the limit', () => {
    const { element } = render();
    expect(element.querySelector('h1')?.textContent?.trim()).toBe('Site settings');
    expect(element.querySelector('hw-image-upload-settings')).not.toBeNull();
    expect(element.querySelector<HTMLInputElement>('hw-image-upload-settings input')?.value).toBe(
      '10',
    );
  });

  it('saves a new limit through the card', () => {
    const { fixture, element, mocks } = render();
    const input = element.querySelector<HTMLInputElement>('hw-image-upload-settings input')!;
    input.value = '20';
    input.dispatchEvent(new Event('input'));
    fixture.detectChanges();
    element.querySelector('hw-image-upload-settings form')!.dispatchEvent(new Event('submit'));
    fixture.detectChanges();
    expect(mocks.imageUploadSettings.maxUploadBytes).toBe(20 * MB);
  });

  // CM1 §5.8.
  it('holds the Feedback card beside it', () => {
    const { element } = render();
    const card = element.querySelector('app-feedback-settings-card');
    expect(card?.querySelector('h2')?.textContent?.trim()).toBe('Feedback');
    expect(card?.querySelector<HTMLInputElement>('[data-field="feedback_keep_days"] input')?.value).toBe(
      '365',
    );
  });

  it('holds the 18+ events card', () => {
    const { element } = render();
    expect(element.querySelector('app-adult-event-settings-card')?.textContent).toContain(
      'List 18+ events',
    );
  });

  it('leads back to the admin dashboard', () => {
    const { element } = render();
    expect(element.querySelector('a.admin-back')?.getAttribute('href')).toBe('/admin');
  });
});

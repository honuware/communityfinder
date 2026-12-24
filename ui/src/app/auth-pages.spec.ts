import { Type } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideHttpClient } from '@angular/common/http';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { Router, provideRouter } from '@angular/router';
import { Location } from '@angular/common';
import { RouterTestingHarness } from '@angular/router/testing';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { AUTH_ROUTES, LoginComponent, RegisterComponent } from '@honuware/ui/auth';
import { ToastService } from '@honuware/ui/foundation';
import { MockAuthAccess, provideHonuwareAccessMock } from '@honuware/ui/testing';
import { Observable, of, throwError } from 'rxjs';
import { routes } from './app.routes';
import { APP_AUTH_ROUTES } from './core/auth-routes';
import { provideCommunityAccess } from './core/community-access/community-access.providers';

// @honuware/ui's account pages as this site shows them (PL5 3.3): the
// show-password button reads properly to a screen reader, and Google and
// Microsoft sign-in, which the library now has, aren't offered.
describe('the account pages', () => {
  afterEach(() => vi.restoreAllMocks());

  function render(page: Type<unknown>) {
    TestBed.configureTestingModule({
      imports: [page],
      providers: [
        provideRouter([]),
        provideNoopAnimations(),
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        { provide: AUTH_ROUTES, useValue: APP_AUTH_ROUTES },
        ...provideHonuwareAccessMock(),
      ],
    });
    const fixture = TestBed.createComponent(page);
    fixture.detectChanges();
    return fixture;
  }

  it('says whether the password is showing', () => {
    const fixture = render(LoginComponent);
    const host = fixture.nativeElement as HTMLElement;
    const toggle = host.querySelector<HTMLButtonElement>('button[aria-label="Show password"]');
    expect(toggle?.getAttribute('aria-pressed')).toBe('false');
    expect(host.querySelector('#password')?.getAttribute('type')).toBe('password');

    toggle!.click();
    fixture.detectChanges();
    expect(toggle!.getAttribute('aria-pressed')).toBe('true');
    expect(host.querySelector('#password')?.getAttribute('type')).toBe('text');
  });

  for (const page of [LoginComponent, RegisterComponent]) {
    it(`${page.name} offers no other way to sign in`, () => {
      const host = render(page).nativeElement as HTMLElement;
      expect(host.querySelector('hw-external-sign-in-buttons')).toBeNull();
      expect(host.textContent).not.toContain('Continue with');
    });
  }

  // It used to land on the login page, where signing in fails until the link in
  // the email is opened, and nothing said so.
  it('tells a new member to check their email', async () => {
    TestBed.configureTestingModule({
      providers: [
        provideRouter(routes),
        provideNoopAnimations(),
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        { provide: AUTH_ROUTES, useValue: APP_AUTH_ROUTES },
        ...provideHonuwareAccessMock(),
        provideCommunityAccess(true),
      ],
    });
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl('/register');
    const host = () => harness.fixture.nativeElement as HTMLElement;
    const type = (id: string, value: string) => {
      const input = host().querySelector<HTMLInputElement>(`#${id}`)!;
      input.value = value;
      input.dispatchEvent(new Event('input'));
    };
    type('first_name', 'Robin');
    type('last_name', 'Tester');
    type('email', 'robin@example.com');
    type('password', 'Walk-Through-2026!');
    type('password2', 'Walk-Through-2026!');
    harness.detectChanges();
    host().querySelector<HTMLButtonElement>('form button[type="submit"]')!.click();

    const location = TestBed.inject(Location);
    await vi.waitFor(() => expect(location.path()).toBe('/check-email'));
    harness.detectChanges();
    expect(host().textContent).toMatch(/check your email/i);
    expect(host().textContent).toContain('robin@example.com');
  });

  // The routed pages: @honuware/ui's, with what this site adds around them
  // (PL5 3's break-it findings B2 to B6).
  async function open(url: string, verify?: () => Observable<void>) {
    let mocks!: { auth: MockAuthAccess };
    TestBed.configureTestingModule({
      providers: [
        provideRouter(routes),
        provideNoopAnimations(),
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        { provide: AUTH_ROUTES, useValue: APP_AUTH_ROUTES },
        ...provideHonuwareAccessMock({}, (made) => (mocks = made)),
        provideCommunityAccess(true),
      ],
    });
    if (verify) {
      vi.spyOn(mocks.auth, 'verify').mockImplementation(verify);
    }
    const toastError = vi.spyOn(TestBed.inject(ToastService), 'error');
    // The verify page rewrites the address bar, which every spec file shares.
    const replaceState = vi.spyOn(window.history, 'replaceState').mockImplementation(() => undefined);
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl(url);
    harness.detectChanges();
    return { harness, host: harness.fixture.nativeElement as HTMLElement, toastError, replaceState };
  }

  it('tells someone logging in about the activation email', async () => {
    const { host } = await open('/login');
    expect(host.querySelector('[data-test="activation-note"]')?.textContent).toContain(
      'Open the activation link in the email we sent you before you log in.',
    );
  });

  it('keeps the focus on the show-password button', async () => {
    const { harness, host } = await open('/login');
    const toggle = host.querySelector<HTMLButtonElement>('button[aria-label="Show password"]')!;
    toggle.focus();
    toggle.click(); // what Enter does on a focused button
    harness.detectChanges();
    expect(document.activeElement).toBe(toggle);
    expect(toggle.getAttribute('aria-pressed')).toBe('true');
    expect(host.querySelector('#password')?.getAttribute('type')).toBe('text');
  });

  it('says in words what an empty registration form is missing', async () => {
    const { harness, host } = await open('/register');
    const problem = () =>
      host.querySelector('[role="status"][data-test="register-problem"]')?.textContent;
    const type = (id: string, value: string) => {
      const input = host.querySelector<HTMLInputElement>(`#${id}`)!;
      input.value = value;
      input.dispatchEvent(new Event('input'));
      harness.detectChanges();
    };
    expect(problem()).toBe('');

    host.querySelector<HTMLButtonElement>('form button[type="submit"]')!.click();
    harness.detectChanges();
    expect(problem()).toBe(
      'To register, fill in your email, first name, last name, password, password again.',
    );

    type('first_name', 'Robin');
    type('last_name', 'Tester');
    type('password', 'Walk-Through-2026!');
    type('password2', 'Walk-Through-2026!');
    expect(problem()).toBe('To register, fill in your email.');
    type('email', 'robin@example.com');
    expect(problem()).toBe('');
  });

  it('moves the focus to the heading of Check your email', async () => {
    const { host } = await open('/check-email');
    const heading = host.querySelector('h1');
    expect(heading?.textContent).toBe('Check your email');
    expect(document.activeElement).toBe(heading);
  });

  it('verifies the address in the activation link, and takes the secret off the URL', async () => {
    const verify = vi.fn(() => of(undefined));
    const { toastError, replaceState } = await open('/verify?email=robin%2Bcf@example.com&secret=abc', verify);
    expect(verify).toHaveBeenCalledWith('robin+cf@example.com', 'abc');
    expect(replaceState).toHaveBeenCalledWith({}, '', '/verify-success');
    expect(toastError).not.toHaveBeenCalled();
    await vi.waitFor(() => expect(TestBed.inject(Router).url).toBe('/login'));
  });

  it('says a link opened twice may have done its job already', async () => {
    const { toastError } = await open('/verify?email=robin@example.com&secret=abc', () =>
      throwError(() => ({ status: 400 })),
    );
    expect(toastError.mock.calls[0][0]).toContain('your email is verified: just log in');
    await vi.waitFor(() => expect(TestBed.inject(Router).url).toBe('/login'));
  });

  it("doesn't call the link used when the server couldn't check it", async () => {
    const { toastError } = await open('/verify?email=robin@example.com&secret=abc', () =>
      throwError(() => ({ status: 429 })),
    );
    expect(toastError.mock.calls[0][0]).toContain('open the link again in a few minutes');
  });
});

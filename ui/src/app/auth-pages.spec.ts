import { Type } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideHttpClient } from '@angular/common/http';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { Location } from '@angular/common';
import { RouterTestingHarness } from '@angular/router/testing';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { AUTH_ROUTES, LoginComponent, RegisterComponent } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { routes } from './app.routes';
import { APP_AUTH_ROUTES } from './core/auth-routes';

// @honuware/ui's account pages as this site shows them (PL5 3.3): the
// show-password button reads properly to a screen reader, and Google and
// Microsoft sign-in, which the library now has, aren't offered.
describe('the account pages', () => {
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
});

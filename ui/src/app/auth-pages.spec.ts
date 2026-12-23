import { Type } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideHttpClient } from '@angular/common/http';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { LoginComponent, RegisterComponent } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';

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
});

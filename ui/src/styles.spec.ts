import { Component, Type, ViewEncapsulation } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideHttpClient } from '@angular/common/http';
import { MatButtonModule } from '@angular/material/button';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { AUTH_ROUTES } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { APP_AUTH_ROUTES } from './app/core/auth-routes';
import { provideCommunityAccess } from './app/core/community-access/community-access.providers';
import { LoginPage } from './app/pages/auth/login';
import { RegisterPage } from './app/pages/auth/register';

// The unit tests don't load the site's global styles, so these pages bring them.
@Component({
  selector: 'app-styled-login',
  imports: [LoginPage],
  template: '<app-login />',
  styleUrl: './styles.scss',
  encapsulation: ViewEncapsulation.None,
})
class StyledLogin {}

@Component({
  selector: 'app-styled-register',
  imports: [RegisterPage],
  template: '<app-register />',
  styleUrl: './styles.scss',
  encapsulation: ViewEncapsulation.None,
})
class StyledRegister {}

@Component({
  selector: 'app-styled-plain-button',
  imports: [MatButtonModule],
  template: '<button mat-raised-button type="submit">Plain</button>',
  styleUrl: './styles.scss',
  encapsulation: ViewEncapsulation.None,
})
class StyledPlainButton {}

describe('the site styles', () => {
  function submitButton(page: Type<unknown>): CSSStyleDeclaration {
    TestBed.configureTestingModule({
      imports: [page],
      providers: [
        provideRouter([]),
        provideNoopAnimations(),
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        { provide: AUTH_ROUTES, useValue: APP_AUTH_ROUTES },
        ...provideHonuwareAccessMock(),
        provideCommunityAccess(true),
      ],
    });
    const fixture = TestBed.createComponent(page);
    fixture.detectChanges();
    const button = (fixture.nativeElement as HTMLElement).querySelector('button[type="submit"]');
    return getComputedStyle(button!);
  }

  // Material's raised button is white, and the card it stands on is pale. These
  // are the variables Material's button reads its colors from.
  for (const [name, page] of [
    ['Sign in', StyledLogin],
    ['Register', StyledRegister],
  ] as const) {
    it(`fills the ${name} button with the brand's color`, () => {
      const style = submitButton(page);
      expect(style.getPropertyValue('--mat-button-protected-container-color')).toBe(
        'var(--mat-sys-primary)',
      );
      expect(style.getPropertyValue('--mat-button-protected-label-text-color')).toBe(
        'var(--mat-sys-on-primary)',
      );
      // The tint on hover and focus, and the ripple on a press: plum on plum
      // wouldn't show.
      expect(style.getPropertyValue('--mat-button-protected-state-layer-color')).toBe(
        'var(--mat-sys-on-primary)',
      );
      expect(style.getPropertyValue('--mat-button-protected-ripple-color')).toBe(
        'color-mix(in srgb, var(--mat-sys-on-primary) 12%, transparent)',
      );
    });
  }

  it("leaves a raised button that isn't the main one as Material draws it", () => {
    const style = submitButton(StyledPlainButton);
    expect(style.getPropertyValue('--mat-button-protected-container-color')).toBe('');
  });
});

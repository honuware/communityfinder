import { TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideHttpClient } from '@angular/common/http';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { of } from 'rxjs';
import { atScreenSize, px } from '../../../core/testing/screen-size';
import { Header } from './header';

// The header reads AuthService.authData$ and swaps between Login/Register links
// (logged out) and a user chip + dropdown (logged in). Both paths are covered by
// stubbing AuthService directly so the spec does not depend on the mock's default
// auth state.
describe('Header', () => {
  function configure(authStub: Partial<AuthService>) {
    TestBed.configureTestingModule({
      imports: [Header],
      providers: [
        provideRouter([]),
        provideNoopAnimations(),
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        ...provideHonuwareAccessMock(),
        { provide: AuthService, useValue: authStub },
      ],
    });
  }

  it('shows Login/Register when logged out', () => {
    configure({ authData$: of({ isAuth: false }) } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(fixture.componentInstance).toBeTruthy();
    expect(text).toContain('Login');
    expect(text).toContain('Register');
  });

  it('names the home link even where the site name is hidden', () => {
    configure({ authData$: of({ isAuth: false }) } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    const brand = (fixture.nativeElement as HTMLElement).querySelector('.app-header__brand')!;
    const siteName = brand.querySelector('.app-header__site-name')!.textContent!.trim();
    expect(brand.getAttribute('aria-label')).toBe(siteName);
  });

  // DR24: a finger needs 44px, on a phone held either way.
  for (const [width, height] of [
    [320, 568],
    [390, 844],
    [844, 390],
  ]) {
    it(`gives the logo and every link 44px to tap at ${width}x${height}`, () => {
      configure({ authData$: of({ isAuth: false }) } as unknown as AuthService);
      const fixture = TestBed.createComponent(Header);
      fixture.detectChanges();
      atScreenSize(width, height);
      const links = Array.from((fixture.nativeElement as HTMLElement).querySelectorAll('a'));
      expect(links.length).toBe(5);
      for (const link of links) {
        expect(px(link, 'min-height')).toBeGreaterThanOrEqual(44);
      }
      expect(px(links[0], 'min-width')).toBeGreaterThanOrEqual(44);
    });
  }

  it('links to the events and guide pages whether or not anyone is signed in', () => {
    configure({ authData$: of({ isAuth: false }) } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    const nav = Array.from(
      (fixture.nativeElement as HTMLElement).querySelectorAll('.app-header__nav'),
    ).map((link) => [link.textContent?.trim(), link.getAttribute('href')]);
    expect(nav).toEqual([
      ['Events', '/events'],
      ['Guide', '/guide'],
    ]);
  });

  const user = {
    isAuth: true,
    personId: 7,
    firstName: 'Ada',
    lastName: 'Lovelace',
    email: 'ada@example.com',
    createdAt: '2026-01-01',
    isAdmin: false,
    roles: [],
    permissions: [],
    mustChangePassword: false,
  };

  it('lists "My submissions" in the account menu', () => {
    configure({ authData$: of(user) } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    (fixture.nativeElement as HTMLElement)
      .querySelector<HTMLButtonElement>('.app-header__chip')!
      .click();
    fixture.detectChanges();
    // The menu opens in the CDK overlay, outside the component.
    const items = Array.from(document.querySelectorAll('.mat-mdc-menu-item')).map((item) => [
      item.textContent?.trim(),
      item.getAttribute('href'),
    ]);
    expect(items).toEqual([
      ['My account', '/account'],
      ['My submissions', '/account/submissions'],
      ['Your contributions', '/account/contributions'],
      ['Logout', null],
    ]);
  });

  // CM3 Phase 2 §12.5: a curator who isn't an admin gets the admin dashboard
  // too. AD1: not Manage Data, a developer's tool.
  it('offers the admin dashboard to a curator, but not Manage Data', () => {
    configure({
      authData$: of({ ...user, permissions: ['manage_events'] }),
    } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    (fixture.nativeElement as HTMLElement)
      .querySelector<HTMLButtonElement>('.app-header__chip')!
      .click();
    fixture.detectChanges();
    const hrefs = Array.from(document.querySelectorAll('.mat-mdc-menu-item')).map((item) =>
      item.getAttribute('href'),
    );
    expect(hrefs).toEqual([
      '/account',
      '/account/submissions',
      '/account/contributions',
      '/admin',
      null,
    ]);
  });

  // CM3 OQ24: so does someone who curates only the guide.
  it('offers the admin dashboard to a guide curator, but not Manage Data', () => {
    configure({
      authData$: of({ ...user, permissions: ['manage_guide'] }),
    } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    (fixture.nativeElement as HTMLElement)
      .querySelector<HTMLButtonElement>('.app-header__chip')!
      .click();
    fixture.detectChanges();
    const hrefs = Array.from(document.querySelectorAll('.mat-mdc-menu-item')).map((item) =>
      item.getAttribute('href'),
    );
    expect(hrefs).toEqual([
      '/account',
      '/account/submissions',
      '/account/contributions',
      '/admin',
      null,
    ]);
  });

  // AD1: Manage Data is for manage_data holders (the Developer role) only.
  it('offers Manage Data to a developer', () => {
    configure({
      authData$: of({ ...user, isAdmin: true, permissions: ['admin_portal', 'manage_data'] }),
    } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    (fixture.nativeElement as HTMLElement)
      .querySelector<HTMLButtonElement>('.app-header__chip')!
      .click();
    fixture.detectChanges();
    const items = Array.from(document.querySelectorAll('.mat-mdc-menu-item')).map((item) => [
      item.textContent?.trim(),
      item.getAttribute('href'),
    ]);
    expect(items).toContainEqual(['Admin Dashboard', '/admin']);
    expect(items).toContainEqual(['Manage Data', '/admin/tables']);
  });

  it('keeps Manage Data from an admin who is not a developer', () => {
    configure({
      authData$: of({ ...user, isAdmin: true, permissions: ['admin_portal'] }),
    } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    (fixture.nativeElement as HTMLElement)
      .querySelector<HTMLButtonElement>('.app-header__chip')!
      .click();
    fixture.detectChanges();
    const hrefs = Array.from(document.querySelectorAll('.mat-mdc-menu-item')).map((item) =>
      item.getAttribute('href'),
    );
    expect(hrefs).toContain('/admin');
    expect(hrefs).not.toContain('/admin/tables');
  });

  // The arrow follows the name, and the photo sits on the name's line: without
  // iconPositionEnd a Material button puts its icon first.
  it('puts the menu arrow after the photo and name', () => {
    configure({ authData$: of(user) } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    const chip = (fixture.nativeElement as HTMLElement).querySelector('.app-header__chip')!;
    const order = Array.from(chip.querySelectorAll('.app-header__who, mat-icon')).map((el) =>
      el.tagName.toLowerCase(),
    );
    expect(order).toEqual(['span', 'mat-icon']);
    expect(chip.querySelector('.app-header__who .app-header__avatar')).not.toBeNull();
    expect(chip.querySelector('.app-header__who .app-header__name')).not.toBeNull();
  });

  it('shows only the first name when logged in', () => {
    configure({ authData$: of(user) } as unknown as AuthService);
    const fixture = TestBed.createComponent(Header);
    fixture.detectChanges();
    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(text).toContain('Ada');
    // Only the first name is shown in the chip — the last name feels too formal.
    expect(text).not.toContain('Lovelace');
    expect(text).not.toContain('Login');
  });
});

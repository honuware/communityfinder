import { Component, signal } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideRouter, Router } from '@angular/router';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideHttpClient } from '@angular/common/http';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { AuthService } from '@honuware/ui/auth';
import { BehaviorSubject } from 'rxjs';
import { App } from './app';

// The shell renders the header (community name + auth chip) + footer + router-outlet.
// The header now injects AuthService + PhotoUrlBuilder, so the mock access stack is
// wired in; SiteConfigService is providedIn root and falls back to its default when
// no community access is loaded, so the header shows the default community name.
describe('App', () => {
  beforeEach(async () => {
    await TestBed.configureTestingModule({
      imports: [App],
      providers: [
        provideRouter([]),
        provideNoopAnimations(),
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        ...provideHonuwareAccessMock(),
      ],
    }).compileComponents();
  });

  it('creates the app', () => {
    const fixture = TestBed.createComponent(App);
    expect(fixture.componentInstance).toBeTruthy();
  });

  it('renders the community name in the shell', () => {
    const fixture = TestBed.createComponent(App);
    fixture.detectChanges();
    const text = fixture.nativeElement.textContent as string;
    expect(text).toContain('CommunityFinder');
  });

  // Shown over an empty or half-loaded page, the footer jumped down the screen
  // when the content came in.
  it('keeps the footer back until a page has opened and has its content', async () => {
    const loading = signal(true);
    @Component({ template: `@if (loading()) { <p class="page-loading"></p> } @else { in }` })
    class Page {
      readonly loading = loading;
    }
    const router = TestBed.inject(Router);
    router.resetConfig([{ path: '**', component: Page }]);
    const fixture = TestBed.createComponent(App);
    document.body.appendChild(fixture.nativeElement);
    fixture.detectChanges();
    const footer = () => fixture.nativeElement.querySelector('app-footer') as HTMLElement | null;
    expect(footer()).toBeNull();

    await router.navigateByUrl('/guide');
    fixture.detectChanges();
    expect(getComputedStyle(footer()!).display).toBe('none');

    loading.set(false);
    fixture.detectChanges();
    expect(getComputedStyle(footer()!).display).not.toBe('none');
  });

  // EV7: nothing a member was shown is left on the page after they sign out.
  it('builds an events page again when the member signs out, but not a form', async () => {
    let built = 0;
    @Component({ template: 'page' })
    class Page {
      constructor() {
        built++;
      }
    }
    const authData$ = new BehaviorSubject({ isAuth: true });
    TestBed.resetTestingModule();
    TestBed.configureTestingModule({
      imports: [App],
      providers: [
        provideRouter([{ path: '**', component: Page }]),
        provideNoopAnimations(),
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        ...provideHonuwareAccessMock(),
        {
          provide: AuthService,
          useValue: {
            authData$,
            get authData() {
              return authData$.value;
            },
          },
        },
      ],
    });
    const fixture = TestBed.createComponent(App);
    const router = TestBed.inject(Router);
    const signOutAt = async (url: string) => {
      authData$.next({ isAuth: true });
      await router.navigateByUrl(url);
      fixture.detectChanges();
      built = 0;
      authData$.next({ isAuth: false });
      fixture.detectChanges();
      expect(fixture.nativeElement.querySelectorAll('router-outlet').length).toBe(1);
      expect(fixture.nativeElement.textContent).toContain('page');
      return built;
    };
    expect(await signOutAt('/events?category=bar')).toBe(1);
    expect(await signOutAt('/guide/venues')).toBe(1);
    expect(await signOutAt('/')).toBe(1);
    expect(await signOutAt('/events/submit')).toBe(0);
    expect(await signOutAt('/account')).toBe(0);

    // Signing in leaves the page as it is.
    await router.navigateByUrl('/events');
    fixture.detectChanges();
    built = 0;
    authData$.next({ isAuth: true });
    fixture.detectChanges();
    expect(built).toBe(0);
  });
});

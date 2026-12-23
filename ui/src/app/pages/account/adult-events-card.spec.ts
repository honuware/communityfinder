import { HttpErrorResponse } from '@angular/common/http';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { ActivatedRoute, provideRouter } from '@angular/router';
import { AuthService } from '@honuware/ui/auth';
import { Subject, throwError } from 'rxjs';
import { vi } from 'vitest';
import { COMMUNITY_ACCESS } from '../../core/community-access/community-access';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { AdultEventsMockStore } from '../../core/mock/adult-events-mock-store';
import { EventPreferences } from '../../core/types/events.types';
import { AdultEventsCard } from './adult-events-card';

const clearSignIn = vi.fn();
const AUTH = { provide: AuthService, useValue: { clearSignIn } };

function render(listed: boolean, optedIn: boolean) {
  TestBed.configureTestingModule({
    imports: [AdultEventsCard],
    providers: [provideNoopAnimations(), provideRouter([]), provideCommunityAccess(true), AUTH],
  });
  const store = TestBed.inject(AdultEventsMockStore);
  store.listed = listed;
  store.optedIn = optedIn;
  const fixture = TestBed.createComponent(AdultEventsCard);
  fixture.detectChanges();
  const element = fixture.nativeElement as HTMLElement;
  const box = () => element.querySelector<HTMLInputElement>('input[type="checkbox"]');
  return {
    element,
    store,
    box,
    access: TestBed.inject(COMMUNITY_ACCESS),
    detect: () => fixture.detectChanges(),
    tick: () => {
      box()!.click();
      fixture.detectChanges();
    },
    status: () => element.querySelector('[role="status"]')?.textContent?.trim(),
  };
}

describe('AdultEventsCard', () => {
  afterEach(() => vi.restoreAllMocks());

  it('is shown only while the site lists them, or to someone who has them on', () => {
    expect(render(false, false).box()).toBeNull();
    TestBed.resetTestingModule();
    expect(render(true, false).box()?.checked).toBe(false);
    TestBed.resetTestingModule();
    expect(render(false, true).box()?.checked).toBe(true);
  });

  it('says what is kept, and saves each change by itself', () => {
    const card = render(true, false);
    expect(card.element.textContent).toContain("I'm 18 or older and want to see 18+ events");
    expect(card.element.textContent).toContain("Turn it off and it's deleted.");
    card.tick();
    expect(card.store.optedIn).toBe(true);
    expect(card.status()).toBe('Saved');
    card.tick();
    expect(card.store.optedIn).toBe(false);
    expect(card.status()).toBe('Saved');
  });

  it("goes back to what's stored when it didn't save, and passes on why when refused", () => {
    const card = render(true, false);
    const save = vi
      .spyOn(card.access, 'saveShowAdultEvents')
      .mockReturnValue(throwError(() => new HttpErrorResponse({ status: 500 })));
    card.tick();
    expect(card.status()).toBe("That didn't save. Please try again.");
    expect(card.box()!.checked).toBe(false);
    save.mockRestore();
    card.store.listed = false;
    card.tick();
    expect(card.status()).toBe("18+ events aren't listed here right now.");
    expect(card.box()!.checked).toBe(false);
  });

  // Break-it B5: signed out in another tab. The CSRF check answers 403 first.
  it("says you're signed out, with a way back in, when that's why it didn't save", () => {
    for (const status of [403, 401]) {
      TestBed.resetTestingModule();
      clearSignIn.mockClear();
      const card = render(true, false);
      const save = vi
        .spyOn(card.access, 'saveShowAdultEvents')
        .mockReturnValue(throwError(() => new HttpErrorResponse({ status })));
      card.tick();
      expect(card.status()).toContain("You're signed out, so that didn't save.");
      expect(card.status()).not.toContain('try again');
      const link = card.element.querySelector('[role="status"] a');
      expect(link?.textContent).toBe('Sign in');
      expect(link?.getAttribute('href')).toBe('/login?returnUrl=%2Faccount');
      expect(card.box()!.checked).toBe(false);
      // Otherwise Log In would send them home as already signed in.
      expect(clearSignIn).toHaveBeenCalledOnce();

      // Any other failure still leaves them signed in.
      save.mockReturnValue(throwError(() => new HttpErrorResponse({ status: 500 })));
      card.tick();
      expect(card.status()).toBe("That didn't save. Please try again.");
      expect(clearSignIn).toHaveBeenCalledOnce();
    }
  });

  it('is not shown when the choice cannot be read', () => {
    const failing = vi.fn(() => throwError(() => new HttpErrorResponse({ status: 500 })));
    TestBed.configureTestingModule({
      imports: [AdultEventsCard],
      providers: [
        provideNoopAnimations(),
        provideRouter([]),
        AUTH,
        { provide: COMMUNITY_ACCESS, useValue: { getEventPreferences: failing } },
      ],
    });
    const fixture = TestBed.createComponent(AdultEventsCard);
    fixture.detectChanges();
    expect(fixture.nativeElement.textContent.trim()).toBe('');
  });

  it('scrolls to itself only when "Show them" linked to it', () => {
    for (const fragment of ['adult-events', null]) {
      TestBed.resetTestingModule();
      TestBed.configureTestingModule({
        imports: [AdultEventsCard],
        providers: [
          provideNoopAnimations(),
          provideCommunityAccess(true),
          AUTH,
          { provide: ActivatedRoute, useValue: { snapshot: { fragment } } },
        ],
      });
      TestBed.inject(AdultEventsMockStore).listed = true;
      // The test DOM has no scrollIntoView, so give it one.
      const scrolled: Element[] = [];
      const original = Element.prototype.scrollIntoView;
      Element.prototype.scrollIntoView = function (this: Element) {
        scrolled.push(this);
      };
      try {
        const fixture = TestBed.createComponent(AdultEventsCard);
        fixture.detectChanges();
        TestBed.tick();
      } finally {
        Element.prototype.scrollIntoView = original;
      }
      expect(scrolled.map((element) => element.id)).toEqual(fragment ? ['adult-events'] : []);
    }
  });

  // Break-it B4: a disabled control can't hold the focus, so a keyboard user
  // was sent to the footer.
  it('keeps the focus on the box while it saves, and after', () => {
    const card = render(true, false);
    document.body.appendChild(card.element);
    try {
      const reply = new Subject<EventPreferences>();
      vi.spyOn(card.access, 'saveShowAdultEvents').mockReturnValue(reply);
      card.box()!.focus();
      card.tick();
      // The browser takes the focus off a disabled box; the test DOM may not.
      expect(card.box()!.disabled).toBe(false);
      expect(document.activeElement).toBe(card.box());
      reply.next({ show_adult_events: true, available: true });
      reply.complete();
      card.detect();
      expect(card.status()).toBe('Saved');
      expect(document.activeElement).toBe(card.box());
    } finally {
      card.element.remove();
    }
  });

  it('waits while a choice is saving, and clears what the last one said', () => {
    const card = render(true, false);
    const save = vi
      .spyOn(card.access, 'saveShowAdultEvents')
      .mockReturnValue(throwError(() => new HttpErrorResponse({ status: 409 })));
    card.tick();
    // A refusal that doesn't say why.
    expect(card.status()).toBe("That didn't save. Please try again.");
    const reply = new Subject<EventPreferences>();
    save.mockReturnValue(reply);
    card.tick();
    expect(card.box()!.getAttribute('aria-disabled')).toBe('true');
    // A second tick meanwhile does nothing.
    const sent = save.mock.calls.length;
    card.tick();
    expect(save.mock.calls.length).toBe(sent);
    expect(card.box()!.checked).toBe(true);
    expect(card.status()).toBe('');
    reply.next({ show_adult_events: true, available: true });
    reply.complete();
    card.detect();
    expect(card.box()!.getAttribute('aria-disabled')).toBeNull();
    expect(card.status()).toBe('Saved');
    save.mockReturnValue(new Subject<EventPreferences>());
    card.tick();
    expect(card.status()).toBe('');
  });
});

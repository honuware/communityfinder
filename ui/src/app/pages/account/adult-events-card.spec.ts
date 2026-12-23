import { HttpErrorResponse } from '@angular/common/http';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { ActivatedRoute, provideRouter } from '@angular/router';
import { throwError } from 'rxjs';
import { vi } from 'vitest';
import { COMMUNITY_ACCESS } from '../../core/community-access/community-access';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { AdultEventsMockStore } from '../../core/mock/adult-events-mock-store';
import { AdultEventsCard } from './adult-events-card';

function render(listed: boolean, optedIn: boolean) {
  TestBed.configureTestingModule({
    imports: [AdultEventsCard],
    providers: [provideNoopAnimations(), provideRouter([]), provideCommunityAccess(true)],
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

  it('is not shown when the choice cannot be read', () => {
    const failing = vi.fn(() => throwError(() => new HttpErrorResponse({ status: 500 })));
    TestBed.configureTestingModule({
      imports: [AdultEventsCard],
      providers: [
        provideNoopAnimations(),
        provideRouter([]),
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
});

import { DOCUMENT } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { of } from 'rxjs';
import { vi } from 'vitest';
import { GuideMockAccess } from '../../core/guide-access/guide-access.mock';
import { AuthService } from '@honuware/ui/auth';
import { RouterTestingHarness } from '@angular/router/testing';
import { normalizeGuideEvent } from '../../core/types/guide.types';
import { configureGuide, link, openGuide, text, texts, useGuideTestClock } from './guide-testing';

describe('VenueProfilePage', () => {
  useGuideTestClock();

  it('shows an open venue in full', async () => {
    const { element } = await openGuide('/guide/venues/the-lantern-room');
    expect(text(element.querySelector('h1'))).toBe('The Lantern Room');
    expect(text(element.querySelector('.guide-page__lead'))).toBe('Capitol Hill');
    expect(element.querySelector('.guide-page__banner')).toBeNull();
    expect(text(element.querySelector('.venue-profile__crowd'))).toBe(
      'Bears and their friends after work; louder and younger after 10.',
    );
    expect(texts(element, '.guide-page__facts dt')).toEqual(['Address', 'Website', 'Price']);
    expect(texts(element, '.guide-page__facts dd')).toContain('1400 E Pine St, Seattle, WA 98122');
    const website = link(element, 'The Lantern Room open_in_new');
    expect(website?.getAttribute('href')).toBe('https://example.org/lantern-room');
    expect(website?.getAttribute('target')).toBe('_blank');
    expect(texts(element, '.scene-chips__chip')).toEqual(['Bears']);
    expect(texts(element, '.link-out-card__label')).toEqual(['The Lantern Room on Instagram']);
    // Within the next six weeks, at this venue, in order.
    expect(texts(element, '.guide-upcoming__name')).toEqual([
      'Karaoke Night',
      'Bear Happy Hour',
      'Bear Happy Hour',
    ]);
    // The older of its two checks: the profile, 35 days ago.
    expect(text(element.querySelector('.freshness-footer'))).toBe('Verified September 2026');
    // CM1: reports and claims name the venue by its venues id.
    expect(element.querySelector('app-report-listing')?.getAttribute('data-target')).toBe('venue:1');
    expect(element.querySelector('app-claim-listing')?.getAttribute('data-target')).toBe('venue:1');
    expect(TestBed.inject(DOCUMENT).title).toBe('The Lantern Room · CommunityFinder');
  });

  it("shows the venue's photo", async () => {
    const { element } = await openGuide('/guide/venues/driftwood-hall');
    expect(element.querySelector('.guide-page__photo')?.getAttribute('src')).toMatch(
      /\/api\/get_scaled_photo\/venues\/2\/1200\/675$/,
    );
  });

  it('asks for no photo when the venue has none', async () => {
    const { element } = await openGuide('/guide/venues/the-lantern-room');
    expect(text(element.querySelector('h1'))).toBe('The Lantern Room');
    expect(element.querySelector('.guide-page__photo')).toBeNull();
    expect(element.innerHTML).not.toContain('get_scaled_photo/venues');
  });

  it('keeps a closed venue up as its graveyard entry, with the closure note', async () => {
    const { element } = await openGuide('/guide/venues/the-wren');
    expect(text(element.querySelector('h1'))).toBe('The Wren');
    expect(text(element.querySelector('.venue-profile__closed'))).toBe(
      'Closed — Closed after twelve years when the building was sold.',
    );
    expect(element.querySelector('app-guide-upcoming-events')).toBeNull();
    expect(text(element.querySelector('.freshness-footer'))).toBe('Closed Verified April 2026');
  });

  it('asks before showing an 18+ venue', async () => {
    const { element, harness } = await openGuide('/guide/venues/iron-and-oak');
    expect(text(element.querySelector('h1'))).toBe('18+ section');
    expect(element.textContent).not.toContain('dress code');
    element.querySelector<HTMLButtonElement>('.adult-gate__accept')!.click();
    harness.detectChanges();
    expect(text(element.querySelector('h1'))).toBe('Iron & Oak');
    expect(text(element.querySelector('.venue-profile__crowd'))).toContain('dress code');
  });

  it('is a "not found" page for an unknown venue', async () => {
    const { element } = await openGuide('/guide/venues/nope');
    expect(text(element.querySelector('h1'))).toBe('Venue not found');
  });
});

describe('/guide/venues/by-id/:venueId', () => {
  useGuideTestClock();

  it("redirects an event's venue id to the venue's page", async () => {
    const { element, router } = await openGuide('/guide/venues/by-id/1');
    expect(router.url).toBe('/guide/venues/the-lantern-room');
    expect(text(element.querySelector('h1'))).toBe('The Lantern Room');
  });

  it('finds a venue that has since closed, so an old event still lands on its page', async () => {
    const { router } = await openGuide('/guide/venues/by-id/5');
    expect(router.url).toBe('/guide/venues/the-wren');
  });

  it("says so when the venue isn't in the guide", async () => {
    const { element, router } = await openGuide('/guide/venues/by-id/99');
    expect(router.url).toBe('/guide/venues/by-id/99');
    expect(text(element.querySelector('h1'))).toBe('Venue not found');
    expect(TestBed.inject(DOCUMENT).title).toBe('Venue not found · CommunityFinder');
  });

  // EV7: a strip whose events are all 18+ says so, not "Nothing".
  it('says 18+ events are hidden in place of an empty calendar', async () => {
    vi.spyOn(GuideMockAccess.prototype, 'getVenueEvents').mockReturnValue(
      of({ items: [], adult_hidden: true }),
    );
    configureGuide([{ provide: AuthService, useValue: { authData$: of({ isAuth: false }) } }]);
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl('/guide/venues/the-lantern-room');
    const element = harness.routeNativeElement as HTMLElement;
    const strip = element.querySelector('.guide-upcoming')!;
    expect(strip.textContent).toContain('18+ events are hidden.');
    expect(strip.textContent).not.toContain('Nothing on the calendar here');
  });

  it('marks an 18+ event in the strip', async () => {
    const event = (id: number, adult: boolean) =>
      normalizeGuideEvent({ id, title: `Event ${id}`, starts_at_us: 1_786_600_000_000_000, adult });
    vi.spyOn(GuideMockAccess.prototype, 'getVenueEvents').mockReturnValue(
      of({ items: [event(1, true), event(2, false)], adult_hidden: false }),
    );
    const { element } = await openGuide('/guide/venues/the-lantern-room');
    const items = element.querySelectorAll('.guide-upcoming__item');
    expect(items.length).toBe(2);
    expect(items[0].querySelector('.adult-badge')?.textContent).toBe('18+');
    expect(items[1].querySelector('.adult-badge')).toBeNull();
    expect(element.querySelector('.guide-upcoming')?.textContent).not.toContain('are hidden');
  });
  it('says so under the events it does show, too', async () => {
    vi.spyOn(GuideMockAccess.prototype, 'getVenueEvents').mockReturnValue(
      of({
        items: [normalizeGuideEvent({ id: 1, title: 'Quiz', starts_at_us: 1_786_600_000_000_000 })],
        adult_hidden: true,
      }),
    );
    configureGuide([{ provide: AuthService, useValue: { authData$: of({ isAuth: false }) } }]);
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl('/guide/venues/the-lantern-room');
    const strip = (harness.routeNativeElement as HTMLElement).querySelector('.guide-upcoming')!;
    expect(strip.querySelectorAll('.guide-upcoming__item').length).toBe(1);
    expect(strip.textContent).toContain('18+ events are hidden.');
  });
});

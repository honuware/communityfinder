import { AuthService } from '@honuware/ui/auth';
import { DOCUMENT } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideRouter, Router } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { firstValueFrom, of } from 'rxjs';
import { vi } from 'vitest';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { COMMUNITY_ACCESS } from '../../core/community-access/community-access';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import routes from './events.routes';
import { SeriesDetailPage } from './series-detail';

// Wed Aug 12, 2026, 3:00 PM Pacific: the mock dataset's reference week. Bear
// Happy Hour was verified 20 days ago (July), Drag Brunch Club closed and
// was last verified 120 days ago (April), and Sober Saturday Hike is seasonal
// and never verified.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

function configure(): void {
  TestBed.configureTestingModule({
    providers: [
      provideRouter([{ path: 'events', children: routes }]),
      provideNoopAnimations(),
      provideCommunityAccess(true),
      { provide: AuthService, useValue: { authData$: of({ isAuth: false }) } },
      { provide: HONUWARE_API_BASE, useValue: '/api' },
    ],
  });
}

async function open(url: string, configured = false): Promise<HTMLElement> {
  if (!configured) {
    configure();
  }
  const harness = await RouterTestingHarness.create();
  await harness.navigateByUrl(url, SeriesDetailPage);
  return harness.routeNativeElement as HTMLElement;
}

function text(element: Element | null): string {
  return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

describe('SeriesDetailPage', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
  });
  afterEach(() => vi.useRealTimers());

  it("shows a running series' dates, its feed, and when it was last checked", async () => {
    const element = await open('/events/series/bear-happy-hour');
    const document = TestBed.inject(DOCUMENT);
    expect(text(element.querySelector('h1'))).toBe('Bear Happy Hour');
    expect(text(element.querySelector('.series-detail__when'))).toBe(
      'Thursdays, 6–9 PM at The Lantern Room',
    );
    const dates = Array.from(element.querySelectorAll('.event-row__when')).map(text);
    expect(dates).toEqual([
      'Thu, Aug 13 · 6:00 PM – 9:00 PM',
      'Thu, Aug 20 · 6:00 PM – 9:00 PM',
      'Thu, Aug 27 · 6:00 PM – 9:00 PM',
    ]);
    expect(element.querySelector('.subscribe-link__subscribe')?.getAttribute('href')).toBe(
      `webcal://${document.location.host}/api/events/feed.ics?series_id=11`,
    );
    expect(text(element.querySelector('.freshness-footer'))).toBe('Verified July 2026');
    // CM1: reports and claims name the series.
    expect(element.querySelector('app-report-listing')?.getAttribute('data-target')).toBe('series:11');
    expect(element.querySelector('app-claim-listing')?.getAttribute('data-target')).toBe('series:11');
    expect(document.title).toBe(
      'Bear Happy Hour — Thursdays, 6–9 PM at The Lantern Room · CommunityFinder',
    );
  });

  it('keeps an ended series up, marked as ended, with no feed', async () => {
    const element = await open('/events/series/drag-brunch-club');
    expect(text(element.querySelector('.series-detail__ended'))).toBe(
      'This series has ended. Its page stays up for the record.',
    );
    expect(text(element.querySelector('.series-detail__none'))).toBe(
      'No upcoming dates are listed.',
    );
    expect(element.querySelector('app-subscribe-link')).toBeNull();
    expect(text(element.querySelector('.freshness-footer'))).toBe('Ended Verified April 2026');
  });

  it('marks a seasonal series as seasonal, not ended', async () => {
    const element = await open('/events/series/sober-saturday-hike');
    expect(element.querySelector('.series-detail__ended')).toBeNull();
    expect(element.querySelector('app-subscribe-link')).not.toBeNull();
    expect(text(element.querySelector('.freshness-footer'))).toBe('Seasonal Not yet verified');
  });

  // CM3 §5.5: a series shows its own photo, else its venue's.
  it("shows the series' own photo and gives it to og:image", async () => {
    const element = await open('/events/series/bear-happy-hour');
    const document = TestBed.inject(DOCUMENT);
    const ownPath = '/api/get_scaled_photo/series/11/1200/630';
    expect(element.querySelector('.series-detail__photo')?.getAttribute('src')).toBe(ownPath);
    expect(document.head.querySelector('meta[property="og:image"]')?.getAttribute('content')).toBe(
      `${document.location.origin}${ownPath}`,
    );
  });

  it("borrows its venue's photo when it has none of its own", async () => {
    const element = await open('/events/series/drag-brunch-club');
    expect(element.querySelector('.series-detail__photo')?.getAttribute('src')).toBe(
      '/api/get_scaled_photo/venues/2/1200/630',
    );
  });

  it('shows no image, and no og:image, with no photo and no venue', async () => {
    const element = await open('/events/series/sober-saturday-hike');
    expect(element.querySelector('.series-detail__photo')).toBeNull();
    expect(TestBed.inject(DOCUMENT).head.querySelector('meta[property="og:image"]')).toBeNull();
  });

  it('shows the hero, then the video, then the gallery', async () => {
    configure();
    const access = TestBed.inject(COMMUNITY_ACCESS);
    const detail = await firstValueFrom(access.getEventSeries('bear-happy-hour'));
    vi.spyOn(access, 'getEventSeries').mockReturnValue(
      of({
        ...detail,
        series: { ...detail.series, video: { provider: 'vimeo', id: '76979871' } },
        gallery: [
          { id: 21, alt_text: 'The bar on a quiet Thursday', caption: '', credit: '' },
          { id: 22, alt_text: 'The patio', caption: 'Out back.', credit: '' },
        ],
      }),
    );
    const element = await open('/events/series/bear-happy-hour', true);
    const hero = element.querySelector('.series-detail__photo')!;
    const tile = element.querySelector('.video-embed')!;
    const gallery = element.querySelector('.photo-gallery')!;
    expect(tile.querySelector('iframe')!.getAttribute('src')).toBe(
      'https://player.vimeo.com/video/76979871?dnt=1',
    );
    expect(
      Array.from(gallery.querySelectorAll('.photo-gallery__thumb img')).map((image) =>
        image.getAttribute('src'),
      ),
    ).toEqual([
      '/api/get_scaled_photo/event_gallery_photos/21/480/360',
      '/api/get_scaled_photo/event_gallery_photos/22/480/360',
    ]);
    const follows = (first: Element, second: Element) =>
      Boolean(first.compareDocumentPosition(second) & Node.DOCUMENT_POSITION_FOLLOWING);
    expect(follows(hero, tile)).toBe(true);
    expect(follows(tile, gallery)).toBe(true);
    // Both before the dates.
    expect(follows(gallery, element.querySelector('.series-detail__subtitle')!)).toBe(true);
  });

  it('is a "not found" page for an unknown series', async () => {
    const element = await open('/events/series/nope');
    expect(text(element.querySelector('h1'))).toBe('Series not found');
  });

  // EV7.
  it('asks before showing an 18+ series, and its head says only that it is 18+', async () => {
    configure();
    sessionStorage.clear();
    const access = TestBed.inject(COMMUNITY_ACCESS);
    const detail = await firstValueFrom(access.getEventSeries('bear-happy-hour'));
    vi.spyOn(access, 'getEventSeries').mockReturnValue(
      of({ ...detail, series: { ...detail.series, adult: true }, gated: true }),
    );
    const element = await open('/events/series/bear-happy-hour', true);
    expect(text(element)).toContain('This series is for people 18 and older.');
    expect(text(element)).not.toContain('Bear Happy Hour');
    expect(document.title).toContain('18+ series | ');
    expect(document.head.querySelector('meta[name="description"]')).toBeNull();
    element.querySelector<HTMLButtonElement>('.adult-gate__accept')!.click();
    TestBed.tick();
    expect(text(element.querySelector('.series-detail__title'))).toBe('Bear Happy Hour 18+');
  });
  it("says when a plain series' 18+ dates were left out", async () => {
    configure();
    const access = TestBed.inject(COMMUNITY_ACCESS);
    const detail = await firstValueFrom(access.getEventSeries('bear-happy-hour'));
    expect(detail.adult_hidden).toBe(false);
    vi.spyOn(access, 'getEventSeries').mockReturnValue(
      of({ ...detail, upcoming: [], adult_hidden: true }),
    );
    const element = await open('/events/series/bear-happy-hour', true);
    expect(text(element)).toContain('No upcoming dates are listed.');
    expect(text(element.querySelector('.adult-hidden-note'))).toContain('18+ events are hidden.');
  });

  // EV7: what the series page hands the 18+ gate.
  async function adultSeries(isAuth: boolean, gated: boolean) {
    configure();
    sessionStorage.clear();
    TestBed.overrideProvider(AuthService, { useValue: { authData$: of({ isAuth }) } });
    const access = TestBed.inject(COMMUNITY_ACCESS);
    const detail = await firstValueFrom(access.getEventSeries('bear-happy-hour'));
    vi.spyOn(access, 'getEventSeries').mockReturnValue(
      of({ ...detail, series: { ...detail.series, adult: true }, gated }),
    );
    return open('/events/series/bear-happy-hour', true);
  }

  it('names the series gate, offers a member My Account, and goes back to the events', async () => {
    const element = await adultSeries(true, true);
    expect(text(element.querySelector('.adult-gate__title'))).toBe('18+ series');
    expect(text(element.querySelector('.adult-gate-hint'))).toBe(
      'Turn on 18+ events in My Account to skip this.',
    );
    expect(element.querySelector('.adult-gate-hint a')?.getAttribute('href')).toBe(
      '/account#adult-events',
    );
    const navigate = vi.spyOn(TestBed.inject(Router), 'navigateByUrl').mockResolvedValue(true);
    element.querySelector<HTMLButtonElement>('.adult-gate__decline')!.click();
    expect(navigate).toHaveBeenCalledWith('/events');
  });

  it('offers no calendar of an 18+ series, whose events the feed leaves out', async () => {
    const element = await adultSeries(true, false);
    expect(text(element.querySelector('.series-detail__subtitle'))).toBe('Upcoming dates');
    expect(element.querySelector('app-subscribe-link')).toBeNull();
  });

  it('asks nothing when the server says so, and still says only 18+ in the head', async () => {
    const element = await adultSeries(true, false);
    expect(element.querySelector('.adult-gate')).toBeNull();
    expect(text(element.querySelector('.series-detail__title'))).toBe('Bear Happy Hour 18+');
    expect(document.title).toContain('18+ series | ');
  });
});

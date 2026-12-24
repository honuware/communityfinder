import { AuthService } from '@honuware/ui/auth';
import { of } from 'rxjs';
import { COMMUNITY_ACCESS } from '../../core/community-access/community-access';
import { normalizeEventSeriesList } from '../../core/types/events.types';
import { TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { vi } from 'vitest';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import routes from './events.routes';
import { SeriesIndexPage } from './series-index';

// Wed Aug 12, 2026, 3:00 PM Pacific: the mock dataset's reference week.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

function text(element: Element): string {
  return element.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

describe('SeriesIndexPage', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
  });
  afterEach(() => vi.useRealTimers());

  it('lists the running series by title, without the ended one', async () => {
    TestBed.configureTestingModule({
      providers: [
        provideRouter([{ path: 'events', children: routes }]),
        provideNoopAnimations(),
        provideCommunityAccess(true),
      ],
    });
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl('/events/series', SeriesIndexPage);
    const element = harness.routeNativeElement as HTMLElement;
    const items = Array.from(element.querySelectorAll('.series-index__item')).map((item) => [
      text(item.querySelector('.series-index__name')!),
      text(item.querySelector('.series-index__when')!),
    ]);
    expect(items).toEqual([
      ['Bear Happy Hour', 'Thursdays, 6–9 PM · The Lantern Room'],
      ['Sober Saturday Hike', 'One Saturday a month, spring through fall'],
    ]);
    expect(element.querySelector('.series-index__name')?.getAttribute('href')).toBe(
      '/events/series/bear-happy-hour',
    );
  });

  // EV7.
  it('marks an 18+ series, and says when any were left out', async () => {
    TestBed.configureTestingModule({
      providers: [
        provideRouter([{ path: 'events', children: routes }]),
        provideNoopAnimations(),
        provideCommunityAccess(true),
        { provide: AuthService, useValue: { authData$: of({ isAuth: true }) } },
      ],
    });
    const series = normalizeEventSeriesList({
      items: [{ id: 1, title: 'Rope Night', slug: 'rope-night', adult: true }],
      adult_hidden: true,
    });
    vi.spyOn(TestBed.inject(COMMUNITY_ACCESS), 'getEventSeriesList').mockReturnValue(of(series));
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl('/events/series', SeriesIndexPage);
    const element = harness.routeNativeElement as HTMLElement;
    expect(text(element.querySelector('.series-index__item .adult-badge')!)).toBe('18+');
    expect(text(element)).toContain('18+ events are hidden. Show them');
    expect(element.querySelector('.adult-hidden-note a')?.getAttribute('href')).toBe(
      '/account#adult-events',
    );
  });
});

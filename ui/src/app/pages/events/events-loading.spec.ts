import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { NEVER, of } from 'rxjs';
import { vi } from 'vitest';
import {
  COMMUNITY_ACCESS,
  CommunityAccess,
} from '../../core/community-access/community-access';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { EVENT_SUBMISSIONS_ACCESS } from '../../core/event-submissions-access/event-submissions-access';
import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import routes from './events.routes';

// Wed Aug 12, 2026, 3:00 PM Pacific: the mock dataset's reference week.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

async function open(url: string): Promise<Element> {
  const harness = await RouterTestingHarness.create();
  await harness.navigateByUrl(url);
  // The page's own element, whose first child may carry the mark.
  return harness.routeNativeElement!;
}

// The site's footer waits while a page is marked .page-loading (app.scss), so
// each events page marks itself until what it shows is in.
describe('Events pages while loading', () => {
  const getStatus = vi.fn();

  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
    localStorage.clear();
    getStatus.mockReturnValue(of(true));
    const authData = { isAuth: false };
    TestBed.configureTestingModule({
      providers: [
        provideRouter([{ path: 'events', children: routes }]),
        provideNoopAnimations(),
        ...provideHonuwareAccessMock(),
        provideCommunityAccess(true),
        { provide: AuthService, useValue: { authData, authData$: of(authData) } },
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        { provide: EVENT_SUBMISSIONS_ACCESS, useValue: { getStatus } },
      ],
    });
  });
  afterEach(() => vi.useRealTimers());

  const pages: [string, keyof CommunityAccess][] = [
    ['/events', 'getUpcomingEvents'],
    ['/events?view=past', 'getPastEvents'],
    ['/events/calendar', 'getUpcomingEvents'],
    ['/events/series', 'getEventSeriesList'],
    ['/events/series/bear-happy-hour', 'getEventSeries'],
    ['/events/101', 'getEvent'],
  ];

  for (const [url, method] of pages) {
    it(`marks ${url} as loading while it waits`, async () => {
      vi.spyOn(TestBed.inject(COMMUNITY_ACCESS), method).mockReturnValue(NEVER);
      expect((await open(url)).querySelector('.page-loading')).not.toBeNull();
    });

    it(`doesn't mark ${url} once it's in`, async () => {
      expect((await open(url)).querySelector('.page-loading')).toBeNull();
    });
  }

  it('marks the submit page until it knows whether submissions are open', async () => {
    getStatus.mockReturnValue(NEVER);
    expect((await open('/events/submit')).querySelector('.page-loading')).not.toBeNull();
  });

  it("doesn't mark the submit page once it knows", async () => {
    expect((await open('/events/submit')).querySelector('.page-loading')).toBeNull();
  });
});

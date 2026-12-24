import { NEVER, Subject } from 'rxjs';
import { vi } from 'vitest';
import { GuideMockAccess } from '../../core/guide-access/guide-access.mock';
import { GuideEvents } from '../../core/types/guide.types';
import { openGuide, useGuideTestClock } from './guide-testing';

// The site's footer waits while a page is marked .page-loading (app.scss), so
// each guide page that loads something marks itself until it's in.
describe('Guide pages while loading', () => {
  useGuideTestClock();

  const pages: [string, keyof GuideMockAccess][] = [
    ['/guide', 'getScenes'],
    ['/guide/venues', 'getVenues'],
    ['/guide/venues/lantern-room', 'getVenue'],
    ['/guide/orgs', 'getOrganizations'],
    ['/guide/orgs/some-group', 'getOrganization'],
    ['/guide/places/some-place', 'getPlace'],
    ['/guide/services', 'getServices'],
    ['/guide/neighborhoods', 'getNeighborhoods'],
    ['/guide/neighborhoods/capitol-hill', 'getNeighborhood'],
    ['/guide/graveyard', 'getGraveyard'],
    ['/guide/scenes/bear', 'getScene'],
    ['/guide/sections/health', 'getGuidePagesBySection'],
    ['/guide/pages/some-page', 'getGuidePage'],
  ];

  for (const [url, method] of pages) {
    it(`marks ${url} as loading until its data is in`, async () => {
      const waiting = vi.spyOn(GuideMockAccess.prototype, method).mockReturnValue(NEVER);
      const { element, harness } = await openGuide(url);
      expect(element.querySelector('.page-loading')).not.toBeNull();

      waiting.mockRestore();
      await harness.navigateByUrl('/guide/sections/none');
      await harness.navigateByUrl(url);
      harness.detectChanges();
      expect(document.querySelector('.guide-page')).not.toBeNull();
      expect(document.querySelector('.page-loading')).toBeNull();
    });
  }

  // "Coming up" has its own request, which can come in after the page's.
  const lists: [string, 'getVenueEvents' | 'getSceneEvents'][] = [
    ['/guide/venues/the-lantern-room', 'getVenueEvents'],
    ['/guide/scenes/leather', 'getSceneEvents'],
  ];

  for (const [url, method] of lists) {
    it(`holds back what's under "Coming up" on ${url} until its events are in`, async () => {
      const events = new Subject<GuideEvents>();
      vi.spyOn(GuideMockAccess.prototype, method).mockReturnValue(events);
      const { element, harness } = await openGuide(url);
      const verified = element.querySelector('app-freshness-footer')!;
      expect(element.querySelector('.guide-upcoming')).not.toBeNull();
      expect(element.querySelector('.page-loading')).not.toBeNull();
      expect(element.querySelector('.guide-upcoming__all')).toBeNull();
      expect(getComputedStyle(verified).display).toBe('none');

      events.next({ items: [], adult_hidden: false });
      harness.detectChanges();
      expect(element.querySelector('.page-loading')).toBeNull();
      expect(getComputedStyle(verified).display).not.toBe('none');
    });
  }
});

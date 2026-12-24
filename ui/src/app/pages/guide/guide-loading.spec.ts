import { NEVER } from 'rxjs';
import { vi } from 'vitest';
import { GuideMockAccess } from '../../core/guide-access/guide-access.mock';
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
});

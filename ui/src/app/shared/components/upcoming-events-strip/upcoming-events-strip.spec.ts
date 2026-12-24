import { TestBed } from '@angular/core/testing';
import { provideRouter } from '@angular/router';
import { NEVER, of, throwError } from 'rxjs';
import { vi } from 'vitest';
import { COMMUNITY_ACCESS } from '../../../core/community-access/community-access';
import { provideCommunityAccess } from '../../../core/community-access/community-access.providers';
import { normalizeEvent } from '../../../core/types/events.types';
import { pacificWallClockToUs } from '../../../core/utils/events-date.utils';
import { atScreenSize } from '../../../core/testing/screen-size';
import { UpcomingEventsStrip } from './upcoming-events-strip';

// Wed Aug 12, 2026, 3:00 PM Pacific: the mock dataset's reference week.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

function configure() {
  TestBed.configureTestingModule({
    imports: [UpcomingEventsStrip],
    providers: [provideRouter([]), provideCommunityAccess(true)],
  });
}

function render(): HTMLElement {
  const fixture = TestBed.createComponent(UpcomingEventsStrip);
  fixture.detectChanges();
  return fixture.nativeElement as HTMLElement;
}

describe('UpcomingEventsStrip', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
    configure();
  });
  afterEach(() => vi.useRealTimers());

  it('shows the next five events and a link to the rest', () => {
    const element = render();
    const items = element.querySelectorAll('.upcoming-strip__item');
    expect(items.length).toBe(5);
    expect(items[0].querySelector('.upcoming-strip__name')?.textContent?.trim()).toBe(
      'Karaoke Night',
    );
    expect(items[0].querySelector('.upcoming-strip__name')?.getAttribute('href')).toBe(
      '/events/101',
    );
    expect(items[0].querySelector('.upcoming-strip__when')?.textContent).toMatch(/^Wed, Aug 12 · /);
    expect(items[0].querySelector('.upcoming-strip__place')?.textContent?.trim()).toBe(
      'The Lantern Room',
    );
    expect(element.querySelector('.upcoming-strip__all')?.getAttribute('href')).toBe('/events');
  });

  // DR26: otherwise a short name fits beside the date and a long one drops
  // under it, and the names start in two places.
  it('gives the date a line of its own in every row on a phone', () => {
    const element = render();
    atScreenSize(390, 844);
    const dates = Array.from(element.querySelectorAll('.upcoming-strip__when'));
    expect(dates.length).toBe(5);
    for (const date of dates) {
      expect(getComputedStyle(date).flexBasis).toBe('100%');
      expect(getComputedStyle(date.parentElement!).flexWrap).toBe('wrap');
    }
  });

  it('renders nothing when nothing is coming up', () => {
    vi.spyOn(TestBed.inject(COMMUNITY_ACCESS), 'getUpcomingEvents').mockReturnValue(
      of({ items: [], from_us: 0, to_us: 0, adult_hidden: true }),
    );
    expect(render().children.length).toBe(0);
  });

  it('renders nothing when the events could not be loaded', () => {
    vi.spyOn(TestBed.inject(COMMUNITY_ACCESS), 'getUpcomingEvents').mockReturnValue(
      throwError(() => new Error('offline')),
    );
    expect(render().children.length).toBe(0);
  });

  // The footer waits for it, or it'd jump down when the events came in.
  it('is marked as loading until the events are in, or have failed', () => {
    const fetch = vi.spyOn(TestBed.inject(COMMUNITY_ACCESS), 'getUpcomingEvents');
    expect(render().classList).not.toContain('page-loading');
    fetch.mockReturnValue(throwError(() => new Error('offline')));
    expect(render().classList).not.toContain('page-loading');
    fetch.mockReturnValue(NEVER);
    expect(render().classList).toContain('page-loading');
  });

  // EV7.
  it('marks an 18+ event', () => {
    const event = (id: number, adult: boolean) =>
      normalizeEvent({ id, title: `Event ${id}`, starts_at_us: NOW_US, adult });
    vi.spyOn(TestBed.inject(COMMUNITY_ACCESS), 'getUpcomingEvents').mockReturnValue(
      of({ items: [event(1, true), event(2, false)], from_us: 0, to_us: 0, adult_hidden: false }),
    );
    const items = render().querySelectorAll('.upcoming-strip__item');
    expect(items[0].querySelector('.adult-badge')?.textContent).toBe('18+');
    expect(items[1].querySelector('.adult-badge')).toBeNull();
  });
});

import { AuthService } from '@honuware/ui/auth';
import { AdultEventsMockStore } from '../../core/mock/adult-events-mock-store';
import { TestBed } from '@angular/core/testing';
import { provideRouter, Router } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { vi } from 'vitest';
import { of, throwError } from 'rxjs';
import { COMMUNITY_ACCESS } from '../../core/community-access/community-access';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { PastEventSettingsMockStore } from '../../core/mock/past-event-settings-mock-store';
import { normalizeEvent } from '../../core/types/events.types';
import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import { gridRangeUs } from './calendar-grid';
import { EventsCalendarPage, SHOW_PAST_STORAGE_KEY } from './events-calendar';
import routes from './events.routes';

// Wed Aug 12, 2026, 3:00 PM Pacific: the mock dataset's reference week. Its
// past events: Trivia Night (Aug 9), Bear Happy Hour (Aug 6), the farewell
// brunch (May 4), the coat drive (Jan 24), and the ball over a year ago.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

async function open(url: string, before: () => void = () => undefined) {
  TestBed.configureTestingModule({
    providers: [
      provideRouter([{ path: 'events', children: routes }]),
      provideNoopAnimations(),
      provideCommunityAccess(true),
      { provide: AuthService, useValue: { authData$: of({ isAuth: false }) } },
    ],
  });
  before();
  const fetch = vi.spyOn(TestBed.inject(COMMUNITY_ACCESS), 'getUpcomingEvents');
  const harness = await RouterTestingHarness.create();
  await harness.navigateByUrl(url, EventsCalendarPage);
  return { harness, fetch, element: harness.routeNativeElement as HTMLElement };
}

function title(element: HTMLElement): string {
  return element.querySelector('.calendar__title')?.textContent?.trim() ?? '';
}

function dayTitles(element: HTMLElement, key: string): string[] {
  return Array.from(element.querySelectorAll(`[data-day="${key}"] .calendar__event`)).map(
    (chip) => chip.querySelector('.calendar__event-title')?.textContent?.trim() ?? '',
  );
}

function button(element: HTMLElement, label: string): HTMLButtonElement {
  return Array.from(element.querySelectorAll('button')).find(
    (candidate) =>
      candidate.getAttribute('aria-label') === label || candidate.textContent?.trim() === label,
  )!;
}

function showPastToggle(element: HTMLElement): HTMLButtonElement {
  return element.querySelector('.calendar__show-past button')!;
}

describe('EventsCalendarPage', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
    localStorage.clear();
  });
  afterEach(() => {
    vi.useRealTimers();
    localStorage.clear();
  });

  it("shows this month's grid, each event on its Pacific day", async () => {
    const { element, fetch } = await open('/events/calendar');
    expect(title(element)).toBe('August 2026');
    expect(fetch).toHaveBeenCalledWith({
      from_us: gridRangeUs({ year: 2026, month: 8 }).fromUs,
      to_us: gridRangeUs({ year: 2026, month: 8 }).toUs,
    });
    expect(dayTitles(element, '2026-08-12')).toEqual(['Karaoke Night', 'Late Show: Drag Revue']);
    expect(dayTitles(element, '2026-08-13')).toEqual(['Bear Happy Hour']);
    expect(element.querySelector('[data-day="2026-08-12"]')?.classList).toContain(
      'calendar__day--today',
    );
    expect(element.querySelector('[data-day="2026-07-26"]')?.classList).toContain(
      'calendar__day--outside',
    );
    const chip = element.querySelector('[data-day="2026-08-13"] .calendar__event');
    expect(chip?.getAttribute('href')).toBe('/events/107');
    // Nothing before this month to go back to.
    expect(button(element, 'Previous month').disabled).toBe(true);
  });

  it("fills the trailing days with the next month's first events", async () => {
    const { element, fetch } = await open('/events/calendar?month=2026-09');
    expect(title(element)).toBe('September 2026');
    expect(fetch).toHaveBeenCalledWith({
      from_us: gridRangeUs({ year: 2026, month: 9 }).fromUs,
      to_us: gridRangeUs({ year: 2026, month: 9 }).toUs,
    });
    // Thu Oct 1 closes the September grid.
    expect(dayTitles(element, '2026-10-01')).toEqual(['Pride Planning Picnic']);
    expect(element.querySelector('[data-day="2026-10-01"]')?.classList).toContain(
      'calendar__day--outside',
    );
  });

  it('mutes the day numbers of the months either side by color, never by fading them', async () => {
    // Mon Aug 31 opens September's grid; make it today, to see the two styles meet.
    vi.setSystemTime(new Date(pacificWallClockToUs(2026, 8, 31, 12) / 1000));
    const { element } = await open('/events/calendar?month=2026-09');
    const digitStyle = (key: string) =>
      getComputedStyle(element.querySelector(`[data-day="${key}"] .calendar__day-digit`)!);
    const opacity = (key: string) => Number(digitStyle(key).opacity || '1');

    expect(digitStyle('2026-10-01').color).toBe('var(--mat-sys-on-surface-variant)');
    expect(opacity('2026-10-01')).toBe(1);
    expect(digitStyle('2026-09-15').color).not.toBe('var(--mat-sys-on-surface-variant)');

    // Today keeps its own white on plum, outside the month too.
    expect(digitStyle('2026-08-31').color).toBe('var(--mat-sys-on-primary)');
    expect(opacity('2026-08-31')).toBe(1);
  });

  it('steps month to month in the URL, back no further than this one', async () => {
    const { harness, element } = await open('/events/calendar');
    const router = TestBed.inject(Router);
    button(element, 'Next month').click();
    await harness.fixture.whenStable();
    harness.detectChanges();
    expect(router.url).toBe('/events/calendar?month=2026-09');
    expect(title(element)).toBe('September 2026');
    expect(button(element, 'Previous month').disabled).toBe(false);

    button(element, 'Previous month').click();
    await harness.fixture.whenStable();
    harness.detectChanges();
    // This month has no ?month= of its own.
    expect(router.url).toBe('/events/calendar');
    expect(title(element)).toBe('August 2026');

    await harness.navigateByUrl('/events/calendar?month=2026-03');
    expect(title(element)).toBe('August 2026');
  });

  it('says so when a month has nothing on it yet', async () => {
    const { element } = await open('/events/calendar?month=2026-12');
    expect(element.textContent).toContain("Nothing's on the calendar this month yet.");
  });

  describe('past events (EV4 §10)', () => {
    it('hides what is over until "Show past events" is on, then shows it muted, and remembers', async () => {
      const { harness, element } = await open('/events/calendar');
      expect(showPastToggle(element).getAttribute('aria-checked')).toBe('false');
      expect(dayTitles(element, '2026-08-09')).toEqual([]);
      expect(dayTitles(element, '2026-08-06')).toEqual([]);

      showPastToggle(element).click();
      harness.detectChanges();
      expect(dayTitles(element, '2026-08-09')).toEqual(['Trivia Night']);
      expect(dayTitles(element, '2026-08-06')).toEqual(['Bear Happy Hour']);
      const trivia = element.querySelector('[data-day="2026-08-09"] .calendar__event')!;
      expect(trivia.classList).toContain('calendar__event--past');
      const karaoke = element.querySelector('[data-day="2026-08-12"] .calendar__event')!;
      expect(karaoke.classList).not.toContain('calendar__event--past');
      expect(localStorage.getItem(SHOW_PAST_STORAGE_KEY)).toBe('true');
      // Now there's a past to go back to.
      expect(button(element, 'Previous month').disabled).toBe(false);
    });

    it('goes back as far as the past-events window, no further', async () => {
      const { harness, element } = await open('/events/calendar?month=2026-05', () =>
        localStorage.setItem(SHOW_PAST_STORAGE_KEY, 'true'),
      );
      expect(title(element)).toBe('May 2026');
      expect(dayTitles(element, '2026-05-04')).toEqual(['Drag Brunch Club: Farewell Brunch']);
      expect(button(element, 'This month')).toBeDefined();

      await harness.navigateByUrl('/events/calendar?month=2026-01');
      expect(dayTitles(element, '2026-01-24')).toEqual(['Winter Coat Drive']);

      // A year back from Aug 12, 2026 is in August 2025.
      await harness.navigateByUrl('/events/calendar?month=2025-03');
      expect(title(element)).toBe('August 2025');
      expect(button(element, 'Previous month').disabled).toBe(true);
    });

    it('comes back to this month when the past is hidden from an earlier one', async () => {
      const { harness, element } = await open('/events/calendar?month=2026-05', () =>
        localStorage.setItem(SHOW_PAST_STORAGE_KEY, 'true'),
      );
      showPastToggle(element).click();
      await harness.fixture.whenStable();
      harness.detectChanges();
      expect(TestBed.inject(Router).url).toBe('/events/calendar');
      expect(title(element)).toBe('August 2026');
      expect(localStorage.getItem(SHOW_PAST_STORAGE_KEY)).toBe('false');
    });

    it("starts from the site's default until the visitor chooses", async () => {
      const showByDefault = () =>
        TestBed.inject(PastEventSettingsMockStore).save({ events_show_past_by_default: true });
      const { element } = await open('/events/calendar', showByDefault);
      expect(showPastToggle(element).getAttribute('aria-checked')).toBe('true');
      expect(dayTitles(element, '2026-08-09')).toEqual(['Trivia Night']);
    });

    it("keeps the visitor's own choice over the site's default", async () => {
      const { element } = await open('/events/calendar', () => {
        TestBed.inject(PastEventSettingsMockStore).save({ events_show_past_by_default: true });
        localStorage.setItem(SHOW_PAST_STORAGE_KEY, 'false');
      });
      expect(showPastToggle(element).getAttribute('aria-checked')).toBe('false');
      expect(dayTitles(element, '2026-08-09')).toEqual([]);
    });

    it('says what to do when everything this month is over', async () => {
      const { harness, element, fetch } = await open('/events/calendar?month=2026-09');
      const over = normalizeEvent({
        id: 1,
        title: 'Already over',
        starts_at_us: NOW_US - 3 * 3_600 * 1_000_000,
      });
      fetch.mockReturnValue(of({ items: [over], from_us: 0, to_us: 0, adult_hidden: false }));
      await harness.navigateByUrl('/events/calendar');
      expect(element.textContent).toContain('Nothing else is on the calendar this month.');
      expect(element.textContent).not.toContain("Nothing's on the calendar this month yet.");
    });
  });

  // EV7.
  it('counts an 18+ event that is over as hidden only while past events show', async () => {
    const { harness, element } = await open('/events/calendar', () => {
      TestBed.inject(AdultEventsMockStore).listed = true;
    });
    const says = () => {
      harness.detectChanges();
      return element.textContent?.includes('18+ events are hidden.');
    };
    // Rope Basics Workshop, the only one, is Aug 26, 7 to 9 PM.
    const reopenAt = async (day: number, hour: number) => {
      vi.setSystemTime(new Date(pacificWallClockToUs(2026, 8, day, hour) / 1000));
      await harness.navigateByUrl('/events/calendar?month=2026-09');
      await harness.navigateByUrl('/events/calendar');
    };
    expect(says()).toBe(true);
    await reopenAt(26, 20);
    expect(says()).toBe(true);
    await reopenAt(28, 12);
    expect(says()).toBe(false);
    showPastToggle(element).click();
    expect(says()).toBe(true);
  });

  it('says when 18+ events were left out, and marks one that is shown', async () => {
    const { harness, element, fetch } = await open('/events/calendar', () => {
      TestBed.inject(AdultEventsMockStore).listed = true;
    });
    expect(element.textContent).toContain('18+ events are hidden.');
    const event = normalizeEvent({ id: 9, title: 'Ropes', starts_at_us: NOW_US, adult: true });
    fetch.mockReturnValue(of({ items: [event], from_us: 0, to_us: 0, adult_hidden: false }));
    await harness.navigateByUrl('/events/calendar?month=2026-09');
    await harness.navigateByUrl('/events/calendar');
    expect(element.querySelector('.calendar__event .adult-badge')?.textContent).toBe('18+');
    // Ahead of the title, so cutting a long title off never takes the mark.
    expect(
      element.querySelector('.calendar__event app-adult-badge + .calendar__event-title'),
    ).not.toBeNull();
    expect(element.textContent).not.toContain('18+ events are hidden.');

    // A month that fails to load says nothing about the last one's.
    fetch.mockReturnValue(of({ items: [], from_us: 0, to_us: 0, adult_hidden: true }));
    await harness.navigateByUrl('/events/calendar?month=2026-10');
    expect(element.textContent).toContain('18+ events are hidden.');
    fetch.mockReturnValue(throwError(() => new Error('offline')));
    await harness.navigateByUrl('/events/calendar?month=2026-11');
    expect(element.textContent).not.toContain('18+ events are hidden.');
  });
});

import { firstValueFrom } from 'rxjs';
import { CommunityMockAccess } from './community-access.mock';
import { AdultEventsMockStore } from '../mock/adult-events-mock-store';
import { buildEventsMockData, EventsMockData } from '../mock/events-mock-data';
import { PastEventSettingsMockStore } from '../mock/past-event-settings-mock-store';
import {
  normalizeEvent,
  normalizeEventSeries,
  PublicEvent,
  US_PER_DAY,
} from '../types/events.types';
import { pacificWallClockToUs, tonightRangeUs, weekendRangeUs } from '../utils/events-date.utils';

// Wed Aug 12, 2026, 3:00 PM Pacific. From here the dataset has tonight's two
// events, the Aug 14–16 weekend, Bear Happy Hour on the next three Thursdays,
// and the picnic 50 days out (past the default 42).
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

// The mock reads Date.now() when it's built and on every call.
function mockAt(now: number): CommunityMockAccess {
  vi.setSystemTime(new Date(now / 1000));
  return new CommunityMockAccess();
}

function ids(events: PublicEvent[]): number[] {
  return events.map((event) => event.id);
}

const PAST_EVENT = 116;
const PENDING_EVENT = 117;
const PICNIC_50_DAYS_OUT = 115;
// Trivia Night 3 days ago, Bear Happy Hour last Thursday, the farewell brunch
// 100 days ago, the coat drive 200 days ago; the ball 400 days ago is hidden.
const PAST_EVENTS_NEWEST_FIRST = [PAST_EVENT, 118, 119, 120];
const OVER_A_YEAR_AGO = 121;

describe('CommunityMockAccess (events)', () => {
  beforeEach(() => vi.useFakeTimers({ toFake: ['Date'] }));
  afterEach(() => vi.useRealTimers());

  describe('getUpcomingEvents', () => {
    it('serves approved events in the default 42-day window, in start order', async () => {
      const upcoming = await firstValueFrom(mockAt(NOW_US).getUpcomingEvents());
      expect(upcoming.from_us).toBe(NOW_US);
      expect(upcoming.to_us).toBe(NOW_US + 42 * US_PER_DAY);
      expect(upcoming.items.length).toBe(14);
      expect(ids(upcoming.items)).not.toContain(PAST_EVENT);
      expect(ids(upcoming.items)).not.toContain(PENDING_EVENT);
      expect(ids(upcoming.items)).not.toContain(PICNIC_50_DAYS_OUT);
      const starts = upcoming.items.map((event) => event.starts_at_us);
      expect(starts).toEqual([...starts].sort((a, b) => a - b));
      expect(starts.every((start) => start >= NOW_US)).toBe(true);
      // The public shape: no review fields.
      expect(upcoming.items.some((event) => 'status' in event)).toBe(false);
    });

    it('has events tonight and this weekend', async () => {
      const items = (await firstValueFrom(mockAt(NOW_US).getUpcomingEvents())).items;
      const within = ({ fromUs, toUs }: { fromUs: number; toUs: number }) =>
        items.filter((event) => event.starts_at_us >= fromUs && event.starts_at_us < toUs);
      expect(within(tonightRangeUs(NOW_US)).length).toBeGreaterThanOrEqual(2);
      expect(within(weekendRangeUs(NOW_US)).length).toBeGreaterThanOrEqual(4);
    });

    it('clamps the window as the server does: back to the past-events window, 92 days at most', async () => {
      const access = mockAt(NOW_US);
      const wide = await firstValueFrom(
        access.getUpcomingEvents({
          from_us: NOW_US - 5 * US_PER_DAY,
          to_us: NOW_US + 60 * US_PER_DAY,
        }),
      );
      expect(wide.from_us).toBe(NOW_US - 5 * US_PER_DAY);
      expect(ids(wide.items)).toContain(PICNIC_50_DAYS_OUT);
      expect(ids(wide.items)).toContain(PAST_EVENT);
      expect(ids(wide.items)).not.toContain(PENDING_EVENT);

      const tooFarBack = await firstValueFrom(
        access.getUpcomingEvents({ from_us: NOW_US - 500 * US_PER_DAY }),
      );
      expect(tooFarBack.from_us).toBe(NOW_US - 365 * US_PER_DAY);

      const capped = await firstValueFrom(
        access.getUpcomingEvents({ to_us: NOW_US + 200 * US_PER_DAY }),
      );
      expect(capped.to_us).toBe(NOW_US + 92 * US_PER_DAY);

      const backwards = await firstValueFrom(
        access.getUpcomingEvents({ from_us: NOW_US + US_PER_DAY, to_us: NOW_US }),
      );
      expect(backwards.items).toEqual([]);
    });

    it('filters as the server does, on effective (inherited) slugs', async () => {
      const access = mockAt(NOW_US);
      const query = async (q: Parameters<CommunityMockAccess['getUpcomingEvents']>[0]) =>
        ids((await firstValueFrom(access.getUpcomingEvents(q))).items);

      // Bear Happy Hour's instances have no slugs of their own; they inherit bar / bear.
      expect(await query({ scene: 'bear' })).toEqual([107, 108, 109]);
      expect(await query({ category: 'bar' })).toEqual(
        expect.arrayContaining([101, 103, 107, 108, 109]),
      );
      expect(await query({ series_id: 11 })).toEqual([107, 108, 109]);
      expect(await query({ scene: 'sober' })).toEqual([110, 111]);
      expect(await query({ neighborhood: 'ballard' })).toEqual([102, 105]);
      expect(await query({ venue_id: 4 })).toEqual([106, 112]);
      expect(await query({ category: 'drag', neighborhood: 'bellevue' })).toEqual([106]);
      expect(await query({ category: 'protest' })).toEqual([]);
    });

    it('hands out copies, so a page editing an event cannot change the data', async () => {
      const access = mockAt(NOW_US);
      const first = await firstValueFrom(access.getUpcomingEvents());
      first.items[0].title = 'Edited';
      first.items[0].category_slugs.push('edited');
      const second = await firstValueFrom(access.getUpcomingEvents());
      expect(second.items[0].title).not.toBe('Edited');
      expect(second.items[0].category_slugs).not.toContain('edited');
    });
  });

  describe('getPastEvents', () => {
    it('serves the started events in the window, newest first, a page at a time', async () => {
      const access = mockAt(NOW_US);
      const all = await firstValueFrom(access.getPastEvents());
      expect(ids(all.items)).toEqual(PAST_EVENTS_NEWEST_FIRST);
      expect(all.has_more).toBe(false);
      expect(all.since_us).toBe(NOW_US - 365 * US_PER_DAY);
      expect(ids(all.items)).not.toContain(OVER_A_YEAR_AGO);
      expect(all.items.some((event) => 'status' in event)).toBe(false);

      const first = await firstValueFrom(access.getPastEvents({ limit: 3 }));
      expect(ids(first.items)).toEqual(PAST_EVENTS_NEWEST_FIRST.slice(0, 3));
      expect(first.has_more).toBe(true);
      const second = await firstValueFrom(access.getPastEvents({ limit: 3, offset: 3 }));
      expect(ids(second.items)).toEqual(PAST_EVENTS_NEWEST_FIRST.slice(3));
      expect(second.has_more).toBe(false);
    });

    it('filters as the upcoming list does', async () => {
      const access = mockAt(NOW_US);
      const query = async (q: Parameters<CommunityMockAccess['getPastEvents']>[0]) =>
        ids((await firstValueFrom(access.getPastEvents(q))).items);
      // Last week's Bear Happy Hour inherits the series' bar / bear.
      expect(await query({ scene: 'bear' })).toEqual([118]);
      expect(await query({ series_id: 13 })).toEqual([119]);
      expect(await query({ category: 'volunteer' })).toEqual([120]);
      expect(await query({ neighborhood: 'capitol-hill' })).toEqual([PAST_EVENT, 118]);
    });
  });

  describe('a shorter past-events window', () => {
    it('hides what ended before it, everywhere', async () => {
      vi.setSystemTime(new Date(NOW_US / 1000));
      const store = new PastEventSettingsMockStore();
      store.save({ archived_events_visible_days: 2 });
      const access = new CommunityMockAccess(store);

      const upcoming = await firstValueFrom(
        access.getUpcomingEvents({ from_us: NOW_US - 30 * US_PER_DAY }),
      );
      expect(upcoming.from_us).toBe(NOW_US - 2 * US_PER_DAY);
      expect(ids(upcoming.items)).not.toContain(PAST_EVENT);
      expect((await firstValueFrom(access.getPastEvents())).items).toEqual([]);
      await expect(firstValueFrom(access.getEvent(PAST_EVENT))).rejects.toMatchObject({
        status: 404,
      });
      expect(await firstValueFrom(access.getEventSettings())).toEqual({
        archived_events_visible_days: 2,
        events_show_past_by_default: false,
        adult_events_listed: false,
      });
    });
  });

  describe('getEvent', () => {
    it('serves an approved event, and an archived past one', async () => {
      const access = mockAt(NOW_US);
      expect((await firstValueFrom(access.getEvent(101))).title).toBe('Karaoke Night');
      expect((await firstValueFrom(access.getEvent(PAST_EVENT))).id).toBe(PAST_EVENT);
    });

    it('is a 404 for a pending or unknown event, or one past the window', async () => {
      const access = mockAt(NOW_US);
      await expect(firstValueFrom(access.getEvent(PENDING_EVENT))).rejects.toMatchObject({
        status: 404,
      });
      await expect(firstValueFrom(access.getEvent(999))).rejects.toMatchObject({ status: 404 });
      await expect(firstValueFrom(access.getEvent(OVER_A_YEAR_AGO))).rejects.toMatchObject({
        status: 404,
      });
    });
  });

  describe('series', () => {
    it('lists the active series by title, leaving out the ended one', async () => {
      const list = await firstValueFrom(mockAt(NOW_US).getEventSeriesList());
      expect(list.items.map((series) => series.slug)).toEqual([
        'bear-happy-hour',
        'sober-saturday-hike',
      ]);
    });

    it('serves a series page with its upcoming events, ended series included', async () => {
      const access = mockAt(NOW_US);
      const bears = await firstValueFrom(access.getEventSeries('bear-happy-hour'));
      expect(bears.series.title).toBe('Bear Happy Hour');
      expect(ids(bears.upcoming)).toEqual([107, 108, 109]);

      const ended = await firstValueFrom(access.getEventSeries('drag-brunch-club'));
      expect(ended.series.status).toBe('closed');
      expect(ended.upcoming).toEqual([]);

      await expect(firstValueFrom(access.getEventSeries('nope'))).rejects.toMatchObject({
        status: 404,
      });
    });
  });

  describe('vocabularies', () => {
    it("serves GD1's vocabularies: 12 categories, 11 scene tags (3 link-out), 25 neighborhoods", async () => {
      const access = mockAt(NOW_US);
      const categories = await firstValueFrom(access.getCategories());
      const sceneTags = await firstValueFrom(access.getSceneTags());
      const neighborhoods = await firstValueFrom(access.getNeighborhoods());
      expect(categories.length).toBe(12);
      expect(sceneTags.length).toBe(11);
      expect(neighborhoods.length).toBe(25);
      expect(sceneTags.filter((tag) => tag.coverage === 'link_out').map((tag) => tag.slug)).toEqual(
        ['sapphic', 'trans', 'qtpoc'],
      );
      expect(categories[0].slug).toBe('bar');
      expect(neighborhoods[0].slug).toBe('capitol-hill');
      for (const list of [categories, sceneTags, neighborhoods]) {
        const orders = list.map((entry) => entry.sort_order);
        expect(orders).toEqual([...orders].sort((a, b) => a - b));
      }
    });

    it('offers the dataset’s venues by name, for the submit form', async () => {
      const venues = await firstValueFrom(mockAt(NOW_US).getVenueChoices());
      const names = venues.map((venue) => venue.name);
      expect(names).toEqual([...names].sort((a, b) => a.localeCompare(b)));
      expect(venues).toContainEqual(expect.objectContaining({ id: 1, name: 'The Lantern Room' }));
      expect(venues.length).toBe(buildEventsMockData(NOW_US).venues.length);
    });
  });

  describe('the dataset', () => {
    it('uses only vocabulary that exists', () => {
      const data = buildEventsMockData(NOW_US);
      const categories = data.categories.map((category) => category.slug);
      const sceneTags = data.sceneTags.map((tag) => tag.slug);
      const neighborhoods = data.neighborhoods.map((neighborhood) => neighborhood.slug);
      for (const { event } of data.events) {
        event.category_slugs.forEach((slug) => expect(categories).toContain(slug));
        event.scene_tag_slugs.forEach((slug) => expect(sceneTags).toContain(slug));
        if (event.neighborhood_slug) expect(neighborhoods).toContain(event.neighborhood_slug);
      }
    });

    it('is already in the shape the HTTP access produces', () => {
      // Parity: normalizing a mock event or series changes nothing, so pages
      // see the same values offline and against the server.
      const data = buildEventsMockData(NOW_US);
      for (const { event } of data.events) {
        expect(normalizeEvent(event)).toEqual(event);
      }
      for (const series of data.series) {
        expect(normalizeEventSeries(series)).toEqual(series);
      }
    });

    it('stays current: any evening of the week has events tonight and nothing stale', async () => {
      // Mon Aug 10 – Sun Aug 16, 2026, at 6 PM Pacific.
      for (let day = 10; day <= 16; day++) {
        const evening = pacificWallClockToUs(2026, 8, day, 18);
        const items = (await firstValueFrom(mockAt(evening).getUpcomingEvents())).items;
        const tonight = tonightRangeUs(evening);
        const tonightCount = items.filter(
          (event) => event.starts_at_us >= tonight.fromUs && event.starts_at_us < tonight.toUs,
        ).length;
        expect(tonightCount).toBeGreaterThanOrEqual(2);
        expect(items.every((event) => event.starts_at_us >= evening)).toBe(true);
        expect(ids(items)).not.toContain(PENDING_EVENT);
      }
    });
  });
});

// CM3 Phase 2 §12: the server's checks and its per-visitor limit, offline.
describe('CommunityMockAccess (photo-removal requests)', () => {
  beforeEach(() => vi.useFakeTimers({ toFake: ['Date'] }));
  afterEach(() => vi.useRealTimers());

  const REQUEST = {
    page_path: '/events/103',
    page_title: 'Leather Night',
    photo: 'photo 2 of 3',
    message: '',
    reply_email: '',
    website: '',
  };

  it('keeps what was sent, and limits a visitor to three an hour', async () => {
    const access = mockAt(NOW_US);
    for (let i = 0; i < 3; i++) {
      await firstValueFrom(access.requestPhotoRemoval(REQUEST));
    }
    expect(access.photoRemovalRequests.length).toBe(3);
    await expect(firstValueFrom(access.requestPhotoRemoval(REQUEST))).rejects.toMatchObject({
      status: 429,
      error: { error_code: 'RATE_LIMITED' },
    });
    vi.setSystemTime(new Date((NOW_US + 3_600 * 1_000_000 + 1) / 1000));
    await firstValueFrom(access.requestPhotoRemoval(REQUEST));
    expect(access.photoRemovalRequests.length).toBe(4);
  });

  it('drops the honeypot quietly', async () => {
    const access = mockAt(NOW_US);
    await firstValueFrom(
      access.requestPhotoRemoval({ ...REQUEST, website: 'http://spam.example' }),
    );
    expect(access.photoRemovalRequests).toEqual([]);
  });

  it('runs the server’s checks, naming the field', async () => {
    const access = mockAt(NOW_US);
    for (const [change, field, code] of [
      [{ page_path: 'https://elsewhere.example/' }, 'page_path', 'BAD_PAGE'],
      [{ page_title: ' ' }, 'page_title', 'REQUIRED'],
      [{ photo: '', message: '' }, 'message', 'REQUIRED'],
      [{ message: 'x'.repeat(2001) }, 'message', 'TOO_LONG'],
      [{ reply_email: 'not an address' }, 'reply_email', 'BAD_EMAIL'],
    ] as const) {
      await expect(
        firstValueFrom(access.requestPhotoRemoval({ ...REQUEST, ...change })),
      ).rejects.toMatchObject({ status: 400, error: { field, error_code: code } });
    }
    expect(access.photoRemovalRequests).toEqual([]);
  });

  // EV7: the server's rule for 18+ events.
  describe('18+ events', () => {
    it('are listed, with no gate, for a member who turned them on, until they sign out', async () => {
      const store = new AdultEventsMockStore();
      const mock = new CommunityMockAccess(undefined, store);
      await expect(firstValueFrom(mock.saveShowAdultEvents(true))).rejects.toMatchObject({
        status: 409,
      });
      store.listed = true;
      expect(await firstValueFrom(mock.saveShowAdultEvents(true))).toEqual({
        show_adult_events: true,
        available: true,
      });
      const upcoming = await firstValueFrom(mock.getUpcomingEvents());
      expect(upcoming.items.some((event) => event.adult)).toBe(true);
      expect(upcoming.adult_hidden).toBe(false);
      expect((await firstValueFrom(mock.getEvent(122))).gated).toBe(false);
      store.isSignedIn = () => false;
      expect((await firstValueFrom(mock.getUpcomingEvents())).adult_hidden).toBe(true);
      expect((await firstValueFrom(mock.getEvent(122))).gated).toBe(true);
    });

    const NOW = pacificWallClockToUs(2026, 8, 12, 15);
    beforeEach(() => {
      vi.useFakeTimers({ toFake: ['Date'] });
      vi.setSystemTime(new Date(NOW / 1000));
    });
    afterEach(() => vi.useRealTimers());

    // The sample data with Bear Happy Hour's marks changed, as a curator would.
    function withMarks(marks: { series?: boolean; dates?: number[] }) {
      const store = new AdultEventsMockStore();
      const mock = new CommunityMockAccess(undefined, store);
      const { data } = mock as unknown as { data: EventsMockData };
      data.series.find((series) => series.id === 11)!.adult = marks.series ?? false;
      for (const { event } of data.events) {
        if (marks.dates?.includes(event.id) || (marks.series && event.series_id === 11)) {
          event.adult = true;
        }
      }
      const seriesIds = async () => {
        const index = await firstValueFrom(mock.getEventSeriesList());
        return { ids: index.items.map((series) => series.id), hidden: index.adult_hidden };
      };
      return {
        store,
        mock,
        seriesIds,
        bears: () => firstValueFrom(mock.getEventSeries('bear-happy-hour')),
      };
    }

    it('leave an 18+ series out of the index, and say so only while the site lists them', async () => {
      const { store, seriesIds } = withMarks({ series: true });
      expect((await seriesIds()).ids).not.toContain(11);
      expect((await seriesIds()).hidden).toBe(false);
      store.listed = true;
      expect((await seriesIds()).ids).not.toContain(11);
      expect((await seriesIds()).hidden).toBe(true);
      store.optedIn = true;
      expect((await seriesIds()).ids).toContain(11);
      expect((await seriesIds()).hidden).toBe(false);
    });

    it("put an 18+ series' page, with its dates, behind the gate, or nowhere", async () => {
      const { store, bears } = withMarks({ series: true });
      await expect(bears()).rejects.toMatchObject({ status: 404 });
      store.listed = true;
      const gated = await bears();
      expect(gated.gated).toBe(true);
      expect(gated.upcoming.length).toBeGreaterThan(0);
      store.optedIn = true;
      expect((await bears()).gated).toBe(false);
    });

    it("leave an 18+ date out of another series' page", async () => {
      const before = (await withMarks({}).bears()).upcoming.map((event) => event.id);
      const { store, bears } = withMarks({ dates: [before[0]] });
      store.listed = true;
      const page = await bears();
      expect(page.gated).toBe(false);
      expect(page.upcoming.map((event) => event.id)).toEqual(before.slice(1));
      expect(page.adult_hidden).toBe(true);
      store.optedIn = true;
      expect((await bears()).upcoming.map((event) => event.id)).toEqual(before);
      expect((await bears()).adult_hidden).toBe(false);
    });

    it('leave an 18+ event out of the past ones, and say so', async () => {
      const { store, mock } = withMarks({ dates: [PAST_EVENT] });
      const past = async () => {
        const page = await firstValueFrom(mock.getPastEvents({}));
        return { shown: ids(page.items).includes(PAST_EVENT), hidden: page.adult_hidden };
      };
      expect(await past()).toEqual({ shown: false, hidden: false });
      store.listed = true;
      expect(await past()).toEqual({ shown: false, hidden: true });
      store.optedIn = true;
      expect(await past()).toEqual({ shown: true, hidden: false });
    });

    it('can be turned off while the site lists none', async () => {
      const store = new AdultEventsMockStore();
      store.optedIn = true;
      const mock = new CommunityMockAccess(undefined, store);
      expect(await firstValueFrom(mock.saveShowAdultEvents(false))).toEqual({
        show_adult_events: false,
        available: false,
      });
      expect(store.optedIn).toBe(false);
    });

    it("aren't public at all while the site lists none", async () => {
      const mock = new CommunityMockAccess();
      const upcoming = await firstValueFrom(mock.getUpcomingEvents());
      expect(upcoming.items.some((event) => event.adult)).toBe(false);
      expect(upcoming.adult_hidden).toBe(false);
      await expect(firstValueFrom(mock.getEvent(122))).rejects.toMatchObject({ status: 404 });
    });

    it('are left out of the lists, which say so, and are gated on their own page', async () => {
      const store = new AdultEventsMockStore();
      store.listed = true;
      const mock = new CommunityMockAccess(undefined, store);
      const upcoming = await firstValueFrom(mock.getUpcomingEvents());
      expect(upcoming.items.some((event) => event.adult)).toBe(false);
      expect(upcoming.adult_hidden).toBe(true);
      expect((await firstValueFrom(mock.getUpcomingEvents({ category: 'bar' }))).adult_hidden).toBe(
        false,
      );
      expect(await firstValueFrom(mock.getEvent(122))).toMatchObject({ adult: true, gated: true });
      expect((await firstValueFrom(mock.getEvent(103))).gated).toBe(false);
      expect((await firstValueFrom(mock.getEventSettings())).adult_events_listed).toBe(true);
    });
  });
});

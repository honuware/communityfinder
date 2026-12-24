import {
  buildEventsQueryString,
  categoriesFromRows,
  dataResultsToRecords,
  neighborhoodsFromRows,
  buildPastEventsQueryString,
  normalizeEvent,
  normalizeEventDetail,
  normalizeEventPreferences,
  normalizeEventSeriesDetail,
  normalizeEventSeriesList,
  normalizeEventSettings,
  normalizeGallery,
  normalizePastEvents,
  normalizeUpcomingEvents,
  sceneTagsFromRows,
  toPhotoRef,
  toVideoRef,
  venueChoicesFromRows,
} from './events.types';

// A full event as GET /api/events/<id> sends it (events_json.cpp): ids and
// times are numbers, a missing end / venue / series is "", the slug lists are
// real arrays.
const WIRE_EVENT = {
  id: 42,
  title: 'T4T Dance Party',
  description: 'Second Saturdays.',
  starts_at_us: 1793500000000000,
  ends_at_us: 1793510800000000,
  venue_id: 7,
  venue_name: 'The Cuff',
  venue_address: '1533 13th Ave, Seattle, WA 98122',
  neighborhood_slug: 'capitol-hill',
  location_text: '',
  url: 'https://example.org/t4t',
  cost_text: '10',
  category_slugs: ['dance', 'drag'],
  scene_tag_slugs: ['trans'],
  series_id: 3,
  series_slug: 't4t',
  series_title: 'T4T',
  origin: 'scanned',
  // CM3: the photo it shows (its own or one it borrows), and its video.
  photo: { table: 'series', id: 3 },
  video: { provider: 'youtube', id: 'dQw4w9WgXcQ' },
};

describe('events.types', () => {
  describe('CM3 photos, videos and galleries', () => {
    it('reads a photo reference only for a table that owns photos, with a real id', () => {
      expect(toPhotoRef({ table: 'events', id: 7 })).toEqual({ table: 'events', id: 7 });
      expect(toPhotoRef({ table: 'venues', id: '2' })).toEqual({ table: 'venues', id: 2 });
      expect(toPhotoRef(null)).toBeNull();
      expect(toPhotoRef({ table: 'persons', id: 1 })).toBeNull();
      expect(toPhotoRef({ table: 'events', id: 0 })).toBeNull();
      expect(toPhotoRef({ table: 'events', id: 1.5 })).toBeNull();
    });

    it('reads a video reference only for YouTube or Vimeo, with an id', () => {
      expect(toVideoRef({ provider: 'vimeo', id: '76979871' })).toEqual({
        provider: 'vimeo',
        id: '76979871',
      });
      expect(toVideoRef(null)).toBeNull();
      expect(toVideoRef({ provider: 'tiktok', id: '1' })).toBeNull();
      expect(toVideoRef({ provider: 'youtube', id: '' })).toBeNull();
    });

    it('reads a gallery in the order sent, dropping entries without an id', () => {
      expect(
        normalizeGallery([
          { id: 5, alt_text: 'The stage', caption: 'Doors at nine', credit: 'Photo: Sam' },
          { id: '2', alt_text: 'The bar' },
          { alt_text: 'No id' },
        ]),
      ).toEqual([
        { id: 5, alt_text: 'The stage', caption: 'Doors at nine', credit: 'Photo: Sam' },
        { id: 2, alt_text: 'The bar', caption: '', credit: '' },
      ]);
      expect(normalizeGallery(undefined)).toEqual([]);
    });

    it('reads an event page with its gallery, and a series page with its own', () => {
      const detail = normalizeEventDetail({
        ...WIRE_EVENT,
        gallery: [{ id: 1, alt_text: 'The floor' }],
      });
      expect(detail.photo).toEqual({ table: 'series', id: 3 });
      expect(detail.gallery).toEqual([{ id: 1, alt_text: 'The floor', caption: '', credit: '' }]);
      expect(normalizeEventDetail(WIRE_EVENT).gallery).toEqual([]);

      const series = normalizeEventSeriesDetail({
        series: { id: 3, title: 'T4T', photo: { table: 'venues', id: 7 }, video: null },
        upcoming: [],
        gallery: [{ id: 9, alt_text: 'Last month' }],
      });
      expect(series.series.photo).toEqual({ table: 'venues', id: 7 });
      expect(series.series.video).toBeNull();
      expect(series.gallery.map((photo) => photo.id)).toEqual([9]);
    });

    it('reads no photo and no video when an event names none', () => {
      const event = normalizeEvent({ id: 1, title: 'Bare', starts_at_us: 5 });
      expect(event.photo).toBeNull();
      expect(event.video).toBeNull();
    });
  });

  describe('normalizeEvent', () => {
    it('keeps a full event as it is', () => {
      expect(normalizeEvent(WIRE_EVENT)).toEqual({ ...WIRE_EVENT, adult: false });
    });

    it('maps the server\'s "" for "none" to null', () => {
      const event = normalizeEvent({ ...WIRE_EVENT, ends_at_us: '', venue_id: '', series_id: '' });
      expect(event.ends_at_us).toBeNull();
      expect(event.venue_id).toBeNull();
      expect(event.series_id).toBeNull();
    });

    it('defaults whatever is missing', () => {
      const event = normalizeEvent({ id: 1, title: 'Bare', starts_at_us: 5 });
      expect(event.category_slugs).toEqual([]);
      expect(event.scene_tag_slugs).toEqual([]);
      expect(event.description).toBe('');
      expect(event.venue_address).toBe('');
      expect(event.ends_at_us).toBeNull();
      expect(normalizeEvent(null).id).toBe(0);
    });

    it('coerces numbers sent as strings and keeps free text as text', () => {
      const event = normalizeEvent({ ...WIRE_EVENT, id: '42', starts_at_us: '1793500000000000' });
      expect(event.id).toBe(42);
      expect(event.starts_at_us).toBe(1793500000000000);
      expect(event.cost_text).toBe('10');
    });

    it("carries a curator's status and notes only when the server sent them", () => {
      expect('status' in normalizeEvent(WIRE_EVENT)).toBe(false);
      const preview = normalizeEvent({ ...WIRE_EVENT, status: 'pending', review_notes: '' });
      expect(preview.status).toBe('pending');
      expect(preview.review_notes).toBe('');
    });
  });

  it('unwraps the upcoming list and its served window', () => {
    const upcoming = normalizeUpcomingEvents({
      items: [WIRE_EVENT, { ...WIRE_EVENT, id: 43 }],
      from_us: 100,
      to_us: 200,
    });
    expect(upcoming.items.map((event) => event.id)).toEqual([42, 43]);
    expect(upcoming.from_us).toBe(100);
    expect(upcoming.to_us).toBe(200);
    expect(normalizeUpcomingEvents({}).items).toEqual([]);
  });

  it('unwraps a page of past events, whether there are more, and where the window starts', () => {
    const past = normalizePastEvents({ items: [WIRE_EVENT], has_more: true, since_us: 100 });
    expect(past.items.map((event) => event.id)).toEqual([42]);
    expect(past.has_more).toBe(true);
    expect(past.since_us).toBe(100);
    expect(normalizePastEvents({})).toEqual({
      items: [],
      has_more: false,
      since_us: 0,
      adult_hidden: false,
    });
  });

  it('reads the event settings, a missing or unusable one as its default', () => {
    expect(
      normalizeEventSettings({
        archived_events_visible_days: 90,
        events_show_past_by_default: true,
      }),
    ).toEqual({
      archived_events_visible_days: 90,
      events_show_past_by_default: true,
      adult_events_listed: false,
    });
    expect(normalizeEventSettings({})).toEqual({
      archived_events_visible_days: 365,
      events_show_past_by_default: false,
      adult_events_listed: false,
    });
    for (const days of [0, -5, 1.5, 'a year']) {
      expect(normalizeEventSettings({ archived_events_visible_days: days })).toEqual(
        expect.objectContaining({ archived_events_visible_days: 365 }),
      );
    }
    // Only a real true turns it on.
    expect(normalizeEventSettings({ events_show_past_by_default: 'true' })).toEqual(
      expect.objectContaining({ events_show_past_by_default: false }),
    );
  });

  it('unwraps the series list and a series page', () => {
    const wireSeries = {
      id: 3,
      title: 'T4T',
      slug: 't4t',
      description: '',
      cadence_text: 'Second Saturdays',
      url: '',
      venue_id: '',
      venue_name: '',
      neighborhood_slug: '',
      status: 'open',
      last_verified_at_us: '',
      category_slugs: ['dance'],
      scene_tag_slugs: ['trans'],
    };
    const list = normalizeEventSeriesList({ items: [wireSeries] });
    expect(list.items).toHaveLength(1);
    expect(list.adult_hidden).toBe(false);
    expect(list.items[0].venue_id).toBeNull();
    expect(list.items[0].last_verified_at_us).toBeNull();

    const detail = normalizeEventSeriesDetail({ series: wireSeries, upcoming: [WIRE_EVENT] });
    expect(detail.series.slug).toBe('t4t');
    expect(detail.upcoming.map((event) => event.id)).toEqual([42]);
    expect(normalizeEventSeriesDetail({ series: wireSeries }).upcoming).toEqual([]);
  });

  describe('vocabulary rows', () => {
    // The generic table read: columns sorted by name, every value a string,
    // booleans as Postgres "t" / "f".
    const categoryRows = {
      sortedColumnNames: ['description', 'display_name', 'enabled', 'id', 'slug', 'sort_order'],
      dataTable: [
        ['', 'Drag', 't', '2', 'drag', '20'],
        ['', 'Retired', 'f', '9', 'retired', '5'],
        ['', 'Bar & club nights', 't', '1', 'bar', '10'],
        ['', 'Also twenty', 't', '3', 'tie', '20'],
      ],
    };

    it('reads rows into records by column name', () => {
      expect(dataResultsToRecords(categoryRows)[0]).toEqual({
        description: '',
        display_name: 'Drag',
        enabled: 't',
        id: '2',
        slug: 'drag',
        sort_order: '20',
      });
    });

    it('keeps the enabled categories, in sort order then id', () => {
      expect(categoriesFromRows(categoryRows)).toEqual([
        { id: 1, slug: 'bar', display_name: 'Bar & club nights', description: '', sort_order: 10 },
        { id: 2, slug: 'drag', display_name: 'Drag', description: '', sort_order: 20 },
        { id: 3, slug: 'tie', display_name: 'Also twenty', description: '', sort_order: 20 },
      ]);
    });

    it('reads scene tags with their coverage and neighborhoods with their region', () => {
      const sceneTags = sceneTagsFromRows({
        sortedColumnNames: ['coverage', 'display_name', 'enabled', 'id', 'slug', 'sort_order'],
        dataTable: [
          ['link_out', 'Trans', 't', '10', 'trans', '100'],
          ['full', 'Bears', 't', '1', 'bear', '10'],
        ],
      });
      expect(sceneTags.map((tag) => [tag.slug, tag.coverage])).toEqual([
        ['bear', 'full'],
        ['trans', 'link_out'],
      ]);

      const neighborhoods = neighborhoodsFromRows({
        sortedColumnNames: ['display_name', 'enabled', 'id', 'region', 'slug', 'sort_order'],
        dataTable: [['Bellevue', 'true', '17', 'eastside', 'bellevue', '170']],
      });
      expect(neighborhoods).toEqual([
        { id: 17, slug: 'bellevue', display_name: 'Bellevue', region: 'eastside', sort_order: 170 },
      ]);
    });

    it('tolerates an empty reply', () => {
      expect(categoriesFromRows({ sortedColumnNames: [], dataTable: [] })).toEqual([]);
    });

    it('offers the open venues by name, for the submit form', () => {
      const venues = venueChoicesFromRows({
        sortedColumnNames: ['address', 'id', 'name', 'status'],
        dataTable: [
          ['1533 13th Ave', '7', 'The Cuff', 'open'],
          ['', '3', 'Driftwood Hall', 'closed'],
          ['900 Pike St', '9', 'Arcade Room', 'open'],
          ['', '4', 'Old Spot', 'moved'],
          ['', '5', 'No status yet', ''],
        ],
      });
      expect(venues).toEqual([
        { id: 9, name: 'Arcade Room', address: '900 Pike St' },
        { id: 5, name: 'No status yet', address: '' },
        { id: 7, name: 'The Cuff', address: '1533 13th Ave' },
      ]);
    });
  });

  describe('buildEventsQueryString', () => {
    it('is empty with nothing set', () => {
      expect(buildEventsQueryString({})).toBe('');
      expect(buildEventsQueryString({ category: '', venue_id: 0 })).toBe('');
    });

    it('writes the set fields in a fixed order', () => {
      expect(
        buildEventsQueryString({
          series_id: 3,
          scene: 'bear',
          to_us: 200,
          from_us: 100,
          category: 'drag',
          neighborhood: 'capitol-hill',
          venue_id: 7,
        }),
      ).toBe(
        '?from_us=100&to_us=200&category=drag&scene=bear&neighborhood=capitol-hill&venue_id=7&series_id=3',
      );
    });

    it('encodes what needs encoding', () => {
      expect(buildEventsQueryString({ category: 'a&b c' })).toBe('?category=a%26b%20c');
    });
  });

  describe('buildPastEventsQueryString', () => {
    it('writes the paging, then the filters; the first page has no offset', () => {
      expect(buildPastEventsQueryString({})).toBe('');
      expect(buildPastEventsQueryString({ offset: 0, limit: 20 })).toBe('?limit=20');
      expect(
        buildPastEventsQueryString({
          series_id: 3,
          scene: 'bear',
          offset: 40,
          limit: 20,
          category: 'drag',
          neighborhood: 'capitol-hill',
          venue_id: 7,
        }),
      ).toBe(
        '?offset=40&limit=20&category=drag&scene=bear&neighborhood=capitol-hill&venue_id=7&series_id=3',
      );
    });
  });

  // EV7.
  it('reads the 18+ marks, and gates anything 18+ when the reply leaves that out', () => {
    const adult = { ...WIRE_EVENT, adult: true };
    expect(normalizeEvent(WIRE_EVENT).adult).toBe(false);
    expect(normalizeEvent(adult).adult).toBe(true);
    expect(normalizeEventDetail({ ...adult, gated: true }).gated).toBe(true);
    expect(normalizeEventDetail({ ...adult, gated: false }).gated).toBe(false);
    expect(normalizeEventDetail(adult).gated).toBe(true);
    expect(normalizeEventDetail({ ...adult, is_public: false }).is_public).toBe(false);
    expect(normalizeEventDetail(adult).is_public).toBeUndefined();
    expect(normalizeEventDetail(WIRE_EVENT).gated).toBe(false);
    expect(normalizeUpcomingEvents({ items: [], adult_hidden: true }).adult_hidden).toBe(true);
    expect(normalizeUpcomingEvents({ items: [] }).adult_hidden).toBe(false);
  });
  // EV7.
  it('reads whether a series page is gated, from the reply or from the series', () => {
    const reply = (adult: boolean, gated?: boolean) =>
      normalizeEventSeriesDetail({ series: { id: 1, adult }, gated }).gated;
    expect(reply(true, false)).toBe(false);
    expect(reply(true, true)).toBe(true);
    expect(reply(false, true)).toBe(true);
    expect(reply(true)).toBe(true);
    expect(reply(false)).toBe(false);
  });

  it('reads what the server says about hidden, listed and chosen 18+ events', () => {
    expect(normalizePastEvents({ items: [], adult_hidden: true }).adult_hidden).toBe(true);
    expect(normalizeEventSeriesDetail({ series: {}, adult_hidden: true }).adult_hidden).toBe(true);
    expect(normalizeEventSeriesDetail({ series: {} }).adult_hidden).toBe(false);
    expect(normalizeEventSettings({ adult_events_listed: true }).adult_events_listed).toBe(true);
    expect(normalizeEventPreferences({ show_adult_events: true, available: true })).toEqual({
      show_adult_events: true,
      available: true,
    });
    expect(normalizeEventPreferences({})).toEqual({ show_adult_events: false, available: false });
  });
});

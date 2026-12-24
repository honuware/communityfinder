import { DataResults } from '@honuware/ui/access';

// The events domain as the server sends it (EV1 §5's endpoints, plus the
// vocabulary tables read through the framework's generic table read). Field
// names mirror the wire, so a payload and its type read the same. Times are
// `_us`: microseconds since the epoch, real UTC instants (EV1's time pin);
// core/utils/events-date.utils owns turning them into Pacific dates and times.
//
// The server's JSON has two quirks the normalize* functions below smooth over:
// a missing end / venue / series / verification time arrives as "" rather than
// null, and anything that might be absent is defaulted (`?? []`, `?? ''`), so
// pages never have to guard against a field that isn't there.

export type EventStatus = 'pending' | 'approved' | 'rejected' | 'archived';
export type EventOrigin = 'scanned' | 'manual' | 'user_submitted';
// A series' freshness (GD1 §5). closed / moved series are left out of the
// series index but keep their page.
export type FreshnessStatus = 'open' | 'seasonal' | 'unverified' | 'closed' | 'moved';
export type SceneCoverage = 'full' | 'link_out';
export type NeighborhoodRegion =
  'seattle-core' | 'seattle-north' | 'seattle-south' | 'eastside' | 'south-king';

// CM3: the photo an event or series shows, chosen by the server (OQ2): the
// event's own, else its series', else its venue's; a series' own, else its
// venue's. The client builds the address from it (EventPhotos.photoFor).
export type PhotoOwnerTable = 'events' | 'series' | 'venues';
export interface PhotoRef {
  table: PhotoOwnerTable;
  id: number;
}

// CM3: one embedded video, YouTube or Vimeo (OQ3). Only the id: the player's
// address is built from it, never from a stored link (core/utils/video-links).
export type VideoProvider = 'youtube' | 'vimeo';
export interface VideoRef {
  provider: VideoProvider;
  id: string;
}

// CM3: one gallery picture. Its photo is the `event_gallery_photos` row's own.
// The server lists only rows whose photo has been uploaded, in gallery order.
export interface GalleryPhoto {
  id: number;
  alt_text: string;
  caption: string;
  credit: string;
}

// A public event, approved or archived (GET /api/events/upcoming,
// /api/events/<id>, /api/event_series/<slug>). The slug lists are the EFFECTIVE
// ones: the event's own, or its series' when it has none.
export interface PublicEvent {
  id: number;
  title: string;
  description: string;
  starts_at_us: number;
  ends_at_us: number | null;
  venue_id: number | null;
  venue_name: string;
  // One line, e.g. "1533 13th Ave, Seattle, WA 98122"; '' without a venue.
  venue_address: string;
  // The venue's neighborhood; '' when there's no venue or it has none.
  neighborhood_slug: string;
  // Where it is when there's no venue ("Volunteer Park amphitheater").
  location_text: string;
  // The event's own page (the organizer's or venue's), not ours.
  url: string;
  cost_text: string;
  category_slugs: string[];
  scene_tag_slugs: string[];
  series_id: number | null;
  series_slug: string;
  series_title: string;
  origin: EventOrigin;
  // EV7: for people 18 and older, by its own mark or its series'.
  adult: boolean;
  // CM3: the photo it shows (its own, else its series', else its venue's)
  // and its video (its own, else its series'); null for none.
  photo: PhotoRef | null;
  video: VideoRef | null;
  // Only for a manage_events curator, who can preview an event that isn't
  // approved yet; absent for everyone else.
  status?: EventStatus;
  review_notes?: string;
}

// GET /api/events/<id>: the event plus its gallery (CM3): its own, else its
// series'. Only the detail read carries it, not the lists.
export interface EventDetail extends PublicEvent {
  gallery: GalleryPhoto[];
  // EV7: whether the page asks "18 or older?" first. The server decides: an
  // 18+ event, unless this member turned 18+ events on or a curator is
  // previewing it.
  gated: boolean;
  // Sent to a curator only: whether the public can open this page. An approved
  // 18+ event isn't public while the site lists none.
  is_public?: boolean;
}

// EV7: what counts as 18+, said beside every "18+" checkbox.
export const ADULT_MARK_HINT =
  "Nudity, sex, kink, or an adult venue's own event. A 21+ bar night or a drag show isn't 18+ by itself.";

// Whether the public can see it (EV4 OQ3): approved, or archived ("past and
// settled," still readable). No status means the server sent the public view,
// which only ever carries public events.
export function isPublicEvent(event: PublicEvent): boolean {
  return event.status === undefined || event.status === 'approved' || event.status === 'archived';
}

// GET /api/events/upcoming — the events plus the window the server actually
// served after clamping it, so a client paging through months knows where the
// next one starts.
export interface UpcomingEvents {
  items: PublicEvent[];
  from_us: number;
  to_us: number;
  // EV7: whether 18+ events that match were left out of `items`. Only that
  // there are some, never how many. False while the site lists none.
  adult_hidden: boolean;
}

// The upcoming list's query string. Every field is optional: no window means
// now → +42 days, and a missing filter means "not filtered". The ICS feed
// (/api/events/feed.ics) takes the same filter names, minus venue_id.
export interface UpcomingEventsQuery {
  from_us?: number;
  to_us?: number;
  category?: string;
  scene?: string;
  neighborhood?: string;
  venue_id?: number;
  series_id?: number;
  // 1 leaves out events that have ended, and doesn't count them in
  // `adult_hidden`.
  not_over?: 1;
}

// The server's window pins (EV1 behavior pin), for clients that page by month.
// A `from_us` can reach back as far as the past-events window (EV4 §10), and
// never less than the one-day look-back.
export const UPCOMING_DEFAULT_WINDOW_DAYS = 42;
export const UPCOMING_MAX_WINDOW_DAYS = 92;
export const UPCOMING_LOOK_BACK_DAYS = 1;
export const US_PER_DAY = 86_400 * 1_000_000;

// GET /api/events/past (EV4 §10.2) — public events that have started, newest
// first, a page at a time, back to the past-events window. `since_us` is where
// the window starts: an event that ended before it is hidden everywhere.
export interface PastEvents {
  items: PublicEvent[];
  has_more: boolean;
  since_us: number;
  // EV7: as on UpcomingEvents.
  adult_hidden: boolean;
}

// The past list's query string: paging plus the upcoming list's filters.
export interface PastEventsQuery {
  offset?: number;
  limit?: number;
  category?: string;
  scene?: string;
  neighborhood?: string;
  venue_id?: number;
  series_id?: number;
}

// The server's page sizes (EventHelper's kPastEvents*PageSize).
export const PAST_EVENTS_PAGE_SIZE = 20;
export const PAST_EVENTS_MAX_PAGE_SIZE = 50;

// GET /api/events/settings (EV4 §10.3): how long an event stays on the site
// after it ends, and whether the calendar shows past events until a visitor
// says otherwise.
export interface EventSettings {
  archived_events_visible_days: number;
  events_show_past_by_default: boolean;
  // EV7: whether the site lists 18+ events at all.
  adult_events_listed: boolean;
}

// GET /api/event_preferences (EV7): the signed-in member's own choice about
// 18+ events, and whether the site lists any, so whether it's offered.
export interface EventPreferences {
  show_adult_events: boolean;
  available: boolean;
}

export function normalizeEventPreferences(value: unknown): EventPreferences {
  const raw = asRaw(value);
  return {
    show_adult_events: raw['show_adult_events'] === true,
    available: raw['available'] === true,
  };
}

// The server's defaults, for when the settings can't be read.
export const DEFAULT_EVENT_SETTINGS: EventSettings = {
  archived_events_visible_days: 365,
  events_show_past_by_default: false,
  adult_events_listed: false,
};

// A recurring series (GET /api/event_series, /api/event_series/<slug>). The
// slug lists are the series' own, which its events inherit.
export interface EventSeries {
  id: number;
  title: string;
  slug: string;
  description: string;
  cadence_text: string;
  url: string;
  venue_id: number | null;
  venue_name: string;
  neighborhood_slug: string;
  status: FreshnessStatus;
  last_verified_at_us: number | null;
  category_slugs: string[];
  scene_tag_slugs: string[];
  // EV7: every event in it is 18+ too.
  adult: boolean;
  // CM3: its own photo, else its venue's; its own video. null for none.
  photo: PhotoRef | null;
  video: VideoRef | null;
}

// GET /api/event_series: the active series, by title.
export interface EventSeriesIndex {
  items: EventSeries[];
  // EV7: as on UpcomingEvents.
  adult_hidden: boolean;
}

// GET /api/event_series/<slug>: the series plus its upcoming approved events
// in the default window, and its own gallery (CM3).
export interface EventSeriesDetail {
  series: EventSeries;
  upcoming: PublicEvent[];
  // EV7: a plain series' 18+ dates were left out of `upcoming`.
  adult_hidden: boolean;
  gallery: GalleryPhoto[];
  // EV7: as on EventDetail.
  gated: boolean;
}

// The shared vocabularies (GD1 §1–§3). Read through the framework's generic
// table read, so they arrive as table rows; CommunityAccess returns only the
// enabled ones, in display order.
export interface Category {
  id: number;
  slug: string;
  display_name: string;
  description: string;
  sort_order: number;
}

export interface SceneTag {
  id: number;
  slug: string;
  display_name: string;
  description: string;
  // full = curated here; link_out = shared anchors here, the rest linked out.
  coverage: SceneCoverage;
  sort_order: number;
}

export interface Neighborhood {
  id: number;
  slug: string;
  display_name: string;
  region: NeighborhoodRegion;
  sort_order: number;
}

// A venue the submit form's type-ahead offers (EV3 §5.2), from the public
// venues table read.
export interface VenueChoice {
  id: number;
  name: string;
  address: string;
}

// ---- normalizers: wire JSON → the types above ----

type Raw = Record<string, unknown>;

function asRaw(value: unknown): Raw {
  return value !== null && typeof value === 'object' ? (value as Raw) : {};
}

function toNumber(value: unknown): number {
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed : 0;
}

// "" is the server's "none", like null and a missing field.
function toOptionalNumber(value: unknown): number | null {
  if (value === null || value === undefined || value === '') {
    return null;
  }
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed : null;
}

function toText(value: unknown): string {
  return value === null || value === undefined ? '' : String(value);
}

function toSlugs(value: unknown): string[] {
  return Array.isArray(value) ? value.map(String).filter((slug) => slug !== '') : [];
}

// Table rows carry booleans as Postgres text ("t" / "f").
function toBoolean(value: unknown): boolean {
  return value === true || value === 't' || value === 'true' || value === '1' || value === 1;
}

const PHOTO_OWNER_TABLES: readonly string[] = ['events', 'series', 'venues'];
const VIDEO_PROVIDERS: readonly string[] = ['youtube', 'vimeo'];

// {"table", "id"} → a PhotoRef; null, or anything else, is no photo.
export function toPhotoRef(value: unknown): PhotoRef | null {
  const raw = asRaw(value);
  const table = toText(raw['table']);
  const id = Number(raw['id']);
  return PHOTO_OWNER_TABLES.includes(table) && Number.isInteger(id) && id > 0
    ? { table: table as PhotoOwnerTable, id }
    : null;
}

// {"provider", "id"} → a VideoRef; null, an unknown provider or a blank id is
// no video. The id isn't checked here: video-links checks it before building
// a player's address from it.
export function toVideoRef(value: unknown): VideoRef | null {
  const raw = asRaw(value);
  const provider = toText(raw['provider']);
  const id = toText(raw['id']);
  return VIDEO_PROVIDERS.includes(provider) && id !== ''
    ? { provider: provider as VideoProvider, id }
    : null;
}

export function normalizeGallery(value: unknown): GalleryPhoto[] {
  return Array.isArray(value)
    ? value
        .map((entry) => {
          const raw = asRaw(entry);
          return {
            id: toNumber(raw['id']),
            alt_text: toText(raw['alt_text']),
            caption: toText(raw['caption']),
            credit: toText(raw['credit']),
          };
        })
        .filter((photo) => photo.id > 0)
    : [];
}

export function normalizeEvent(value: unknown): PublicEvent {
  const raw = asRaw(value);
  const event: PublicEvent = {
    id: toNumber(raw['id']),
    title: toText(raw['title']),
    description: toText(raw['description']),
    starts_at_us: toNumber(raw['starts_at_us']),
    ends_at_us: toOptionalNumber(raw['ends_at_us']),
    venue_id: toOptionalNumber(raw['venue_id']),
    venue_name: toText(raw['venue_name']),
    venue_address: toText(raw['venue_address']),
    neighborhood_slug: toText(raw['neighborhood_slug']),
    location_text: toText(raw['location_text']),
    url: toText(raw['url']),
    cost_text: toText(raw['cost_text']),
    category_slugs: toSlugs(raw['category_slugs']),
    scene_tag_slugs: toSlugs(raw['scene_tag_slugs']),
    series_id: toOptionalNumber(raw['series_id']),
    series_slug: toText(raw['series_slug']),
    series_title: toText(raw['series_title']),
    origin: toText(raw['origin']) as EventOrigin,
    adult: raw['adult'] === true,
    photo: toPhotoRef(raw['photo']),
    video: toVideoRef(raw['video']),
  };
  if (raw['status'] !== undefined) {
    event.status = toText(raw['status']) as EventStatus;
    event.review_notes = toText(raw['review_notes']);
  }
  return event;
}

// A reply that says nothing about the gate gets one on anything 18+, so the
// page never shows what it should have asked about.
function isGated(raw: Raw, adult: boolean): boolean {
  return raw['gated'] === undefined ? adult : raw['gated'] === true;
}

export function normalizeEventDetail(value: unknown): EventDetail {
  const raw = asRaw(value);
  const event = normalizeEvent(value);
  const detail: EventDetail = {
    ...event,
    gallery: normalizeGallery(raw['gallery']),
    gated: isGated(raw, event.adult),
  };
  if (typeof raw['is_public'] === 'boolean') {
    detail.is_public = raw['is_public'];
  }
  return detail;
}

export function normalizeEvents(value: unknown): PublicEvent[] {
  return Array.isArray(value) ? value.map(normalizeEvent) : [];
}

export function normalizeUpcomingEvents(value: unknown): UpcomingEvents {
  const raw = asRaw(value);
  return {
    items: normalizeEvents(raw['items']),
    from_us: toNumber(raw['from_us']),
    to_us: toNumber(raw['to_us']),
    adult_hidden: raw['adult_hidden'] === true,
  };
}

export function normalizePastEvents(value: unknown): PastEvents {
  const raw = asRaw(value);
  return {
    items: normalizeEvents(raw['items']),
    has_more: raw['has_more'] === true,
    since_us: toNumber(raw['since_us']),
    adult_hidden: raw['adult_hidden'] === true,
  };
}

// A missing or unusable setting reads as its default, as on the server.
export function normalizeEventSettings(value: unknown): EventSettings {
  const raw = asRaw(value);
  const days = Number(raw['archived_events_visible_days']);
  return {
    archived_events_visible_days:
      Number.isInteger(days) && days > 0
        ? days
        : DEFAULT_EVENT_SETTINGS.archived_events_visible_days,
    events_show_past_by_default: raw['events_show_past_by_default'] === true,
    adult_events_listed: raw['adult_events_listed'] === true,
  };
}

export function normalizeEventSeries(value: unknown): EventSeries {
  const raw = asRaw(value);
  return {
    id: toNumber(raw['id']),
    title: toText(raw['title']),
    slug: toText(raw['slug']),
    description: toText(raw['description']),
    cadence_text: toText(raw['cadence_text']),
    url: toText(raw['url']),
    venue_id: toOptionalNumber(raw['venue_id']),
    venue_name: toText(raw['venue_name']),
    neighborhood_slug: toText(raw['neighborhood_slug']),
    status: toText(raw['status']) as FreshnessStatus,
    last_verified_at_us: toOptionalNumber(raw['last_verified_at_us']),
    category_slugs: toSlugs(raw['category_slugs']),
    scene_tag_slugs: toSlugs(raw['scene_tag_slugs']),
    adult: raw['adult'] === true,
    photo: toPhotoRef(raw['photo']),
    video: toVideoRef(raw['video']),
  };
}

// GET /api/event_series → { items: [...], adult_hidden }.
export function normalizeEventSeriesList(value: unknown): EventSeriesIndex {
  const raw = asRaw(value);
  const items = raw['items'];
  return {
    items: Array.isArray(items) ? items.map(normalizeEventSeries) : [],
    adult_hidden: raw['adult_hidden'] === true,
  };
}

export function normalizeEventSeriesDetail(value: unknown): EventSeriesDetail {
  const raw = asRaw(value);
  const series = normalizeEventSeries(raw['series']);
  return {
    series,
    upcoming: normalizeEvents(raw['upcoming']),
    adult_hidden: raw['adult_hidden'] === true,
    gallery: normalizeGallery(raw['gallery']),
    gated: isGated(raw, series.adult),
  };
}

// The generic table read's { sortedColumnNames, dataTable } as one record per
// row, keyed by column name.
export function dataResultsToRecords(results: DataResults): Record<string, string>[] {
  const columns = results?.sortedColumnNames ?? [];
  return (results?.dataTable ?? []).map((row) => {
    const record: Record<string, string> = {};
    columns.forEach((column, index) => (record[column] = row[index] ?? ''));
    return record;
  });
}

// A vocabulary's rows → the enabled entries in display order (sort_order,
// then id — the server's own order for its pickers).
function enabledInDisplayOrder<T extends { id: number; sort_order: number }>(
  results: DataResults,
  normalize: (record: Record<string, string>) => T,
): T[] {
  return dataResultsToRecords(results)
    .filter((record) => toBoolean(record['enabled']))
    .map(normalize)
    .sort((a, b) => a.sort_order - b.sort_order || a.id - b.id);
}

export function categoriesFromRows(results: DataResults): Category[] {
  return enabledInDisplayOrder(results, (record) => ({
    id: toNumber(record['id']),
    slug: toText(record['slug']),
    display_name: toText(record['display_name']),
    description: toText(record['description']),
    sort_order: toNumber(record['sort_order']),
  }));
}

export function sceneTagsFromRows(results: DataResults): SceneTag[] {
  return enabledInDisplayOrder(results, (record) => ({
    id: toNumber(record['id']),
    slug: toText(record['slug']),
    display_name: toText(record['display_name']),
    description: toText(record['description']),
    coverage: toText(record['coverage']) as SceneCoverage,
    sort_order: toNumber(record['sort_order']),
  }));
}

export function neighborhoodsFromRows(results: DataResults): Neighborhood[] {
  return enabledInDisplayOrder(results, (record) => ({
    id: toNumber(record['id']),
    slug: toText(record['slug']),
    display_name: toText(record['display_name']),
    region: toText(record['region']) as NeighborhoodRegion,
    sort_order: toNumber(record['sort_order']),
  }));
}

// The venues table's rows → the venues a submitter can pick, by name. A
// closed or moved venue isn't offered.
export function venueChoicesFromRows(results: DataResults): VenueChoice[] {
  return dataResultsToRecords(results)
    .filter((record) => record['status'] !== 'closed' && record['status'] !== 'moved')
    .map((record) => ({
      id: toNumber(record['id']),
      name: toText(record['name']),
      address: toText(record['address']),
    }))
    .sort((a, b) => a.name.localeCompare(b.name) || a.id - b.id);
}

// "" or "?category=drag&…", in the order given, leaving out unset fields. 0
// counts as unset, as it does on the server.
function queryString(fields: ReadonlyArray<[string, string | number | undefined]>): string {
  const pairs = fields
    .filter(([, value]) => value !== undefined && value !== null && value !== '' && value !== 0)
    .map(([key, value]) => `${key}=${encodeURIComponent(String(value))}`);
  return pairs.length > 0 ? `?${pairs.join('&')}` : '';
}

// The upcoming list's query string.
export function buildEventsQueryString(query: UpcomingEventsQuery): string {
  return queryString([
    ['from_us', query.from_us],
    ['to_us', query.to_us],
    ['category', query.category],
    ['scene', query.scene],
    ['neighborhood', query.neighborhood],
    ['venue_id', query.venue_id],
    ['series_id', query.series_id],
    ['not_over', query.not_over],
  ]);
}

// The past list's query string.
export function buildPastEventsQueryString(query: PastEventsQuery): string {
  return queryString([
    ['offset', query.offset],
    ['limit', query.limit],
    ['category', query.category],
    ['scene', query.scene],
    ['neighborhood', query.neighborhood],
    ['venue_id', query.venue_id],
    ['series_id', query.series_id],
  ]);
}

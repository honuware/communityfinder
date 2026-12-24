import { ColumnDataInfo, TableSchema } from '@honuware/ui/access';
import { MockRow } from '@honuware/ui/testing';
import { GuideLink } from '../types/guide.types';
import { EventsMockData } from './events-mock-data';
import { buildGuideMockData } from './guide-mock-data';

// AD1: the tables the curator editors (/admin/edit) read and write, as the
// offline (mock) generic CRUD store holds them, with the server's columns
// (db_schema), so the editors round-trip with no server. The rows come from the
// demo datasets the public pages show: the events data's vocabularies, venues
// and series, and the guide data's profiles, organizations, places, services,
// pages and links. A venue profile is seeded only for a venue the events data
// has.

function column(name: string, type: string, extra: Partial<ColumnDataInfo> = {}): ColumnDataInfo {
  return {
    column_name: name,
    type,
    primary_key: name === 'id',
    unique: false,
    nullable: false,
    ...extra,
  };
}

function table(
  name: string,
  friendlyName: string,
  columns: ColumnDataInfo[],
  foreignKeys: TableSchema['foreign_keys'] = [],
): TableSchema {
  return {
    table_name: name,
    table_friendly_name: friendlyName,
    description: '',
    primary_key: 'id',
    foreign_keys: foreignKeys,
    columns: [
      column('id', 'BIGSERIAL', { readonly: true }),
      ...columns,
      column('created_us', 'BIGINT', { readonly: true }),
      column('updated_us', 'BIGINT', { readonly: true }),
    ],
  };
}

const text = (name: string) => column(name, 'VARCHAR');
const nullableNumber = (name: string) => column(name, 'BIGINT', { nullable: true });
const number = (name: string) => column(name, 'BIGINT');
const bool = (name: string) => column(name, 'BOOLEAN');
const FRESHNESS = [text('status'), nullableNumber('last_verified_at_us'), text('volatility_tier')];

function references(columnName: string, parent: string) {
  return { column_name: columnName, parent_table_name: parent, parent_column_name: 'id' };
}

function assignments(
  name: string,
  friendlyName: string,
  owner: string,
  ownerTable: string,
  tag: string,
) {
  return table(
    name,
    friendlyName,
    [number(owner), number(tag)],
    [references(owner, ownerTable), references(tag, tag === 'category_id' ? 'categories' : 'scene_tags')],
  );
}

// Venues and series in full: EVENTS_CRUD_MOCK_TABLES' event editor reads only
// their names, and these replace them in the mock schema.
export const CURATION_CRUD_MOCK_TABLES: TableSchema[] = [
  table('categories', 'Categories', [
    text('slug'),
    text('display_name'),
    text('description'),
    number('sort_order'),
    bool('enabled'),
  ]),
  table('scene_tags', 'Scene Tags', [
    text('slug'),
    text('display_name'),
    text('description'),
    text('coverage'),
    number('sort_order'),
    bool('enabled'),
  ]),
  table('neighborhoods', 'Neighborhoods', [
    text('slug'),
    text('display_name'),
    text('region'),
    number('sort_order'),
    bool('enabled'),
  ]),
  table(
    'venues',
    'Venues',
    [
      text('name'),
      text('description'),
      text('address'),
      text('city'),
      text('state'),
      text('zip'),
      text('url'),
      column('latitude', 'DOUBLE', { nullable: true }),
      column('longitude', 'DOUBLE', { nullable: true }),
      nullableNumber('neighborhood_id'),
      ...FRESHNESS,
    ],
    [references('neighborhood_id', 'neighborhoods')],
  ),
  table(
    'event_sources',
    'Event Sources',
    [
      text('name'),
      text('url'),
      text('kind'),
      nullableNumber('venue_id'),
      bool('enabled'),
      bool('default_adult'),
      text('scan_hints'),
      text('volatility_tier'),
      column('last_scanned_at_us', 'BIGINT', { nullable: true, readonly: true }),
      text('notes'),
    ],
    [references('venue_id', 'venues')],
  ),
  table(
    'series',
    'Series',
    [
      text('title'),
      text('slug'),
      text('description'),
      text('cadence_text'),
      text('url'),
      text('video_url'),
      bool('adult'),
      nullableNumber('venue_id'),
      ...FRESHNESS,
    ],
    [references('venue_id', 'venues')],
  ),
  assignments(
    'series_category_assignments',
    'Series Categories',
    'series_id',
    'series',
    'category_id',
  ),
  assignments(
    'series_scene_tag_assignments',
    'Series Scene Tags',
    'series_id',
    'series',
    'scene_tag_id',
  ),
  table(
    'venue_profiles',
    'Venue Profiles',
    [
      number('venue_id'),
      text('slug'),
      text('crowd_vibe'),
      column('price_band', 'VARCHAR', { nullable: true }),
      bool('adult'),
      text('closure_note'),
      nullableNumber('last_verified_at_us'),
      text('volatility_tier'),
    ],
    [references('venue_id', 'venues')],
  ),
  table(
    'organizations',
    'Organizations',
    [
      text('name'),
      text('slug'),
      text('org_kind'),
      text('description'),
      text('url'),
      text('meeting_cadence_text'),
      nullableNumber('neighborhood_id'),
      bool('adult'),
      text('closure_note'),
      ...FRESHNESS,
    ],
    [references('neighborhood_id', 'neighborhoods')],
  ),
  table(
    'places',
    'Places',
    [
      text('name'),
      text('slug'),
      text('place_kind'),
      text('description'),
      text('address_text'),
      nullableNumber('neighborhood_id'),
      bool('adult'),
      ...FRESHNESS,
    ],
    [references('neighborhood_id', 'neighborhoods')],
  ),
  table(
    'service_listings',
    'Service Listings',
    [
      text('name'),
      text('slug'),
      text('service_kind'),
      text('description'),
      text('url'),
      text('phone'),
      text('address_text'),
      nullableNumber('neighborhood_id'),
      bool('is_health'),
      ...FRESHNESS,
    ],
    [references('neighborhood_id', 'neighborhoods')],
  ),
  table('guide_pages', 'Guide Pages', [
    text('title'),
    text('slug'),
    text('section'),
    text('body_markdown'),
    bool('adult'),
    bool('draft'),
    nullableNumber('publish_at_us'),
    ...FRESHNESS,
  ]),
  assignments(
    'venue_profile_scene_tag_assignments',
    'Venue Profile Scenes',
    'venue_profile_id',
    'venue_profiles',
    'scene_tag_id',
  ),
  assignments(
    'organization_scene_tag_assignments',
    'Organization Scenes',
    'organization_id',
    'organizations',
    'scene_tag_id',
  ),
  assignments('place_scene_tag_assignments', 'Place Scenes', 'place_id', 'places', 'scene_tag_id'),
  assignments(
    'guide_page_scene_tag_assignments',
    'Guide Page Scenes',
    'guide_page_id',
    'guide_pages',
    'scene_tag_id',
  ),
  table('guide_links', 'Guide Links', [
    text('label'),
    text('url'),
    text('platform'),
    number('sort_order'),
    nullableNumber('venue_profile_id'),
    nullableNumber('organization_id'),
    nullableNumber('place_id'),
    nullableNumber('scene_tag_id'),
  ]),
];

export const CURATION_CRUD_MOCK_DISPLAY_TEMPLATES: Record<string, string> = {
  categories: '{display_name}',
  scene_tags: '{display_name}',
  neighborhoods: '{display_name}',
  event_sources: '{name}',
  venue_profiles: '{slug}',
  organizations: '{name}',
  places: '{name}',
  service_listings: '{name}',
  guide_pages: '{title}',
};

const STAMPS = { created_us: '0', updated_us: '0' };

function optional(value: number | null | undefined): string {
  return value === null || value === undefined ? '' : String(value);
}

function flag(value: boolean): string {
  return value ? 't' : 'f';
}

// The rows, from the events data (ids as the public pages know them) and the
// guide data as of `now`.
export function buildCurationCrudSeedRows(
  data: EventsMockData,
  now: number,
): Record<string, MockRow[]> {
  const guide = buildGuideMockData(now);
  const neighborhoodIds = new Map(data.neighborhoods.map((row) => [row.slug, row.id]));
  const sceneIds = new Map(data.sceneTags.map((row) => [row.slug, row.id]));
  const categoryIds = new Map(data.categories.map((row) => [row.slug, row.id]));
  const neighborhoodOf = (slug: string) => optional(neighborhoodIds.get(slug));
  const venueIds = new Set(data.venues.map((venue) => venue.id));

  const rows: Record<string, MockRow[]> = {
    categories: data.categories.map((row) => ({
      id: String(row.id),
      slug: row.slug,
      display_name: row.display_name,
      description: row.description,
      sort_order: String(row.sort_order),
      enabled: 't',
      ...STAMPS,
    })),
    scene_tags: data.sceneTags.map((row) => ({
      id: String(row.id),
      slug: row.slug,
      display_name: row.display_name,
      description: row.description,
      coverage: row.coverage,
      sort_order: String(row.sort_order),
      enabled: 't',
      ...STAMPS,
    })),
    neighborhoods: data.neighborhoods.map((row) => ({
      id: String(row.id),
      slug: row.slug,
      display_name: row.display_name,
      region: row.region,
      sort_order: String(row.sort_order),
      enabled: 't',
      ...STAMPS,
    })),
    venues: data.venues.map((venue) => ({
      id: String(venue.id),
      name: venue.name,
      description: '',
      address: venue.address,
      city: '',
      state: '',
      zip: '',
      url: '',
      latitude: '',
      longitude: '',
      neighborhood_id: neighborhoodOf(venue.neighborhoodSlug),
      status: 'open',
      last_verified_at_us: '',
      volatility_tier: 'monthly',
      ...STAMPS,
    })),
    event_sources: [
      {
        id: '1',
        name: 'The Lantern Room calendar',
        url: 'https://example.org/lantern-room/calendar.ics',
        kind: 'ics_feed',
        venue_id: '1',
        enabled: 't',
        default_adult: 'f',
        scan_hints: '',
        volatility_tier: 'weekly',
        last_scanned_at_us: '',
        notes: '',
        ...STAMPS,
      },
    ],
    series: data.series.map((series) => ({
      id: String(series.id),
      title: series.title,
      slug: series.slug,
      description: series.description,
      cadence_text: series.cadence_text,
      url: series.url,
      video_url: '',
      adult: flag(series.adult),
      venue_id: optional(series.venue_id),
      status: series.status,
      last_verified_at_us: optional(series.last_verified_at_us),
      volatility_tier: 'monthly',
      ...STAMPS,
    })),
    series_category_assignments: [],
    series_scene_tag_assignments: [],
    venue_profiles: [],
    organizations: [],
    places: [],
    service_listings: [],
    guide_pages: [],
    venue_profile_scene_tag_assignments: [],
    organization_scene_tag_assignments: [],
    place_scene_tag_assignments: [],
    guide_page_scene_tag_assignments: [],
    guide_links: [],
  };

  const add = (tableName: string, row: MockRow) =>
    rows[tableName].push({ id: String(rows[tableName].length + 1), ...row });
  const tag = (tableName: string, owner: string, ownerId: number, slugs: string[]) => {
    for (const slug of slugs) {
      const id = sceneIds.get(slug);
      if (id !== undefined) add(tableName, { [owner]: String(ownerId), scene_tag_id: String(id) });
    }
  };
  const link = (owner: string, ownerId: number, links: GuideLink[]) =>
    links.forEach((each, index) =>
      add('guide_links', {
        label: each.label,
        url: each.url,
        platform: each.platform,
        sort_order: String((index + 1) * 10),
        venue_profile_id: '',
        organization_id: '',
        place_id: '',
        scene_tag_id: '',
        [owner]: String(ownerId),
        ...STAMPS,
      }),
    );

  for (const series of data.series) {
    for (const slug of series.category_slugs) {
      const id = categoryIds.get(slug);
      if (id !== undefined) {
        add('series_category_assignments', {
          series_id: String(series.id),
          category_id: String(id),
        });
      }
    }
    tag('series_scene_tag_assignments', 'series_id', series.id, series.scene_tag_slugs);
  }

  for (const { venue, links } of guide.venues.filter(({ venue }) => venueIds.has(venue.venue_id))) {
    rows['venue_profiles'].push({
      id: String(venue.profile_id),
      venue_id: String(venue.venue_id),
      slug: venue.slug,
      crowd_vibe: venue.crowd_vibe,
      price_band: venue.price_band,
      adult: flag(venue.adult),
      closure_note: venue.closure_note,
      last_verified_at_us: '',
      volatility_tier: 'quarterly',
      ...STAMPS,
    });
    tag(
      'venue_profile_scene_tag_assignments',
      'venue_profile_id',
      venue.profile_id,
      venue.scene_tag_slugs,
    );
    link('venue_profile_id', venue.profile_id, links);
  }

  for (const { organization, links } of guide.organizations) {
    rows['organizations'].push({
      id: String(organization.id),
      name: organization.name,
      slug: organization.slug,
      org_kind: organization.org_kind,
      description: organization.description,
      url: organization.url,
      meeting_cadence_text: organization.meeting_cadence_text,
      neighborhood_id: neighborhoodOf(organization.neighborhood_slug),
      adult: flag(organization.adult),
      closure_note: organization.closure_note,
      status: organization.status,
      last_verified_at_us: optional(organization.last_verified_at_us),
      volatility_tier: 'annual',
      ...STAMPS,
    });
    tag(
      'organization_scene_tag_assignments',
      'organization_id',
      organization.id,
      organization.scene_tag_slugs,
    );
    link('organization_id', organization.id, links);
  }

  for (const { place, links } of guide.places) {
    rows['places'].push({
      id: String(place.id),
      name: place.name,
      slug: place.slug,
      place_kind: place.place_kind,
      description: place.description,
      address_text: place.address_text,
      neighborhood_id: neighborhoodOf(place.neighborhood_slug),
      adult: flag(place.adult),
      status: place.status,
      last_verified_at_us: optional(place.last_verified_at_us),
      volatility_tier: 'quarterly',
      ...STAMPS,
    });
    tag('place_scene_tag_assignments', 'place_id', place.id, place.scene_tag_slugs);
    link('place_id', place.id, links);
  }

  for (const service of guide.services) {
    rows['service_listings'].push({
      id: String(service.id),
      name: service.name,
      slug: service.slug,
      service_kind: service.service_kind,
      description: service.description,
      url: service.url,
      phone: service.phone,
      address_text: service.address_text,
      neighborhood_id: neighborhoodOf(service.neighborhood_slug),
      is_health: flag(service.is_health),
      status: service.status,
      last_verified_at_us: optional(service.last_verified_at_us),
      volatility_tier: 'semiannual',
      ...STAMPS,
    });
  }

  for (const page of guide.pages) {
    rows['guide_pages'].push({
      id: String(page.id),
      title: page.title,
      slug: page.slug,
      section: page.section,
      body_markdown: page.body_markdown,
      adult: flag(page.adult),
      draft: flag(page.draft),
      publish_at_us: optional(page.publish_at_us),
      status: page.status,
      last_verified_at_us: optional(page.last_verified_at_us),
      volatility_tier: 'annual',
      ...STAMPS,
    });
    tag('guide_page_scene_tag_assignments', 'guide_page_id', page.id, page.scene_tag_slugs);
  }

  for (const { scene, links } of guide.scenes) {
    const id = sceneIds.get(scene.slug);
    if (id !== undefined) link('scene_tag_id', id, links);
  }

  return rows;
}

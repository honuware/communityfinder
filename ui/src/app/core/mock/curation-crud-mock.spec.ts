import { pacificWallClockToUs } from '../utils/events-date.utils';
import { buildCurationCrudSeedRows, CURATION_CRUD_MOCK_TABLES } from './curation-crud-mock';
import { buildEventsMockData } from './events-mock-data';
import { buildGuideMockData } from './guide-mock-data';

// Wed Aug 12, 2026, 3:00 PM Pacific.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

describe('buildCurationCrudSeedRows (AD1)', () => {
  const data = buildEventsMockData(NOW_US);
  const rows = buildCurationCrudSeedRows(data, NOW_US);
  const ids = (table: string) => new Set(rows[table].map((row) => row['id']));

  // The mock store returns only a table's schema columns, so a seeded column
  // the schema lacks would vanish without a word.
  it("seeds every curation table, with only the table's columns", () => {
    expect(Object.keys(rows).sort()).toEqual(
      CURATION_CRUD_MOCK_TABLES.map((table) => table.table_name).sort(),
    );
    for (const table of CURATION_CRUD_MOCK_TABLES) {
      const columns = table.columns.map((column) => column.column_name);
      for (const row of rows[table.table_name]) {
        expect(columns, table.table_name).toEqual(expect.arrayContaining(Object.keys(row)));
      }
    }
  });

  it('gives each table unique ids', () => {
    for (const [table, tableRows] of Object.entries(rows)) {
      expect(ids(table).size, table).toBe(tableRows.length);
    }
  });

  it('keeps the ids the public pages use', () => {
    expect(rows['venues'].map((row) => row['id'])).toEqual(
      data.venues.map((venue) => String(venue.id)),
    );
    expect(rows['series'].find((row) => row['id'] === '11')).toMatchObject({
      title: 'Bear Happy Hour',
      slug: 'bear-happy-hour',
      venue_id: '1',
    });
  });

  it("tags a series with its categories and scenes, by the lists' ids", () => {
    const of = (table: string, column: string) =>
      rows[table].filter((row) => row['series_id'] === '11').map((row) => row[column]);
    const bar = data.categories.find((row) => row.slug === 'bar')!;
    const bear = data.sceneTags.find((row) => row.slug === 'bear')!;
    expect(of('series_category_assignments', 'category_id')).toEqual([String(bar.id)]);
    expect(of('series_scene_tag_assignments', 'scene_tag_id')).toEqual([String(bear.id)]);
  });

  it('gives a profile only to a venue the events data has', () => {
    const venueIds = ids('venues');
    expect(rows['venue_profiles'].length).toBeGreaterThan(0);
    for (const profile of rows['venue_profiles']) {
      expect(venueIds).toContain(profile['venue_id']);
    }
    // Every other guide owner comes across whole.
    const guide = buildGuideMockData(NOW_US);
    expect(rows['organizations'].length).toBe(guide.organizations.length);
    expect(rows['places'].length).toBe(guide.places.length);
    expect(rows['service_listings'].length).toBe(guide.services.length);
    expect(rows['guide_pages'].length).toBe(guide.pages.length);
  });

  it('points each link at exactly one owner that exists', () => {
    const owners: Record<string, Set<string>> = {
      venue_profile_id: ids('venue_profiles'),
      organization_id: ids('organizations'),
      place_id: ids('places'),
      scene_tag_id: ids('scene_tags'),
    };
    expect(rows['guide_links'].length).toBeGreaterThan(0);
    for (const link of rows['guide_links']) {
      const set = Object.keys(owners).filter((column) => link[column] !== '');
      expect(set, link['label']).toHaveLength(1);
      expect(owners[set[0]]).toContain(link[set[0]]);
    }
  });

  // EV7.
  it('carries the 18+ marks: an event’s, a series’, and a source’s default', () => {
    const marked = buildCurationCrudSeedRows(
      { ...data, series: data.series.map((row) => ({ ...row, adult: row.id === 11 })) },
      NOW_US,
    );
    for (const row of marked['series']) {
      expect(row['adult'], row['title']).toBe(row['id'] === '11' ? 't' : 'f');
    }
    expect(rows['event_sources'].length).toBeGreaterThan(0);
    expect(rows['event_sources'].every((row) => row['default_adult'] === 'f')).toBe(true);
    for (const [table, column] of [
      ['series', 'adult'],
      ['event_sources', 'default_adult'],
    ]) {
      const schema = CURATION_CRUD_MOCK_TABLES.find((entry) => entry.table_name === table)!;
      expect(schema.columns.map((entry) => entry.column_name)).toContain(column);
    }
  });

  it('stores booleans as Postgres reads them back', () => {
    for (const row of rows['guide_pages']) {
      expect(['t', 'f']).toContain(row['draft']);
      expect(['t', 'f']).toContain(row['adult']);
    }
    expect(rows['categories'].every((row) => row['enabled'] === 't')).toBe(true);
  });
});

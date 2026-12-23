import { AuthData } from '@honuware/ui/auth';
import { CURATION_CRUD_MOCK_TABLES } from '../../../core/mock/curation-crud-mock';
import { EVENTS_CRUD_MOCK_TABLES } from '../../../core/mock/events-crud-mock';
import { pacificWallClockToUs } from '../../../core/utils/events-date.utils';
import {
  canCurate,
  changedColumns,
  CURATION_GROUPS,
  CURATION_KINDS,
  curationKind,
  DATE_SUFFIX,
  editPath,
  followedCadence,
  formValueFromRow,
  groupKinds,
  isSlug,
  newFormValue,
  publication,
  rowForInsert,
  rowFromFormValue,
  slugify,
  TIME_SUFFIX,
  withoutAccents,
} from './curation-kinds';

const ADMIN = { isAuth: true, personId: 1, isAdmin: true, permissions: [] } as unknown as AuthData;
const EVENTS = {
  isAuth: true,
  personId: 4,
  isAdmin: false,
  permissions: ['manage_events'],
} as unknown as AuthData;
const GUIDE = {
  isAuth: true,
  personId: 5,
  isAdmin: false,
  permissions: ['manage_guide'],
} as unknown as AuthData;
const DEVELOPER = {
  isAuth: true,
  personId: 6,
  isAdmin: false,
  permissions: ['manage_data'],
} as unknown as AuthData;

const kind = (key: string) => curationKind(key)!;

describe('CURATION_KINDS', () => {
  it('names each kind once, and puts every kind in a group', () => {
    const keys = CURATION_KINDS.map((each) => each.key);
    expect(new Set(keys).size).toBe(keys.length);
    expect(Object.values(CURATION_GROUPS).flat().sort()).toEqual([...keys].sort());
    for (const each of CURATION_KINDS) {
      expect(CURATION_GROUPS[each.group]).toContain(each.key);
    }
  });

  // The mock mirrors the server's db_schema, so a field naming a column the
  // table doesn't have would fail every save.
  it('edits only columns the table has, and never its id or stamps', () => {
    for (const each of CURATION_KINDS) {
      const table = CURATION_CRUD_MOCK_TABLES.find((t) => t.table_name === each.table);
      expect(table, each.table).toBeDefined();
      const columns = table!.columns.map((column) => column.column_name);
      for (const field of each.fields) {
        expect(columns, `${each.key}.${field.column}`).toContain(field.column);
        expect(['id', 'created_us', 'updated_us']).not.toContain(field.column);
      }
      if (each.verifiedColumn) expect(columns).toContain(each.verifiedColumn);
      if (each.statusColumn) expect(columns).toContain(each.statusColumn);
      for (const tags of each.tags ?? []) {
        const junction = CURATION_CRUD_MOCK_TABLES.find((t) => t.table_name === tags.table);
        expect(
          junction?.columns.map((c) => c.column_name),
          tags.table,
        ).toEqual(expect.arrayContaining([tags.ownerColumn, tags.tagColumn]));
      }
    }
  });

  // Each dependent is a real foreign key to the kind's table (the mocks mirror
  // db_schema), so the count before a delete reads the rows that would cascade.
  it('names as dependents only foreign keys that point at the kind', () => {
    const tables = [...CURATION_CRUD_MOCK_TABLES, ...EVENTS_CRUD_MOCK_TABLES];
    for (const each of CURATION_KINDS) {
      for (const dependent of each.dependents ?? []) {
        const table = tables.find((t) => t.table_name === dependent.table);
        expect(table, `${each.key} → ${dependent.table}`).toBeDefined();
        expect(
          table!.foreign_keys.some(
            (key) => key.column_name === dependent.column && key.parent_table_name === each.table,
          ),
          `${dependent.table}.${dependent.column} → ${each.table}`,
        ).toBe(true);
      }
    }
  });

  // The server's UNIQUE constraints, checked before a save.
  it("marks every slug unique, and a profile's venue", () => {
    for (const each of CURATION_KINDS) {
      const slug = each.fields.find((field) => field.column === 'slug');
      if (slug) expect(slug.unique, each.key).toBe(true);
    }
    expect(kind('venue-profiles').fields.find((f) => f.column === 'venue_id')?.unique).toBe(true);
  });

  it("edits a scene's links apart from the scene: links only, its fields read-only", () => {
    const links = kind('scene-links');
    expect(links).toMatchObject({ table: 'scene_tags', linksColumn: 'scene_tag_id', linksOnly: true });
    expect(links.fields.every((field) => field.readOnly)).toBe(true);
    expect(kind('scene-tags').linksColumn).toBeUndefined();
  });

  it('gives every choice field a list holding its initial value', () => {
    for (const each of CURATION_KINDS) {
      for (const field of each.fields.filter((f) => f.type === 'choice')) {
        expect(field.choices?.length, `${each.key}.${field.column}`).toBeGreaterThan(0);
        if (field.initial !== undefined) {
          expect(field.choices!.map((choice) => choice.value)).toContain(field.initial);
        }
      }
    }
  });
});

describe('who may curate what (the server table grants)', () => {
  it('gives events curators the events kinds and venues, guide curators the guide and venues', () => {
    const reach = (authData: AuthData) =>
      CURATION_KINDS.filter((each) => canCurate(authData, each.audience)).map((each) => each.key);
    expect(reach(EVENTS)).toEqual([
      'venues',
      'series',
      'categories',
      'scene-tags',
      'neighborhoods',
      'event-sources',
    ]);
    expect(reach(GUIDE)).toEqual([
      'venues',
      'guide-pages',
      'venue-profiles',
      'organizations',
      'places',
      'services',
      'scene-links',
    ]);
    expect(reach(ADMIN)).toEqual(CURATION_KINDS.map((each) => each.key));
    // Manage Data's permission is no curator's.
    expect(reach(DEVELOPER)).toEqual([]);
    expect(reach({ isAuth: false })).toEqual([]);
  });

  it("lists a group's tabs the person may open, in order", () => {
    expect(groupKinds('lists', EVENTS).map((each) => each.plural)).toEqual([
      'Categories',
      'Scenes',
      'Neighborhoods',
    ]);
    expect(groupKinds('lists', GUIDE)).toEqual([]);
    expect(groupKinds('guide', GUIDE).map((each) => each.plural)).toEqual([
      'Pages',
      'Venue profiles',
      'Organizations',
      'Places',
      'Services',
      'Scene links',
    ]);
  });

  it('finds a kind by its route key, and builds its paths', () => {
    expect(curationKind('scene-tags')?.table).toBe('scene_tags');
    expect(curationKind('people')).toBeNull();
    expect(curationKind(null)).toBeNull();
    expect(editPath(kind('services'))).toBe('/admin/edit/services');
    expect(editPath(kind('services'), '601')).toBe('/admin/edit/services/601');
  });
});

describe('form values and rows', () => {
  it("starts a new record with the columns' defaults", () => {
    expect(newFormValue(kind('venues'))).toMatchObject({
      name: '',
      status: 'open',
      volatility_tier: 'monthly',
      neighborhood_id: '',
    });
    expect(newFormValue(kind('categories'))).toMatchObject({ sort_order: '0', enabled: true });
    expect(newFormValue(kind('services'))).toMatchObject({
      is_health: true,
      volatility_tier: 'semiannual',
    });
    expect(newFormValue(kind('guide-pages'))).toMatchObject({
      draft: true,
      ['publish_at_us' + DATE_SUFFIX]: '',
      ['publish_at_us' + TIME_SUFFIX]: '',
    });
  });

  it('reads Postgres booleans, and an instant as a Seattle date and time', () => {
    const publishAt = pacificWallClockToUs(2026, 12, 18, 21, 30);
    const value = formValueFromRow(kind('guide-pages'), {
      title: 'Bears 101',
      draft: 'f',
      adult: 't',
      publish_at_us: String(publishAt),
    });
    expect(value).toMatchObject({
      title: 'Bears 101',
      draft: false,
      adult: true,
      ['publish_at_us' + DATE_SUFFIX]: '2026-12-18',
      ['publish_at_us' + TIME_SUFFIX]: '21:30',
    });
  });

  it('writes the form back as column text, trimmed', () => {
    const page = kind('guide-pages');
    const value = {
      ...newFormValue(page),
      title: '  Bears 101 ',
      slug: 'bears-101',
      section: 'scenes',
      draft: false,
      ['publish_at_us' + DATE_SUFFIX]: '2026-12-18',
      ['publish_at_us' + TIME_SUFFIX]: '21:30',
    };
    const result = rowFromFormValue(page, value);
    expect(result).toEqual({
      ok: true,
      row: expect.objectContaining({
        title: 'Bears 101',
        draft: 'false',
        adult: 'false',
        publish_at_us: String(pacificWallClockToUs(2026, 12, 18, 21, 30)),
      }),
    });
  });

  it('says what keeps a record from saving', () => {
    const venue = kind('venues');
    expect(rowFromFormValue(venue, newFormValue(venue))).toEqual({
      ok: false,
      error: 'Fill in Name.',
    });
    expect(
      rowFromFormValue(venue, { ...newFormValue(venue), name: 'The Cuff', latitude: 'north' }),
    ).toEqual({ ok: false, error: 'Latitude must be a number, like 47.6145.' });
    const category = kind('categories');
    expect(
      rowFromFormValue(category, {
        ...newFormValue(category),
        display_name: 'Bar',
        slug: 'bar',
        sort_order: '1.5',
      }),
    ).toEqual({ ok: false, error: 'Sort order must be a whole number.' });
    expect(
      rowFromFormValue(category, {
        ...newFormValue(category),
        display_name: 'Bar',
        slug: 'Bar Night',
      }),
    ).toEqual({
      ok: false,
      error: 'The slug may hold only lower case letters, digits and single hyphens, like the-cuff.',
    });
    const page = kind('guide-pages');
    expect(
      rowFromFormValue(page, {
        ...newFormValue(page),
        title: 'Bears 101',
        slug: 'bears-101',
        section: 'scenes',
        ['publish_at_us' + DATE_SUFFIX]: '2026-12-18',
      }),
    ).toEqual({ ok: false, error: 'Give Goes public both a date and a time.' });
  });

  it('leaves the scanner’s read-only stamp out of a save', () => {
    const sources = kind('event-sources');
    const result = rowFromFormValue(sources, {
      ...newFormValue(sources),
      name: 'Lantern calendar',
      url: 'https://example.org/cal.ics',
      kind: 'ics_feed',
    });
    expect(result.ok && 'last_scanned_at_us' in result.row).toBe(false);
  });

  it('leaves blank number columns out of an insert, so they take their defaults', () => {
    const venue = kind('venues');
    const result = rowFromFormValue(venue, { ...newFormValue(venue), name: 'The Cuff' });
    expect(result.ok).toBe(true);
    const insert = rowForInsert(venue, result.ok ? result.row : {});
    expect(insert).toMatchObject({ name: 'The Cuff', status: 'open' });
    expect(insert).not.toHaveProperty('neighborhood_id');
    expect(insert).not.toHaveProperty('latitude');
    expect(insert).not.toHaveProperty('last_verified_at_us');
    // Text columns keep their blank.
    expect(insert['address']).toBe('');
  });

  it('counts only real changes, a boolean read as "t" written as "true" being none', () => {
    expect(
      changedColumns(
        kind('venues'),
        { name: 'The Cuff', adult: 'true', neighborhood_id: '', status: 'closed' },
        { name: 'The Cuff', adult: 't', neighborhood_id: '1', status: 'open' },
      ),
    ).toEqual({ neighborhood_id: '', status: 'closed' });
  });

  // The form shows minutes; a stored instant with seconds is no change.
  it('counts an instant in the same minute as no change', () => {
    const minute = pacificWallClockToUs(2026, 12, 18, 21, 30);
    const page = kind('guide-pages');
    expect(
      changedColumns(
        page,
        { publish_at_us: String(minute) },
        { publish_at_us: String(minute + 42_000_000) },
      ),
    ).toEqual({});
    expect(
      changedColumns(
        page,
        { publish_at_us: String(minute + 60_000_000) },
        { publish_at_us: String(minute) },
      ),
    ).toEqual({ publish_at_us: String(minute + 60_000_000) });
    expect(changedColumns(page, { publish_at_us: '' }, { publish_at_us: String(minute) })).toEqual(
      { publish_at_us: '' },
    );
  });

  it("stores a video link in the column's canonical form", () => {
    const series = kind('series');
    const base = { ...newFormValue(series), title: 'T4T', slug: 't4t' };
    const saved = (video: string) => rowFromFormValue(series, { ...base, video_url: video });
    expect(saved('https://youtu.be/dQw4w9WgXcQ')).toEqual({
      ok: true,
      row: expect.objectContaining({ video_url: 'https://www.youtube.com/watch?v=dQw4w9WgXcQ' }),
    });
    expect(saved('')).toEqual({ ok: true, row: expect.objectContaining({ video_url: '' }) });
    expect(saved('https://example.com/clip')).toEqual({
      ok: false,
      error: 'Only YouTube and Vimeo videos can be shown. Put other links in the website field.',
    });
  });

  it('takes a web address only with its https://', () => {
    const sources = kind('event-sources');
    const base = { ...newFormValue(sources), name: 'Lantern calendar', kind: 'ics_feed' };
    expect(rowFromFormValue(sources, { ...base, url: 'example.org/cal.ics' })).toEqual({
      ok: false,
      error: 'Address must be a web address that starts with https:// (or http://).',
    });
    expect(rowFromFormValue(sources, { ...base, url: 'https://example.org/cal.ics' }).ok).toBe(
      true,
    );
    const venue = kind('venues');
    expect(
      rowFromFormValue(venue, { ...newFormValue(venue), name: 'The Cuff', url: 'thecuff' }),
    ).toEqual({
      ok: false,
      error: 'Website must be a web address that starts with https:// (or http://).',
    });
  });

  // guide_pages_adult_section_check.
  it('keeps a page in the Adult section 18+', () => {
    const page = kind('guide-pages');
    const base = { ...newFormValue(page), title: 'After dark', slug: 'after-dark', section: 'adult' };
    expect(rowFromFormValue(page, { ...base, adult: false })).toEqual({
      ok: false,
      error: 'A page in the Adult section must be marked 18+.',
    });
    expect(rowFromFormValue(page, { ...base, adult: true }).ok).toBe(true);
  });
});

describe("a new record's re-check cadence", () => {
  it("follows a page's section, and a service's health flag", () => {
    const page = kind('guide-pages');
    const pageIn = (section: string) => followedCadence(page, { ...newFormValue(page), section });
    expect(pageIn('adult')).toBe('monthly');
    expect(pageIn('health')).toBe('semiannual');
    expect(pageIn('scenes')).toBe('annual');
    const services = kind('services');
    expect(followedCadence(services, { ...newFormValue(services), is_health: true })).toBe(
      'semiannual',
    );
    expect(followedCadence(services, { ...newFormValue(services), is_health: false })).toBe(
      'annual',
    );
    expect(followedCadence(kind('venues'), newFormValue(kind('venues')))).toBeNull();
  });
});

describe("a guide page's publication, in the list", () => {
  const now = pacificWallClockToUs(2026, 12, 6, 12, 0);
  it('says draft, scheduled, published or not', () => {
    expect(publication({ draft: 't', publish_at_us: String(now - 1) }, now)).toBe('Draft');
    expect(publication({ draft: 'f', publish_at_us: '' }, now)).toBe('Not published');
    expect(publication({ draft: 'f', publish_at_us: String(now - 1) }, now)).toBe('Published');
    expect(
      publication(
        { draft: 'f', publish_at_us: String(pacificWallClockToUs(2026, 12, 18, 21, 30)) },
        now,
      ),
    ).toBe('Goes public Fri, Dec 18');
  });
});

describe('accents', () => {
  it('drops the marks and keeps the letters', () => {
    expect(withoutAccents('Café Flora, Zoë')).toBe('Cafe Flora, Zoe');
  });
});

describe('slugs', () => {
  it('makes one from a name', () => {
    expect(slugify("Seattle Bears' Night!")).toBe('seattle-bears-night');
    expect(slugify('Café  Flora & Friends')).toBe('cafe-flora-friends');
    expect(slugify('  --  ')).toBe('');
  });

  it('accepts lower case words joined by single hyphens', () => {
    expect(isSlug('the-cuff')).toBe(true);
    expect(isSlug('pier-62')).toBe(true);
    expect(isSlug('The-Cuff')).toBe(false);
    expect(isSlug('the--cuff')).toBe(false);
    expect(isSlug('-cuff')).toBe(false);
  });

  // EV7.
  it('offers the 18+ mark on a series, and 18+ by default on an event source', () => {
    const field = (table: string, column: string) =>
      CURATION_KINDS.find((kind) => kind.table === table)!.fields.find(
        (candidate) => candidate.column === column,
      );
    expect(field('series', 'adult')).toMatchObject({
      label: 'This is an 18+ series',
      hint: expect.stringMatching(/^Every event in it is 18\+ too\. Nudity, sex, kink/),
      type: 'bool',
      initial: 'false',
    });
    expect(field('event_sources', 'default_adult')).toMatchObject({
      label: '18+ by default',
      hint: 'New events from here start as 18+.',
      type: 'bool',
      initial: 'false',
    });
  });
});

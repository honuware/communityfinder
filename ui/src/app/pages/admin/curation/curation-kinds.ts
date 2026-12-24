import { AuthData } from '@honuware/ui/auth';
import { canManageGuide } from '../../../core/guards/admin-area.guard';
import { canManageEvents } from '../../../core/guards/manage-events.guard';
import { ADULT_MARK_HINT } from '../../../core/types/events.types';
import { seriesPagePath } from '../../../core/utils/event-links';
import {
  formatEventShortDate,
  nowUs,
  pacificDayKey,
  pacificInputsToUs,
  pacificTimeOfDay,
} from '../../../core/utils/events-date.utils';
import { parseVideoLink, videoErrorMessage } from '../../../core/utils/video-links';

// AD1: the admin portal's editors for everything a curator used Manage Data
// for (Manage Data is a developer's tool now). One list page and one edit page
// serve every kind of record; this file says what each kind is: its table, its
// fields with the server's labels, hints and allowed values, and its extras
// (scenes and categories, links, photos, a gallery). The pages read and write
// through the generic CRUD, as the event editor does, so the server's table
// grants decide who may change what.

// Who may use a kind, as the server's table grants have it (CM3 §12.5, OQ24):
// manage_events reaches the events tables, manage_guide the guide's, and both
// reach venues.
export type CurationAudience = 'events' | 'guide' | 'eventsOrGuide';

export type CurationFieldType =
  // One line of text.
  | 'text'
  // Several lines.
  | 'long-text'
  // A whole number, or a decimal one.
  | 'number'
  | 'decimal'
  | 'bool'
  // One of a fixed list, as the server's CHECK allows.
  | 'choice'
  // Another record (a foreign key), picked by name.
  | 'ref'
  // An instant stored as `_us`, entered as a Seattle date and time.
  | 'datetime'
  // A web address: blank, or http(s)://.
  | 'url'
  // A YouTube or Vimeo link, stored in the canonical form the column's CHECK
  // allows (as the event editor stores one).
  | 'video';

export interface CurationChoice {
  value: string;
  label: string;
}

// The table a 'ref' field picks from, and the column it shows.
export interface CurationRef {
  table: string;
  labelColumn: string;
  // The choice for "none"; absent when one must be picked.
  noneLabel?: string;
}

export interface CurationField {
  column: string;
  label: string;
  hint?: string;
  type: CurationFieldType;
  required?: boolean;
  choices?: readonly CurationChoice[];
  ref?: CurationRef;
  // A new record's value, as the column's default is.
  initial?: string;
  // Takes the form's whole width.
  wide?: boolean;
  // Shown but not edited (the scanner's last read, say).
  readOnly?: boolean;
  // No two rows may share it (a UNIQUE constraint). Checked before a save: a
  // failed insert comes back from the server without the reason.
  unique?: boolean;
}

// Rows elsewhere that point at a record. Every foreign key cascades, so
// deleting the record would delete them too: a delete waits until there are
// none (close or retire it instead).
export interface CurationDependent {
  table: string;
  column: string;
  // "event" / "events".
  one: string;
  many: string;
}

// A new record's re-check cadence, following another field (GD1 §5's
// defaults: an adult page monthly, a health one twice a year) until the
// cadence is picked by hand.
export interface CurationCadenceRule {
  column: string;
  tier: (value: string | boolean) => string;
}

// Checkboxes written as rows of an assignment table: a series' categories, a
// guide page's scenes.
export interface CurationTagSet {
  legend: string;
  hint?: string;
  table: string;
  ownerColumn: string;
  tagColumn: 'category_id' | 'scene_tag_id';
  vocabulary: 'categories' | 'scene_tags';
}

export type CurationGroup = 'venues' | 'series' | 'lists' | 'sources' | 'guide';

export interface CurationKind {
  // The route segment: /admin/edit/<key>.
  key: string;
  table: string;
  // "venue" / "Venues".
  singular: string;
  plural: string;
  group: CurationGroup;
  audience: CurationAudience;
  fields: readonly CurationField[];
  // The record's name, in the list and as the page's heading.
  title: (row: CurationRow, refs: RefLabels) => string;
  // A short second line in the list.
  summary: (row: CurationRow, refs: RefLabels) => string;
  // The column a blank slug is made from, on a new record.
  slugFrom?: string;
  // The order the list starts in, before a search; the title otherwise.
  sortColumn?: string;
  // Shown as a chip in the list when it's anything but "open".
  statusColumn?: string;
  // The last-checked stamp, set only by "Mark verified now".
  verifiedColumn?: string;
  tags?: readonly CurationTagSet[];
  // The guide's links (guide_links), under this column.
  linksColumn?: string;
  // Takes a main photo through the photo pipeline (photo_support_tables).
  photos?: boolean;
  // Has an event-style photo gallery (event_gallery_photos.series_id).
  gallery?: boolean;
  // The public page, when it has one.
  viewPath?: (row: CurationRow, refs: RefLabels) => string | null;
  // Said before a delete, after "Delete <title>?": what goes with it.
  deleteWarning: string;
  // What blocks a delete, and what to do instead.
  dependents?: readonly CurationDependent[];
  insteadOfDeleting?: string;
  // Only its links are edited here: its fields show, read-only, with no add,
  // save or delete (a scene's links, for a guide curator).
  linksOnly?: boolean;
  cadenceFrom?: CurationCadenceRule;
  // A rule across its fields that the server's CHECK enforces; says what's
  // wrong, or null.
  check?: (row: CurationRow) => string | null;
}

// A row as the generic CRUD reads it: every value text.
export type CurationRow = Record<string, string>;

// table → id → label, for 'ref' fields and titles.
export type RefLabels = ReadonlyMap<string, ReadonlyMap<string, string>>;

// --- The server's allowed values (db_schema's CHECK constraints) -------------

function choices(...values: (readonly [string, string])[]): readonly CurationChoice[] {
  return values.map(([value, label]) => ({ value, label }));
}

// freshness.h: kFreshnessStatusSqlValues.
export const STATUS_CHOICES = choices(
  ['open', 'Open'],
  ['closed', 'Closed'],
  ['moved', 'Moved'],
  ['seasonal', 'Seasonal'],
  ['unverified', 'Unverified (needs a check)'],
);

// freshness.h: kVolatilityTierSqlValues.
export const CADENCE_CHOICES = choices(
  ['weekly', 'Weekly'],
  ['monthly', 'Monthly'],
  ['quarterly', 'Quarterly'],
  ['semiannual', 'Twice a year'],
  ['annual', 'Yearly'],
);

const SOURCE_KIND_CHOICES = choices(
  ['ics_feed', 'Calendar feed (ICS)'],
  ['venue_site', "Venue's website"],
  ['ticketing_org', 'Ticketing page'],
  ['aggregator', 'Aggregator'],
  ['editorial_monitor', 'Editorial source'],
  ['submission', 'Submissions'],
  ['social', 'Social media'],
);

const COVERAGE_CHOICES = choices(
  ['full', 'We curate this scene'],
  ['link_out', "We link out to the scene's own curators"],
);

const REGION_CHOICES = choices(
  ['seattle-core', 'Seattle core'],
  ['seattle-north', 'North Seattle'],
  ['seattle-south', 'South Seattle'],
  ['eastside', 'Eastside'],
  ['south-king', 'South King County'],
);

const ORG_KIND_CHOICES = choices(
  ['sports-league', 'Sports league'],
  ['chorus-performance', 'Chorus or performance'],
  ['club-hobby', 'Club or hobby'],
  ['recovery', 'Recovery'],
  ['faith', 'Faith'],
  ['professional', 'Professional'],
  ['community-support', 'Community support'],
  ['social-meetup', 'Social meetup'],
);

const PLACE_KIND_CHOICES = choices(
  ['park-beach', 'Park or beach'],
  ['landmark', 'Landmark'],
  ['historical', 'Historical site'],
);

const SERVICE_KIND_CHOICES = choices(
  ['sti-testing', 'STI testing'],
  ['prep', 'PrEP'],
  ['hiv-care', 'HIV care'],
  ['primary-care', 'Primary care'],
  ['mental-health', 'Mental health'],
  ['gender-affirming', 'Gender-affirming care'],
  ['dental', 'Dental'],
  ['everyday-service', 'Everyday service'],
);

const SECTION_CHOICES = choices(
  ['scenes', 'Scenes'],
  ['health', 'Health'],
  ['services', 'Services'],
  ['new-to-seattle', 'New to Seattle'],
  ['freeze', 'Freeze'],
  ['new-to', 'New to…'],
  ['adult', 'Adult (18+)'],
);

export const PLATFORM_CHOICES = choices(
  ['website', 'Website'],
  ['discord', 'Discord'],
  ['bluesky', 'Bluesky'],
  ['instagram', 'Instagram'],
  ['facebook-group', 'Facebook group'],
  ['meetup', 'Meetup'],
  ['other', 'Other'],
);

const PRICE_BAND_CHOICES = choices(['', 'Not known'], ['$', '$'], ['$$', '$$'], ['$$$', '$$$']);

// --- Fields several kinds share --------------------------------------------

const SLUG_HINT =
  'The address of its page: lower case words joined by hyphens. Filled in from the name if left blank.';

function slug(): CurationField {
  return {
    column: 'slug',
    label: 'Slug',
    hint: SLUG_HINT,
    type: 'text',
    required: true,
    unique: true,
  };
}

function website(hint?: string): CurationField {
  return { column: 'url', label: 'Website', hint, type: 'url', wide: true };
}

function dependent(table: string, column: string, one: string, many = `${one}s`): CurationDependent {
  return { table, column, one, many };
}

// A retired list entry stays on what already has it, and leaves the pickers.
const RETIRE_INSTEAD =
  'To retire it, uncheck "Offered in pickers and filters" instead: what has it keeps it, and nothing new can pick it.';

function status(hint: string): CurationField {
  return {
    column: 'status',
    label: 'Status',
    hint,
    type: 'choice',
    required: true,
    choices: STATUS_CHOICES,
    initial: 'open',
  };
}

function cadence(
  initial: string,
  hint = 'How often its facts need checking again.',
): CurationField {
  return {
    column: 'volatility_tier',
    label: 'Re-check cadence',
    hint,
    type: 'choice',
    required: true,
    choices: CADENCE_CHOICES,
    initial,
  };
}

const NEIGHBORHOOD: CurationField = {
  column: 'neighborhood_id',
  label: 'Neighborhood',
  hint: 'Leave it empty if it varies.',
  type: 'ref',
  ref: { table: 'neighborhoods', labelColumn: 'display_name', noneLabel: 'None' },
};

const ADULT: CurationField = {
  column: 'adult',
  label: '18+',
  hint: 'Puts its guide page behind the 18+ gate.',
  type: 'bool',
  initial: 'false',
};

function sortOrder(hint = 'Lower numbers list first.'): CurationField {
  return {
    column: 'sort_order',
    label: 'Sort order',
    hint,
    type: 'number',
    required: true,
    initial: '0',
  };
}

const ENABLED: CurationField = {
  column: 'enabled',
  label: 'Offered in pickers and filters',
  type: 'bool',
  initial: 'true',
};

const SCENES: CurationTagSet = {
  legend: 'Scenes',
  table: '',
  ownerColumn: '',
  tagColumn: 'scene_tag_id',
  vocabulary: 'scene_tags',
};

function scenes(table: string, ownerColumn: string): CurationTagSet {
  return { ...SCENES, table, ownerColumn };
}

// --- Row helpers -----------------------------------------------------------

function text(row: CurationRow, column: string): string {
  return (row[column] ?? '').trim();
}

function refLabel(refs: RefLabels, table: string, id: string | undefined): string {
  return id ? (refs.get(table)?.get(id) ?? '') : '';
}

function choiceLabel(list: readonly CurationChoice[], value: string | undefined): string {
  return list.find((choice) => choice.value === value)?.label ?? value ?? '';
}

function joined(...parts: string[]): string {
  return parts.filter((part) => part !== '').join(' · ');
}

const titleOf =
  (column: string) =>
  (row: CurationRow): string =>
    text(row, column);

function guidePath(section: string) {
  return (row: CurationRow): string | null => {
    const value = text(row, 'slug');
    return value ? `/guide/${section}/${value}` : null;
  };
}

// Where a guide page stands: a draft, waiting for its publish time, or out.
export function publication(row: CurationRow, now = nowUs()): string {
  if (isTrue(row['draft'])) {
    return 'Draft';
  }
  const publishAt = Number(row['publish_at_us'] ?? '');
  if (!(publishAt > 0)) {
    return 'Not published';
  }
  return publishAt > now ? `Goes public ${formatEventShortDate(publishAt)}` : 'Published';
}

// --- The kinds -----------------------------------------------------------

export const CURATION_KINDS: readonly CurationKind[] = [
  {
    key: 'venues',
    table: 'venues',
    singular: 'venue',
    plural: 'Venues',
    group: 'venues',
    audience: 'eventsOrGuide',
    title: titleOf('name'),
    summary: (row, refs) =>
      joined(
        [text(row, 'address'), text(row, 'city')].filter(Boolean).join(', '),
        refLabel(refs, 'neighborhoods', row['neighborhood_id']),
      ),
    statusColumn: 'status',
    verifiedColumn: 'last_verified_at_us',
    photos: true,
    viewPath: (row) => (row['id'] ? `/guide/venues/by-id/${row['id']}` : null),
    deleteWarning: 'Its photo, and any reports and claims about it, go with it.',
    dependents: [
      dependent('events', 'venue_id', 'event'),
      dependent('series', 'venue_id', 'series', 'series'),
      dependent('event_sources', 'venue_id', 'event source'),
      dependent('venue_profiles', 'venue_id', 'guide profile'),
    ],
    insteadOfDeleting: 'When a venue has gone, set its status to Closed instead.',
    fields: [
      { column: 'name', label: 'Name', type: 'text', required: true, wide: true },
      {
        column: 'description',
        label: 'Description',
        hint: "A short, factual description. The guide's take goes on its venue profile.",
        type: 'long-text',
        wide: true,
      },
      { column: 'address', label: 'Street address', type: 'text', wide: true },
      { column: 'city', label: 'City', type: 'text' },
      { column: 'state', label: 'State', hint: 'Two letters, like WA.', type: 'text' },
      { column: 'zip', label: 'ZIP code', type: 'text' },
      NEIGHBORHOOD,
      website(),
      {
        column: 'latitude',
        label: 'Latitude',
        hint: 'Decimal degrees, like 47.6145.',
        type: 'decimal',
      },
      {
        column: 'longitude',
        label: 'Longitude',
        hint: 'Decimal degrees, like -122.3205.',
        type: 'decimal',
      },
      status('When a venue has gone, close it rather than deleting it.'),
      cadence('monthly'),
    ],
  },
  {
    key: 'series',
    table: 'series',
    singular: 'series',
    plural: 'Series',
    group: 'series',
    audience: 'events',
    title: titleOf('title'),
    summary: (row, refs) =>
      joined(text(row, 'cadence_text'), refLabel(refs, 'venues', row['venue_id'])),
    slugFrom: 'title',
    statusColumn: 'status',
    verifiedColumn: 'last_verified_at_us',
    photos: true,
    gallery: true,
    tags: [
      {
        legend: 'Categories',
        hint: 'An event in the series with none of its own shows these.',
        table: 'series_category_assignments',
        ownerColumn: 'series_id',
        tagColumn: 'category_id',
        vocabulary: 'categories',
      },
      {
        ...scenes('series_scene_tag_assignments', 'series_id'),
        hint: 'An event in the series with none of its own shows these.',
      },
    ],
    viewPath: (row) => (text(row, 'slug') ? seriesPagePath(text(row, 'slug')) : null),
    deleteWarning:
      'Its categories, scenes and photo go with it, and any reports and claims about it.',
    dependents: [
      dependent('events', 'series_id', 'event'),
      // Taken down one by one in the gallery below, so each photo goes too.
      dependent('event_gallery_photos', 'series_id', 'gallery photo'),
    ],
    insteadOfDeleting:
      'When it has stopped, set its status to Closed instead. To delete it, first delete its events and remove its gallery photos (below).',
    fields: [
      {
        column: 'title',
        label: 'Title',
        hint: 'Like T4T.',
        type: 'text',
        required: true,
        wide: true,
      },
      slug(),
      { column: 'description', label: 'Description', type: 'long-text', wide: true },
      {
        column: 'cadence_text',
        label: 'When it happens',
        hint: 'In words, like 2nd Saturdays. It is only shown; it does not create events.',
        type: 'text',
        wide: true,
      },
      {
        column: 'venue_id',
        label: 'Usual venue',
        hint: 'Leave it empty if it moves around.',
        type: 'ref',
        ref: { table: 'venues', labelColumn: 'name', noneLabel: 'None' },
      },
      website(),
      {
        column: 'video_url',
        label: 'Video (YouTube or Vimeo)',
        hint: "The address of the video's own page.",
        type: 'video',
        wide: true,
      },
      {
        column: 'adult',
        label: 'This is an 18+ series',
        hint: `Every event in it is 18+ too. ${ADULT_MARK_HINT}`,
        type: 'bool',
        initial: 'false',
      },
      status('When it has stopped, close it rather than deleting it.'),
      cadence('monthly', 'How often to check the series is still running as described.'),
    ],
  },
  {
    key: 'categories',
    table: 'categories',
    singular: 'category',
    plural: 'Categories',
    group: 'lists',
    audience: 'events',
    title: titleOf('display_name'),
    summary: (row) =>
      joined(text(row, 'slug'), row['enabled'] && !isTrue(row['enabled']) ? 'Hidden' : ''),
    slugFrom: 'display_name',
    sortColumn: 'sort_order',
    deleteWarning: 'Nothing uses it.',
    dependents: [
      dependent('event_category_assignments', 'category_id', 'event'),
      dependent('series_category_assignments', 'category_id', 'series', 'series'),
    ],
    insteadOfDeleting: RETIRE_INSTEAD,
    fields: [
      {
        column: 'display_name',
        label: 'Name',
        hint: 'Shown to visitors.',
        type: 'text',
        required: true,
      },
      slug(),
      { column: 'description', label: 'Description', type: 'text', wide: true },
      sortOrder(),
      ENABLED,
    ],
  },
  {
    key: 'scene-tags',
    table: 'scene_tags',
    singular: 'scene',
    plural: 'Scenes',
    group: 'lists',
    audience: 'events',
    title: titleOf('display_name'),
    summary: (row) =>
      joined(
        text(row, 'slug'),
        choiceLabel(COVERAGE_CHOICES, row['coverage']),
        row['enabled'] && !isTrue(row['enabled']) ? 'Hidden' : '',
      ),
    slugFrom: 'display_name',
    sortColumn: 'sort_order',
    viewPath: guidePath('scenes'),
    deleteWarning: 'Nothing uses it. Its links (under Guide, Scene links) go with it.',
    dependents: [
      dependent('event_scene_tag_assignments', 'scene_tag_id', 'event'),
      dependent('series_scene_tag_assignments', 'scene_tag_id', 'series', 'series'),
      dependent('venue_profile_scene_tag_assignments', 'scene_tag_id', 'venue profile'),
      dependent('organization_scene_tag_assignments', 'scene_tag_id', 'organization'),
      dependent('place_scene_tag_assignments', 'scene_tag_id', 'place'),
      dependent('guide_page_scene_tag_assignments', 'scene_tag_id', 'guide page'),
    ],
    insteadOfDeleting: RETIRE_INSTEAD,
    fields: [
      {
        column: 'display_name',
        label: 'Name',
        hint: 'Shown to visitors.',
        type: 'text',
        required: true,
      },
      slug(),
      { column: 'description', label: 'Description', type: 'text', wide: true },
      {
        column: 'coverage',
        label: 'Coverage',
        hint: 'Whether we curate this scene ourselves, or list its shared anchors and link out, with credit, to its own curators.',
        type: 'choice',
        required: true,
        choices: COVERAGE_CHOICES,
        initial: 'full',
        wide: true,
      },
      sortOrder(),
      ENABLED,
    ],
  },
  {
    key: 'neighborhoods',
    table: 'neighborhoods',
    singular: 'neighborhood',
    plural: 'Neighborhoods',
    group: 'lists',
    audience: 'events',
    title: titleOf('display_name'),
    summary: (row) =>
      joined(
        choiceLabel(REGION_CHOICES, row['region']),
        row['enabled'] && !isTrue(row['enabled']) ? 'Hidden' : '',
      ),
    slugFrom: 'display_name',
    sortColumn: 'sort_order',
    viewPath: guidePath('neighborhoods'),
    deleteWarning: 'Nothing is in it.',
    dependents: [
      dependent('venues', 'neighborhood_id', 'venue'),
      dependent('organizations', 'neighborhood_id', 'organization'),
      dependent('places', 'neighborhood_id', 'place'),
      dependent('service_listings', 'neighborhood_id', 'service'),
    ],
    insteadOfDeleting: `Move them to another neighborhood first. ${RETIRE_INSTEAD}`,
    fields: [
      {
        column: 'display_name',
        label: 'Name',
        hint: 'Shown to visitors.',
        type: 'text',
        required: true,
      },
      slug(),
      {
        column: 'region',
        label: 'Region',
        type: 'choice',
        required: true,
        choices: REGION_CHOICES,
        initial: 'seattle-core',
      },
      sortOrder(),
      ENABLED,
    ],
  },
  {
    key: 'event-sources',
    table: 'event_sources',
    singular: 'event source',
    plural: 'Event sources',
    group: 'sources',
    audience: 'events',
    title: titleOf('name'),
    summary: (row) =>
      joined(
        choiceLabel(SOURCE_KIND_CHOICES, row['kind']),
        row['enabled'] && !isTrue(row['enabled']) ? 'Not read' : '',
      ),
    deleteWarning: 'No events came through it.',
    dependents: [dependent('events', 'source_id', 'event')],
    insteadOfDeleting: 'To stop reading it, uncheck "The scanner reads it" instead.',
    fields: [
      {
        column: 'name',
        label: 'Name',
        hint: 'Like the venue or feed it reads.',
        type: 'text',
        required: true,
        wide: true,
      },
      {
        column: 'url',
        label: 'Address',
        hint: 'Where it is read: the feed, calendar page, or profile.',
        type: 'url',
        required: true,
        wide: true,
      },
      {
        column: 'kind',
        label: 'Kind',
        type: 'choice',
        required: true,
        choices: SOURCE_KIND_CHOICES,
      },
      {
        column: 'venue_id',
        label: 'Venue',
        hint: 'When it covers exactly one venue.',
        type: 'ref',
        ref: { table: 'venues', labelColumn: 'name', noneLabel: 'None' },
      },
      {
        column: 'enabled',
        label: 'The scanner reads it',
        type: 'bool',
        initial: 'true',
      },
      {
        column: 'default_adult',
        label: '18+ by default',
        hint: 'New events from here start as 18+.',
        type: 'bool',
        initial: 'false',
      },
      {
        column: 'scan_hints',
        label: 'Notes for the scanner',
        hint: 'What to read and what to skip.',
        type: 'long-text',
        wide: true,
      },
      cadence('weekly', 'How often to read it again.'),
      {
        column: 'last_scanned_at_us',
        label: 'Last read',
        type: 'datetime',
        readOnly: true,
      },
      {
        column: 'notes',
        label: 'Notes',
        hint: 'Internal; never shown.',
        type: 'long-text',
        wide: true,
      },
    ],
  },
  {
    key: 'guide-pages',
    table: 'guide_pages',
    singular: 'guide page',
    plural: 'Pages',
    group: 'guide',
    audience: 'guide',
    title: titleOf('title'),
    summary: (row) => joined(choiceLabel(SECTION_CHOICES, row['section']), publication(row)),
    slugFrom: 'title',
    statusColumn: 'status',
    verifiedColumn: 'last_verified_at_us',
    photos: true,
    tags: [scenes('guide_page_scene_tag_assignments', 'guide_page_id')],
    viewPath: guidePath('pages'),
    deleteWarning: 'Its scenes and photo go with it, and any reports about it.',
    cadenceFrom: {
      column: 'section',
      tier: (section) =>
        section === 'adult' ? 'monthly' : section === 'health' ? 'semiannual' : 'annual',
    },
    // guide_pages_adult_section_check.
    check: (row) =>
      row['section'] === 'adult' && !isTrue(row['adult'])
        ? 'A page in the Adult section must be marked 18+.'
        : null,
    fields: [
      { column: 'title', label: 'Title', type: 'text', required: true, wide: true },
      {
        ...slug(),
        hint: "Its address. A scene's introduction uses the scene's slug; a neighborhood's rundown uses the neighborhood's.",
      },
      {
        column: 'section',
        label: 'Section',
        type: 'choice',
        required: true,
        choices: SECTION_CHOICES,
      },
      {
        column: 'body_markdown',
        label: 'Body',
        hint: 'The page in Markdown. Link to other guide pages with plain relative links, like [The Cuff](/guide/venues/the-cuff).',
        type: 'long-text',
        wide: true,
      },
      { ...ADULT, hint: 'Required for every page in the Adult section.' },
      {
        column: 'draft',
        label: 'Draft',
        hint: 'A draft is never public. To publish, uncheck this and set when it goes public.',
        type: 'bool',
        initial: 'true',
      },
      {
        column: 'publish_at_us',
        label: 'Goes public',
        hint: 'Seattle time. Leave it empty to keep the page unpublished.',
        type: 'datetime',
      },
      status("Unverified means the page's facts need a check."),
      cadence(
        'annual',
        'How often its facts need checking again. A new page follows its section: Adult monthly, Health twice a year, the rest yearly.',
      ),
    ],
  },
  {
    key: 'venue-profiles',
    table: 'venue_profiles',
    singular: 'venue profile',
    plural: 'Venue profiles',
    group: 'guide',
    audience: 'guide',
    title: (row, refs) => refLabel(refs, 'venues', row['venue_id']) || text(row, 'slug'),
    summary: (row) => joined(text(row, 'slug'), text(row, 'price_band')),
    // The venue's name, as the picker shows it.
    slugFrom: 'venue_id',
    verifiedColumn: 'last_verified_at_us',
    tags: [scenes('venue_profile_scene_tag_assignments', 'venue_profile_id')],
    linksColumn: 'venue_profile_id',
    viewPath: guidePath('venues'),
    deleteWarning:
      'It takes the venue out of the guide, with its scenes and links. The venue and its events stay.',
    fields: [
      {
        column: 'venue_id',
        label: 'Venue',
        hint: "One profile per venue. Its name, address and status are the venue's.",
        type: 'ref',
        required: true,
        unique: true,
        ref: { table: 'venues', labelColumn: 'name' },
      },
      slug(),
      {
        column: 'crowd_vibe',
        label: 'Crowd and vibe',
        hint: "Whose crowd it draws, the vibe, and when to go: the guide's take on this venue.",
        type: 'long-text',
        wide: true,
      },
      {
        column: 'price_band',
        label: 'Price',
        type: 'choice',
        choices: PRICE_BAND_CHOICES,
        initial: '',
      },
      ADULT,
      {
        column: 'closure_note',
        label: 'Closure note',
        hint: 'For a closed venue, the story the graveyard tells. Close the venue itself under Venues.',
        type: 'long-text',
        wide: true,
      },
      cadence('quarterly'),
    ],
  },
  {
    key: 'organizations',
    table: 'organizations',
    singular: 'organization',
    plural: 'Organizations',
    group: 'guide',
    audience: 'guide',
    title: titleOf('name'),
    summary: (row, refs) =>
      joined(
        choiceLabel(ORG_KIND_CHOICES, row['org_kind']),
        refLabel(refs, 'neighborhoods', row['neighborhood_id']),
      ),
    slugFrom: 'name',
    statusColumn: 'status',
    verifiedColumn: 'last_verified_at_us',
    photos: true,
    tags: [scenes('organization_scene_tag_assignments', 'organization_id')],
    linksColumn: 'organization_id',
    viewPath: guidePath('orgs'),
    deleteWarning:
      'Its scenes, links and photo go with it, and any reports and claims about it. When it has ended, set its status to Closed instead, so the graveyard can tell its story.',
    fields: [
      { column: 'name', label: 'Name', type: 'text', required: true, wide: true },
      slug(),
      {
        column: 'org_kind',
        label: 'Kind',
        type: 'choice',
        required: true,
        choices: ORG_KIND_CHOICES,
      },
      NEIGHBORHOOD,
      { column: 'description', label: 'Description', type: 'long-text', wide: true },
      website(),
      {
        column: 'meeting_cadence_text',
        label: 'When and where it meets',
        hint: 'In words, like Mondays 6:30 PM, Cal Anderson.',
        type: 'text',
        wide: true,
      },
      ADULT,
      status('Close it rather than deleting it, so the graveyard can tell its story.'),
      {
        column: 'closure_note',
        label: 'Closure note',
        hint: 'For a closed organization, the story the graveyard tells.',
        type: 'long-text',
        wide: true,
      },
      cadence('annual'),
    ],
  },
  {
    key: 'places',
    table: 'places',
    singular: 'place',
    plural: 'Places',
    group: 'guide',
    audience: 'guide',
    title: titleOf('name'),
    summary: (row, refs) =>
      joined(
        choiceLabel(PLACE_KIND_CHOICES, row['place_kind']),
        refLabel(refs, 'neighborhoods', row['neighborhood_id']),
      ),
    slugFrom: 'name',
    statusColumn: 'status',
    verifiedColumn: 'last_verified_at_us',
    photos: true,
    tags: [scenes('place_scene_tag_assignments', 'place_id')],
    linksColumn: 'place_id',
    viewPath: guidePath('places'),
    deleteWarning: 'Its scenes, links and photo go with it, and any reports about it.',
    fields: [
      { column: 'name', label: 'Name', type: 'text', required: true, wide: true },
      slug(),
      {
        column: 'place_kind',
        label: 'Kind',
        type: 'choice',
        required: true,
        choices: PLACE_KIND_CHOICES,
      },
      NEIGHBORHOOD,
      {
        column: 'description',
        label: 'Description',
        hint: 'A short, factual description. The full story goes on a guide page.',
        type: 'long-text',
        wide: true,
      },
      {
        column: 'address_text',
        label: 'Where it is',
        hint: 'In words: an address, or directions within a park.',
        type: 'text',
        wide: true,
      },
      ADULT,
      status('Unverified means its facts need a check.'),
      cadence('quarterly'),
    ],
  },
  {
    key: 'services',
    table: 'service_listings',
    singular: 'service',
    plural: 'Services',
    group: 'guide',
    audience: 'guide',
    title: titleOf('name'),
    summary: (row, refs) =>
      joined(
        choiceLabel(SERVICE_KIND_CHOICES, row['service_kind']),
        refLabel(refs, 'neighborhoods', row['neighborhood_id']),
      ),
    slugFrom: 'name',
    statusColumn: 'status',
    verifiedColumn: 'last_verified_at_us',
    viewPath: () => '/guide/services',
    deleteWarning: 'Any reports and claims about it go with it.',
    cadenceFrom: {
      column: 'is_health',
      tier: (isHealth) => (isHealth === true ? 'semiannual' : 'annual'),
    },
    fields: [
      {
        column: 'name',
        label: 'Name',
        hint: 'The clinic, program, or business.',
        type: 'text',
        required: true,
        wide: true,
      },
      slug(),
      {
        column: 'service_kind',
        label: 'Kind',
        type: 'choice',
        required: true,
        choices: SERVICE_KIND_CHOICES,
      },
      NEIGHBORHOOD,
      {
        column: 'description',
        label: 'Description',
        hint: 'What it offers and who it serves.',
        type: 'long-text',
        wide: true,
      },
      website('Its own site or booking page.'),
      { column: 'phone', label: 'Phone', hint: 'As people should dial it.', type: 'text' },
      {
        column: 'address_text',
        label: 'Address',
        hint: 'Or where to find it.',
        type: 'text',
        wide: true,
      },
      {
        column: 'is_health',
        label: 'Health care',
        hint: 'Checked for any health service: no one is ever shown recommending a health listing. Uncheck it only for everyday services.',
        type: 'bool',
        initial: 'true',
      },
      status('Unverified means its facts need a check.'),
      cadence(
        'semiannual',
        'How often its facts need checking again. A new listing follows Health care: twice a year if checked, yearly if not.',
      ),
    ],
  },
  // A scene's links are the guide's (guide_links is a manage_guide table), so a
  // guide curator edits them here; the scene itself is an events list's.
  {
    key: 'scene-links',
    table: 'scene_tags',
    singular: 'scene',
    plural: 'Scene links',
    group: 'guide',
    audience: 'guide',
    title: titleOf('display_name'),
    summary: (row) => joined(text(row, 'slug'), choiceLabel(COVERAGE_CHOICES, row['coverage'])),
    sortColumn: 'sort_order',
    linksColumn: 'scene_tag_id',
    linksOnly: true,
    viewPath: guidePath('scenes'),
    deleteWarning: '',
    fields: [
      { column: 'display_name', label: 'Name', type: 'text', readOnly: true },
      { column: 'description', label: 'Description', type: 'text', readOnly: true },
      {
        column: 'coverage',
        label: 'Coverage',
        type: 'choice',
        choices: COVERAGE_CHOICES,
        readOnly: true,
      },
    ],
  },
];

// A group's page heading and dashboard tile name.
export const CURATION_GROUP_TITLES: Readonly<Record<CurationGroup, string>> = {
  venues: 'Venues',
  series: 'Series',
  lists: 'Lists',
  sources: 'Event sources',
  guide: 'Guide',
};

// The tabs a group shows, in order.
export const CURATION_GROUPS: Readonly<Record<CurationGroup, readonly string[]>> = {
  venues: ['venues'],
  series: ['series'],
  lists: ['categories', 'scene-tags', 'neighborhoods'],
  sources: ['event-sources'],
  guide: ['guide-pages', 'venue-profiles', 'organizations', 'places', 'services', 'scene-links'],
};

export function curationKind(key: string | null | undefined): CurationKind | null {
  return CURATION_KINDS.find((kind) => kind.key === key) ?? null;
}

export function editPath(kind: CurationKind, id?: string): string {
  return id ? `/admin/edit/${kind.key}/${id}` : `/admin/edit/${kind.key}`;
}

// --- Who may use what ----------------------------------------------------

export function canCurate(authData: AuthData, audience: CurationAudience): boolean {
  switch (audience) {
    case 'events':
      return canManageEvents(authData);
    case 'guide':
      return canManageGuide(authData);
    case 'eventsOrGuide':
      return canManageEvents(authData) || canManageGuide(authData);
  }
}

// A group's tabs this person may open.
export function groupKinds(group: CurationGroup, authData: AuthData): CurationKind[] {
  return CURATION_GROUPS[group]
    .map((key) => curationKind(key))
    .filter((kind): kind is CurationKind => kind !== null && canCurate(authData, kind.audience));
}

// --- Form values ↔ rows --------------------------------------------------

// Postgres text booleans ("t"/"f"), and the "true"/"false" the pages write.
export function isTrue(value: string | undefined): boolean {
  return value === 't' || value === 'true';
}

// The form's value for one field. A datetime is two: its Seattle date
// ("2026-12-18") and time ("21:30"), under `<column>__date` and
// `<column>__time` (not a dot, which a form group reads as a path).
export type CurationFormValue = Record<string, string | boolean>;

export const DATE_SUFFIX = '__date';
export const TIME_SUFFIX = '__time';

// What a new record's form starts with: each field's initial value.
export function newFormValue(kind: CurationKind): CurationFormValue {
  return formValueFromRow(
    kind,
    Object.fromEntries(
      kind.fields
        .filter((field) => field.initial !== undefined)
        .map((field) => [field.column, field.initial!]),
    ),
  );
}

export function formValueFromRow(kind: CurationKind, row: CurationRow): CurationFormValue {
  const value: CurationFormValue = {};
  for (const field of kind.fields) {
    const raw = row[field.column] ?? '';
    switch (field.type) {
      case 'bool':
        value[field.column] = isTrue(raw);
        break;
      case 'datetime': {
        const us = Number(raw);
        const set = raw !== '' && Number.isFinite(us) && us > 0;
        value[field.column + DATE_SUFFIX] = set ? pacificDayKey(us) : '';
        value[field.column + TIME_SUFFIX] = set ? pacificTimeOfDay(us) : '';
        break;
      }
      default:
        value[field.column] = raw;
    }
  }
  return value;
}

export type CurationRowResult = { ok: true; row: CurationRow } | { ok: false; error: string };

// The form → the row to save, with every editable field as the column's text.
// Says what's wrong instead when a field can't be saved as it is.
export function rowFromFormValue(kind: CurationKind, value: CurationFormValue): CurationRowResult {
  const row: CurationRow = {};
  for (const field of kind.fields) {
    if (field.readOnly) {
      continue;
    }
    if (field.type === 'bool') {
      row[field.column] = value[field.column] === true ? 'true' : 'false';
      continue;
    }
    if (field.type === 'datetime') {
      const date = String(value[field.column + DATE_SUFFIX] ?? '').trim();
      const time = String(value[field.column + TIME_SUFFIX] ?? '').trim();
      if (!date && !time) {
        if (field.required) return { ok: false, error: `Fill in ${field.label}.` };
        row[field.column] = '';
        continue;
      }
      const us = date && time ? pacificInputsToUs(date, time) : null;
      if (us === null) {
        return { ok: false, error: `Give ${field.label} both a date and a time.` };
      }
      row[field.column] = String(us);
      continue;
    }
    const text = String(value[field.column] ?? '').trim();
    if (field.required && text === '' && !(field.type === 'choice' && hasChoice(field, ''))) {
      return { ok: false, error: `Fill in ${field.label}.` };
    }
    if (field.type === 'video') {
      if (text === '') {
        row[field.column] = '';
        continue;
      }
      const video = parseVideoLink(text);
      if (!video.ok) {
        return { ok: false, error: videoErrorMessage(video.errorCode) };
      }
      row[field.column] = video.canonicalUrl;
      continue;
    }
    if (text !== '' && field.type === 'url' && !WEB_ADDRESS.test(text)) {
      return {
        ok: false,
        error: `${field.label} must be a web address that starts with https:// (or http://).`,
      };
    }
    if (text !== '' && field.type === 'number' && !/^-?\d+$/.test(text)) {
      return { ok: false, error: `${field.label} must be a whole number.` };
    }
    if (text !== '' && field.type === 'decimal' && !Number.isFinite(Number(text))) {
      return { ok: false, error: `${field.label} must be a number, like 47.6145.` };
    }
    // A choice comes from its list (the page offers a stored value the list
    // lacks too, so an old row still saves); the server's CHECK has the last word.
    if (field.column === 'slug' && text !== '' && !isSlug(text)) {
      return {
        ok: false,
        error:
          'The slug may hold only lower case letters, digits and single hyphens, like the-cuff.',
      };
    }
    row[field.column] = text;
  }
  const problem = kind.check?.(row) ?? null;
  return problem ? { ok: false, error: problem } : { ok: true, row };
}

const WEB_ADDRESS = /^https?:\/\/[^\s/]+\S*$/i;

// A new record's cadence, as its section (or health flag) has it; null when
// the kind's cadence doesn't follow another field.
export function followedCadence(kind: CurationKind, value: CurationFormValue): string | null {
  const rule = kind.cadenceFrom;
  return rule ? rule.tier(value[rule.column] ?? '') : null;
}

function hasChoice(field: CurationField, value: string): boolean {
  return (field.choices ?? []).some((choice) => choice.value === value);
}

// Columns that hold numbers (or an instant): blank is "none", which an insert
// leaves out (Postgres can't read '' as a number) and an update sends as '',
// which the server writes as NULL. As the event editor does.
function isNumberColumn(field: CurationField): boolean {
  return (
    field.type === 'number' ||
    field.type === 'decimal' ||
    field.type === 'ref' ||
    field.type === 'datetime'
  );
}

// A new record's row: blank number columns left out, so they take their
// defaults (or NULL).
export function rowForInsert(kind: CurationKind, row: CurationRow): CurationRow {
  const numberColumns = new Set(kind.fields.filter(isNumberColumn).map((field) => field.column));
  return Object.fromEntries(
    Object.entries(row).filter(([column, value]) => !(value === '' && numberColumns.has(column))),
  );
}

// An edit's changes: only what differs from the row as loaded. A boolean the
// server read as "t" and the form writes as "true" is no change, nor is an
// instant in the same minute (the form shows minutes; the row may hold
// seconds).
export function changedColumns(
  kind: CurationKind,
  row: CurationRow,
  original: CurationRow,
): CurationRow {
  const instants = new Set(
    kind.fields.filter((field) => field.type === 'datetime').map((field) => field.column),
  );
  const changes: CurationRow = {};
  for (const [column, value] of Object.entries(row)) {
    const before = original[column] ?? '';
    const same =
      before === value ||
      ((value === 'true' || value === 'false') && isTrue(before) === isTrue(value)) ||
      (instants.has(column) && sameMinute(before, value));
    if (!same) {
      changes[column] = value;
    }
  }
  return changes;
}

const US_PER_MINUTE = 60_000_000;

function sameMinute(before: string, after: string): boolean {
  const a = Number(before);
  const b = Number(after);
  return (
    before !== '' &&
    after !== '' &&
    Number.isFinite(a) &&
    Number.isFinite(b) &&
    Math.floor(a / US_PER_MINUTE) === Math.floor(b / US_PER_MINUTE)
  );
}

// --- Slugs ---------------------------------------------------------------

const SLUG_PATTERN = /^[a-z0-9]+(?:-[a-z0-9]+)*$/;

export function isSlug(text: string): boolean {
  return SLUG_PATTERN.test(text);
}

// "Café" → "Cafe": the letters without their accent marks.
export function withoutAccents(text: string): string {
  return text.normalize('NFKD').replace(/[̀-ͯ]/g, '');
}

// "Seattle Bears' Night!" → "seattle-bears-night". Accents lose their marks.
export function slugify(text: string): string {
  return withoutAccents(text)
    .toLowerCase()
    .replace(/['’]/g, '')
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '');
}

import {
  formatEventShortDate,
  formatEventTime,
  pacificDayKey,
  pacificInputsToUs,
  pacificTimeOfDay,
} from '../../core/utils/events-date.utils';
import { parseVideoLink, videoErrorMessage } from '../../core/utils/video-links';

// The event editor's form model, kept out of the page so the rules are
// tested on their own: Pacific wall-clock inputs → `_us` instants, an events
// row → the form and back, and the category / scene checkbox changes → the
// assignment rows to add and delete.

export interface EventFormValue {
  title: string;
  description: string;
  // The date and time pickers' values as text: "2026-08-14", "22:00",
  // Pacific wall-clock time.
  startDate: string;
  startTime: string;
  // Optional. The end date follows the start date as it's picked (see
  // endDateForStartDate). An end on the start's own day (or with no end date)
  // that's earlier than the start is the next day: a 10 PM – 2 AM night.
  endDate: string;
  endTime: string;
  // FK ids as the generic CRUD sends them; '' for none.
  venueId: string;
  seriesId: string;
  locationText: string;
  url: string;
  costText: string;
  // CM3: a YouTube or Vimeo link as pasted; saved in its canonical form.
  videoUrl: string;
  // EV7: for people 18 and older.
  adult: boolean;
}

export const EMPTY_EVENT_FORM: EventFormValue = {
  title: '',
  description: '',
  startDate: '',
  startTime: '',
  endDate: '',
  endTime: '',
  venueId: '',
  seriesId: '',
  locationText: '',
  url: '',
  costText: '',
  videoUrl: '',
  adult: false,
};

// A new event's times start at 10 AM – 11 AM (Mason, 12/5/2026), with no date.
export const DEFAULT_START_TIME = '10:00';
export const DEFAULT_END_TIME = '11:00';

export const NEW_EVENT_FORM: EventFormValue = {
  ...EMPTY_EVENT_FORM,
  startTime: DEFAULT_START_TIME,
  endTime: DEFAULT_END_TIME,
};

// The video field → what the column stores: '' for none, or the canonical
// link (the column's CHECK takes nothing else). An unreadable link is
// refused with the words to show; the form never saves it.
export type VideoColumnValue = { ok: true; videoUrl: string } | { ok: false; error: string };

export function videoColumnValue(text: string): VideoColumnValue {
  if (!text.trim()) {
    return { ok: true, videoUrl: '' };
  }
  const video = parseVideoLink(text);
  return video.ok
    ? { ok: true, videoUrl: video.canonicalUrl }
    : { ok: false, error: videoErrorMessage(video.errorCode) };
}

// Just the start and end of the form (the submit form's date rows share it).
export type EventTimesValue = Pick<
  EventFormValue,
  'startDate' | 'startTime' | 'endDate' | 'endTime'
>;

export type ComposedTimes =
  { ok: true; startsAtUs: number; endsAtUs: number | null } | { ok: false; error: string };

const DAY_PATTERN = /^(\d{4})-(\d{2})-(\d{2})$/;
const CLOCK_PATTERN = /^(\d{1,2}):(\d{2})$/;
const MINUTES_PER_DAY = 24 * 60;
const MS_PER_DAY = MINUTES_PER_DAY * 60 * 1000;

function dayToUtcMs(dateText: string): number | null {
  const match = DAY_PATTERN.exec(dateText);
  return match ? Date.UTC(Number(match[1]), Number(match[2]) - 1, Number(match[3])) : null;
}

// "2026-08-14" + 1 → "2026-08-15", by calendar arithmetic.
function addDays(dateText: string, days: number): string {
  const ms = dayToUtcMs(dateText);
  return ms === null ? dateText : new Date(ms + days * MS_PER_DAY).toISOString().slice(0, 10);
}

// "22:30" → 1350; null for blank or malformed text.
function minutesOfDay(clockText: string): number | null {
  const match = CLOCK_PATTERN.exec(clockText.trim());
  if (!match) {
    return null;
  }
  const [hour, minute] = match.slice(1).map(Number);
  return hour > 23 || minute > 59 ? null : hour * 60 + minute;
}

// 1350 → "22:30".
function clockText(minutes: number): string {
  const hour = Math.floor(minutes / 60);
  return `${String(hour).padStart(2, '0')}:${String(minutes % 60).padStart(2, '0')}`;
}

// The end date, when it says nothing the start date doesn't: blank, or the
// start's own day. Then an end time earlier than the start is the next day.
function endDateIsStartDay(value: EventTimesValue): boolean {
  const endDate = value.endDate.trim();
  return !endDate || endDate === value.startDate;
}

// The form's date and time inputs → the start and end instants.
export function composeEventTimes(value: EventTimesValue): ComposedTimes {
  const startsAtUs = pacificInputsToUs(value.startDate, value.startTime);
  if (startsAtUs === null) {
    return { ok: false, error: 'Enter a start date and time.' };
  }
  if (!value.endTime.trim()) {
    // The end date fills itself in from the start date, so on its own it
    // means nothing unless it's a later day.
    return endDateIsStartDay(value)
      ? { ok: true, startsAtUs, endsAtUs: null }
      : { ok: false, error: 'Enter an end time too, or clear the end date.' };
  }
  const endDate = value.endDate.trim() || value.startDate;
  let endsAtUs = pacificInputsToUs(endDate, value.endTime);
  if (endsAtUs === null) {
    return { ok: false, error: 'Enter a valid end date and time.' };
  }
  if (endsAtUs <= startsAtUs && endDateIsStartDay(value)) {
    endsAtUs = pacificInputsToUs(addDays(value.startDate, 1), value.endTime);
  }
  if (endsAtUs === null || endsAtUs <= startsAtUs) {
    return { ok: false, error: 'The end must be after the start.' };
  }
  return { ok: true, startsAtUs, endsAtUs };
}

// A whole date as the form holds it ("2026-08-14"), not typing on the way to
// one.
export function isDayText(text: string): boolean {
  return DAY_PATTERN.test(text);
}

// The start date was just set, from `previousStartDate` (its last whole
// date; blank the first time). The end date to show, or null to leave it:
//  - a blank end date takes the start date (Mason, 12/5/2026);
//  - an end date moves as many days as the start did, so a one-day event
//    stays one day and a festival keeps its length (EV3 OQ13, 12/6/2026);
//  - the end is never left before the start: an earlier one takes the start
//    date.
export function endDateForStartDate(
  startDate: string,
  endDate: string,
  previousStartDate = '',
): string | null {
  const start = dayToUtcMs(startDate);
  if (start === null) {
    return null;
  }
  const end = dayToUtcMs(endDate.trim());
  if (end === null) {
    return startDate;
  }
  const previous = dayToUtcMs(previousStartDate);
  const moved = previous === null ? end : end + (start - previous);
  const shown = moved <= start ? startDate : new Date(moved).toISOString().slice(0, 10);
  return shown === endDate ? null : shown;
}

// The start time just moved from `previousStartTime` to `value.startTime`:
// the end moves by as much, so the event keeps its length (Mason, 12/5/2026).
// 10 AM – 11:30 AM with the start moved to 3 PM ends at 4:30 PM. An end
// pushed past midnight moves to the next day, and back again. The end date
// and time to show, or null to leave them: no readable end time, no
// readable start time either side, or no move.
export function endAfterStartTimeMove(
  value: EventTimesValue,
  previousStartTime: string,
): Pick<EventTimesValue, 'endDate' | 'endTime'> | null {
  const from = minutesOfDay(previousStartTime);
  const to = minutesOfDay(value.startTime);
  const endMinutes = minutesOfDay(value.endTime);
  if (from === null || to === null || endMinutes === null || from === to) {
    return null;
  }
  const startDay = dayToUtcMs(value.startDate) === null ? null : value.startDate;
  const endDay = startDay ? dayToUtcMs(value.endDate.trim()) : null;
  let endDays = endDay === null ? 0 : Math.round((endDay - dayToUtcMs(startDay!)!) / MS_PER_DAY);
  if (endDays === 0 && endMinutes <= from) {
    endDays = 1; // the next morning, as composeEventTimes reads it
  }
  const total = endDays * MINUTES_PER_DAY + endMinutes + (to - from);
  const days = Math.floor(total / MINUTES_PER_DAY);
  return {
    endDate: startDay ? addDays(startDay, days) : value.endDate,
    endTime: clockText(total - days * MINUTES_PER_DAY),
  };
}

// Said under the times only when it applies: an end time earlier than the
// start, with the end date blank or the start's own day, so it ends the next
// day (a 10 PM – 2 AM night). "Ends the next day: Sat, Aug 15, 2:00 AM."
// Otherwise ''.
export function nextDayEndNote(value: EventTimesValue): string {
  if (!endDateIsStartDay(value) || !value.endTime.trim()) {
    return '';
  }
  const times = composeEventTimes(value);
  if (!times.ok || times.endsAtUs === null || pacificDayKey(times.endsAtUs) === value.startDate) {
    return '';
  }
  return `Ends the next day: ${formatEventShortDate(times.endsAtUs)}, ${formatEventTime(times.endsAtUs)}.`;
}

// A yes/no column as a table read sends it: Postgres' "t", or "true".
export function isTrue(value: string | undefined): boolean {
  return value === 't' || value === 'true';
}

// An `events` row (every value a string, as the generic table read sends it)
// → the form. An event with an end loads with its end date filled in, as a
// new one's is once its start date is picked; one with no end loads blank.
export function eventFormFromRow(row: Record<string, string>): EventFormValue {
  const startsAtUs = Number(row['starts_at_us']);
  const endsAtUs = row['ends_at_us'] ? Number(row['ends_at_us']) : null;
  const times: EventTimesValue = {
    startDate: startsAtUs ? pacificDayKey(startsAtUs) : '',
    startTime: startsAtUs ? pacificTimeOfDay(startsAtUs) : '',
    endDate: endsAtUs ? pacificDayKey(endsAtUs) : '',
    endTime: endsAtUs ? pacificTimeOfDay(endsAtUs) : '',
  };
  return {
    title: row['title'] ?? '',
    description: row['description'] ?? '',
    ...times,
    venueId: row['venue_id'] ?? '',
    seriesId: row['series_id'] ?? '',
    locationText: row['location_text'] ?? '',
    url: row['url'] ?? '',
    costText: row['cost_text'] ?? '',
    videoUrl: row['video_url'] ?? '',
    adult: isTrue(row['adult']),
  };
}

// The `events` columns the form edits, as the generic CRUD writes them.
export type EventRowValue = Record<string, string>;

// Columns that are numbers in the database. A blank one is "none": left out
// of an insert (Postgres can't read '' as a number), and sent as '' on an
// update, which the server writes as NULL.
const NUMBER_COLUMNS = ['ends_at_us', 'venue_id', 'series_id'];

// `videoUrl` is the column's value (videoColumnValue's), not the field's text.
export function eventRowValue(
  value: EventFormValue,
  times: { startsAtUs: number; endsAtUs: number | null },
  videoUrl = '',
): EventRowValue {
  return {
    title: value.title.trim(),
    description: value.description.trim(),
    starts_at_us: String(times.startsAtUs),
    ends_at_us: times.endsAtUs === null ? '' : String(times.endsAtUs),
    venue_id: value.venueId,
    series_id: value.seriesId,
    location_text: value.locationText.trim(),
    url: value.url.trim(),
    cost_text: value.costText.trim(),
    video_url: videoUrl,
    adult: String(value.adult),
  };
}

// A new event's row: blank number columns left out, and pending, like any
// other new event (said outright rather than left to the column default, so
// the offline mock's queue shows it too). Origin and the timestamps take
// their defaults (manual, now).
export function rowForCreate(row: EventRowValue, createdByPersonId: number | null): EventRowValue {
  const insert: EventRowValue = {};
  for (const [column, value] of Object.entries(row)) {
    if (!(value === '' && NUMBER_COLUMNS.includes(column))) {
      insert[column] = value;
    }
  }
  insert['status'] = 'pending';
  if (createdByPersonId !== null) {
    insert['created_by_person_id'] = String(createdByPersonId);
  }
  return insert;
}

// An edit's changes: only the columns that differ from the row as loaded,
// so a save never rewrites what the curator didn't touch.
export function rowChanges(row: EventRowValue, original: Record<string, string>): EventRowValue {
  const changes: EventRowValue = {};
  for (const [column, value] of Object.entries(row)) {
    const before =
      column === 'adult' ? String(isTrue(original[column])) : (original[column] ?? '');
    if (before !== value) {
      changes[column] = value;
    }
  }
  return changes;
}

// One assignment row: an event's link to a category (or scene tag).
export interface AssignmentRow {
  // The assignment row's own id.
  id: string;
  // The category's or scene tag's id.
  tagId: number;
}

export interface AssignmentChanges {
  add: number[];
  // Assignment row ids.
  remove: string[];
}

// The checkbox state → the rows to add and delete. Only tags the form shows
// are touched: an assignment to a turned-off category (not on the form)
// stays as it is.
export function assignmentChanges(
  existing: AssignmentRow[],
  shownTagIds: number[],
  selectedTagIds: number[],
): AssignmentChanges {
  const selected = new Set(selectedTagIds);
  const shown = new Set(shownTagIds);
  const assigned = new Set(existing.map((row) => row.tagId));
  return {
    add: selectedTagIds.filter((tagId) => shown.has(tagId) && !assigned.has(tagId)),
    remove: existing
      .filter((row) => shown.has(row.tagId) && !selected.has(row.tagId))
      .map((row) => row.id),
  };
}

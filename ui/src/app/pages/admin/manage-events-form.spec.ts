import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import {
  VIDEO_ERROR_BAD_URL,
  VIDEO_ERROR_HOST_NOT_SUPPORTED,
  videoErrorMessage,
} from '../../core/utils/video-links';
import {
  assignmentChanges,
  composeEventTimes,
  EMPTY_EVENT_FORM,
  endAfterStartTimeMove,
  endDateForStartDate,
  eventFormFromRow,
  EventFormValue,
  eventRowValue,
  isDayText,
  NEW_EVENT_FORM,
  nextDayEndNote,
  rowChanges,
  rowForCreate,
  videoColumnValue,
} from './manage-events-form';

function utc(year: number, month: number, day: number, hour = 0, minute = 0): number {
  return Date.UTC(year, month - 1, day, hour, minute) * 1000;
}

function form(fields: Partial<EventFormValue>): EventFormValue {
  return { ...EMPTY_EVENT_FORM, title: 'Leather Night', ...fields };
}

describe('manage-events-form', () => {
  describe('composeEventTimes', () => {
    it('turns Seattle wall-clock inputs into instants, summer and winter', () => {
      expect(composeEventTimes(form({ startDate: '2026-08-14', startTime: '21:00' }))).toEqual({
        ok: true,
        startsAtUs: utc(2026, 8, 15, 4),
        endsAtUs: null,
      });
      expect(composeEventTimes(form({ startDate: '2026-12-24', startTime: '19:30' }))).toEqual({
        ok: true,
        startsAtUs: utc(2026, 12, 25, 3, 30),
        endsAtUs: null,
      });
    });

    it('gets both 2026 DST weekends right', () => {
      // Spring forward: Sat Mar 7 is PST, Sun Mar 8 PDT.
      const spring = composeEventTimes(
        form({ startDate: '2026-03-07', startTime: '22:00', endTime: '03:00' }),
      );
      expect(spring).toEqual({
        ok: true,
        startsAtUs: utc(2026, 3, 8, 6),
        endsAtUs: utc(2026, 3, 8, 10),
      });
      // Fall back: Sat Oct 31 is PDT, Sun Nov 1 PST.
      const fall = composeEventTimes(
        form({ startDate: '2026-10-31', startTime: '22:00', endTime: '03:00' }),
      );
      expect(fall).toEqual({
        ok: true,
        startsAtUs: utc(2026, 11, 1, 5),
        endsAtUs: utc(2026, 11, 1, 11),
      });
    });

    it('reads an end time alone as the same day, or the next morning when earlier', () => {
      const evening = composeEventTimes(
        form({ startDate: '2026-08-14', startTime: '18:00', endTime: '21:00' }),
      );
      expect(evening).toMatchObject({ ok: true, endsAtUs: utc(2026, 8, 15, 4) });
      const lateNight = composeEventTimes(
        form({ startDate: '2026-08-14', startTime: '22:00', endTime: '02:00' }),
      );
      expect(lateNight).toMatchObject({ ok: true, endsAtUs: utc(2026, 8, 15, 9) });
      // Across a month end.
      const monthEnd = composeEventTimes(
        form({ startDate: '2026-08-31', startTime: '22:00', endTime: '01:00' }),
      );
      expect(monthEnd).toMatchObject({ ok: true, endsAtUs: utc(2026, 9, 1, 8) });
    });

    it('takes an end date for a multi-day event', () => {
      const festival = composeEventTimes(
        form({
          startDate: '2026-08-14',
          startTime: '10:00',
          endDate: '2026-08-16',
          endTime: '18:00',
        }),
      );
      expect(festival).toMatchObject({ ok: true, endsAtUs: utc(2026, 8, 17, 1) });
    });

    it('reads an end date on the start’s own day like no end date', () => {
      // The end date fills itself in from the start date, so an end time
      // cleared under it means no end, and an earlier end time is the next
      // morning.
      expect(
        composeEventTimes(
          form({ startDate: '2026-08-14', startTime: '20:00', endDate: '2026-08-14' }),
        ),
      ).toEqual({ ok: true, startsAtUs: utc(2026, 8, 15, 3), endsAtUs: null });
      expect(
        composeEventTimes(
          form({
            startDate: '2026-08-14',
            startTime: '22:00',
            endDate: '2026-08-14',
            endTime: '02:00',
          }),
        ),
      ).toMatchObject({ ok: true, endsAtUs: utc(2026, 8, 15, 9) });
    });

    it('explains what is wrong', () => {
      expect(composeEventTimes(form({ startDate: '2026-08-14' }))).toEqual({
        ok: false,
        error: 'Enter a start date and time.',
      });
      expect(
        composeEventTimes(
          form({ startDate: '2026-08-14', startTime: '20:00', endDate: '2026-08-15' }),
        ),
      ).toEqual({ ok: false, error: 'Enter an end time too, or clear the end date.' });
      expect(
        composeEventTimes(
          form({
            startDate: '2026-08-14',
            startTime: '20:00',
            endDate: '2026-08-13',
            endTime: '21:00',
          }),
        ),
      ).toEqual({ ok: false, error: 'The end must be after the start.' });
    });
  });

  describe('a new event’s times', () => {
    it('start at 10 AM – 11 AM, with no date', () => {
      expect(NEW_EVENT_FORM).toEqual({
        ...EMPTY_EVENT_FORM,
        startTime: '10:00',
        endTime: '11:00',
      });
    });
  });

  describe('endDateForStartDate', () => {
    it('gives the end date the start date when it is blank or earlier', () => {
      expect(endDateForStartDate('2026-08-14', '')).toBe('2026-08-14');
      expect(endDateForStartDate('2026-08-14', '2026-08-10')).toBe('2026-08-14');
      // Across a year end.
      expect(endDateForStartDate('2027-01-02', '2026-12-31')).toBe('2027-01-02');
    });

    it('leaves an end date on or after the start date, or a start date not yet whole', () => {
      expect(endDateForStartDate('2026-08-14', '2026-08-14')).toBeNull();
      expect(endDateForStartDate('2026-08-14', '2026-08-16')).toBeNull();
      expect(endDateForStartDate('', '2026-08-16')).toBeNull();
      expect(endDateForStartDate('', '')).toBeNull();
      // Half-typed: the picker reads "1/12/202" as the year 202.
      expect(endDateForStartDate('202-01-12', '2026-08-16', '2026-08-14')).toBeNull();
    });

    // EV3 OQ13: once both dates are set, the end keeps its distance.
    it('moves a set end date as many days as the start date moved', () => {
      // A one-day event moved a week earlier stays one day.
      expect(endDateForStartDate('2026-12-11', '2026-12-18', '2026-12-18')).toBe('2026-12-11');
      // A three-day festival moved later keeps its three days.
      expect(endDateForStartDate('2026-12-22', '2026-12-20', '2026-12-18')).toBe('2026-12-24');
      // An overnight end (the next morning) stays the next morning.
      expect(endDateForStartDate('2026-12-31', '2026-12-19', '2026-12-18')).toBe('2027-01-01');
      // Across the spring clock change, by calendar days.
      expect(endDateForStartDate('2027-03-14', '2027-03-08', '2027-03-06')).toBe('2027-03-16');
    });

    it('leaves the end date when the start date did not move', () => {
      expect(endDateForStartDate('2026-12-18', '2026-12-20', '2026-12-18')).toBeNull();
    });

    it('never leaves the end before the start', () => {
      // It was already before the start: it takes the start date.
      expect(endDateForStartDate('2026-12-20', '2026-12-10', '2026-12-18')).toBe('2026-12-20');
    });

    it('treats a start date set for the first time as before', () => {
      expect(endDateForStartDate('2026-12-18', '2026-12-20', '')).toBeNull();
      expect(endDateForStartDate('2026-12-18', '2026-12-10', '')).toBe('2026-12-18');
    });
  });

  describe('isDayText', () => {
    it('accepts a whole date only', () => {
      expect(isDayText('2026-08-14')).toBe(true);
      expect(isDayText('')).toBe(false);
      expect(isDayText('202-01-12')).toBe(false);
    });
  });

  describe('endAfterStartTimeMove', () => {
    const times = (fields: Partial<EventFormValue>) =>
      form({ startDate: '2026-08-14', endDate: '2026-08-14', ...fields });

    it('moves the end by as much as the start moved', () => {
      // Mason's two examples: 10–11 with the start at 2 PM ends at 3 PM, and
      // 10–11:30 with the start at 3 PM ends at 4:30 PM.
      expect(
        endAfterStartTimeMove(times({ startTime: '14:00', endTime: '11:00' }), '10:00'),
      ).toEqual({ endDate: '2026-08-14', endTime: '15:00' });
      expect(
        endAfterStartTimeMove(times({ startTime: '15:00', endTime: '11:30' }), '10:00'),
      ).toEqual({ endDate: '2026-08-14', endTime: '16:30' });
      // Earlier works the same way.
      expect(
        endAfterStartTimeMove(times({ startTime: '08:15', endTime: '11:00' }), '10:00'),
      ).toEqual({ endDate: '2026-08-14', endTime: '09:15' });
    });

    it('moves the end date past midnight and back', () => {
      const late = endAfterStartTimeMove(times({ startTime: '23:30', endTime: '11:00' }), '10:00');
      expect(late).toEqual({ endDate: '2026-08-15', endTime: '00:30' });
      const back = endAfterStartTimeMove(times({ startTime: '21:00', ...late }), '23:30');
      expect(back).toEqual({ endDate: '2026-08-14', endTime: '22:00' });
      // A 10 PM – 2 AM night with the end date on the start's day (read as
      // the next morning) keeps its four hours.
      expect(
        endAfterStartTimeMove(times({ startTime: '21:00', endTime: '02:00' }), '22:00'),
      ).toEqual({ endDate: '2026-08-15', endTime: '01:00' });
      // Across a month end.
      expect(
        endAfterStartTimeMove(
          form({
            startDate: '2026-08-31',
            endDate: '2026-08-31',
            startTime: '23:00',
            endTime: '11:00',
          }),
          '10:00',
        ),
      ).toEqual({ endDate: '2026-09-01', endTime: '00:00' });
    });

    it('keeps a multi-day event’s days', () => {
      expect(
        endAfterStartTimeMove(
          times({ startTime: '12:00', endDate: '2026-08-16', endTime: '18:00' }),
          '10:00',
        ),
      ).toEqual({ endDate: '2026-08-16', endTime: '20:00' });
    });

    it('moves only the end time while there is no start date', () => {
      expect(
        endAfterStartTimeMove(form({ startTime: '14:00', endTime: '11:00' }), '10:00'),
      ).toEqual({ endDate: '', endTime: '15:00' });
    });

    it('leaves the end when there is nothing to move it by', () => {
      // No end time (it was cleared), no readable start time either side, or no move.
      expect(endAfterStartTimeMove(times({ startTime: '14:00', endTime: '' }), '10:00')).toBeNull();
      expect(endAfterStartTimeMove(times({ startTime: '14:00', endTime: '11:00' }), '')).toBeNull();
      expect(endAfterStartTimeMove(times({ startTime: '', endTime: '11:00' }), '10:00')).toBeNull();
      expect(
        endAfterStartTimeMove(times({ startTime: '10:00', endTime: '11:00' }), '10:00'),
      ).toBeNull();
    });
  });

  describe('nextDayEndNote', () => {
    it('speaks up only when an end time alone rolls past midnight', () => {
      expect(
        nextDayEndNote(form({ startDate: '2026-08-14', startTime: '22:00', endTime: '02:00' })),
      ).toBe('Ends the next day: Sat, Aug 15, 2:00 AM.');
      // Across a month end.
      expect(
        nextDayEndNote(form({ startDate: '2026-08-31', startTime: '21:00', endTime: '01:30' })),
      ).toBe('Ends the next day: Tue, Sep 1, 1:30 AM.');
    });

    it('speaks up the same when the end date is the start’s own day', () => {
      expect(
        nextDayEndNote(
          form({
            startDate: '2026-08-14',
            startTime: '22:00',
            endDate: '2026-08-14',
            endTime: '02:00',
          }),
        ),
      ).toBe('Ends the next day: Sat, Aug 15, 2:00 AM.');
    });

    it('says nothing for a same-day end, a later end date, or times not yet whole', () => {
      expect(
        nextDayEndNote(form({ startDate: '2026-08-14', startTime: '19:00', endTime: '21:00' })),
      ).toBe('');
      expect(
        nextDayEndNote(
          form({
            startDate: '2026-08-14',
            startTime: '22:00',
            endDate: '2026-08-15',
            endTime: '02:00',
          }),
        ),
      ).toBe('');
      expect(nextDayEndNote(form({ startDate: '2026-08-14', startTime: '22:00' }))).toBe('');
      expect(nextDayEndNote(form({ startDate: '2026-08-14', endTime: '02:00' }))).toBe('');
      expect(nextDayEndNote(form({ startTime: '22:00', endTime: '02:00' }))).toBe('');
    });
  });

  describe('videoColumnValue', () => {
    it('stores nothing for a blank field', () => {
      expect(videoColumnValue('')).toEqual({ ok: true, videoUrl: '' });
      expect(videoColumnValue('   ')).toEqual({ ok: true, videoUrl: '' });
    });

    it('stores a Vimeo link in its canonical form', () => {
      expect(videoColumnValue(' https://player.vimeo.com/video/76979871 ')).toEqual({
        ok: true,
        videoUrl: 'https://vimeo.com/76979871',
      });
    });

    it('refuses another site, and a link that names no one video, saying which', () => {
      expect(videoColumnValue('https://www.tiktok.com/@someone/video/1')).toEqual({
        ok: false,
        error: videoErrorMessage(VIDEO_ERROR_HOST_NOT_SUPPORTED),
      });
      expect(videoColumnValue('https://www.youtube.com/@someone')).toEqual({
        ok: false,
        error: videoErrorMessage(VIDEO_ERROR_BAD_URL),
      });
    });
  });

  it('loads an events row into the form in Seattle time', () => {
    const row = {
      id: '7',
      title: 'Leather Night',
      description: 'Coat check at the door.',
      starts_at_us: String(pacificWallClockToUs(2026, 8, 14, 21)),
      ends_at_us: String(pacificWallClockToUs(2026, 8, 15, 2)),
      venue_id: '1',
      series_id: '',
      location_text: '',
      url: '',
      cost_text: '$10 cover',
      video_url: 'https://vimeo.com/76979871',
    };
    // A 9 PM – 2 AM night: the end date says the next day.
    expect(eventFormFromRow(row)).toEqual({
      title: 'Leather Night',
      description: 'Coat check at the door.',
      startDate: '2026-08-14',
      startTime: '21:00',
      endDate: '2026-08-15',
      endTime: '02:00',
      venueId: '1',
      seriesId: '',
      locationText: '',
      url: '',
      costText: '$10 cover',
      videoUrl: 'https://vimeo.com/76979871',
      adult: false,
    });
    expect(eventFormFromRow({ starts_at_us: row.starts_at_us }).videoUrl).toBe('');
    expect(eventFormFromRow({ ...row, ends_at_us: '' })).toMatchObject({
      endDate: '',
      endTime: '',
    });
  });

  it('fills in the end date whenever there is an end', () => {
    const at = (day: number, hour: number) => String(pacificWallClockToUs(2026, 8, day, hour));
    const times = (startsAt: string, endsAt: string) => {
      const value = eventFormFromRow({ starts_at_us: startsAt, ends_at_us: endsAt });
      return [value.endDate, value.endTime];
    };
    // Same evening.
    expect(times(at(14, 19), at(14, 21))).toEqual(['2026-08-14', '21:00']);
    // A 9 PM – 2 AM night.
    expect(times(at(14, 21), at(15, 2))).toEqual(['2026-08-15', '02:00']);
    // A festival: the next day, but later than the start time.
    expect(times(at(14, 10), at(15, 18))).toEqual(['2026-08-15', '18:00']);
    expect(times(at(14, 10), at(16, 18))).toEqual(['2026-08-16', '18:00']);
    // Each loads and saves back to the same instants.
    for (const [startsAt, endsAt] of [
      [at(14, 19), at(14, 21)],
      [at(14, 21), at(15, 2)],
      [at(14, 10), at(15, 18)],
    ]) {
      const value = eventFormFromRow({ starts_at_us: startsAt, ends_at_us: endsAt });
      expect(composeEventTimes(value)).toEqual({
        ok: true,
        startsAtUs: Number(startsAt),
        endsAtUs: Number(endsAt),
      });
    }
  });

  describe('the row it writes', () => {
    const times = { startsAtUs: 1_000, endsAtUs: null };

    it('leaves blank number columns out of a new pending row, and records who entered it', () => {
      const row = eventRowValue(form({ title: '  Leather Night ', costText: 'Free' }), times);
      expect(rowForCreate(row, 3)).toEqual({
        title: 'Leather Night',
        description: '',
        starts_at_us: '1000',
        location_text: '',
        url: '',
        cost_text: 'Free',
        // Text, so '' (none) is written as it is.
        video_url: '',
        adult: 'false',
        status: 'pending',
        created_by_person_id: '3',
      });
      expect(rowForCreate(row, null)['created_by_person_id']).toBeUndefined();
    });

    it('writes the video link it is given, which is the canonical one', () => {
      const video = videoColumnValue('https://youtu.be/dQw4w9WgXcQ?t=42');
      expect(video).toEqual({ ok: true, videoUrl: 'https://www.youtube.com/watch?v=dQw4w9WgXcQ' });
      const row = eventRowValue(form({}), times, video.ok ? video.videoUrl : '');
      expect(row['video_url']).toBe('https://www.youtube.com/watch?v=dQw4w9WgXcQ');
      // Unchanged when it was already saved that way.
      expect(
        rowChanges(row, { ...row, video_url: 'https://www.youtube.com/watch?v=dQw4w9WgXcQ' }),
      ).toEqual({});
    });

    it('sends only what changed on an edit, a cleared number column as blank', () => {
      const original = {
        id: '7',
        title: 'Leather Night',
        description: '',
        starts_at_us: '1000',
        ends_at_us: '5000',
        venue_id: '1',
        series_id: '',
        location_text: '',
        url: '',
        cost_text: '',
        status: 'approved',
      };
      const edited = eventRowValue(form({ venueId: '', costText: '$10' }), times);
      expect(rowChanges(edited, original)).toEqual({
        ends_at_us: '',
        venue_id: '',
        cost_text: '$10',
      });
    });

    it('sends an emptied text column as blank', () => {
      const original = { title: 'Leather Night', description: 'Dress code encouraged.' };
      expect(rowChanges({ title: 'Leather Night', description: '' }, original)).toEqual({
        description: '',
      });
    });
  });

  describe('assignmentChanges', () => {
    const existing = [
      { id: 'a', tagId: 1 },
      { id: 'b', tagId: 2 },
      // A turned-off category: not on the form.
      { id: 'c', tagId: 99 },
    ];

    it('adds the newly checked and deletes the unchecked', () => {
      expect(assignmentChanges(existing, [1, 2, 3], [1, 3])).toEqual({ add: [3], remove: ['b'] });
    });

    it('leaves an assignment the form does not show alone', () => {
      expect(assignmentChanges(existing, [1, 2, 3], []).remove).toEqual(['a', 'b']);
    });

    it('writes nothing for an event left with no tags of its own', () => {
      expect(assignmentChanges([], [1, 2, 3], [])).toEqual({ add: [], remove: [] });
    });
  });

  // EV7.
  it('reads and writes the 18+ mark, sending it only when it changed', () => {
    const times = { startsAtUs: 1, endsAtUs: null };
    expect(eventFormFromRow({ adult: 't' }).adult).toBe(true);
    expect(eventFormFromRow({ adult: 'true' }).adult).toBe(true);
    expect(eventFormFromRow({}).adult).toBe(false);
    const row = eventRowValue({ ...EMPTY_EVENT_FORM, adult: true }, times);
    expect(row['adult']).toBe('true');
    expect(rowChanges(row, { ...row, adult: 't' })).toEqual({});
    expect(rowChanges(row, { ...row, adult: 'f' })).toEqual({ adult: 'true' });
  });
});

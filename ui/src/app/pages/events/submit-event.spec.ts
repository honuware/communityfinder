import { EventSettingsService } from '../../core/services/event-settings.service';
import { AdultEventsMockStore } from '../../core/mock/adult-events-mock-store';
import { TestBed } from '@angular/core/testing';
import { By } from '@angular/platform-browser';
import { provideRouter } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { Observable, of, throwError, NEVER } from 'rxjs';
import { vi } from 'vitest';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { SimpleDateComponent } from '@honuware/ui/controls';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { ImageTooLargeError, PhotoUploadComponent } from '@honuware/ui/photos';
import {
  EVENT_SUBMISSIONS_ACCESS,
  FlyerImageType,
  FlyerResult,
  SubmissionProblem,
  SubmissionRequest,
  SubmissionResult,
} from '../../core/event-submissions-access/event-submissions-access';
import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import { VIDEO_ERROR_HOST_NOT_SUPPORTED, videoErrorMessage } from '../../core/utils/video-links';
import {
  FLYER_TYPE_MESSAGE,
  FLYER_UNREADABLE_MESSAGE,
  MAX_SUBMISSION_DATES,
} from './submit-event-form';
import { SubmitEventPage } from './submit-event';
import routes from './events.routes';

const MEMBER = { isAuth: true, personId: 2, firstName: 'Ada' };
const SIGNED_OUT = { isAuth: false };

const LANTERN_ROOM = { id: 1, name: 'The Lantern Room', address: '' };

const RESULT: SubmissionResult = {
  submission_id: 7,
  event_ids: [41, 42],
  ignored_category_slugs: [],
  ignored_scene_tag_slugs: [],
  possible_duplicates: [
    {
      date_index: 1,
      event_id: 103,
      title: 'Leather Night',
      starts_at_us: pacificWallClockToUs(2026, 8, 14, 21),
    },
  ],
};

function refusal(fields: Partial<SubmissionProblem>): SubmissionProblem {
  return { status: 400, error_code: '', field: '', date_index: null, detail: 'No', ...fields };
}

interface Options {
  authData?: object;
  accepting?: boolean[];
  submit?: (request: SubmissionRequest) => Observable<SubmissionResult>;
  attachFlyer?: () => Observable<FlyerResult>;
}

// The submissions access is a stub: getStatus answers from `accepting` in
// turn (the last answer repeats), and submit and attachFlyer as given.
function configure({ authData = MEMBER, accepting = [true], submit, attachFlyer }: Options = {}) {
  const answers = [...accepting];
  const access = {
    getStatus: vi.fn(() => of(answers.length > 1 ? answers.shift()! : answers[0])),
    submit: vi.fn(submit ?? (() => of(RESULT))),
    getMine: vi.fn(() => of([])),
    withdraw: vi.fn(),
    attachFlyer: vi.fn(
      (_submissionId: number, _imageData: ArrayBuffer, _imageType: FlyerImageType) =>
        attachFlyer?.() ?? of({ submission_id: 7, event_ids: [41, 42] }),
    ),
  };
  TestBed.configureTestingModule({
    providers: [
      provideRouter([{ path: 'events', children: routes }]),
      provideNoopAnimations(),
      provideHonuwareAccessMock({}),
      provideCommunityAccess(true),
      { provide: HONUWARE_API_BASE, useValue: '/api' },
      { provide: AuthService, useValue: { authData$: of(authData) } },
      { provide: EVENT_SUBMISSIONS_ACCESS, useValue: access },
    ],
  });
  return access;
}

async function open(options: Options = {}) {
  const access = configure(options);
  const harness = await RouterTestingHarness.create();
  const page = await harness.navigateByUrl('/events/submit', SubmitEventPage);
  return { access, harness, page, element: harness.routeNativeElement as HTMLElement };
}

// The fewest fields that send: a title, the fall-back night, a venue, the
// agreement.
function fillIn(page: SubmitEventPage) {
  page.form.patchValue({ title: 'Leather Night', agreed: true });
  page.dateRows
    .at(0)
    .setValue({ date: '2026-10-31', startTime: '22:00', endDate: '', endTime: '03:00' });
  page.onVenueSelected({ option: { value: LANTERN_ROOM } } as never);
}

function text(element: Element | null | undefined): string {
  return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

// A date row's picker boxes: start date, end date, then start time, end time.
function pickerInputs(element: HTMLElement, row = 0): HTMLInputElement[] {
  return Array.from(
    element.querySelectorAll('.submit-event__date')[row].querySelectorAll('hw-simple-date input'),
  );
}

// What a picker box shows, with the time's narrow space before AM/PM made plain.
function shown(input: HTMLInputElement): string {
  return input.value.replace(/\s+/g, ' ');
}

function typeInto(harness: RouterTestingHarness, input: HTMLInputElement, value: string) {
  input.value = value;
  input.dispatchEvent(new Event('input', { bubbles: true }));
  harness.detectChanges();
}

// The flyer picker (hw-photo-upload, held back), and a file chosen in it.
function flyerPicker(harness: RouterTestingHarness): PhotoUploadComponent {
  return harness.fixture.debugElement.query(By.directive(PhotoUploadComponent))
    .componentInstance as PhotoUploadComponent;
}

// jsdom has no canvas to shrink a flyer on, so the picker's prepare step
// (CM3 Phase 2 §13.3; @honuware/ui's own specs cover it) is stood in for: it
// hands back these bytes as the JPEG, or fails with `failure`.
const PREPARED_FLYER = [9, 8, 7];

function chooseFlyer(
  harness: RouterTestingHarness,
  name: string,
  type: string,
  failure?: unknown,
): File {
  const file = new File([new Uint8Array([1, 2, 3, 4, 5])], name, { type });
  const picker = flyerPicker(harness);
  picker.pendingFile = file;
  vi.spyOn(picker, 'preparePendingPhoto').mockReturnValue(
    failure
      ? throwError(() => failure)
      : of({ buffer: new Uint8Array(PREPARED_FLYER).buffer, imageType: 'jpeg' as const }),
  );
  return file;
}

describe('SubmitEventPage', () => {
  afterEach(() => vi.restoreAllMocks());

  describe('before the form', () => {
    it('explains and offers sign-in and registration when signed out', async () => {
      const { element } = await open({ authData: SIGNED_OUT });
      const notice = element.querySelector('.submit-event__signed-out')!;
      expect(text(notice)).toContain('To submit an event, sign in or create an account.');
      const links = Array.from(notice.querySelectorAll('a')).map((link) => [
        text(link),
        link.getAttribute('href'),
      ]);
      expect(links).toEqual([
        ['Sign in', '/login?returnUrl=%2Fevents%2Fsubmit'],
        ['Create an account', '/register'],
      ]);
      expect(element.querySelector('form')).toBeNull();
    });

    it('says the form is the only way in, signed in or not', async () => {
      const { element } = await open({ authData: SIGNED_OUT });
      expect(text(element.querySelector('.submit-event__intake'))).toContain(
        'This form is the only way we take event listings.',
      );
    });

    it('shows the paused notice on load, and the form once they are back on', async () => {
      const { access, harness, element } = await open({ accepting: [false, true] });
      expect(text(element.querySelector('.submit-event__paused'))).toContain(
        "We're not taking event submissions right now. Please check back soon.",
      );
      expect(element.querySelector('form')).toBeNull();

      Array.from(element.querySelectorAll('button'))
        .find((button) => text(button) === 'Check again')!
        .click();
      harness.detectChanges();
      expect(access.getStatus).toHaveBeenCalledTimes(2);
      expect(element.querySelector('.submit-event__paused')).toBeNull();
      expect(element.querySelector('form')).not.toBeNull();
    });

    it('shows the paused notice to a signed-out visitor too', async () => {
      const { element } = await open({ authData: SIGNED_OUT, accepting: [false] });
      expect(element.querySelector('.submit-event__paused')).not.toBeNull();
      expect(element.querySelector('.submit-event__signed-out')).toBeNull();
    });

    it('sets the page title', async () => {
      await open();
      expect(document.title).toContain('Submit an event');
    });

    it('asks how they know about it, the organizer first', async () => {
      const { page } = await open();
      expect(page.relationships.map((entry) => entry.label)).toEqual([
        "I'm the organizer",
        'I work at the venue',
        "I'm performing",
        "I'm going",
        'Something else',
      ]);
      expect(page.form.controls.relationship.value).toBe('organizer');
    });
  });

  describe('the form', () => {
    it('sends Seattle wall-clock dates as instants, across the fall-back night', async () => {
      const { access, page } = await open();
      fillIn(page);
      page.addDate();
      page.dateRows
        .at(1)
        .setValue({ date: '2026-03-07', startTime: '22:00', endDate: '', endTime: '03:00' });
      page.send();
      expect(access.submit).toHaveBeenCalledTimes(1);
      expect(access.submit.mock.calls[0][0]).toEqual({
        title: 'Leather Night',
        dates: [
          {
            starts_at_us: Date.UTC(2026, 10, 1, 5) * 1000,
            ends_at_us: Date.UTC(2026, 10, 1, 11) * 1000,
          },
          {
            starts_at_us: Date.UTC(2026, 2, 8, 6) * 1000,
            ends_at_us: Date.UTC(2026, 2, 8, 10) * 1000,
          },
        ],
        venue_id: 1,
        relationship: 'organizer',
        regular_thing: false,
        agreed: true,
      });
    });

    it(`takes up to ${MAX_SUBMISSION_DATES} dates`, async () => {
      const { harness, page, element } = await open();
      expect(text(element.querySelector('.submit-event__group .submit-event__hint'))).toContain(
        'Up to 12 dates.',
      );
      for (let added = 0; added < MAX_SUBMISSION_DATES + 2; added++) {
        page.addDate();
      }
      harness.detectChanges();
      expect(page.dateRows.length).toBe(MAX_SUBMISSION_DATES);
      expect(element.querySelectorAll('.submit-event__date').length).toBe(MAX_SUBMISSION_DATES);
      const add = Array.from(element.querySelectorAll('button')).find((button) =>
        text(button).includes('Add another date'),
      )!;
      expect(add.disabled).toBe(true);

      page.removeDate(0);
      harness.detectChanges();
      expect(add.disabled).toBe(false);
    });

    it('caps each kind of tag at 3', async () => {
      const { harness, page, element } = await open();
      const chips = () =>
        Array.from(
          element.querySelectorAll('mat-chip-listbox[aria-label="Categories"] mat-chip-option'),
        );
      expect(chips().length).toBeGreaterThan(3);
      expect(chips().filter((chip) => chip.classList.contains('mat-mdc-chip-disabled'))).toEqual(
        [],
      );

      for (const slug of ['bar', 'drag', 'community']) {
        page.toggleCategory(slug, true);
      }
      harness.detectChanges();
      const disabled = chips().filter((chip) => chip.classList.contains('mat-mdc-chip-disabled'));
      expect(disabled.length).toBe(chips().length - 3);

      page.toggleCategory('drag', false);
      harness.detectChanges();
      expect(chips().some((chip) => chip.classList.contains('mat-mdc-chip-disabled'))).toBe(false);
    });

    it('hides the honeypot from people and sends it only when filled in', async () => {
      const { access, page, element } = await open();
      const honeypot = element.querySelector('.submit-event__website')!;
      expect(honeypot.getAttribute('aria-hidden')).toBe('true');
      const input = honeypot.querySelector('input')!;
      expect(input.getAttribute('tabindex')).toBe('-1');
      expect(input.getAttribute('autocomplete')).toBe('off');
      expect(getComputedStyle(honeypot).position).toBe('absolute');

      fillIn(page);
      page.send();
      expect('website' in access.submit.mock.calls[0][0]).toBe(false);
    });

    it('picks dates and times with the honuware pickers: the dates on one line, then the times', async () => {
      const { harness, element } = await open();
      const row = element.querySelector('.submit-event__date')!;
      const pickers = harness
        .routeDebugElement!.queryAll(By.directive(SimpleDateComponent))
        .map((picker) => picker.componentInstance as SimpleDateComponent);
      expect(pickers.map((picker) => picker.type)).toEqual(['date', 'date', 'time', 'time']);
      expect(pickers[2].timeIncrementMinutes).toBe(15);
      const lines = Array.from(row.querySelectorAll('.date-time-pair')).map((line) =>
        Array.from(line.querySelectorAll('hw-simple-date mat-label')).map(text),
      );
      expect(lines).toEqual([
        ['Start date', 'End date'],
        ['Start time', 'End time'],
      ]);
      const fields = Array.from(row.querySelectorAll('hw-simple-date mat-form-field'));
      expect(row.querySelectorAll('mat-datepicker-toggle').length).toBe(2);
      expect(row.querySelectorAll('mat-timepicker-toggle').length).toBe(2);
      for (const field of fields) {
        expect(field.classList).toContain('mat-form-field-appearance-outline');
      }
    });

    it('starts the first date at 10 AM – 11 AM, with no date', async () => {
      const { harness, page, element } = await open();
      expect(pickerInputs(element).map(shown)).toEqual(['', '', '10:00 AM', '11:00 AM']);
      page.addDate();
      harness.detectChanges();
      expect(pickerInputs(element, 1).map(shown)).toEqual(['', '', '10:00 AM', '11:00 AM']);
      expect(page.dateRows.at(1).getRawValue()).toEqual({
        date: '',
        startTime: '10:00',
        endDate: '',
        endTime: '11:00',
      });
    });

    // EV3 OQ12: a regular thing's dates share their hours.
    it('starts another date at the times of the row above it, with no date', async () => {
      const { harness, page, element } = await open();
      const [startDate, , startTime, endTime] = pickerInputs(element);
      typeInto(harness, startDate, '1/15/2027');
      typeInto(harness, startTime, '9:00 PM');
      typeInto(harness, endTime, '2:00 AM');
      page.addDate();
      harness.detectChanges();
      expect(pickerInputs(element, 1).map(shown)).toEqual(['', '', '9:00 PM', '2:00 AM']);
      expect(page.dateRows.at(1).getRawValue()).toEqual({
        date: '',
        startTime: '21:00',
        endDate: '',
        endTime: '02:00',
      });
      // Its start date makes it the same overnight night, a week on.
      typeInto(harness, pickerInputs(element, 1)[0], '1/22/2027');
      harness.detectChanges();
      expect(text(element.querySelectorAll('.submit-event__end-note')[1])).toBe(
        'Ends the next day: Sat, Jan 23, 2:00 AM.',
      );
      // Its start time moves from the copied one.
      typeInto(harness, pickerInputs(element, 1)[2], '10:00 PM');
      expect(page.dateRows.at(1).controls.endTime.value).toBe('03:00');
    });

    it('gives a blank end date the start date, then moves it as far as the start moves', async () => {
      const { harness, page, element } = await open();
      const [startDate, endDate] = pickerInputs(element);
      typeInto(harness, startDate, '10/30/2026');
      expect(shown(pickerInputs(element)[1])).toBe('10/30/2026');
      typeInto(harness, startDate, '11/6/2026');
      expect(page.dateRows.at(0).controls.endDate.value).toBe('2026-11-06');
      // A three-day festival keeps its length (EV3 OQ13).
      typeInto(harness, endDate, '11/8/2026');
      typeInto(harness, startDate, '11/13/2026');
      expect(shown(pickerInputs(element)[1])).toBe('11/15/2026');
      expect(page.dateRows.at(0).controls.endDate.value).toBe('2026-11-15');
    });

    it('moves each row’s end date from its own start date', async () => {
      const { harness, page, element } = await open();
      typeInto(harness, pickerInputs(element)[0], '11/6/2026');
      page.addDate();
      harness.detectChanges();
      const [startDate, endDate] = pickerInputs(element, 1);
      typeInto(harness, startDate, '11/13/2026');
      typeInto(harness, endDate, '11/14/2026');
      typeInto(harness, startDate, '11/20/2026');
      expect(page.dateRows.at(1).controls.endDate.value).toBe('2026-11-21');
      expect(page.dateRows.at(0).controls.endDate.value).toBe('2026-11-06');
    });

    it('moves each row’s end time by as much as its start time moves', async () => {
      const { harness, page, element } = await open();
      page.addDate();
      harness.detectChanges();
      // Row 2: 10–11:30, start to 3 PM: ends at 4:30 PM.
      const [startDate, , startTime, endTime] = pickerInputs(element, 1);
      typeInto(harness, startDate, '11/6/2026');
      typeInto(harness, endTime, '11:30 AM');
      typeInto(harness, startTime, '3:00 PM');
      expect(shown(pickerInputs(element, 1)[3])).toBe('4:30 PM');
      expect(page.dateRows.at(1).getRawValue()).toEqual({
        date: '2026-11-06',
        startTime: '15:00',
        endDate: '2026-11-06',
        endTime: '16:30',
      });
      // Row 1 is untouched.
      expect(page.dateRows.at(0).controls.endTime.value).toBe('11:00');
    });

    it('sends what was typed and picked into the pickers', async () => {
      const { access, harness, page, element } = await open();
      const [startDate, , startTime, endTime] = pickerInputs(element);
      typeInto(harness, startDate, '10/31/2026');
      typeInto(harness, startTime, '10:00 PM');
      typeInto(harness, endTime, '3:00 AM');
      // A pick from the calendar sets the picker's own control.
      const endDatePicker = harness.routeDebugElement!.queryAll(
        By.directive(SimpleDateComponent),
      )[1].componentInstance as SimpleDateComponent;
      endDatePicker.dateControl.setValue(new Date(2026, 10, 1));
      expect(page.dateRows.at(0).getRawValue()).toEqual({
        date: '2026-10-31',
        startTime: '22:00',
        endDate: '2026-11-01',
        endTime: '03:00',
      });

      page.form.patchValue({ title: 'Leather Night', agreed: true });
      page.onVenueSelected({ option: { value: LANTERN_ROOM } } as never);
      page.send();
      expect(access.submit.mock.calls[0][0].dates).toEqual([
        {
          starts_at_us: Date.UTC(2026, 10, 1, 5) * 1000,
          ends_at_us: Date.UTC(2026, 10, 1, 11) * 1000,
        },
      ]);
    });

    it('says under a date when its end is the next day, and only then', async () => {
      const { harness, element } = await open();
      const note = () => element.querySelector('.submit-event__end-note');
      const [startDate, , startTime, endTime] = pickerInputs(element);
      typeInto(harness, startDate, '10/30/2026');
      typeInto(harness, startTime, '7:00 PM');
      expect(shown(pickerInputs(element)[3])).toBe('8:00 PM');
      expect(note()).toBeNull();
      // An end time earlier than the start, with the end date the start's day.
      typeInto(harness, endTime, '2:00 AM');
      expect(text(note())).toBe('Ends the next day: Sat, Oct 31, 2:00 AM.');
    });

    it('clears a date or time that is erased or unreadable', async () => {
      const { harness, page, element } = await open();
      const [startDate, , , endTime] = pickerInputs(element);
      typeInto(harness, endTime, '3:00 AM');
      expect(page.dateRows.at(0).controls.endTime.value).toBe('03:00');
      typeInto(harness, endTime, '');
      expect(page.dateRows.at(0).controls.endTime.value).toBe('');
      typeInto(harness, endTime, 'late');
      expect(page.dateRows.at(0).controls.endTime.value).toBe('');

      typeInto(harness, startDate, '10/31/2026');
      typeInto(harness, startDate, '');
      expect(page.dateRows.at(0).controls.date.value).toBe('');
    });

    it('checks the form before sending, beside the field', async () => {
      const { access, harness, page, element } = await open();
      page.send();
      harness.detectChanges();
      expect(access.submit).not.toHaveBeenCalled();
      expect(text(element.querySelector('[data-field="title"]'))).toBe('Give the event a title.');

      fillIn(page);
      // A new row has its times, but no date yet.
      page.addDate();
      page.send();
      harness.detectChanges();
      expect(element.querySelector('[data-field="title"]')).toBeNull();
      expect(text(element.querySelector('[data-date-index="1"]'))).toBe(
        'Enter a start date and time.',
      );
    });

    it('says what the video link is as it’s typed, and sends it canonical', async () => {
      const { access, harness, page, element } = await open();
      const feedback = () => element.querySelector('.submit-event__video-feedback');
      expect(feedback()).toBeNull();
      const input = element.querySelector<HTMLInputElement>('input[formcontrolname="videoUrl"]')!;
      typeInto(harness, input, 'https://youtu.be/dQw4w9WgXcQ');
      expect(text(feedback())).toBe('YouTube video ✓');
      typeInto(harness, input, 'https://www.tiktok.com/@x/video/1');
      expect(text(feedback())).toBe(videoErrorMessage(VIDEO_ERROR_HOST_NOT_SUPPORTED));
      expect(feedback()!.classList).toContain('submit-event__video-feedback--bad');

      // An unreadable link is caught before sending, beside the field.
      fillIn(page);
      page.send();
      harness.detectChanges();
      expect(access.submit).not.toHaveBeenCalled();
      expect(text(element.querySelector('[data-field="video_url"]'))).toBe(
        videoErrorMessage(VIDEO_ERROR_HOST_NOT_SUPPORTED),
      );

      typeInto(harness, input, 'https://vimeo.com/76979871');
      page.send();
      expect(access.submit.mock.calls[0][0].video_url).toBe('https://vimeo.com/76979871');
    });
  });

  describe('the flyer', () => {
    it('is picked with hw-photo-upload, held back until the submission is in', async () => {
      const { harness } = await open();
      expect(flyerPicker(harness).deferUpload).toBe(true);
    });

    it('goes up shrunk, as a JPEG, once the submission is in, and the thanks say so', async () => {
      const { access, harness, page, element } = await open();
      fillIn(page);
      chooseFlyer(harness, 'flyer.png', 'image/png');
      // Taken now: the thanks panel takes the picker away.
      const prepare = vi.mocked(flyerPicker(harness).preparePendingPhoto);
      page.send();
      await vi.waitFor(() => expect(page.sent()).not.toBeNull());
      harness.detectChanges();

      expect(access.attachFlyer).toHaveBeenCalledTimes(1);
      const [submissionId, bytes, type] = access.attachFlyer.mock.calls[0];
      expect(submissionId).toBe(7);
      // What the prepare step made of it (CM3 Phase 2 §13.3), not the file.
      expect(Array.from(new Uint8Array(bytes))).toEqual(PREPARED_FLYER);
      expect(type).toBe('jpeg');
      // Prepared first, then the submission, then the flyer.
      expect(prepare.mock.invocationCallOrder[0]).toBeLessThan(
        access.submit.mock.invocationCallOrder[0],
      );
      expect(access.submit.mock.invocationCallOrder[0]).toBeLessThan(
        access.attachFlyer.mock.invocationCallOrder[0],
      );
      const outcome = element.querySelector('.submit-event__sent .submit-event__flyer-outcome')!;
      expect(text(outcome)).toBe('Your flyer is attached.');
      expect(outcome.classList).not.toContain('submit-event__error');
    });

    it('takes a JPEG by its extension when it has no type', async () => {
      const { access, harness, page } = await open();
      fillIn(page);
      chooseFlyer(harness, 'Flyer.JPG', '');
      page.send();
      await vi.waitFor(() => expect(page.sent()).not.toBeNull());
      expect(access.attachFlyer.mock.calls[0][2]).toBe('jpeg');
    });

    // CM3 Phase 2 §13.3 (OQ13): no more "sent, but its flyer couldn't be
    // added" for a flyer that's simply too big.
    it('refuses a flyer still over the upload limit after shrinking, before sending', async () => {
      const { access, harness, page, element } = await open();
      fillIn(page);
      const tooLarge = new ImageTooLargeError(12 * 1024 * 1024, 10 * 1024 * 1024);
      chooseFlyer(harness, 'flyer.png', 'image/png', tooLarge);
      page.send();
      harness.detectChanges();
      expect(access.submit).not.toHaveBeenCalled();
      expect(page.sending()).toBe(false);
      expect(text(element.querySelector('[data-field="flyer"]'))).toBe(
        'This image is 12 MB even after shrinking, and the limit is 10 MB. Try a smaller image.',
      );
      expect(element.querySelector('form')).not.toBeNull();
    });

    it('refuses a flyer the browser can’t read, before sending', async () => {
      const { access, harness, page, element } = await open();
      fillIn(page);
      chooseFlyer(harness, 'flyer.jpg', 'image/jpeg', new Error('Failed to load image'));
      page.send();
      harness.detectChanges();
      expect(access.submit).not.toHaveBeenCalled();
      expect(text(element.querySelector('[data-field="flyer"]'))).toBe(FLYER_UNREADABLE_MESSAGE);
    });

    it('refuses anything but a JPEG or PNG before sending, and keeps the form', async () => {
      const { access, harness, page, element } = await open();
      fillIn(page);
      chooseFlyer(harness, 'flyer.svg', 'image/svg+xml');
      page.send();
      harness.detectChanges();
      expect(access.submit).not.toHaveBeenCalled();
      expect(text(element.querySelector('[data-field="flyer"]'))).toBe(FLYER_TYPE_MESSAGE);
      expect(element.querySelector('form')).not.toBeNull();
    });

    it('keeps the submission when the flyer can’t be added, and says why', async () => {
      const { access, harness, page, element } = await open({
        attachFlyer: () =>
          throwError(() =>
            refusal({ error_code: 'IMAGE_TOO_LARGE', detail: 'The flyer is too large.' }),
          ),
      });
      fillIn(page);
      chooseFlyer(harness, 'flyer.jpg', 'image/jpeg');
      page.send();
      await vi.waitFor(() => expect(page.sent()).not.toBeNull());
      harness.detectChanges();
      expect(access.attachFlyer).toHaveBeenCalledTimes(1);
      expect(text(element.querySelector('.submit-event__sent'))).toContain(
        "Thanks, it's waiting for review.",
      );
      const outcome = element.querySelector('.submit-event__flyer-outcome')!;
      // CM3 Phase 2 §11: and where to add it later.
      expect(text(outcome)).toBe(
        "Your event was sent, but its flyer couldn't be added. The flyer is too large. " +
          'You can add it from My submissions.',
      );
      expect(outcome.querySelector('a')?.getAttribute('href')).toBe('/account/submissions');
      expect(outcome.classList).toContain('submit-event__error');
    });

    it('sends none when none was chosen, and none for a honeypot send', async () => {
      const plain = await open();
      fillIn(plain.page);
      plain.page.send();
      plain.harness.detectChanges();
      expect(plain.access.attachFlyer).not.toHaveBeenCalled();
      expect(plain.element.querySelector('.submit-event__flyer-outcome')).toBeNull();

      TestBed.resetTestingModule();
      const bot = await open({
        submit: () => of({ ...RESULT, submission_id: 0, event_ids: [], possible_duplicates: [] }),
      });
      fillIn(bot.page);
      chooseFlyer(bot.harness, 'flyer.png', 'image/png');
      bot.page.send();
      bot.harness.detectChanges();
      expect(bot.page.sent()).not.toBeNull();
      expect(bot.access.attachFlyer).not.toHaveBeenCalled();
      expect(bot.element.querySelector('.submit-event__flyer-outcome')).toBeNull();
    });

    it('starts the next submission without the last one’s flyer news', async () => {
      const { harness, page, element } = await open();
      fillIn(page);
      chooseFlyer(harness, 'flyer.png', 'image/png');
      page.send();
      await vi.waitFor(() => expect(page.sent()).not.toBeNull());
      page.startOver();
      harness.detectChanges();
      expect(page.flyerOutcome()).toBeNull();
      expect(flyerPicker(harness).hasPendingFile).toBe(false);
      expect(element.querySelector('.submit-event__flyer-outcome')).toBeNull();
    });
  });

  describe('a refusal from the server', () => {
    const cases: [string, SubmissionProblem, string][] = [
      [
        'the title',
        refusal({ error_code: 'TITLE_LENGTH', field: 'title' }),
        '[data-field="title"]',
      ],
      [
        'one date',
        refusal({ error_code: 'START_TOO_SOON', field: 'dates', date_index: 0 }),
        '[data-date-index="0"]',
      ],
      [
        'the dates',
        refusal({ error_code: 'TOO_MANY_DATES', field: 'dates' }),
        '[data-field="dates"]',
      ],
      [
        'the venue',
        refusal({ error_code: 'VENUE_NOT_FOUND', field: 'venue_id' }),
        '[data-field="venue_id"]',
      ],
      ['the link', refusal({ error_code: 'BAD_URL', field: 'url' }), '[data-field="url"]'],
      [
        'the video link',
        refusal({ error_code: 'BAD_VIDEO_URL', field: 'video_url' }),
        '[data-field="video_url"]',
      ],
      [
        'the cost',
        refusal({ error_code: 'COST_LENGTH', field: 'cost_text' }),
        '[data-field="cost_text"]',
      ],
      [
        'the categories',
        refusal({ error_code: 'TOO_MANY_TAGS', field: 'category_slugs' }),
        '[data-field="category_slugs"]',
      ],
      [
        'the scenes',
        refusal({ error_code: 'TOO_MANY_TAGS', field: 'scene_tag_slugs' }),
        '[data-field="scene_tag_slugs"]',
      ],
      [
        'the agreement',
        refusal({ error_code: 'NOT_AGREED', field: 'agreed' }),
        '[data-field="agreed"]',
      ],
      [
        'a rate limit',
        refusal({ status: 429, error_code: 'RATE_LIMITED', field: 'max_pending_dates' }),
        '.submit-event__form-error',
      ],
    ];

    for (const [name, problem, selector] of cases) {
      it(`shows ${name}'s problem in its place`, async () => {
        const { harness, page, element } = await open({
          submit: () => throwError(() => ({ ...problem, detail: `About ${name}` })),
        });
        fillIn(page);
        page.send();
        harness.detectChanges();
        expect(text(element.querySelector(selector))).toBe(`About ${name}`);
        expect(element.querySelectorAll('.submit-event__error').length).toBe(1);
        // What was typed stays.
        expect(page.form.controls.title.value).toBe('Leather Night');
      });
    }

    it('shows the unverified-email notice', async () => {
      const { harness, page, element } = await open({
        submit: () => throwError(() => refusal({ status: 403, error_code: 'EMAIL_NOT_VERIFIED' })),
      });
      fillIn(page);
      page.send();
      harness.detectChanges();
      expect(text(element.querySelector('.submit-event__unverified'))).toContain(
        'Confirm your email address first.',
      );
      expect(element.querySelector('form')).toBeNull();
    });

    it('shows the paused notice on a 503, and keeps what was typed', async () => {
      const { harness, page, element } = await open({
        accepting: [true, true],
        submit: () =>
          throwError(() =>
            refusal({
              status: 503,
              error_code: 'SUBMISSIONS_PAUSED',
              detail: "We're not taking event submissions right now. Please check back soon.",
            }),
          ),
      });
      fillIn(page);
      page.form.controls.description.setValue('Coat check at the door.');
      page.send();
      harness.detectChanges();
      expect(element.querySelector('.submit-event__paused')).not.toBeNull();
      expect(element.querySelector('form')).toBeNull();

      page.checkStatus();
      harness.detectChanges();
      const title = element.querySelector<HTMLInputElement>('input[formcontrolname="title"]')!;
      expect(title.value).toBe('Leather Night');
      expect(page.form.controls.description.value).toBe('Coat check at the door.');
      expect(page.venueId()).toBe(1);
      // The date pickers come back showing the row too.
      expect(pickerInputs(element).map(shown)).toEqual(['10/31/2026', '', '10:00 PM', '3:00 AM']);
      expect(page.dateRows.at(0).getRawValue()).toEqual({
        date: '2026-10-31',
        startTime: '22:00',
        endDate: '',
        endTime: '03:00',
      });
    });
  });

  describe('after sending', () => {
    it('thanks them and shows the listed events that look the same', async () => {
      const { harness, page, element } = await open();
      fillIn(page);
      page.send();
      harness.detectChanges();
      const sent = element.querySelector('.submit-event__sent')!;
      expect(text(sent)).toContain("Thanks, it's waiting for review.");
      const duplicate = sent.querySelector('.submit-event__duplicates li')!;
      expect(text(duplicate)).toBe('Leather Night · Fri, Aug 14, 9:00 PM (your date 2)');
      expect(duplicate.querySelector('a')?.getAttribute('href')).toBe('/events/103');
      expect(
        Array.from(sent.querySelectorAll('a'))
          .find((link) => text(link) === 'My submissions')
          ?.getAttribute('href'),
      ).toBe('/account/submissions');
    });

    it('starts a fresh form for another', async () => {
      const { harness, page, element } = await open();
      fillIn(page);
      page.addDate();
      page.send();
      page.startOver();
      harness.detectChanges();
      expect(element.querySelector('.submit-event__sent')).toBeNull();
      expect(page.form.controls.title.value).toBe('');
      expect(page.dateRows.length).toBe(1);
      expect(page.venueId()).toBeNull();
    });
  });

  // EV7.
  it('sends the 18+ mark, and says one may wait while the site lists none', async () => {
    const { access, harness, page, element } = await open();
    const hint = text(element.querySelector('[data-field="adult"]'));
    expect(hint).toContain('Nudity, sex, kink');
    expect(hint).toContain("We aren't listing 18+ events yet, so it may wait.");
    fillIn(page!);
    page!.form.patchValue({ adult: true });
    harness.detectChanges();
    page!.send();
    await harness.fixture.whenStable();
    expect(access.submit.mock.calls[0][0].adult).toBe(true);
  });

  it("doesn't say so while the site lists them", async () => {
    configure();
    TestBed.inject(AdultEventsMockStore).listed = true;
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl('/events/submit', SubmitEventPage);
    const element = harness.routeNativeElement as HTMLElement;
    expect(text(element.querySelector('[data-field="adult"]'))).not.toContain('it may wait');
  });
  it("doesn't say one may wait before the site settings have arrived", async () => {
    configure();
    TestBed.overrideProvider(EventSettingsService, { useValue: { settings$: NEVER } });
    const harness = await RouterTestingHarness.create();
    await harness.navigateByUrl('/events/submit', SubmitEventPage);
    const element = harness.routeNativeElement as HTMLElement;
    expect(text(element.querySelector('[data-field="adult"]'))).not.toContain('it may wait');
  });
});

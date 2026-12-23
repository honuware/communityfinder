import {
  Component,
  DestroyRef,
  effect,
  inject,
  input,
  output,
  signal,
  untracked,
} from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule, Validators } from '@angular/forms';
import { RouterLink } from '@angular/router';
import { concat, forkJoin, last, map, Observable, of, switchMap } from 'rxjs';
import { MatButtonModule } from '@angular/material/button';
import { MatCheckboxModule } from '@angular/material/checkbox';
import { provideNativeDateAdapter } from '@angular/material/core';
import { MAT_FORM_FIELD_DEFAULT_OPTIONS, MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatSelectModule } from '@angular/material/select';
import { DataResults, FkOption, HONUWARE_CRUD_ACCESS } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { SimpleDateComponent } from '@honuware/ui/controls';
import { ToastService } from '@honuware/ui/foundation';
import { PhotoUploadComponent } from '@honuware/ui/photos';
import { ADULT_MARK_HINT, dataResultsToRecords } from '../../core/types/events.types';
import { videoFieldFeedback, VideoFieldFeedback } from '../../core/utils/video-links';
import {
  datePickerValue,
  pickedDateText,
  pickedTimeText,
  pickerField,
  setPicked,
  timePickerValue,
} from '../../core/utils/date-picker-values';
import { eventPagePath } from '../../core/utils/event-links';
import {
  AssignmentRow,
  assignmentChanges,
  composeEventTimes,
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
import { EventGalleryEditor } from './event-gallery-editor';
import { PhotoPolicyNote } from './photo-policy-note';

// One junction table: an event's categories, or its scene tags.
interface AssignmentTable {
  table: string;
  tagColumn: string;
}

const CATEGORY_ASSIGNMENTS: AssignmentTable = {
  table: 'event_category_assignments',
  tagColumn: 'category_id',
};
const SCENE_TAG_ASSIGNMENTS: AssignmentTable = {
  table: 'event_scene_tag_assignments',
  tagColumn: 'scene_tag_id',
};

// Enough rows for any one event's tags.
const PAGE_SIZE = 500;

// A category or scene the form offers as a checkbox.
export interface TagChoice {
  id: number;
  label: string;
}

// What the Edit Event tab asks its editor to open. Each request is a new
// object, so asking for the same event again reloads it.
export interface EditRequest {
  id: string;
}

// What a save tells the page: the event, and whether it was just added.
export interface SavedEvent {
  id: string;
  added: boolean;
}

// What the date and time pickers show when they're made. A picker takes a
// value only then (feeding it each change would rewrite the box while it's
// typed in), so each load makes a new one with the next `load` number, and
// the template remakes the pickers from it.
export interface PickerStarts {
  load: number;
  startDate: string;
  startTime: string;
  endDate: string;
  endTime: string;
}

function pickerStartsFor(value: EventFormValue, load: number): PickerStarts {
  return {
    load,
    startDate: datePickerValue(value.startDate),
    startTime: timePickerValue(value.startTime),
    endDate: datePickerValue(value.endDate),
    endTime: timePickerValue(value.endTime),
  };
}

// One event's form (EV2 §3.7), on the events page's New Event and Edit Event
// tabs. With no request it's a new event; given one, it loads that event and
// saves only what changed. Like ManageEventsPage, it talks to the generic
// HONUWARE_CRUD_ACCESS directly.
//
// - Dates and times use the honuware pickers. They're Seattle wall-clock
//   time, stored as `_us` instants. The dates share a line, then the times
//   (Mason, 12/5/2026). A new event starts at 10 AM – 11 AM; picking the
//   start date gives a blank or earlier end date the same day, and moving
//   the start time moves the end by as much.
// - Category and scene checkboxes write the two assignment tables. Left all
//   unchecked, an event in a series shows the series' own tags (EV1's
//   inheritance rule).
// - A new event is saved as pending, like any other; it goes public once
//   approved in the queue.
// - CM3 §5.6: the video field says what it found ("YouTube video ✓") or why
//   not as it's typed, and saves the canonical link. Once the event is saved,
//   its main photo (hw-photo-upload, which saves on its own) and its gallery
//   (EventGalleryEditor) appear below the form.
@Component({
  selector: 'app-event-editor',
  imports: [
    RouterLink,
    ReactiveFormsModule,
    MatButtonModule,
    MatCheckboxModule,
    MatFormFieldModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatSelectModule,
    EventGalleryEditor,
    PhotoPolicyNote,
    PhotoUploadComponent,
    SimpleDateComponent,
  ],
  providers: [
    // The honuware pickers' own date-adapter import doesn't reach them inside
    // another component's template, so the editor provides one.
    provideNativeDateAdapter(),
    // They draw their own form fields; this gives them the form's outline look.
    { provide: MAT_FORM_FIELD_DEFAULT_OPTIONS, useValue: { appearance: 'outline' } },
  ],
  templateUrl: './event-editor.html',
  styleUrl: './event-editor.scss',
})
export class EventEditor {
  private crud = inject(HONUWARE_CRUD_ACCESS);
  private auth = inject(AuthService);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  // The event to edit; null for a new one.
  readonly request = input<EditRequest | null>(null);
  readonly venues = input<FkOption[]>([]);
  readonly series = input<FkOption[]>([]);
  readonly categories = input<TagChoice[]>([]);
  readonly sceneTags = input<TagChoice[]>([]);
  readonly saved = output<SavedEvent>();

  readonly startPickerField = pickerField('Start', true);
  readonly endPickerField = pickerField('End', false);
  readonly pickerStarts = signal<PickerStarts>(pickerStartsFor(NEW_EVENT_FORM, 0));

  readonly selectedCategoryIds = signal<number[]>([]);
  readonly selectedSceneTagIds = signal<number[]>([]);

  // The event as loaded; null for a new one, or while one loads.
  readonly editingId = signal<string | null>(null);
  readonly editingTitle = signal('');
  readonly saving = signal(false);
  readonly formError = signal('');

  readonly form = new FormGroup({
    title: new FormControl('', { nonNullable: true, validators: [Validators.required] }),
    description: new FormControl('', { nonNullable: true }),
    startDate: new FormControl('', { nonNullable: true, validators: [Validators.required] }),
    startTime: new FormControl('', { nonNullable: true, validators: [Validators.required] }),
    endDate: new FormControl('', { nonNullable: true }),
    endTime: new FormControl('', { nonNullable: true }),
    venueId: new FormControl('', { nonNullable: true }),
    seriesId: new FormControl('', { nonNullable: true }),
    locationText: new FormControl('', { nonNullable: true }),
    url: new FormControl('', { nonNullable: true }),
    costText: new FormControl('', { nonNullable: true }),
    videoUrl: new FormControl('', { nonNullable: true }),
    adult: new FormControl(false, { nonNullable: true }),
  });

  // The last readable start date and time, which the end moves from. Typing
  // can blank the start for a moment; the move waits for a readable one.
  private lastStartDate = NEW_EVENT_FORM.startDate;
  private lastStartTime = NEW_EVENT_FORM.startTime;

  // The row and assignments as loaded, to save only what changed.
  private original: Record<string, string> = {};
  private originalCategories: AssignmentRow[] = [];
  private originalSceneTags: AssignmentRow[] = [];

  constructor() {
    effect(() => {
      const request = this.request();
      untracked(() => (request ? this.open(request.id) : this.clear()));
    });
  }

  // A picker's value → its form control, on a pick and as it's typed in.
  // The picker announces only readable values, so typing (which can clear the
  // box) reads the picker's own value instead.
  syncPicked(control: FormControl<string>, picker: SimpleDateComponent): void {
    const value = picker.dateControl.value;
    control.setValue(picker.type === 'time' ? pickedTimeText(value) : pickedDateText(value));
  }

  // The start date, picked or typed: a blank end date takes it, and a set one
  // moves as many days as the start did (EV3 OQ13).
  startDatePicked(startDatePicker: SimpleDateComponent, endDatePicker: SimpleDateComponent): void {
    const controls = this.form.controls;
    this.syncPicked(controls.startDate, startDatePicker);
    const endDate = endDateForStartDate(
      controls.startDate.value,
      controls.endDate.value,
      this.lastStartDate,
    );
    if (isDayText(controls.startDate.value)) {
      this.lastStartDate = controls.startDate.value;
    }
    if (endDate !== null) {
      setPicked(endDatePicker, controls.endDate, endDate);
    }
  }

  // The start time, picked or typed: the end moves by as much.
  startTimePicked(
    startTimePicker: SimpleDateComponent,
    endTimePicker: SimpleDateComponent,
    endDatePicker: SimpleDateComponent,
  ): void {
    const controls = this.form.controls;
    this.syncPicked(controls.startTime, startTimePicker);
    if (!controls.startTime.value) {
      return;
    }
    const end = endAfterStartTimeMove(this.form.getRawValue(), this.lastStartTime);
    this.lastStartTime = controls.startTime.value;
    if (end) {
      setPicked(endTimePicker, controls.endTime, end.endTime);
      setPicked(endDatePicker, controls.endDate, end.endDate);
    }
  }

  endNote(): string {
    return nextDayEndNote(this.form.getRawValue());
  }

  // Under the video field, as it's typed: '' while blank.
  videoFeedback(): VideoFieldFeedback {
    return videoFieldFeedback(this.form.controls.videoUrl.value);
  }

  editingNumber(id: string): number {
    return Number(id);
  }

  isCategorySelected(id: number): boolean {
    return this.selectedCategoryIds().includes(id);
  }

  isSceneTagSelected(id: number): boolean {
    return this.selectedSceneTagIds().includes(id);
  }

  // A getter, not a field: see the vitest note in submit-event.ts.
  get adultHint(): string {
    return ADULT_MARK_HINT;
  }

  toggleCategory(id: number, checked: boolean): void {
    this.selectedCategoryIds.update((ids) => toggled(ids, id, checked));
  }

  toggleSceneTag(id: number, checked: boolean): void {
    this.selectedSceneTagIds.update((ids) => toggled(ids, id, checked));
  }

  previewPath(id: string): string {
    return eventPagePath(Number(id));
  }

  save(): void {
    if (this.form.invalid) {
      this.form.markAllAsTouched();
      this.formError.set('Fill in the title and the start date and time.');
      return;
    }
    const value: EventFormValue = this.form.getRawValue();
    const times = composeEventTimes(value);
    if (!times.ok) {
      this.formError.set(times.error);
      return;
    }
    const video = videoColumnValue(value.videoUrl);
    if (!video.ok) {
      this.formError.set(video.error);
      return;
    }
    const row = eventRowValue(value, times, video.videoUrl);
    const editingId = this.editingId();
    let saveRow$: Observable<string>;
    if (editingId) {
      const changes = rowChanges(row, this.original);
      saveRow$ = Object.keys(changes).length
        ? this.crud
            .updateItem({
              table_name: 'events',
              column_name: 'id',
              column_value: editingId,
              value: changes,
            })
            .pipe(map(() => editingId))
        : of(editingId);
    } else {
      const authData = this.auth.authData;
      saveRow$ = this.crud.addItemFetchPrimaryKey({
        table_name: 'events',
        value: rowForCreate(row, authData.isAuth ? authData.personId : null),
      });
    }

    this.saving.set(true);
    this.formError.set('');
    saveRow$
      .pipe(
        switchMap((eventId) => this.saveAssignments(eventId).pipe(map(() => eventId))),
        takeUntilDestroyed(this.destroyRef),
      )
      .subscribe({
        next: (eventId) => {
          this.saving.set(false);
          if (editingId) {
            this.toast.success('Event saved.');
            this.load(eventId);
          } else {
            this.toast.success('Event added. It goes public once approved in the queue.');
            this.clear();
          }
          this.saved.emit({ id: eventId, added: !editingId });
        },
        error: () => {
          this.saving.set(false);
          this.formError.set("The event couldn't be saved. Check the fields and try again.");
        },
      });
  }

  // A new event's form: blank but for its 10 AM – 11 AM times.
  private clear(): void {
    this.editingId.set(null);
    this.editingTitle.set('');
    this.original = {};
    this.originalCategories = [];
    this.originalSceneTags = [];
    this.fill(NEW_EVENT_FORM, [], []);
    this.formError.set('');
  }

  // Shows only the loading (or the problem) until the event is in, so a form
  // that failed to load can't be saved as a new event.
  private open(id: string): void {
    this.editingId.set(null);
    this.formError.set('');
    this.load(id);
  }

  private load(id: string): void {
    forkJoin({
      row: this.crud.getRow('events', 'id', id),
      categories: this.loadAssignments(CATEGORY_ASSIGNMENTS, id),
      sceneTags: this.loadAssignments(SCENE_TAG_ASSIGNMENTS, id),
    })
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: ({ row, categories, sceneTags }) => {
          const record = dataResultsToRecords(row)[0];
          if (!record) {
            this.formError.set(`Event ${id} wasn't found.`);
            return;
          }
          this.original = record;
          this.originalCategories = categories;
          this.originalSceneTags = sceneTags;
          this.fill(eventFormFromRow(record), categories, sceneTags);
          this.editingTitle.set(record['title'] ?? '');
          this.editingId.set(id);
        },
        error: () => this.formError.set(`Event ${id} couldn't be loaded.`),
      });
  }

  private fill(
    value: EventFormValue,
    categories: AssignmentRow[],
    sceneTags: AssignmentRow[],
  ): void {
    this.form.reset(value);
    this.lastStartDate = value.startDate;
    this.lastStartTime = value.startTime;
    this.pickerStarts.update((starts) => pickerStartsFor(value, starts.load + 1));
    this.selectedCategoryIds.set(categories.map((row) => row.tagId));
    this.selectedSceneTagIds.set(sceneTags.map((row) => row.tagId));
  }

  private loadAssignments(table: AssignmentTable, eventId: string): Observable<AssignmentRow[]> {
    return this.crud
      .getFilteredTableRows(table.table, 'id', true, PAGE_SIZE, 0, [
        { column_name: 'event_id', column_value: eventId },
      ])
      .pipe(
        map((result: DataResults) =>
          dataResultsToRecords(result).map((row) => ({
            id: row['id'],
            tagId: Number(row[table.tagColumn]),
          })),
        ),
      );
  }

  // The checkbox changes as assignment rows added and deleted, one at a time.
  private saveAssignments(eventId: string): Observable<unknown> {
    const writes = [
      ...this.assignmentWrites(
        CATEGORY_ASSIGNMENTS,
        eventId,
        this.editingId() ? this.originalCategories : [],
        this.categories().map((tag) => tag.id),
        this.selectedCategoryIds(),
      ),
      ...this.assignmentWrites(
        SCENE_TAG_ASSIGNMENTS,
        eventId,
        this.editingId() ? this.originalSceneTags : [],
        this.sceneTags().map((tag) => tag.id),
        this.selectedSceneTagIds(),
      ),
    ];
    return writes.length ? concat(...writes).pipe(last()) : of(null);
  }

  private assignmentWrites(
    table: AssignmentTable,
    eventId: string,
    existing: AssignmentRow[],
    shownTagIds: number[],
    selectedTagIds: number[],
  ): Observable<void>[] {
    const changes = assignmentChanges(existing, shownTagIds, selectedTagIds);
    return [
      ...changes.remove.map((rowId) => this.crud.deleteItem(table.table, 'id', rowId)),
      ...changes.add.map((tagId) =>
        this.crud.addItem({
          table_name: table.table,
          value: { event_id: eventId, [table.tagColumn]: String(tagId) },
        }),
      ),
    ];
  }
}

function toggled(ids: number[], id: number, checked: boolean): number[] {
  const without = ids.filter((existing) => existing !== id);
  return checked ? [...without, id] : without;
}

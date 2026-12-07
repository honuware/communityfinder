import {
  afterNextRender,
  Component,
  computed,
  DestroyRef,
  effect,
  ElementRef,
  inject,
  Injector,
  signal,
  untracked,
  viewChild,
} from '@angular/core';
import { takeUntilDestroyed, toSignal } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { ActivatedRoute, Router, RouterLink } from '@angular/router';
import {
  catchError,
  concat,
  forkJoin,
  map,
  Observable,
  of,
  Subscription,
  switchMap,
  tap,
  toArray,
} from 'rxjs';
import { MatButtonModule } from '@angular/material/button';
import { MatCheckboxModule } from '@angular/material/checkbox';
import { provideNativeDateAdapter } from '@angular/material/core';
import { MAT_FORM_FIELD_DEFAULT_OPTIONS, MatFormFieldModule } from '@angular/material/form-field';
import { MatIconModule } from '@angular/material/icon';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatSelectModule } from '@angular/material/select';
import { ColumnDataInfo, HONUWARE_CRUD_ACCESS } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { SimpleDateComponent } from '@honuware/ui/controls';
import { ToastService } from '@honuware/ui/foundation';
import { PhotoUploadComponent } from '@honuware/ui/photos';
import { CURATION_ACCESS } from '../../../core/curation-access/curation-access';
import { canManageGuide } from '../../../core/guards/admin-area.guard';
import { dataResultsToRecords } from '../../../core/types/events.types';
import {
  datePickerValue,
  pickedDateText,
  pickedTimeText,
  pickerField,
  setPicked,
  timePickerValue,
} from '../../../core/utils/date-picker-values';
import { formatEventShortDate, nowUs } from '../../../core/utils/events-date.utils';
import { EventGalleryEditor } from '../event-gallery-editor';
import { AssignmentRow, assignmentChanges, DEFAULT_START_TIME } from '../manage-events-form';
import { PhotoPolicyNote } from '../photo-policy-note';
import { CurationLinksEditor } from './curation-links-editor';
import {
  changedColumns,
  CurationChoice,
  curationKind,
  CurationField,
  CurationFormValue,
  CurationKind,
  CurationRow,
  CurationTagSet,
  DATE_SUFFIX,
  editPath,
  followedCadence,
  formValueFromRow,
  newFormValue,
  RefLabels,
  rowForInsert,
  rowFromFormValue,
  slugify,
  TIME_SUFFIX,
} from './curation-kinds';
import {
  countDependents,
  deleteBlocker,
  listed,
  loadAssignments,
  loadRefLabels,
  loadTagChoices,
  RefOption,
  refOptions,
  serverDetail,
  TagChoice,
  takenByAnother,
} from './curation-data';

type CurationForm = FormGroup<Record<string, FormControl<string | boolean>>>;

// Everything one record's page needs, read together.
interface Loaded {
  kind: CurationKind;
  id: string | null;
  row: CurationRow | null;
  refs: RefLabels;
  tagChoices: Record<string, TagChoice[]>;
  assignments: Record<string, AssignmentRow[]>;
}

// Where a delete's confirm stands: checking what uses the record, then done.
type DeleteCheck = 'checking' | 'done';

// How a save went: refused before writing, or written (and whether every tag
// change landed too).
type SaveOutcome = { problem: string } | { savedId: string; tagsSaved: boolean };

function capitalized(text: string): string {
  return text.charAt(0).toUpperCase() + text.slice(1);
}

// A save that failed, in words: the server's unique and CHECK constraints are
// the usual causes. (The page checks both first; this covers a race.)
export function saveProblem(error: unknown, kind: CurationKind): string {
  const detail = serverDetail(error).toLowerCase();
  if (detail.includes('duplicate key') || detail.includes('unique')) {
    if (detail.includes('venue_id')) return 'That venue already has a profile.';
    if (detail.includes('slug')) {
      return `Another ${kind.singular} already has that slug. Pick another.`;
    }
    return `Another ${kind.singular} already has that. Check the name and slug.`;
  }
  if (detail.includes('check constraint')) {
    return `One of the values isn't allowed here. Check the fields and try again.`;
  }
  return `The ${kind.singular} couldn't be saved. Check the fields and try again.`;
}

// A unique field's value that another record already holds, in words.
export function takenProblem(kind: CurationKind, field: CurationField): string {
  if (field.column === 'venue_id') return 'That venue already has a profile.';
  if (field.column === 'slug') return `Another ${kind.singular} already has that slug. Pick another.`;
  return `Another ${kind.singular} already has that ${field.label.toLowerCase()}.`;
}

// What a new record's page takes once it's added, for the hint under the form.
export function laterExtras(kind: CurationKind, showsLinks: boolean): string {
  const extras = [
    ...(kind.photos ? ['a photo'] : []),
    ...(kind.gallery ? ['a gallery'] : []),
    ...(kind.linksColumn && showsLinks ? ['its links'] : []),
  ];
  return listed(extras);
}

// AD1: one record's editor, at /admin/edit/:kind/new and /admin/edit/:kind/:id,
// for every kind curation-kinds describes.
// - The fields are the kind's, with the server's labels and hints: lists are
//   drop-downs (other records by name), never ids or raw timestamps. A new
//   record's slug follows its name, and its re-check cadence its section, until
//   each is set by hand.
// - Before a save it checks what the server's constraints would refuse with no
//   reason given: a slug (or a profile's venue) another record holds, a rule
//   across fields.
// - A kind that keeps a verified date shows the last check, and "Mark verified
//   now" stamps today. Every save stamps updated_us.
// - Scenes and categories are checkboxes written as assignment rows; only the
//   choices shown are touched (as the event editor does). The writes run to the
//   end even if the page is left; a failed one is said, and the page reloads.
// - Once saved: its main photo, a series' gallery, a guide listing's links
//   (links only for manage_guide, whose table they are).
// - Delete asks on the page first. Every foreign key cascades, so a record that
//   others still point at can't be deleted here: the confirm says what uses it
//   and what to do instead (close or retire it).
// - A links-only kind (a scene's links) shows its fields read-only, with no
//   add, save or delete.
@Component({
  selector: 'app-curation-edit',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatCheckboxModule,
    MatFormFieldModule,
    MatIconModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatSelectModule,
    CurationLinksEditor,
    EventGalleryEditor,
    PhotoPolicyNote,
    PhotoUploadComponent,
    SimpleDateComponent,
  ],
  providers: [
    // As the event editor: the honuware pickers need a date adapter here, and
    // take the form's outline look.
    provideNativeDateAdapter(),
    { provide: MAT_FORM_FIELD_DEFAULT_OPTIONS, useValue: { appearance: 'outline' } },
  ],
  templateUrl: './curation-edit.html',
  styleUrl: './curation-edit.scss',
})
export class CurationEditPage {
  private crud = inject(HONUWARE_CRUD_ACCESS);
  private curation = inject(CURATION_ACCESS);
  private auth = inject(AuthService);
  private toast = inject(ToastService);
  private router = inject(Router);
  private route = inject(ActivatedRoute);
  private destroyRef = inject(DestroyRef);
  private injector = inject(Injector);
  private readonly authData = toSignal(this.auth.authData$, {
    initialValue: this.auth.authData,
  });
  private readonly keepButton = viewChild('keepButton', { read: ElementRef });
  private readonly deleteButton = viewChild('deleteButton', { read: ElementRef });

  readonly kind = signal<CurationKind | null>(null);
  // The record's id; null for a new one.
  readonly id = signal<string | null>(null);
  readonly loading = signal(true);
  readonly loadError = signal('');
  readonly saving = signal(false);
  readonly formError = signal('');
  readonly confirmingDelete = signal(false);
  readonly deleteCheck = signal<DeleteCheck>('done');
  // Why it can't be deleted now; '' when it can.
  readonly deleteBlocked = signal('');
  readonly deleting = signal(false);

  readonly form = signal<CurationForm>(new FormGroup({}));
  readonly markVerified = new FormControl(false, { nonNullable: true });
  // The record as loaded ({} for a new one), to save only what changed.
  readonly original = signal<CurationRow>({});
  readonly refs = signal<RefLabels>(new Map());
  readonly tagChoices = signal<Record<string, TagChoice[]>>({});
  readonly selectedTags = signal<Record<string, number[]>>({});
  // Remakes the date and time pickers with the loaded values (a picker takes
  // its value only when it's made; see the event editor's PickerStarts).
  readonly pickerLoad = signal(0);

  private originalAssignments: Record<string, AssignmentRow[]> = {};
  private fieldChoices = new Map<string, CurationChoice[]>();
  private pickerInfos = new Map<string, ColumnDataInfo>();
  private followers: Subscription[] = [];
  private dependentCheck: Subscription | null = null;
  // A save outlives the page (its writes run to the end); what follows it on
  // the page doesn't.
  private destroyed = false;

  readonly heading = computed(() => {
    const kind = this.kind();
    if (!kind) return '';
    return this.id()
      ? kind.title(this.original(), this.refs()) || `${capitalized(kind.singular)} #${this.id()}`
      : `New ${kind.singular}`;
  });
  readonly listPath = computed(() => {
    const kind = this.kind();
    return kind ? editPath(kind) : '/admin';
  });
  readonly viewPath = computed(() => {
    const kind = this.kind();
    return kind?.viewPath && this.id() ? kind.viewPath(this.original(), this.refs()) : null;
  });
  readonly lastVerified = computed(() => {
    const kind = this.kind();
    const value = kind?.verifiedColumn ? Number(this.original()[kind.verifiedColumn]) : 0;
    return value > 0 ? formatEventShortDate(value) : '';
  });
  // The guide's links are a manage_guide table: they show only to a guide
  // curator.
  readonly canEditLinks = computed(() => canManageGuide(this.authData()));
  readonly showLinks = computed(() => {
    const kind = this.kind();
    return !!kind?.linksColumn && !!this.id() && this.canEditLinks();
  });
  readonly extrasOnceAdded = computed(() => {
    const kind = this.kind();
    return kind ? laterExtras(kind, this.canEditLinks()) : '';
  });

  constructor() {
    this.destroyRef.onDestroy(() => (this.destroyed = true));
    this.route.paramMap
      .pipe(
        map((params) => ({ kind: curationKind(params.get('kind')), id: params.get('id') })),
        tap(() => {
          this.loading.set(true);
          this.loadError.set('');
          this.formError.set('');
          this.closeDeleteConfirm();
        }),
        // CurationGuard sends an unknown kind to the dashboard first.
        switchMap(({ kind, id }) => (kind ? this.load(kind, id) : of('There is no such editor.'))),
        takeUntilDestroyed(this.destroyRef),
      )
      .subscribe((loaded) => {
        this.loading.set(false);
        if (typeof loaded === 'string') {
          this.loadError.set(loaded);
          return;
        }
        this.fill(loaded);
      });
    // The delete confirm takes the focus when it opens, on its safe choice.
    effect(() => {
      (this.keepButton()?.nativeElement as HTMLElement | undefined)?.focus();
    });
  }

  // --- the template's reads ---

  singularTitle(kind: CurationKind): string {
    return capitalized(kind.singular);
  }

  editableFields(kind: CurationKind): readonly CurationField[] {
    return kind.fields.filter((field) => !field.readOnly);
  }

  readOnlyFields(kind: CurationKind): readonly CurationField[] {
    return kind.fields.filter((field) => field.readOnly);
  }

  readOnlyText(field: CurationField): string {
    const value = this.original()[field.column] ?? '';
    if (field.type === 'datetime') {
      const us = Number(value);
      return us > 0 ? formatEventShortDate(us) : 'Never';
    }
    if (field.choices) {
      return field.choices.find((choice) => choice.value === value)?.label ?? (value || '—');
    }
    return value || '—';
  }

  choicesFor(field: CurationField): CurationChoice[] {
    return this.fieldChoices.get(field.column) ?? [];
  }

  refChoices(field: CurationField): RefOption[] {
    return field.ref ? refOptions(this.refs(), field.ref, this.original()[field.column] ?? '') : [];
  }

  tagChoicesFor(tags: CurationTagSet): TagChoice[] {
    return this.tagChoices()[tags.vocabulary] ?? [];
  }

  isTagSelected(tags: CurationTagSet, id: number): boolean {
    return (this.selectedTags()[tags.table] ?? []).includes(id);
  }

  toggleTag(tags: CurationTagSet, id: number, checked: boolean): void {
    this.selectedTags.update((selected) => {
      const without = (selected[tags.table] ?? []).filter((existing) => existing !== id);
      return { ...selected, [tags.table]: checked ? [...without, id] : without };
    });
  }

  dateControl(field: CurationField): FormControl<string | boolean> {
    return this.form().controls[field.column + DATE_SUFFIX];
  }

  timeControl(field: CurationField): FormControl<string | boolean> {
    return this.form().controls[field.column + TIME_SUFFIX];
  }

  // The same object each time, so the picker isn't handed a new one per check.
  pickerInfo(field: CurationField): ColumnDataInfo {
    let info = this.pickerInfos.get(field.column);
    if (!info) {
      info = pickerField(field.label, !!field.required);
      this.pickerInfos.set(field.column, info);
    }
    return info;
  }

  // The pickers' starting values, read once per load (pickerLoad). hw-simple-date
  // re-sets its box whenever its `value` input changes, so a picker bound to the
  // live form value was handed back each half-typed date ("1" is a date) and
  // lost what was being typed. The event editor's PickerStarts does the same.
  readonly pickerStarts = computed(() => {
    const load = this.pickerLoad();
    return untracked(() => {
      const controls = this.form().controls;
      const values = new Map<string, { date: string; time: string }>();
      for (const field of this.kind()?.fields ?? []) {
        // Before the first load the form is empty.
        const date = controls[field.column + DATE_SUFFIX];
        const time = controls[field.column + TIME_SUFFIX];
        if (field.type === 'datetime' && date && time) {
          values.set(field.column, {
            date: datePickerValue(String(date.value ?? '')),
            time: timePickerValue(String(time.value ?? '')),
          });
        }
      }
      return { load, values };
    });
  });

  // A date picked or typed; a blank time takes 10 AM (Mason, 12/5/2026).
  datePicked(
    field: CurationField,
    datePicker: SimpleDateComponent,
    timePicker: SimpleDateComponent,
  ): void {
    const date = pickedDateText(datePicker.dateControl.value);
    this.dateControl(field).setValue(date);
    if (date && !this.timeControl(field).value) {
      setPicked(timePicker, this.timeControl(field) as FormControl<string>, DEFAULT_START_TIME);
    }
  }

  timePicked(field: CurationField, timePicker: SimpleDateComponent): void {
    this.timeControl(field).setValue(pickedTimeText(timePicker.dateControl.value));
  }

  // Clears a date and time (a guide page that isn't to be published yet).
  clearDateTime(field: CurationField): void {
    this.dateControl(field).setValue('');
    this.timeControl(field).setValue('');
    this.pickerLoad.update((load) => load + 1);
  }

  numberId(): number {
    return Number(this.id());
  }

  // --- saving ---

  save(): void {
    const kind = this.kind();
    if (!kind || kind.linksOnly || this.saving()) return;
    const value = this.form().getRawValue();
    this.fillBlankSlug(kind, value);
    const result = rowFromFormValue(kind, value);
    if (!result.ok) {
      this.formError.set(result.error);
      return;
    }
    const row = result.row;
    if (kind.verifiedColumn && this.markVerified.value) {
      row[kind.verifiedColumn] = String(nowUs());
    }
    const id = this.id();
    // Only what's written: an edit's changes, or the new record's row.
    const written = id ? changedColumns(kind, row, this.original()) : rowForInsert(kind, row);

    this.saving.set(true);
    this.formError.set('');
    // Not tied to the page: once a write starts, the rest follow it (a half-
    // saved set of scenes is worse than a page that's gone).
    this.uniqueProblem(kind, written, id)
      .pipe(
        switchMap((problem): Observable<SaveOutcome> =>
          problem
            ? of({ problem })
            : this.writeRow(kind, id, written).pipe(
                switchMap((savedId) =>
                  this.saveTags(kind, savedId, id !== null).pipe(
                    map((tagsSaved) => ({ savedId, tagsSaved })),
                  ),
                ),
              ),
        ),
      )
      .subscribe({
        next: (outcome) => {
          if (this.destroyed) return;
          this.saving.set(false);
          if ('problem' in outcome) {
            this.formError.set(outcome.problem);
            return;
          }
          this.saved(kind, id, outcome.savedId, outcome.tagsSaved);
        },
        error: (error: unknown) => {
          if (this.destroyed) return;
          this.saving.set(false);
          this.formError.set(saveProblem(error, kind));
        },
      });
  }

  private saved(kind: CurationKind, id: string | null, savedId: string, tagsSaved: boolean): void {
    this.markVerified.setValue(false);
    const name = capitalized(kind.singular);
    const tagsMissed = `${name} ${id ? 'saved' : 'added'}, but some of its ${this.tagWords(kind)} didn't save. They show as they are now: check them and save again.`;
    if (id) {
      if (tagsSaved) {
        this.toast.success(`${name} saved.`);
      } else {
        this.formError.set(tagsMissed);
      }
      this.reload(kind, id);
      return;
    }
    // Its own page, where the photo, gallery and links go.
    if (tagsSaved) {
      this.toast.success(`${name} added.`);
    } else {
      this.toast.error(tagsMissed);
    }
    void this.router.navigateByUrl(editPath(kind, savedId), { replaceUrl: true });
  }

  // "scenes", "categories and scenes".
  private tagWords(kind: CurationKind): string {
    return listed((kind.tags ?? []).map((tags) => tags.legend.toLowerCase())) || 'choices';
  }

  // --- deleting ---

  askToDelete(): void {
    const kind = this.kind();
    const id = this.id();
    if (!kind || !id) return;
    this.confirmingDelete.set(true);
    this.deleteBlocked.set('');
    this.dependentCheck?.unsubscribe();
    if (!kind.dependents?.length) {
      this.deleteCheck.set('done');
      return;
    }
    this.deleteCheck.set('checking');
    this.dependentCheck = countDependents(this.curation, kind.table, kind.dependents, id)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe((counts) => {
        this.deleteBlocked.set(deleteBlocker(counts, kind.insteadOfDeleting));
        this.deleteCheck.set('done');
      });
  }

  // Back to the Delete button, where the person was.
  cancelDelete(): void {
    if (this.deleting()) return;
    this.closeDeleteConfirm();
    afterNextRender(
      () => (this.deleteButton()?.nativeElement as HTMLElement | undefined)?.focus(),
      { injector: this.injector },
    );
  }

  delete(): void {
    const kind = this.kind();
    const id = this.id();
    if (!kind || !id || this.deleteCheck() !== 'done' || this.deleteBlocked()) return;
    this.deleting.set(true);
    this.crud
      .deleteItem(kind.table, 'id', id)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.deleting.set(false);
          this.toast.success(`${capitalized(kind.singular)} deleted.`);
          void this.router.navigateByUrl(editPath(kind));
        },
        error: (error: unknown) => {
          this.deleting.set(false);
          this.closeDeleteConfirm();
          const detail = serverDetail(error);
          this.formError.set(
            `The ${kind.singular} couldn't be deleted${detail ? `: ${detail}` : '. Please try again.'}`,
          );
        },
      });
  }

  private closeDeleteConfirm(): void {
    this.dependentCheck?.unsubscribe();
    this.dependentCheck = null;
    this.confirmingDelete.set(false);
    this.deleteCheck.set('done');
    this.deleteBlocked.set('');
  }

  // --- loading ---

  private load(kind: CurationKind, id: string | null): Observable<Loaded | string> {
    if (kind.linksOnly && !id) {
      return of(`A ${kind.singular} is added under Lists, by an events curator.`);
    }
    const tags = kind.tags ?? [];
    const vocabularies = [...new Set(tags.map((set) => set.vocabulary))];
    return forkJoin({
      refs: loadRefLabels(this.crud, kind),
      tagChoices: vocabularies.length
        ? forkJoin(
            Object.fromEntries(
              vocabularies.map((vocabulary) => [vocabulary, loadTagChoices(this.crud, vocabulary)]),
            ),
          )
        : of({} as Record<string, TagChoice[]>),
      row: id
        ? this.crud
            .getRow(kind.table, 'id', id)
            .pipe(map((result) => dataResultsToRecords(result)[0] ?? null))
        : of(null),
      assignments:
        id && tags.length
          ? forkJoin(
              Object.fromEntries(
                tags.map((set) => [set.table, loadAssignments(this.crud, set, id)]),
              ),
            )
          : of({} as Record<string, AssignmentRow[]>),
    }).pipe(
      map((loaded): Loaded | string =>
        id && !loaded.row
          ? `That ${kind.singular} wasn't found. It may have been deleted.`
          : { kind, id, ...loaded },
      ),
      catchError(() => of(`The ${kind.singular} couldn't be loaded. Please try again.`)),
    );
  }

  private reload(kind: CurationKind, id: string): void {
    this.load(kind, id)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe((loaded) => {
        if (typeof loaded === 'string') {
          this.loadError.set(loaded);
        } else {
          this.fill(loaded);
        }
      });
  }

  private fill(loaded: Loaded): void {
    const { kind, id, row } = loaded;
    const original = row ?? {};
    const value: CurationFormValue = row ? formValueFromRow(kind, row) : newFormValue(kind);
    const controls: Record<string, FormControl<string | boolean>> = {};
    for (const [key, initial] of Object.entries(value)) {
      controls[key] = new FormControl<string | boolean>(initial, { nonNullable: true });
    }
    // A stored value the list lacks (an old row's) stays on offer.
    this.fieldChoices = new Map(
      kind.fields
        .filter((field) => field.choices)
        .map((field) => {
          const stored = original[field.column];
          const known = field.choices!.some((choice) => choice.value === (stored ?? ''));
          return [
            field.column,
            stored && !known
              ? [...field.choices!, { value: stored, label: stored }]
              : [...field.choices!],
          ];
        }),
    );
    this.pickerInfos.clear();
    this.kind.set(kind);
    this.id.set(id);
    this.original.set(original);
    this.refs.set(loaded.refs);
    this.tagChoices.set(loaded.tagChoices);
    this.originalAssignments = loaded.assignments;
    this.selectedTags.set(
      Object.fromEntries(
        Object.entries(loaded.assignments).map(([table, rows]) => [
          table,
          rows.map((r) => r.tagId),
        ]),
      ),
    );
    const form: CurationForm = new FormGroup(controls);
    this.form.set(form);
    this.markVerified.setValue(false);
    this.pickerLoad.update((load) => load + 1);
    this.followers.forEach((follower) => follower.unsubscribe());
    this.followers = id ? [] : this.follow(kind, form);
  }

  // On a new record, the slug follows its name (or, for a venue profile, its
  // venue) and the cadence its section, each until it's set by hand.
  private follow(kind: CurationKind, form: CurationForm): Subscription[] {
    const followers: Subscription[] = [];
    const slug = form.controls['slug'];
    const name = kind.slugFrom ? form.controls[kind.slugFrom] : undefined;
    if (slug && name) {
      followers.push(
        name.valueChanges.pipe(takeUntilDestroyed(this.destroyRef)).subscribe(() => {
          if (!slug.dirty) slug.setValue(this.slugSource(kind, form.getRawValue()));
        }),
      );
    }
    const cadence = form.controls['volatility_tier'];
    const leader = kind.cadenceFrom ? form.controls[kind.cadenceFrom.column] : undefined;
    if (cadence && leader) {
      const followLeader = () => {
        const tier = followedCadence(kind, form.getRawValue());
        if (tier !== null && !cadence.dirty) cadence.setValue(tier);
      };
      followLeader();
      followers.push(
        leader.valueChanges.pipe(takeUntilDestroyed(this.destroyRef)).subscribe(followLeader),
      );
    }
    return followers;
  }

  private slugSource(kind: CurationKind, value: CurationFormValue): string {
    const field = kind.fields.find((candidate) => candidate.column === kind.slugFrom);
    const raw = String(value[kind.slugFrom ?? ''] ?? '');
    const text = field?.ref ? (this.refs().get(field.ref.table)?.get(raw) ?? '') : raw;
    return slugify(text);
  }

  private fillBlankSlug(kind: CurationKind, value: CurationFormValue): void {
    if (kind.slugFrom && 'slug' in value && !String(value['slug']).trim()) {
      value['slug'] = this.slugSource(kind, value);
      this.form().controls['slug']?.setValue(value['slug']);
    }
  }

  // A unique field's new value that another record holds, in words; '' when
  // none does. The insert would fail with no reason the page could give.
  private uniqueProblem(
    kind: CurationKind,
    written: CurationRow,
    id: string | null,
  ): Observable<string> {
    const checked = kind.fields.filter((field) => field.unique && (written[field.column] ?? '') !== '');
    if (checked.length === 0) {
      return of('');
    }
    return forkJoin(
      checked.map((field) =>
        takenByAnother(this.crud, kind.table, field.column, written[field.column], id).pipe(
          map((taken) => (taken ? takenProblem(kind, field) : '')),
        ),
      ),
    ).pipe(map((problems) => problems.find((problem) => problem !== '') ?? ''));
  }

  // Writes the row; emits the record's id.
  private writeRow(kind: CurationKind, id: string | null, written: CurationRow): Observable<string> {
    if (!id) {
      return this.crud.addItemFetchPrimaryKey({ table_name: kind.table, value: written });
    }
    if (Object.keys(written).length === 0) {
      return of(id);
    }
    return this.crud
      .updateItem({
        table_name: kind.table,
        column_name: 'id',
        column_value: id,
        value: { ...written, updated_us: String(nowUs()) },
      })
      .pipe(map(() => id));
  }

  // The checkbox changes as assignment rows added and deleted, one at a time.
  // Every write is tried; emits whether they all landed.
  private saveTags(kind: CurationKind, ownerId: string, existing: boolean): Observable<boolean> {
    const writes: Observable<unknown>[] = [];
    for (const tags of kind.tags ?? []) {
      const changes = assignmentChanges(
        existing ? (this.originalAssignments[tags.table] ?? []) : [],
        this.tagChoicesFor(tags).map((choice) => choice.id),
        this.selectedTags()[tags.table] ?? [],
      );
      writes.push(
        ...changes.remove.map((rowId) => this.crud.deleteItem(tags.table, 'id', rowId)),
        ...changes.add.map((tagId) =>
          this.crud.addItem({
            table_name: tags.table,
            value: { [tags.ownerColumn]: ownerId, [tags.tagColumn]: String(tagId) },
          }),
        ),
      );
    }
    const tried = writes.map((write) =>
      write.pipe(
        map(() => true),
        catchError(() => of(false)),
      ),
    );
    return tried.length
      ? concat(...tried).pipe(
          toArray(),
          map((results) => results.every(Boolean)),
        )
      : of(true);
  }
}

import {
  afterNextRender,
  Component,
  DestroyRef,
  effect,
  ElementRef,
  inject,
  Injector,
  input,
  signal,
  untracked,
  viewChild,
} from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { catchError, concat, last, map, of, Subject, switchMap, tap } from 'rxjs';
import { MatButtonModule } from '@angular/material/button';
import { MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatSelectModule } from '@angular/material/select';
import { HONUWARE_CRUD_ACCESS } from '@honuware/ui/access';
import { ToastService } from '@honuware/ui/foundation';
import { dataResultsToRecords } from '../../../core/types/events.types';
import { nowUs } from '../../../core/utils/events-date.utils';
import { MAX_ROWS } from './curation-data';
import { PLATFORM_CHOICES } from './curation-kinds';

const LINKS_TABLE = 'guide_links';
// The seed steps sort_order by 10, so a link can be slotted in between.
const SORT_STEP = 10;

// One link as the editor shows it.
export interface GuideLinkRow {
  id: string;
  label: string;
  url: string;
  platform: string;
  sortOrder: number;
}

type LinkForm = FormGroup<{
  label: FormControl<string>;
  url: FormControl<string>;
  platform: FormControl<string>;
}>;

function linkForm(): LinkForm {
  return new FormGroup({
    label: new FormControl('', { nonNullable: true }),
    url: new FormControl('', { nonNullable: true }),
    platform: new FormControl('website', { nonNullable: true }),
  });
}

// What's wrong with a link as typed, or ''.
export function linkProblem(value: { label: string; url: string; platform: string }): string {
  if (!value.label.trim()) return "Give the link its text, like the group's name.";
  if (!/^https?:\/\/\S+$/i.test(value.url.trim())) {
    return 'The address must start with https:// (or http://).';
  }
  if (!PLATFORM_CHOICES.some((choice) => choice.value === value.platform)) {
    return 'Pick where the link goes.';
  }
  return '';
}

// AD1: a guide listing's links (guide_links): a venue profile's, an
// organization's, a place's or a scene's. Each link belongs to exactly one of
// them (the table's CHECK), named by `ownerColumn`. Add, edit in place, move
// up or down, and remove after a confirm, each saved at once through the
// generic CRUD (guide_links is a manage_guide table).
@Component({
  selector: 'app-curation-links-editor',
  imports: [
    ReactiveFormsModule,
    MatButtonModule,
    MatFormFieldModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatSelectModule,
  ],
  templateUrl: './curation-links-editor.html',
  styleUrl: './curation-links-editor.scss',
})
export class CurationLinksEditor {
  private crud = inject(HONUWARE_CRUD_ACCESS);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);
  private host = inject<ElementRef<HTMLElement>>(ElementRef);
  private injector = inject(Injector);
  // Each load replaces the one before it, so a slow read can't land last.
  private loads = new Subject<{ column: string; id: string }>();
  private readonly keepButton = viewChild('keepButton', { read: ElementRef });

  readonly ownerColumn = input.required<string>();
  readonly ownerId = input.required<string>();

  readonly loading = signal(true);
  readonly failed = signal(false);
  readonly rows = signal<GuideLinkRow[]>([]);
  readonly busy = signal(false);
  readonly editingId = signal<string | null>(null);
  readonly confirmingRemoveId = signal<string | null>(null);
  readonly addError = signal('');
  readonly editError = signal('');

  readonly addForm = linkForm();
  readonly editForm = linkForm();

  get platforms() {
    return PLATFORM_CHOICES;
  }

  constructor() {
    this.loads
      .pipe(
        tap(() => {
          this.loading.set(true);
          this.failed.set(false);
        }),
        switchMap(({ column, id }) =>
          this.crud
            .getFilteredTableRows(LINKS_TABLE, 'id', true, MAX_ROWS, 0, [
              { column_name: column, column_value: id },
            ])
            .pipe(
              map((result) => linkRows(dataResultsToRecords(result))),
              catchError(() => of(null)),
            ),
        ),
        takeUntilDestroyed(this.destroyRef),
      )
      .subscribe((rows) => {
        this.loading.set(false);
        if (rows === null) {
          this.failed.set(true);
        } else {
          this.rows.set(rows);
        }
      });
    effect(() => {
      const column = this.ownerColumn();
      const id = this.ownerId();
      untracked(() => {
        this.editingId.set(null);
        this.confirmingRemoveId.set(null);
        this.load(column, id);
      });
    });
    // A remove's confirm takes the focus when it opens, on its safe choice.
    effect(() => {
      (this.keepButton()?.nativeElement as HTMLElement | undefined)?.focus();
    });
  }

  platformLabel(value: string): string {
    return PLATFORM_CHOICES.find((choice) => choice.value === value)?.label ?? value;
  }

  add(): void {
    const value = this.addForm.getRawValue();
    const problem = linkProblem(value);
    this.addError.set(problem);
    if (problem) return;
    const last = this.rows().at(-1);
    this.busy.set(true);
    this.crud
      .addItem({
        table_name: LINKS_TABLE,
        value: {
          label: value.label.trim(),
          url: value.url.trim(),
          platform: value.platform,
          sort_order: String((last?.sortOrder ?? 0) + SORT_STEP),
          [this.ownerColumn()]: this.ownerId(),
        },
      })
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.busy.set(false);
          this.addForm.reset();
          this.toast.success('Link added.');
          this.load(this.ownerColumn(), this.ownerId());
        },
        error: () => {
          this.busy.set(false);
          this.addError.set("The link couldn't be added. Please try again.");
        },
      });
  }

  startEdit(row: GuideLinkRow): void {
    this.confirmingRemoveId.set(null);
    this.editError.set('');
    this.editForm.setValue({ label: row.label, url: row.url, platform: row.platform });
    this.editingId.set(row.id);
  }

  cancelEdit(): void {
    this.editingId.set(null);
    this.editError.set('');
  }

  saveEdit(row: GuideLinkRow): void {
    const value = this.editForm.getRawValue();
    const problem = linkProblem(value);
    this.editError.set(problem);
    if (problem) return;
    const changes: Record<string, string> = {};
    if (value.label.trim() !== row.label) changes['label'] = value.label.trim();
    if (value.url.trim() !== row.url) changes['url'] = value.url.trim();
    if (value.platform !== row.platform) changes['platform'] = value.platform;
    if (Object.keys(changes).length === 0) {
      this.cancelEdit();
      return;
    }
    this.write(row.id, { ...changes, updated_us: String(nowUs()) }, 'Link saved.', () =>
      this.editingId.set(null),
    );
  }

  // Swaps the two links' sort orders (or numbers them all afresh when two
  // share one, so the order holds).
  move(index: number, by: -1 | 1): void {
    const rows = this.rows();
    const target = index + by;
    if (this.busy() || target < 0 || target >= rows.length) return;
    const distinct = new Set(rows.map((row) => row.sortOrder)).size === rows.length;
    const reordered = [...rows];
    [reordered[index], reordered[target]] = [reordered[target], reordered[index]];
    const writes = distinct
      ? [
          { id: rows[index].id, sortOrder: rows[target].sortOrder },
          { id: rows[target].id, sortOrder: rows[index].sortOrder },
        ]
      : reordered.map((row, place) => ({ id: row.id, sortOrder: (place + 1) * SORT_STEP }));
    this.busy.set(true);
    concat(
      ...writes.map((write) =>
        this.crud.updateItem({
          table_name: LINKS_TABLE,
          column_name: 'id',
          column_value: write.id,
          value: { sort_order: String(write.sortOrder) },
        }),
      ),
    )
      .pipe(last(), takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.busy.set(false);
          this.load(this.ownerColumn(), this.ownerId());
        },
        error: () => {
          this.busy.set(false);
          this.toast.error("The new order couldn't be saved. Please try again.");
          this.load(this.ownerColumn(), this.ownerId());
        },
      });
  }

  askToRemove(row: GuideLinkRow): void {
    this.editingId.set(null);
    this.confirmingRemoveId.set(row.id);
  }

  // Back to the link's Remove button, where the person was.
  cancelRemove(): void {
    const id = this.confirmingRemoveId();
    this.confirmingRemoveId.set(null);
    if (id === null) return;
    afterNextRender(
      () =>
        this.host.nativeElement
          .querySelector<HTMLElement>(`[data-remove-id="${id}"]`)
          ?.focus(),
      { injector: this.injector },
    );
  }

  remove(row: GuideLinkRow): void {
    this.confirmingRemoveId.set(null);
    this.busy.set(true);
    this.crud
      .deleteItem(LINKS_TABLE, 'id', row.id)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.busy.set(false);
          this.rows.update((rows) => rows.filter((candidate) => candidate.id !== row.id));
          this.toast.success('Link removed.');
        },
        error: () => {
          this.busy.set(false);
          this.toast.error("The link couldn't be removed. Please try again.");
        },
      });
  }

  private write(id: string, value: Record<string, string>, done: string, after: () => void): void {
    this.busy.set(true);
    this.crud
      .updateItem({ table_name: LINKS_TABLE, column_name: 'id', column_value: id, value })
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.busy.set(false);
          after();
          this.toast.success(done);
          this.load(this.ownerColumn(), this.ownerId());
        },
        error: () => {
          this.busy.set(false);
          this.editError.set("The link couldn't be saved. Please try again.");
        },
      });
  }

  private load(column: string, id: string): void {
    this.loads.next({ column, id });
  }
}

// The rows as the editor shows them, in their order.
function linkRows(rows: Record<string, string>[]): GuideLinkRow[] {
  return rows
    .map((row): GuideLinkRow => ({
      id: row['id'],
      label: row['label'] ?? '',
      url: row['url'] ?? '',
      platform: row['platform'] ?? '',
      sortOrder: Number(row['sort_order']) || 0,
    }))
    .sort((a, b) => a.sortOrder - b.sortOrder || Number(a.id) - Number(b.id));
}

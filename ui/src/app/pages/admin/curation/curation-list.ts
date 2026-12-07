import { Component, computed, DestroyRef, inject, signal } from '@angular/core';
import { takeUntilDestroyed, toSignal } from '@angular/core/rxjs-interop';
import { NgTemplateOutlet } from '@angular/common';
import { ActivatedRoute, RouterLink } from '@angular/router';
import { catchError, EMPTY, forkJoin, map, of, switchMap, tap } from 'rxjs';
import { MatButtonModule } from '@angular/material/button';
import { MatFormFieldModule } from '@angular/material/form-field';
import { MatIconModule } from '@angular/material/icon';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatTabsModule } from '@angular/material/tabs';
import { HONUWARE_CRUD_ACCESS } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import {
  CURATION_GROUP_TITLES,
  curationKind,
  CurationKind,
  CurationRow,
  editPath,
  groupKinds,
  RefLabels,
  STATUS_CHOICES,
  withoutAccents,
} from './curation-kinds';
import { loadRefLabels, loadRows, MAX_ROWS } from './curation-data';

// One line of the list.
export interface CurationListItem {
  id: string;
  title: string;
  summary: string;
  // The status's label, when it's anything but open.
  status: string;
  path: string;
}

// Lower case, with accents dropped, for a search that ignores both.
function folded(text: string): string {
  return withoutAccents(text).toLowerCase();
}

// AD1: one kind of record's list, at /admin/edit/:kind: the group's tabs (the
// Lists page holds categories, scenes and neighborhoods; the Guide page its
// six, each tab only for whoever may edit it), a search over the names
// and summaries, "Add", and each record linking to its editor. A list is
// short (tens of rows), so it's read whole and searched in the page.
@Component({
  selector: 'app-curation-list',
  imports: [
    NgTemplateOutlet,
    RouterLink,
    MatButtonModule,
    MatFormFieldModule,
    MatIconModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatTabsModule,
  ],
  templateUrl: './curation-list.html',
  styleUrl: './curation-list.scss',
})
export class CurationListPage {
  private crud = inject(HONUWARE_CRUD_ACCESS);
  private auth = inject(AuthService);
  private route = inject(ActivatedRoute);
  private destroyRef = inject(DestroyRef);
  private readonly authData = toSignal(this.auth.authData$, {
    initialValue: this.auth.authData,
  });

  // The tab, from the route; the same page serves each as the tabs change it.
  readonly kind = toSignal(
    this.route.paramMap.pipe(map((params) => curationKind(params.get('kind')))),
    { initialValue: null },
  );
  readonly heading = computed(() => {
    const kind = this.kind();
    return kind ? CURATION_GROUP_TITLES[kind.group] : '';
  });
  readonly tabs = computed(() => {
    const kind = this.kind();
    return kind ? groupKinds(kind.group, this.authData()) : [];
  });

  readonly loading = signal(true);
  readonly failed = signal(false);
  readonly search = signal('');
  private readonly items = signal<CurationListItem[]>([]);
  // How many rows the table holds, when it's more than the list shows.
  readonly overflow = signal<number | null>(null);
  // A getter, not a field: vitest reads an imported constant as a field's
  // whole initializer as undefined in the full suite.
  get maxRows(): number {
    return MAX_ROWS;
  }

  readonly shown = computed(() => {
    const words = folded(this.search().trim()).split(/\s+/).filter(Boolean);
    return this.items().filter((item) => {
      const text = folded(`${item.title} ${item.summary}`);
      return words.every((word) => text.includes(word));
    });
  });

  constructor() {
    // Reloads on each tab; switchMap drops a reply for a tab that's been left.
    this.route.paramMap
      .pipe(
        map((params) => curationKind(params.get('kind'))),
        tap(() => {
          this.search.set('');
          this.items.set([]);
          this.overflow.set(null);
          this.failed.set(false);
          this.loading.set(true);
        }),
        switchMap((kind) =>
          kind
            ? forkJoin({
                loaded: loadRows(this.crud, kind.table),
                refs: loadRefLabels(this.crud, kind),
              }).pipe(
                map(({ loaded, refs }) => ({ kind, loaded, refs })),
                catchError(() => of(null)),
              )
            : EMPTY,
        ),
        takeUntilDestroyed(this.destroyRef),
      )
      .subscribe((result) => {
        this.loading.set(false);
        if (!result) {
          this.failed.set(true);
          return;
        }
        this.items.set(listItems(result.kind, result.loaded.rows, result.refs));
        this.overflow.set(result.loaded.total > MAX_ROWS ? result.loaded.total : null);
      });
  }

  newPath(kind: CurationKind): string {
    return editPath(kind, 'new');
  }

  tabPath(kind: CurationKind): string {
    return editPath(kind);
  }

  setSearch(text: string): void {
    this.search.set(text);
  }
}

// The rows as the list shows them: by sort order where the kind keeps one,
// otherwise by name.
export function listItems(
  kind: CurationKind,
  rows: CurationRow[],
  refs: RefLabels,
): CurationListItem[] {
  const sortColumn = kind.sortColumn;
  return rows
    .map((row) => ({
      row,
      item: {
        id: row['id'],
        title: kind.title(row, refs) || `${kind.singular} #${row['id']}`,
        summary: kind.summary(row, refs),
        status:
          kind.statusColumn && row[kind.statusColumn] && row[kind.statusColumn] !== 'open'
            ? (STATUS_CHOICES.find((choice) => choice.value === row[kind.statusColumn!])?.label ??
              row[kind.statusColumn])
            : '',
        path: editPath(kind, row['id']),
      },
    }))
    .sort(
      (a, b) =>
        (sortColumn ? (Number(a.row[sortColumn]) || 0) - (Number(b.row[sortColumn]) || 0) : 0) ||
        a.item.title.localeCompare(b.item.title),
    )
    .map(({ item }) => item);
}

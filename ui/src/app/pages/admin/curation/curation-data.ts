import { CrudAccess, DataResults } from '@honuware/ui/access';
import { catchError, forkJoin, map, Observable, of } from 'rxjs';
import { CurationAccess } from '../../../core/curation-access/curation-access';
import { dataResultsToRecords } from '../../../core/types/events.types';
import { AssignmentRow } from '../manage-events-form';
import {
  CurationDependent,
  CurationKind,
  CurationRef,
  CurationRow,
  CurationTagSet,
  isTrue,
  RefLabels,
} from './curation-kinds';

// AD1: the curator editors' reads, through the generic CRUD. Every table here
// is one the kind's audience reaches: their own tables by grant, and the
// vocabularies and venues, which anyone may read (PopulateAllowedTables). The
// delete check is the one read that isn't: see countDependents.

// More rows than any of these tables holds; the list says so if one ever has more.
export const MAX_ROWS = 1000;

export interface LoadedRows {
  rows: CurationRow[];
  total: number;
}

export function loadRows(crud: CrudAccess, table: string): Observable<LoadedRows> {
  return crud
    .getRowsByColumn(table, 'id', true, MAX_ROWS, 0)
    .pipe(map((result) => ({ rows: dataResultsToRecords(result), total: result.totalCount })));
}

// The tables the kind's 'ref' fields (and its title) name, as id → label.
export function loadRefLabels(crud: CrudAccess, kind: CurationKind): Observable<RefLabels> {
  const refs = new Map<string, CurationRef>();
  for (const field of kind.fields) {
    if (field.ref) refs.set(field.ref.table, field.ref);
  }
  if (refs.size === 0) {
    return of(new Map());
  }
  return forkJoin(
    [...refs.values()].map((ref) =>
      crud
        .getRowsByColumn(ref.table, 'id', true, MAX_ROWS, 0)
        .pipe(
          map(
            (result: DataResults) =>
              [
                ref.table,
                new Map(
                  dataResultsToRecords(result).map((row) => [
                    row['id'],
                    row[ref.labelColumn] ?? '',
                  ]),
                ),
              ] as const,
          ),
        ),
    ),
  ).pipe(map((entries) => new Map(entries)));
}

export interface RefOption {
  value: string;
  label: string;
}

// A ref field's choices, by name. The stored value stays on offer even when
// its row wasn't read (so the drop-down doesn't show it blank, and a save
// doesn't clear it).
export function refOptions(labels: RefLabels, ref: CurationRef, stored = ''): RefOption[] {
  const known = labels.get(ref.table) ?? new Map<string, string>();
  const options = [...known.entries()]
    .map(([value, label]) => ({ value, label: label || `#${value}` }))
    .sort((a, b) => a.label.localeCompare(b.label));
  return stored && !known.has(stored) ? [...options, { value: stored, label: `#${stored}` }] : options;
}

// How many rows point at a record through one of its kind's dependents.
export interface DependentCount {
  dependent: CurationDependent;
  count: number;
}

// The kind's dependents, counted by the server (CurationAccess), which reaches
// the tables a curator can't read: an events curator's venue can have guide
// profiles, and a guide curator's can have events. A dependent the server
// doesn't list has no foreign key behind it, so nothing would go with the
// record: 0. null when the count couldn't be had.
export function countDependents(
  curation: CurationAccess,
  table: string,
  dependents: readonly CurationDependent[],
  id: string,
): Observable<DependentCount[] | null> {
  if (dependents.length === 0) {
    return of([]);
  }
  return curation.recordReferences(table, id).pipe(
    map((references) =>
      dependents.map((dependent) => ({
        dependent,
        count:
          references.find(
            (reference) =>
              reference.table === dependent.table && reference.column === dependent.column,
          )?.count ?? 0,
      })),
    ),
    catchError(() => of(null)),
  );
}

// What stands in the way of a delete, in words; '' when nothing does. `counts`
// is null when they couldn't be had.
export function deleteBlocker(
  counts: readonly DependentCount[] | null,
  insteadOfDeleting = '',
): string {
  if (counts === null) {
    return `What uses it couldn't be checked, so it can't be deleted now. Please try again.`;
  }
  const instead = insteadOfDeleting ? ` ${insteadOfDeleting}` : '';
  const used = counts.filter((entry) => entry.count > 0);
  if (used.length === 0) {
    return '';
  }
  const words = used.map(
    ({ dependent, count }) => `${count} ${count === 1 ? dependent.one : dependent.many}`,
  );
  const verb = used.length === 1 && used[0].count === 1 ? 'uses' : 'use';
  return `It can't be deleted while ${listed(words)} ${verb} it.${instead}`;
}

// "a", "a and b", "a, b and c".
export function listed(parts: readonly string[]): string {
  if (parts.length <= 1) return parts[0] ?? '';
  return `${parts.slice(0, -1).join(', ')} and ${parts[parts.length - 1]}`;
}

// Whether another row (not `exceptId`) already holds this value in a unique
// column. A failed read says no: the server's constraint still has the last
// word.
export function takenByAnother(
  crud: CrudAccess,
  table: string,
  column: string,
  value: string,
  exceptId: string | null,
): Observable<boolean> {
  return crud
    .getFilteredTableRows(table, 'id', true, 2, 0, [{ column_name: column, column_value: value }])
    .pipe(
      map((result) => dataResultsToRecords(result).some((row) => row['id'] !== exceptId)),
      catchError(() => of(false)),
    );
}

// A scene or category the form offers as a checkbox.
export interface TagChoice {
  id: number;
  label: string;
}

// The vocabulary's turned-on entries, in their sort order. Assignments to one
// that's turned off aren't shown, so a save leaves them alone (as the event
// editor does).
export function loadTagChoices(crud: CrudAccess, vocabulary: string): Observable<TagChoice[]> {
  return crud.getRowsByColumn(vocabulary, 'id', true, MAX_ROWS, 0).pipe(
    map((result) =>
      dataResultsToRecords(result)
        .filter(
          (row) => row['enabled'] === undefined || row['enabled'] === '' || isTrue(row['enabled']),
        )
        .sort(
          (a, b) =>
            (Number(a['sort_order']) || 0) - (Number(b['sort_order']) || 0) ||
            (a['display_name'] ?? '').localeCompare(b['display_name'] ?? ''),
        )
        .map((row) => ({ id: Number(row['id']), label: row['display_name'] ?? row['slug'] ?? '' })),
    ),
  );
}

export function loadAssignments(
  crud: CrudAccess,
  tags: CurationTagSet,
  ownerId: string,
): Observable<AssignmentRow[]> {
  return crud
    .getFilteredTableRows(tags.table, 'id', true, MAX_ROWS, 0, [
      { column_name: tags.ownerColumn, column_value: ownerId },
    ])
    .pipe(
      map((result) =>
        dataResultsToRecords(result).map((row) => ({
          id: row['id'],
          tagId: Number(row[tags.tagColumn]),
        })),
      ),
    );
}

// What the server said went wrong, for a message: the problem body's detail,
// or the error's own message.
export function serverDetail(error: unknown): string {
  const raw = error as { error?: { detail?: unknown } | string; message?: unknown } | null;
  const body = raw?.error;
  const detail =
    typeof body === 'object' && body !== null && typeof body.detail === 'string'
      ? body.detail
      : typeof body === 'string'
        ? body
        : '';
  return detail || (typeof raw?.message === 'string' ? raw.message : '');
}

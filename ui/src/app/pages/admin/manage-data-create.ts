import { FactoryProvider, inject, Injectable, signal } from '@angular/core';
import {
  AddItemBody,
  ColumnDataInfo,
  CrudAccess,
  DatabaseSchema,
  HONUWARE_CRUD_ACCESS,
} from '@honuware/ui/access';
import { Observable, tap } from 'rxjs';

// Why a Create on Manage Data added nothing. The form is @honuware/ui's, and it
// only logs a refused add, so the page listens to the add itself and says why
// under the form (AdminPage).

/** A Create the server didn't take: what was sent, and the answer's status. */
export interface FailedCreate {
  tableName: string;
  value: Record<string, unknown>;
  status: number;
}

@Injectable({ providedIn: 'root' })
export class ManageDataCreates {
  readonly failed = signal<FailedCreate | null>(null);

  clear(): void {
    this.failed.set(null);
  }

  /** The add, with its failure kept. A new try clears the last one's. */
  watch<T>(body: AddItemBody, add: Observable<T>): Observable<T> {
    this.clear();
    return add.pipe(
      tap({
        error: (error: { status?: number } | null) =>
          this.failed.set({
            tableName: body.table_name,
            value: body.value as Record<string, unknown>,
            status: error?.status ?? 0,
          }),
      }),
    );
  }
}

/**
 * The CRUD access for the /admin/tables routes: the app's own, with its adds
 * watched. Provided on the route, so the other admin pages, which say what went
 * wrong themselves, keep the plain one.
 */
export const MANAGE_DATA_CRUD_ACCESS: FactoryProvider = {
  provide: HONUWARE_CRUD_ACCESS,
  useFactory: (): CrudAccess => {
    const access = inject(HONUWARE_CRUD_ACCESS, { skipSelf: true });
    const creates = inject(ManageDataCreates);
    const watched: Pick<CrudAccess, 'addItem' | 'addItemFetchPrimaryKey'> = {
      addItem: (body) => creates.watch(body, access.addItem(body)),
      addItemFetchPrimaryKey: (body) => creates.watch(body, access.addItemFetchPrimaryKey(body)),
    };
    // Everything else is the app's access itself.
    return Object.assign(Object.create(access) as CrudAccess, watched);
  },
};

// The server writes a yes or no as 't' or 'f', whatever the type says.
function isYes(value: unknown): boolean {
  return value === true || value === 't';
}

function labelOf(column: ColumnDataInfo): string {
  return column.label || column.column_friendly_name || column.column_name;
}

function isCheckbox(column: ColumnDataInfo): boolean {
  return (
    column.type.toLowerCase().startsWith('bool') ||
    column.html_input_type === 'bool' ||
    column.html_input_type === 'checkbox'
  );
}

/** The labels of a table's dropdowns that must be chosen. */
export function requiredDropdownLabels(schema: DatabaseSchema, tableName: string): string[] {
  const table = schema.tables.find((each) => each.table_name === tableName);
  return (table?.columns ?? [])
    .filter((column) => column.html_input_type === 'enum' && isYes(column.required))
    .map(labelOf);
}

/** The labels of the required fields a Create left empty. */
function emptyRequiredLabels(failed: FailedCreate, schema: DatabaseSchema): string[] {
  const table = schema.tables.find((each) => each.table_name === failed.tableName);
  return (
    (table?.columns ?? [])
      .filter((column) => isYes(column.required) && !isYes(column.primary_key))
      .filter((column) => !isYes(column.hidden) && !isYes(column.readonly))
      // An untouched box is an answer, and a default fills its own field.
      .filter((column) => !isCheckbox(column) && !column.default_value)
      .filter((column) => (failed.value[column.column_name] ?? '') === '')
      .map(labelOf)
  );
}

/**
 * A failed Create, in words. The server's 500 never says what was wrong, so the
 * required fields left empty are read from the form's own schema. The schema
 * doesn't say which of them the database has a default for (an organization's
 * Status), so an empty field is never given as the only possible reason.
 */
export function createProblem(failed: FailedCreate, schema: DatabaseSchema): string {
  if (failed.status === 401 || failed.status === 403) {
    return (
      'Nothing was created: the server refused it. Your sign-in may have ended. ' +
      'Sign in again in another tab, then press Create here.'
    );
  }
  if (failed.status === 0) {
    return "The server didn't answer, so this may not have been created. Check the table before you try again.";
  }
  const badValue =
    "one of the values isn't allowed, or another row already has it (a slug, for example).";
  const empty = emptyRequiredLabels(failed, schema);
  if (empty.length > 0) {
    return (
      `Nothing was created. Required, and still empty: ${empty.join(', ')}. ` +
      `Some fields are filled in for you when left empty, so if that isn't why, ${badValue}`
    );
  }
  return `Nothing was created: ${badValue}`;
}

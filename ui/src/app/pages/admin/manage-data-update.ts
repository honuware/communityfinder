import { FactoryProvider, inject, Injectable, signal } from '@angular/core';
import {
  ColumnDataInfo,
  CrudAccess,
  DatabaseSchema,
  HONUWARE_CRUD_ACCESS,
  UpdateItemBody,
} from '@honuware/ui/access';
import { Observable, tap } from 'rxjs';

// Why an Update on Manage Data saved nothing. As with Create
// (manage-data-create.ts), the form is @honuware/ui's and only logs a refused
// update, so the page listens to the update itself and says why under the form
// (AdminPage).

/** An Update the server didn't take: what was sent, and the answer's status. */
export interface FailedUpdate {
  tableName: string;
  value: Record<string, unknown>;
  status: number;
}

@Injectable({ providedIn: 'root' })
export class ManageDataUpdates {
  readonly failed = signal<FailedUpdate | null>(null);

  clear(): void {
    this.failed.set(null);
  }

  /** The update, with its failure kept. A new try clears the last one's. */
  watch<T>(body: UpdateItemBody, update: Observable<T>): Observable<T> {
    this.clear();
    return update.pipe(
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
 * The CRUD access for Manage Data's edit route: the one the /admin/tables
 * routes already have (its adds watched), with its updates watched too.
 */
export const MANAGE_DATA_UPDATE_ACCESS: FactoryProvider = {
  provide: HONUWARE_CRUD_ACCESS,
  useFactory: (): CrudAccess => {
    const access = inject(HONUWARE_CRUD_ACCESS, { skipSelf: true });
    const updates = inject(ManageDataUpdates);
    const updateItem: CrudAccess['updateItem'] = (body) =>
      updates.watch(body, access.updateItem(body));
    // Everything else is the access above, called as itself. An object made
    // from it (Object.create) would run its methods as the new object, and the
    // app's access keeps "a request is out" on whoever runs them: the edit form
    // would then stop waiting for the table view's requests, and the server
    // refuses two at once.
    return new Proxy(access, {
      get: (above, name) => {
        if (name === 'updateItem') return updateItem;
        const value: unknown = Reflect.get(above, name, above);
        return typeof value === 'function' ? value.bind(above) : value;
      },
    });
  },
};

// The server writes a yes or no as 't' or 'f', whatever the type says.
function isYes(value: unknown): boolean {
  return value === true || value === 't';
}

/**
 * The labels of the required fields an Update sent empty. Only a text box can
 * be: the form leaves any other empty field out of what it sends, which keeps
 * the row's value.
 */
function emptiedRequiredLabels(failed: FailedUpdate, schema: DatabaseSchema): string[] {
  const table = schema.tables.find((each) => each.table_name === failed.tableName);
  return (table?.columns ?? [])
    .filter((column) => isYes(column.required) && !isYes(column.primary_key))
    .filter((column) => !isYes(column.hidden) && !isYes(column.readonly))
    .filter((column) => failed.value[column.column_name] === '')
    .map(
      (column: ColumnDataInfo) => column.label || column.column_friendly_name || column.column_name,
    );
}

/**
 * A failed Update, in words. The server's answer never says which field was
 * wrong, so the required fields sent empty are read from the form's own schema,
 * and never given as the only possible reason.
 */
export function updateProblem(failed: FailedUpdate, schema: DatabaseSchema): string {
  if (failed.status === 401 || failed.status === 403) {
    return (
      'Nothing was saved: the server refused it. Your sign-in may have ended. ' +
      'Sign in again in another tab, then press Update here.'
    );
  }
  if (failed.status === 404) {
    return 'Nothing was saved: this row is no longer there. Someone may have deleted it.';
  }
  if (failed.status === 0) {
    return "The server didn't answer, so this may not have been saved. Open the row again before you try again.";
  }
  const badValue =
    "one of the values isn't allowed, or another row already has it (a slug, for example).";
  const empty = emptiedRequiredLabels(failed, schema);
  if (empty.length > 0) {
    return (
      `Nothing was saved. Required, and now empty: ${empty.join(', ')}. ` +
      `If that isn't why, ${badValue}`
    );
  }
  return `Nothing was saved: ${badValue}`;
}

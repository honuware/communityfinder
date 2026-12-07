import { inject, Injectable } from '@angular/core';
import { HONUWARE_CRUD_ACCESS } from '@honuware/ui/access';
import { forkJoin, map, Observable, of } from 'rxjs';
import { ADMIN_MOCK_SCHEMA } from '../mock/honuware-mock';
import { CurationAccess, RecordReference } from './curation-access';

// The offline stand-in: the server's count, made from the mock schema's
// foreign keys and the in-memory CRUD store's rows.
@Injectable()
export class CurationMockAccess implements CurationAccess {
  private crud = inject(HONUWARE_CRUD_ACCESS);

  recordReferences(table: string, id: string): Observable<RecordReference[]> {
    const children = ADMIN_MOCK_SCHEMA.tables.flatMap((child) =>
      child.foreign_keys
        .filter((key) => key.parent_table_name === table)
        .map((key) => ({ table: child.table_name, column: key.column_name })),
    );
    if (children.length === 0) {
      return of([]);
    }
    return forkJoin(
      children.map((child) =>
        this.crud
          .getFilteredTableRows(child.table, 'id', true, 1, 0, [
            { column_name: child.column, column_value: id },
          ])
          .pipe(map((result) => ({ ...child, count: result.totalCount }))),
      ),
    );
  }
}

import { HttpClient } from '@angular/common/http';
import { inject, Injectable } from '@angular/core';
import { map, Observable } from 'rxjs';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { CurationAccess, RecordReference } from './curation-access';

// The real HTTP implementation. `withCredentials` carries the session cookie.
@Injectable()
export class CurationHttpAccess implements CurationAccess {
  private http = inject(HttpClient);
  private apiBase = inject(HONUWARE_API_BASE);

  recordReferences(table: string, id: string): Observable<RecordReference[]> {
    return this.http
      .get<{ references?: unknown }>(
        `${this.apiBase}/curation/record_references/${encodeURIComponent(table)}/${encodeURIComponent(id)}`,
        { withCredentials: true },
      )
      .pipe(map((reply) => normalizeReferences(reply?.references)));
  }
}

// The reply as typed values. An entry without a table and column is dropped;
// a count that isn't a number reads as 0.
export function normalizeReferences(raw: unknown): RecordReference[] {
  if (!Array.isArray(raw)) {
    return [];
  }
  return raw.flatMap((entry: unknown) => {
    const item = entry as { table?: unknown; column?: unknown; count?: unknown } | null;
    if (typeof item?.table !== 'string' || typeof item.column !== 'string') {
      return [];
    }
    const count = Number(item.count);
    return [{ table: item.table, column: item.column, count: Number.isFinite(count) ? count : 0 }];
  });
}
